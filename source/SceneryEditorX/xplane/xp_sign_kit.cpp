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
 * xp_sign_kit.cpp
 * -------------------------------------------------------
 * Created: 30/11/2026
 * -------------------------------------------------------
 */
#include "xp_sign_kit.h"
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/utils/float_chars.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <charconv>
#include <climits>
#include <cmath>
#include <cstddef>
#include <exception>
#include <initializer_list>
#include <set>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace
	{
		using Json = nlohmann::json;

		constexpr double kEpsilon = 1e-4;
		constexpr double kLargest = 1.0e6;				/* No sane number of units or metres is bigger */
		constexpr size_t kMaxFileErrors = 20;
		constexpr std::array<std::string_view, 5> kColorKeys = { "yellow", "red", "location", "distance", "fixed" };

		std::string Quote(const std::string_view text)
		{
			return "'" + std::string(text) + "'";
		}

		/* @brief A relative '/' separated path that can't leave the folder it is joined to ("" only when allowed). */
		bool IsInsidePath(const std::string_view path, const bool allowEmpty)
		{
			if (path.empty())
				return allowEmpty;
			if (path.front() == '/' || path.find_first_of("\\:") != std::string_view::npos)
				return false;
			size_t start = 0;
			while (start <= path.size())
			{
				const size_t end = std::min(path.find('/', start), path.size());
				const std::string_view part = path.substr(start, end - start);
				if (part.empty() || part == "..")
					return false;
				for (const char c : part)
				{
					if (static_cast<unsigned char>(c) < 0x20)
						return false;
				}
				start = end + 1;
			}
			return true;
		}

		/* @brief Joins path parts with '/', skipping empty ones. */
		std::string Join(const std::initializer_list<std::string_view> parts)
		{
			std::string out;
			for (const std::string_view part : parts)
			{
				if (part.empty())
					continue;
				if (!out.empty())
					out += '/';
				out += part;
			}
			return out;
		}

		/* @brief A glyph name the parser gives (a character, "|", "^lu", "r2", "safety") or a kit glyph name. */
		bool IsGlyphName(const std::string_view name)
		{
			return CanShowGlyph(name, SignColor::Yellow) || CanShowGlyph(name, SignColor::Fixed) ||
				IsKitGlyphName(name);
		}

		enum class Bound : uint8_t
		{
			Any,
			NonNegative,
			Positive
		};

		/* @brief Reads the manifest's fields, collecting a readable error for each problem (field path first). */
		class Reader
		{
		public:
			explicit Reader(std::vector<std::string> &errors) : m_Errors(errors) {}

			void Error(const std::string &field, const std::string &problem)
			{
				m_Errors.push_back(field + " " + problem);
			}

			static const Json *Find(const Json &object, const std::string_view key)
			{
				if (!object.is_object())
					return nullptr;
				const auto it = object.find(std::string(key));
				return it == object.end() ? nullptr : &*it;
			}

			/* @brief An object field; nullptr (and an error when required or of the wrong type) otherwise. */
			const Json *Object(const Json &object, const std::string_view key, const std::string &field,
				const bool required)
			{
				const Json *value = Find(object, key);
				if (!value)
				{
					if (required)
						Error(field, "is missing");
					return nullptr;
				}
				if (!value->is_object())
				{
					Error(field, "must be an object");
					return nullptr;
				}
				return value;
			}

			bool String(const Json &object, const std::string_view key, const std::string &field, std::string &out,
				const bool required)
			{
				const Json *value = Find(object, key);
				if (!value)
				{
					if (required)
						Error(field, "is missing");
					return false;
				}
				if (!value->is_string())
				{
					Error(field, "must be text");
					return false;
				}
				out = value->get<std::string>();
				return true;
			}

			bool Path(const Json &object, const std::string_view key, const std::string &field, std::string &out,
				const bool required, const bool allowEmpty)
			{
				std::string text;
				if (!String(object, key, field, text, required))
					return false;
				if (!CheckPath(text, field, allowEmpty))
					return false;
				out = std::move(text);
				return true;
			}

			bool CheckPath(const std::string &text, const std::string &field, const bool allowEmpty)
			{
				if (IsInsidePath(text, allowEmpty))
					return true;
				if (text.empty())
					Error(field, "must not be empty");
				else
				{
					Error(field, "must be a path inside the kit folder ('/' separated, no '..', drive or root): " +
						Quote(text));
				}
				return false;
			}

			static bool IsNumber(const Json &value)
			{
				return value.is_number() && std::isfinite(value.get<double>()) &&
					std::fabs(value.get<double>()) <= kLargest;
			}

			bool CheckNumber(const Json &value, const std::string &field, const Bound bound, float &out)
			{
				const bool number = IsNumber(value);
				const double v = number ? value.get<double>() : 0.0;
				if (!number || (bound == Bound::NonNegative && v < 0.0) || (bound == Bound::Positive && v <= 0.0))
				{
					if (bound == Bound::Positive)
						Error(field, "must be a positive number");
					else if (bound == Bound::NonNegative)
						Error(field, "must be a number, 0 or more");
					else
						Error(field, "must be a number");
					return false;
				}
				out = static_cast<float>(v);
				return true;
			}

			/* @brief A number field; when it is missing, out keeps its default (an error only when required). */
			bool Number(const Json &object, const std::string_view key, const std::string &field, float &out,
				const bool required, const Bound bound)
			{
				const Json *value = Find(object, key);
				if (!value)
				{
					if (required)
						Error(field, "is missing");
					return false;
				}
				return CheckNumber(*value, field, bound, out);
			}

			bool Bool(const Json &object, const std::string_view key, const std::string &field, bool &out)
			{
				const Json *value = Find(object, key);
				if (!value)
					return false;
				if (!value->is_boolean())
				{
					Error(field, "must be true or false");
					return false;
				}
				out = value->get<bool>();
				return true;
			}

			/* @brief [piece, width] or { "piece", "width" }: a path inside the kit and a positive number of units. */
			bool Piece(const Json &value, const std::string &field, SignKitPiece &out)
			{
				const Json *piece = nullptr;
				const Json *width = nullptr;
				if (value.is_array() && value.size() == 2)
				{
					piece = &value[0];
					width = &value[1];
				}
				else if (value.is_object())
				{
					piece = Find(value, "piece");
					width = Find(value, "width");
				}
				if (!piece || !width)
				{
					Error(field, "must be [piece, width]");
					return false;
				}
				bool ok = true;
				if (!piece->is_string())
				{
					Error(field + " piece", "must be a file name");
					ok = false;
				}
				else if (!CheckPath(piece->get<std::string>(), field + " piece", false))
					ok = false;
				float units = 0.0f;
				if (!CheckNumber(*width, field + " width", Bound::Positive, units))
					ok = false;
				if (ok)
					out = { piece->get<std::string>(), units };
				return ok;
			}

			/* @brief A list of pieces, sorted largest first (equal widths keep their order). */
			bool PieceList(const Json &value, const std::string &field, std::vector<SignKitPiece> &out)
			{
				if (!value.is_array() || value.empty())
				{
					Error(field, "must be a list of [piece, width]");
					return false;
				}
				bool ok = true;
				out.clear();
				for (size_t i = 0; i < value.size(); ++i)
				{
					SignKitPiece piece;
					if (Piece(value[i], field + "." + std::to_string(i), piece))
						out.push_back(std::move(piece));
					else
						ok = false;
				}
				std::stable_sort(out.begin(), out.end(),
					[](const SignKitPiece &a, const SignKitPiece &b) { return a.width > b.width; });
				return ok;
			}

		private:
			std::vector<std::string> &m_Errors;
		};

		bool IsIdCharacter(const char c)
		{
			return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
				c == '-';
		}

		void ReadHeader(Reader &reader, const Json &root, SignKit &kit)
		{
			const Json *format = Reader::Find(root, "format");
			if (!format)
				reader.Error("format", "is missing");
			else if (!format->is_number_integer() || format->get<std::int64_t>() != 1)
				reader.Error("format", "must be 1 (the manifest format this build reads)");

			if (reader.String(root, "id", "id", kit.id, true))
			{
				if (kit.id.empty() || !std::all_of(kit.id.begin(), kit.id.end(), IsIdCharacter))
					reader.Error("id", "must be letters, digits, '.', '_' and '-' (it names the kit's export folder)");
			}
			if (reader.String(root, "name", "name", kit.name, true) && kit.name.empty())
				reader.Error("name", "must not be empty");
			if (reader.String(root, "kind", "kind", kit.kind, true) && kit.kind != "modular")
				reader.Error("kind", "must be \"modular\" (the only kind this build reads)");
			reader.String(root, "author", "author", kit.author, false);
			reader.String(root, "notes", "notes", kit.notes, false);

			std::string side;
			if (reader.String(root, "shorterFace", "shorterFace", side, false))
			{
				if (side == "start")
					kit.shorterFace = SignKitPadSide::Start;
				else if (side == "end")
					kit.shorterFace = SignKitPadSide::End;
				else
					reader.Error("shorterFace", "must be \"start\" or \"end\"");
			}
			reader.Bool(root, "loneEndPad", "loneEndPad", kit.loneEndPad);
		}

		void ReadSizes(Reader &reader, const Json &root, SignKit &kit)
		{
			const Json *sizes = reader.Object(root, "sizes", "sizes", true);
			if (!sizes)
				return;
			for (const auto &[key, value] : sizes->items())
			{
				const std::string field = "sizes." + key;
				if (key.size() != 1 || key[0] < '1' || key[0] > '5')
				{
					reader.Error(field, "is not a sign size (1 to 5)");
					continue;
				}
				if (!value.is_object())
				{
					reader.Error(field, "must be an object");
					continue;
				}
				SignKitSize size;
				bool ok = reader.Path(value, "folder", field + ".folder", size.folder, true, true);
				ok = reader.Number(value, "unit", field + ".unit", size.unit, true, Bound::Positive) && ok;
				reader.Bool(value, "centreShorterFace", field + ".centreShorterFace", size.centreShorterFace);
				size.present = ok;
				kit.sizes[static_cast<size_t>(key[0] - '1')] = std::move(size);
			}
			if (std::none_of(kit.sizes.begin(), kit.sizes.end(), [](const SignKitSize &size) { return size.present; }))
				reader.Error("sizes", "must describe at least one sign size");
		}

		void ReadFillers(Reader &reader, const Json &root, SignKit &kit)
		{
			if (const Json *fillers = reader.Object(root, "fillers", "fillers", false))
			{
				for (const auto &[name, value] : fillers->items())
				{
					std::vector<SignKitPiece> series;
					if (reader.PieceList(value, "fillers." + name, series))
						kit.fillers[name] = std::move(series);
				}
			}
			if (const Json *blank = reader.Object(root, "blank", "blank", false))
			{
				reader.Path(*blank, "folder", "blank.folder", kit.blankFolder, false, true);
				if (reader.String(*blank, "fillers", "blank.fillers", kit.blankFillers, true) &&
					!kit.fillers.contains(kit.blankFillers))
				{
					reader.Error("blank.fillers", "names no filler series: " + Quote(kit.blankFillers));
				}
			}
		}

		void ReadGlyphTables(Reader &reader, const Json &root, SignKit &kit)
		{
			const Json *glyphs = reader.Object(root, "glyphs", "glyphs", true);
			if (!glyphs)
				return;
			for (const auto &[tableName, table] : glyphs->items())
			{
				const std::string field = "glyphs." + tableName;
				if (!table.is_object())
				{
					reader.Error(field, "must be an object of glyph: [piece, width]");
					continue;
				}
				std::map<std::string, SignKitPiece> &out = kit.glyphTables[tableName];
				for (const auto &[glyph, value] : table.items())
				{
					if (!IsGlyphName(glyph))
					{
						reader.Error(field + "." + glyph, "is not a glyph name (a sign character, a built-in name such "
							"as ^lu or r2, or a kit name of a-z 0-9 _ - with a letter)");
						continue;
					}
					SignKitPiece piece;
					if (reader.Piece(value, field + "." + glyph, piece))
						out[glyph] = std::move(piece);
				}
			}
		}

		void ReadSpacing(Reader &reader, const Json &value, const std::string &field, SignKitSpacing &out)
		{
			if (!value.is_object())
			{
				reader.Error(field, "must be an object");
				return;
			}
			reader.Number(value, "defaultGap", field + ".defaultGap", out.defaultGap, false, Bound::NonNegative);

			for (const std::string_view sideKey : { std::string_view("left"), std::string_view("right") })
			{
				const std::string sideField = field + "." + std::string(sideKey);
				const Json *side = reader.Object(value, sideKey, sideField, false);
				if (!side)
					continue;
				std::map<std::string, std::string> &classes = sideKey == "left" ? out.left : out.right;
				for (const auto &[className, glyphs] : side->items())
				{
					if (!glyphs.is_array())
					{
						reader.Error(sideField + "." + className, "must be a list of glyph names");
						continue;
					}
					for (const Json &glyph : glyphs)
					{
						if (!glyph.is_string())
						{
							reader.Error(sideField + "." + className, "must be a list of glyph names");
							break;
						}
						const auto [it, added] = classes.emplace(glyph.get<std::string>(), className);
						if (!added && it->second != className)
						{
							reader.Error(sideField, Quote(it->first) + " is in two classes (" + Quote(it->second) +
								" and " + Quote(className) + ")");
						}
					}
				}
			}

			for (const std::string_view listKey : { std::string_view("table"), std::string_view("pairs") })
			{
				const std::string listField = field + "." + std::string(listKey);
				const Json *list = Reader::Find(value, listKey);
				if (!list)
					continue;
				if (!list->is_array())
				{
					reader.Error(listField, "must be a list of [first, second, gap]");
					continue;
				}
				auto &map = listKey == "table" ? out.table : out.pairs;
				for (size_t i = 0; i < list->size(); ++i)
				{
					const Json &row = (*list)[i];
					const std::string rowField = listField + "." + std::to_string(i);
					if (!row.is_array() || row.size() != 3 || !row[0].is_string() || !row[1].is_string())
					{
						reader.Error(rowField, "must be [first, second, gap]");
						continue;
					}
					float gap = 0.0f;
					if (reader.CheckNumber(row[2], rowField + " gap", Bound::NonNegative, gap))
						map[{ row[0].get<std::string>(), row[1].get<std::string>() }] = gap;
				}
			}
		}

		void ReadColors(Reader &reader, const Json &root, SignKit &kit)
		{
			const Json *colors = reader.Object(root, "colors", "colors", true);
			if (!colors)
				return;
			for (size_t c = 0; c < kColorKeys.size(); ++c)
			{
				const std::string field = "colors." + std::string(kColorKeys[c]);
				const Json *value = reader.Object(*colors, kColorKeys[c], field, false);
				if (!value)
					continue;
				SignKitColor color;
				bool ok = true;
				reader.Path(*value, "folder", field + ".folder", color.folder, false, true);
				if (reader.String(*value, "glyphs", field + ".glyphs", color.glyphs, true))
				{
					if (!kit.glyphTables.contains(color.glyphs))
					{
						reader.Error(field + ".glyphs", "names no glyph table: " + Quote(color.glyphs));
						ok = false;
					}
				}
				else
					ok = false;
				if (reader.String(*value, "fillers", field + ".fillers", color.fillers, false) &&
					!kit.fillers.contains(color.fillers))
				{
					reader.Error(field + ".fillers", "names no filler series: " + Quote(color.fillers));
					ok = false;
				}
				reader.Number(*value, "startPad", field + ".startPad", color.startPad, false, Bound::NonNegative);
				reader.Number(*value, "endPad", field + ".endPad", color.endPad, false, Bound::NonNegative);
				reader.Number(*value, "gapBefore", field + ".gapBefore", color.gapBefore, false, Bound::NonNegative);
				reader.Number(*value, "gapAfter", field + ".gapAfter", color.gapAfter, false, Bound::NonNegative);
				reader.Number(*value, "innerPad", field + ".innerPad", color.innerPad, false, Bound::NonNegative);
				reader.Number(*value, "widthExtra", field + ".widthExtra", color.widthExtra, false, Bound::Any);
				reader.Number(*value, "gapAdjust", field + ".gapAdjust", color.gapAdjust, false, Bound::Any);
				reader.Bool(*value, "joinPrevious", field + ".joinPrevious", color.joinPrevious);
				for (const auto &[key, cap] : { std::pair{ "startCap", &color.startCap },
					std::pair{ "endCap", &color.endCap } })
				{
					if (const Json *piece = Reader::Find(*value, key))
						ok = reader.Piece(*piece, field + "." + key, *cap) && ok;
				}
				if (const Json *spacing = Reader::Find(*value, "spacing"))
				{
					color.spacing.emplace();
					ReadSpacing(reader, *spacing, field + ".spacing", *color.spacing);
				}
				if (ok && !color.glyphs.empty())
				{
					for (const auto &[glyph, piece] : kit.glyphTables[color.glyphs])
					{
						if (piece.width + color.widthExtra <= 0.0f)
						{
							reader.Error(field + ".widthExtra", "leaves " + Quote(glyph) + " no width");
							ok = false;
						}
					}
				}
				color.present = ok;
				kit.colors[c] = std::move(color);
			}
			const auto present = [](const SignKitColor &color) { return color.present; };
			if (std::none_of(kit.colors.begin(), kit.colors.end(), present))
				reader.Error("colors", "must describe at least one colour (yellow, red, location, distance, fixed)");
		}

		void ReadHousing(Reader &reader, const Json &root, SignKit &kit)
		{
			if (const Json *frame = reader.Object(root, "frame", "frame", false))
			{
				if (const Json *pieces = Reader::Find(*frame, "pieces"))
					reader.PieceList(*pieces, "frame.pieces", kit.frame);
				reader.Path(*frame, "end", "frame.end", kit.frameEnd, false, false);
			}
			if (const Json *support = reader.Object(root, "support", "support", false))
			{
				bool ok = reader.Path(*support, "piece", "support.piece", kit.support.piece, true, false);
				const bool spaced = reader.Number(*support, "spacing", "support.spacing", kit.support.spacing, true,
					Bound::Positive);
				ok = spaced && ok;
				reader.Number(*support, "inset", "support.inset", kit.support.inset, false, Bound::NonNegative);
				if (const Json *count = Reader::Find(*support, "minCount"))
				{
					const bool whole = count->is_number_integer();
					if (!whole || count->get<std::int64_t>() < 1 || count->get<std::int64_t>() > 1000)
					{
						reader.Error("support.minCount", "must be a whole number from 1 to 1000");
						ok = false;
					}
					else
						kit.support.minCount = static_cast<int>(count->get<std::int64_t>());
				}
				kit.support.present = ok;
			}
			if (const Json *pads = reader.Object(root, "pads", "pads", false))
			{
				for (const auto &[key, value] : pads->items())
				{
					const std::string field = "pads." + key;
					int code = 0;
					for (const char c : key)
						code = c >= '0' && c <= '9' && code < 100000 ? code * 10 + (c - '0') : -1;
					if (key.empty() || code <= 0)
						reader.Error(field, "is not a sign size code");
					else if (!value.is_string() || value.get<std::string>().empty())
						reader.Error(field, "must be a library path");
					else
						kit.pads[code] = value.get<std::string>();
				}
			}
		}

		/* @brief A kit glyph in both the fixed colour's table and a coloured one can't be parsed as either. */
		void CheckKitGlyphs(Reader &reader, const SignKit &kit)
		{
			const SignKitColor &fixed = kit.colors[static_cast<size_t>(SignColor::Fixed)];
			if (!fixed.present)
				return;
			const auto &fixedTable = kit.glyphTables.at(fixed.glyphs);
			for (size_t c = 0; c < kColorKeys.size(); ++c)
			{
				const SignKitColor &color = kit.colors[c];
				if (c == static_cast<size_t>(SignColor::Fixed) || !color.present || color.glyphs == fixed.glyphs)
					continue;
				for (const auto &[glyph, piece] : kit.glyphTables.at(color.glyphs))
				{
					if (IsKitGlyphName(glyph) && fixedTable.contains(glyph))
					{
						reader.Error("glyphs", Quote(glyph) + " is both a symbol (colors.fixed) and a " +
							std::string(kColorKeys[c]) + " glyph");
					}
				}
			}
		}

		SignKitLoadResult ParseManifest(const std::string_view json, const std::string &what)
		{
			SignKitLoadResult result;
			Json root;
			try
			{
				root = Json::parse(json.begin(), json.end());
			}
			catch (const std::exception &e)
			{
				result.errors.push_back(what + " is not JSON: " + e.what());
				return result;
			}
			if (!root.is_object())
			{
				result.errors.push_back(what + " must be a JSON object");
				return result;
			}

			SignKit kit;
			Reader reader(result.errors);
			ReadHeader(reader, root, kit);
			ReadSizes(reader, root, kit);
			ReadFillers(reader, root, kit);
			ReadGlyphTables(reader, root, kit);
			ReadColors(reader, root, kit);
			if (const Json *spacing = Reader::Find(root, "spacing"))
				ReadSpacing(reader, *spacing, "spacing", kit.spacing);
			ReadHousing(reader, root, kit);
			CheckKitGlyphs(reader, kit);
			if (result.errors.empty())
				result.kit = std::move(kit);
			return result;
		}

		/* @brief Every piece file the kit names, relative to its folder. */
		std::set<std::string> PieceFiles(const SignKit &kit)
		{
			std::set<std::string> files;
			for (const SignKitSize &size : kit.sizes)
			{
				if (!size.present)
					continue;
				for (const SignKitColor &color : kit.colors)
				{
					if (!color.present)
						continue;
					for (const auto &[glyph, piece] : kit.glyphTables.at(color.glyphs))
						files.insert(Join({ size.folder, color.folder, piece.piece }));
					if (!color.fillers.empty())
					{
						for (const SignKitPiece &piece : kit.fillers.at(color.fillers))
							files.insert(Join({ size.folder, color.folder, piece.piece }));
					}
					for (const SignKitPiece *cap : { &color.startCap, &color.endCap })
					{
						if (!cap->piece.empty())
							files.insert(Join({ size.folder, color.folder, cap->piece }));
					}
				}
				if (!kit.blankFillers.empty())
				{
					for (const SignKitPiece &piece : kit.fillers.at(kit.blankFillers))
						files.insert(Join({ size.folder, kit.blankFolder, piece.piece }));
				}
				for (const SignKitPiece &piece : kit.frame)
					files.insert(Join({ size.folder, piece.piece }));
				if (!kit.frameEnd.empty())
					files.insert(Join({ size.folder, kit.frameEnd }));
				if (kit.support.present)
					files.insert(Join({ size.folder, kit.support.piece }));
			}
			return files;
		}
	}

	// -------------------------------------------------------
	// Kit

	float SignKitSpacing::Gap(const std::string &first, const std::string &second) const
	{
		if (const auto pair = pairs.find({ first, second }); pair != pairs.end())
			return pair->second;
		const auto rightClass = right.find(first);
		const auto leftClass = left.find(second);
		const bool haveRight = rightClass != right.end();
		const bool haveLeft = leftClass != left.end();
		if (haveRight && haveLeft)
		{
			if (const auto it = table.find({ rightClass->second, leftClass->second }); it != table.end())
				return it->second;
		}
		if (haveRight)
		{
			if (const auto it = table.find({ rightClass->second, "*" }); it != table.end())
				return it->second;
		}
		if (haveLeft)
		{
			if (const auto it = table.find({ "*", leftClass->second }); it != table.end())
				return it->second;
		}
		return defaultGap;
	}

	std::vector<SignKitGlyphName> SignKit::GetGlyphNames() const
	{
		std::vector<SignKitGlyphName> names;
		for (size_t c = 0; c < colors.size(); ++c)
		{
			const SignKitColor &color = colors[c];
			const auto table = color.present ? glyphTables.find(color.glyphs) : glyphTables.end();
			if (table == glyphTables.end())
				continue;
			for (const auto &[glyph, piece] : table->second)
			{
				const bool known = std::any_of(names.begin(), names.end(),
					[&glyph](const SignKitGlyphName &name) { return name.name == glyph; });
				if (IsKitGlyphName(glyph) && !known)
					names.push_back({ glyph, c == static_cast<size_t>(SignColor::Fixed) });
			}
		}
		return names;
	}

	SignParseOptions SignKit::GetParseOptions() const
	{
		SignParseOptions options;
		options.kitGlyphs = GetGlyphNames();
		return options;
	}

	SignKitLoadResult ParseSignKit(const std::string_view json)
	{
		try
		{
			return ParseManifest(json, "The manifest");
		}
		catch (const std::exception &e)
		{
			SignKitLoadResult result;
			result.errors.push_back(std::string("The manifest could not be read: ") + e.what());
			return result;
		}
	}

	SignKitLoadResult LoadSignKit(const std::filesystem::path &folder)
	{
		try
		{
			std::string text;
			std::string error;
			if (!VFS::ReadFile(folder / "signkit.json", text, &error))
			{
				SignKitLoadResult result;
				result.errors.push_back("signkit.json could not be read in " + VFS::ToUtf8(folder) +
					(error.empty() ? std::string() : ": " + error));
				return result;
			}
			if (text.size() >= 3 && text.compare(0, 3, "\xEF\xBB\xBF") == 0)
				text.erase(0, 3);

			SignKitLoadResult result = ParseManifest(text, "signkit.json");
			if (!result.kit)
				return result;
			result.kit->folder = folder;

			size_t missing = 0;
			for (const std::string &file : PieceFiles(*result.kit))
			{
				if (VFS::IsFile(folder / VFS::FromUtf8(file)))
					continue;
				if (++missing <= kMaxFileErrors)
					result.errors.push_back("Missing piece file: " + file);
			}
			if (missing > kMaxFileErrors)
			{
				result.errors.push_back("... and " + std::to_string(missing - kMaxFileErrors) +
					" more missing piece files");
			}
			if (!result.errors.empty())
				result.kit.reset();
			return result;
		}
		catch (const std::exception &e)
		{
			SignKitLoadResult result;
			result.errors.push_back(std::string("The sign kit could not be read: ") + e.what());
			return result;
		}
	}

	// -------------------------------------------------------
	// Layout

	namespace
	{
		/* @brief A step of a face: a piece (kit relative) or, with no piece, empty space. */
		struct Item
		{
			std::string piece;
			double width = 0.0;
		};

		std::string_view ColorWord(const SignColor color)
		{
			return kColorKeys[static_cast<size_t>(color)];
		}

		/* @brief Splits amount into pieces of a series (largest first): greedily, else the fewest whole pieces. */
		bool Split(const std::vector<SignKitPiece> &series, const double amount, std::vector<const SignKitPiece *> &out)
		{
			out.clear();
			if (amount <= kEpsilon)
				return true;
			double left = amount;
			for (const SignKitPiece &piece : series)
			{
				while (left >= piece.width - kEpsilon)
				{
					out.push_back(&piece);
					left -= piece.width;
				}
			}
			if (std::fabs(left) <= kEpsilon)
				return true;

			// Greedy left a remainder; when everything is whole units, the fewest pieces that make the amount exactly
			out.clear();
			const auto whole = [](const double v) { return std::fabs(v - std::round(v)) <= kEpsilon; };
			if (!whole(amount) || amount > 100000.0 ||
				!std::all_of(series.begin(), series.end(), [&](const SignKitPiece &p) { return whole(p.width); }))
			{
				return false;
			}
			const size_t n = static_cast<size_t>(std::lround(amount));
			std::vector<int> count(n + 1, INT_MAX);
			std::vector<size_t> from(n + 1, 0);
			count[0] = 0;
			for (size_t v = 1; v <= n; ++v)
			{
				for (size_t i = 0; i < series.size(); ++i)
				{
					const size_t w = static_cast<size_t>(std::lround(series[i].width));
					if (w > v || count[v - w] == INT_MAX || count[v - w] + 1 >= count[v])
						continue;
					count[v] = count[v - w] + 1;
					from[v] = i;
				}
			}
			if (count[n] == INT_MAX)
				return false;
			std::vector<size_t> used;
			for (size_t v = n; v > 0; v -= static_cast<size_t>(std::lround(series[from[v]].width)))
				used.push_back(from[v]);
			std::sort(used.begin(), used.end());
			for (const size_t i : used)
				out.push_back(&series[i]);
			return true;
		}

		/* @brief A number of units for a message: the shortest text that reads back as it. */
		std::string Units(const double units)
		{
			char buffer[64];
			const auto [end, ec] = Utils::FloatChars::ToChars(buffer, buffer + sizeof(buffer), units);
			return ec == std::errc() ? std::string(buffer, end) : std::string("?");
		}

		/* @brief A filler series by name; nullptr when the kit has none of that name. */
		const std::vector<SignKitPiece> *FindFillers(const SignKit &kit, const std::string &name)
		{
			const auto it = kit.fillers.find(name);
			return it == kit.fillers.end() ? nullptr : &it->second;
		}

		/* @brief Builds the items of one face: its runs with their pads, caps and glyph gaps. */
		class FaceBuilder
		{
		public:
			FaceBuilder(const SignKit &kit, const SignKitSize &size, std::vector<std::string> &errors)
				: m_Kit(kit), m_Size(size), m_Errors(errors) {}

			void Build(const SignSide &side)
			{
				const std::vector<SignRun> runs = GetSignRuns(side);
				for (size_t r = 0; r < runs.size(); ++r)
				{
					const SignRun &run = runs[r];
					const SignKitColor &color = m_Kit.colors[static_cast<size_t>(run.color)];
					if (!color.present)
					{
						Error(run.color == SignColor::Fixed ? std::string("The kit has no symbols") :
							"The kit has no " + std::string(ColorWord(run.color)) + " colour");
						return;
					}
					const bool first = r == 0;
					const bool last = r + 1 == runs.size();
					const bool nextJoins = !last && m_Kit.colors[static_cast<size_t>(runs[r + 1].color)].joinPrevious;

					double before = color.startPad;
					if (!first)
						before = color.joinPrevious ? 0.0 : color.gapBefore;
					double after = nextJoins ? 0.0 : color.gapAfter;
					if (last)
						after = !first && run.count == 1 && !m_Kit.loneEndPad ? 0.0 : color.endPad;

					Fill(color, before);
					Cap(color, color.startCap);
					Fill(color, color.innerPad);
					for (size_t g = run.first; g < run.first + run.count; ++g)
					{
						if (g > run.first)
							Fill(color, Gap(color, side.glyphs[g - 1].name, side.glyphs[g].name));
						Glyph(color, side.glyphs[g]);
					}
					Fill(color, color.innerPad);
					Cap(color, color.endCap);
					Fill(color, after);
				}
			}

			[[nodiscard]] double Width() const
			{
				double width = 0.0;
				for (const Item &item : m_Items)
					width += item.width;
				return width;
			}

			[[nodiscard]] const std::vector<Item> &Items() const { return m_Items; }

		private:
			void Error(std::string message)
			{
				if (std::find(m_Errors.begin(), m_Errors.end(), message) == m_Errors.end())
					m_Errors.push_back(std::move(message));
			}

			double Gap(const SignKitColor &color, const std::string &first, const std::string &second) const
			{
				const SignKitSpacing &spacing = color.spacing ? *color.spacing : m_Kit.spacing;
				return std::max(0.0, static_cast<double>(spacing.Gap(first, second)) + color.gapAdjust);
			}

			void Fill(const SignKitColor &color, const double amount)
			{
				if (amount <= kEpsilon)
					return;
				if (color.fillers.empty())
				{
					m_Items.push_back({ {}, amount });
					return;
				}
				std::vector<const SignKitPiece *> pieces;
				const std::vector<SignKitPiece> *series = FindFillers(m_Kit, color.fillers);
				if (!series || !Split(*series, amount, pieces))
				{
					Error("The kit's " + Quote(color.fillers) + " fillers can't make " + Units(amount) + " units");
					return;
				}
				for (const SignKitPiece *piece : pieces)
					m_Items.push_back({ Join({ m_Size.folder, color.folder, piece->piece }), piece->width });
			}

			void Cap(const SignKitColor &color, const SignKitPiece &cap)
			{
				if (!cap.piece.empty())
					m_Items.push_back({ Join({ m_Size.folder, color.folder, cap.piece }), cap.width });
			}

			void Glyph(const SignKitColor &color, const SignGlyph &glyph)
			{
				const SignKitPiece *piece = nullptr;
				if (const auto table = m_Kit.glyphTables.find(color.glyphs); table != m_Kit.glyphTables.end())
				{
					if (const auto it = table->second.find(glyph.name); it != table->second.end())
						piece = &it->second;
				}
				if (!piece)
				{
					Error(glyph.color == SignColor::Fixed ? "The kit has no " + Quote(glyph.name) + " symbol" :
						"The kit can't show " + Quote(glyph.name) + " in " + std::string(ColorWord(glyph.color)));
					return;
				}
				m_Items.push_back({ Join({ m_Size.folder, color.folder, piece->piece }),
					static_cast<double>(piece->width) + color.widthExtra });
			}

			const SignKit &m_Kit;
			const SignKitSize &m_Size;
			std::vector<std::string> &m_Errors;
			std::vector<Item> m_Items;
		};
	}

	SignKitLayout LayoutKitSign(const SignKit &kit, const SignText &text, const int sizeCode)
	{
		return LayoutKitSign(kit, text, sizeCode, SignKitLayoutOptions{});
	}

	SignKitLayout LayoutKitSign(const SignKit &kit, const SignText &text, const int sizeCode,
		const SignKitLayoutOptions &options)
	{
		SignKitLayout layout;
		if (!text.IsValid())
		{
			layout.errors.push_back(text.errors.empty() ? std::string("The sign has no glyphs") :
				"The sign text has errors: " + text.errors.front().message);
			return layout;
		}
		if (sizeCode < 1 || sizeCode > 5 || !kit.sizes[static_cast<size_t>(sizeCode - 1)].present)
		{
			layout.errors.push_back("The kit has no size " + std::to_string(sizeCode));
			return layout;
		}
		const SignKitSize &size = kit.sizes[static_cast<size_t>(sizeCode - 1)];

		FaceBuilder front(kit, size, layout.errors);
		FaceBuilder back(kit, size, layout.errors);
		front.Build(text.front);
		back.Build(text.back);
		if (!layout.errors.empty())
			return layout;

		const double total = std::max(front.Width(), back.Width());
		const double half = total * 0.5;
		const double unit = size.unit;
		const SignKitPadSide side = options.shorterFace.value_or(kit.shorterFace);
		const std::vector<SignKitPiece> *blank = FindFillers(kit, kit.blankFillers);
		if (!blank && !kit.blankFillers.empty())
			layout.errors.push_back("The kit has no " + Quote(kit.blankFillers) + " fillers");

		// The shorter face's blank, in its reading order: at its start, at its end, or around it when the size centres
		// it (the odd unit after it; a 1 unit difference goes to the kit's side)
		const auto placeFace = [&](const FaceBuilder &face, const bool isBack)
		{
			const double difference = total - face.Width();
			double lead = side == SignKitPadSide::Start ? difference : 0.0;
			if (size.centreShorterFace && difference > kEpsilon)
			{
				const double centred = std::floor(difference * 0.5 + kEpsilon);
				if (centred > kEpsilon)
					lead = centred;
			}

			std::vector<Item> items;
			const auto addBlank = [&](const double amount)
			{
				std::vector<const SignKitPiece *> pieces;
				if (amount <= kEpsilon)
					return;
				if (!blank)
					items.push_back({ {}, amount });
				else if (!Split(*blank, amount, pieces))
				{
					layout.errors.push_back("The kit's " + Quote(kit.blankFillers) + " fillers can't make " +
						Units(amount) + " units");
				}
				for (const SignKitPiece *piece : pieces)
					items.push_back({ Join({ size.folder, kit.blankFolder, piece->piece }), piece->width });
			};
			addBlank(lead);
			items.insert(items.end(), face.Items().begin(), face.Items().end());
			addBlank(difference - lead);

			double cursor = 0.0;
			for (const Item &item : items)
			{
				if (!item.piece.empty())
				{
					const double x = isBack ? half - cursor : cursor - half;
					layout.pieces.push_back({ item.piece, static_cast<float>(x * unit), isBack, SignKitPart::Face });
				}
				cursor += item.width;
			}
		};
		placeFace(front, false);
		placeFace(back, true);

		if (!kit.frameEnd.empty())
		{
			const std::string end = Join({ size.folder, kit.frameEnd });
			layout.pieces.push_back({ end, static_cast<float>(-half * unit), false, SignKitPart::Frame });
			layout.pieces.push_back({ end, static_cast<float>(half * unit), true, SignKitPart::Frame });
		}
		if (!kit.frame.empty())
		{
			std::vector<const SignKitPiece *> pieces;
			if (!Split(kit.frame, total, pieces))
				layout.errors.push_back("The kit's frame pieces can't make " + Units(total) + " units");
			double cursor = -half;
			for (const SignKitPiece *piece : pieces)
			{
				layout.pieces.push_back({ Join({ size.folder, piece->piece }), static_cast<float>(cursor * unit), false,
					SignKitPart::Frame });
				cursor += piece->width;
			}
		}

		// A guess until it is checked against X-Plane (AEP-Live places its supports as separate objects): the outer
		// supports `inset` units in from the ends of the faces, the rest spread evenly between them no more than
		// `spacing` units apart, at least minCount in all; a sign too short for two gets one in the middle
		if (kit.support.present)
		{
			const std::string piece = Join({ size.folder, kit.support.piece });
			const double span = total - 2.0 * kit.support.inset;
			if (span <= kEpsilon)
				layout.pieces.push_back({ piece, 0.0f, false, SignKitPart::Support });
			else
			{
				const int gaps = std::max(kit.support.minCount - 1,
					static_cast<int>(std::ceil(span / kit.support.spacing - kEpsilon)));
				for (int i = 0; i <= gaps; ++i)
				{
					const double x = -span * 0.5 + span * static_cast<double>(i) / static_cast<double>(gaps);
					layout.pieces.push_back({ piece, static_cast<float>(x * unit), false, SignKitPart::Support });
				}
			}
		}

		if (!layout.errors.empty())
		{
			layout.pieces.clear();
			return layout;
		}
		layout.width = static_cast<float>(total * unit);
		return layout;
	}
}

// -------------------------------------------------------
