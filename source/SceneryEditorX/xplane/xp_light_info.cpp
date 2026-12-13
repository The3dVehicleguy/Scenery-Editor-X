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
 * xp_light_info.cpp
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#include "xp_light_info.h"
#include "xp_light_edit.h"
#include <algorithm>
#include <cmath>
#include <numbers>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace
	{
		constexpr float RAD_TO_DEG = 180.0f / std::numbers::pi_v<float>;

		float Length(const float v[3])
		{
			return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
		}

		void Normalized(const float v[3], float out[3])
		{
			const float length = Length(v);
			for (int i = 0; i < 3; ++i)
				out[i] = length > 1e-6f ? v[i] / length : (i == 2 ? 1.0f : 0.0f);
		}

		bool IsFlashing(const float frequency, const LightProcessor processor)
		{
			return frequency > 0.0f || processor == LightProcessor::Strobe || processor == LightProcessor::Rabbit ||
				   processor == LightProcessor::WigWag || processor == LightProcessor::WigWag2;
		}
	}

	std::string GetLightGroup(const std::string &name)
	{
		const size_t underscore = name.find('_');
		if (underscore == std::string::npos || underscore == 0)
			return "other";
		return name.substr(0, underscore);
	}

	std::vector<LightSummary> SummarizeCatalog(const LightCatalog &catalog)
	{
		std::vector<LightSummary> out;
		for (const LightDefinition *definition : catalog.GetDefinitions())
		{
			LightSummary summary;
			summary.name = definition->name;
			summary.group = GetLightGroup(definition->name);
			summary.params = definition->params;
			for (const LightRecord &record : definition->records)
			{
				if (record.type == LightRecordType::BillboardSW || record.type == LightRecordType::SpillSW)
					summary.dataref = true;
			}

			// What it draws with the arguments a new light gets
			Obj8Light light;
			light.kind = definition->params.empty() ? Obj8Light::Kind::Named : Obj8Light::Kind::Param;
			light.name = definition->name;
			EditableLight editable;
			editable.kind = light.kind;
			editable.name = definition->name;
			editable.args = DefaultLightArgs(*definition);
			light = ToObj8Light(editable);

			ResolvedLight resolved;
			catalog.Resolve(light, resolved);
			for (const LightBillboardSpec &billboard : resolved.billboards)
			{
				if (!summary.billboard && !billboard.customTexture)
				{
					summary.hasCell = true;
					std::copy_n(billboard.uv, 4, summary.cell);
				}
				summary.billboard = true;
				summary.photometric |= billboard.IsPhotometric();
				summary.directional |= Length(billboard.direction) > 1e-4f && billboard.width < 1.0f;
				summary.flashing |= IsFlashing(billboard.frequency, billboard.processor);
			}
			for (const LightSpillSpec &spill : resolved.spills)
			{
				summary.spill = true;
				summary.photometric |= spill.IsPhotometric();
				summary.directional |= spill.IsSpot();
				summary.flashing |= IsFlashing(spill.frequency, spill.processor);
			}
			out.push_back(std::move(summary));
		}
		// Case-insensitively ("airplane" among "CL", "HGV"... rather than after every capital)
		const auto lower = [](std::string text)
		{
			for (char &c : text)
				c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
			return text;
		};
		std::sort(out.begin(), out.end(), [&lower](const LightSummary &a, const LightSummary &b)
		{
			const std::string groupA = lower(a.group), groupB = lower(b.group);
			if (groupA != groupB)
				return groupA < groupB;
			return a.group != b.group ? a.group < b.group : a.name < b.name;
		});
		return out;
	}

	LightShapes ComputeLightShapes(const ResolvedLight &light)
	{
		LightShapes shapes;
		for (const LightSpillSpec &spill : light.spills)
		{
			const float range = spill.GetRange();
			if (shapes.hasReach && range <= shapes.reach)
				continue;
			shapes.hasReach = true;
			shapes.reach = range;
			shapes.falloff = range * 0.5f;
			if (spill.IsSpot())
			{
				shapes.reachHalfAngleDeg = std::acos(std::clamp(spill.width, -1.0f, 1.0f)) * RAD_TO_DEG;
				Normalized(spill.direction, shapes.reachDirection);
			}
			else
			{
				shapes.reachHalfAngleDeg = 180.0f;
			}
		}

		for (const LightBillboardSpec &billboard : light.billboards)
		{
			const float length = Length(billboard.direction);
			if (length < 1e-4f || billboard.width >= 1.0f)
				continue;	// Omnidirectional (EvaluateBillboardDirectionality)

			float cosine = 0.0f;
			if (billboard.IsPhotometric() && length < 1.01f)
			{
				if (billboard.width <= -1.0f)
					continue;
				cosine = billboard.width;
			}
			else
			{
				cosine = -billboard.width / length;
				if (cosine <= -1.0f)
					continue;	// Visible from every side
			}
			shapes.hasBeam = true;
			shapes.beamHalfAngleDeg = std::acos(std::clamp(cosine, -1.0f, 1.0f)) * RAD_TO_DEG;
			Normalized(billboard.direction, shapes.beamDirection);
			break;
		}
		return shapes;
	}

}

// -------------------------------------------------------
