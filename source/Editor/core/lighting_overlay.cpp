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
 * lighting_overlay.cpp
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#include "lighting_overlay.h"
#include "editor_theme.h"
#include "editor_ui.h"
#include "editor_xplane.h"
#include "lighting_editor.h"
#include "viewport_gizmo.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <string>
#include <vector>
#include <Editor/settings/editor_preferences.h>
#include <SceneryEditorX/i18n/tr.h>
#include <SceneryEditorX/xplane/xp_library.h>
#include <SceneryEditorX/xplane/xp_light_info.h>

// -------------------------------------------------------

namespace SceneryEditorX::LightingOverlay
{
	namespace
	{
		constexpr uint32_t GIZMO_OWNER = 0x4C474854;	// 'LGHT'
		constexpr int CIRCLE_SEGMENTS = 48;
		constexpr float PICK_SLOP = 4.0f;				// Pixels around an icon that still pick it
		constexpr float CLICK_SLOP = 3.0f;				// A press that moves less than this is a click, not a drag
		constexpr double DEG_TO_RAD = std::numbers::pi / 180.0;

		struct State
		{
			Options options;
			bool dragging = false;		// The gizmo moves the selected light
			int dragLight = -1;
			float dragStart[3] = { 0.0f, 0.0f, 0.0f };
			ViewportGizmo::Matrix delta;
			bool pressOnImage = false;
		};

		State &S()
		{
			static State state;
			return state;
		}

		Point3 ToPoint(const float p[3])
		{
			return { p[0], p[1], p[2] };
		}

		Point3 Add(const Point3 &a, const Point3 &b, const double scale = 1.0)
		{
			return { a.x + b.x * scale, a.y + b.y * scale, a.z + b.z * scale };
		}

		Point3 Cross(const Point3 &a, const Point3 &b)
		{
			return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
		}

		double Dot(const Point3 &a, const Point3 &b)
		{
			return a.x * b.x + a.y * b.y + a.z * b.z;
		}

		Point3 Normalized(const Point3 &v)
		{
			const double length = std::sqrt(Dot(v, v));
			return length > 1e-12 ? Point3{ v.x / length, v.y / length, v.z / length } : Point3{ 0.0, 0.0, 1.0 };
		}

		/* @brief p * M for a row-vector matrix (the gizmo's delta). */
		Point3 Transform(const ViewportGizmo::Matrix &m, const Point3 &p)
		{
			return { p.x * m.m[0][0] + p.y * m.m[1][0] + p.z * m.m[2][0] + m.m[3][0], p.x * m.m[0][1] + p.y * m.m[1][1] + p.z * m.m[2][1] + m.m[3][1],
				p.x * m.m[0][2] + p.y * m.m[1][2] + p.z * m.m[2][2] + m.m[3][2] };
		}

		Point3 TransformPoint(const xMath::Matrix &m, const Point3 &p)
		{
			return { p.x * m.m00 + p.y * m.m10 + p.z * m.m20 + m.m30, p.x * m.m01 + p.y * m.m11 + p.z * m.m21 + m.m31, p.x * m.m02 + p.y * m.m12 + p.z * m.m22 + m.m32 };
		}

		Point3 TransformDirection(const xMath::Matrix &m, const float d[3])
		{
			return { d[0] * m.m00 + d[1] * m.m10 + d[2] * m.m20, d[0] * m.m01 + d[1] * m.m11 + d[2] * m.m21, d[0] * m.m02 + d[1] * m.m12 + d[2] * m.m22 };
		}

		void Line(ImDrawList *draw, const ViewportView &view, const Point3 &a, const Point3 &b, const ImU32 color, const float thickness)
		{
			ImVec2 sa, sb;
			if (view.WorldToScreen(a, sa) && view.WorldToScreen(b, sb))
				draw->AddLine(sa, sb, color, thickness);
		}

		/* @brief A circle in the plane through `center` spanned by unit vectors u and v. */
		void Circle(ImDrawList *draw, const ViewportView &view, const Point3 &center, const Point3 &u, const Point3 &v, const double radius, const ImU32 color,
			const float thickness, const bool dashed = false)
		{
			Point3 previous = Add(center, u, radius);
			for (int i = 1; i <= CIRCLE_SEGMENTS; ++i)
			{
				const double angle = 2.0 * std::numbers::pi * i / CIRCLE_SEGMENTS;
				const Point3 next = Add(Add(center, u, radius * std::cos(angle)), v, radius * std::sin(angle));
				if (!dashed || (i % 2) == 0)
					Line(draw, view, previous, next, color, thickness);
				previous = next;
			}
		}

		/* @brief Two unit vectors perpendicular to `axis` (and to each other). */
		void Basis(const Point3 &axis, Point3 &u, Point3 &v)
		{
			const Point3 helper = std::abs(axis.y) < 0.9 ? Point3{ 0.0, 1.0, 0.0 } : Point3{ 1.0, 0.0, 0.0 };
			u = Normalized(Cross(axis, helper));
			v = Cross(axis, u);
		}

		/* @brief A cone from apex along axis: its rim at `length`, four edges; past 90 degrees a sphere's cap instead. */
		void Cone(ImDrawList *draw, const ViewportView &view, const Point3 &apex, const Point3 &axis, const double halfAngleDeg, const double length,
			const ImU32 color, const float thickness, const bool dashed = false)
		{
			Point3 u, v;
			Basis(axis, u, v);
			const double angle = std::clamp(halfAngleDeg, 0.5, 179.5) * DEG_TO_RAD;
			const double along = length * std::cos(angle);
			const double radius = length * std::sin(angle);
			const Point3 rimCenter = Add(apex, axis, along);
			Circle(draw, view, rimCenter, u, v, radius, color, thickness, dashed);
			for (int i = 0; i < 4; ++i)
			{
				const double a = 0.5 * std::numbers::pi * i;
				const Point3 rim = Add(Add(rimCenter, u, radius * std::cos(a)), v, radius * std::sin(a));
				Line(draw, view, apex, rim, color, thickness);
			}
		}

		void Sphere(ImDrawList *draw, const ViewportView &view, const Point3 &center, const double radius, const ImU32 color, const float thickness,
			const bool dashed = false)
		{
			Circle(draw, view, center, { 1.0, 0.0, 0.0 }, { 0.0, 0.0, 1.0 }, radius, color, thickness, dashed);
			Circle(draw, view, center, { 1.0, 0.0, 0.0 }, { 0.0, 1.0, 0.0 }, radius, color, thickness, dashed);
			Circle(draw, view, center, { 0.0, 1.0, 0.0 }, { 0.0, 0.0, 1.0 }, radius, color, thickness, dashed);
		}

		/* @brief The icon's radius on screen at a world point (Preferences: meters that scale with zoom, or fixed pixels). */
		float IconRadius(const ViewportView &view, const Point3 &world)
		{
			const EditorPreferences &preferences = EditorPreferences::Get();
			const float dpi = ImGui::GetStyle().FontScaleDpi;
			if (!preferences.lightIconScales)
				return preferences.lightIconPixels * dpi;
			return std::clamp(static_cast<float>(preferences.lightIconMeters * view.PixelsPerMeter(world)), 2.0f * dpi, 64.0f * dpi);
		}

		/* @brief A light's color for its icon: its first billboard's or spill's tint (white when it has none). */
		ImU32 LightColor(const XPlane::ResolvedLight *resolved, const float alpha)
		{
			float rgb[3] = { 1.0f, 1.0f, 1.0f };
			const float *source = nullptr;
			if (resolved && !resolved->billboards.empty())
				source = resolved->billboards.front().color;
			else if (resolved && !resolved->spills.empty())
				source = resolved->spills.front().color;
			if (source)
			{
				const float peak = std::max({ source[0], source[1], source[2], 1e-3f });
				for (int c = 0; c < 3; ++c)
					rgb[c] = std::clamp(source[c] / peak, 0.0f, 1.0f);
			}
			return ImGui::ColorConvertFloat4ToU32(ImVec4(rgb[0], rgb[1], rgb[2], alpha));
		}

		bool GetDrawnPosition(const int light, Point3 &world)
		{
			float position[3];
			if (!LightingEditor::GetLightWorld(light, position))
				return false;
			world = ToPoint(position);
			const State &s = S();
			if (s.dragging && s.dragLight == light)
				world = Transform(s.delta, ToPoint(s.dragStart));
			return true;
		}

		/* @brief Ray / triangle (Moller-Trumbore): the distance along the ray, or a negative number for a miss. */
		double RayTriangle(const Point3 &origin, const Point3 &direction, const Point3 &a, const Point3 &b, const Point3 &c)
		{
			const Point3 e1 = Add(b, a, -1.0);
			const Point3 e2 = Add(c, a, -1.0);
			const Point3 p = Cross(direction, e2);
			const double det = Dot(e1, p);
			if (std::abs(det) < 1e-12)
				return -1.0;
			const double inverse = 1.0 / det;
			const Point3 t = Add(origin, a, -1.0);
			const double u = Dot(t, p) * inverse;
			if (u < 0.0 || u > 1.0)
				return -1.0;
			const Point3 q = Cross(t, e1);
			const double v = Dot(direction, q) * inverse;
			if (v < 0.0 || u + v > 1.0)
				return -1.0;
			const double distance = Dot(e2, q) * inverse;
			return distance > 1e-6 ? distance : -1.0;
		}
	}

	Options &GetOptions()
	{
		return S().options;
	}

	int HitTest(const ViewportView &view, const ImVec2 &screen)
	{
		const XPlane::LightDocument *document = LightingEditor::GetDocument();
		if (!document || !view.valid)
			return -1;
		int best = -1;
		float bestDistance = std::numeric_limits<float>::max();
		for (int i = 0; i < static_cast<int>(document->lights.size()); ++i)
		{
			Point3 world;
			ImVec2 at;
			if (!GetDrawnPosition(i, world) || !view.WorldToScreen(world, at))
				continue;
			const float dx = at.x - screen.x, dy = at.y - screen.y;
			const float distance = std::sqrt(dx * dx + dy * dy);
			if (distance <= IconRadius(view, world) + PICK_SLOP * ImGui::GetStyle().FontScaleDpi && distance < bestDistance)
			{
				best = i;
				bestDistance = distance;
			}
		}
		return best;
	}

	bool OnViewportGui(EditorContext *, const ViewportView &view, const bool allowInput)
	{
		State &s = S();
		const XPlane::LightDocument *document = LightingEditor::GetDocument();
		if (!document || !view.valid)
		{
			s.dragging = false;
			return false;
		}

		// The move gizmo on the selected light (legacy lights stay put)
		bool gizmoHasMouse = false;
		const int selected = LightingEditor::GetSelected();
		float position[3];
		if (selected >= 0 && !document->lights[static_cast<size_t>(selected)].readOnly && LightingEditor::GetLightWorld(selected, position))
		{
			ViewportGizmo::Frame frame;
			frame.pivot = ToPoint(position);
			ViewportGizmo::Options options;
			options.mode = ViewportGizmo::Mode::Translate;
			options.handles = ViewportGizmo::Handle::Everything;
			const ViewportGizmo::Result result = ViewportGizmo::Manipulate(GIZMO_OWNER, view, frame, options, allowInput);
			if (result.started && !s.dragging)
			{
				s.dragging = true;
				s.dragLight = selected;
				std::copy_n(position, 3, s.dragStart);
			}
			if (s.dragging && (result.active || result.finished))
				s.delta = result.delta;
			if (s.dragging && result.finished)
			{
				// Into the light's own space: the inverse of its animation group's world transform now
				const Point3 moved = Transform(s.delta, ToPoint(s.dragStart));
				const int light = s.dragLight;
				// The document may have changed under the drag (an undo by key): the light must still be there
				const bool present = light >= 0 && static_cast<size_t>(light) < document->lights.size() && !document->lights[static_cast<size_t>(light)].readOnly;
				const int node = present ? document->lights[static_cast<size_t>(light)].node : -1;
				xMath::Matrix world;
				if (!LightingEditor::GetNodeWorld(node, world))
					LightingEditor::GetNodeWorld(-1, world);
				const Point3 local = TransformPoint(world.Inverted(), moved);
				LightingEditor::Edit("Move light", [light, local](XPlane::LightDocument &edited)
				{
					if (light < 0 || static_cast<size_t>(light) >= edited.lights.size() || edited.lights[static_cast<size_t>(light)].readOnly)
						return false;
					XPlane::EditableLight &target = edited.lights[static_cast<size_t>(light)];
					target.position[0] = static_cast<float>(local.x);
					target.position[1] = static_cast<float>(local.y);
					target.position[2] = static_cast<float>(local.z);
					return true;
				});
			}
			if (s.dragging && !result.active)
				s.dragging = false;
			gizmoHasMouse = result.hovered || result.active;
		}
		else
		{
			s.dragging = false;
		}
		if (gizmoHasMouse)
			return true;

		// Clicks: an icon selects its light, a click on nothing clears the selection (drags stay the camera's)
		const ImVec2 mouse = ImGui::GetMousePos();
		if (allowInput && view.Contains(mouse) && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		{
			s.pressOnImage = true;
			const int hit = HitTest(view, mouse);
			if (hit >= 0)
			{
				LightingEditor::Select(hit);
				s.pressOnImage = false;
				return true;
			}
		}
		if (s.pressOnImage && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
		{
			const ImVec2 drag = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0f);
			if (allowInput && std::sqrt(drag.x * drag.x + drag.y * drag.y) < CLICK_SLOP * ImGui::GetStyle().FontScaleDpi)
				LightingEditor::Select(-1);
			s.pressOnImage = false;
		}
		return allowInput && view.Contains(mouse) && HitTest(view, mouse) >= 0;
	}

	void Draw(const ViewportView &view)
	{
		const State &s = S();
		const XPlane::LightDocument *document = LightingEditor::GetDocument();
		if (!document || !view.valid)
			return;

		ImDrawList *draw = ImGui::GetWindowDrawList();
		const ImVec2 imageMax(view.imageMin.x + view.imageSize.x, view.imageMin.y + view.imageSize.y);
		draw->PushClipRect(view.imageMin, imageMax, true);
		const float dpi = ImGui::GetStyle().FontScaleDpi;
		const int selected = LightingEditor::GetSelected();
		const ImU32 reachColor = EditorTheme::ToU32(ImVec4(0.45f, 0.80f, 1.0f, 0.75f));
		const ImU32 falloffColor = EditorTheme::ToU32(ImVec4(0.45f, 0.80f, 1.0f, 0.40f));
		const ImU32 beamColor = EditorTheme::ToU32(ImVec4(1.0f, 0.78f, 0.30f, 0.85f));
		const ImU32 spriteColor = EditorTheme::ToU32(ImVec4(1.0f, 1.0f, 1.0f, 0.55f));
		const ImU32 outline = EditorTheme::ToU32(ImVec4(0.05f, 0.05f, 0.05f, 0.9f));
		const ImU32 selectedRing = EditorTheme::ToU32(EditorTheme::Palette::Warning);
		const ImU32 hovered = EditorTheme::ToU32(EditorTheme::Palette::AccentHovered);
		const int hoveredLight = view.Contains(ImGui::GetMousePos()) ? HitTest(view, ImGui::GetMousePos()) : -1;

		for (int i = 0; i < static_cast<int>(document->lights.size()); ++i)
		{
			Point3 world;
			if (!GetDrawnPosition(i, world))
				continue;
			const bool isSelected = i == selected;
			const XPlane::ResolvedLight *resolved = LightingEditor::GetResolved(i);
			const XPlane::EditableLight &light = document->lights[static_cast<size_t>(i)];

			// Shapes: of the selected light, or of every light
			if (resolved && (isSelected || s.options.allLights))
			{
				const XPlane::LightShapes shapes = XPlane::ComputeLightShapes(*resolved);
				xMath::Matrix node;
				if (!LightingEditor::GetNodeWorld(light.node, node))
					LightingEditor::GetNodeWorld(-1, node);
				const float thickness = (isSelected ? 2.0f : 1.0f) * dpi;
				if (s.options.reach && shapes.hasReach)
				{
					const Point3 axis = Normalized(TransformDirection(node, shapes.reachDirection));
					if (shapes.reachHalfAngleDeg >= 179.0f)
					{
						Sphere(draw, view, world, shapes.reach, reachColor, thickness);
						Sphere(draw, view, world, shapes.falloff, falloffColor, thickness, true);
					}
					else
					{
						Cone(draw, view, world, axis, shapes.reachHalfAngleDeg, shapes.reach, reachColor, thickness);
						Cone(draw, view, world, axis, shapes.reachHalfAngleDeg, shapes.falloff, falloffColor, thickness, true);
					}
				}
				if (s.options.beams && shapes.hasBeam)
				{
					const Point3 axis = Normalized(TransformDirection(node, shapes.beamDirection));
					const double length = std::max(1.0, 40.0 / std::max(view.PixelsPerMeter(world), 1e-3));	// About 40 px long
					Cone(draw, view, world, axis, shapes.beamHalfAngleDeg, length, beamColor, thickness);
				}
				if (s.options.sprites)
				{
					ImVec2 at;
					if (view.WorldToScreen(world, at))
					{
						const double distance = std::sqrt(Dot(Add(world, view.eye, -1.0), Add(world, view.eye, -1.0)));
						for (const XPlane::LightBillboardSpec &billboard : resolved->billboards)
						{
							const float half = static_cast<float>(XPlane::GetBillboardRadius(billboard, static_cast<float>(distance)) * view.PixelsPerMeter(world));
							if (half >= 2.0f * dpi)
								draw->AddRect(ImVec2(at.x - half, at.y - half), ImVec2(at.x + half, at.y + half), spriteColor, 0.0f, 0, dpi);
						}
					}
				}
			}

			// The icon: the light's color, ringed; the selection in the warning yellow, a hovered one in the accent
			ImVec2 at;
			if (!s.options.icons || !view.WorldToScreen(world, at))
				continue;
			const float radius = IconRadius(view, world);
			draw->AddCircleFilled(at, radius, LightColor(resolved, light.readOnly ? 0.45f : 0.95f), 20);
			draw->AddCircle(at, radius, outline, 20, 1.5f * dpi);
			if (isSelected)
				draw->AddCircle(at, radius + 3.0f * dpi, selectedRing, 24, 2.0f * dpi);
			else if (i == hoveredLight)
				draw->AddCircle(at, radius + 2.0f * dpi, hovered, 24, 1.5f * dpi);
			if (light.lines.size() > 1 && radius >= 6.0f * dpi)
				draw->AddText(ImVec2(at.x + radius + 2.0f * dpi, at.y - radius - 2.0f * dpi), outline, std::to_string(light.lines.size()).c_str());
		}
		draw->PopClipRect();

		ViewportGizmo::Draw(view);
	}

	void AcceptDrop(const ViewportView &view)
	{
		const ImVec2 mouse = ImGui::GetMousePos();
		if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(LIGHT_PAYLOAD))
		{
			const std::string name = static_cast<const char *>(payload->Data);
			float position[3] = { 0.0f, 0.0f, 0.0f };
			ScreenToSurface(view, mouse, position);
			LightingEditor::AddLight(name, position);
		}
		if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(EditorXPlane::ASSET_PAYLOAD))
		{
			const std::string path = static_cast<const char *>(payload->Data);
			if (XPlane::GetAssetType(path) == XPlane::AssetType::Object)
				LightingEditor::OpenLibraryAsset(path);
		}
	}

	bool ScreenToSurface(const ViewportView &view, const ImVec2 &screen, float out[3])
	{
		Point3 origin, direction;
		view.ScreenRay(screen, origin, direction);

		// The object's triangles where they are drawn now (static ones at the stage's origin, animated ones posed)
		double nearest = std::numeric_limits<double>::max();
		if (const XPlane::Obj8Data *data = LightingEditor::GetObjectData())
		{
			std::vector<xMath::Matrix> nodes(data->nodes.size());
			std::vector<bool> posed(data->nodes.size(), false);
			xMath::Matrix root;
			const bool hasRoot = LightingEditor::GetNodeWorld(-1, root);
			for (size_t i = 0; i < nodes.size(); ++i)
				posed[i] = LightingEditor::GetNodeWorld(static_cast<int>(i), nodes[i]);
			for (const XPlane::Obj8Batch &batch : data->batches)
			{
				const bool animated = batch.node >= 0 && static_cast<size_t>(batch.node) < nodes.size() && posed[static_cast<size_t>(batch.node)];
				const xMath::Matrix &world = animated ? nodes[static_cast<size_t>(batch.node)] : root;
				const bool transform = animated || hasRoot;
				for (const XPlane::Obj8Batch::Range &range : batch.ranges)
				{
					for (uint32_t k = range.offset; k + 2 < range.offset + range.count && k + 2 < data->indices.size(); k += 3)
					{
						Point3 corner[3];
						bool valid = true;
						for (int c = 0; c < 3; ++c)
						{
							const uint32_t index = data->indices[k + static_cast<uint32_t>(c)];
							if (index >= data->vertices.size())
							{
								valid = false;
								break;
							}
							const Point3 p = ToPoint(data->vertices[index].position);
							corner[c] = transform ? TransformPoint(world, p) : p;
						}
						if (!valid)
							continue;
						const double distance = RayTriangle(origin, direction, corner[0], corner[1], corner[2]);
						if (distance > 0.0 && distance < nearest)
							nearest = distance;
					}
				}
			}
		}
		Point3 hit;
		if (nearest < std::numeric_limits<double>::max())
			hit = Add(origin, direction, nearest);
		else if (!view.RayToPlane(screen, 0.0, hit))
			return false;
		out[0] = static_cast<float>(hit.x);
		out[1] = static_cast<float>(hit.y);
		out[2] = static_cast<float>(hit.z);
		return true;
	}

	bool DrawPreferences()
	{
		EditorPreferences &preferences = EditorPreferences::Get();
		bool changed = false;
		ImGui::SeparatorText(Tr("Lighting Editor"));
		if (EditorUI::BeginPropertyGrid("##LightingPreferences"))
		{
			EditorUI::PropertyLabel("Light icons");
			int mode = preferences.lightIconScales ? 0 : 1;
			const char *modes[] = { Tr("Scale with zoom"), Tr("Fixed size on screen") };
			if (ImGui::Combo("##LightIconMode", &mode, modes, 2))
			{
				preferences.lightIconScales = mode == 0;
				changed = true;
			}
			EditorUI::ItemTooltip("Scale with zoom: the icon is a size in meters, small from far away. Fixed size: it keeps its size in pixels");

			EditorUI::PropertyLabel("Icon size");
			if (preferences.lightIconScales)
				changed |= ImGui::SliderFloat("##LightIconMeters", &preferences.lightIconMeters, 0.02f, 2.0f, "%.2f m", ImGuiSliderFlags_Logarithmic);
			else
				changed |= ImGui::SliderFloat("##LightIconPixels", &preferences.lightIconPixels, 3.0f, 32.0f, "%.0f px");
			EditorUI::ItemTooltip("The icon's radius");
			EditorUI::EndPropertyGrid();
		}
		return changed;
	}
}

// -------------------------------------------------------
