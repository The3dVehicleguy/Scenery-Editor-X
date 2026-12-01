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
#include "editor_visibility.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>
#include <SceneryEditorX/i18n/tr.h>
#include <SceneryEditorX/logging/logging.hpp>
#include <SceneryEditorX/xplane/xp_airport_document.h>
#include <SceneryEditorX/xplane/xp_airport_scene.h>
#include <SceneryEditorX/xplane/xp_apt_geometry.h>
#include <SceneryEditorX/xplane/xp_sign.h>
#include <SceneryEditorX/xplane/xp_sign_kit.h>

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
			std::string kit;
			XPlane::AptSignKitPadding padding = XPlane::AptSignKitPadding::Default;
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

		/* @brief Two sign rows stand at the same place, facing the same way (bit for bit, as undo puts rows back). */
		bool SamePlace(const XPlane::AptSign &a, const XPlane::AptSign &b)
		{
			return a.latitude == b.latitude && a.longitude == b.longitude && a.heading == b.heading;
		}

		/* @brief Two sign rows hold the same text, size code and sign kit choices. */
		bool SameLook(const XPlane::AptSign &a, const XPlane::AptSign &b)
		{
			return a.text == b.text && a.size == b.size && a.kit == b.kit && a.kitPadding == b.kitPadding;
		}

		const char *PaddingName(const XPlane::AptSignKitPadding padding)
		{
			return padding == XPlane::AptSignKitPadding::Start ? "start" :
				padding == XPlane::AptSignKitPadding::End ? "end" : "the kit's";
		}

		/**
		 * @brief The sign shows this text and size (the same glyphs in the same colours, in any spelling), the row's
		 * text read with its own kit's glyph names and the text with those of the kit it would have.
		 */
		bool SameGlyphs(const XPlane::AptSign &sign, const std::string &text, const int size, const std::string &kit)
		{
			if (sign.size != std::clamp(size, 1, 5))
				return false;
			const XPlane::SignText shown = XPlane::ParseSignText(sign.text, GetParseOptions(sign.kit));
			const XPlane::SignText next = XPlane::ParseSignText(text, GetParseOptions(kit));
			return shown.IsValid() && next.IsValid() && XPlane::SameSignGlyphs(shown, next);
		}
	}

	XPlane::SignParseOptions GetParseOptions(const std::string &kit)
	{
		const XPlane::SceneAirports::SignKitSet &kits = XPlane::SceneAirports::GetSignKits();
		XPlane::AptSign sign;
		sign.kit = kit;
		const auto found = kits.kits.find(XPlane::ResolveSignKit(sign, kits.defaultKit));
		return found != kits.kits.end() && found->second ? found->second->GetParseOptions() :
			XPlane::SignParseOptions{};
	}

	// -------------------------------------------------------

	void Arm(std::string text, const int size, std::string kit, const XPlane::AptSignKitPadding padding)
	{
		State &s = S();
		const int code = std::clamp(size, 1, 5);
		if (s.armed && s.text == text && s.size == code && s.kit == kit && s.padding == padding)
			return;
		// Only signs that read (the panel arms valid signs only; this keeps anything else out)
		if (!XPlane::ParseSignText(text, GetParseOptions(kit)).IsValid())
		{
			Cancel();
			return;
		}
		if (!s.armed)
			s.placed.reset();
		s.armed = true;
		s.text = std::move(text);
		s.size = code;
		s.kit = std::move(kit);
		s.padding = padding;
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
		// Nothing to place a sign in any more: the airport closed, left the scene or was locked
		const XPlane::AirportDocument *document = EditorAirports::GetDocument();
		if (!document || !XPlane::SceneAirports::IsLoaded() || IsAirportLocked())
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
		const std::string kit = s.kit;
		const XPlane::AptSignKitPadding padding = s.padding;
		if (AddSign(context, latitude, longitude, WrapHeading(ViewHeading(view)), text, size, kit, padding))
		{
			s.placed = PlacedSign{ document, document->airport.id, index, text, size, kit, padding };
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
		const std::string &text, const int size, const std::string &kit, const XPlane::AptSignKitPadding padding)
	{
		(void)context;	// The new sign is selected on the frame the scene draws it (HandleViewport)
		XPlane::AirportDocument *document = EditorAirports::GetDocument();
		if (!document)
			return false;
		if (IsAirportLocked())
		{
			EDITOR_WARN_TAG(LOG_TAG, "Not adding the sign \"{}\": {} is locked", text, document->airport.id);
			return false;
		}
		if (!XPlane::ParseSignText(text, GetParseOptions(kit)).IsValid())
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
		sign.kit = kit;
		sign.kitPadding = padding;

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
		EDITOR_INFO_TAG(LOG_TAG, "Added sign {} of {}: \"{}\", size {}, heading {:.1f}, at {:.7f}, {:.7f}{}",
			added->index + 1, document->airport.id, sign.text, sign.size, sign.heading, latitude, longitude,
			kit.empty() && padding == XPlane::AptSignKitPadding::Default ? std::string() :
			", kit '" + kit + "', padding " + PaddingName(padding));
		return true;
	}

	bool IsAirportLocked(std::string *why)
	{
		const uint64_t root = XPlane::SceneAirports::GetRootId();
		if (root == 0 || !EditorVisibility::IsLocked(EditorVisibility::ForEntity(root)))
			return false;
		if (why)
		{
			// TRANSLATORS: Why the SIGN EDITOR can't place a sign: the airport is locked (OUTLINER / PROPERTIES)
			*why = Tr("The airport is locked: unlock it to add signs to it");
		}
		return true;
	}

	bool IsSignReadOnly(const uint32_t index, std::string *why)
	{
		const EditorSelection::Target target = EditorSelection::Target::ForElement(AirportElementKind::Sign, index);
		std::string reason;
		if (!EditorSelection::IsReadOnly(target, &reason))
			return false;
		if (why)
		{
			// TRANSLATORS: Why the SIGN EDITOR can't write into the selected sign: it is locked (OUTLINER / PROPERTIES)
			const char *locked = Tr("The selected sign is locked: unlock it to write into it");
			*why = EditorVisibility::IsLocked(target) ? std::string(locked) : reason;
		}
		return true;
	}

	bool ShowsAlready(const uint32_t index, const std::string &text, const int size)
	{
		const XPlane::AirportDocument *document = EditorAirports::GetDocument();
		if (!document || index >= document->airport.signs.size())
			return false;
		const XPlane::AptSign &sign = document->airport.signs[index];
		return SameGlyphs(sign, text, size, sign.kit);
	}

	bool ShowsAlready(const uint32_t index, const std::string &text, const int size, const std::string &kit,
		const XPlane::AptSignKitPadding padding)
	{
		const XPlane::AirportDocument *document = EditorAirports::GetDocument();
		if (!document || index >= document->airport.signs.size())
			return false;
		const XPlane::AptSign &sign = document->airport.signs[index];
		return sign.kit == kit && sign.kitPadding == padding && SameGlyphs(sign, text, size, kit);
	}

	bool UpdateSign(const uint32_t index, const std::string &text, const int size)
	{
		const XPlane::AirportDocument *document = EditorAirports::GetDocument();
		if (!document || index >= document->airport.signs.size())
			return false;
		const XPlane::AptSign &sign = document->airport.signs[index];
		return UpdateSign(index, text, size, sign.kit, sign.kitPadding);
	}

	bool UpdateSign(const uint32_t index, const std::string &text, const int size, const std::string &kit,
		const XPlane::AptSignKitPadding padding)
	{
		XPlane::AirportDocument *document = EditorAirports::GetDocument();
		if (!document || index >= document->airport.signs.size())
			return false;
		std::string why;
		if (IsSignReadOnly(index, &why))
		{
			EDITOR_WARN_TAG(LOG_TAG, "Not writing \"{}\" into sign {} of {}: {}", text, index + 1,
				document->airport.id, why);
			return false;
		}
		if (!XPlane::ParseSignText(text, GetParseOptions(kit)).IsValid())
		{
			EDITOR_WARN_TAG(LOG_TAG, "Not writing \"{}\" into sign {}: X-Plane can't read it", text, index + 1);
			return false;
		}
		const int code = std::clamp(size, 1, 5);
		XPlane::AptSign &sign = document->airport.signs[index];
		// The same glyphs and size: the text isn't respelled. With the same kit and padding too nothing changes (no
		// undo step); otherwise only they do
		const bool sameGlyphs = SameGlyphs(sign, text, code, kit);
		const bool kitChanged = sign.kit != kit;
		if (sameGlyphs && !kitChanged && sign.kitPadding == padding)
			return false;

		EditChanges::ChangeSet changes = EditChanges::Begin();
		EditChanges::RowChange row;
		row.kind = AirportElementKind::Sign;
		row.index = index;
		row.rebuild = true;		// Text, size and kit are how it looks: the row is rebuilt, not just moved
		row.before = AirportEdit::Capture(document->airport, AirportElementKind::Sign, index);
		if (!sameGlyphs)
		{
			sign.text = text;
			sign.size = code;
		}
		sign.kit = kit;
		sign.kitPadding = padding;
		row.after = AirportEdit::Capture(document->airport, AirportElementKind::Sign, index);
		changes.rows.push_back(std::move(row));
		EditChanges::Publish(changes);
		EditChanges::Record(!sameGlyphs ? "Edit sign" : kitChanged ? "Edit sign kit" : "Edit sign padding",
			std::move(changes));
		if (sameGlyphs)
		{
			EDITOR_INFO_TAG(LOG_TAG, "Sign {} of {}: kit {}, padding {}", index + 1, document->airport.id,
				kit.empty() ? std::string("the airport's default") : "'" + kit + "'", PaddingName(padding));
		}
		else
		{
			EDITOR_INFO_TAG(LOG_TAG, "Sign {} of {} now reads \"{}\", size {}{}", index + 1, document->airport.id,
				text, code, kit.empty() && padding == XPlane::AptSignKitPadding::Default ? std::string() :
				", kit '" + kit + "', padding " + PaddingName(padding));
		}
		return true;
	}

	bool SetSignKit(const uint32_t index, const std::string &kit, const XPlane::AptSignKitPadding padding)
	{
		XPlane::AirportDocument *document = EditorAirports::GetDocument();
		if (!document || index >= document->airport.signs.size())
			return false;
		XPlane::AptSign &sign = document->airport.signs[index];
		if (sign.kit == kit && sign.kitPadding == padding)
			return false;
		std::string why;
		if (IsSignReadOnly(index, &why))
		{
			EDITOR_WARN_TAG(LOG_TAG, "Not changing the sign kit of sign {} of {}: {}", index + 1, document->airport.id,
				why);
			return false;
		}
		const bool kitChanged = sign.kit != kit;

		EditChanges::ChangeSet changes = EditChanges::Begin();
		EditChanges::RowChange row;
		row.kind = AirportElementKind::Sign;
		row.index = index;
		row.rebuild = true;		// The kit is how it looks: the row is rebuilt, not just moved
		row.before = AirportEdit::Capture(document->airport, AirportElementKind::Sign, index);
		sign.kit = kit;
		sign.kitPadding = padding;
		row.after = AirportEdit::Capture(document->airport, AirportElementKind::Sign, index);
		changes.rows.push_back(std::move(row));
		EditChanges::Publish(changes);
		EditChanges::Record(kitChanged ? "Edit sign kit" : "Edit sign padding", std::move(changes));
		EDITOR_INFO_TAG(LOG_TAG, "Sign {} of {}: kit {}, padding {}", index + 1, document->airport.id,
			kit.empty() ? std::string("the airport's default") : "'" + kit + "'", PaddingName(padding));
		return true;
	}

	std::optional<PlacedSign> TakePlaced()
	{
		State &s = S();
		std::optional<PlacedSign> placed = std::move(s.placed);
		s.placed.reset();
		return placed;
	}

	// -------------------------------------------------------
	// The scene sign the SIGN EDITOR works from

	std::optional<SignSource> RememberSign(const uint32_t index)
	{
		const XPlane::AirportDocument *document = EditorAirports::GetDocument();
		if (!document || index >= document->airport.signs.size())
			return std::nullopt;
		return SignSource{ document, document->airport.id, index, document->airport.signs[index] };
	}

	SourceChange FollowSource(SignSource &source)
	{
		const XPlane::AirportDocument *document = EditorAirports::GetDocument();
		if (!document || document != source.document || document->airport.id != source.airportId)
			return SourceChange::Gone;
		const std::vector<XPlane::AptSign> &signs = document->airport.signs;
		const XPlane::AptSign *at = source.index < signs.size() ? &signs[source.index] : nullptr;
		if (at && SamePlace(*at, source.row) && SameLook(*at, source.row))
			return SourceChange::Same;

		// Exactly that row elsewhere: rows before it were deleted or put back (the nearest of identical rows)
		const auto distance = [&source](const uint32_t index)
		{
			return index > source.index ? index - source.index : source.index - index;
		};
		std::optional<uint32_t> found;
		for (uint32_t i = 0; i < static_cast<uint32_t>(signs.size()); ++i)
		{
			if (SamePlace(signs[i], source.row) && SameLook(signs[i], source.row) &&
				(!found || distance(i) < distance(*found)))
				found = i;
		}
		if (found)
		{
			source.index = *found;
			return SourceChange::Shifted;
		}

		// The row at its index changed: where it stood, its text or size (an edit of that row); with its text and
		// size, its position or heading (that row moved). Both at once is another sign: the source was deleted.
		if (at && SamePlace(*at, source.row))
		{
			source.row = *at;
			return SourceChange::Edited;
		}
		if (at && SameLook(*at, source.row))
		{
			source.row = *at;
			return SourceChange::Moved;
		}
		return SourceChange::Gone;
	}

	bool IsPlacedRow(const PlacedSign &placed)
	{
		const XPlane::AirportDocument *document = EditorAirports::GetDocument();
		if (!document || document != placed.document || document->airport.id != placed.airportId ||
			placed.index >= document->airport.signs.size())
			return false;
		const XPlane::AptSign &sign = document->airport.signs[placed.index];
		return sign.text == placed.text && sign.size == placed.size && sign.kit == placed.kit &&
			sign.kitPadding == placed.kitPadding;
	}
}

// -------------------------------------------------------
