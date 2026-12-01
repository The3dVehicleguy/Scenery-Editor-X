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
 * xp_sign.cpp
 * -------------------------------------------------------
 * Created: 28/11/2026
 * -------------------------------------------------------
 */
#include "xp_sign.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <utility>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace
	{
		constexpr size_t npos = std::string_view::npos;

		/* @brief The errors of a sign with nothing on it; edits accept them (an empty sign is editable). */
		constexpr std::string_view kEmptyTextError = "Sign text is empty";
		constexpr std::string_view kNoGlyphsError = "The sign has no glyphs";

		/* @brief Multi-character glyph names that take the current colour. */
		constexpr std::array<std::string_view, 11> kColouredNames =
		{
			"^u", "^d", "^l", "^r", "^lu", "^ru", "^ld", "^rd", "r1", "r2", "r3"
		};

		/* @brief Glyph names with art of their own: they need no colour and do not change it. */
		constexpr std::array<std::string_view, 4> kFixedNames = { "no-entry", "critical", "safety", "hazard" };

		template <size_t N>
		bool Contains(const std::array<std::string_view, N> &names, const std::string_view name)
		{
			for (const std::string_view candidate : names)
			{
				if (candidate == name)
					return true;
			}
			return false;
		}

		bool IsWhitespace(const char c)
		{
			return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
		}

		bool IsDigit(const char c)
		{
			return c >= '0' && c <= '9';
		}

		bool IsUpper(const char c)
		{
			return c >= 'A' && c <= 'Z';
		}

		/* @brief Characters a sign can show as themselves: A-Z 0-9 - * . , / _ */
		bool IsGlyphCharacter(const char c)
		{
			return IsUpper(c) || IsDigit(c) || (c != '\0' && std::strchr("-*.,/_", c) != nullptr);
		}

		/* @brief The bytes of the UTF-8 sequence starting at text[pos] (1 for ASCII and for stray bytes). */
		size_t CharacterLength(const std::string_view text, const size_t pos)
		{
			const unsigned char lead = static_cast<unsigned char>(text[pos]);
			size_t length = 1;
			if (lead >= 0xF0)
				length = 4;
			else if (lead >= 0xE0)
				length = 3;
			else if (lead >= 0xC0)
				length = 2;
			size_t used = 1;
			while (used < length && pos + used < text.size()
				&& (static_cast<unsigned char>(text[pos + used]) & 0xC0) == 0x80)
			{
				++used;
			}
			return used;
		}

		/* @brief The kit glyph named name in the options; nullptr when it isn't one. */
		const SignKitGlyphName *FindKitGlyph(const SignParseOptions &options, const std::string_view name)
		{
			for (const SignKitGlyphName &glyph : options.kitGlyphs)
			{
				if (glyph.name == name && IsKitGlyphName(glyph.name))
					return &glyph;
			}
			return nullptr;
		}

		/* @brief One parse: fills the sign and keeps the modal state (side, colour). */
		class Parser
		{
		public:
			Parser(SignText &sign, const SignParseOptions &options) : m_Sign(sign), m_Options(options) {}

			void Run(const std::string_view text)
			{
				if (text.empty())
				{
					Error(0, std::string(kEmptyTextError));
					return;
				}

				size_t pos = 0;
				while (pos < text.size())
				{
					if (text[pos] == '{')
					{
						pos = ParseGroup(text, pos);
						if (pos == npos)
							break;
					}
					else if (text[pos] == '}')
					{
						Error(pos, "Unexpected }");
						++pos;
					}
					else
						pos += AddCharacter(text, pos, 0);
				}

				CheckDividers(m_Sign.front);
				CheckDividers(m_Sign.back);
				if (m_Sign.errors.empty() && m_Sign.front.glyphs.empty() && m_Sign.back.glyphs.empty())
					Error(0, std::string(kNoGlyphsError));
			}

		private:
			void Error(const size_t column, std::string message)
			{
				m_Sign.errors.push_back({ column, std::move(message) });
			}

			/* @brief Parses the group opening at text[open]; returns the position after it, or npos to stop parsing. */
			size_t ParseGroup(const std::string_view text, const size_t open)
			{
				size_t close = open + 1;
				while (close < text.size() && text[close] != '}')
				{
					if (text[close] == '{')
						return SkipNested(text, open, close);
					++close;
				}
				if (close >= text.size())
				{
					Error(open, "Unclosed {");
					return npos;
				}
				if (close == open + 1)
				{
					Error(open, "Empty {}");
					return close + 1;
				}

				size_t itemStart = open + 1;
				for (size_t i = open + 1; i <= close; ++i)
				{
					if (i != close && text[i] != ',')
						continue;
					if (i == itemStart)
						Error(i, "Empty item between commas");
					else
						ParseItem(text.substr(itemStart, i - itemStart), itemStart);
					itemStart = i + 1;
				}
				return close + 1;
			}

			/* @brief Reports the "{" at nested inside the group opened at open and skips past both groups. */
			size_t SkipNested(const std::string_view text, const size_t open, const size_t nested)
			{
				Error(nested, "Nested {");
				size_t depth = 2;
				size_t pos = nested + 1;
				while (pos < text.size() && depth > 0)
				{
					if (text[pos] == '{')
						++depth;
					else if (text[pos] == '}')
						--depth;
					++pos;
				}
				if (depth > 0)
				{
					Error(open, "Unclosed {");
					return npos;
				}
				return pos;
			}

			/* @brief One comma separated item of a group. */
			void ParseItem(const std::string_view item, const size_t column)
			{
				if (item[0] == '@')
					ParseDirective(item, column);
				else if (item == "comma")
					AddCharacter(",", 0, column);
				else if (Contains(kFixedNames, item))
					AddGlyph(std::string(item), SignColor::Fixed, column);
				else if (Contains(kColouredNames, item))
					AddColouredGlyph(item, column);
				else if (const SignKitGlyphName *kit = FindKitGlyph(m_Options, item))
					AddKitGlyph(*kit, column);
				else if (item[0] == '^')
					Error(column, "Unknown glyph '" + std::string(item) + "'");
				else
				{
					for (size_t i = 0; i < item.size();)
						i += AddCharacter(item, i, column);
				}
			}

			void ParseDirective(const std::string_view item, const size_t column)
			{
				if (item == "@Y")
					SetColour(SignColor::Yellow);
				else if (item == "@R")
					SetColour(SignColor::Red);
				else if (item == "@L")
					SetColour(SignColor::Location);
				else if (item == "@B")
					SetColour(SignColor::Distance);
				else if (item == "@@")
				{
					if (m_OnBack)
						Error(column, "The back side is already started");
					m_OnBack = true;
				}
				else
					Error(column, "Unknown directive '" + std::string(item) + "'");
			}

			void SetColour(const SignColor color)
			{
				m_HaveColour = true;
				m_Colour = color;
			}

			/* @brief The colour a glyph at column takes; a glyph before any colour is reported once per side. */
			SignColor Colour(const size_t column)
			{
				if (!m_HaveColour)
				{
					bool &reported = m_ReportedNoColour[m_OnBack ? 1 : 0];
					if (!reported)
						Error(column, "Glyph before a colour (@Y, @R, @L or @B)");
					reported = true;
				}
				return m_Colour;
			}

			/* @brief An arrow or roman numeral; location (@L) and distance (@B) signs have no cell for them. */
			void AddColouredGlyph(const std::string_view item, const size_t column)
			{
				const SignColor color = Colour(column);
				if (m_HaveColour && m_Colour == SignColor::Location)
					Error(column, "'" + std::string(item)
						+ "' is not allowed on a location sign (@L takes A-Z and 0-9)");
				else if (m_HaveColour && m_Colour == SignColor::Distance)
					Error(column, "'" + std::string(item)
						+ "' is not allowed on a distance-remaining sign (@B takes 0-9)");
				else
					AddGlyph(std::string(item), color, column);
			}

			/* @brief A kit glyph: a fixed one has its own art, a coloured one takes any colour (the kit decides). */
			void AddKitGlyph(const SignKitGlyphName &glyph, const size_t column)
			{
				AddGlyph(glyph.name, glyph.fixed ? SignColor::Fixed : Colour(column), column);
			}

			void AddGlyph(std::string name, const SignColor color, const size_t column)
			{
				SignSide &side = m_OnBack ? m_Sign.back : m_Sign.front;
				side.glyphs.push_back({ std::move(name), color, column });
			}

			/* @brief Handles text[pos] (columnBase is the column of text[0]); returns the bytes used. */
			size_t AddCharacter(const std::string_view text, const size_t pos, const size_t columnBase)
			{
				const size_t column = columnBase + pos;
				const char c = text[pos];

				if (c == '|')
				{
					AddDivider(column);
					return 1;
				}
				if (IsWhitespace(c))
				{
					Error(column, "Whitespace is not allowed");
					return 1;
				}
				if (!IsGlyphCharacter(c))
				{
					const size_t length = CharacterLength(text, pos);
					Error(column, "Unsupported character '" + std::string(text.substr(pos, length)) + "'");
					return length;
				}

				const SignColor color = Colour(column);
				if (m_HaveColour && m_Colour == SignColor::Location && !IsUpper(c) && !IsDigit(c))
					Error(column, std::string("'") + c + "' is not allowed on a location sign (@L takes A-Z and 0-9)");
				else if (m_HaveColour && m_Colour == SignColor::Distance && !IsDigit(c))
					Error(column, std::string("'") + c
						+ "' is not allowed on a distance-remaining sign (@B takes 0-9)");
				else
					AddGlyph(std::string(1, c), color, column);
				return 1;
			}

			/* @brief A divider; on a distance-remaining sign (@B) it is dropped without an error. */
			void AddDivider(const size_t column)
			{
				const SignColor color = Colour(column);
				if (m_HaveColour && m_Colour == SignColor::Distance)
					return;
				AddGlyph("|", color, column);
			}

			/* @brief The divider rules of one side, checked once it is parsed. */
			void CheckDividers(const SignSide &side)
			{
				const std::vector<SignGlyph> &glyphs = side.glyphs;
				for (size_t i = 0; i < glyphs.size(); ++i)
				{
					if (glyphs[i].name != "|")
						continue;
					const size_t column = glyphs[i].column;
					const SignGlyph *previous = i > 0 ? &glyphs[i - 1] : nullptr;
					const SignGlyph *next = i + 1 < glyphs.size() ? &glyphs[i + 1] : nullptr;

					if (!previous)
						Error(column, "Divider at the start of a side");
					else if (!next)
						Error(column, "Divider at the end of a side");
					else if (previous->name == "|")
						Error(column, "Two dividers in a row");
					else if (previous->color == SignColor::Fixed || next->color == SignColor::Fixed)
						Error(column, "Divider next to a fixed glyph");
					else if (next->name != "|" && glyphs[i].color != next->color)
						Error(column, "Divider between different colours");
				}
			}

			SignText &m_Sign;
			const SignParseOptions &m_Options;
			bool m_OnBack = false;
			bool m_HaveColour = false;
			SignColor m_Colour = SignColor::Yellow;
			bool m_ReportedNoColour[2] = { false, false };
		};
	}

	bool IsEmptySign(const SignText &text)
	{
		if (!text.front.glyphs.empty() || !text.back.glyphs.empty())
			return false;
		for (const SignError &error : text.errors)
		{
			if (error.message != kEmptyTextError && error.message != kNoGlyphsError)
				return false;
		}
		return true;
	}

	bool SameSignGlyphs(const SignText &a, const SignText &b)
	{
		const auto sameSide = [](const SignSide &x, const SignSide &y)
		{
			return std::equal(x.glyphs.begin(), x.glyphs.end(), y.glyphs.begin(), y.glyphs.end(),
				[](const SignGlyph &g, const SignGlyph &h) { return g.name == h.name && g.color == h.color; });
		};
		return sameSide(a.front, b.front) && sameSide(a.back, b.back);
	}

	bool SignText::IsValid() const
	{
		return errors.empty() && (!front.glyphs.empty() || !back.glyphs.empty());
	}

	bool IsKitGlyphName(const std::string_view name)
	{
		if (name.size() < 2 || name == "comma" || Contains(kColouredNames, name) || Contains(kFixedNames, name))
			return false;
		bool letter = false;
		for (const char c : name)
		{
			const bool lower = c >= 'a' && c <= 'z';
			if (!lower && !IsDigit(c) && c != '_' && c != '-')
				return false;
			letter = letter || lower;
		}
		return letter;
	}

	SignText ParseSignText(const std::string_view text)
	{
		return ParseSignText(text, SignParseOptions{});
	}

	SignText ParseSignText(const std::string_view text, const SignParseOptions &options)
	{
		SignText sign;
		Parser(sign, options).Run(text);
		return sign;
	}

	// -------------------------------------------------------
	// Layout. Pixel numbers were measured from X-Plane 12.4.4's Resources/bitmaps/runways/taxi.dds (2048 x 1024).
	// Every face band is 120 px high: rows band+4 .. band+124 of the atlas.

	namespace
	{
		constexpr float kAtlasWidth = 2048.0f;
		constexpr float kAtlasHeight = 1024.0f;
		constexpr int kBandTop = 4;						/* First row of a face inside its 128 px band */
		constexpr int kFaceRows = 120;
		constexpr float kRunMargin = 24.0f;				/* Blank at both ends of a yellow, red or distance run */
		constexpr float kUnderscoreWidth = 56.0f;

		constexpr int kYellowBand = 128;				/* The second row of the yellow cells: dividers, '_' */
		constexpr int kRedOffset = 256;
		constexpr int kLocationBand = 512;
		constexpr int kDistanceBand = 768;
		constexpr int kFixedBand = 896;

		constexpr std::string_view kLocationIndex = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
		constexpr std::string_view kDistanceIndex = "1234567890";

		/* @brief A glyph cell of the yellow / red band: x range in pixels and its row (0 or 1) of the band pair. */
		struct GlyphCell
		{
			std::string_view name;
			int x0;
			int x1;
			int row;
		};

		constexpr GlyphCell kGlyphCells[] =
		{
			{ "0", 60, 144, 0 }, { "1", 144, 200, 0 }, { "2", 200, 281, 0 }, { "3", 281, 354, 0 },
			{ "4", 354, 432, 0 }, { "5", 432, 508, 0 }, { "6", 508, 584, 0 }, { "7", 584, 660, 0 },
			{ "8", 660, 736, 0 }, { "9", 736, 811, 0 }, { "A", 811, 898, 0 }, { "B", 898, 974, 0 },
			{ "C", 974, 1048, 0 }, { "D", 1048, 1125, 0 }, { "E", 1125, 1200, 0 }, { "F", 1200, 1275, 0 },
			{ "G", 1275, 1352, 0 }, { "H", 1352, 1430, 0 }, { "I", 1430, 1477, 0 }, { "J", 1477, 1554, 0 },
			{ "K", 1554, 1632, 0 }, { "L", 1632, 1708, 0 }, { "M", 1708, 1798, 0 }, { "N", 1798, 1884, 0 },
			{ "O", 1884, 1968, 0 }, { "P", 1968, 2048, 0 },
			{ "Q", 2, 86, 1 }, { "R", 86, 165, 1 }, { "S", 165, 242, 1 }, { "T", 242, 317, 1 },
			{ "U", 317, 397, 1 }, { "V", 397, 477, 1 }, { "W", 477, 564, 1 }, { "X", 564, 637, 1 },
			{ "Y", 637, 718, 1 }, { "Z", 718, 792, 1 }, { "-", 792, 849, 1 }, { "*", 849, 900, 1 },
			{ "^l", 900, 980, 1 }, { "^r", 980, 1060, 1 }, { "^u", 1060, 1132, 1 }, { "^d", 1132, 1208, 1 },
			{ "^ld", 1208, 1284, 1 }, { "^rd", 1284, 1360, 1 }, { "^lu", 1360, 1436, 1 }, { "^ru", 1436, 1511, 1 },
			{ ".", 1511, 1556, 1 }, { ",", 1556, 1601, 1 }, { "/", 1601, 1674, 1 }
		};

		/* @brief The roman numeral I (r1, r2, r3 draw it once to three times) in row 1 of the yellow / red band. */
		constexpr int kRomanX0 = 1674;
		constexpr int kRomanX1 = 1738;
		constexpr int kRomanOverlap = 15;				/* Neighbouring numerals share their bars: 15 px are cropped */

		/* @brief The blank background of a yellow / red run (margins, '_') in row 1 and of a distance run. */
		constexpr int kBlankX0 = 1800;
		constexpr int kBlankDistanceX0 = 1796;

		/* @brief The dark slice of row 1 of the yellow band every divider uses, whatever its colour. */
		constexpr int kDividerX0 = 1764;
		constexpr int kDividerX1 = 1780;

		/* @brief A fixed glyph: name and x range in the fixed band. */
		struct FixedCell
		{
			std::string_view name;
			int x0;
			int x1;
		};

		constexpr FixedCell kFixedCells[] =
		{
			{ "hazard", 1156, 1404 }, { "safety", 1412, 1660 }, { "critical", 1668, 1916 }, { "no-entry", 1924, 2044 }
		};

		constexpr int kHousingX0 = 256;					/* Housing top, bottom, ends and legs */
		constexpr int kHousingX1 = 640;
		constexpr int kFillX0 = 640;					/* The dark panel behind a face that has no glyphs */
		constexpr int kFillX1 = 1024;

		/* @brief The atlas rectangle of pixels [x0, x1) of the face band whose top row is band. */
		SignAtlasRect AtlasRect(const float x0, const float x1, const int band)
		{
			SignAtlasRect rect;
			rect.s0 = x0 / kAtlasWidth;
			rect.s1 = x1 / kAtlasWidth;
			rect.t0 = 1.0f - static_cast<float>(band + kBandTop + kFaceRows) / kAtlasHeight;
			rect.t1 = 1.0f - static_cast<float>(band + kBandTop) / kAtlasHeight;
			return rect;
		}

		/* @brief The x of the blank background of a run's colour and its band. */
		void Blank(const SignColor color, float &x0, int &band)
		{
			if (color == SignColor::Distance)
			{
				x0 = static_cast<float>(kBlankDistanceX0);
				band = kDistanceBand;
			}
			else
			{
				x0 = static_cast<float>(kBlankX0);
				band = kYellowBand + (color == SignColor::Red ? kRedOffset : 0);
			}
		}

		/* @brief A quad of the layout while its width is still counted in atlas pixels. */
		struct PixelQuad
		{
			float width = 0.0f;
			SignAtlasRect uv;
			int glyph = -1;									/* Index in the side's glyphs, -1 for margins */
		};

		/* @brief Builds the pixel quads of one side. */
		class SideBuilder
		{
		public:
			explicit SideBuilder(std::vector<PixelQuad> &quads) : m_Quads(quads) {}

			void Build(const SignSide &side)
			{
				const std::vector<SignGlyph> &glyphs = side.glyphs;
				for (size_t begin = 0; begin < glyphs.size();)
				{
					size_t end = begin;
					while (end < glyphs.size() && glyphs[end].color == glyphs[begin].color)
						++end;
					AddRun(glyphs, begin, end);
					begin = end;
				}
			}

		private:
			void Add(const float x0, const float x1, const int band, const int glyph = -1)
			{
				m_Quads.push_back({ x1 - x0, AtlasRect(x0, x1, band), glyph });
			}

			static bool IsDivider(const SignGlyph &glyph)
			{
				return glyph.name == "|";
			}

			/* @brief Adds the glyphs [begin, end) of one colour: a run. */
			void AddRun(const std::vector<SignGlyph> &glyphs, const size_t begin, const size_t end)
			{
				switch (glyphs[begin].color)
				{
				case SignColor::Fixed:
					for (size_t i = begin; i < end; ++i)
						AddFixed(glyphs[i].name, static_cast<int>(i));
					break;
				case SignColor::Location:
					AddLocationRun(glyphs, begin, end);
					break;
				default:
					AddRuledRun(glyphs, begin, end);
					break;
				}
			}

			void AddFixed(const std::string_view name, const int glyph)
			{
				for (const FixedCell &cell : kFixedCells)
				{
					if (cell.name == name)
						Add(static_cast<float>(cell.x0), static_cast<float>(cell.x1), kFixedBand, glyph);
				}
			}

			void AddBlank(const SignColor color, const float width, const int glyph = -1)
			{
				float x0 = 0.0f;
				int band = 0;
				Blank(color, x0, band);
				Add(x0, x0 + width, band, glyph);
			}

			void AddDivider(const int glyph)
			{
				Add(static_cast<float>(kDividerX0), static_cast<float>(kDividerX1), kYellowBand, glyph);
			}

			/* @brief A yellow, red or distance run: margins at both ends, except where a divider takes their place. */
			void AddRuledRun(const std::vector<SignGlyph> &glyphs, const size_t begin, const size_t end)
			{
				const SignColor color = glyphs[begin].color;
				if (!IsDivider(glyphs[begin]))
					AddBlank(color, kRunMargin);
				for (size_t i = begin; i < end; ++i)
					AddRuledGlyph(glyphs[i], color, static_cast<int>(i));
				if (!IsDivider(glyphs[end - 1]))
					AddBlank(color, kRunMargin);
			}

			void AddRuledGlyph(const SignGlyph &glyph, const SignColor color, const int index)
			{
				const int redBand = color == SignColor::Red ? kRedOffset : 0;
				const int band = color == SignColor::Distance ? kDistanceBand : redBand;

				if (IsDivider(glyph))
					AddDivider(index);
				else if (glyph.name == "_")
					AddBlank(color, kUnderscoreWidth, index);
				else if (color == SignColor::Distance)
				{
					const size_t k = kDistanceIndex.find(glyph.name);
					if (glyph.name.size() == 1 && k != std::string_view::npos)
					{
						const float x = 512.0f + static_cast<float>(k) * 128.0f;
						Add(x + 4.0f, x + 124.0f, band, index);
					}
				}
				else if (glyph.name.size() == 2 && glyph.name[0] == 'r' && glyph.name[1] >= '1' && glyph.name[1] <= '3')
					AddRoman(glyph.name[1] - '0', color, index);
				else
				{
					for (const GlyphCell &cell : kGlyphCells)
					{
						if (cell.name == glyph.name)
						{
							Add(static_cast<float>(cell.x0), static_cast<float>(cell.x1),
								band + cell.row * kYellowBand, index);
							break;
						}
					}
				}
			}

			/* @brief r1..r3: the numeral I count times, neighbours sharing their bars (first / middle / last crops). */
			void AddRoman(const int count, const SignColor color, const int glyph)
			{
				const int band = kYellowBand + (color == SignColor::Red ? kRedOffset : 0);
				const float overlap = static_cast<float>(kRomanOverlap);
				for (int i = 0; i < count; ++i)
				{
					const float x0 = static_cast<float>(kRomanX0) + (i == 0 ? 0.0f : overlap);
					const float x1 = static_cast<float>(kRomanX1) - (i == count - 1 ? 0.0f : overlap);
					Add(x0, x1, band, glyph);
				}
			}

			/* @brief A location run: a divider splits it into frame groups, each framed like a run of its own. */
			void AddLocationRun(const std::vector<SignGlyph> &glyphs, const size_t begin, const size_t end)
			{
				size_t groupStart = begin;
				for (size_t i = begin; i <= end; ++i)
				{
					if (i < end && !IsDivider(glyphs[i]))
						continue;
					for (size_t g = groupStart; g < i; ++g)
						AddLocationGlyph(glyphs[g].name, g == groupStart, g + 1 == i, static_cast<int>(g));
					if (i < end)
						AddDivider(static_cast<int>(i));
					groupStart = i + 1;
				}
			}

			/* @brief One location glyph: a single glyph keeps both frame ends, otherwise first, middle or last. */
			void AddLocationGlyph(const std::string_view name, const bool first, const bool last, const int glyph)
			{
				const size_t i = name.size() == 1 ? kLocationIndex.find(name) : std::string_view::npos;
				if (i == std::string_view::npos)
					return;
				const float x = static_cast<float>(static_cast<int>(i % 16) * 128);
				const int band = kLocationBand + static_cast<int>(i / 16) * 128;
				Add(x + (first ? 4.0f : 12.0f), x + (last ? 124.0f : 116.0f), band, glyph);
			}

			std::vector<PixelQuad> &m_Quads;
		};

		/* @brief Turns the pixel quads of a side into a face of width totalPixels, centring the side. */
		SignFaceLayout ComposeFace(const std::vector<PixelQuad> &quads, const float totalPixels,
			const float metresPerPixel)
		{
			const SignAtlasRect fill = AtlasRect(static_cast<float>(kFillX0), static_cast<float>(kFillX1), kFixedBand);
			float sidePixels = 0.0f;
			for (const PixelQuad &quad : quads)
				sidePixels += quad.width;

			SignFaceLayout face;
			float cursor = 0.0f;
			const auto push = [&](const float widthPixels, const SignAtlasRect &uv, const int glyph = -1)
			{
				SignQuad quad;
				quad.x0 = cursor * metresPerPixel;
				cursor += widthPixels;
				quad.x1 = cursor * metresPerPixel;
				quad.uv = uv;
				quad.glyph = glyph;
				face.quads.push_back(quad);
			};

			if (quads.empty())
			{
				push(totalPixels, fill);
				return face;
			}

			const float lead = (totalPixels - sidePixels) * 0.5f;
			if (lead > 0.0f)
				push(lead, fill);
			for (const PixelQuad &quad : quads)
				push(quad.width, quad.uv, quad.glyph);
			if (lead > 0.0f)
				push(lead, fill);
			return face;
		}
	}

	SignDimensions GetSignDimensions(const int sizeCode)
	{
		struct Size
		{
			float legend;
			float faceBottom;
			float depth;
		};
		constexpr Size sizes[] =
		{
			{ 0.305f, 0.30f, 0.25f }, { 0.381f, 0.30f, 0.25f }, { 0.457f, 0.30f, 0.25f },
			{ 1.000f, 0.60f, 0.35f }, { 0.640f, 0.60f, 0.35f }
		};
		const int index = sizeCode >= 1 && sizeCode <= 5 ? sizeCode - 1 : 1;
		SignDimensions dimensions;
		dimensions.faceHeight = sizes[index].legend * 1.875f;	/* The glyphs are 64 px of the 120 px face */
		dimensions.faceBottom = sizes[index].faceBottom;
		dimensions.depth = sizes[index].depth;
		return dimensions;
	}

	SignLayout LayoutSign(const SignText &text, const int sizeCode)
	{
		SignLayout layout;
		layout.dimensions = GetSignDimensions(sizeCode);
		if (!text.IsValid())
			return layout;

		std::vector<PixelQuad> front;
		std::vector<PixelQuad> back;
		SideBuilder(front).Build(text.front);
		SideBuilder(back).Build(text.back);

		const auto widthOf = [](const std::vector<PixelQuad> &quads)
		{
			float sum = 0.0f;
			for (const PixelQuad &quad : quads)
				sum += quad.width;
			return sum;
		};
		const float totalPixels = std::max(widthOf(front), widthOf(back));
		const float metresPerPixel = layout.dimensions.faceHeight / static_cast<float>(kFaceRows);
		layout.width = totalPixels * metresPerPixel;
		layout.front = ComposeFace(front, totalPixels, metresPerPixel);
		layout.back = ComposeFace(back, totalPixels, metresPerPixel);
		return layout;
	}

	SignAtlasRect GetSignHousingRect()
	{
		return AtlasRect(static_cast<float>(kHousingX0), static_cast<float>(kHousingX1), kFixedBand);
	}

	// -------------------------------------------------------
	// Writing, palette and classification

	namespace
	{
		constexpr std::array<std::string_view, 8> kArrowNames = { "^l", "^r", "^u", "^d", "^lu", "^ru", "^ld", "^rd" };

		/* @brief The directive that sets a colour; empty for the fixed art, which has none. */
		std::string_view Directive(const SignColor color)
		{
			switch (color)
			{
			case SignColor::Yellow:		return "{@Y}";
			case SignColor::Red:		return "{@R}";
			case SignColor::Location:	return "{@L}";
			case SignColor::Distance:	return "{@B}";
			default:					return {};
			}
		}

		/* @brief Writes one side; modal is the parser's colour, restate writes the first directive even if equal. */
		void WriteSide(const SignSide &side, std::string &out, SignColor &modal, bool &haveModal, bool restate)
		{
			for (const SignGlyph &glyph : side.glyphs)
			{
				// Fixed art has no colour of its own; the parser drops dividers after @B, so none is written there
				if (glyph.color != SignColor::Fixed && !(glyph.name == "|" && glyph.color == SignColor::Distance))
				{
					if (restate || !haveModal || glyph.color != modal)
						out += Directive(glyph.color);
					modal = glyph.color;
					haveModal = true;
					restate = false;
				}

				if (glyph.name == ",")
					out += "{comma}";
				else if (glyph.name.size() > 1)
					out += "{" + glyph.name + "}";
				else
					out += glyph.name;
			}
		}

		bool IsSingle(const std::string_view name, const std::string_view set)
		{
			return name.size() == 1 && set.find(name[0]) != std::string_view::npos;
		}

		/* @brief The atlas tile of a yellow or red glyph: character, arrow, numeral, divider or the blank of '_'. */
		SignAtlasRect YellowRedRect(const std::string_view name, const SignColor color)
		{
			const int redBand = color == SignColor::Red ? kRedOffset : 0;
			if (name == "|")
				return AtlasRect(static_cast<float>(kDividerX0), static_cast<float>(kDividerX1), kYellowBand);
			if (name == "_")
			{
				float x0 = 0.0f;
				int band = 0;
				Blank(color, x0, band);
				return AtlasRect(x0, x0 + kUnderscoreWidth, band);
			}
			if (name.size() == 2 && name[0] == 'r')
				return AtlasRect(static_cast<float>(kRomanX0), static_cast<float>(kRomanX1), kYellowBand + redBand);
			for (const GlyphCell &cell : kGlyphCells)
			{
				if (cell.name == name)
				{
					return AtlasRect(static_cast<float>(cell.x0), static_cast<float>(cell.x1),
						redBand + cell.row * kYellowBand);
				}
			}
			return {};
		}
	}

	std::string WriteSignText(const SignText &text)
	{
		std::string out;
		SignColor modal = SignColor::Yellow;
		bool haveModal = false;
		WriteSide(text.front, out, modal, haveModal, false);
		if (!text.back.glyphs.empty())
		{
			out += "{@@}";
			WriteSide(text.back, out, modal, haveModal, true);
		}
		return out;
	}

	bool CanShowGlyph(const std::string_view name, const SignColor color)
	{
		if (name.empty())
			return false;
		switch (color)
		{
		case SignColor::Fixed:
			return Contains(kFixedNames, name);
		case SignColor::Location:
			return name == "|" || IsSingle(name, kLocationIndex);
		case SignColor::Distance:
			return IsSingle(name, kDistanceIndex);
		default:
			return name == "|" || Contains(kColouredNames, name) || (name.size() == 1 && IsGlyphCharacter(name[0]));
		}
	}

	std::vector<std::string> GetPaletteGlyphs(const SignColor color)
	{
		std::vector<std::string> names;
		const auto addAll = [&names](const std::string_view characters)
		{
			for (const char c : characters)
				names.emplace_back(1, c);
		};

		switch (color)
		{
		case SignColor::Fixed:
			names = { "no-entry", "critical", "safety", "hazard" };
			break;
		case SignColor::Location:
			addAll(kLocationIndex);
			names.emplace_back("|");
			break;
		case SignColor::Distance:
			addAll("0123456789");
			break;
		default:
			addAll("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-*.,/_");
			for (const std::string_view arrow : kArrowNames)
				names.emplace_back(arrow);
			names.insert(names.end(), { "r1", "r2", "r3", "|" });
			break;
		}
		return names;
	}

	SignAtlasRect GetGlyphAtlasRect(const std::string_view name, const SignColor color)
	{
		if (!CanShowGlyph(name, color))
			return {};

		switch (color)
		{
		case SignColor::Fixed:
			for (const FixedCell &cell : kFixedCells)
			{
				if (cell.name == name)
					return AtlasRect(static_cast<float>(cell.x0), static_cast<float>(cell.x1), kFixedBand);
			}
			return {};
		case SignColor::Location:
		{
			if (name == "|")
				return AtlasRect(static_cast<float>(kDividerX0), static_cast<float>(kDividerX1), kYellowBand);
			const size_t i = kLocationIndex.find(name[0]);
			const float x = static_cast<float>(static_cast<int>(i % 16) * 128);
			return AtlasRect(x + 4.0f, x + 124.0f, kLocationBand + static_cast<int>(i / 16) * 128);
		}
		case SignColor::Distance:
		{
			const float x = 512.0f + static_cast<float>(kDistanceIndex.find(name[0])) * 128.0f;
			return AtlasRect(x + 4.0f, x + 124.0f, kDistanceBand);
		}
		default:
			return YellowRedRect(name, color);
		}
	}

	std::vector<SignRun> GetSignRuns(const SignSide &side)
	{
		std::vector<SignRun> runs;
		for (size_t i = 0; i < side.glyphs.size(); ++i)
		{
			const SignColor color = side.glyphs[i].color;
			// A divider has its neighbours' colour, so it joins their run; symbols never share one
			if (!runs.empty() && color != SignColor::Fixed && runs.back().color == color)
				++runs.back().count;
			else
				runs.push_back({ color, i, 1 });
		}
		return runs;
	}

	SignKind ClassifySign(const SignText &text)
	{
		bool yellow = false;
		bool distance = false;
		bool location = false;
		for (const SignSide *side : { &text.front, &text.back })
		{
			for (const SignGlyph &glyph : side->glyphs)
			{
				if (glyph.color == SignColor::Red || glyph.name == "no-entry")
					return SignKind::Mandatory;
				yellow = yellow || glyph.color == SignColor::Yellow;
				distance = distance || glyph.color == SignColor::Distance;
				location = location || glyph.color == SignColor::Location;
			}
		}
		if (yellow)
			return SignKind::Direction;
		if (distance)
			return SignKind::Distance;
		return location ? SignKind::Location : SignKind::Symbols;
	}


	namespace
	{
		/* @brief True when the text has errors and isn't just an empty sign (IsEmptySign): edits refuse it. */
		bool NeedsFixing(const SignText &text)
		{
			return !text.errors.empty() && !IsEmptySign(text);
		}

		SignSide &FaceOf(SignText &text, const bool back)
		{
			return back ? text.back : text.front;
		}

		/* @brief The colour named in a refusal: "'^r' can't go on a location sign". */
		std::string_view ColorWord(const SignColor color)
		{
			switch (color)
			{
			case SignColor::Yellow:		return "yellow";
			case SignColor::Red:		return "red";
			case SignColor::Location:	return "location";
			case SignColor::Distance:	return "distance";
			default:					return "symbol";
			}
		}

		std::string CannotShow(const std::string_view name, const SignColor color)
		{
			std::string message = "'";
			message += name;
			message += "' can't go on a ";
			message += ColorWord(color);
			message += " sign";
			return message;
		}

		bool IsDivider(const SignGlyph &glyph)
		{
			return glyph.name == "|";
		}

		bool SameSide(const SignSide &a, const SignSide &b)
		{
			if (a.glyphs.size() != b.glyphs.size())
				return false;
			for (size_t i = 0; i < a.glyphs.size(); ++i)
			{
				if (a.glyphs[i].name != b.glyphs[i].name || a.glyphs[i].color != b.glyphs[i].color)
					return false;
			}
			return true;
		}

		/* @brief Why the divider at index can't stay (it needs plain glyphs of one colour around it); "" if it can. */
		std::string_view DividerFault(const std::vector<SignGlyph> &glyphs, const size_t index)
		{
			if (index == 0)
				return "was at the start of a face";
			if (index + 1 >= glyphs.size())
				return "was at the end of a face";
			const SignGlyph &prev = glyphs[index - 1];
			const SignGlyph &next = glyphs[index + 1];
			if (IsDivider(prev) || IsDivider(next))
				return "sat next to another divider";
			if (prev.color == SignColor::Fixed || next.color == SignColor::Fixed)
				return "sat next to a symbol";
			if (prev.color != next.color)
				return "sat between two colours";
			if (!CanShowGlyph("|", prev.color))
				return "can't show on a distance sign";
			return {};
		}

		/* @brief Removes illegal dividers (until none is left) and gives the others their neighbours' colour. */
		void RepairSide(SignSide &side, std::vector<std::string> &notes)
		{
			std::vector<SignGlyph> &glyphs = side.glyphs;
			for (size_t i = 0; i < glyphs.size();)
			{
				if (!IsDivider(glyphs[i]))
				{
					++i;
					continue;
				}
				const std::string_view fault = DividerFault(glyphs, i);
				if (fault.empty())
				{
					glyphs[i].color = glyphs[i - 1].color;
					++i;
					continue;
				}
				notes.push_back("Removed a divider that " + std::string(fault));
				glyphs.erase(glyphs.begin() + static_cast<std::ptrdiff_t>(i));
				i = i > 1 ? i - 2 : 0;		// A neighbour may have become illegal: look at them again
			}
		}

		/**
		 * @brief Repairs the faces the edit changed and commits the work copy when it differs from the text. A face
		 * the edit didn't touch stays as the parser read it (a divider it accepts between two colours stays).
		 */
		SignEditResult Commit(SignText &text, SignText &work, const bool repairFront, const bool repairBack)
		{
			std::vector<std::string> notes;
			if (repairFront)
				RepairSide(work.front, notes);
			if (repairBack)
				RepairSide(work.back, notes);
			for (SignSide *side : { &work.front, &work.back })
			{
				for (SignGlyph &glyph : side->glyphs)
					glyph.column = 0;
			}

			work.errors.clear();
			SignEditResult result;
			if (SameSide(text.front, work.front) && SameSide(text.back, work.back))
				return result;

			text = std::move(work);
			result.changed = true;
			for (const std::string &note : notes)
			{
				if (!result.message.empty())
					result.message += "; ";
				result.message += note;
			}
			return result;
		}

		SignEditResult Refuse(std::string message)
		{
			SignEditResult result;
			result.message = std::move(message);
			return result;
		}

		/* @brief Sorts the indices into a set; false (with the message) when one is out of range. */
		bool NormalizeIndices(const SignSide &side, std::vector<size_t> &indices, std::string &message)
		{
			for (const size_t index : indices)
			{
				if (index >= side.glyphs.size())
				{
					message = "No glyph at position " + std::to_string(index);
					return false;
				}
			}
			std::sort(indices.begin(), indices.end());
			indices.erase(std::unique(indices.begin(), indices.end()), indices.end());
			return true;
		}

		bool IsKnownGlyph(const std::string_view name)
		{
			return CanShowGlyph(name, SignColor::Yellow) || CanShowGlyph(name, SignColor::Fixed);
		}
	}

	SignEditResult InsertGlyph(SignText &text, const bool back, const size_t index, const std::string_view name,
		const SignColor color)
	{
		return InsertGlyph(text, back, index, name, color, SignParseOptions{});
	}

	SignEditResult InsertGlyph(SignText &text, const bool back, const size_t index, const std::string_view name,
		SignColor color, const SignParseOptions &options)
	{
		if (NeedsFixing(text))
			return Refuse("Fix the sign text first");
		const SignKitGlyphName *kitGlyph = FindKitGlyph(options, name);
		if (!kitGlyph && !IsKnownGlyph(name))
			return Refuse("Unknown glyph '" + std::string(name) + "'");

		SignText work = text;
		std::vector<SignGlyph> &glyphs = FaceOf(work, back).glyphs;
		if (index > glyphs.size())
			return Refuse("No position " + std::to_string(index) + " on that face");

		if (kitGlyph)
		{
			// The kit's glyph: its own art (a symbol), or the colour given, as the parser reads it in any colour
			if (kitGlyph->fixed)
				color = SignColor::Fixed;
			else if (color == SignColor::Fixed)
				return Refuse("'" + std::string(name) + "' needs a colour");
		}
		else if (CanShowGlyph(name, SignColor::Fixed))
		{
			color = SignColor::Fixed;
		}
		else if (name == "|")
		{
			if (index == 0 || index == glyphs.size())
				return Refuse("A divider needs a glyph on each side");
			const SignGlyph &prev = glyphs[index - 1];
			const SignGlyph &next = glyphs[index];
			if (IsDivider(prev) || IsDivider(next) || prev.color == SignColor::Fixed || next.color == SignColor::Fixed)
				return Refuse("A divider can't go next to another divider or a symbol");
			if (prev.color != next.color)
				return Refuse("A divider can't go between two colours");
			color = prev.color;
		}

		if (!kitGlyph && !CanShowGlyph(name, color))
			return Refuse(CannotShow(name, color));

		SignGlyph glyph;
		glyph.name = std::string(name);
		glyph.color = color;
		glyphs.insert(glyphs.begin() + static_cast<std::ptrdiff_t>(index), std::move(glyph));
		return Commit(text, work, !back, back);
	}

	SignEditResult RemoveGlyphs(SignText &text, const bool back, std::vector<size_t> indices)
	{
		if (NeedsFixing(text))
			return Refuse("Fix the sign text first");

		SignText work = text;
		std::vector<SignGlyph> &glyphs = FaceOf(work, back).glyphs;
		std::string message;
		if (!NormalizeIndices(FaceOf(work, back), indices, message))
			return Refuse(std::move(message));

		for (auto it = indices.rbegin(); it != indices.rend(); ++it)
			glyphs.erase(glyphs.begin() + static_cast<std::ptrdiff_t>(*it));
		return Commit(text, work, !back, back);
	}

	SignEditResult MoveGlyphs(SignText &text, const bool fromBack, std::vector<size_t> indices, const bool toBack,
		size_t toIndex)
	{
		if (NeedsFixing(text))
			return Refuse("Fix the sign text first");

		SignText work = text;
		std::vector<SignGlyph> &from = FaceOf(work, fromBack).glyphs;
		std::string message;
		if (!NormalizeIndices(FaceOf(work, fromBack), indices, message))
			return Refuse(std::move(message));
		if (toIndex > FaceOf(work, toBack).glyphs.size())
			return Refuse("No position " + std::to_string(toIndex) + " on that face");

		std::vector<SignGlyph> moved;
		for (const size_t index : indices)
			moved.push_back(from[index]);
		if (fromBack == toBack)
		{
			// The slot is counted before the move: the glyphs taken from before it close the gap
			toIndex -= static_cast<size_t>(std::count_if(indices.begin(), indices.end(),
				[toIndex](const size_t index) { return index < toIndex; }));
		}
		for (auto it = indices.rbegin(); it != indices.rend(); ++it)
			from.erase(from.begin() + static_cast<std::ptrdiff_t>(*it));

		std::vector<SignGlyph> &to = FaceOf(work, toBack).glyphs;
		to.insert(to.begin() + static_cast<std::ptrdiff_t>(toIndex), moved.begin(), moved.end());
		return Commit(text, work, !fromBack || !toBack, fromBack || toBack);
	}

	SignEditResult SetGlyphColor(SignText &text, const bool back, std::vector<size_t> indices, const SignColor color)
	{
		return SetGlyphColor(text, back, std::move(indices), color, SignParseOptions{});
	}

	SignEditResult SetGlyphColor(SignText &text, const bool back, std::vector<size_t> indices, const SignColor color,
		const SignParseOptions &options)
	{
		if (NeedsFixing(text))
			return Refuse("Fix the sign text first");

		SignText work = text;
		std::vector<SignGlyph> &glyphs = FaceOf(work, back).glyphs;
		std::string message;
		if (!NormalizeIndices(FaceOf(work, back), indices, message))
			return Refuse(std::move(message));
		if (indices.empty())
			return {};

		bool anyPlain = false;
		for (const size_t index : indices)
		{
			if (glyphs[index].color == SignColor::Fixed)
				continue;
			anyPlain = true;
			// A coloured kit glyph reads in any of the four colours (the kit decides what it can show)
			const bool kitGlyph = color != SignColor::Fixed && FindKitGlyph(options, glyphs[index].name);
			if (!kitGlyph && !CanShowGlyph(glyphs[index].name, color))
				return Refuse(CannotShow(glyphs[index].name, color));
		}
		if (!anyPlain)
			return Refuse("Symbols keep their own colours");

		for (const size_t index : indices)
		{
			if (glyphs[index].color != SignColor::Fixed)
				glyphs[index].color = color;
		}
		return Commit(text, work, !back, back);
	}

	SignEditResult SwapFaces(SignText &text)
	{
		if (NeedsFixing(text))
			return Refuse("Fix the sign text first");

		SignText work = text;
		std::swap(work.front, work.back);
		return Commit(text, work, true, true);
	}

	SignEditResult ClearFace(SignText &text, const bool back)
	{
		if (NeedsFixing(text))
			return Refuse("Fix the sign text first");

		SignText work = text;
		FaceOf(work, back).glyphs.clear();
		return Commit(text, work, !back, back);
	}

}

// -------------------------------------------------------
