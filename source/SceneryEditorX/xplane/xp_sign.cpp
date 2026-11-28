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
#include <array>
#include <cstring>
#include <utility>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace
	{
		constexpr size_t npos = std::string_view::npos;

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
			while (used < length && pos + used < text.size() && (static_cast<unsigned char>(text[pos + used]) & 0xC0) == 0x80)
				++used;
			return used;
		}

		/* @brief One parse: fills the sign and keeps the modal state (side, colour). */
		class Parser
		{
		public:
			explicit Parser(SignText &sign) : m_Sign(sign) {}

			void Run(const std::string_view text)
			{
				if (text.empty())
				{
					Error(0, "Sign text is empty");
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
					Error(0, "The sign has no glyphs");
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
					AddGlyph(std::string(item), Colour(column), column);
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

			void AddGlyph(std::string name, const SignColor color, const size_t column)
			{
				SignSide &side = m_OnBack ? m_Sign.back : m_Sign.front;
				side.glyphs.push_back({ std::move(name), color, column });
			}

			/* @brief Handles the character at text[pos] (columnBase is the column of text[0]); returns the bytes used. */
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
					Error(column, std::string("'") + c + "' is not allowed on a distance-remaining sign (@B takes 0-9)");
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
			bool m_OnBack = false;
			bool m_HaveColour = false;
			SignColor m_Colour = SignColor::Yellow;
			bool m_ReportedNoColour[2] = { false, false };
		};
	}

	bool SignText::IsValid() const
	{
		return errors.empty() && (!front.glyphs.empty() || !back.glyphs.empty());
	}

	SignText ParseSignText(const std::string_view text)
	{
		SignText sign;
		Parser(sign).Run(text);
		return sign;
	}

}

// -------------------------------------------------------
