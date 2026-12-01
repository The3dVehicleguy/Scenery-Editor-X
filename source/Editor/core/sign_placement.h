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
 * sign_placement.h
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#pragma once
#include "viewport_view.h"
#include <cstdint>
#include <optional>
#include <string>
#include <SceneryEditorX/xplane/xp_apt.h>
#include <SceneryEditorX/xplane/xp_sign.h>

// -------------------------------------------------------

namespace SceneryEditorX
{
	struct EditorContext;

	namespace XPlane
	{
		class AirportDocument;
	}
}

namespace SceneryEditorX::SignPlacement
{
	/**
	 * How the SIGN EDITOR's sign reaches the open airport (apt.dat row 20), one undo step each:
	 *
	 *   Place in scene         Arm(): the next left click on the ground in the viewport adds the sign there, facing
	 *                          the way the camera looks (its front is read by someone looking along the view), then
	 *                          selects it. While armed the viewport's tools don't see left clicks (no pick, box or
	 *                          gizmo); the camera keeps its buttons, wheel and keys. A click above the horizon adds
	 *                          nothing and stays armed. Esc (EditorTools::Escape), a right click without a drag or the
	 *                          button again cancel. One sign per arm.
	 *   Update selected sign   UpdateSign(): a text and size written into a sign (position and heading kept), the row
	 *                          rebuilt.
	 *
	 * Both leave locked things alone (issue 104): no sign is added while the airport is locked, and none is written
	 * while it is locked itself or under a locked row. The scene sign the panel's working sign came from is kept as a
	 * SignSource and found again each frame (FollowSource): rows have no ids, and deleting or restoring a row shifts
	 * the rows after it.
	 *
	 * State lives here, not in the panel, like the other viewport tools. Main thread only.
	 */

	/* @brief A sign the viewport added for an armed placement, for the panel that armed it. */
	struct PlacedSign
	{
		const XPlane::AirportDocument *document = nullptr;	/* The airport document it was added to */
		std::string airportId;
		uint32_t index = 0;									/* Its row among the airport's signs */
		std::string text;
		int size = 2;
		std::string kit;									/* AptSign::kit and kitPadding as added */
		XPlane::AptSignKitPadding kitPadding = XPlane::AptSignKitPadding::Default;
	};

	/**
	 * @brief The sign parser's options for a sign with this kit choice (AptSign::kit) in the open airport's scene: the
	 * glyph names of the kit the scene draws it with (its own kit, else the airport's default), none for X-Plane's
	 * own sign or a kit the scene doesn't have. The text such a sign may hold is what ParseSignText reads with them.
	 */
	[[nodiscard]] XPlane::SignParseOptions GetParseOptions(const std::string &kit);

	/**
	 * @brief The next left click on the ground adds this sign. Armed again, it takes the new text, size and kit and
	 * stays armed (the panel keeps it current as the sign is edited). Forgets an earlier PlacedSign nobody took.
	 * @param text X-Plane sign text as it is written to apt.dat (WriteSignText's), with the kit's glyph names.
	 * @param size apt.dat size code, 1 to 5.
	 * @param kit The new sign's kit (AptSign::kit: "" its airport's default).
	 * @param padding Its padding (AptSign::kitPadding).
	 */
	void Arm(std::string text, int size, std::string kit = {},
		XPlane::AptSignKitPadding padding = XPlane::AptSignKitPadding::Default);

	/* @brief Disarms without adding anything. */
	void Cancel();

	[[nodiscard]] bool IsArmed();

	/**
	 * @brief Viewport hook, from EditorTools::BeginViewport before the tools: while armed and the image is hovered,
	 * takes left clicks; one on the ground adds the sign (Alt + left stays the camera's). Every frame it also selects
	 * a sign AddSign added, once the scene draws it.
	 * @return True when it took the mouse this frame: the press it took, until the button is let go.
	 */
	bool HandleViewport(EditorContext *context, const ViewportView &view, bool imageHovered);

	/* @brief The viewport's help line while armed (translated); empty when not armed. */
	[[nodiscard]] std::string GetHint();

	/**
	 * @brief Adds a sign after the open airport's other signs as one undo step ("Add sign"), and selects it once the
	 * scene has built it (on a later frame).
	 * @param heading True degrees a viewer of the sign's front looks along (apt.dat row 20's heading).
	 * @param kit The sign's kit (AptSign::kit: "" its airport's default) and padding.
	 * @return False without an open airport, while it is locked, or for text that doesn't read (GetParseOptions(kit)).
	 */
	bool AddSign(EditorContext *context, double latitude, double longitude, float heading, const std::string &text,
		int size, const std::string &kit = {}, XPlane::AptSignKitPadding padding = XPlane::AptSignKitPadding::Default);

	/**
	 * @brief Whether the open airport is locked (itself, or as a locked project item or in a locked folder): no sign
	 * is added to it then.
	 * @param why The reason, translated, when it is locked (may be null).
	 */
	[[nodiscard]] bool IsAirportLocked(std::string *why = nullptr);

	/**
	 * @brief Whether a sign of the open airport is read-only to the tools (EditorSelection::IsReadOnly: locked itself
	 * or under a locked row): no text is written into it then.
	 * @param why The reason, translated, when it is (may be null).
	 */
	[[nodiscard]] bool IsSignReadOnly(uint32_t index, std::string *why = nullptr);

	/**
	 * @brief True when the sign shows this already: the same glyphs in the same colours on each face (in any
	 * spelling) and the same size code, its kit whatever it is. False for a sign that isn't there or whose own text
	 * doesn't read (each text read with its kit's glyph names, GetParseOptions).
	 */
	[[nodiscard]] bool ShowsAlready(uint32_t index, const std::string &text, int size);

	/* @brief ShowsAlready, and the sign has this kit and padding too (AptSign::kit, kitPadding, exactly). */
	[[nodiscard]] bool ShowsAlready(uint32_t index, const std::string &text, int size, const std::string &kit,
		XPlane::AptSignKitPadding padding);

	/**
	 * @brief Writes a text and size into a sign of the open airport (heading, position and kit kept) as one undo step
	 * ("Edit sign"); that row is rebuilt. A sign that shows this already (ShowsAlready, whatever its spelling) is left
	 * as it is: no undo step, its text not rewritten.
	 * @return True when it wrote the sign; false when it changed nothing: no such sign, a read-only one (locked), text
	 * that doesn't read, or a sign that shows this already.
	 */
	bool UpdateSign(uint32_t index, const std::string &text, int size);

	/**
	 * @brief UpdateSign that also writes the sign's kit and padding (the SIGN EDITOR's Update selected sign), all in
	 * one undo step. When only the kit or padding differ, only they change ("Edit sign kit" / "Edit sign padding", as
	 * PROPERTIES words them): the text keeps its spelling. The text is read with the new kit's glyph names.
	 * @return False when it changed nothing (as UpdateSign; the same glyphs, size, kit and padding).
	 */
	bool UpdateSign(uint32_t index, const std::string &text, int size, const std::string &kit,
		XPlane::AptSignKitPadding padding);

	/**
	 * @brief Sets which sign kit draws a sign of the open airport and where it pads its shorter face (PROPERTIES), as
	 * one undo step ("Edit sign kit", or "Edit sign padding" when only that changed); only that sign is rebuilt.
	 * @param kit "" for its airport's default kit, XPlane::XPLANE_SIGN_KIT_ID for X-Plane's own sign, else a kit id.
	 * @return False when it changed nothing: no such sign, a read-only (locked) one, or the same kit and padding.
	 */
	bool SetSignKit(uint32_t index, const std::string &kit, XPlane::AptSignKitPadding padding);

	/* @brief The sign the last armed placement added, once. */
	[[nodiscard]] std::optional<PlacedSign> TakePlaced();

	// The scene sign the SIGN EDITOR works from ------------

	/**
	 * @brief A sign of the open airport the SIGN EDITOR's working sign came from (loaded, placed or updated): its row,
	 * and what the row held when last seen. Rows have no ids, so the row is known by what it holds (FollowSource).
	 */
	struct SignSource
	{
		const XPlane::AirportDocument *document = nullptr;	/* The airport document it belongs to */
		std::string airportId;
		uint32_t index = 0;									/* Its row among the airport's signs now */
		XPlane::AptSign row;								/* The row as last seen */
	};

	/* @brief What became of a source sign since it was last seen (FollowSource). */
	enum class SourceChange : uint8_t
	{
		Same,		/* Its row holds what it held */
		Shifted,	/* Exactly that row, at another index: rows before it were deleted or put back */
		Edited,		/* The row at its index stands where it stood with another text or size (PROPERTIES, undo) */
		Moved,		/* The row at its index has its text and size at another position or heading (Move, Rotate) */
		Gone		/* None of these: it was deleted (another sign is at its index now) or the airport closed */
	};

	/* @brief The open airport's sign `index` as a source; none without that row. */
	[[nodiscard]] std::optional<SignSource> RememberSign(uint32_t index);

	/**
	 * @brief Finds a source again in the open airport and updates it (its index, the row as it is now; nothing when
	 * Gone). In this order: the same row at its index; exactly that row (text, size, position, heading) at another
	 * index, the nearest; at its index, the same position and heading with another text or size (an edit of that
	 * row); the same text and size at another position or heading (that row moved). Anything else is another sign.
	 */
	[[nodiscard]] SourceChange FollowSource(SignSource &source);

	/* @brief True when the placed sign's row still holds what was placed (text, size, kit): not another sign. */
	[[nodiscard]] bool IsPlacedRow(const PlacedSign &placed);
}

// -------------------------------------------------------
