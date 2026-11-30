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
 * sign_placement.cpp
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#include "sign_placement.h"
#include "airport_edit.h"
#include "edit_changes.h"
#include "editor_airports.h"
#include "editor_history.h"
#include "editor_selection.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <SceneryEditorX/i18n/tr.h>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/xplane/xp_airport_document.h>
#include <SceneryEditorX/xplane/xp_airport_scene.h>
#include <SceneryEditorX/xplane/xp_apt_geometry.h>
#include <SceneryEditorX/xplane/xp_sign.h>

// -------------------------------------------------------

namespace SceneryEditorX::SignPlacement
{
	using XPlane::AirportElementKind;

	namespace
	{
		constexpr const char *LOG_TAG = "Signs";
		constexpr int SELECT_FRAMES = 600;		// A new sign is selected once the scene draws it, within this long

		struct State
		{
			bool armed = false;
			std::string text;					// The sign the next click on the ground adds
			int size = 2;
			bool holding = false;				// A left press the placement took, until it is let go
			std::optional<PlacedSign> placed;	// What the last armed click added, for the panel

			// A sign AddSign added, selected once the scene has built it
			std::optional<uint32_t> selectIndex;
			const XPlane::AirportDocument *selectDocument = nullptr;
			std::string selectAirport;
			int selectFrames = 0;
		};

		State &S()
		{
			static State state;
			return state;
		}

		/* @brief A sign row AddSign added, for its undo step (found again by document, airport id and index). */
		struct AddedSign
		{
			const XPlane::AirportDocument *document = nullptr;
			std::string airportId;
			uint32_t index = 0;
			AirportEdit::Snapshot row;
		};

		/* @brief The open airport, when it is still the one the sign was added to. */
		XPlane::AirportDocument *DocumentOf(const AddedSign &added)
		{
			XPlane::AirportDocument *document = EditorAirports::GetDocument();
			const bool same = document && document == added.document && document->airport.id == added.airportId;
			return same ? document : nullptr;
		}

		bool InsertAdded(const AddedSign &added)
		{
			XPlane::AirportDocument *document = DocumentOf(added);
			if (!document ||
				!AirportEdit::InsertRow(document->airport, AirportElementKind::Sign, added.index, added.row))
				return false;
			EditorAirports::MarkEdited(true);	// A row more: the apt.dat layer is rebuilt
			return true;
		}

		bool EraseAdded(const AddedSign &added)
		{
			XPlane::AirportDocument *document = DocumentOf(added);
			if (!document || !AirportEdit::EraseRow(document->airport, AirportElementKind::Sign, added.index))
				return false;
			EditorAirports::MarkEdited(true);
			return true;
		}

		/* @brief Selects the sign AddSign added once the scene draws it (the rebuild comes on a later frame). */
		void SelectAdded(EditorContext *context)
		{
			State &s = S();
			if (!s.selectIndex)
				return;
			const XPlane::AirportDocument *document = EditorAirports::GetDocument();
			if (!document || document != s.selectDocument || document->airport.id != s.selectAirport ||
				*s.selectIndex >= document->airport.signs.size() || ++s.selectFrames > SELECT_FRAMES)
			{
				s.selectIndex.reset();
				return;
			}
			const uint64_t entity = XPlane::SceneAirports::FindEntity(AirportElementKind::Sign, *s.selectIndex);
			if (entity == 0)
				return;
			EditorSelection::Select(context,
				EditorSelection::Target::ForElement(AirportElementKind::Sign, *s.selectIndex, entity));
			s.selectIndex.reset();
		}

		/**
		 * @brief The heading a viewer of the new sign's front looks along: the way the camera looks or, looking
		 * (nearly) straight down, the way the top of the image points.
		 */
		double ViewHeading(const ViewportView &view)
		{
			if (std::hypot(view.forward.x, view.forward.z) < 1e-3)
				return XPlane::DirectionToHeading({ view.up.x, view.up.z });
			return XPlane::DirectionToHeading({ view.forward.x, view.forward.z });
		}

		/* @brief apt.dat row 20's heading: true degrees in [0, 360). */
		float WrapHeading(const double heading)
		{
			const float wrapped = static_cast<float>(std::fmod(std::fmod(heading, 360.0) + 360.0, 360.0));
			return wrapped >= 360.0f ? 0.0f : wrapped;
		}
	}

	// -------------------------------------------------------

	void Arm(std::string text, const int size)
	{
		State &s = S();
		const int code = std::clamp(size, 1, 5);
		if (s.armed && s.text == text && s.size == code)
			return;
		// Only signs X-Plane reads (the panel arms valid signs only; this keeps anything else out)
		if (!XPlane::ParseSignText(text).IsValid())
		{
			Cancel();
			return;
		}
		if (!s.armed)
			s.placed.reset();
		s.armed = true;
		s.text = std::move(text);
		s.size = code;
	}

	void Cancel()
	{
		S().armed = false;
	}

	bool IsArmed()
	{
		return S().armed;
	}

	bool HandleViewport(EditorContext *context, const ViewportView &view, const bool imageHovered)
	{
		State &s = S();
		SelectAdded(context);

		// A press the placement took stays its own until the button is let go (no pick or box starts from it)
		if (s.holding)
		{
			if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
				return true;
			s.holding = false;
		}
		if (!s.armed)
			return false;
		// Nothing to place a sign in any more: the airport closed or left the scene
		const XPlane::AirportDocument *document = EditorAirports::GetDocument();
		if (!document || !XPlane::SceneAirports::IsLoaded())
		{
			Cancel();
			return false;
		}

		// Left clicks only: Alt + left orbits, and the right / middle buttons, the wheel and the keys stay the camera's
		const ImGuiIO &io = ImGui::GetIO();
		if (!imageHovered || !view.valid || io.KeyAlt || !ImGui::IsMouseClicked(ImGuiMouseButton_Left))
			return false;
		s.holding = true;
		Point3 hit;
		if (!view.RayToGround(io.MousePos, hit))
			return true;	// Above the horizon: nothing to stand on, still armed

		double latitude = 0.0, longitude = 0.0;
		XPlane::SceneAirports::GetProjection().ToGeo({ hit.x, hit.z }, latitude, longitude);
		const uint32_t index = static_cast<uint32_t>(document->airport.signs.size());
		const std::string text = s.text;
		const int size = s.size;
		if (AddSign(context, latitude, longitude, WrapHeading(ViewHeading(view)), text, size))
		{
			s.placed = PlacedSign{ document, document->airport.id, index, text, size };
			s.armed = false;	// One sign per arm
		}
		return true;
	}

	std::string GetHint()
	{
		if (!S().armed)
			return {};
		// TRANSLATORS: The viewport's help line while the SIGN EDITOR's Place in scene waits for a click
		return Tr("Place in scene: click the ground to add the sign there, its front read looking the way the view "
			"looks  |  Esc or right-click: cancel");
	}

	bool AddSign(EditorContext *context, const double latitude, const double longitude, const float heading,
		const std::string &text, const int size)
	{
		(void)context;	// The new sign is selected on the frame the scene draws it (HandleViewport)
		XPlane::AirportDocument *document = EditorAirports::GetDocument();
		if (!document)
			return false;
		if (!XPlane::ParseSignText(text).IsValid())
		{
			EDITOR_WARN_TAG(LOG_TAG, "Not adding the sign \"{}\": X-Plane can't read its text", text);
			return false;
		}

		XPlane::AptSign sign;
		sign.latitude = latitude;
		sign.longitude = longitude;
		sign.heading = WrapHeading(heading);
		sign.size = std::clamp(size, 1, 5);
		sign.text = text;

		auto added = std::make_shared<AddedSign>();
		added->document = document;
		added->airportId = document->airport.id;
		added->index = static_cast<uint32_t>(document->airport.signs.size());
		added->row = sign;
		if (!InsertAdded(*added))
			return false;

		EditorHistory::Command command;
		command.label = "Add sign";
		command.bytes = AirportEdit::SizeOf(added->row);
		command.undo = [added]() { return EraseAdded(*added); };
		command.redo = [added]() { return InsertAdded(*added); };
		EditorHistory::Push(std::move(command));

		State &s = S();
		s.selectIndex = added->index;
		s.selectDocument = document;
		s.selectAirport = document->airport.id;
		s.selectFrames = 0;
		EDITOR_INFO_TAG(LOG_TAG, "Added sign {} of {}: \"{}\", size {}, heading {:.1f}, at {:.7f}, {:.7f}",
			added->index + 1, document->airport.id, sign.text, sign.size, sign.heading, latitude, longitude);
		return true;
	}

	bool UpdateSign(const uint32_t index, const std::string &text, const int size)
	{
		XPlane::AirportDocument *document = EditorAirports::GetDocument();
		if (!document || index >= document->airport.signs.size())
			return false;
		if (!XPlane::ParseSignText(text).IsValid())
		{
			EDITOR_WARN_TAG(LOG_TAG, "Not writing \"{}\" into sign {}: X-Plane can't read it", text, index + 1);
			return false;
		}
		const int code = std::clamp(size, 1, 5);
		XPlane::AptSign &sign = document->airport.signs[index];
		if (sign.text == text && sign.size == code)
			return true;	// It holds them already: no undo step

		EditChanges::ChangeSet changes = EditChanges::Begin();
		EditChanges::RowChange row;
		row.kind = AirportElementKind::Sign;
		row.index = index;
		row.rebuild = true;		// Text and size are how it looks: the row is rebuilt, not just moved
		row.before = AirportEdit::Capture(document->airport, AirportElementKind::Sign, index);
		sign.text = text;
		sign.size = code;
		row.after = AirportEdit::Capture(document->airport, AirportElementKind::Sign, index);
		changes.rows.push_back(std::move(row));
		EditChanges::Publish(changes);
		EditChanges::Record("Edit sign", std::move(changes));
		EDITOR_INFO_TAG(LOG_TAG, "Sign {} of {} now reads \"{}\", size {}", index + 1, document->airport.id, text,
			code);
		return true;
	}

	std::optional<PlacedSign> TakePlaced()
	{
		State &s = S();
		std::optional<PlacedSign> placed = std::move(s.placed);
		s.placed.reset();
		return placed;
	}
}

// -------------------------------------------------------
