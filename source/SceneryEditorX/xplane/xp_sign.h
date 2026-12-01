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
 * xp_sign.h
 * -------------------------------------------------------
 * Created: 28/11/2026
 * -------------------------------------------------------
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * The text of an airport sign (the text of an apt.dat row 20), described in X-Plane's Taxi-Sign Specification.
	 *
	 * Outside braces every character is a glyph. A "{...}" group holds comma separated items: a directive (@Y yellow,
	 * @R red, @L location, @B distance remaining, @@ switch to the back side), a multi-character glyph (^u ^d ^l ^r
	 * ^lu ^ru ^ld ^rd r1 r2 r3 no-entry critical safety hazard, comma for a ","), a "|" divider or a string of single
	 * characters. The colour is modal: it carries across glyphs and across the side switch. Fixed glyphs (hazard,
	 * safety, critical, no-entry) have a colour of their own.
	 *
	 * This header only depends on the standard library so sign text can be unit tested without the engine.
	 */

	/* @brief The colour a glyph is drawn in: the sign's @Y / @R / @L / @B colour, or the fixed art of a symbol. */
	enum class SignColor : uint8_t
	{
		Yellow,		/* @Y: black on yellow, directions */
		Red,		/* @R: white on red, mandatory instructions */
		Location,	/* @L: yellow on black, where the aircraft is */
		Distance,	/* @B: white on black, distance remaining */
		Fixed		/* A symbol with its own art (hazard, safety, critical, no-entry) */
	};

	/* @brief One glyph of a sign: a single character, a divider "|" or a multi-character name such as "^lu" or "r1". */
	struct SignGlyph
	{
		std::string name;							/* "A", "|", "^lu", "r1", "no-entry" ({comma} is ",") */
		SignColor color = SignColor::Yellow;
		size_t column = 0;							/* 0-based byte offset of the glyph in the sign text */
	};

	/* @brief The glyphs of one side of a sign, left to right. */
	struct SignSide
	{
		std::vector<SignGlyph> glyphs;
	};

	/* @brief A problem in the sign text. */
	struct SignError
	{
		size_t column = 0;							/* 0-based byte offset of the offending character or item */
		std::string message;
	};

	/* @brief A parsed sign: its two sides and every problem found (the parser keeps going after an error). */
	struct SignText
	{
		SignSide front;
		SignSide back;
		std::vector<SignError> errors;

		/* @brief True when the text parsed without errors and a side has glyphs (a back-only sign is valid). */
		[[nodiscard]] bool IsValid() const;
	};

	/* @brief Parses the text of an airport sign. Never throws; problems are collected in SignText::errors. */
	SignText ParseSignText(std::string_view text);

	/**
	 * A sign kit (xp_sign_kit.h) can add glyphs of its own, written like the built-in names: "{logo}". A kit glyph name
	 * is lower-case a-z, 0-9, '_' and '-', two or more characters with at least one letter (so "{12}" stays the glyphs
	 * 1 and 2), and not a built-in name (r1, no-entry, comma, ...).
	 */

	/* @brief A glyph name a sign kit adds. */
	struct SignKitGlyphName
	{
		std::string name;
		bool fixed = false;							/* Own art, no colour (like hazard); otherwise the sign's colour */
	};

	/* @brief What the parser accepts besides X-Plane's own sign text. */
	struct SignParseOptions
	{
		std::vector<SignKitGlyphName> kitGlyphs;	/* Read inside braces; names IsKitGlyphName rejects are ignored */
	};

	/* @brief True when name can be a kit glyph name (see above). */
	bool IsKitGlyphName(std::string_view name);

	/**
	 * @brief Parses sign text that may use a kit's glyphs. A listed coloured kit glyph takes the current colour, in any
	 * colour (the kit decides what it can show), and a fixed one is SignColor::Fixed with the divider rules of the
	 * built-in symbols. A kit-like name that isn't listed reads as X-Plane reads it. ParseSignText(text) is
	 * ParseSignText(text, {}).
	 */
	SignText ParseSignText(std::string_view text, const SignParseOptions &options);

	/**
	 * @brief True when the sign has no glyphs and nothing else wrong: "", "{@Y}", "{@@}" or faces edited empty. Its
	 * only errors (if any) are the parser's "empty" ones, so the edit operations still take it; any other error is not
	 * empty.
	 */
	bool IsEmptySign(const SignText &text);

	/**
	 * @brief True when both signs have the same glyphs on each face, in the same colours: different spellings of one
	 * sign ("{@Y,^l}A" and "{@Y}{^l}A"). Columns and errors don't count.
	 */
	bool SameSignGlyphs(const SignText &a, const SignText &b);

	/* @brief The size of a sign's face and housing in metres (sign sizes 1 to 5 of apt.dat row 20). */
	struct SignDimensions
	{
		float faceHeight = 0.0f;					/* Height of the legend face (the 120 px of an atlas band) */
		float faceBottom = 0.0f;					/* Height of the bottom of the face above the ground */
		float depth = 0.0f;							/* Thickness of the housing, front to back */
	};

	/* @brief The dimensions of a sign size (1 to 5); any other code takes the dimensions of size 2. */
	SignDimensions GetSignDimensions(int sizeCode);

	/* @brief A rectangle of X-Plane's sign atlas (taxi.dds) in texture coordinates; t counts up from the bottom. */
	struct SignAtlasRect
	{
		float s0 = 0.0f, t0 = 0.0f, s1 = 0.0f, t1 = 0.0f;	/* s0 < s1 and t0 < t1 */
	};

	/* @brief One textured quad of a sign face, from x0 to x1 along the face (metres, viewer's left to right). */
	struct SignQuad
	{
		float x0 = 0.0f;
		float x1 = 0.0f;
		SignAtlasRect uv;
		int glyph = -1;								/* Index into that face's glyphs; -1 for margins and fills */
	};

	/* @brief The quads of one face of a sign, left to right; they cover 0..width over the full face height. */
	struct SignFaceLayout
	{
		std::vector<SignQuad> quads;
	};

	/* @brief A laid out sign: both faces share the width of the longer side (the shorter one is centred). */
	struct SignLayout
	{
		SignFaceLayout front;
		SignFaceLayout back;
		float width = 0.0f;							/* Metres; 0 when the text is not a valid sign */
		SignDimensions dimensions;
	};

	/* @brief Lays a parsed sign out with X-Plane's glyph cells; no quads and width 0 when !text.IsValid(). */
	SignLayout LayoutSign(const SignText &text, int sizeCode);

	/* @brief The atlas rectangle of the housing art (top, bottom, ends and legs). */
	SignAtlasRect GetSignHousingRect();

	/* @brief What a sign is for, from its glyphs. */
	enum class SignKind : uint8_t
	{
		Location,		/* @L glyphs only (plus fixed symbols other than no-entry) */
		Direction,		/* Has @Y glyphs, no red ones */
		Mandatory,		/* Has @R glyphs or the no-entry symbol */
		Distance,		/* Has @B glyphs, nothing yellow or red */
		Symbols			/* Only critical, safety and hazard symbols (an empty sign too) */
	};

	/* @brief The kind of a sign. Precedence: Mandatory, Direction, Distance, Location, Symbols. */
	SignKind ClassifySign(const SignText &text);

	/**
	 * @brief The sign text of a parsed sign: ParseSignText(WriteSignText(t)) has the same glyphs; "" when empty. Kit
	 * glyphs are written in braces, so the text reads back with the same SignParseOptions.
	 */
	std::string WriteSignText(const SignText &text);

	/* @brief True when the parser accepts the glyph name (a character, "|", "^lu", "r2", "no-entry") in that colour. */
	bool CanShowGlyph(std::string_view name, SignColor color);

	/* @brief The glyph names a palette offers for a colour, in palette order. */
	std::vector<std::string> GetPaletteGlyphs(SignColor color);

	/* @brief The atlas tile of one glyph without run margins or frame ends; all zero when it cannot be shown. */
	SignAtlasRect GetGlyphAtlasRect(std::string_view name, SignColor color);

	/* @brief A run of a face: consecutive glyphs of one colour (dividers in it), or a single symbol. */
	struct SignRun
	{
		SignColor color = SignColor::Yellow;
		size_t first = 0;							/* Index of its first glyph in the face */
		size_t count = 0;
	};

	/* @brief A face's runs, left to right: each symbol (SignColor::Fixed) is a run of its own; none when empty. */
	std::vector<SignRun> GetSignRuns(const SignSide &side);

	/* @brief The outcome of a sign edit: whether the text changed, and why it was refused or what was repaired. */
	struct SignEditResult
	{
		bool changed = false;
		std::string message;		/* Refusal reason, or "Removed a divider that ..." notes; empty otherwise */
	};

	/**
	 * Sign edit operations. They only run on text without errors (otherwise: "Fix the sign text first"), leave
	 * the text untouched when they refuse, and afterwards repair the face(s) they changed: they remove dividers that
	 * became illegal there (at a face's start or end, beside another divider or a symbol, between two colours, or in a
	 * distance run) and set every surviving divider to the colour of its neighbours. InsertGlyph, RemoveGlyphs,
	 * SetGlyphColor and ClearFace repair their face, MoveGlyphs its face (both when it moves across faces), SwapFaces
	 * both; the other face stays as it was (a divider the parser accepts between two colours stays). Glyph columns
	 * are set to 0: WriteSignText is the source of truth. Index lists are sets (order and duplicates do not
	 * matter); an index out of range refuses the operation.
	 */

	/* @brief Inserts a glyph into the slot index (0..size) of a face; symbols are always SignColor::Fixed. */
	SignEditResult InsertGlyph(SignText &text, bool back, size_t index, std::string_view name, SignColor color);

	/**
	 * @brief InsertGlyph that also takes the kit glyphs the options list, as ParseSignText(text, options) reads them:
	 * a fixed one is a symbol (SignColor::Fixed), a coloured one takes the colour given, any of the four.
	 */
	SignEditResult InsertGlyph(SignText &text, bool back, size_t index, std::string_view name, SignColor color,
		const SignParseOptions &options);

	/* @brief Removes glyphs of a face. */
	SignEditResult RemoveGlyphs(SignText &text, bool back, std::vector<size_t> indices);

	/* @brief Moves glyphs (keeping order and colours) to the slot toIndex of a face, counted before the move. */
	SignEditResult MoveGlyphs(SignText &text, bool fromBack, std::vector<size_t> indices, bool toBack, size_t toIndex);

	/* @brief Recolours glyphs; symbols are skipped, and a glyph the colour can't show refuses the whole operation. */
	SignEditResult SetGlyphColor(SignText &text, bool back, std::vector<size_t> indices, SignColor color);

	/* @brief SetGlyphColor in which the coloured kit glyphs the options list take any of the four colours. */
	SignEditResult SetGlyphColor(SignText &text, bool back, std::vector<size_t> indices, SignColor color,
		const SignParseOptions &options);

	/* @brief Swaps the front and back faces. */
	SignEditResult SwapFaces(SignText &text);

	/* @brief Empties a face. */
	SignEditResult ClearFace(SignText &text, bool back);

}

// -------------------------------------------------------
