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
 * xp_light_edit.h
 * -------------------------------------------------------
 * Created: 29/11/2026
 * -------------------------------------------------------
 */
#pragma once
#include "xp_lights.h"
#include "xp_obj8.h"
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * The Lighting Editor's view of an OBJ's lights (issue #110): the light commands of an OBJ8 file as an editable
	 * list, and the file written back with only its light lines changed. Every other byte of the file (geometry,
	 * attributes, comments, line endings, lights in inactive IF / ELSE branches) is kept as it was.
	 *
	 * Lights repeated with identical commands in several LOD bands (outside animation groups) are one light here, as
	 * Laminar asks authors to repeat lights in every LOD: an edit rewrites every copy, a delete removes every copy, and
	 * a new light is written into every band.
	 *
	 * This header only depends on the standard library so the editing can be unit tested without the engine.
	 */

	/* @brief One light as the Lighting Editor edits it. */
	struct EditableLight
	{
		Obj8Light::Kind kind = Obj8Light::Kind::Named;	// Legacy lights (LIGHTS rows) are readOnly
		std::string name;								// Named / Param
		float position[3] = { 0.0f, 0.0f, 0.0f };		// In the file's space (local to its animation group)
		std::vector<std::string> args;					// Words after the position as written ("150cd" kept); Custom /
														// SpillCustom: 9 numbers then the dataref word
		int node = -1;									// Animation group (read-only); new lights: -1
		std::vector<int> lods;							// LOD of each copy (-1 without ATTR_LOD), parallel to lines
		std::vector<uint32_t> lines;					// 1-based source line of each copy; empty for a new light
		bool readOnly = false;
	};

	/* @brief Where new lights go in one LOD band (the whole file when it has no ATTR_LOD). */
	struct LightLodBand
	{
		int lod = -1;
		uint32_t lastLightLine = 0;		// Last light outside animation groups and IF blocks, 0 when none
		uint32_t lastCommandLine = 0;	// Last command outside IF blocks (before the next ATTR_LOD), 0 when none
	};

	/* @brief An OBJ's lights, ready to edit and write back into the text they came from. */
	struct LightDocument
	{
		std::vector<EditableLight> lights;		// In file order of their first copies
		std::vector<LightLodBand> bands;		// One per ATTR_LOD (one band when the file has none)
		std::vector<uint32_t> originalLines;	// Every light line of the parsed file, ascending
		bool crlf = false;						// The file's lines end in CR LF (new lines are written that way)
	};

	/**
	 * @brief Builds the light document of an OBJ.
	 * @param text The OBJ's text.
	 * @param data The same text parsed (ParseObj8): its lights carry their source lines.
	 * @param out Receives the document; cleared first.
	 * @param error Receives why it failed (optional).
	 * @return False when a parsed light's line doesn't hold a light command (text and data don't match).
	 */
	bool BuildLightDocument(std::string_view text, const Obj8Data &data, LightDocument &out, std::string *error = nullptr);

	/* @brief A light's command as written for a new line ("LIGHT_PARAM name x y z a b c"); empty for legacy lights. */
	std::string FormatLightCommand(const EditableLight &light);

	/* @brief A number the shortest way that reads back the same, without an exponent; 0 for zero, NaN and infinities. */
	std::string FormatLightNumber(float value);

	/**
	 * @brief Writes the document's lights into the text it was built from: edited lights replace their lines (keeping
	 * each line's indentation, word spacing, trailing # comment or blanks and line ending), deleted lights lose their
	 * lines, new lights are inserted into every LOD band (after the band's last light, else after its last command).
	 * The rest of the text is copied byte for byte.
	 * @param text The text the document was built from.
	 * @param document The edited document.
	 * @param out Receives the new text (untouched on failure).
	 * @param error Receives why it failed (optional).
	 * @return False when a light's source line no longer holds a light command (the text isn't the one it was built
	 * from), a new light has no command to write (a legacy entry) or no line to follow (an empty file), or a light it
	 * writes has a name or argument that wouldn't read back as one word (empty, a blank or line break, or a '#').
	 */
	bool ApplyLightEdits(std::string_view text, const LightDocument &document, std::string &out, std::string *error = nullptr);

	/**
	 * @brief After ApplyLightEdits changed lights in place (the same lights on the same lines, in the same animation
	 * groups and LODs, no word that reads back as two, none made the same as another light), brings the parse up to
	 * date without parsing the new text: `edited` is then the document BuildLightDocument would read from it and
	 * `data`'s lights what ParseObj8 would give (a slider dragged on a large object).
	 * @param current The document the edit started from (built from `data`).
	 * @param edited The edited copy of it.
	 * @param data The object parsed from the text `current` was built from: its edited lights are updated.
	 * @return False, `data` untouched, when the edit isn't in place: parse the new text instead.
	 */
	bool UpdateLightsInPlace(const LightDocument &current, const LightDocument &edited, Obj8Data &data);

	/* @brief The OBJ light an editable light stands for (node and LOD left at -1), for LightCatalog::Resolve(). */
	Obj8Light ToObj8Light(const EditableLight &light);

	/**
	 * @brief Arguments for a new LIGHT_PARAM light, by lights.txt parameter name: R G B A SIZE 1, INTENSITY 1000cd,
	 * DX DY DZ 0 0 1 (a light's front faces south), WIDTH 0.5, DIR_MAG 1, NEG_ONE -1, anything else 0.
	 */
	std::vector<std::string> DefaultLightArgs(const LightDefinition &definition);

	/* @brief Arguments for a new LIGHT_CUSTOM / LIGHT_SPILL_CUSTOM light (white, no dataref). */
	std::vector<std::string> DefaultCustomLightArgs(Obj8Light::Kind kind);

}

// -------------------------------------------------------
