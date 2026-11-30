/**
 * -------------------------------------------------------
 * Scenery Editor X
 * -------------------------------------------------------
 * Copyright (c) 2026 Thomas Ray
 * Copyright (c) 2026 Coalition of Freeware Developers
 * -------------------------------------------------------
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 * -------------------------------------------------------
 * xp_light_edit.cpp
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#include "xp_light_edit.h"
#include "xp_text.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <unordered_map>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace
	{
		/* @brief One line of a text and its terminator ("\r\n", "\n", "\r", or "" for a last line without one). */
		struct TextLine
		{
			std::string_view content;
			std::string_view ending;
		};

		std::vector<TextLine> SplitLines(const std::string_view text)
		{
			std::vector<TextLine> lines;
			size_t at = 0;
			while (at < text.size())
			{
				size_t end = at;
				while (end < text.size() && text[end] != '\n' && text[end] != '\r')
					++end;
				size_t next = end;
				if (next < text.size() && text[next] == '\r')
					++next;
				if (next < text.size() && text[next] == '\n')
					++next;
				lines.push_back({ text.substr(at, end - at), text.substr(end, next - end) });
				at = next;
			}
			return lines;
		}

		/* @brief A light line taken apart: indentation, its words (up to a '#' comment), the spacing after each word, the comment. */
		struct LineParts
		{
			std::string_view indent;
			std::vector<std::string_view> words;
			std::vector<std::string_view> spacing;	// After each word except the last (parallel to words, one shorter)
			std::string_view comment;				// From the blanks before the first '#' word to the end, else the trailing blanks
		};

		LineParts SplitLine(const std::string_view line)
		{
			LineParts parts;
			size_t i = 0;
			while (i < line.size() && IsBlank(line[i]))
				++i;
			parts.indent = line.substr(0, i);

			size_t wordEnd = i;
			while (i < line.size())
			{
				if (line[i] == '#')
				{
					parts.comment = line.substr(wordEnd);
					break;
				}
				const size_t start = i;
				while (i < line.size() && !IsBlank(line[i]))
					++i;
				if (!parts.words.empty())
					parts.spacing.push_back(line.substr(wordEnd, start - wordEnd));
				parts.words.push_back(line.substr(start, i - start));
				wordEnd = i;
				while (i < line.size() && IsBlank(line[i]))
					++i;
			}
			if (parts.comment.empty() && !parts.words.empty())
				parts.comment = line.substr(wordEnd);	// Trailing blanks stay when the line is rewritten
			return parts;
		}

		/* @brief A light line's command word as the parser reads it: LIGHTS for legacy entries, else an editable command. */
		bool IsLightCommand(const std::string_view word, const bool legacy)
		{
			if (legacy)
				return word == "LIGHTS";
			return word == "LIGHT_NAMED" || word == "LIGHT_PARAM" || word == "LIGHT_CUSTOM" || word == "LIGHT_SPILL_CUSTOM";
		}

		/* @brief Index of the first position word in a light command's words. */
		size_t PositionIndex(const Obj8Light::Kind kind)
		{
			return kind == Obj8Light::Kind::Named || kind == Obj8Light::Kind::Param ? 2 : 1;
		}

		const char *CommandWord(const Obj8Light::Kind kind)
		{
			switch (kind)
			{
				case Obj8Light::Kind::Named:
					return "LIGHT_NAMED";
				case Obj8Light::Kind::Param:
					return "LIGHT_PARAM";
				case Obj8Light::Kind::Custom:
					return "LIGHT_CUSTOM";
				case Obj8Light::Kind::SpillCustom:
					return "LIGHT_SPILL_CUSTOM";
				case Obj8Light::Kind::Legacy:
					break;
			}
			return "";
		}

		/**
		 * @brief A light's words, reusing the original words where the value is unchanged (a position written "-0.0000"
		 * stays so when it wasn't moved). original may be empty (a new light).
		 */
		std::vector<std::string> LightWords(const EditableLight &light, const std::vector<std::string_view> &original)
		{
			std::vector<std::string> words;
			words.emplace_back(CommandWord(light.kind));
			const size_t position = PositionIndex(light.kind);
			if (position == 2)
				words.push_back(light.name);
			for (int axis = 0; axis < 3; ++axis)
			{
				const size_t index = position + static_cast<size_t>(axis);
				float written = 0.0f;
				if (index < original.size() && TryParseFloat(original[index], written) && written == light.position[axis])
					words.emplace_back(original[index]);
				else
					words.push_back(FormatLightNumber(light.position[axis]));
			}
			words.insert(words.end(), light.args.begin(), light.args.end());
			return words;
		}

		/* @brief Words joined the way the original line spaced them (one blank for words it didn't have). */
		std::string JoinLike(const std::vector<std::string> &words, const LineParts &original)
		{
			std::string out;
			for (size_t i = 0; i < words.size(); ++i)
			{
				if (i > 0)
					out += i - 1 < original.spacing.size() ? std::string(original.spacing[i - 1]) : std::string(" ");
				out += words[i];
			}
			return out;
		}

		bool SameWords(const std::vector<std::string> &words, const std::vector<std::string_view> &original)
		{
			if (words.size() != original.size())
				return false;
			for (size_t i = 0; i < words.size(); ++i)
			{
				if (words[i] != original[i])
					return false;
			}
			return true;
		}

		std::string JoinWords(const std::vector<std::string_view> &words)
		{
			std::string out;
			for (const std::string_view word : words)
			{
				if (!out.empty())
					out += ' ';
				out += word;
			}
			return out;
		}

		void SetError(std::string *error, std::string message)
		{
			if (error)
				*error = std::move(message);
		}

		std::string ChangedLineError(const uint32_t line)
		{
			return "line " + std::to_string(line) + " no longer holds a light: the file changed on disk";
		}

		/* @brief A word the parser reads back as written: one word (no blank it splits on), not a comment. */
		bool IsPlainWord(const std::string_view word)
		{
			const auto breaks = [](const char c) { return IsBlank(c) || c == '#'; };
			return !word.empty() && std::none_of(word.begin(), word.end(), breaks);
		}

		/**
		 * @brief Why a light's name or arguments can't be written as one word each (empty, holding a blank or a line
		 * break, or a '#' that would comment out the rest of the line); empty when they can.
		 */
		std::string UnwritableWordsError(const EditableLight &light)
		{
			if (PositionIndex(light.kind) == 2 && !IsPlainWord(light.name))
				return "the light name \"" + light.name + "\" must be one word, without blanks or '#'";
			for (const std::string &arg : light.args)
			{
				if (!IsPlainWord(arg))
					return "the light argument \"" + arg + "\" must be one word, without blanks or '#'";
			}
			return {};
		}

		/* @brief IF block depth before and after each line (IF / ELSE / ENDIF words, not evaluated). */
		void ConditionDepths(const std::vector<TextLine> &lines, std::vector<int> &before, std::vector<int> &after)
		{
			before.assign(lines.size(), 0);
			after.assign(lines.size(), 0);
			int depth = 0;
			std::vector<std::string_view> tokens;
			for (size_t i = 0; i < lines.size(); ++i)
			{
				before[i] = depth;
				Tokenize(lines[i].content, tokens);
				if (!tokens.empty())
				{
					if (tokens[0] == "IF")
						++depth;
					else if (tokens[0] == "ENDIF" && depth > 0)
						--depth;
				}
				after[i] = depth;
			}
		}

		bool IsCommandLine(const std::string_view content)
		{
			const std::string_view trimmed = Trim(content);
			return !trimmed.empty() && trimmed.front() != '#';
		}
	}

	// -------------------------------------------------------

	std::string FormatLightNumber(const float value)
	{
		char buffer[64];
		const auto [end, ec] = Utils::FloatChars::ToChars(buffer, buffer + sizeof(buffer), value, std::chars_format::fixed);
		if (!std::isfinite(value) || value == 0.0f || ec != std::errc())
			return "0";
		return std::string(buffer, end);
	}

	std::string FormatLightCommand(const EditableLight &light)
	{
		if (light.kind == Obj8Light::Kind::Legacy)
			return {};
		const std::vector<std::string> words = LightWords(light, {});
		std::string out;
		for (const std::string &word : words)
		{
			if (!out.empty())
				out += ' ';
			out += word;
		}
		return out;
	}

	bool BuildLightDocument(const std::string_view text, const Obj8Data &data, LightDocument &out, std::string *error)
	{
		out = {};
		const std::vector<TextLine> lines = SplitLines(text);
		for (const TextLine &line : lines)
		{
			if (!line.ending.empty())
			{
				out.crlf = line.ending == "\r\n";
				break;
			}
		}

		std::vector<int> depthBefore;
		std::vector<int> depthAfter;
		ConditionDepths(lines, depthBefore, depthAfter);

		// Top-level lights repeated with the same words in other LOD bands become copies of the first
		std::unordered_map<std::string, std::vector<size_t>> byWords;
		for (const Obj8Light &light : data.lights)
		{
			if (light.line == 0 || light.line > lines.size())
				continue;
			if (out.originalLines.empty() || out.originalLines.back() != light.line)
				out.originalLines.push_back(light.line);

			EditableLight editable;
			editable.kind = light.kind;
			std::copy_n(light.position, 3, editable.position);
			editable.node = light.node;
			editable.lods = { light.lod };
			editable.lines = { light.line };

			if (light.kind == Obj8Light::Kind::Legacy)
			{
				editable.readOnly = true;
				out.lights.push_back(std::move(editable));
				continue;
			}

			const LineParts parts = SplitLine(lines[light.line - 1].content);
			const size_t position = PositionIndex(light.kind);
			if (parts.words.size() < position + 3 || !IsLightCommand(parts.words[0], false))
			{
				SetError(error, ChangedLineError(light.line));
				out = {};
				return false;
			}
			if (position == 2)
				editable.name = std::string(parts.words[1]);
			for (size_t i = position + 3; i < parts.words.size(); ++i)
				editable.args.emplace_back(parts.words[i]);

			if (light.node == -1 && light.lod >= 0)
			{
				std::vector<size_t> &same = byWords[JoinWords(parts.words)];
				const auto copyOf = std::find_if(same.begin(), same.end(), [&out, &light](const size_t index)
				{
					const std::vector<int> &lods = out.lights[index].lods;
					return std::find(lods.begin(), lods.end(), light.lod) == lods.end();
				});
				if (copyOf != same.end())
				{
					EditableLight &first = out.lights[*copyOf];
					first.lods.push_back(light.lod);
					first.lines.push_back(light.line);
					continue;
				}
				same.push_back(out.lights.size());
			}
			out.lights.push_back(std::move(editable));
		}
		std::sort(out.originalLines.begin(), out.originalLines.end());
		out.originalLines.erase(std::unique(out.originalLines.begin(), out.originalLines.end()), out.originalLines.end());

		// LOD bands: from each ATTR_LOD line to the line before the next one (the whole file without ATTR_LOD)
		const uint32_t lineCount = static_cast<uint32_t>(lines.size());
		const auto make_band = [&](const int lod, const uint32_t first, const uint32_t last)
		{
			LightLodBand band;
			band.lod = lod;
			for (const Obj8Light &light : data.lights)
			{
				if (light.node == -1 && light.line >= first && light.line <= last && depthBefore[light.line - 1] == 0)
					band.lastLightLine = std::max(band.lastLightLine, light.line);
			}
			for (uint32_t line = last; line >= first && line > 0; --line)
			{
				if (IsCommandLine(lines[line - 1].content) && depthAfter[line - 1] == 0)
				{
					band.lastCommandLine = line;
					break;
				}
			}
			out.bands.push_back(band);
		};
		if (data.lods.empty())
			make_band(-1, 1, lineCount);
		else
		{
			for (size_t i = 0; i < data.lods.size(); ++i)
			{
				const uint32_t first = data.lods[i].line;
				const uint32_t last = i + 1 < data.lods.size() ? data.lods[i + 1].line - 1 : lineCount;
				if (first > 0 && first <= lineCount && last >= first)
					make_band(static_cast<int>(i), first, last);
			}
		}
		return true;
	}

	bool ApplyLightEdits(const std::string_view text, const LightDocument &document, std::string &out, std::string *error)
	{
		const std::vector<TextLine> lines = SplitLines(text);

		// Every light line must still hold a light: otherwise the document was built from another text
		std::vector<bool> referenced(lines.size(), false);
		for (const EditableLight &light : document.lights)
		{
			for (const uint32_t line : light.lines)
			{
				if (line == 0 || line > lines.size())
				{
					SetError(error, ChangedLineError(line));
					return false;
				}
				const LineParts parts = SplitLine(lines[line - 1].content);
				if (parts.words.empty() || !IsLightCommand(parts.words[0], light.readOnly))
				{
					SetError(error, ChangedLineError(line));
					return false;
				}
				referenced[line - 1] = true;
			}
		}
		for (const uint32_t line : document.originalLines)
		{
			if (line == 0 || line > lines.size())
			{
				SetError(error, ChangedLineError(line));
				return false;
			}
		}

		// Edited lines
		std::vector<bool> removed(lines.size(), false);
		for (const uint32_t line : document.originalLines)
			removed[line - 1] = !referenced[line - 1];
		std::map<size_t, std::string> replaced;
		for (const EditableLight &light : document.lights)
		{
			if (light.readOnly)
				continue;
			for (const uint32_t line : light.lines)
			{
				const LineParts parts = SplitLine(lines[line - 1].content);
				const std::vector<std::string> words = LightWords(light, parts.words);
				if (SameWords(words, parts.words))
					continue;
				if (std::string problem = UnwritableWordsError(light); !problem.empty())
				{
					SetError(error, "line " + std::to_string(line) + ": " + problem);
					return false;
				}
				replaced[line - 1] = std::string(parts.indent) + JoinLike(words, parts) + std::string(parts.comment);
			}
		}

		// New lights, into every band
		std::map<size_t, std::vector<std::string>> inserted;	// After the line at this index
		for (const EditableLight &light : document.lights)
		{
			if (light.readOnly || !light.lines.empty())
				continue;
			const std::string command = FormatLightCommand(light);
			if (command.empty())
			{
				SetError(error, "A new light can't be a legacy LIGHTS entry (it has no command of its own)");
				return false;
			}
			if (std::string problem = UnwritableWordsError(light); !problem.empty())
			{
				SetError(error, "a new light: " + problem);
				return false;
			}
			if (lines.empty())
			{
				SetError(error, "The file has no lines to put a new light after");
				return false;
			}
			for (const LightLodBand &band : document.bands)
			{
				uint32_t anchor = band.lastLightLine != 0 ? band.lastLightLine : band.lastCommandLine;
				if (anchor == 0 || anchor > lines.size())
					anchor = static_cast<uint32_t>(lines.size());
				if (anchor == 0)
					continue;
				const std::string_view indent = band.lastLightLine != 0 ? SplitLine(lines[anchor - 1].content).indent : std::string_view();
				inserted[anchor - 1].push_back(std::string(indent) + command);
			}
		}

		const std::string_view terminator = document.crlf ? "\r\n" : "\n";
		std::string result;
		result.reserve(text.size() + 128);
		for (size_t i = 0; i < lines.size(); ++i)
		{
			const TextLine &line = lines[i];
			const std::string_view ending = line.ending.empty() ? terminator : line.ending;
			if (!removed[i])
			{
				if (const auto it = replaced.find(i); it != replaced.end())
					result += it->second;
				else
					result += line.content;
				result += ending;
			}
			if (const auto it = inserted.find(i); it != inserted.end())
			{
				for (const std::string &command : it->second)
				{
					result += command;
					result += terminator;
				}
			}
		}
		// A file that didn't end its last line still doesn't
		if (!lines.empty() && lines.back().ending.empty() && result.ends_with(terminator))
			result.resize(result.size() - terminator.size());

		out = std::move(result);
		return true;
	}

	namespace
	{
		bool SameLightWords(const EditableLight &a, const EditableLight &b)
		{
			return a.kind == b.kind && a.name == b.name && a.args == b.args && std::equal(a.position, a.position + 3, b.position);
		}
	}

	bool UpdateLightsInPlace(const LightDocument &current, const LightDocument &edited, Obj8Data &data)
	{
		if (edited.lights.size() != current.lights.size() || edited.originalLines != current.originalLines || edited.crlf != current.crlf ||
			edited.bands.size() != current.bands.size())
			return false;

		std::vector<size_t> changed;
		for (size_t i = 0; i < edited.lights.size(); ++i)
		{
			const EditableLight &before = current.lights[i];
			const EditableLight &after = edited.lights[i];
			if (after.lines != before.lines || after.lods != before.lods || after.node != before.node || after.kind != before.kind ||
				after.readOnly != before.readOnly)
				return false;
			if (SameLightWords(before, after))
				continue;
			if (after.readOnly || after.lines.empty())
				return false;
			if (PositionIndex(after.kind) == 2 && !IsPlainWord(after.name))
				return false;
			if (after.kind == Obj8Light::Kind::Named && !after.args.empty())
				return false;
			for (const std::string &arg : after.args)
			{
				if (!IsPlainWord(arg))
					return false;
			}
			for (const float value : after.position)
			{
				if (!std::isfinite(value))
					return false;	// Written as 0: it wouldn't read back
			}
			changed.push_back(i);
		}

		// A light made the same as another could read back as its copy (LOD copies are grouped by their words)
		for (const size_t i : changed)
		{
			for (size_t j = 0; j < edited.lights.size(); ++j)
			{
				if (j != i && SameLightWords(edited.lights[i], edited.lights[j]))
					return false;
			}
		}

		// Every copy's parsed light, found before anything changes
		std::unordered_map<uint32_t, size_t> byLine;
		for (size_t i = 0; i < data.lights.size(); ++i)
		{
			if (data.lights[i].kind != Obj8Light::Kind::Legacy)
				byLine.emplace(data.lights[i].line, i);
		}
		std::vector<std::pair<size_t, const EditableLight *>> updates;
		for (const size_t i : changed)
		{
			for (const uint32_t line : edited.lights[i].lines)
			{
				const auto found = byLine.find(line);
				if (found == byLine.end())
					return false;
				updates.emplace_back(found->second, &edited.lights[i]);
			}
		}

		for (const auto &[index, light] : updates)
		{
			Obj8Light &target = data.lights[index];
			Obj8Light fresh = ToObj8Light(*light);
			fresh.node = target.node;
			fresh.lod = target.lod;
			fresh.visibility = std::move(target.visibility);
			fresh.line = target.line;
			target = std::move(fresh);
		}
		return true;
	}

	Obj8Light ToObj8Light(const EditableLight &light)
	{
		Obj8Light out;
		out.kind = light.kind;
		out.name = light.name;
		std::copy_n(light.position, 3, out.position);
		if (light.kind == Obj8Light::Kind::Custom || light.kind == Obj8Light::Kind::SpillCustom)
		{
			for (size_t i = 0; i < light.args.size() && i < 9; ++i)
				out.params.push_back(ParseFloat(light.args[i]));
			if (light.args.size() > 9)
				out.dataref = DatarefRef::Parse(light.args[9]);
			return out;
		}
		for (const std::string &arg : light.args)
		{
			// X-Plane 12 writes photometric intensities with a unit ("150cd"); the value keeps its slot
			std::string_view word = arg;
			if (word.size() > 2 && word.ends_with("cd"))
				word.remove_suffix(2);
			float value = 0.0f;
			if (TryParseFloat(word, value))
				out.params.push_back(value);
			else
				out.extraArgs.push_back(arg);
		}
		return out;
	}

	std::vector<std::string> DefaultLightArgs(const LightDefinition &definition)
	{
		std::vector<std::string> args;
		args.reserve(definition.params.size());
		for (const std::string &param : definition.params)
		{
			if (param == "R" || param == "G" || param == "B" || param == "A" || param == "SIZE" || param == "DZ" || param == "DIR_MAG")
				args.emplace_back("1");
			else if (param == "INTENSITY")
				args.emplace_back("1000cd");
			else if (param == "WIDTH")
				args.emplace_back("0.5");
			else if (param == "NEG_ONE")
				args.emplace_back("-1");
			else
				args.emplace_back("0");
		}
		return args;
	}

	std::vector<std::string> DefaultCustomLightArgs(const Obj8Light::Kind kind)
	{
		if (kind == Obj8Light::Kind::SpillCustom)
			return { "1", "1", "1", "1", "5", "0", "0", "1", "0.5", "NULL" };	// r g b a size dx dy dz semi dataref
		return { "1", "1", "1", "1", "1", "0", "0", "1", "1", "NULL" };			// r g b a size s1 t1 s2 t2 dataref
	}

}

// -------------------------------------------------------
