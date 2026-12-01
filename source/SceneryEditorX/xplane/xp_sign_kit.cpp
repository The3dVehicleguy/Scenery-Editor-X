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
#include "xp_obj8_writer.h"
#include "xp_text.h"
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/utils/float_chars.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <charconv>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <initializer_list>
#include <iterator>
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

		/**
		 * @brief A message's capitalised first word in lower case, to follow a colon: "The sign ..." -> "the sign ...".
		 * Words that aren't capitalised words stay ("GLOBAL_luminance", "LOD", "X-Plane"), and so does "Windows".
		 */
		std::string LowerFirst(std::string text)
		{
			const bool capitalised = text.size() >= 2 && text[0] >= 'A' && text[0] <= 'Z' && text[1] >= 'a' &&
				text[1] <= 'z';
			if (capitalised && !text.starts_with("Windows"))
				text[0] = static_cast<char>(text[0] - 'A' + 'a');
			return text;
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
				if (part.empty() || part == "." || part == "..")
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

		/**
		 * @brief Why a part of an inside path (IsInsidePath) can't be a file or folder name on every system: a Windows
		 * device name ("CON.obj"), a name ending in a dot or a space, a character Windows doesn't allow ('|', '?' ...).
		 * Empty when every part can.
		 */
		std::string PortablePathProblem(const std::string_view path)
		{
			size_t start = 0;
			while (start < path.size())
			{
				const size_t end = std::min(path.find('/', start), path.size());
				const std::string_view part = path.substr(start, end - start);
				if (const std::string why = VFS::CheckPortableName(part); !why.empty())
					return "'" + std::string(part) + "': " + why;
				start = end + 1;
			}
			return {};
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
				{
					// A kit made on Linux or macOS must also open on Windows
					if (const std::string why = PortablePathProblem(text); !why.empty())
					{
						Error(field, "can't be a file or folder name on every system: " + why);
						return false;
					}
					return true;
				}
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
				else if (IsXPlaneSignKitId(kit.id))
				{
					reader.Error("id", "must not be \"" + std::string(XPLANE_SIGN_KIT_ID) +
						"\" in any case (it names X-Plane's own signs)");
				}
				else if (const std::string why = VFS::CheckPortableName(kit.id); !why.empty())
					reader.Error("id", "can't name the kit's export folder: " + LowerFirst(why));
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
					// SignKitSpacing::Gap never looks a gap up between two classless sides: that is defaultGap
					if (listKey == "table" && row[0].get<std::string>() == "*" && row[1].get<std::string>() == "*")
					{
						reader.Error(rowField, "is [\"*\", \"*\", gap], which is never used: put that gap in " + field +
							".defaultGap");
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
				reader.Bool(*support, "merge", "support.merge", kit.support.merge);
				kit.support.present = ok;
			}
			if (const Json *pads = reader.Object(root, "pads", "pads", false))
			{
				for (const auto &[key, value] : pads->items())
				{
					const std::string field = "pads." + key;
					if (key.size() != 1 || key[0] < '1' || key[0] > '5')
						reader.Error(field, "is not a sign size (1 to 5)");
					else if (!value.is_string() || value.get<std::string>().empty())
						reader.Error(field, "must be a library path");
					else
						kit.pads[key[0] - '0'] = value.get<std::string>();
				}
			}
		}

		/* @brief The textures the kit's merged signs name, when it names them. */
		void ReadTextures(Reader &reader, const Json &root, SignKit &kit)
		{
			const Json *textures = reader.Object(root, "textures", "textures", false);
			if (!textures)
				return;
			SignKitTextures &out = kit.textures;
			bool ok = reader.Path(*textures, "day", "textures.day", out.day, true, false);
			ok = (!Reader::Find(*textures, "lit") || reader.Path(*textures, "lit", "textures.lit", out.lit, false,
				false)) && ok;
			ok = (!Reader::Find(*textures, "normal") || reader.Path(*textures, "normal", "textures.normal", out.normal,
				false, false)) && ok;
			if (Reader::Find(*textures, "normalMetalness") &&
				!reader.Bool(*textures, "normalMetalness", "textures.normalMetalness", out.normalMetalness))
			{
				ok = false;
			}
			if (out.normalMetalness && out.normal.empty())
			{
				reader.Error("textures.normalMetalness", "needs textures.normal");
				ok = false;
			}
			out.present = ok;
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
			ReadTextures(reader, root, kit);
			CheckKitGlyphs(reader, kit);
			if (result.errors.empty())
				result.kit = std::move(kit);
			return result;
		}

		/* @brief A folder of the kit for messages: 'Small/Red', or "the kit folder" for "". */
		std::string FolderText(const std::string &folder)
		{
			return folder.empty() ? std::string("the kit folder") : Quote(folder);
		}

		/**
		 * @brief Checks a parsed kit's piece files in its folder: which colours each size offers (SignKitSize::colors),
		 * that an offered colour has all its pieces there and a size that offers any colour its structural ones, that
		 * every size offers a colour and every colour is offered somewhere. Errors as LoadSignKit gives them.
		 */
		void CheckPieceFiles(SignKit &kit, const std::filesystem::path &folder, std::vector<std::string> &errors)
		{
			std::map<std::string, bool> exists;
			const auto isFile = [&](const std::string &file)
			{
				const auto [it, added] = exists.try_emplace(file, false);
				if (added)
					it->second = VFS::IsFile(folder / VFS::FromUtf8(file));
				return it->second;
			};

			std::set<std::string> required;
			std::array<bool, 5> offered = {};		// Colours offered at any size
			for (size_t s = 0; s < kit.sizes.size(); ++s)
			{
				SignKitSize &size = kit.sizes[s];
				if (!size.present)
					continue;
				bool any = false;
				for (size_t c = 0; c < kit.colors.size(); ++c)
				{
					const SignKitColor &color = kit.colors[c];
					size.colors[c] = false;
					if (!color.present)
						continue;
					// A colour is at a size when any of its glyph pieces is (an empty table: wherever its other pieces
					// are wanted); then it needs every piece there
					std::vector<std::string> glyphs;
					for (const auto &[glyph, piece] : kit.glyphTables.at(color.glyphs))
						glyphs.push_back(Join({ size.folder, color.folder, piece.piece }));
					if (!glyphs.empty() && std::none_of(glyphs.begin(), glyphs.end(), isFile))
						continue;
					size.colors[c] = true;
					offered[c] = true;
					any = true;
					required.insert(glyphs.begin(), glyphs.end());
					if (!color.fillers.empty())
					{
						for (const SignKitPiece &piece : kit.fillers.at(color.fillers))
							required.insert(Join({ size.folder, color.folder, piece.piece }));
					}
					for (const SignKitPiece *cap : { &color.startCap, &color.endCap })
					{
						if (!cap->piece.empty())
							required.insert(Join({ size.folder, color.folder, cap->piece }));
					}
				}
				if (!any)
				{
					errors.push_back("sizes." + std::to_string(s + 1) + " has none of the colours' glyph pieces (its "
						"folder is " + FolderText(size.folder) + ")");
					continue;
				}

				// What every sign of the size is built on, whatever its colours
				if (!kit.blankFillers.empty())
				{
					for (const SignKitPiece &piece : kit.fillers.at(kit.blankFillers))
						required.insert(Join({ size.folder, kit.blankFolder, piece.piece }));
				}
				for (const SignKitPiece &piece : kit.frame)
					required.insert(Join({ size.folder, piece.piece }));
				if (!kit.frameEnd.empty())
					required.insert(Join({ size.folder, kit.frameEnd }));
				if (kit.support.present)
					required.insert(Join({ size.folder, kit.support.piece }));
			}
			for (size_t c = 0; c < kit.colors.size(); ++c)
			{
				if (kit.colors[c].present && !offered[c])
				{
					errors.push_back("colors." + std::string(kColorKeys[c]) + " has its glyph pieces in no size's "
						"folder (its folder is " + FolderText(kit.colors[c].folder) + " in each)");
				}
			}

			size_t missing = 0;
			for (const std::string &file : required)
			{
				if (isFile(file))
					continue;
				if (++missing <= kMaxFileErrors)
					errors.push_back("Missing piece file: " + file);
			}
			if (missing > kMaxFileErrors)
			{
				errors.push_back("... and " + std::to_string(missing - kMaxFileErrors) +
					" more missing piece files");
			}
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

	bool SignKit::OffersColor(const int sizeCode, const SignColor color) const
	{
		const size_t c = static_cast<size_t>(color);
		if (sizeCode < 1 || sizeCode > 5 || c >= colors.size())
			return false;
		const SignKitSize &size = sizes[static_cast<size_t>(sizeCode - 1)];
		return size.present && colors[c].present && size.colors[c];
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
			CheckPieceFiles(*result.kit, folder, result.errors);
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
			int glyph = -1;				/* The face's glyph it shows; -1 for pads, caps, gaps and blanks */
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

		/* @brief A number of units for a message ("1 unit", "9 units", "2.5 units"), the number as it reads back. */
		std::string Units(const double units)
		{
			char buffer[64];
			const auto [end, ec] = Utils::FloatChars::ToChars(buffer, buffer + sizeof(buffer), units);
			const std::string number = ec == std::errc() ? std::string(buffer, end) : std::string("?");
			return number + (number == "1" ? " unit" : " units");
		}

		/* @brief Why a run of a colour the kit doesn't describe can't be laid out. */
		std::string NoColorError(const SignColor color)
		{
			return color == SignColor::Fixed ? std::string("The kit has no symbols") :
				"The kit has no " + std::string(ColorWord(color)) + " colour";
		}

		/* @brief Why a run of a colour the kit has no pieces of at a size can't be laid out. */
		std::string NoPiecesError(const SignColor color, const int sizeCode)
		{
			return (color == SignColor::Fixed ? std::string("The kit has no symbols") :
				"The kit has no " + std::string(ColorWord(color)) + " pieces") + " at size " + std::to_string(sizeCode);
		}

		/* @brief Why a glyph the colour's table lacks can't be laid out. */
		std::string NoGlyphError(const std::string_view name, const SignColor color)
		{
			return color == SignColor::Fixed ? "The kit has no " + Quote(name) + " symbol" :
				"The kit can't show " + Quote(name) + " in " + std::string(ColorWord(color));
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
			FaceBuilder(const SignKit &kit, const int sizeCode, std::vector<std::string> &errors)
				: m_Kit(kit), m_SizeCode(sizeCode), m_Size(kit.sizes[static_cast<size_t>(sizeCode - 1)]),
				m_Errors(errors) {}

			void Build(const SignSide &side)
			{
				const std::vector<SignRun> runs = GetSignRuns(side);
				for (size_t r = 0; r < runs.size(); ++r)
				{
					const SignRun &run = runs[r];
					const SignKitColor &color = m_Kit.colors[static_cast<size_t>(run.color)];
					if (!color.present)
					{
						Error(NoColorError(run.color));
						return;
					}
					if (!m_Kit.OffersColor(m_SizeCode, run.color))
					{
						Error(NoPiecesError(run.color, m_SizeCode));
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
						Glyph(color, side.glyphs[g], static_cast<int>(g));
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
					Error("The kit can't make " + Units(amount) + " from its " + Quote(color.fillers) + " fillers");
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

			void Glyph(const SignKitColor &color, const SignGlyph &glyph, const int index)
			{
				const SignKitPiece *piece = nullptr;
				if (const auto table = m_Kit.glyphTables.find(color.glyphs); table != m_Kit.glyphTables.end())
				{
					if (const auto it = table->second.find(glyph.name); it != table->second.end())
						piece = &it->second;
				}
				if (!piece)
				{
					Error(NoGlyphError(glyph.name, glyph.color));
					return;
				}
				m_Items.push_back({ Join({ m_Size.folder, color.folder, piece->piece }),
					static_cast<double>(piece->width) + color.widthExtra, index });
			}

			const SignKit &m_Kit;
			const int m_SizeCode;
			const SignKitSize &m_Size;
			std::vector<std::string> &m_Errors;
			std::vector<Item> m_Items;
		};
	}

	SignKitLayoutOptions GetSignKitLayoutOptions(const AptSign &sign)
	{
		SignKitLayoutOptions options;
		switch (sign.kitPadding)
		{
			case AptSignKitPadding::Start:
				options.shorterFace = SignKitPadSide::Start;
				break;
			case AptSignKitPadding::End:
				options.shorterFace = SignKitPadSide::End;
				break;
			case AptSignKitPadding::Default:
				break;
		}
		return options;
	}

	namespace
	{
		const char *PaddingName(const SignKitPadSide padding)
		{
			return padding == SignKitPadSide::Start ? "start" : "end";
		}
	}

	std::string KitSignKey::ToString(const std::string_view kitId) const
	{
		return std::string(kitId) + '\n' + std::to_string(size) + '\n' + PaddingName(padding) + '\n' + text;
	}

	std::string KitSignKey::GetObjectName() const
	{
		// FNV-1a 64
		uint64_t hash = 14695981039346656037ull;
		const auto add = [&hash](const std::string_view part)
		{
			for (const char c : part)
			{
				hash ^= static_cast<uint8_t>(c);
				hash *= 1099511628211ull;
			}
		};
		add(PaddingName(padding));
		add("\n");
		add(text);
		char name[48];
		std::snprintf(name, sizeof(name), "sign-%d-%016llx.obj", size, static_cast<unsigned long long>(hash));
		return name;
	}

	KitSignKey MakeKitSignKey(const SignKit &kit, const AptSign &sign, const SignText &text)
	{
		KitSignKey key;
		key.size = sign.size;
		key.padding = GetSignKitLayoutOptions(sign).shorterFace.value_or(kit.shorterFace);
		key.text = WriteSignText(text);
		return key;
	}

	SignKitLayout LayoutKitSign(const SignKit &kit, const SignText &text, const int sizeCode)
	{
		return LayoutKitSign(kit, text, sizeCode, SignKitLayoutOptions{});
	}

	std::string DescribeKitLayoutError(const std::string_view kitId, std::string message)
	{
		const std::string kit = "kit '" + std::string(kitId) + "'";
		constexpr std::string_view THE_KIT = "The kit ";
		constexpr std::string_view THE_KITS = "The kit's ";
		if (message.starts_with(THE_KIT))
			return kit + " " + message.substr(THE_KIT.size());
		if (message.starts_with(THE_KITS))
			return kit + ": its " + message.substr(THE_KITS.size());
		return kit + ": " + LowerFirst(std::move(message));
	}

	std::string DescribeKitMergeError(const std::string_view kitId, std::string error)
	{
		return "kit '" + std::string(kitId) + "': its pieces can't be merged: " + LowerFirst(std::move(error));
	}

	bool CanKitShowGlyph(const SignKit &kit, const std::string_view name, const SignColor color, const int sizeCode,
		std::string *why)
	{
		const size_t index = static_cast<size_t>(color);
		std::string reason;
		if (sizeCode < 1 || sizeCode > 5 || !kit.sizes[static_cast<size_t>(sizeCode - 1)].present)
			reason = "The kit has no size " + std::to_string(sizeCode);
		else if (index >= kit.colors.size() || !kit.colors[index].present)
			reason = NoColorError(color);
		else if (!kit.OffersColor(sizeCode, color))
			reason = NoPiecesError(color, sizeCode);
		else
		{
			const auto table = kit.glyphTables.find(kit.colors[index].glyphs);
			if (table == kit.glyphTables.end() || !table->second.contains(std::string(name)))
				reason = NoGlyphError(name, color);
		}
		if (why)
			*why = reason;
		return reason.empty();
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

		FaceBuilder front(kit, sizeCode, layout.errors);
		FaceBuilder back(kit, sizeCode, layout.errors);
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
					layout.errors.push_back("The kit can't make the shorter face's " + Units(amount) + " from its " +
						Quote(kit.blankFillers) + " fillers");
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
					layout.pieces.push_back({ item.piece, static_cast<float>(x * unit), isBack, SignKitPart::Face,
						item.glyph, static_cast<float>(item.width * unit) });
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
				layout.errors.push_back("The kit can't make the sign's " + Units(total) + " from its frame pieces");
			double cursor = -half;
			for (const SignKitPiece *piece : pieces)
			{
				layout.pieces.push_back({ Join({ size.folder, piece->piece }), static_cast<float>(cursor * unit), false,
					SignKitPart::Frame, -1, static_cast<float>(piece->width * unit) });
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

	// -------------------------------------------------------
	// Piece cache

	const Obj8Data *SignKitPieceCache::Get(const SignKit &kit, const std::string &piece, std::string *error)
	{
		try
		{
			const std::string key = VFS::PathKey(kit.folder) + '\n' + piece;
			auto it = m_Entries.find(key);
			if (it == m_Entries.end())
			{
				Entry entry;
				std::filesystem::path path;
				std::string why;
				std::string text;
				if (kit.folder.empty())
					entry.error = "The kit wasn't loaded from a folder, so its pieces can't be read";
				else if (!IsInsidePath(piece, false))
					entry.error = "The piece path " + Quote(piece) + " isn't inside the kit folder";
				else if (path = kit.folder / VFS::FromUtf8(piece); !VFS::IsFile(path))
					entry.error = "Missing piece file: " + piece;
				else if (!LoadObj8(VFS::ResolveCase(path), entry.data, &why))
					entry.error = "Piece " + Quote(piece) + " could not be read: " + why;
				else if (!WriteObj8(entry.data, text, &why))
					entry.error = "Piece " + Quote(piece) + " can't be part of a sign: " + why;
				if (!entry.error.empty())
					entry.data = Obj8Data{};
				it = m_Entries.emplace(key, std::move(entry)).first;
			}
			if (!it->second.error.empty())
			{
				if (error)
					*error = it->second.error;
				return nullptr;
			}
			return &it->second.data;
		}
		catch (const std::exception &e)
		{
			if (error)
				*error = "Piece " + Quote(piece) + " could not be read: " + e.what();
			return nullptr;
		}
	}

	void SignKitPieceCache::Clear()
	{
		m_Entries.clear();
	}

	void SignKitPieceCache::Forget(const std::filesystem::path &kitFolder)
	{
		const std::string prefix = VFS::PathKey(kitFolder) + '\n';
		for (auto it = m_Entries.lower_bound(prefix); it != m_Entries.end() && it->first.starts_with(prefix);)
			it = m_Entries.erase(it);
	}

	// -------------------------------------------------------
	// Merged sign objects

	namespace
	{
		/* @brief The shortest text that reads back as the float. */
		std::string FloatText(const float value)
		{
			char buffer[64];
			const auto [end, ec] = Utils::FloatChars::ToChars(buffer, buffer + sizeof(buffer), value);
			return ec == std::errc() ? std::string(buffer, end) : std::string("?");
		}

		/* @brief A path field of an object, with the directive that names it. */
		struct TexturePath
		{
			const char *name;
			std::string Obj8Data::*field;
		};

		constexpr TexturePath kTexturePaths[] =
		{
			{ "TEXTURE", &Obj8Data::texture }, { "TEXTURE_LIT", &Obj8Data::textureLit },
			{ "TEXTURE_NORMAL", &Obj8Data::textureNormal }, { "TEXTURE_DRAPED", &Obj8Data::textureDraped },
			{ "TEXTURE_DRAPED_NORMAL", &Obj8Data::textureDrapedNormal },
			{ "TEXTURE_MAP material_gloss", &Obj8Data::textureMaterialGloss },
			{ "TEXTURE_MAP gloss", &Obj8Data::textureGloss }, { "WEATHER", &Obj8Data::weatherMask },
			{ "DECAL_LIB", &Obj8Data::decalLibrary }, { "TEXTURE_CONTROL", &Obj8Data::textureControl },
			{ "TEXTURE_MODULATOR", &Obj8Data::textureModulator }, { "TEXTURE_TERRAIN", &Obj8Data::textureTerrain },
			{ "PARTICLE_SYSTEM", &Obj8Data::particleSystem }
		};
		constexpr size_t kTexturePathCount = std::size(kTexturePaths);

		/* @brief A piece's textures: its paths relative to the kit folder and how its maps are read. */
		struct TextureSet
		{
			std::array<std::string, kTexturePathCount> paths;	/* As the piece spells them, resolved */
			std::array<std::string, kTexturePathCount> keys;	/* Lower-case, for comparing */
			float normalRatio = 1.0f;
			bool normalFromTextureMap = false;
			bool normalMetalness = false;
			bool drapedNormalMetalness = false;
			bool normalTranslucency = false;
			std::array<float, 2> terrainScale = { 0.0f, 0.0f };

			/* @brief What differs from another set ("TEXTURE_LIT 'a.png', not 'b.png'"); empty when nothing does. */
			[[nodiscard]] std::string Difference(const TextureSet &other) const
			{
				for (size_t i = 0; i < kTexturePathCount; ++i)
				{
					if (keys[i] != other.keys[i])
					{
						const auto text = [](const std::string &path) { return path.empty() ? "none" : Quote(path); };
						return std::string(kTexturePaths[i].name) + " " + text(paths[i]) + ", not " +
							text(other.paths[i]);
					}
				}
				const auto flag = [](const bool on) { return std::string(on ? "on" : "off"); };
				if (normalRatio != other.normalRatio)
				{
					return "the TEXTURE_NORMAL ratio " + FloatText(normalRatio) + ", not " +
						FloatText(other.normalRatio);
				}
				if (normalFromTextureMap != other.normalFromTextureMap)
				{
					return std::string("the normal map as ") + (normalFromTextureMap ? "TEXTURE_MAP normal" :
						"TEXTURE_NORMAL") + ", not as " + (other.normalFromTextureMap ? "TEXTURE_MAP normal" :
						"TEXTURE_NORMAL");
				}
				if (normalMetalness != other.normalMetalness)
					return "NORMAL_METALNESS " + flag(normalMetalness) + ", not " + flag(other.normalMetalness);
				if (drapedNormalMetalness != other.drapedNormalMetalness)
				{
					return "NORMAL_METALNESS for TEXTURE_DRAPED_NORMAL " + flag(drapedNormalMetalness) + ", not " +
						flag(other.drapedNormalMetalness);
				}
				if (normalTranslucency != other.normalTranslucency)
				{
					return "NORMAL_TRANSLUCENCY " + flag(normalTranslucency) + ", not " +
						flag(other.normalTranslucency);
				}
				if (terrainScale != other.terrainScale)
				{
					return "the TEXTURE_TERRAIN scale " + FloatText(terrainScale[0]) + " " +
						FloatText(terrainScale[1]) + ", not " + FloatText(other.terrainScale[0]) + " " +
						FloatText(other.terrainScale[1]);
				}
				return {};
			}

			/* @brief Puts the set's paths and map settings on an object. */
			void Apply(Obj8Data &out) const
			{
				for (size_t i = 0; i < kTexturePathCount; ++i)
					out.*kTexturePaths[i].field = paths[i];
				out.normalRatio = normalRatio;
				out.normalFromTextureMap = normalFromTextureMap;
				out.normalMetalness = normalMetalness;
				out.drapedNormalMetalness = drapedNormalMetalness;
				out.normalTranslucency = normalTranslucency;
				out.textureTerrainScale[0] = terrainScale[0];
				out.textureTerrainScale[1] = terrainScale[1];
			}
		};

		/* @brief An object-wide setting: its text for comparing and messages, and how it is copied. */
		struct ObjectSetting
		{
			const char *name;
			std::string (*text)(const Obj8Data &);
			void (*copy)(const Obj8Data &, Obj8Data &);
		};

		std::string OnOff(const bool on)
		{
			return on ? "on" : "off";
		}

		const ObjectSetting kObjectSettings[] =
		{
			{ "GLOBAL_specular",
				[](const Obj8Data &d)
				{
					return d.hasGlobalSpecular ? FloatText(d.globalSpecular) : std::string("none");
				},
				[](const Obj8Data &from, Obj8Data &to)
				{
					to.hasGlobalSpecular = from.hasGlobalSpecular;
					to.globalSpecular = from.globalSpecular;
				} },
			{ "GLOBAL_tint",
				[](const Obj8Data &d) { return FloatText(d.globalTintAlbedo) + " " + FloatText(d.globalTintEmissive); },
				[](const Obj8Data &from, Obj8Data &to)
				{
					to.globalTintAlbedo = from.globalTintAlbedo;
					to.globalTintEmissive = from.globalTintEmissive;
				} },
			{ "GLOBAL_luminance",
				[](const Obj8Data &d) { return FloatText(d.globalLuminance); },
				[](const Obj8Data &from, Obj8Data &to) { to.globalLuminance = from.globalLuminance; } },
			{ "GLOBAL_cockpit_lit",
				[](const Obj8Data &d) { return OnOff(d.globalCockpitLit); },
				[](const Obj8Data &from, Obj8Data &to) { to.globalCockpitLit = from.globalCockpitLit; } },
			{ "TILTED",
				[](const Obj8Data &d) { return OnOff(d.tilted); },
				[](const Obj8Data &from, Obj8Data &to) { to.tilted = from.tilted; } },
			{ "ATTR_layer_group",
				[](const Obj8Data &d) { return d.layerGroup.name + " " + std::to_string(d.layerGroup.offset); },
				[](const Obj8Data &from, Obj8Data &to) { to.layerGroup = from.layerGroup; } },
			{ "ATTR_layer_group_draped",
				[](const Obj8Data &d)
				{
					return d.layerGroupDraped.name + " " + std::to_string(d.layerGroupDraped.offset);
				},
				[](const Obj8Data &from, Obj8Data &to) { to.layerGroupDraped = from.layerGroupDraped; } },
			{ "ATTR_LOD_draped",
				[](const Obj8Data &d) { return FloatText(d.lodDraped); },
				[](const Obj8Data &from, Obj8Data &to) { to.lodDraped = from.lodDraped; } },
			{ "BLEND_GLASS",
				[](const Obj8Data &d) { return OnOff(d.blendGlass); },
				[](const Obj8Data &from, Obj8Data &to) { to.blendGlass = from.blendGlass; } },
			{ "BLEND_HASH",
				[](const Obj8Data &d)
				{
					return d.blendHash ? "on " + FloatText(d.blendHashRatio) : std::string("off");
				},
				[](const Obj8Data &from, Obj8Data &to)
				{
					to.blendHash = from.blendHash;
					to.blendHashRatio = from.blendHashRatio;
				} },
			{ "SUPER_ROUGHNESS",
				[](const Obj8Data &d) { return FloatText(d.superRoughness); },
				[](const Obj8Data &from, Obj8Data &to) { to.superRoughness = from.superRoughness; } },
			{ "WEATHER_TRANSPARENT",
				[](const Obj8Data &d) { return OnOff(d.weatherTransparent); },
				[](const Obj8Data &from, Obj8Data &to) { to.weatherTransparent = from.weatherTransparent; } },
			{ "SNOW_ALBEDO_LUMA",
				[](const Obj8Data &d)
				{
					if (!d.hasSnowAlbedoLuma)
						return std::string("none");
					std::string text;
					for (const float value : d.snowAlbedoLuma)
						text += (text.empty() ? "" : " ") + FloatText(value);
					return text;
				},
				[](const Obj8Data &from, Obj8Data &to)
				{
					to.hasSnowAlbedoLuma = from.hasSnowAlbedoLuma;
					to.snowAlbedoLuma = from.snowAlbedoLuma;
				} },
		};
		constexpr size_t kObjectSettingCount = std::size(kObjectSettings);

		using SettingTexts = std::array<std::string, kObjectSettingCount>;

		/* @brief A piece of the sign, read and checked once however often it is placed. */
		struct PieceInfo
		{
			const Obj8Data *data = nullptr;
			TextureSet textures;
			SettingTexts settings;
			bool draws = false;			/* Has triangles or lights */
			bool aimedLights = false;	/* Has LIGHT_NAMED / LIGHT_PARAM lights */
		};

		/* @brief The piece's set; false and *error for a path that leaves the kit folder. */
		bool ResolveTextures(const std::string &piece, const Obj8Data &data, TextureSet &out, std::string &error)
		{
			const size_t slash = piece.rfind('/');
			const std::string folder = slash == std::string::npos ? std::string() : piece.substr(0, slash);
			for (size_t i = 0; i < kTexturePathCount; ++i)
			{
				const std::string &path = data.*kTexturePaths[i].field;
				if (path.empty())
					continue;
				bool escaped = false;
				const std::string resolved = VFS::NormalizeRelative(Join({ folder, path }), &escaped);
				if (escaped || !IsInsidePath(resolved, false))
				{
					error = "Piece " + Quote(piece) + " names " + kTexturePaths[i].name + " " + Quote(path) +
						", which isn't inside the kit folder";
					return false;
				}
				out.paths[i] = resolved;
				out.keys[i] = ToLower(resolved);
			}
			out.normalRatio = data.normalRatio;
			out.normalFromTextureMap = data.normalFromTextureMap;
			out.normalMetalness = data.normalMetalness;
			out.drapedNormalMetalness = data.drapedNormalMetalness;
			out.normalTranslucency = data.normalTranslucency;
			out.terrainScale = { data.textureTerrainScale[0], data.textureTerrainScale[1] };
			return true;
		}

		/**
		 * @brief The draw state X-Plane draws a piece's batch with: GLOBAL_no_blend and GLOBAL_shadow_blend set the
		 * whole piece's blending (as the renderer reads them, over any ATTR_*), GLOBAL_no_shadow its shadows.
		 */
		Obj8DrawState FoldGlobals(const Obj8Data &piece, Obj8DrawState state)
		{
			if (piece.hasGlobalNoBlend)
			{
				state.blend = false;
				state.shadowBlend = false;
				state.alphaCutoff = piece.globalNoBlend;
			}
			else if (piece.hasGlobalShadowBlend)
			{
				state.blend = true;
				state.shadowBlend = true;
				state.alphaCutoff = piece.globalShadowBlend;
			}
			if (piece.globalNoShadow)
				state.castShadow = false;
			return state;
		}

		/* @brief 0 - v: negates without making -0 (which reads back as 0). */
		float Negate(const float v)
		{
			return 0.0f - v;
		}

		/* @brief Index of the most common value (the first one on a tie); values.size() when there are none. */
		template<typename T, typename Equal>
		size_t MostCommon(const std::vector<const T *> &values, const Equal &equal)
		{
			size_t best = values.size();
			size_t bestCount = 0;
			for (size_t i = 0; i < values.size(); ++i)
			{
				size_t count = 0;
				for (size_t j = 0; j < values.size(); ++j)
					count += equal(*values[i], *values[j]) ? 1 : 0;
				if (count > bestCount)
				{
					best = i;
					bestCount = count;
				}
			}
			return best;
		}

		/* @brief Merges one sign; throws only what the standard library throws. */
		class SignMerger
		{
		public:
			SignMerger(const SignKit &kit, SignKitPieceCache &cache, Obj8Data &out)
				: m_Kit(kit), m_Cache(cache), m_Out(out) {}

			bool Merge(const SignKitLayout &layout, std::string &error)
			{
				if (!layout.errors.empty())
				{
					error = "The sign's layout has errors: " + LowerFirst(layout.errors.front());
					return false;
				}
				for (const SignKitPlacement &placement : layout.pieces)
				{
					if (m_Kit.support.merge || placement.part != SignKitPart::Support)
						m_Placements.push_back(&placement);
				}
				if (m_Placements.empty())
				{
					error = layout.pieces.empty() ? "The sign's layout has no pieces" :
						"The sign has no pieces but its supports, which the kit places as objects of their own";
					return false;
				}

				if (!ReadPieces(error))
					return false;
				m_Voters = Voters(m_VoterKind);
				if (!ChooseTextures(error))
					return false;
				ChooseSettings();
				if (!AddGeometry(error))
					return false;
				SetObjectGlobals();
				CheckLods();
				return true;
			}

		private:
			/* @brief Reads every distinct piece once and checks what can be checked per piece. */
			bool ReadPieces(std::string &error)
			{
				for (const SignKitPlacement *placement : m_Placements)
				{
					auto it = m_Pieces.find(placement->piece);
					if (it == m_Pieces.end())
					{
						PieceInfo info;
						info.data = m_Cache.Get(m_Kit, placement->piece, &error);
						if (!info.data)
							return false;
						const Obj8Data &data = *info.data;
						info.draws = data.GetTriangleCount() > 0 || !data.lights.empty();
						info.aimedLights = std::any_of(data.lights.begin(), data.lights.end(), [](const Obj8Light &l)
						{
							return l.kind == Obj8Light::Kind::Named || l.kind == Obj8Light::Kind::Param;
						});
						if (!m_Kit.textures.present && !ResolveTextures(placement->piece, data, info.textures, error))
							return false;
						for (size_t i = 0; i < kObjectSettingCount; ++i)
							info.settings[i] = kObjectSettings[i].text(data);
						it = m_Pieces.emplace(placement->piece, std::move(info)).first;
					}

					const PieceInfo &info = it->second;
					if (placement->back && info.aimedLights)
					{
						const auto aimed = std::find_if(info.data->lights.begin(), info.data->lights.end(),
							[](const Obj8Light &l)
							{
								return l.kind == Obj8Light::Kind::Named || l.kind == Obj8Light::Kind::Param;
							});
						error = "Piece " + Quote(placement->piece) + " is placed on the back, and its " +
							(aimed->kind == Obj8Light::Kind::Named ? "LIGHT_NAMED " : "LIGHT_PARAM ") +
							Quote(aimed->name) + " can't be turned with it (its aim, if it has one, is in its name)";
						return false;
					}
					if (info.draws)
						m_Drawing.push_back(placement);
				}
				return true;
			}

			/**
			 * @brief The pieces the vote counts, of those that draw something: the glyphs (the sign's content, whose
			 * settings its author tuned; fillers and pads may differ), else the face pieces, else all of them.
			 */
			std::vector<const SignKitPlacement *> Voters(std::string &kind) const
			{
				std::set<std::string> glyphs;
				for (const SignKitColor &color : m_Kit.colors)
				{
					const auto table = color.present ? m_Kit.glyphTables.find(color.glyphs) : m_Kit.glyphTables.end();
					if (table == m_Kit.glyphTables.end())
						continue;
					for (const SignKitSize &size : m_Kit.sizes)
					{
						if (!size.present)
							continue;
						for (const auto &[name, piece] : table->second)
							glyphs.insert(Join({ size.folder, color.folder, piece.piece }));
					}
				}

				std::vector<const SignKitPlacement *> glyphVoters;
				std::vector<const SignKitPlacement *> faceVoters;
				for (const SignKitPlacement *placement : m_Drawing)
				{
					if (placement->part != SignKitPart::Face)
						continue;
					faceVoters.push_back(placement);
					if (glyphs.contains(placement->piece))
						glyphVoters.push_back(placement);
				}
				kind = !glyphVoters.empty() ? "glyphs" : !faceVoters.empty() ? "face pieces" : "pieces";
				return !glyphVoters.empty() ? glyphVoters : !faceVoters.empty() ? faceVoters : m_Drawing;
			}

			/* @brief The kit's textures when it names them, else the one set every drawing piece must name. */
			bool ChooseTextures(std::string &error)
			{
				const SignKitTextures &kitTextures = m_Kit.textures;
				if (kitTextures.present)
				{
					m_Out.texture = kitTextures.day;
					m_Out.textureLit = kitTextures.lit;
					m_Out.textureNormal = kitTextures.normal;
					m_Out.normalMetalness = kitTextures.normalMetalness;
					return true;
				}
				if (m_Drawing.empty())
					return true;

				// The first drawing piece's set, which every other one must share
				const std::string &reference = m_Drawing.front()->piece;
				const TextureSet &set = m_Pieces.at(reference).textures;
				for (const SignKitPlacement *placement : m_Drawing)
				{
					const std::string difference = m_Pieces.at(placement->piece).textures.Difference(set);
					if (difference.empty())
						continue;
					error = "Piece " + Quote(placement->piece) + " names other textures than " + Quote(reference) +
						": " + difference;
					return false;
				}
				set.Apply(m_Out);
				return true;
			}

			/* @brief The kinds of piece a setting warning names (the order they are listed in). */
			enum PieceKind : size_t
			{
				KindGlyph,
				KindCap,
				KindFiller,
				KindBlank,
				KindFrame,
				KindSupport,
				KindCount
			};

			/**
			 * @brief What a placed piece is to the sign: a glyph, a cap, a filler of a run's pads and gaps, a blank
			 * piece of the shorter face (a filler shared with the blank is counted as blank), the frame or a support.
			 */
			PieceKind KindOf(const SignKitPlacement &placement)
			{
				if (placement.part == SignKitPart::Frame)
					return KindFrame;
				if (placement.part == SignKitPart::Support)
					return KindSupport;
				if (placement.glyph >= 0)
					return KindGlyph;
				if (m_Blanks.empty() && m_Caps.empty())
				{
					for (const SignKitSize &size : m_Kit.sizes)
					{
						if (!size.present)
							continue;
						const auto blank = m_Kit.fillers.find(m_Kit.blankFillers);
						if (blank != m_Kit.fillers.end())
						{
							for (const SignKitPiece &piece : blank->second)
								m_Blanks.insert(Join({ size.folder, m_Kit.blankFolder, piece.piece }));
						}
						for (const SignKitColor &color : m_Kit.colors)
						{
							for (const SignKitPiece *cap : { &color.startCap, &color.endCap })
							{
								if (color.present && !cap->piece.empty())
									m_Caps.insert(Join({ size.folder, color.folder, cap->piece }));
							}
						}
					}
				}
				return m_Blanks.contains(placement.piece) ? KindBlank : m_Caps.contains(placement.piece) ? KindCap :
					KindFiller;
			}

			/* @brief "its fillers", "its fillers and blank pieces", "its caps, fillers and frame pieces". */
			static std::string KindList(const std::array<bool, KindCount> &kinds)
			{
				static constexpr std::array<std::string_view, KindCount> NAMES = { "other glyphs", "caps", "fillers",
					"blank pieces", "frame pieces", "supports" };
				std::vector<std::string_view> named;
				for (size_t k = 0; k < KindCount; ++k)
				{
					if (kinds[k])
						named.push_back(NAMES[k]);
				}
				std::string text = "its";
				for (size_t i = 0; i < named.size(); ++i)
					text += std::string(i == 0 ? " " : i + 1 == named.size() ? " and " : ", ") + std::string(named[i]);
				return text;
			}

			/**
			 * @brief Each object setting from the voters' vote; a warning for each that other pieces differ in, naming
			 * each other value with the kinds of piece that have it (the same words on every sign of the kit).
			 */
			void ChooseSettings()
			{
				if (m_Drawing.empty())
					return;
				std::vector<const SettingTexts *> texts;
				for (const SignKitPlacement *placement : m_Voters)
					texts.push_back(&m_Pieces.at(placement->piece).settings);

				for (size_t s = 0; s < kObjectSettingCount; ++s)
				{
					const size_t chosen = MostCommon(texts, [s](const SettingTexts &a, const SettingTexts &b)
					{
						return a[s] == b[s];
					});
					const PieceInfo &from = m_Pieces.at(m_Voters[chosen]->piece);
					kObjectSettings[s].copy(*from.data, m_Out);

					// The other values, in the order the layout brings them, and the kinds of piece with each
					std::vector<std::pair<std::string, std::array<bool, KindCount>>> others;
					for (const SignKitPlacement *placement : m_Drawing)
					{
						const std::string &value = m_Pieces.at(placement->piece).settings[s];
						if (value == from.settings[s])
							continue;
						auto it = std::find_if(others.begin(), others.end(),
							[&value](const auto &other) { return other.first == value; });
						if (it == others.end())
						{
							others.emplace_back(value, std::array<bool, KindCount>{});
							it = std::prev(others.end());
						}
						it->second[KindOf(*placement)] = true;
					}
					if (others.empty())
						continue;
					std::string warning = std::string(kObjectSettings[s].name) + " " + from.settings[s] +
						" for the whole sign (most of its " + m_VoterKind + " have it)";
					for (size_t i = 0; i < others.size(); ++i)
					{
						warning += std::string(i == 0 ? ", not " : ", nor ") + others[i].first + " as " +
							KindList(others[i].second) + " have";
					}
					m_Out.warnings.push_back(std::move(warning));
				}
			}

			/* @brief The object's LOD with the piece's LOD's distances (added the first time); -1 stays -1. */
			int MapLod(const Obj8Data &piece, const int lod)
			{
				if (lod < 0 || lod >= static_cast<int>(piece.lods.size()))
				{
					m_Unlodded = true;
					return -1;
				}
				const Obj8Lod &from = piece.lods[static_cast<size_t>(lod)];
				for (size_t i = 0; i < m_Out.lods.size(); ++i)
				{
					const Obj8Lod &existing = m_Out.lods[i];
					if (existing.nearDistance == from.nearDistance && existing.farDistance == from.farDistance)
						return static_cast<int>(i);
				}
				Obj8Lod added;
				added.nearDistance = from.nearDistance;
				added.farDistance = from.farDistance;
				m_Out.lods.push_back(added);
				return static_cast<int>(m_Out.lods.size()) - 1;
			}

			/* @brief Every placed piece's vertices, indices (gathered per LOD and state) and lights. */
			bool AddGeometry(std::string &error)
			{
				std::vector<std::vector<uint32_t>> batchIndices;
				for (const SignKitPlacement *placement : m_Placements)
				{
					const Obj8Data &piece = *m_Pieces.at(placement->piece).data;
					const bool back = placement->back;
					const float x = placement->x;
					const size_t base = m_Out.vertices.size();
					if (base + piece.vertices.size() > static_cast<size_t>(INT_MAX))
					{
						error = "The sign has too many vertices for an OBJ8";
						return false;
					}

					for (const Obj8Vertex &v : piece.vertices)
					{
						Obj8Vertex placed = v;
						if (back)
						{
							placed.position[0] = x - v.position[0];
							placed.position[2] = Negate(v.position[2]);
							placed.normal[0] = Negate(v.normal[0]);
							placed.normal[2] = Negate(v.normal[2]);
						}
						else
							placed.position[0] = x + v.position[0];
						m_Out.vertices.push_back(placed);
					}

					for (const Obj8Batch &batch : piece.batches)
					{
						if (batch.GetIndexCount() == 0)
							continue;
						const int lod = MapLod(piece, batch.lod);
						const Obj8DrawState state = FoldGlobals(piece, batch.state);
						size_t merged = 0;
						while (merged < m_Out.batches.size() &&
							(m_Out.batches[merged].lod != lod || !(m_Out.batches[merged].state == state)))
						{
							++merged;
						}
						if (merged == m_Out.batches.size())
						{
							Obj8Batch added;
							added.lod = lod;
							added.state = state;
							m_Out.batches.push_back(std::move(added));
							batchIndices.emplace_back();
						}
						std::vector<uint32_t> &indices = batchIndices[merged];
						for (const Obj8Batch::Range &range : batch.ranges)
						{
							for (uint32_t i = range.offset; i < range.offset + range.count; ++i)
								indices.push_back(static_cast<uint32_t>(base + piece.indices[i]));
						}
					}

					for (const Obj8Light &light : piece.lights)
					{
						Obj8Light placed = light;
						placed.lod = MapLod(piece, light.lod);
						placed.line = 0;
						if (back)
						{
							placed.position[0] = x - light.position[0];
							placed.position[2] = Negate(light.position[2]);
							// LIGHT_SPILL_CUSTOM r g b a size dx dy dz semi: the aim turns with the piece
							if (light.kind == Obj8Light::Kind::SpillCustom && placed.params.size() >= 8)
							{
								placed.params[5] = Negate(light.params[5]);
								placed.params[7] = Negate(light.params[7]);
							}
						}
						else
							placed.position[0] = x + light.position[0];
						m_Out.lights.push_back(std::move(placed));
					}
				}

				// Each batch's indices one range. Batches and lights grouped by LOD (outside any LOD first), as an
				// OBJ8 lists them, otherwise in the order the pieces brought them
				size_t total = 0;
				for (const std::vector<uint32_t> &indices : batchIndices)
					total += indices.size();
				if (total > static_cast<size_t>(INT_MAX))
				{
					error = "The sign has too many indices for an OBJ8";
					return false;
				}
				std::vector<size_t> order(m_Out.batches.size());
				for (size_t b = 0; b < order.size(); ++b)
					order[b] = b;
				std::stable_sort(order.begin(), order.end(),
					[this](const size_t a, const size_t b) { return m_Out.batches[a].lod < m_Out.batches[b].lod; });
				std::vector<Obj8Batch> batches;
				batches.reserve(order.size());
				m_Out.indices.reserve(total);
				for (const size_t b : order)
				{
					const std::vector<uint32_t> &indices = batchIndices[b];
					Obj8Batch &batch = batches.emplace_back(std::move(m_Out.batches[b]));
					batch.ranges.push_back({ static_cast<uint32_t>(m_Out.indices.size()),
						static_cast<uint32_t>(indices.size()) });
					m_Out.indices.insert(m_Out.indices.end(), indices.begin(), indices.end());
				}
				m_Out.batches = std::move(batches);
				std::stable_sort(m_Out.lights.begin(), m_Out.lights.end(),
					[](const Obj8Light &a, const Obj8Light &b) { return a.lod < b.lod; });
				m_Out.trisCommandCount = static_cast<uint32_t>(m_Out.batches.size());
				return true;
			}

			/* @brief The folded blending and shadows as the object's own again when every batch has them. */
			void SetObjectGlobals()
			{
				if (m_Out.batches.empty())
					return;
				const Obj8DrawState &first = m_Out.batches.front().state;
				const auto all = [this](const auto &test)
				{
					return std::all_of(m_Out.batches.begin(), m_Out.batches.end(),
						[&test](const Obj8Batch &batch) { return test(batch.state); });
				};
				if (all([&first](const Obj8DrawState &s) { return !s.blend && s.alphaCutoff == first.alphaCutoff; }))
				{
					m_Out.hasGlobalNoBlend = true;
					m_Out.globalNoBlend = first.alphaCutoff;
				}
				else if (all([&first](const Obj8DrawState &s)
				{
					return s.blend && s.shadowBlend && s.alphaCutoff == first.alphaCutoff;
				}))
				{
					m_Out.hasGlobalShadowBlend = true;
					m_Out.globalShadowBlend = first.alphaCutoff;
				}
				m_Out.globalNoShadow = all([](const Obj8DrawState &s) { return !s.castShadow; });
			}

			/* @brief Warnings for LODs X-Plane may draw otherwise than each piece alone. */
			void CheckLods()
			{
				const std::vector<Obj8Lod> &lods = m_Out.lods;
				if (lods.empty())
					return;
				if (m_Unlodded)
				{
					m_Out.warnings.push_back("Some pieces have LODs (ATTR_LOD) and some don't: the geometry and "
						"lights outside any LOD show at every distance");
				}
				if (m_Out.HasAdditiveLods())
					return;
				std::string list;
				bool overlap = false;
				for (size_t i = 0; i < lods.size(); ++i)
				{
					list += (list.empty() ? "" : ", ") + FloatText(lods[i].nearDistance) + "-" +
						FloatText(lods[i].farDistance);
					for (size_t j = i + 1; j < lods.size(); ++j)
					{
						overlap = overlap || (lods[i].nearDistance < lods[j].farDistance &&
							lods[j].nearDistance < lods[i].farDistance);
					}
				}
				if (overlap)
				{
					m_Out.warnings.push_back("The pieces' LODs overlap and don't all start at 0 (" + list +
						" m): X-Plane may not draw them as each piece alone");
				}
			}

			const SignKit &m_Kit;
			SignKitPieceCache &m_Cache;
			Obj8Data &m_Out;
			std::vector<const SignKitPlacement *> m_Placements;	/* In layout order */
			std::vector<const SignKitPlacement *> m_Drawing;	/* Those whose pieces draw something */
			std::vector<const SignKitPlacement *> m_Voters;		/* Those whose settings the object takes */
			std::string m_VoterKind;							/* What they are, for messages */
			std::map<std::string, PieceInfo> m_Pieces;
			std::set<std::string> m_Blanks;						/* The kit's blank pieces and caps (KindOf) */
			std::set<std::string> m_Caps;
			bool m_Unlodded = false;
		};
	}

	bool BuildKitSignObject(const SignKit &kit, const SignKitLayout &layout, SignKitPieceCache &cache, Obj8Data &out,
		std::string *error)
	{
		out = Obj8Data{};
		out.version = 800;
		std::string message;
		try
		{
			if (SignMerger(kit, cache, out).Merge(layout, message))
				return true;
		}
		catch (const std::exception &e)
		{
			message = std::string("The sign could not be merged: ") + e.what();
		}
		out = Obj8Data{};
		if (error)
			*error = std::move(message);
		return false;
	}

	// -------------------------------------------------------
	// Flat views

	namespace
	{
		/* @brief The LOD a piece shows up close: the one with the smallest near distance; -1 when it has none. */
		int NearestLod(const Obj8Data &piece)
		{
			int nearest = -1;
			for (size_t i = 0; i < piece.lods.size(); ++i)
			{
				if (nearest < 0 || piece.lods[i].nearDistance < piece.lods[static_cast<size_t>(nearest)].nearDistance)
					nearest = static_cast<int>(i);
			}
			return nearest;
		}

		/* @brief A rectangle grown to take in points; empty until the first. */
		struct Bounds
		{
			bool set = false;
			float x0 = 0.0f, x1 = 0.0f, y0 = 0.0f, y1 = 0.0f;

			void Add(const float x, const float y)
			{
				if (!set)
				{
					x0 = x1 = x;
					y0 = y1 = y;
					set = true;
					return;
				}
				x0 = std::min(x0, x);
				x1 = std::max(x1, x);
				y0 = std::min(y0, y);
				y1 = std::max(y1, y);
			}

			void Add(const SignKitViewTriangle &triangle)
			{
				for (int k = 0; k < 3; ++k)
					Add(triangle.x[k], triangle.y[k]);
			}
		};

		void AddUnique(std::vector<std::string> &list, std::string text)
		{
			if (std::find(list.begin(), list.end(), text) == list.end())
				list.push_back(std::move(text));
		}
	}

	SignKitElevation BuildKitSignElevation(const SignKit &kit, const SignKitLayout &layout, SignKitPieceCache &cache)
	{
		SignKitElevation elevation;
		try
		{
			if (!layout.errors.empty())
			{
				elevation.errors.push_back("The sign's layout has errors: " + LowerFirst(layout.errors.front()));
				return elevation;
			}
			if (kit.textures.present)
				elevation.texture = kit.textures.day;

			// Per placement, the y its triangles reach in the view of its own face (a glyph's art)
			std::vector<Bounds> pieceBounds(layout.pieces.size());
			for (size_t p = 0; p < layout.pieces.size(); ++p)
			{
				const SignKitPlacement &placement = layout.pieces[p];
				std::string error;
				const Obj8Data *piece = cache.Get(kit, placement.piece, &error);
				if (!piece)
				{
					AddUnique(elevation.errors, std::move(error));
					continue;
				}

				const int lod = NearestLod(*piece);
				bool drew = false;
				for (const Obj8Batch &batch : piece->batches)
				{
					if ((batch.lod != lod && batch.lod >= 0) || !batch.state.drawEnabled || batch.state.draped)
						continue;
					for (const Obj8Batch::Range &range : batch.ranges)
					{
						for (uint32_t i = range.offset; i + 2 < range.offset + range.count; i += 3)
						{
							if (i + 2 >= piece->indices.size())
								break;
							SignKitViewTriangle front;
							front.part = placement.part;
							front.glyph = placement.glyph;
							front.backPiece = placement.back;
							float z[3] = {};
							bool valid = true;
							for (int k = 0; k < 3; ++k)
							{
								const uint32_t v = piece->indices[i + static_cast<uint32_t>(k)];
								if (v >= piece->vertices.size())
								{
									valid = false;
									break;
								}
								const Obj8Vertex &vertex = piece->vertices[v];
								// Placed as LayoutKitSign says: moved along x, a back piece turned about +y
								front.x[k] = placement.back ? placement.x - vertex.position[0] :
									placement.x + vertex.position[0];
								front.y[k] = vertex.position[1];
								z[k] = placement.back ? 0.0f - vertex.position[2] : vertex.position[2];
								front.s[k] = vertex.uv[0];
								front.t[k] = vertex.uv[1];
							}
							if (!valid)
								continue;
							drew = true;

							// Clockwise in the front view faces its viewer; counter-clockwise faces the back's
							const float area = (front.x[1] - front.x[0]) * (front.y[2] - front.y[0]) -
								(front.x[2] - front.x[0]) * (front.y[1] - front.y[0]);
							if (std::fabs(area) <= 1e-12f)
								continue;	// Edge on: nothing to see from either side
							const float depth = (z[0] + z[1] + z[2]) / 3.0f;
							const bool cull = batch.state.cull;
							if (area < 0.0f || !cull)
							{
								SignKitViewTriangle shown = front;
								shown.depth = depth;
								elevation.front.triangles.push_back(shown);
								if (!placement.back)
									pieceBounds[p].Add(shown);
							}
							if (area > 0.0f || !cull)
							{
								// Seen from behind x turns over, and so does the winding: clockwise for its viewer
								SignKitViewTriangle shown = front;
								for (int k = 0; k < 3; ++k)
									shown.x[k] = 0.0f - front.x[k];
								shown.depth = 0.0f - depth;
								elevation.back.triangles.push_back(shown);
								if (placement.back)
									pieceBounds[p].Add(shown);
							}
						}
					}
				}

				// The texture: the kit's, else the first piece that draws something names it
				if (drew && elevation.texture.empty() && !kit.textures.present && !piece->texture.empty())
				{
					TextureSet set;
					std::string why;
					if (ResolveTextures(placement.piece, *piece, set, why))
						elevation.texture = set.paths[0];
				}
			}

			for (SignKitView *view : { &elevation.front, &elevation.back })
			{
				std::stable_sort(view->triangles.begin(), view->triangles.end(),
					[](const SignKitViewTriangle &a, const SignKitViewTriangle &b) { return a.depth < b.depth; });
			}

			// The faces: their pieces' widths along x, their triangles' height; the glyphs' spans within them
			Bounds faces[2];
			Bounds faceArt[2];
			for (size_t p = 0; p < layout.pieces.size(); ++p)
			{
				const SignKitPlacement &placement = layout.pieces[p];
				if (placement.part != SignKitPart::Face)
					continue;
				const int side = placement.back ? 1 : 0;
				const float x0 = placement.back ? 0.0f - placement.x : placement.x;
				faces[side].Add(x0, 0.0f);
				faces[side].Add(x0 + placement.width, 0.0f);
				if (pieceBounds[p].set)
				{
					faceArt[side].Add(pieceBounds[p].x0, pieceBounds[p].y0);
					faceArt[side].Add(pieceBounds[p].x1, pieceBounds[p].y1);
				}
			}
			for (int side = 0; side < 2; ++side)
			{
				SignKitView &view = side == 0 ? elevation.front : elevation.back;
				const Bounds &face = faces[side];
				const Bounds &art = faceArt[side];
				view.faceX0 = face.set ? face.x0 : (art.set ? art.x0 : 0.0f);
				view.faceX1 = face.set ? face.x1 : (art.set ? art.x1 : 0.0f);
				view.faceY0 = art.set ? art.y0 : 0.0f;
				view.faceY1 = art.set ? art.y1 : 0.0f;
			}
			for (size_t p = 0; p < layout.pieces.size(); ++p)
			{
				const SignKitPlacement &placement = layout.pieces[p];
				if (placement.part != SignKitPart::Face || placement.glyph < 0)
					continue;
				SignKitView &view = placement.back ? elevation.back : elevation.front;
				SignKitGlyphSpan span;
				span.glyph = static_cast<size_t>(placement.glyph);
				span.x0 = placement.back ? 0.0f - placement.x : placement.x;
				span.x1 = span.x0 + placement.width;
				span.y0 = pieceBounds[p].set ? pieceBounds[p].y0 : view.faceY0;
				span.y1 = pieceBounds[p].set ? pieceBounds[p].y1 : view.faceY1;
				view.glyphs.push_back(span);
			}
			for (SignKitView *view : { &elevation.front, &elevation.back })
			{
				std::stable_sort(view->glyphs.begin(), view->glyphs.end(),
					[](const SignKitGlyphSpan &a, const SignKitGlyphSpan &b) { return a.x0 < b.x0; });
			}

			Bounds all;
			for (const SignKitView *view : { &elevation.front, &elevation.back })
			{
				for (const SignKitViewTriangle &triangle : view->triangles)
					all.Add(triangle);
			}
			if (all.set)
			{
				elevation.minX = all.x0;
				elevation.maxX = all.x1;
				elevation.minY = all.y0;
				elevation.maxY = all.y1;
			}
		}
		catch (const std::exception &e)
		{
			elevation = SignKitElevation{};
			elevation.errors.push_back(std::string("The sign's views could not be made: ") + e.what());
		}
		return elevation;
	}
}

// -------------------------------------------------------
