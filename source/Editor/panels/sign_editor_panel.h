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
#include <Editor/core/editor_context.h>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include <SceneryEditorX/renderer/ui/editor_panel.h>
#include <SceneryEditorX/renderer/vulkan/image_resource.h>
#include <SceneryEditorX/xplane/xp_sign.h>

// -------------------------------------------------------

namespace SceneryEditorX
{
	/**
	 * @class SignEditorPanel
	 * @brief "SIGN EDITOR": builds an airport sign (apt.dat row 20) in a working sign of its own, drawn as flat front
	 * and back elevations from X-Plane's sign atlas (labelled boxes without an X-Plane install). Wide, it is three
	 * columns: sign layout / glyphs / library on the left, the front view in the middle, the back view on the right and
	 * a footer under both; narrow (the default right dock) one preview with the back inset, both face strips and
	 * collapsible sections. Selecting a sign in the scene loads it unless the working sign has unsaved changes. The
	 * panel never changes the scene by itself: Place in scene / Update selected sign do (one undo step each).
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
			XPlane::SignText parsed;					/* ParseSignText(text) */
			bool dirty = false;							/* Changed since it was loaded (from the scene, the library) */
			std::optional<uint32_t> source;				/* Sign index of the open airport it was loaded from */
			std::string sourceAirport;					/* That airport's id */
		};

	private:
		/* @brief UI scale: 1 at the default 15 px font. */
		[[nodiscard]] static float UiScale();

		/* @brief Undocks and sizes the panel for --sign-editor-float (until the main window has settled). */
		void ApplyFloatRequest();

		/* @brief Takes a --sign-editor text. */
		void ConsumeRequests();

		/* @brief Finds and loads taxi.dds again when the X-Plane library changed (a folder set later). */
		void RefreshAtlas();

		/* @brief Follows the scene's selection and the source sign; drops a source that no longer exists. */
		void FollowSelection();

		/* @brief Loads the open airport's sign into the working sign (not dirty, remembered as the source). */
		void LoadSceneSign(uint32_t index);

		void SetText(std::string text);
		void SetSize(int size);

		/* @brief Lays the working sign out again (after its text or size changed). */
		void UpdateLayout();

		/* @brief Makes a face the one being edited; a new face puts the cursor at its end, clears the selection. */
		void SetActiveFace(bool back);

		/* @brief A new working sign: the front is edited, the cursor at its end, nothing selected. */
		void ResetEditState();

		/* @brief Keeps the cursor and selection inside the active face (texts change under the panel). */
		void ClampEditState();

		/* @brief True when the working sign has no glyphs and no other problem ("" or "{@Y}"). */
		[[nodiscard]] bool IsEmptySign() const;

		void DrawToolbar();
		void DrawWideLayout();
		void DrawCompactLayout();

		/* @brief The sections later steps fill: Sign layout, Glyphs, Sign library (compact: Glyphs first). */
		void DrawSections(bool compact);

		/* @brief One face's view: a clickable elevation that makes its face the active one. */
		void DrawFaceView(const char *id, bool back, ImVec2 size);

		/* @brief The compact preview: the front with the back inset in its top-left corner. */
		void DrawCompactPreview(ImVec2 size);

		/**
		 * @brief Sky, ground, pad edge, legs, housing and face of one side, flat and straight on (the errors instead
		 * when the text doesn't parse). reserveTop keeps that much sky above the sign free (the compact inset).
		 */
		void DrawElevation(ImDrawList *draw, ImVec2 min, ImVec2 max, bool back, bool inset, float reserveTop) const;

		/* @brief The face's quads: atlas art, or boxes in the glyphs' colours with their names. */
		void DrawFace(ImDrawList *draw, ImVec2 min, ImVec2 max, float pixelsPerMetre, bool back, bool inset) const;

		/* @brief The first parse errors, written in the view instead of the sign. */
		void DrawErrors(ImDrawList *draw, ImVec2 min, ImVec2 max) const;

		/* @brief "FRONT · seen looking 091°" (without the angle when the sign isn't from the scene). */
		[[nodiscard]] std::string GetViewLabel(bool back, bool inset) const;

		/* @brief A face's glyphs as chips; a click makes the face the active one. */
		void DrawFaceStrip(bool back, float width);

		/* @brief Name, size in metres, the written text, status, the "Currently editing" bar, Update / Place. */
		void DrawFooter();
		void DrawEditingBar();

		EditorContext *m_Context = nullptr;
		WorkingSign m_Working;
		XPlane::SignLayout m_Layout;					/* LayoutSign(m_Working.parsed, m_Working.size) */
		bool m_BackActive = false;						/* The face being edited */
		size_t m_Cursor = 0;							/* Insertion slot in the active face */
		std::vector<size_t> m_Selection;				/* Selected glyphs of the active face */
		std::optional<uint32_t> m_SelectedSign;			/* The sign selected in the scene, when one is */
		std::optional<uint32_t> m_LastSelectedSign;		/* Last frame's, to notice a new selection */
		const void *m_SourceDocument = nullptr;			/* The airport document the source sign belongs to */

		Ref<ImageResource> m_Atlas;						/* taxi.dds, held by the panel (released before the device) */
		std::filesystem::path m_AtlasFile;
		std::string m_AtlasMissing;						/* Why there is no atlas (FindSignAtlas's "missing") */
		uint64_t m_AtlasGeneration = 0;
		bool m_AtlasResolved = false;

		int m_FloatFrames = 0;							/* Frames the float request has held the window still */
		ImVec2 m_FloatViewport = ImVec2(0.0f, 0.0f);	/* Main window size it was applied for */
	};
}

// -------------------------------------------------------
