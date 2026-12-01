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
 * xp_obj8_writer.h
 * -------------------------------------------------------
 * Created: 30/11/2026
 * -------------------------------------------------------
 */
#pragma once
#include "xp_obj8.h"
#include <string>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * Writes static OBJ8 meshes back out as text, per
	 * https://developer.x-plane.com/article/obj8-file-format-specification/. Standard library only.
	 *
	 * ParseObj8 is the definition of what is written: parsing the output gives the same Obj8Data (every float reads
	 * back bit for bit, the line numbers and diagnostics aside), and writing that again gives the same text. Written:
	 *  - the header (I / 800 / OBJ), the texture and material directives (TEXTURE, TEXTURE_LIT, TEXTURE_NORMAL with
	 *    its ratio or TEXTURE_MAP normal, NORMAL_METALNESS, TEXTURE_MAP material_gloss / gloss,
	 *    TEXTURE_DRAPED(_NORMAL), NORMAL_TRANSLUCENCY, TEXTURE_CONTROL / MODULATOR / TERRAIN, BLEND_GLASS, BLEND_HASH,
	 *    SUPER_ROUGHNESS, WEATHER, WEATHER_TRANSPARENT, SNOW_ALBEDO_LUMA, DECAL_LIB, PARTICLE_SYSTEM), the GLOBAL_*
	 *    fields and TILTED;
	 *  - POINT_COUNTS, the VT table, the index table as IDX10 rows then IDX;
	 *  - ATTR_layer_group(_draped) and ATTR_LOD_draped, then each LOD (ATTR_LOD; geometry outside any LOD first) with
	 *    its batches in order, each preceded by the ATTR_* lines that take the draw state from the previous batch's to
	 *    its own, then TRIS per range, and the LOD's lights (LIGHT_NAMED, LIGHT_PARAM, LIGHT_CUSTOM,
	 *    LIGHT_SPILL_CUSTOM).
	 *
	 * The reader carries the draw state over an ATTR_LOD; X-Plane's own exporters do too. At the start of each LOD
	 * every setting that changes how X-Plane draws is still written when it differs from the default, so the object
	 * draws the same if a reader starts each LOD from the default state.
	 *
	 * What the reader normalizes comes back normalized: batches are written grouped by LOD (in order within each LOD),
	 * consecutive batches with the same state and touching ranges come back merged, and empty ranges are left out.
	 *
	 * Refused, with the reason, rather than written partly: animation (ANIM groups, hide / show rules), manipulators,
	 * decal directives, VLINE / LINES and VLIGHT / LIGHTS geometry, cockpit geometry, commands the reader didn't know,
	 * indices or ranges past their tables, non-finite numbers, texts that wouldn't read back as written (a path that
	 * starts or ends with a blank or holds a line break or '#', a name or dataref that isn't one word) and states no
	 * command sequence gives the reader.
	 */

	/* @brief Writes a static OBJ8 mesh as text; false (and *error, a readable reason) for what it can't write. */
	bool WriteObj8(const Obj8Data &data, std::string &out, std::string *error = nullptr);
}

// -------------------------------------------------------
