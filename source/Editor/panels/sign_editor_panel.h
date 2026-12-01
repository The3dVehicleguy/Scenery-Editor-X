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
 * sign_editor_panel.h
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#pragma once
#include "sign_preview.h"
#include <Editor/core/editor_context.h>
#include <Editor/core/sign_placement.h>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <SceneryEditorX/renderer/ui/editor_panel.h>
#include <SceneryEditorX/renderer/vulkan/image_resource.h>
#include <SceneryEditorX/xplane/xp_apt.h>
#include <SceneryEditorX/xplane/xp_sign.h>
#include <SceneryEditorX/xplane/xp_sign_kit.h>
#include <SceneryEditorX/xplane/xp_sign_library.h>

// -------------------------------------------------------

namespace SceneryEditorX
{
	namespace XPlane
	{
		class AirportDocument;
	}

	/**
	 * @class SignEditorPanel
	 * @brief "SIGN EDITOR": builds an airport sign (apt.dat row 20) in a working sign of its own, drawn as flat front
	 * and back elevations from X-Plane's sign atlas (labelled boxes without an X-Plane install). Wide, it is three
	 * columns: sign layout / glyphs / library on the left, the front view in the middle, the back view on the right and
	 * a footer under both; narrow (the default right dock) one preview with the back inset, both face strips and
	 * collapsible sections. Selecting a sign in the scene loads it unless the working sign has unsaved changes (one
	 * panel undo step: the sign before is one Ctrl+Z away). The panel never changes the scene by itself: Place in
	 * scene / Update selected sign do (SignPlacement, one scene undo step each), and the working sign then is that row
	 * of the scene. That row is found again by what it holds (SignPlacement::FollowSource), so deleting or restoring
	 * other rows never turns the working sign into another sign. The drawing is SignPreview's (sign_preview.h); the
	 * panel holds the state, follows the selection and lays it out.
	 *
	 * Editing: every gesture runs one of xp_sign's edit operations on a copy of the parsed sign and, when it changed,
	 * writes it back as the working text (WriteSignText), one step of the panel's own undo (Ctrl+Z / Ctrl+Y while the
	 * panel has focus). The face strips, keyboard and drag are in sign_editor_strips.cpp; the colour bar, palette and
	 * sign layout rows in sign_editor_tools.cpp; the saved-sign library in sign_editor_library.cpp.
	 *
	 * Sign kits (issue 116 part 4): with one of a project's airports shown, the working sign chooses what draws it, as
	 * AptSign::kit does (the airport's default kit, X-Plane's own sign or one of the project's SIGN KITS) and, for a
	 * kit, its padding. Its text is then read with the kit's glyph names, and the views draw the kit's pieces flat
	 * (SignPreview::BuildKitSign, laid out again only when the sign or the kit changes) or why the kit can't show it.
	 * Outside a project the choice is X-Plane's sign. The kit choices are in sign_editor_kits.cpp.
	 */
	class SignEditorPanel : public UI::EditorPanel
	{
	public:
		explicit SignEditorPanel(EditorContext *context);

		void OnUIRender(bool &isOpen) override;

		/* @brief --sign-editor <text>: the working sign takes this text (size 2, no scene sign) on the next frame. */
		static void RequestText(std::string text);

		/* @brief --sign-editor-float <width>: the panel floats, this wide, centred in the main window (captures). */
		static void RequestFloat(float width);

		/* @brief The sign the panel edits; it reaches the scene only through Place in scene / Update selected sign. */
		struct WorkingSign
		{
			std::string name;							/* Library name and preview title */
			std::string text;							/* X-Plane sign text as last set */
			int size = 2;								/* apt.dat size code, 1 to 5 */
			XPlane::SignText parsed;					/* ParseSignText(text, the kit's glyph names) */
			bool dirty = false;							/* Changed since it was loaded (from the scene, the library) */
			std::optional<SignPlacement::SignSource> source;	/* The open airport's sign it came from */
			std::string kit;							/* AptSign::kit: "" the airport's default, XPLANE_SIGN_KIT_ID
														   X-Plane's own sign, else a kit id */
			XPlane::AptSignKitPadding kitPadding = XPlane::AptSignKitPadding::Default;	/* AptSign::kitPadding */
		};

		/**
		 * @brief The working sign the panel makes of the open airport's sign `index` when it loads it (Currently
		 * editing): its name, text, size, kit and padding and the source, the text not yet parsed. None without that
		 * row. (The self-test checks loading through it.)
		 */
		[[nodiscard]] static std::optional<WorkingSign> MakeSceneSign(uint32_t index);

	private:
		/* @brief What undo / redo bring back: the working sign's name, text, size and kit, and the face and cursor. */
		struct Snapshot
		{
			std::string name;
			std::string text;
			int size = 2;
			bool back = false;
			size_t cursor = 0;
			std::string kit;
			XPlane::AptSignKitPadding kitPadding = XPlane::AptSignKitPadding::Default;
		};

		/* @brief What draws the working sign: its kit choice as the open project resolves it, this frame. */
		struct KitChoice
		{
			bool available = false;						/* A project airport is shown: a kit can be chosen */
			std::string id;								/* The kit it is drawn with; "" X-Plane's own sign */
			std::shared_ptr<const XPlane::SignKit> kit;	/* That kit; null for X-Plane's sign or an unusable kit */
			std::string name;							/* The kit's name as the panel shows it */
			std::string problem;						/* Why the kit can't be used (not listed, can't be read) */
			XPlane::SignParseOptions parse;				/* The kit's glyph names: the text is read with them */
			std::string defaultName;					/* The airport's default: a kit's name, or X-Plane */
		};

		/* @brief A Kit tab tile: one of the kit's own glyphs, in the colour it is inserted in, drawn from its piece. */
		struct KitTile
		{
			std::string name;
			XPlane::SignColor color = XPlane::SignColor::Yellow;	/* The current colour when the kit shows it */
			bool enabled = false;						/* The kit shows it in some colour at this size */
			std::string why;							/* Why not (the kit's words) */
			SignPreview::KitSign sign;					/* A sign of just this glyph, for its picture */
		};

		/* @brief A press on a face strip, until the mouse button is released. */
		struct StripPress
		{
			bool active = false;
			bool back = false;
			std::optional<size_t> glyph;				/* The glyph pressed; none for the space between glyphs */
			bool selectOnRelease = false;				/* A selected glyph: only it is selected unless it is dragged */
			bool dragged = false;
			uint64_t version = 0;						/* m_TextVersion when pressed */
		};

		/* @brief Selected glyphs being dragged to a slot of either face. */
		struct GlyphDrag
		{
			bool active = false;
			bool back = false;							/* The face they come from */
			std::vector<size_t> indices;
			uint64_t version = 0;						/* m_TextVersion when it started: any change cancels it */
		};

		/* @brief The glyphs of a sign layout row under the mouse, outlined in the strips and views. */
		struct RunHighlight
		{
			bool back = false;
			size_t first = 0;
			size_t count = 0;
		};

		/* @brief A saved sign as the library section shows it: parsed and laid out once, when the library changes. */
		struct LibraryCard
		{
			XPlane::SignLibraryEntry entry;
			XPlane::SignText parsed;
			XPlane::SignLayout layout;
			XPlane::SignKind kind = XPlane::SignKind::Symbols;
			bool backFace = false;						/* The preview shows the back (the front is empty) */
			std::string searchKey;						/* Name and text, lower case, for the search box */
			std::string kitName;						/* The kit it was saved with, as shown; "" none */
		};

		/* @brief UI scale: 1 at the default 15 px font. */
		[[nodiscard]] static float UiScale();

		/* @brief Undocks and sizes the panel for --sign-editor-float (until the main window has settled). */
		void ApplyFloatRequest();

		/* @brief Takes a --sign-editor text. */
		void ConsumeRequests();

		/* @brief Finds and loads taxi.dds again when the X-Plane library changed (a folder set later). */
		void RefreshAtlas();

		// Sign kits (sign_editor_kits.cpp)

		/* @brief The working sign's kit choice as the open project resolves it now. */
		[[nodiscard]] KitChoice ResolveKit() const;

		/**
		 * @brief Follows the project each frame: a kit read again, listed or removed, another airport shown or its
		 * default changed reads the text again (with the kit's glyph names) and lays it out again; the library cards
		 * are read again when the project's kits changed.
		 */
		void RefreshKit();

		/* @brief Sets the working sign's kit and padding and resolves them (no undo step, the text not read again). */
		void TakeKit(std::string kit, XPlane::AptSignKitPadding padding);

		/* @brief A kit or padding chosen in the toolbar: one panel undo step, the text read again, the sign changed. */
		void ChooseKit(std::string kit, XPlane::AptSignKitPadding padding);

		/* @brief The kit and padding written into the scene: the working sign's with a project airport, else none. */
		[[nodiscard]] std::string EffectiveKit() const;
		[[nodiscard]] XPlane::AptSignKitPadding EffectivePadding() const;

		/* @brief The kit's preview of the working sign laid out again (after the sign or the kit changed). */
		void UpdateKitPreview();

		/* @brief Loads the kit's day texture (relative to the kit folder; a .png's .dds twin wins) unless it has it. */
		void LoadKitTexture(const std::string &texture);

		/* @brief The kit's day texture for this frame's draw lists (ImTextureID_Invalid without one: flat greys). */
		[[nodiscard]] ImTextureID GetKitTexture() const;

		/* @brief The toolbar's sign kit button: its label (the choice) and the popup it opens. */
		[[nodiscard]] std::string GetKitButtonLabel() const;
		void DrawKitPopup();

		/* @brief Why the kit can't draw the working sign (the kit's words); empty when it can or there is no kit. */
		[[nodiscard]] std::string GetKitProblem() const;

		/* @brief The Kit tab's tiles made again when the kit, the size or the colour changed. */
		void UpdateKitTiles();

		/* @brief The Kit tab: the kit's own glyphs as tiles drawn from their pieces, inserted at the cursor. */
		void DrawKitPalette();

		/**
		 * @brief Follows the scene's selection and the source sign: finds the source again (FollowSource), drops it
		 * when it is gone (the working sign stays as it is, with its history) and, without changes of its own, takes
		 * an edit of that row made elsewhere (PROPERTIES, scene undo / redo; the panel's history starts again then).
		 */
		void FollowSelection();

		/**
		 * @brief Loads the open airport's sign into the working sign (not dirty, remembered as the source). The sign
		 * before is one panel undo step back (Ctrl+Z).
		 */
		void LoadSceneSign(uint32_t index);

		/**
		 * @brief The working sign is that row of the scene now (after Place in scene / Update selected sign): its
		 * source, without changes, its text as the row spells it (the same glyphs). The panel's undo stays.
		 */
		void AdoptSceneSign(uint32_t index);

		/**
		 * @brief The panel's placement (SignPlacement): takes the sign the viewport placed for it as the source (while
		 * that row still holds what was placed), keeps the armed sign the working one, and disarms when that can't be
		 * placed (text not valid, no airport, the airport locked).
		 */
		void FollowPlacement();

		void SetText(std::string text);
		void SetSize(int size);

		/* @brief Lays the working sign out again (after its text or size changed). */
		void UpdateLayout();

		/* @brief Makes a face the one being edited; a new face puts the cursor at its end, clears the selection. */
		void SetActiveFace(bool back);

		/* @brief A new working sign: the front is edited, the cursor at its end, nothing selected. */
		void ResetEditState();

		/**
		 * @brief Keeps every index into the faces valid (run each frame and after each change): the cursor and
		 * selection of the active face, the shift-click anchor, a press, a drag (cancelled when the text changed since
		 * it began) and the highlighted layout row. Text that can't be edited drops the selection, drag and keyboard,
		 * and glyphs stay selected only while the strips have the keyboard (so Delete / Esc never reach the scene).
		 */
		void ClampEditState();

		[[nodiscard]] const XPlane::SignSide &FaceOf(bool back) const;
		[[nodiscard]] const XPlane::SignSide &ActiveFace() const;

		/* @brief The glyph tools work: the text parses, or it is just empty (xp_sign's edits take it). */
		[[nodiscard]] bool IsEditable() const;

		// Editing (sign_editor_panel.cpp)

		/**
		 * @brief Runs one edit on a copy of the parsed sign; when it changed the sign, the copy is written back as the
		 * working text (one undo step, dirty). Its message, a refusal or a repair note, goes to the hint line.
		 */
		bool ApplyEdit(const std::function<XPlane::SignEditResult(XPlane::SignText &)> &edit);

		/* @brief Inserts a glyph at the cursor of the active face; the cursor goes after it. */
		void InsertAtCursor(std::string_view name, XPlane::SignColor color);

		/* @brief Backspace / Delete: the selection, else the glyph before / after the cursor. */
		void DeleteAtCursor(bool forward);

		/* @brief Recolours glyphs of a face (SetGlyphColor) and selects them there. */
		void RecolorGlyphs(bool back, std::vector<size_t> indices, XPlane::SignColor color);

		/* @brief Moves glyphs (MoveGlyphs, the slot counted before the move) and selects them where they land. */
		void MoveGlyphsTo(bool fromBack, std::vector<size_t> indices, bool toBack, size_t slot);

		/* @brief The colour tabs and buttons: the current colour, and the selection's colour when there is one. */
		void ChooseColor(XPlane::SignColor color);

		void SelectOnly(size_t glyph);
		void ClearSelection();
		void SetHint(std::string hint, bool warning);

		/* @brief The working sign as it is now, for the undo stacks. */
		[[nodiscard]] Snapshot TakeSnapshot() const;

		/* @brief Records the sign before a change (at most UNDO_LIMIT steps); a new change clears the redo stack. */
		void PushUndo(Snapshot snapshot);

		void UndoStep(bool redo);
		void Restore(const Snapshot &snapshot);
		void ClearHistory();

		// Face strips and keyboard (sign_editor_strips.cpp)

		/* @brief Typing goes to the active face's strip from now on (a click on a strip or a view). */
		void TakeKeyboard();

		/* @brief Drops the keyboard when the panel lost focus, a text field took it or the text can't be edited. */
		void UpdateKeyboard();

		/* @brief The strips give the keyboard back, and the glyph selection goes with it. */
		void DropKeyboard();

		/* @brief Typing, Backspace / Delete, Left / Right / Home / End, Tab and Esc, on keys claimed last frame. */
		void HandleKeyboard();

		/**
		 * @brief While a strip has the keyboard: asks for text input (io.WantTextInput next frame, as a focused text
		 * field does; SDL then sends characters), also while one of the panel's popups pauses typing, and, when the
		 * panel itself has focus, owns the strip's keys so ImGui's navigation and Shortcut() routes don't see them.
		 * Called last in the panel's frame.
		 */
		void ClaimKeyboard();

		/* @brief A typed character: A-Z (a-z), 0-9, - . , / * _ | in the current colour; a space types '_'. */
		void TypeCharacter(unsigned int character);

		/* @brief A press on a strip: face, keyboard, the cursor and click / Shift / Ctrl selection. */
		void PressStrip(bool back, std::optional<size_t> glyph, size_t slot);

		/* @brief The strip's button let go: a click on a selected glyph that wasn't dragged selects only it. */
		void ReleaseStrip(bool back);

		/* @brief Ends a drag released outside both strips, shows what is dragged. */
		void UpdateDrag();

		/* @brief A glyph chip (strips, layout rows): its box in the glyph's colours and name; returns its width. */
		static float DrawGlyphChip(ImDrawList *draw, ImVec2 pos, float height, const XPlane::SignGlyph &glyph,
			float alpha);
		[[nodiscard]] static float GlyphChipWidth(const XPlane::SignGlyph &glyph, float height);

		// Colour bar, palette and sign layout rows (sign_editor_tools.cpp)

		/* @brief The colour buttons (the current colour), undo / redo, then the hint line. */
		void DrawEditBar();

		/* @brief The last edit's refusal (warning colour) or repair note, else what the strips do. */
		void DrawHintLine();

		/* @brief Tabs Yellow / Red / Location / Distance / Symbols of glyph tiles that insert at the cursor. */
		void DrawPalette();
		[[nodiscard]] float PaletteTileWidth(const std::string &name, XPlane::SignColor color, float height) const;

		/* @brief One tile: the glyph's atlas art in the tab's colour; greyed when that colour can't show it. */
		void DrawPaletteTile(const std::string &name, XPlane::SignColor color, float height);

		/* @brief Swap faces, Clear face, then one row per run of the front and of the back. */
		void DrawLayoutRows();

		/* @brief A run's row: colour, glyph chips, move left / right, delete. True when it changed the sign. */
		bool DrawRunRow(bool back, const std::vector<XPlane::SignRun> &runs, size_t index);

		void DrawToolbar();
		void DrawWideLayout();
		void DrawCompactLayout();

		/* @brief Sign layout, Glyphs, Sign library (its placeholder; compact: Glyphs first). */
		void DrawSections(bool compact);

		/* @brief The sign atlas for this frame's draw lists (ImTextureID_Invalid without one: labelled boxes). */
		[[nodiscard]] ImTextureID GetAtlasTexture() const;

		/* @brief One face's view (SignPreview::DrawSignElevation, or DrawKitSignElevation with a kit): clicking a glyph
		 * selects it, clicking elsewhere makes its face the active one. */
		void DrawFaceView(const char *id, bool back, ImVec2 size);

		/* @brief Draws a face as the working sign is drawn: from the kit's pieces, why the kit can't, or the atlas. */
		SignPreview::FaceGeometry DrawFace(ImDrawList *draw, ImVec2 min, ImVec2 max,
			const SignPreview::Options &options);

		/**
		 * @brief A click on a view: on a glyph it selects it as a click on that face's strip does (Shift, Ctrl too),
		 * elsewhere it makes the face the active one; the strips take the keyboard either way.
		 */
		void ClickView(bool back, const SignPreview::FaceGeometry &geometry);

		/* @brief The compact preview: the front with the back inset in its top-left corner. */
		void DrawCompactPreview(ImVec2 size);

		/* @brief Outlines the selected glyphs and the highlighted layout row on a drawn face. */
		void DrawGlyphMarks(ImDrawList *draw, const SignPreview::FaceGeometry &geometry, bool back) const;

		/* @brief "FRONT · seen looking 091°" (without the angle when the sign isn't from the scene). */
		[[nodiscard]] std::string GetViewLabel(bool back, bool inset) const;

		/* @brief A face's glyphs as chips with the cursor: click / Shift / Ctrl select, drag moves, typing edits. */
		void DrawFaceStrip(bool back, float width);

		/* @brief Name, size in metres, the written text, status, the "Currently editing" bar, Update / Place. */
		void DrawFooter();
		void DrawEditingBar();

		/* @brief Update selected sign and Place in scene: each on only when it can act (its tooltip says why not). */
		void DrawSceneButtons();

		// The sign library (sign_editor_library.cpp)

		/* @brief Reads user:/sign_library.json when the panel first draws; one it can't read is never written over. */
		void LoadLibrary();

		/**
		 * @brief Reads user:/sign_library.json. A missing file is an empty library; one that doesn't parse is kept as
		 * sign_library.broken[.n].json (never over an earlier copy), removed, and read as empty (a note says so). False
		 * (with a note) when it can't be read, or is damaged and can't be set aside (saving goes off then).
		 * @param setAside Set when the damaged file was set aside (may be null).
		 */
		bool ReadLibraryFile(XPlane::SignLibrary &out, bool *setAside);

		/**
		 * @brief One change to the library, as several editors may share its file: reads the file again, applies the
		 * change to what it read, writes it, and only then shows it (the cards follow the file). A refused change
		 * writes nothing; the list still shows the file as read.
		 * @return The change's outcome; none when the file couldn't be read or written (the hint says why).
		 */
		std::optional<XPlane::SignLibraryChange> ChangeLibrary(
			const std::function<XPlane::SignLibraryChange(XPlane::SignLibrary &)> &change);

		/* @brief Shows a library as read or written: the cards are made again. */
		void ShowLibrary(XPlane::SignLibrary library);

		/* @brief Parses and lays out every entry again (after the library changed). */
		void RebuildLibraryCards();

		/* @brief The Sign library section: Save current sign, search, kind chips and the cards. */
		void DrawLibrary();

		/* @brief Whether Save current sign to library can act; the reason it can't (a tooltip) in *why. */
		[[nodiscard]] bool CanSaveToLibrary(const char **why) const;

		/* @brief The working sign's name, text and size into the library (replacing the entry of that name). */
		void SaveToLibrary();

		/* @brief A card clicked: the working sign becomes that entry (one panel undo step). */
		void LoadFromLibrary(size_t index);

		/**
		 * @brief Renames the entry named `from` (as the file has it now); refuses an empty name, one another entry has,
		 * or an entry another editor renamed or deleted (the hint says so).
		 */
		bool RenameLibrarySign(const std::string &from, const std::string &name);

		/* @brief Deletes the entry of that name (as the file has it now). */
		void DeleteLibrarySign(const std::string &name);

		/* @brief The saved signs' cards, as a grid wrapped to the section's width. */
		void DrawLibraryCards();

		static constexpr size_t UNDO_LIMIT = 100;

		EditorContext *m_Context = nullptr;
		WorkingSign m_Working;
		XPlane::SignLayout m_Layout;					/* LayoutSign(m_Working.parsed, m_Working.size) */
		uint64_t m_TextVersion = 0;						/* Counts SetText calls: a drag or press outlives no change */
		bool m_BackActive = false;						/* The face being edited */
		size_t m_Cursor = 0;							/* Insertion slot in the active face */
		std::vector<size_t> m_Selection;				/* Selected glyphs of the active face, sorted */
		std::optional<size_t> m_Anchor;					/* Where a Shift+click range starts (active face) */
		XPlane::SignColor m_Color = XPlane::SignColor::Yellow;	/* Typed glyphs' colour; set by the colour tabs */

		bool m_Keyboard = false;						/* A face strip takes the keys (until focus moves away) */
		bool m_KeyboardLive = false;					/* ... and the panel has focus (not one of its popups) */
		ImGuiID m_KeyOwner = 0;							/* Owner id of the keys the strips claim */
		ImVec2 m_Caret = ImVec2(0.0f, 0.0f);			/* The active strip's cursor on screen (IME position) */
		float m_StripScroll[2] = { 0.0f, 0.0f };		/* Front / back strip scrolled this far (long faces) */
		StripPress m_Press;
		GlyphDrag m_Drag;
		std::optional<RunHighlight> m_HoveredRun;		/* The layout row under the mouse this frame */
		std::optional<RunHighlight> m_ShownRun;			/* ... last frame's, outlined (rows draw after the strips) */

		XPlane::SignLibrary m_Library;					/* user:/sign_library.json as last read or written */
		std::vector<LibraryCard> m_LibraryCards;		/* One per entry, in the same order */
		bool m_LibraryLoaded = false;
		bool m_LibraryLocked = false;					/* The file couldn't be read or set aside: never written over */
		std::string m_LibraryNote;						/* Shown in the section until the next successful save */
		std::string m_LibrarySearch;
		int m_LibraryFilter = -1;						/* -1 all, else the SignKind shown */
		std::string m_LibraryRenameFrom;				/* The name of the entry the rename popup is for */
		std::string m_LibraryRenameText;
		std::string m_LibraryRenameError;
		bool m_LibraryOpenRename = false;				/* Open the rename popup this frame */

		int m_PaletteTab = 0;							/* Palette tab: Yellow, Red, Location, Distance, Symbols */

		std::vector<Snapshot> m_Undo;
		std::vector<Snapshot> m_Redo;
		std::optional<Snapshot> m_NameEdit;				/* The sign before the name field was activated */
		std::string m_Hint;								/* The last edit's refusal or repair note */
		bool m_HintWarning = false;

		std::optional<uint32_t> m_SelectedSign;			/* The sign selected in the scene, when one is */
		std::optional<uint32_t> m_LastSelectedSign;		/* Last frame's, to notice a new selection */
		bool m_Placing = false;							/* The panel armed the viewport's placement (SignPlacement) */

		Ref<ImageResource> m_Atlas;						/* taxi.dds, held by the panel (released before the device) */
		std::filesystem::path m_AtlasFile;
		std::string m_AtlasMissing;						/* Why there is no atlas (FindSignAtlas's "missing") */
		float m_AtlasAspect = 2.0f;						/* Its width over its height (palette tiles keep its shape) */
		uint64_t m_AtlasGeneration = 0;
		bool m_AtlasResolved = false;

		int m_FloatFrames = 0;							/* Frames the float request has held the window still */
		ImVec2 m_FloatViewport = ImVec2(0.0f, 0.0f);	/* Main window size it was applied for */

		KitChoice m_Kit;								/* What draws the working sign (RefreshKit) */
		SignPreview::KitSign m_KitSign;					/* The working sign as m_Kit.kit draws it */
		XPlane::SignKitPieceCache m_KitPieces;			/* The kit's pieces, read once (cleared for another kit) */
		const XPlane::SignKit *m_KitPiecesFor = nullptr;	/* The kit object they were read for */
		Ref<ImageResource> m_KitTexture;				/* Its day texture (released with the kit, before the device) */
		std::filesystem::path m_KitTextureFile;
		std::vector<KitTile> m_KitTiles;				/* The Kit tab's tiles */
		std::string m_KitTilesKey;						/* What they were made for (kit, size, colour) */
		std::string m_KitsSeen;							/* The project's kits the library cards were read with */
	};
}

// -------------------------------------------------------
