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
 * sign_preview.h
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <SceneryEditorX/renderer/ui/source/imgui/imgui.h>
#include <SceneryEditorX/xplane/xp_apt.h>
#include <SceneryEditorX/xplane/xp_sign.h>
#include <SceneryEditorX/xplane/xp_sign_kit.h>

// -------------------------------------------------------

/**
 * Flat, straight-on drawings of an airport sign's faces for the SIGN EDITOR (its views, the compact inset) and anything
 * else that shows a sign in 2D (library thumbnails). Everything drawn is passed in: the parsed text, its LayoutSign
 * layout and the sign atlas's texture id for this frame (ImTextureID_Invalid draws labelled boxes instead of art). A
 * sign drawn with a sign kit is drawn from the kit's pieces instead (BuildKitSign, DrawKitSignElevation).
 */
namespace SceneryEditorX::SignPreview
{
	/* @brief The outline drawn around a view. */
	enum class Outline : uint8_t
	{
		None,
		Normal,		/* Palette::Border, 1 px */
		Active		/* Palette::Accent, 2 px at 100 % UI scale: the face being edited */
	};

	/* @brief How a face is drawn. */
	struct Options
	{
		bool back = false;						/* The back face (as its viewer sees it), else the front */
		bool inset = false;						/* Small: thinner housing and pad, no "Empty sign" text */
		float reserveTop = 0.0f;				/* Pixels of sky above the sign kept free (the compact inset) */
		float scale = 1.0f;						/* UI scale (1 at the default 15 px font) */
		std::string_view label;					/* Tag in the bottom-right corner (top-left for an inset); "" none */
		Outline outline = Outline::None;
	};

	/* @brief One glyph of the face on screen: its index in the face and its rectangle (r2 / r3 span several quads). */
	struct GlyphRect
	{
		size_t glyph = 0;
		ImVec2 min = ImVec2(0.0f, 0.0f);
		ImVec2 max = ImVec2(0.0f, 0.0f);
	};

	/* @brief Where the face landed on screen, for hit-testing (glyphs, slots between them). */
	struct FaceGeometry
	{
		bool drawn = false;						/* False when the text's errors were drawn instead of the sign */
		ImVec2 faceMin = ImVec2(0.0f, 0.0f);	/* The face (inside the housing); x of metre 0 is faceMin.x */
		ImVec2 faceMax = ImVec2(0.0f, 0.0f);
		float pixelsPerMetre = 0.0f;
		std::vector<GlyphRect> glyphs;			/* The face's glyphs left to right (empty for an empty face) */
	};

	/**
	 * @brief Draws one face as a front elevation into [min, max]: sky, ground, the pad's edge, two legs, the housing
	 * with a darker underside and the face's quads, then the label and the outline (clipped to the rectangle).
	 * Text that doesn't parse (and isn't just empty) shows its first errors instead of the sign. Both faces of a
	 * layout share its width, so the front and back views of one sign match.
	 */
	FaceGeometry DrawSignElevation(ImDrawList *draw, ImVec2 min, ImVec2 max, const XPlane::SignText &text,
		const XPlane::SignLayout &layout, ImTextureID atlas, const Options &options);

	/* @brief The first three errors ("Column N: message", N from 1) and how many more, centred in [min, max]. */
	void DrawErrors(ImDrawList *draw, ImVec2 min, ImVec2 max, const std::vector<XPlane::SignError> &errors,
		float scale);

	// Signs drawn with a sign kit -------------------------------------------------------------------------------

	/* @brief A sign as a sign kit draws it: laid out with the kit and seen straight on from both sides. */
	struct KitSign
	{
		XPlane::SignKitLayout layout;			/* LayoutKitSign with the sign's padding */
		XPlane::SignKitElevation elevation;		/* Its flat views (BuildKitSignElevation) */
		std::vector<std::string> problems;		/* Why the kit can't draw it (the viewport's words); empty if it can */
		float faceHeight = 0.0f;				/* Metres: the front face's art from bottom to top */
	};

	/**
	 * @brief Lays a sign out with a kit and makes its flat views (the SIGN EDITOR's kit preview, and the self-test's
	 * checks of it): the text as read with the kit's glyph names, the padding a sign's (AptSign::kitPadding), the
	 * pieces read through the cache. Problems are worded as the scene words them (XPlane::DescribeKitLayoutError with
	 * the kit's id).
	 */
	KitSign BuildKitSign(const XPlane::SignKit &kit, std::string_view kitId, const XPlane::SignText &text,
		int sizeCode, XPlane::AptSignKitPadding padding, XPlane::SignKitPieceCache &cache);

	/**
	 * @brief Draws one face of a kit sign as DrawSignElevation draws an atlas sign: sky, ground and the pad's edge,
	 * then the view's triangles far to near, textured with the kit's day texture (flat grey without one), standing on
	 * the pad, then the label and the outline. Both views of a sign share the scale and placement (the extent of both
	 * views), so they match. The geometry's glyphs are the face's glyph spans, for selection outlines and clicks.
	 */
	FaceGeometry DrawKitSignElevation(ImDrawList *draw, ImVec2 min, ImVec2 max, const KitSign &sign,
		ImTextureID texture, const Options &options);

	/* @brief The view for a sign its kit can't draw: sky and ground, its problems in red, the label and outline. */
	void DrawKitProblems(ImDrawList *draw, ImVec2 min, ImVec2 max, const std::vector<std::string> &problems,
		const Options &options);

	/**
	 * @brief A kit glyph's own piece (the front view's triangles of glyph `glyph`, front face) fitted into [min, max],
	 * centred, keeping its shape. False when it has none to draw.
	 */
	bool DrawKitGlyph(ImDrawList *draw, ImVec2 min, ImVec2 max, const KitSign &sign, size_t glyph,
		ImTextureID texture);

	/* @brief Background, text and (location glyphs) frame colours of a glyph's box, sRGB. */
	struct BoxColors
	{
		ImVec4 background;
		ImVec4 text;
		bool framed = false;
	};

	/* @brief The colours a glyph of a colour is drawn in, as boxes or chips (sRGB, EditorTheme::ToU32 them). */
	BoxColors ColorsOf(XPlane::SignColor color);

	/* @brief The sign's yellow (location frames, chips). */
	ImVec4 SignYellow();

	/* @brief Text on a dark rounded backing, its top-left at pos; pad is the backing's margin. */
	void DrawTag(ImDrawList *draw, ImVec2 pos, std::string_view text, const ImVec4 &color, float pad);

	/* @brief A rectangle's outline drawn inside it. */
	void DrawOutline(ImDrawList *draw, ImVec2 min, ImVec2 max, const ImVec4 &color, float thickness);
}

// -------------------------------------------------------
