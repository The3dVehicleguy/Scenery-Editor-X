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
 * xp_lights.h
 * -------------------------------------------------------
 * Created: 17/10/2026
 * -------------------------------------------------------
 */
#pragma once
#include "xp_obj8.h"
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * X-Plane's built-in light definitions (Resources/bitmaps/world/lites/lights.txt), described in
	 * https://developer.x-plane.com/article/lights-txt-file-format/
	 *
	 * A named light is a group of records: camera-facing billboards cut from the lights texture and "spill" that
	 * lights the surroundings. OBJ lights (LIGHT_NAMED, LIGHT_PARAM, LIGHT_CUSTOM, LIGHT_SPILL_CUSTOM, LIGHTS) are
	 * resolved against the catalog into concrete billboard and spill specs; drawing them is the scene's job.
	 *
	 * Conventions (from the file): a light's front faces south (+Z); billboard cells are "size column row" in units
	 * of the cell size with (0, 0) in the lower-left corner; a size written as "<n>cd" is a photometric intensity.
	 *
	 * This header only depends on the standard library so the catalog can be unit tested without the engine.
	 */

	/* @brief Record types of lights.txt. */
	enum class LightRecordType : uint8_t
	{
		BillboardHW,		// R G B A SIZE CELL_SIZE X Y DX DY DZ WIDTH FREQ PHASE AMP DAY
		BillboardSW,		// R G B A SIZE CELL_SIZE X Y DX DY DZ WIDTH DREF
		SpillHWDir,			// R G B A SIZE DX DY DZ WIDTH DAY
		SpillHWFlash,		// R G B A SIZE FREQ PHASE AMP DAY
		SpillSW,			// R G B A SIZE DX DY DZ WIDTH DREF
		SpillGround,		// SIZE CELL_SIZE X Y (v8 ground quads)
		SpillGroundReverse
	};

	/* @brief One overload line, with its arguments kept as written (numbers, "<n>cd" or parameter names). */
	struct LightRecord
	{
		LightRecordType type = LightRecordType::BillboardHW;
		std::vector<std::string> args;
	};

	/* @brief Every record of one light name, plus its LIGHT_PARAM_DEF parameter names in OBJ argument order. */
	struct LightDefinition
	{
		std::string name;
		std::vector<std::string> params;
		std::vector<LightRecord> records;
	};

	/* @brief How an X-Plane "processing" dataref drives a software light the editor emulates. */
	enum class LightProcessor : uint8_t
	{
		None,		// Steady (no dataref, or one the editor can't emulate)
		Strobe,		// Short flash once a second
		Rabbit,		// Sequenced flashes, twice a second
		WigWag,		// On for the first half of each second (sim/graphics/animation/lights/wigwag)
		WigWag2,	// On for the second half, while WigWag is off (.../wigwag2): runway guard lights alternate in pairs
		Vasi		// White above the glide slope, red below
	};

	/* @brief A billboard ready to place: everything except the camera-dependent terms. */
	struct LightBillboardSpec
	{
		float color[4] = { 1.0f, 1.0f, 1.0f, 1.0f };	// Tint; alpha is a master dimmer
		float size = 1.0f;								// Billboard size constant (legacy lights)
		float intensity = 0.0f;							// Candela when > 0 (X-Plane 12 photometric lights)
		float uv[4] = { 0.0f, 0.0f, 1.0f, 1.0f };		// s0 t0 s1 t1, lower-left origin
		float direction[3] = { 0.0f, 0.0f, 0.0f };		// Object space; zero = omnidirectional
		float width = 1.0f;								// See EvaluateBillboardDirectionality()
		float frequency = 0.0f;							// Flash (Hz), 0 = steady
		float phase = 0.0f;								// Seconds
		float amplitude = 0.0f;
		bool day = false;								// DAY flag: also on in daylight
		bool customTexture = false;						// LIGHT_CUSTOM: uv addresses the object's own texture
		bool axial = false;								// Negative size: hangs off the direction axis
		LightProcessor processor = LightProcessor::None;

		[[nodiscard]] bool IsPhotometric() const { return intensity > 0.0f; }
	};

	/* @brief Light cast onto the surroundings (a point or spot light). */
	struct LightSpillSpec
	{
		float color[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
		float size = 1.0f;								// Reach in meters (legacy lights)
		float intensity = 0.0f;							// Candela when > 0
		float direction[3] = { 0.0f, 0.0f, 0.0f };		// Object space; zero = omnidirectional
		float width = 1.0f;								// Cosine of the half cone angle; >= 1 = omnidirectional
		float frequency = 0.0f;
		float phase = 0.0f;
		float amplitude = 0.0f;
		bool day = false;
		LightProcessor processor = LightProcessor::None;

		[[nodiscard]] bool IsPhotometric() const { return intensity > 0.0f; }
		[[nodiscard]] bool IsSpot() const;

		/* @brief Distance in meters the spill reaches. */
		[[nodiscard]] float GetRange() const;
	};

	/* @brief What an OBJ light command turned into. */
	struct ResolvedLight
	{
		std::vector<LightBillboardSpec> billboards;
		std::vector<LightSpillSpec> spills;
	};

	/**
	 * @class LightCatalog
	 * @brief The parsed lights.txt: light definitions by name and the billboard texture grid.
	 */
	class LightCatalog
	{
	public:
		/**
		 * @brief Parses lights.txt text.
		 * @param text The whole file.
		 * @param error Receives a description when the header is wrong (optional).
		 * @return False when the text is not a lights.txt file.
		 */
		bool Parse(std::string_view text, std::string *error = nullptr);

		/* @brief Reads and parses a lights.txt file. */
		bool Load(const std::filesystem::path &path, std::string *error = nullptr);

		[[nodiscard]] bool IsLoaded() const { return !m_Lights.empty(); }
		[[nodiscard]] const std::filesystem::path &GetPath() const { return m_Path; }

		/* @brief The billboard texture as written (relative to the lights.txt folder). */
		[[nodiscard]] const std::string &GetTexture() const { return m_Texture; }
		[[nodiscard]] int GetDivisionsX() const { return m_DivisionsX; }
		[[nodiscard]] int GetDivisionsY() const { return m_DivisionsY; }
		[[nodiscard]] size_t GetLightCount() const { return m_Lights.size(); }

		/* @brief A light by name, or nullptr. */
		[[nodiscard]] const LightDefinition *Find(std::string_view name) const;

		/* @brief Every light definition, sorted by name. */
		[[nodiscard]] std::vector<const LightDefinition *> GetDefinitions() const;

		/**
		 * @brief Turns an OBJ light into billboard and spill specs.
		 * Named and parameterized lights come from the catalog (LIGHT_PARAM arguments replace the definition's
		 * parameter names); custom and legacy lights are built from their own arguments.
		 * @param light The OBJ light.
		 * @param out Receives the specs; cleared first.
		 * @param warning Receives why the light resolved to nothing (optional).
		 * @return False when nothing could be resolved (unknown name).
		 */
		bool Resolve(const Obj8Light &light, ResolvedLight &out, std::string *warning = nullptr) const;

	private:
		std::filesystem::path m_Path;
		std::string m_Texture;
		int m_DivisionsX = 16;
		int m_DivisionsY = 8;
		std::unordered_map<std::string, LightDefinition> m_Lights;
	};

	// -------------------------------------------------------
	// Light evaluation (camera and clock dependent terms)
	// -------------------------------------------------------

	/**
	 * @brief Flash brightness (0..1) for lights.txt FREQ / PHASE / AMP.
	 * A triangle wave: amplitudes above 1 clip it into a strobe, below 1 keep a floor of (1 - amp), and amplitudes
	 * above 1000 switch to a square wave with a pulse width of (amp - 1000) / 1000.
	 */
	float EvaluateFlash(float frequency, float phase, float amplitude, double timeSeconds);

	/**
	 * @brief How much of a directional billboard is visible from a direction.
	 * Photometric (candela) lights with a unit direction treat width as the cosine of the beam's half angle;
	 * legacy lights use X-Plane's constant term model, saturate(dot(direction, toCamera) + width), where the direction
	 * is pre-scaled to sharpen the beam.
	 * @param spec The billboard.
	 * @param directionWorld Its direction in world space (same length as the spec's).
	 * @param toCamera Unit vector from the light to the camera.
	 */
	float EvaluateBillboardDirectionality(const LightBillboardSpec &spec, const float directionWorld[3], const float toCamera[3]);

	/**
	 * @brief World-space half size of a billboard seen from a distance. Billboards shrink slower than perspective
	 * (lights.txt's decay exponent) so distant lights stay visible; photometric lights grow with intensity.
	 */
	float GetBillboardRadius(const LightBillboardSpec &spec, float distanceMeters);

	/**
	 * @struct PhotometricBillboardLayer
	 * @brief One of the three sprites X-Plane 12 draws a photometric (candela) billboard with, whatever cell its lights.txt
	 * line names: a small hard core, a wide glow and a large halo, each a fixed number of pixels wide on screen and each
	 * with its own fall-off with distance. The values are X-Plane 12.4.4's lights/photobb/ art controls.
	 */
	struct PhotometricBillboardLayer
	{
		int cell[2] = { 0, 0 };			// First atlas cell: column, row from the bottom (photobb/cellx, celly)
		int cells = 1;					// Width and height in cells (photobb/mult)
		float sizePixels = 1.0f;		// Width on screen (4 x photobb/size)
		float attenuation = 1.0f;		// photobb/attenuation
		float distanceExponent = -2.0f;	// photobb/dist_exp: luminance follows distance^exponent
		float exposureLimit = 0.0f;		// photobb/exp_lim: at most 2^limit times the exposure's reference luminance
	};

	/* @brief X-Plane 12.4.4's photometric billboard: core, glow, halo (drawn in this order). */
	inline constexpr PhotometricBillboardLayer PHOTOMETRIC_BILLBOARD_LAYERS[3] = {
		{ { 8, 4 }, 2, 4.0f * 0.85f, 4.25f, -1.75f, 10.75f },
		{ { 8, 6 }, 2, 4.0f * 24.0f, 0.00015f, -1.55f, 7.0f },
		{ { 8, 0 }, 4, 4.0f * 36.0f, 0.0009f, -2.8f, 2.0f },
	};

	/**
	 * @struct PhotometricBillboardSprite
	 * @brief One layer of a photometric billboard as it is drawn this frame.
	 */
	struct PhotometricBillboardSprite
	{
		float luminance = 0.0f;		// cd/m^2 for a tint of luminance 1 (lights.txt photometric tints are)
		float sizePixels = 0.0f;	// Width on screen; 0 = too dim to draw
	};

	/**
	 * @brief Nits per candela X-Plane 12's photometric billboards start from at an exposure (its lights/photobb/hack_*
	 * controls: 25,000 at EV100 6 and below, 1,000,000 at EV100 15 and above). Between the two the gain is interpolated
	 * in log2, as EV is (ASSUMPTION: the in-between curve isn't known).
	 */
	float GetPhotometricBillboardGain(float ev100);

	/**
	 * @brief How bright and how big one layer of a photometric billboard is drawn.
	 * The luminance is gain x candela x attenuation x distance^exponent, at most 2^exposureLimit reference luminances.
	 * A layer dimmer than 20 % of the reference luminance shrinks, to nothing at 1 % (lights/low_light_cutoff_begin, end),
	 * so faint layers of far lights cost nothing.
	 * @param layer The layer (PHOTOMETRIC_BILLBOARD_LAYERS).
	 * @param intensityCandela The light's intensity toward the camera: candela times its beam, flash and dimmers.
	 * @param distanceMeters Camera to light.
	 * @param gain GetPhotometricBillboardGain() for the frame's exposure.
	 * @param referenceNits The luminance the frame's exposure maps to 1 (1 / pre-exposure).
	 */
	PhotometricBillboardSprite EvaluatePhotometricBillboard(const PhotometricBillboardLayer &layer, float intensityCandela, float distanceMeters,
															float gain, float referenceNits);

	/* @brief A layer's texture rectangle (s0 t0 s1 t1, lower-left origin) in an atlas of divisionsX x divisionsY cells. */
	void GetPhotometricBillboardUv(const PhotometricBillboardLayer &layer, int divisionsX, int divisionsY, float uv[4]);

	/**
	 * @brief The mip chain of an sRGB-encoded RGBA8 image, averaged in linear light and encoded again, for an image
	 * uploaded in an sRGB format. Averaging the encoded values instead darkens small bright spots in each mip (a light
	 * sprite's core most of all), so distant sprites would lose most of their light.
	 * @param rgba width * height * 4 bytes.
	 * @param width Image width in texels.
	 * @param height Image height in texels.
	 * @return Every level from the image itself down to 1 x 1 (odd sizes clamp at the edge), RGBA8 each.
	 */
	std::vector<std::vector<uint8_t>> BuildLinearLightMips(const uint8_t *rgba, uint32_t width, uint32_t height);

	/* @brief The emulated processor for a software light's dataref (sim/graphics/animation/lights/...). */
	LightProcessor GetLightProcessor(std::string_view dataref);

	/**
	 * @brief Brightness (0..1) of a processed light at a time; Vasi returns 1 (its color changes instead).
	 * @param processor The light's processor (GetLightProcessor).
	 * @param timeSeconds Simulation time in seconds.
	 * @param phaseSeed Spreads sequenced lights (strobes, rabbits) apart, e.g. from the light's position. Wig-wags
	 * ignore it: X-Plane drives every one from the same two sim-wide datarefs, so all guard lights in the scene flash in
	 * step, WigWag and WigWag2 taking turns, two hold lines included.
	 * @return The brightness factor.
	 */
	float EvaluateProcessor(LightProcessor processor, double timeSeconds, float phaseSeed);

}

// -------------------------------------------------------
