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
 * sign_preview.cpp
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#include "sign_preview.h"
#include <Editor/core/editor_theme.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <SceneryEditorX/i18n/tr.h>

// -------------------------------------------------------

namespace SceneryEditorX::SignPreview
{
	using XPlane::SignColor;
	using EditorTheme::ToU32;
	namespace Palette = EditorTheme::Palette;

	namespace
	{
		// The elevation, flat colours (sRGB)
		constexpr ImVec4 SKY_TOP = { 0.357f, 0.529f, 0.710f, 1.0f };				// #5B87B5
		constexpr ImVec4 SKY_HORIZON = { 0.663f, 0.761f, 0.847f, 1.0f };			// #A9C2D8
		constexpr ImVec4 GROUND_TOP = { 0.349f, 0.396f, 0.290f, 1.0f };				// #59654A
		constexpr ImVec4 GROUND_BOTTOM = { 0.275f, 0.314f, 0.227f, 1.0f };			// #46503A
		constexpr ImVec4 PAD = { 0.710f, 0.690f, 0.643f, 1.0f };					// #B5B0A4 concrete
		constexpr ImVec4 PAD_EDGE = { 0.420f, 0.404f, 0.369f, 1.0f };				// #6B675E
		constexpr ImVec4 LEG = { 0.231f, 0.231f, 0.231f, 1.0f };					// #3B3B3B
		constexpr ImVec4 HOUSING = { 0.290f, 0.290f, 0.290f, 1.0f };				// #4A4A4A
		constexpr ImVec4 HOUSING_UNDERSIDE = { 0.173f, 0.173f, 0.173f, 1.0f };		// #2C2C2C
		constexpr ImVec4 FACE_EMPTY = { 0.102f, 0.102f, 0.102f, 1.0f };				// #1A1A1A the dark panel
		constexpr ImVec4 TAG_BACK = { 0.0f, 0.0f, 0.0f, 0.78f };
		constexpr ImVec4 TAG_TEXT = { 0.949f, 0.949f, 0.949f, 1.0f };

		// Glyph boxes (no atlas)
		constexpr ImVec4 SIGN_YELLOW = { 0.949f, 0.761f, 0.188f, 1.0f };
		constexpr ImVec4 SIGN_RED = { 0.769f, 0.086f, 0.110f, 1.0f };
		constexpr ImVec4 SIGN_BLACK = { 0.067f, 0.067f, 0.067f, 1.0f };
		constexpr ImVec4 SIGN_WHITE = { 0.949f, 0.949f, 0.949f, 1.0f };
		constexpr ImVec4 SIGN_SYMBOL = { 0.431f, 0.431f, 0.431f, 1.0f };

		// A kit sign without its texture: its pieces in flat greys
		constexpr ImVec4 KIT_FACE = { 0.722f, 0.722f, 0.722f, 1.0f };				// #B8B8B8
		constexpr ImVec4 KIT_FRAME = { 0.290f, 0.290f, 0.290f, 1.0f };				// #4A4A4A
		constexpr ImVec4 KIT_SUPPORT = { 0.231f, 0.231f, 0.231f, 1.0f };			// #3B3B3B

		constexpr size_t KIT_TRIANGLE_CHUNK = 4096;		// Triangles per PrimReserve (16-bit indices: under 65536)

		/* @brief Sky and ground across [min, max]; returns the ground line's y (80 % down). */
		float DrawBackdrop(ImDrawList *draw, const ImVec2 min, const ImVec2 max)
		{
			const float groundY = std::floor(min.y + (max.y - min.y) * 0.8f);
			const ImU32 skyTop = ToU32(SKY_TOP), skyHorizon = ToU32(SKY_HORIZON);
			const ImU32 groundTop = ToU32(GROUND_TOP), groundBottom = ToU32(GROUND_BOTTOM);
			draw->AddRectFilledMultiColor(min, ImVec2(max.x, groundY), skyTop, skyTop, skyHorizon, skyHorizon);
			draw->AddRectFilledMultiColor(ImVec2(min.x, groundY), max, groundTop, groundTop, groundBottom,
				groundBottom);
			return groundY;
		}

		/* @brief Lines of text on red tags, centred in [min, max] (the first three and how many more). */
		void DrawLines(ImDrawList *draw, const ImVec2 min, const ImVec2 max, const std::vector<std::string> &all,
			const float scale)
		{
			std::vector<std::string> lines(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(
				std::min<size_t>(all.size(), 3)));
			if (const auto more = static_cast<int64_t>(all.size()) - 3; more > 0)
				lines.push_back(TrNF("and {} more problem", "and {} more problems", more));

			const float step = ImGui::GetTextLineHeight() + 6.0f * scale;
			float y = std::round((min.y + max.y - step * static_cast<float>(lines.size())) * 0.5f);
			for (const std::string &line : lines)
			{
				const ImVec2 size = ImGui::CalcTextSize(line.c_str());
				const float x = std::max(min.x + 8.0f * scale, std::round((min.x + max.x - size.x) * 0.5f));
				DrawTag(draw, ImVec2(x, y), line, Palette::Error, 4.0f * scale);
				y += step;
			}
		}

		/* @brief Colours whose runs have margins at their ends (location frames and symbols have none). */
		bool HasMargins(const SignColor color)
		{
			return color == SignColor::Yellow || color == SignColor::Red || color == SignColor::Distance;
		}

		/* @brief The glyph a quad belongs to, or nullptr for margins and fills. */
		const XPlane::SignGlyph *GlyphOf(const XPlane::SignFaceLayout &face, const XPlane::SignSide &side,
			const size_t q)
		{
			const int glyph = face.quads[q].glyph;
			return glyph >= 0 && static_cast<size_t>(glyph) < side.glyphs.size() ? &side.glyphs[glyph] : nullptr;
		}

		/* @brief The quads after q that belong to the same glyph (r2 / r3): one past the last of them. */
		size_t GlyphEnd(const XPlane::SignFaceLayout &face, const size_t q)
		{
			size_t end = q + 1;
			if (face.quads[q].glyph < 0)
				return end;
			while (end < face.quads.size() && face.quads[end].glyph == face.quads[q].glyph)
				++end;
			return end;
		}

		/* @brief The box colours of the quads [q, end): their glyph's, a margin its run's, a centring fill dark. */
		BoxColors QuadColors(const XPlane::SignFaceLayout &face, const XPlane::SignSide &side, const size_t q,
			const size_t end)
		{
			if (const XPlane::SignGlyph *glyph = GlyphOf(face, side, q))
				return ColorsOf(glyph->color);
			const XPlane::SignGlyph *before = q > 0 ? GlyphOf(face, side, q - 1) : nullptr;
			const XPlane::SignGlyph *after = end < face.quads.size() ? GlyphOf(face, side, end) : nullptr;
			if (before && HasMargins(before->color))
				return ColorsOf(before->color);
			if (after && HasMargins(after->color))
				return ColorsOf(after->color);
			return { FACE_EMPTY, SIGN_WHITE };
		}

		/* @brief The face's quads: atlas art, or (no atlas) a box per glyph in its colours with its name. */
		void DrawFaceQuads(ImDrawList *draw, const FaceGeometry &geometry, const XPlane::SignFaceLayout &face,
			const XPlane::SignSide &side, const ImTextureID atlas)
		{
			const ImVec2 &min = geometry.faceMin;
			const ImVec2 &max = geometry.faceMax;
			const float pixelsPerMetre = geometry.pixelsPerMetre;

			// X-Plane's art, the quads the 3D sign uses; rows are flipped on load, so t1 is the top of a quad
			if (atlas != ImTextureID_Invalid)
			{
				for (const XPlane::SignQuad &quad : face.quads)
				{
					draw->AddImage(atlas, ImVec2(min.x + quad.x0 * pixelsPerMetre, min.y),
						ImVec2(min.x + quad.x1 * pixelsPerMetre, max.y), ImVec2(quad.uv.s0, quad.uv.t1),
						ImVec2(quad.uv.s1, quad.uv.t0));
				}
				return;
			}

			for (size_t q = 0; q < face.quads.size();)
			{
				const size_t end = GlyphEnd(face, q);
				const BoxColors colors = QuadColors(face, side, q, end);
				const ImVec2 boxMin(min.x + face.quads[q].x0 * pixelsPerMetre, min.y);
				const ImVec2 boxMax(min.x + face.quads[end - 1].x1 * pixelsPerMetre, max.y);
				draw->AddRectFilled(boxMin, boxMax, ToU32(colors.background));
				if (const XPlane::SignGlyph *glyph = GlyphOf(face, side, q))
				{
					if (colors.framed)
					{
						draw->AddRect(ImVec2(boxMin.x + 1.0f, boxMin.y + 1.0f),
							ImVec2(boxMax.x - 1.0f, boxMax.y - 1.0f), ToU32(SIGN_YELLOW));
					}
					const ImVec2 size = ImGui::CalcTextSize(glyph->name.c_str());
					if (size.x <= boxMax.x - boxMin.x && size.y <= boxMax.y - boxMin.y)
					{
						const ImVec2 at(std::round((boxMin.x + boxMax.x - size.x) * 0.5f),
							std::round((boxMin.y + boxMax.y - size.y) * 0.5f));
						draw->AddText(at, ToU32(colors.text), glyph->name.c_str());
					}
				}
				q = end;
			}
		}

		/* @brief The screen rectangles of the face's glyphs, left to right. */
		std::vector<GlyphRect> GlyphRects(const FaceGeometry &geometry, const XPlane::SignFaceLayout &face)
		{
			std::vector<GlyphRect> rects;
			for (size_t q = 0; q < face.quads.size();)
			{
				const size_t end = GlyphEnd(face, q);
				if (face.quads[q].glyph >= 0)
				{
					GlyphRect rect;
					rect.glyph = static_cast<size_t>(face.quads[q].glyph);
					rect.min = ImVec2(geometry.faceMin.x + face.quads[q].x0 * geometry.pixelsPerMetre,
						geometry.faceMin.y);
					rect.max = ImVec2(geometry.faceMin.x + face.quads[end - 1].x1 * geometry.pixelsPerMetre,
						geometry.faceMax.y);
					rects.push_back(rect);
				}
				q = end;
			}
			return rects;
		}

		/* @brief The label and the outline, over whatever the view shows. */
		void DrawFrame(ImDrawList *draw, const ImVec2 min, const ImVec2 max, const Options &options)
		{
			const float scale = options.scale;
			if (!options.label.empty())
			{
				const std::string_view label = options.label;
				const ImVec2 size = ImGui::CalcTextSize(label.data(), label.data() + label.size());
				if (options.inset)
					DrawTag(draw, ImVec2(min.x + 4.0f * scale, min.y + 3.0f * scale), label, TAG_TEXT, 2.0f * scale);
				else
					DrawTag(draw, ImVec2(max.x - size.x - 10.0f * scale, max.y - size.y - 6.0f * scale), label,
						TAG_TEXT, 4.0f * scale);
			}
			if (options.outline == Outline::Active)
				DrawOutline(draw, min, max, Palette::Accent, std::max(1.0f, std::round(2.0f * scale)));
			else if (options.outline == Outline::Normal)
				DrawOutline(draw, min, max, Palette::Border, 1.0f);
		}
	}

	// -------------------------------------------------------

	FaceGeometry DrawSignElevation(ImDrawList *draw, const ImVec2 min, const ImVec2 max, const XPlane::SignText &text,
		const XPlane::SignLayout &layout, const ImTextureID atlas, const Options &options)
	{
		FaceGeometry geometry;
		const float scale = options.scale;
		const bool inset = options.inset;
		const float width = max.x - min.x;
		const float height = max.y - min.y;
		draw->PushClipRect(min, max, true);
		const float groundY = DrawBackdrop(draw, min, max);

		const bool empty = XPlane::IsEmptySign(text);
		if (!text.IsValid() && !empty)
		{
			DrawErrors(draw, ImVec2(min.x, min.y + options.reserveTop), ImVec2(max.x, groundY), text.errors, scale);
			DrawFrame(draw, min, max, options);
			draw->PopClipRect();
			return geometry;
		}

		// Both faces share the layout's width (an empty sign gets a stand-in), fitted with margins and sky above
		const XPlane::SignDimensions &size = layout.dimensions;
		const float signWidth = layout.width > 0.0f ? layout.width : size.faceHeight * 2.0f;
		const float border = std::round((inset ? 2.0f : 5.0f) * scale);		// The housing beyond the face
		const float padHeight = std::max(2.0f, std::round((inset ? 2.0f : 4.0f) * scale));
		const float edge = std::max(1.0f, std::round(2.0f * scale));
		const float margin = std::max(8.0f * scale, width * 0.08f);
		const float top = min.y + options.reserveTop + height * (inset ? 0.06f : 0.10f);
		const float padTop = groundY - padHeight;
		float pixelsPerMetre = (width - 2.0f * (margin + border)) / signWidth;
		pixelsPerMetre = std::min(pixelsPerMetre, (padTop - top - 2.0f * border) / (size.faceBottom + size.faceHeight));
		pixelsPerMetre = std::max(pixelsPerMetre, 1.0f);

		const float faceWidth = signWidth * pixelsPerMetre;
		const float faceLeft = std::round(min.x + (width - faceWidth) * 0.5f);
		const float faceRight = faceLeft + faceWidth;
		const float faceBottom = std::round(padTop - size.faceBottom * pixelsPerMetre);
		const float faceTop = faceBottom - size.faceHeight * pixelsPerMetre;

		// The concrete pad's edge: a thin light strip over a darker line, a little wider than the housing
		const float padLeft = faceLeft - border - std::max(6.0f * scale, 0.25f * pixelsPerMetre);
		const float padRight = faceRight + (faceLeft - padLeft);
		draw->AddRectFilled(ImVec2(padLeft, padTop), ImVec2(padRight, groundY), ToU32(PAD));
		draw->AddRectFilled(ImVec2(padLeft, groundY), ImVec2(padRight, groundY + edge), ToU32(PAD_EDGE));

		// Two legs at 16 % and 84 % of the width, from the pad up to the housing
		const float legWidth = std::max(2.0f, 0.06f * pixelsPerMetre);
		if (faceBottom + border < padTop)
		{
			for (const float at : { 0.16f, 0.84f })
			{
				const float x = faceLeft + faceWidth * at;
				draw->AddRectFilled(ImVec2(std::round(x - legWidth * 0.5f), faceBottom + border),
					ImVec2(std::round(x + legWidth * 0.5f), padTop), ToU32(LEG));
			}
		}

		// The housing, a little larger than the face, with a darker strip along its underside
		draw->AddRectFilled(ImVec2(faceLeft - border, faceTop - border),
			ImVec2(faceRight + border, faceBottom + border), ToU32(HOUSING));
		draw->AddRectFilled(ImVec2(faceLeft - border, faceBottom), ImVec2(faceRight + border, faceBottom + border),
			ToU32(HOUSING_UNDERSIDE));

		geometry.drawn = true;
		geometry.faceMin = ImVec2(faceLeft, faceTop);
		geometry.faceMax = ImVec2(faceRight, faceBottom);
		geometry.pixelsPerMetre = pixelsPerMetre;

		const XPlane::SignFaceLayout &face = options.back ? layout.back : layout.front;
		const XPlane::SignSide &side = options.back ? text.back : text.front;
		if (face.quads.empty())
		{
			draw->AddRectFilled(geometry.faceMin, geometry.faceMax, ToU32(FACE_EMPTY));
			const char *emptyText = Tr("Empty sign");
			const ImVec2 textSize = ImGui::CalcTextSize(emptyText);
			const ImVec2 at(std::round((faceLeft + faceRight - textSize.x) * 0.5f),
				std::round((faceTop + faceBottom - textSize.y) * 0.5f));
			if (!inset && textSize.x < faceWidth && textSize.y < faceBottom - faceTop)
				draw->AddText(at, ToU32(Palette::TextDisabled), emptyText);
		}
		else
		{
			DrawFaceQuads(draw, geometry, face, side, atlas);
			geometry.glyphs = GlyphRects(geometry, face);
		}

		DrawFrame(draw, min, max, options);
		draw->PopClipRect();
		return geometry;
	}

	void DrawErrors(ImDrawList *draw, const ImVec2 min, const ImVec2 max, const std::vector<XPlane::SignError> &errors,
		const float scale)
	{
		std::vector<std::string> lines;
		for (const XPlane::SignError &error : errors)
		{
			// TRANSLATORS: A problem in a sign's text and where it is: the column number, then the parser's message
			// (the message is English)
			lines.push_back(TrF("Column {}: {}", error.column + 1, error.message));
		}
		DrawLines(draw, min, max, lines, scale);
	}

	// -------------------------------------------------------
	// Signs drawn with a sign kit

	KitSign BuildKitSign(const XPlane::SignKit &kit, const std::string_view kitId, const XPlane::SignText &text,
		const int sizeCode, const XPlane::AptSignKitPadding padding, XPlane::SignKitPieceCache &cache)
	{
		KitSign sign;
		XPlane::AptSign row;
		row.kitPadding = padding;
		sign.layout = XPlane::LayoutKitSign(kit, text, sizeCode, XPlane::GetSignKitLayoutOptions(row));
		for (const std::string &error : sign.layout.errors)
			sign.problems.push_back(XPlane::DescribeKitLayoutError(kitId, error));
		if (!sign.problems.empty())
			return sign;

		sign.elevation = XPlane::BuildKitSignElevation(kit, sign.layout, cache);
		for (const std::string &error : sign.elevation.errors)
			sign.problems.push_back(XPlane::DescribeKitLayoutError(kitId, error));
		if (sign.problems.empty() && sign.elevation.front.triangles.empty() && sign.elevation.back.triangles.empty())
			sign.problems.push_back(XPlane::DescribeKitLayoutError(kitId, "Its pieces draw nothing"));
		sign.faceHeight = sign.elevation.front.faceY1 - sign.elevation.front.faceY0;
		return sign;
	}

	FaceGeometry DrawKitSignElevation(ImDrawList *draw, const ImVec2 min, const ImVec2 max, const KitSign &sign,
		const ImTextureID texture, const Options &options)
	{
		FaceGeometry geometry;
		const float scale = options.scale;
		const bool inset = options.inset;
		const float width = max.x - min.x;
		const float height = max.y - min.y;
		draw->PushClipRect(min, max, true);
		const float groundY = DrawBackdrop(draw, min, max);

		// Fitted like an atlas sign, both views alike (their extent together): margins at the sides, sky above, the
		// sign standing on the pad (its y = 0)
		const XPlane::SignKitElevation &elevation = sign.elevation;
		const XPlane::SignKitView &view = options.back ? elevation.back : elevation.front;
		const float half = std::max({ std::fabs(elevation.minX), std::fabs(elevation.maxX), 0.05f });
		const float signTop = std::max(elevation.maxY, 0.05f);
		const float padHeight = std::max(2.0f, std::round((inset ? 2.0f : 4.0f) * scale));
		const float edge = std::max(1.0f, std::round(2.0f * scale));
		const float margin = std::max(8.0f * scale, width * 0.08f);
		const float top = min.y + options.reserveTop + height * (inset ? 0.06f : 0.10f);
		const float padTop = groundY - padHeight;
		float pixelsPerMetre = (width - 2.0f * margin) / (2.0f * half);
		pixelsPerMetre = std::min(pixelsPerMetre, (padTop - top) / signTop);
		pixelsPerMetre = std::max(pixelsPerMetre, 1.0f);
		const float centre = std::round(min.x + width * 0.5f);
		const auto toScreen = [&](const float x, const float y)
		{
			return ImVec2(centre + x * pixelsPerMetre, padTop - y * pixelsPerMetre);
		};

		// The concrete pad's edge, a little wider than the sign
		const float padHalf = half * pixelsPerMetre + std::max(6.0f * scale, 0.25f * pixelsPerMetre);
		draw->AddRectFilled(ImVec2(centre - padHalf, padTop), ImVec2(centre + padHalf, groundY), ToU32(PAD));
		draw->AddRectFilled(ImVec2(centre - padHalf, groundY), ImVec2(centre + padHalf, groundY + edge),
			ToU32(PAD_EDGE));

		// The pieces far to near: the kit's art (its rows flipped on load like the atlas, so t is v), else greys
		if (texture != ImTextureID_Invalid)
		{
			draw->PushTexture(texture);
			for (size_t first = 0; first < view.triangles.size(); first += KIT_TRIANGLE_CHUNK)
			{
				const size_t count = std::min(KIT_TRIANGLE_CHUNK, view.triangles.size() - first);
				draw->PrimReserve(static_cast<int>(count * 3), static_cast<int>(count * 3));
				for (size_t i = first; i < first + count; ++i)
				{
					const XPlane::SignKitViewTriangle &triangle = view.triangles[i];
					for (int k = 0; k < 3; ++k)
					{
						draw->PrimVtx(toScreen(triangle.x[k], triangle.y[k]), ImVec2(triangle.s[k], triangle.t[k]),
							IM_COL32_WHITE);
					}
				}
			}
			draw->PopTexture();
		}
		else
		{
			for (const XPlane::SignKitViewTriangle &triangle : view.triangles)
			{
				const ImVec4 &color = triangle.part == XPlane::SignKitPart::Face ? KIT_FACE :
					triangle.part == XPlane::SignKitPart::Frame ? KIT_FRAME : KIT_SUPPORT;
				draw->AddTriangleFilled(toScreen(triangle.x[0], triangle.y[0]), toScreen(triangle.x[1], triangle.y[1]),
					toScreen(triangle.x[2], triangle.y[2]), ToU32(color));
			}
		}

		geometry.drawn = true;
		geometry.faceMin = toScreen(view.faceX0, view.faceY1);
		geometry.faceMax = toScreen(view.faceX1, view.faceY0);
		geometry.pixelsPerMetre = pixelsPerMetre;
		for (const XPlane::SignKitGlyphSpan &span : view.glyphs)
			geometry.glyphs.push_back({ span.glyph, toScreen(span.x0, span.y1), toScreen(span.x1, span.y0) });

		DrawFrame(draw, min, max, options);
		draw->PopClipRect();
		return geometry;
	}

	void DrawKitProblems(ImDrawList *draw, const ImVec2 min, const ImVec2 max, const std::vector<std::string> &problems,
		const Options &options)
	{
		draw->PushClipRect(min, max, true);
		const float groundY = DrawBackdrop(draw, min, max);
		DrawLines(draw, ImVec2(min.x, min.y + options.reserveTop), ImVec2(max.x, groundY), problems, options.scale);
		DrawFrame(draw, min, max, options);
		draw->PopClipRect();
	}

	bool DrawKitGlyph(ImDrawList *draw, const ImVec2 min, const ImVec2 max, const KitSign &sign, const size_t glyph,
		const ImTextureID texture)
	{
		// The glyph's own triangles: the front view's, of its front face piece
		std::vector<const XPlane::SignKitViewTriangle *> triangles;
		float x0 = 0.0f, x1 = 0.0f, y0 = 0.0f, y1 = 0.0f;
		for (const XPlane::SignKitViewTriangle &triangle : sign.elevation.front.triangles)
		{
			if (triangle.backPiece || triangle.glyph != static_cast<int>(glyph))
				continue;
			for (int k = 0; k < 3; ++k)
			{
				x0 = triangles.empty() && k == 0 ? triangle.x[k] : std::min(x0, triangle.x[k]);
				x1 = triangles.empty() && k == 0 ? triangle.x[k] : std::max(x1, triangle.x[k]);
				y0 = triangles.empty() && k == 0 ? triangle.y[k] : std::min(y0, triangle.y[k]);
				y1 = triangles.empty() && k == 0 ? triangle.y[k] : std::max(y1, triangle.y[k]);
			}
			triangles.push_back(&triangle);
		}
		if (triangles.empty() || x1 <= x0 || y1 <= y0)
			return false;

		const float pixelsPerMetre = std::min((max.x - min.x) / (x1 - x0), (max.y - min.y) / (y1 - y0));
		const ImVec2 origin(std::round((min.x + max.x - (x1 - x0) * pixelsPerMetre) * 0.5f),
			std::round((min.y + max.y + (y1 - y0) * pixelsPerMetre) * 0.5f));
		const auto toScreen = [&](const float x, const float y)
		{
			return ImVec2(origin.x + (x - x0) * pixelsPerMetre, origin.y - (y - y0) * pixelsPerMetre);
		};
		draw->PushClipRect(min, max, true);
		if (texture != ImTextureID_Invalid)
		{
			draw->PushTexture(texture);
			draw->PrimReserve(static_cast<int>(triangles.size() * 3), static_cast<int>(triangles.size() * 3));
			for (const XPlane::SignKitViewTriangle *triangle : triangles)
			{
				for (int k = 0; k < 3; ++k)
				{
					draw->PrimVtx(toScreen(triangle->x[k], triangle->y[k]), ImVec2(triangle->s[k], triangle->t[k]),
						IM_COL32_WHITE);
				}
			}
			draw->PopTexture();
		}
		else
		{
			for (const XPlane::SignKitViewTriangle *triangle : triangles)
			{
				draw->AddTriangleFilled(toScreen(triangle->x[0], triangle->y[0]),
					toScreen(triangle->x[1], triangle->y[1]), toScreen(triangle->x[2], triangle->y[2]),
					ToU32(KIT_FACE));
			}
		}
		draw->PopClipRect();
		return true;
	}

	BoxColors ColorsOf(const SignColor color)
	{
		switch (color)
		{
			case SignColor::Yellow:		return { SIGN_YELLOW, SIGN_BLACK };
			case SignColor::Red:		return { SIGN_RED, SIGN_WHITE };
			case SignColor::Location:	return { SIGN_BLACK, SIGN_YELLOW, true };
			case SignColor::Distance:	return { SIGN_BLACK, SIGN_WHITE };
			default:					return { SIGN_SYMBOL, SIGN_WHITE };
		}
	}

	ImVec4 SignYellow()
	{
		return SIGN_YELLOW;
	}

	void DrawTag(ImDrawList *draw, const ImVec2 pos, const std::string_view text, const ImVec4 &color, const float pad)
	{
		const char *begin = text.data();
		const char *end = begin + text.size();
		const ImVec2 size = ImGui::CalcTextSize(begin, end);
		draw->AddRectFilled(ImVec2(pos.x - pad, pos.y - pad * 0.5f),
			ImVec2(pos.x + size.x + pad, pos.y + size.y + pad * 0.5f), ToU32(TAG_BACK), 3.0f);
		draw->AddText(pos, ToU32(color), begin, end);
	}

	void DrawOutline(ImDrawList *draw, const ImVec2 min, const ImVec2 max, const ImVec4 &color, const float thickness)
	{
		const float half = thickness * 0.5f;
		draw->AddRect(ImVec2(min.x + half, min.y + half), ImVec2(max.x - half, max.y - half), ToU32(color), 0.0f, 0,
			thickness);
	}
}

// -------------------------------------------------------
