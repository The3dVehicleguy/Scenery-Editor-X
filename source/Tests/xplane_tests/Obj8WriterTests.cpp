/**
 * -------------------------------------------------------
 * Scenery Editor X - Tests
 * -------------------------------------------------------
 * Copyright (c) 2026 Thomas Ray
 * Copyright (c) 2026 Coalition of Freeware Developers
 * -------------------------------------------------------
 * Obj8WriterTests.cpp
 * -------------------------------------------------------
 * Writing static OBJ8 meshes (xp_obj8_writer): write -> parse gives the same Obj8Data and writing that again the
 * same text, for a hand-built mesh (textures, material directives, globals, LODs, every draw state, every kind of
 * light), the draw state written at each LOD start, words and paths that need care, and every case the writer
 * refuses. With an X-Plane 12 install listed, a sample of its default scenery objects; with SEDX_AEP_SIGN_KIT naming
 * a sign kit folder, every piece of it.
 * -------------------------------------------------------
 */
#include <catch2/catch_all.hpp>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/xplane/xp_obj8.h>
#include <SceneryEditorX/xplane/xp_obj8_writer.h>
#include <SceneryEditorX/xplane/xp_text.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace SceneryEditorX::XPlane;
namespace fs = std::filesystem;

namespace
{
	// -------------------------------------------------------
	// Comparing objects field by field: the first difference, empty when the same (line numbers, the source path,
	// the TRIS command count and the warnings aside)

#define OBJ8_SAME(a, b, what) do { if (!((a) == (b))) return std::string(what); } while (0)
#define OBJ8_SAME_FLOATS(a, b, what) \
	do { if (!std::ranges::equal(a, b)) return std::string(what); } while (0)

	template<typename T, typename F>
	std::string DiffList(const std::vector<T> &a, const std::vector<T> &b, const std::string &what, F &&diff)
	{
		if (a.size() != b.size())
			return what + " count " + std::to_string(a.size()) + " vs " + std::to_string(b.size());
		for (size_t i = 0; i < a.size(); ++i)
		{
			const std::string d = diff(a[i], b[i]);
			if (!d.empty())
				return what + "[" + std::to_string(i) + "]." + d;
		}
		return {};
	}

#define OBJ8_SAME_LIST(a, b, what, fn) \
	do { const std::string d_ = DiffList(a, b, what, fn); if (!d_.empty()) return d_; } while (0)

	std::string Diff(const Obj8Vertex &a, const Obj8Vertex &b)
	{
		OBJ8_SAME_FLOATS(a.position, b.position, "position");
		OBJ8_SAME_FLOATS(a.normal, b.normal, "normal");
		OBJ8_SAME_FLOATS(a.uv, b.uv, "uv");
		return {};
	}

	std::string Diff(const Obj8DrawState &a, const Obj8DrawState &b)
	{
		OBJ8_SAME(a.blend, b.blend, "blend");
		OBJ8_SAME(a.alphaCutoff, b.alphaCutoff, "alphaCutoff");
		OBJ8_SAME(a.shadowBlend, b.shadowBlend, "shadowBlend");
		OBJ8_SAME(a.cull, b.cull, "cull");
		OBJ8_SAME(a.depth, b.depth, "depth");
		OBJ8_SAME(a.draped, b.draped, "draped");
		OBJ8_SAME(a.castShadow, b.castShadow, "castShadow");
		OBJ8_SAME(a.flatShading, b.flatShading, "flatShading");
		OBJ8_SAME(a.solidCamera, b.solidCamera, "solidCamera");
		OBJ8_SAME(a.drawEnabled, b.drawEnabled, "drawEnabled");
		OBJ8_SAME(a.cockpit, b.cockpit, "cockpit");
		OBJ8_SAME(a.hardSurface, b.hardSurface, "hardSurface");
		OBJ8_SAME(a.hard, b.hard, "hard");
		OBJ8_SAME(a.hardDeck, b.hardDeck, "hardDeck");
		OBJ8_SAME(a.polygonOffset, b.polygonOffset, "polygonOffset");
		OBJ8_SAME(a.shinyRatio, b.shinyRatio, "shinyRatio");
		OBJ8_SAME(a.hasLightLevel, b.hasLightLevel, "hasLightLevel");
		OBJ8_SAME(a.lightLevelV1, b.lightLevelV1, "lightLevelV1");
		OBJ8_SAME(a.lightLevelV2, b.lightLevelV2, "lightLevelV2");
		OBJ8_SAME(a.lightLevelDataref, b.lightLevelDataref, "lightLevelDataref");
		OBJ8_SAME(a.lightLevelBrightness, b.lightLevelBrightness, "lightLevelBrightness");
		OBJ8_SAME(a, b, "state (a field this comparison doesn't list)");
		return {};
	}

	std::string Diff(const Obj8Batch::Range &a, const Obj8Batch::Range &b)
	{
		OBJ8_SAME(a.offset, b.offset, "offset");
		OBJ8_SAME(a.count, b.count, "count");
		return {};
	}

	std::string Diff(const Obj8Batch &a, const Obj8Batch &b)
	{
		OBJ8_SAME_LIST(a.ranges, b.ranges, "ranges", [](const auto &x, const auto &y) { return Diff(x, y); });
		OBJ8_SAME(a.node, b.node, "node");
		OBJ8_SAME(a.lod, b.lod, "lod");
		if (const std::string d = Diff(a.state, b.state); !d.empty())
			return "state." + d;
		OBJ8_SAME(a.visibility, b.visibility, "visibility");
		return {};
	}

	std::string Diff(const Obj8Light &a, const Obj8Light &b)
	{
		OBJ8_SAME(a.kind, b.kind, "kind");
		OBJ8_SAME(a.name, b.name, "name");
		OBJ8_SAME_FLOATS(a.position, b.position, "position");
		OBJ8_SAME(a.params, b.params, "params");
		OBJ8_SAME(a.extraArgs, b.extraArgs, "extraArgs");
		OBJ8_SAME(a.dataref, b.dataref, "dataref");
		OBJ8_SAME(a.node, b.node, "node");
		OBJ8_SAME(a.lod, b.lod, "lod");
		OBJ8_SAME(a.visibility, b.visibility, "visibility");
		return {};
	}

	std::string Diff(const Obj8Lod &a, const Obj8Lod &b)
	{
		OBJ8_SAME(a.nearDistance, b.nearDistance, "nearDistance");
		OBJ8_SAME(a.farDistance, b.farDistance, "farDistance");
		return {};
	}

	std::string Diff(const Obj8DatarefUsage &a, const Obj8DatarefUsage &b)
	{
		OBJ8_SAME(a.dataref, b.dataref, "dataref");
		OBJ8_SAME(a.minValue, b.minValue, "minValue");
		OBJ8_SAME(a.maxValue, b.maxValue, "maxValue");
		OBJ8_SAME(a.loop, b.loop, "loop");
		OBJ8_SAME(a.useCount, b.useCount, "useCount");
		return {};
	}

	std::string Diff(const Obj8Data &a, const Obj8Data &b)
	{
		OBJ8_SAME(a.version, b.version, "version");
		OBJ8_SAME(a.texture, b.texture, "texture");
		OBJ8_SAME(a.textureLit, b.textureLit, "textureLit");
		OBJ8_SAME(a.textureNormal, b.textureNormal, "textureNormal");
		OBJ8_SAME(a.textureDraped, b.textureDraped, "textureDraped");
		OBJ8_SAME(a.textureDrapedNormal, b.textureDrapedNormal, "textureDrapedNormal");
		OBJ8_SAME(a.textureMaterialGloss, b.textureMaterialGloss, "textureMaterialGloss");
		OBJ8_SAME(a.textureGloss, b.textureGloss, "textureGloss");
		OBJ8_SAME(a.normalFromTextureMap, b.normalFromTextureMap, "normalFromTextureMap");
		OBJ8_SAME(a.normalRatio, b.normalRatio, "normalRatio");
		OBJ8_SAME(a.normalMetalness, b.normalMetalness, "normalMetalness");
		OBJ8_SAME(a.drapedNormalMetalness, b.drapedNormalMetalness, "drapedNormalMetalness");
		OBJ8_SAME(a.blendGlass, b.blendGlass, "blendGlass");
		OBJ8_SAME(a.normalTranslucency, b.normalTranslucency, "normalTranslucency");
		OBJ8_SAME(a.blendHash, b.blendHash, "blendHash");
		OBJ8_SAME(a.blendHashRatio, b.blendHashRatio, "blendHashRatio");
		OBJ8_SAME(a.superRoughness, b.superRoughness, "superRoughness");
		OBJ8_SAME(a.weatherMask, b.weatherMask, "weatherMask");
		OBJ8_SAME(a.weatherTransparent, b.weatherTransparent, "weatherTransparent");
		OBJ8_SAME(a.hasSnowAlbedoLuma, b.hasSnowAlbedoLuma, "hasSnowAlbedoLuma");
		OBJ8_SAME(a.snowAlbedoLuma, b.snowAlbedoLuma, "snowAlbedoLuma");
		OBJ8_SAME(a.decalLibrary, b.decalLibrary, "decalLibrary");
		OBJ8_SAME(a.decals.size(), b.decals.size(), "decals");
		OBJ8_SAME(a.textureControl, b.textureControl, "textureControl");
		OBJ8_SAME(a.textureModulator, b.textureModulator, "textureModulator");
		OBJ8_SAME(a.textureTerrain, b.textureTerrain, "textureTerrain");
		OBJ8_SAME_FLOATS(a.textureTerrainScale, b.textureTerrainScale, "textureTerrainScale");
		OBJ8_SAME(a.hasGlobalNoBlend, b.hasGlobalNoBlend, "hasGlobalNoBlend");
		OBJ8_SAME(a.globalNoBlend, b.globalNoBlend, "globalNoBlend");
		OBJ8_SAME(a.hasGlobalShadowBlend, b.hasGlobalShadowBlend, "hasGlobalShadowBlend");
		OBJ8_SAME(a.globalShadowBlend, b.globalShadowBlend, "globalShadowBlend");
		OBJ8_SAME(a.hasGlobalSpecular, b.hasGlobalSpecular, "hasGlobalSpecular");
		OBJ8_SAME(a.globalSpecular, b.globalSpecular, "globalSpecular");
		OBJ8_SAME(a.globalTintAlbedo, b.globalTintAlbedo, "globalTintAlbedo");
		OBJ8_SAME(a.globalTintEmissive, b.globalTintEmissive, "globalTintEmissive");
		OBJ8_SAME(a.globalLuminance, b.globalLuminance, "globalLuminance");
		OBJ8_SAME(a.globalNoShadow, b.globalNoShadow, "globalNoShadow");
		OBJ8_SAME(a.globalCockpitLit, b.globalCockpitLit, "globalCockpitLit");
		OBJ8_SAME(a.tilted, b.tilted, "tilted");
		OBJ8_SAME(a.layerGroup.name, b.layerGroup.name, "layerGroup.name");
		OBJ8_SAME(a.layerGroup.offset, b.layerGroup.offset, "layerGroup.offset");
		OBJ8_SAME(a.layerGroupDraped.name, b.layerGroupDraped.name, "layerGroupDraped.name");
		OBJ8_SAME(a.layerGroupDraped.offset, b.layerGroupDraped.offset, "layerGroupDraped.offset");
		OBJ8_SAME(a.lodDraped, b.lodDraped, "lodDraped");
		OBJ8_SAME(a.particleSystem, b.particleSystem, "particleSystem");

		const auto diff = [](const auto &x, const auto &y) { return Diff(x, y); };
		OBJ8_SAME_LIST(a.vertices, b.vertices, "vertices", diff);
		OBJ8_SAME(a.indices, b.indices, "indices");
		OBJ8_SAME_LIST(a.lineVertices, b.lineVertices, "lineVertices", diff);
		OBJ8_SAME_LIST(a.lightVertices, b.lightVertices, "lightVertices", diff);
		OBJ8_SAME_LIST(a.lods, b.lods, "lods", diff);
		OBJ8_SAME(a.nodes.size(), b.nodes.size(), "nodes");
		OBJ8_SAME(a.visibility.size(), b.visibility.size(), "visibility");
		OBJ8_SAME_LIST(a.batches, b.batches, "batches", diff);
		OBJ8_SAME_LIST(a.lights, b.lights, "lights", diff);
		OBJ8_SAME_LIST(a.datarefs, b.datarefs, "datarefs", diff);
		OBJ8_SAME(a.linesCommandCount, b.linesCommandCount, "linesCommandCount");
		OBJ8_SAME(a.manipulatorCount, b.manipulatorCount, "manipulatorCount");
		OBJ8_SAME(a.unknownCommandCount, b.unknownCommandCount, "unknownCommandCount");
		return {};
	}

	// -------------------------------------------------------

	size_t Count(const std::string_view text, const std::string_view what)
	{
		size_t count = 0;
		for (size_t at = text.find(what); at != std::string_view::npos; at = text.find(what, at + what.size()))
			++count;
		return count;
	}

	bool Contains(const std::string_view text, const std::string_view what)
	{
		return text.find(what) != std::string_view::npos;
	}

	/* @brief Every word of the text that is a number is in fixed notation (X-Plane's reader may not take exponents). */
	bool NoExponents(const std::string &text)
	{
		LineReader reader(text);
		std::string_view line;
		std::vector<std::string_view> words;
		while (reader.Next(line))
		{
			Tokenize(line, words);
			for (const std::string_view word : words)
			{
				float value = 0.0f;
				if (TryParseFloat(word, value) && word.find_first_of("eE") != std::string_view::npos)
					return false;
			}
		}
		return true;
	}

	/* @brief An object written, read back, and written again. */
	struct RoundTrip
	{
		bool written = false;
		bool parsed = false;
		std::string text;
		std::string error;
		std::string diff;		// The first difference between the object and the one read back
		bool sameText = false;	// The object read back writes the same text
		Obj8Data back;
	};

	RoundTrip WriteAndRead(const Obj8Data &data)
	{
		RoundTrip result;
		result.written = WriteObj8(data, result.text, &result.error);
		if (!result.written)
			return result;
		result.parsed = ParseObj8(result.text, result.back, &result.error);
		if (!result.parsed)
			return result;
		result.diff = Diff(data, result.back);
		std::string again;
		result.sameText = WriteObj8(result.back, again) && again == result.text;
		return result;
	}

	/* @brief CHECKs a round trip: written, read without warnings, the same object and the same text again. */
	std::string CheckRoundTrip(const Obj8Data &data)
	{
		const RoundTrip trip = WriteAndRead(data);
		INFO(trip.error);
		REQUIRE(trip.written);
		INFO(trip.text);
		REQUIRE(trip.parsed);
		CHECK(trip.diff.empty());
		CHECK(trip.sameText);
		CHECK(NoExponents(trip.text));
		for (const std::string &warning : trip.back.warnings)
			UNSCOPED_INFO("warning: " << warning);
		CHECK(trip.back.warnings.empty());
		return trip.text;
	}

	// -------------------------------------------------------
	// Hand-built objects

	Obj8Vertex MakeVertex(const std::initializer_list<float> values)
	{
		Obj8Vertex v;
		auto it = values.begin();
		for (float &p : v.position)
			p = *it++;
		for (float &n : v.normal)
			n = *it++;
		v.uv[0] = *it++;
		v.uv[1] = *it++;
		return v;
	}

	Obj8Batch MakeBatch(const int lod, const Obj8DrawState &state, std::vector<Obj8Batch::Range> ranges)
	{
		Obj8Batch batch;
		batch.lod = lod;
		batch.state = state;
		batch.ranges = std::move(ranges);
		return batch;
	}

	Obj8Light MakeLight(const Obj8Light::Kind kind, const int lod, const std::string &name,
		const std::array<float, 3> &position, std::vector<float> params = {}, std::vector<std::string> extraArgs = {},
		const DatarefRef &dataref = {})
	{
		Obj8Light light;
		light.kind = kind;
		light.lod = lod;
		light.name = name;
		std::copy(position.begin(), position.end(), light.position);
		light.params = std::move(params);
		light.extraArgs = std::move(extraArgs);
		light.dataref = dataref;
		return light;
	}

	Obj8Light MakeCustomLight(const Obj8Light::Kind kind, const size_t paramCount, const std::string &name = {},
		std::vector<std::string> extraArgs = {}, const DatarefRef &dataref = {})
	{
		return MakeLight(kind, 0, name, { 0.0f, 0.0f, 0.0f }, std::vector<float>(paramCount, 1.0f),
			std::move(extraArgs), dataref);
	}

	/* @brief Nine vertices whose numbers need care in text, and 27 indices (two IDX10 rows and seven IDX). */
	void AddGeometry(Obj8Data &d)
	{
		const float awkward[] =
		{
			0.1f, -0.00000061f, 1.0f / 3.0f, 123456.789f, 1e-7f, -2.5e-12f, 3.0e9f, 0.087499999f, -0.0f, 16777217.0f,
			std::nextafter(1.0f, 2.0f), std::numeric_limits<float>::min(), std::numeric_limits<float>::denorm_min(),
			-std::numeric_limits<float>::max(), 0.70495075f, 1.0f, 0.0f
		};
		constexpr size_t count = std::size(awkward);
		for (size_t i = 0; i < 9; ++i)
		{
			Obj8Vertex v;
			for (size_t k = 0; k < 3; ++k)
			{
				v.position[k] = awkward[(i + k) % count];
				v.normal[k] = awkward[(i * 3 + k + 5) % count];
			}
			v.uv[0] = awkward[(i * 2 + 1) % count];
			v.uv[1] = awkward[(i * 5 + 2) % count];
			d.vertices.push_back(v);
		}
		d.indices = { 0, 1, 2, 2, 3, 4, 4, 5, 6, 6, 7, 8, 8, 0, 1, 1, 3, 5, 5, 7, 0, 0, 2, 4, 4, 6, 8 };
	}

	/**
	 * @brief A mesh with every texture and material directive, the globals, two LODs, batches in every draw state the
	 * reader can hold (including the values ATTR_blend and the light level resets leave behind) and every kind of
	 * light.
	 */
	Obj8Data MakeMesh()
	{
		Obj8Data d;
		d.version = 800;
		d.texture = "textures/sign.png";
		d.textureLit = "textures/sign_LIT.png";
		d.textureNormal = "textures/sign_NML.png";
		d.normalRatio = 2.5f;
		d.normalMetalness = true;
		d.textureMaterialGloss = "textures/sign_MAT.png";
		d.textureGloss = "textures/sign_GLS.png";
		d.textureDraped = "textures/ground.png";
		d.textureDrapedNormal = "textures/ground NML.png";
		d.drapedNormalMetalness = true;
		d.normalTranslucency = true;
		d.blendGlass = true;
		d.blendHash = true;
		d.blendHashRatio = 0.25f;
		d.superRoughness = 0.3f;
		d.weatherMask = "textures/weather mask.png";
		d.weatherTransparent = true;
		d.hasSnowAlbedoLuma = true;
		d.snowAlbedoLuma = { 0.1f, 0.2f, 0.7f, 0.9f };
		d.decalLibrary = "lib/g10/decals/concrete.dcl";
		d.textureControl = "textures/sign_CTL.png";
		d.textureModulator = "textures/modulator.png";
		d.textureTerrain = "textures/terrain.png";
		d.textureTerrainScale[0] = 500.0f;
		d.textureTerrainScale[1] = 250.0f;
		d.particleSystem = "effects/smoke.pss";
		d.hasGlobalNoBlend = true;
		d.globalNoBlend = 0.4f;
		d.hasGlobalShadowBlend = true;
		d.globalShadowBlend = 0.6f;
		d.hasGlobalSpecular = true;
		d.globalSpecular = 1.0f;
		d.globalTintAlbedo = 0.2f;
		d.globalTintEmissive = 0.7f;
		d.globalLuminance = 63.0f;
		d.globalNoShadow = true;
		d.globalCockpitLit = true;
		d.tilted = true;
		d.layerGroup = { "markings", 2 };
		d.layerGroupDraped = { "beaches", 3 };
		d.lodDraped = 2000.0f;

		AddGeometry(d);
		d.lods = { Obj8Lod{ 0.0f, 1000.0f }, Obj8Lod{ 1000.0f, 5000.0f } };

		// LOD 0
		Obj8DrawState state;
		d.batches.push_back(MakeBatch(0, state, { { 0, 6 }, { 12, 3 } }));	// The default state, two ranges

		state.blend = false;
		state.alphaCutoff = 0.3f;
		state.cull = false;
		state.polygonOffset = 2;
		state.castShadow = false;
		d.batches.push_back(MakeBatch(0, state, { { 6, 3 } }));

		state.blend = true;
		state.shadowBlend = true;
		state.alphaCutoff = 0.7f;
		state.draped = true;
		state.hard = true;
		state.hardDeck = true;
		state.hardSurface = "concrete";
		state.shinyRatio = 0.5f;
		state.hasLightLevel = true;
		state.lightLevelV1 = 0.1f;
		state.lightLevelV2 = 0.9f;
		state.lightLevelDataref = DatarefRef{ "sim/foo", 3 };
		state.lightLevelBrightness = 1200.0f;
		d.batches.push_back(MakeBatch(0, state, { { 9, 3 } }));

		// ATTR_blend keeps the shadow blend's cutoff; ATTR_reset turns the light level off, keeps its brightness and
		// zeroes the shininess, set again after it
		state.shadowBlend = false;
		state.hasLightLevel = false;
		state.lightLevelDataref = {};
		state.shinyRatio = 0.25f;
		d.batches.push_back(MakeBatch(0, state, { { 15, 3 } }));

		// A light level switched off with ATTR_light_level_reset keeps its range
		state.lightLevelV1 = 0.4f;
		state.lightLevelV2 = 0.6f;
		state.lightLevelBrightness = 0.0f;
		state.hardDeck = false;
		state.hardSurface.clear();
		d.batches.push_back(MakeBatch(0, state, { { 18, 3 } }));

		// LOD 1
		state.depth = false;
		state.flatShading = true;
		state.solidCamera = true;
		state.drawEnabled = false;
		state.draped = false;
		state.hard = false;
		state.hasLightLevel = true;
		state.lightLevelV1 = 0.0f;
		state.lightLevelV2 = 1.0f;
		state.lightLevelDataref = DatarefRef{ "sim/bar", -1 };
		d.batches.push_back(MakeBatch(1, state, { { 21, 6 } }));
		d.batches.push_back(MakeBatch(1, Obj8DrawState{}, { { 0, 3 } }));

		using Kind = Obj8Light::Kind;
		d.lights.push_back(MakeLight(Kind::Named, 0, "airplane_beacon_rotate", { 1.0f, 2.5f, -3.0f }));
		d.lights.push_back(MakeLight(Kind::Param, 0, "spot_params_bb", { 0.36689758f, 1.5989796f, 0.24473953f },
			{ 0.053329691f, 0.20227277f, 1.0f, 10000.0f, 0.0f, 0.0f, 0.0f, 1.0f }, { "cd", "day" }));
		d.lights.push_back(MakeLight(Kind::Named, 0, "taxi_g", { 0.0f, 0.1f, 0.0f }));
		d.lights.push_back(MakeLight(Kind::Custom, 1, "", { 0.5f, 0.6f, 0.7f },
			{ 1.0f, 0.5f, 0.25f, 1.0f, 2.0f, 0.0f, 0.0f, 0.25f, 0.25f }, {}, DatarefRef{ "sim/lights/custom", 2 }));
		d.lights.push_back(MakeLight(Kind::SpillCustom, 1, "", { 0.16579559f, 0.70474041f, 0.21103092f },
			{ 1.0f, 0.70495075f, 0.0f, 1.0f, 10.0f, 0.0f, 0.00000004f, 1.0f, 0.087155801f }));

		// What the reader derives from the light levels (by name)
		Obj8DatarefUsage bar;
		bar.dataref = DatarefRef{ "sim/bar", -1 };
		bar.minValue = 0.0f;
		bar.maxValue = 1.0f;
		bar.useCount = 1;
		Obj8DatarefUsage foo;
		foo.dataref = DatarefRef{ "sim/foo", 3 };
		foo.minValue = 0.1f;
		foo.maxValue = 0.9f;
		foo.useCount = 1;
		d.datarefs = { bar, foo };
		return d;
	}

	/* @brief One triangle in one LOD with one light: what the refusal cases break. */
	Obj8Data MakeSimple()
	{
		Obj8Data d;
		d.version = 800;
		d.texture = "a.png";
		d.vertices =
		{
			MakeVertex({ 0, 0, 0, 0, 1, 0, 0, 0 }), MakeVertex({ 1, 0, 0, 0, 1, 0, 1, 0 }),
			MakeVertex({ 0, 0, 1, 0, 1, 0, 0, 1 })
		};
		d.indices = { 0, 1, 2 };
		d.lods = { Obj8Lod{ 0.0f, 1000.0f } };
		d.batches.push_back(MakeBatch(0, Obj8DrawState{}, { { 0, 3 } }));
		d.lights.push_back(MakeLight(Obj8Light::Kind::Named, 0, "taxi_b", { 0.0f, 1.0f, 0.0f }));
		return d;
	}

	// -------------------------------------------------------

	/* @brief The X-Plane 12 install X-Plane's install list names (empty when there is none). */
	fs::path FindXPlane()
	{
		for (const fs::path &root : SceneryEditorX::VFS::FindXPlaneInstalls(12))
		{
			if (fs::exists(root / "Resources" / "default scenery"))
				return root;
		}
		return {};
	}

	/* @brief A refusal without its numbers and quoted names, to count refusals by kind. */
	std::string RefusalKind(const std::string &message)
	{
		std::string kind;
		bool quoted = false;
		for (const char c : message)
		{
			if (c == '"')
			{
				quoted = !quoted;
				if (quoted)
					kind += "\"...\"";
				continue;
			}
			if (quoted)
				continue;
			if (c >= '0' && c <= '9')
			{
				if (kind.empty() || kind.back() != '#')
					kind += '#';
				continue;
			}
			kind += c;
		}
		return kind;
	}

	/* @brief A reader warning without its "line N: " prefix. */
	std::string_view WarningText(const std::string_view warning)
	{
		const size_t colon = warning.find(": ");
		return colon == std::string_view::npos ? warning : warning.substr(colon + 2);
	}
}

// -------------------------------------------------------

TEST_CASE("A static mesh round trips through the OBJ8 writer", "[obj8][writer]")
{
	const Obj8Data mesh = MakeMesh();
	const std::string text = CheckRoundTrip(mesh);

	// The header, tables and directives as X-Plane's exporters write them
	CHECK(text.starts_with("I\n800\nOBJ\n\n"));
	CHECK(Contains(text, "\nTEXTURE textures/sign.png\nTEXTURE_LIT textures/sign_LIT.png\n"));
	CHECK(Contains(text, "\nTEXTURE_NORMAL 2.5 textures/sign_NML.png\nNORMAL_METALNESS\n"));
	CHECK(Contains(text, "\nTEXTURE_DRAPED_NORMAL textures/ground NML.png\nNORMAL_METALNESS\n"));
	CHECK(Contains(text, "\nTEXTURE_MAP material_gloss textures/sign_MAT.png\n"
		"TEXTURE_MAP gloss textures/sign_GLS.png\n"));
	CHECK(Contains(text, "\nTEXTURE_TERRAIN 500 250 textures/terrain.png\n"));
	CHECK(Contains(text, "\nBLEND_HASH 0.25\n"));
	CHECK(Contains(text, "\nSNOW_ALBEDO_LUMA 0.1 0.2 0.7 0.9\n"));
	CHECK(Contains(text, "\nGLOBAL_no_blend 0.4\nGLOBAL_shadow_blend 0.6\nGLOBAL_specular 1\n"
		"GLOBAL_tint 0.2 0.7\nGLOBAL_luminance 63\n"));
	CHECK(Contains(text, "\nPOINT_COUNTS 9 0 0 27\n"));
	CHECK(Contains(text, "\nVT 0.1 -0.00000061 0.33333334 "));
	CHECK(Count(text, "\nIDX10 ") == 2);
	CHECK(Count(text, "\nIDX ") == 7);
	CHECK(Contains(text, "\nATTR_layer_group markings 2\nATTR_layer_group_draped beaches 3\nATTR_LOD_draped 2000\n"
		"ATTR_LOD 0 1000\nTRIS 0 6\nTRIS 12 3\n"));

	// Each batch after the ATTR_* lines that move the state from the batch before it
	CHECK(Contains(text, "\nATTR_no_blend 0.3\nATTR_no_cull\nATTR_no_shadow\nATTR_poly_os 2\nTRIS 6 3\n"));
	CHECK(Contains(text, "\nATTR_shadow_blend 0.7\nATTR_draped\nATTR_hard_deck concrete\n"
		"ATTR_light_level 0.1 0.9 sim/foo[3] 1200\nATTR_shiny_rat 0.5\nTRIS 9 3\n"));
	CHECK(Contains(text, "\nATTR_blend\nATTR_light_level 0.1 0.9 none 1200\nATTR_reset\nATTR_shiny_rat 0.25\n"
		"TRIS 15 3\n"));
	CHECK(Contains(text, "\nATTR_hard\nATTR_light_level 0.4 0.6 none\nATTR_light_level_reset\nTRIS 18 3\n"));

	// Lights after their LOD's batches, custom lights without a dataref with "none"
	CHECK(Contains(text, "\nLIGHT_NAMED airplane_beacon_rotate 1 2.5 -3\n"));
	CHECK(Contains(text, "\nLIGHT_PARAM spot_params_bb 0.36689758 1.5989796 0.24473953 "));
	CHECK(Contains(text, " 1 10000 0 0 0 1 cd day\n"));
	CHECK(Contains(text, "\nLIGHT_CUSTOM 0.5 0.6 0.7 1 0.5 0.25 1 2 0 0 0.25 0.25 sim/lights/custom[2]\n"));
	const size_t spill = text.find("\nLIGHT_SPILL_CUSTOM ");
	REQUIRE(spill != std::string::npos);
	CHECK(text.substr(spill, text.find('\n', spill + 1) - spill).ends_with(" none"));
	CHECK(text.find("LIGHT_NAMED taxi_g") < text.find("ATTR_LOD 1000 5000"));
	CHECK(text.find("LIGHT_CUSTOM") > text.find("ATTR_LOD 1000 5000"));
	CHECK(text.ends_with("\n"));
}

TEST_CASE("The OBJ8 writer writes floats short and exact", "[obj8][writer]")
{
	Obj8Data d = MakeSimple();
	const std::pair<float, std::string_view> numbers[] =
	{
		{ 0.1f, "0.1" }, { 1024.0f, "1024" }, { -0.0005f, "-0.0005" }, { 0.0f, "0" }, { -0.0f, "0" },
		{ 1e-7f, "0.0000001" }, { 3.0e9f, "3000000000" }, { 0.33333334f, "0.33333334" }
	};
	for (const auto &[value, expected] : numbers)
	{
		d.vertices[0].position[0] = value;
		std::string text;
		REQUIRE(WriteObj8(d, text));
		INFO(value);
		CHECK(Contains(text, "\nVT " + std::string(expected) + " 0 0 0 1 0 0 0\n"));
	}

	// Every float of a range that needs care reads back bit for bit, in fixed notation
	const float values[] =
	{
		std::numeric_limits<float>::min(), std::numeric_limits<float>::denorm_min(), std::numeric_limits<float>::max(),
		-std::numeric_limits<float>::max(), std::nextafter(0.1f, 1.0f), std::nextafter(16777216.0f, 0.0f), 16777218.0f
	};
	for (const float value : values)
	{
		d.vertices[0].position[0] = value;
		d.vertices[0].normal[1] = -value;
		d.lods[0].farDistance = std::abs(value);
		INFO(value);
		CheckRoundTrip(d);
	}
}

TEST_CASE("The OBJ8 writer starts each LOD from both the reader's state and the default", "[obj8][writer]")
{
	Obj8Data d = MakeSimple();
	d.lights.clear();
	d.lods = { Obj8Lod{ 0.0f, 100.0f }, Obj8Lod{ 100.0f, 200.0f }, Obj8Lod{ 200.0f, 300.0f } };
	d.batches.clear();

	SECTION("A setting that draws differently is written again at the next LOD, and set back after it")
	{
		Obj8DrawState noCull;
		noCull.cull = false;
		d.batches =
		{
			MakeBatch(0, noCull, { { 0, 3 } }), MakeBatch(1, noCull, { { 0, 3 } }),
			MakeBatch(2, Obj8DrawState{}, { { 0, 3 } })
		};
		const std::string text = CheckRoundTrip(d);
		CHECK(Count(text, "ATTR_no_cull\n") == 2);
		CHECK(Count(text, "ATTR_cull\n") == 1);
		CHECK(Contains(text, "\nATTR_LOD 200 300\nATTR_cull\nTRIS 0 3\n"));
	}

	SECTION("The cutoff a blended batch keeps follows the reader alone")
	{
		Obj8DrawState cut;
		cut.blend = false;
		cut.alphaCutoff = 0.3f;
		Obj8DrawState blended;
		blended.alphaCutoff = 0.3f;
		d.batches =
		{
			MakeBatch(0, cut, { { 0, 3 } }), MakeBatch(0, blended, { { 0, 3 } }), MakeBatch(1, blended, { { 0, 3 } })
		};
		const std::string text = CheckRoundTrip(d);
		CHECK(Count(text, "ATTR_no_blend") == 1);
		CHECK(Count(text, "ATTR_blend\n") == 1);
		CHECK(Contains(text, "\nATTR_LOD 100 200\nTRIS 0 3\n"));
	}

	SECTION("A light level that is on is written again at the next LOD")
	{
		Obj8DrawState lit;
		lit.hasLightLevel = true;
		lit.lightLevelDataref = DatarefRef{ "sim/graphics/animation/lights/airport_beacon", -1 };
		d.batches = { MakeBatch(0, lit, { { 0, 3 } }), MakeBatch(1, lit, { { 0, 3 } }) };
		Obj8DatarefUsage usage;
		usage.dataref = lit.lightLevelDataref;
		usage.maxValue = 1.0f;
		usage.useCount = 2;
		d.datarefs = { usage };
		const std::string text = CheckRoundTrip(d);
		CHECK(Count(text, "ATTR_light_level 0 1 sim/graphics/animation/lights/airport_beacon\n") == 2);
	}
}

TEST_CASE("Objects without LODs and geometry before the first LOD", "[obj8][writer]")
{
	Obj8Data d = MakeSimple();

	SECTION("No ATTR_LOD at all")
	{
		d.lods.clear();
		d.batches[0].lod = -1;
		d.lights[0].lod = -1;
		const std::string text = CheckRoundTrip(d);
		CHECK_FALSE(Contains(text, "ATTR_LOD"));
	}

	SECTION("Geometry and lights outside the LODs come first")
	{
		d.batches.push_back(MakeBatch(-1, Obj8DrawState{}, { { 0, 3 } }));
		d.batches[1].state.draped = true;
		d.lights.push_back(MakeLight(Obj8Light::Kind::Named, -1, "taxi_y", { 0.0f, 0.0f, 0.0f }));

		// Written grouped by LOD: the reader gives them back outside-the-LODs first
		Obj8Data expected = d;
		std::swap(expected.batches[0], expected.batches[1]);
		std::swap(expected.lights[0], expected.lights[1]);
		std::string text;
		REQUIRE(WriteObj8(d, text));
		Obj8Data back;
		REQUIRE(ParseObj8(text, back));
		CHECK(Diff(expected, back).empty());
		CHECK(Contains(text, "\nATTR_draped\nTRIS 0 3\nLIGHT_NAMED taxi_y 0 0 0\nATTR_LOD 0 1000\nATTR_no_draped\n"
			"TRIS 0 3\n"));
	}

	SECTION("A mesh without geometry: lights only")
	{
		d.vertices.clear();
		d.indices.clear();
		d.batches.clear();
		const std::string text = CheckRoundTrip(d);
		CHECK(Contains(text, "\nPOINT_COUNTS 0 0 0 0\n"));
	}

	SECTION("What the reader merges comes back merged")
	{
		d.indices = { 0, 1, 2, 2, 1, 0 };
		d.batches =
		{
			MakeBatch(0, Obj8DrawState{}, { { 0, 3 }, { 3, 0 } }), MakeBatch(0, Obj8DrawState{}, { { 3, 3 } })
		};
		std::string text;
		REQUIRE(WriteObj8(d, text));
		CHECK(Count(text, "TRIS ") == 2);
		Obj8Data back;
		REQUIRE(ParseObj8(text, back));
		REQUIRE(back.batches.size() == 1);
		REQUIRE(back.batches[0].ranges.size() == 1);
		CHECK(back.batches[0].ranges[0].count == 6);
	}
}

TEST_CASE("Words and paths the OBJ8 writer takes care with", "[obj8][writer]")
{
	Obj8Data d = MakeSimple();

	SECTION("A normal map path whose first word is a number gets its ratio written")
	{
		d.textureNormal = "2 maps/normal.png";
		d.textureDrapedNormal = "3 maps/draped normal.png";
		const std::string text = CheckRoundTrip(d);
		CHECK(Contains(text, "\nTEXTURE_NORMAL 1 2 maps/normal.png\n"));
		CHECK(Contains(text, "\nTEXTURE_DRAPED_NORMAL 1 3 maps/draped normal.png\n"));
	}

	SECTION("A TEXTURE_MAP normal map")
	{
		d.textureNormal = "maps/normal.png";
		d.normalFromTextureMap = true;
		d.normalMetalness = true;
		const std::string text = CheckRoundTrip(d);
		CHECK(Contains(text, "\nTEXTURE_MAP normal maps/normal.png\nNORMAL_METALNESS\n"));
	}

	SECTION("NORMAL_METALNESS without a normal map")
	{
		d.normalMetalness = true;
		CheckRoundTrip(d);
	}

	SECTION("Paths with blanks inside")
	{
		d.texture = "my textures/sign\ttexture.png";
		d.textureLit = "my textures/sign lit.png";
		CheckRoundTrip(d);
	}

	SECTION("A light level without a dataref, custom lights without one, words that look like numbers")
	{
		d.batches[0].state.hasLightLevel = true;
		d.lights.push_back(MakeLight(Obj8Light::Kind::SpillCustom, 0, "", { 0, 0, 0 }, std::vector<float>(9, 0.5f)));
		d.lights.push_back(MakeLight(Obj8Light::Kind::Param, 0, "full_custom", { 0, 0, 0 }, { 1, 2 },
			{ "cd", "x1", "1x", "inf_word", "-" }));
		const std::string text = CheckRoundTrip(d);
		CHECK(Contains(text, "\nATTR_light_level 0 1 none\n"));
		CHECK(Contains(text, " 0.5 none\n"));
	}

	SECTION("Default layer groups and no draped LOD write nothing")
	{
		const std::string text = CheckRoundTrip(d);
		CHECK_FALSE(Contains(text, "ATTR_layer_group"));
		CHECK_FALSE(Contains(text, "ATTR_LOD_draped"));
		CHECK_FALSE(Contains(text, "GLOBAL_"));
	}
}

TEST_CASE("What the OBJ8 writer refuses", "[obj8][writer]")
{
	CheckRoundTrip(MakeSimple());

	using Kind = Obj8Light::Kind;
	static constexpr float nan = std::numeric_limits<float>::quiet_NaN();
	static constexpr float inf = std::numeric_limits<float>::infinity();
	const auto state = [](Obj8Data &d) -> Obj8DrawState & { return d.batches[0].state; };
	const auto levelDataref = [](Obj8Data &d, const DatarefRef &ref)
	{
		d.batches[0].state.hasLightLevel = true;
		d.batches[0].state.lightLevelDataref = ref;
	};

	const std::vector<std::pair<const char *, std::function<void(Obj8Data &)>>> cases =
	{
		{ "an animation group", [](Obj8Data &d) { d.nodes.emplace_back(); } },
		{ "a hide / show rule", [](Obj8Data &d) { d.visibility.emplace_back(); } },
		{ "a batch in an animation group", [](Obj8Data &d) { d.batches[0].node = 0; } },
		{ "a batch with a hide rule", [](Obj8Data &d) { d.batches[0].visibility = { 0 }; } },
		{ "a light in an animation group", [](Obj8Data &d) { d.lights[0].node = 0; } },
		{ "a light with a hide rule", [](Obj8Data &d) { d.lights[0].visibility = { 0 }; } },
		{ "a manipulator", [](Obj8Data &d) { d.manipulatorCount = 1; } },
		{ "a decal", [](Obj8Data &d) { d.decals.push_back(Obj8Decal{ "DECAL", { 1.0f }, "decal.png", {} }); } },
		{ "VLINE geometry", [](Obj8Data &d) { d.lineVertices.emplace_back(); } },
		{ "a LINES command", [](Obj8Data &d) { d.linesCommandCount = 1; } },
		{ "VLIGHT geometry", [](Obj8Data &d) { d.lightVertices.emplace_back(); } },
		{ "a legacy light", [](Obj8Data &d) { d.lights[0].kind = Kind::Legacy; } },
		{ "commands the reader didn't know", [](Obj8Data &d) { d.unknownCommandCount = 2; } },
		{ "cockpit geometry", [&](Obj8Data &d) { state(d).cockpit = true; } },
		{ "shadow blending without blending", [&](Obj8Data &d)
			{
				state(d).blend = false;
				state(d).shadowBlend = true;
			} },
		{ "a hard surface without ATTR_hard", [&](Obj8Data &d) { state(d).hardSurface = "concrete"; } },
		{ "a hard deck without ATTR_hard", [&](Obj8Data &d) { state(d).hardDeck = true; } },
		{ "a hard surface of two words", [&](Obj8Data &d)
			{
				state(d).hard = true;
				state(d).hardSurface = "wet concrete";
			} },
		{ "a light level dataref without a light level", [&](Obj8Data &d) { state(d).lightLevelDataref = { "x" }; } },
		{ "a light level dataref of two words", [&](Obj8Data &d) { levelDataref(d, { "sim/a b", -1 }); } },
		{ "a light level dataref index without a name", [&](Obj8Data &d) { levelDataref(d, { "", 2 }); } },
		{ "a light level dataref that reads as none", [&](Obj8Data &d) { levelDataref(d, { "none", -1 }); } },
		{ "a light level dataref with a '#'", [&](Obj8Data &d) { levelDataref(d, { "sim/#x", -1 }); } },
		{ "a dataref name that reads back with an index", [&](Obj8Data &d) { levelDataref(d, { "sim/x[2]", -1 }); } },
		{ "ATTR_poly_os too large to read back", [&](Obj8Data &d) { state(d).polygonOffset = 1 << 25; } },
		{ "a draw state number that isn't finite", [&](Obj8Data &d) { state(d).alphaCutoff = nan; } },
		{ "an index past the vertices", [](Obj8Data &d) { d.indices[1] = 3; } },
		{ "a TRIS count that isn't a multiple of 3", [](Obj8Data &d)
			{
				d.indices.push_back(0);
				d.batches[0].ranges[0].count = 4;
			} },
		{ "a TRIS range past the indices", [](Obj8Data &d) { d.batches[0].ranges[0].offset = 1; } },
		{ "a TRIS range past the uint32 indices", [](Obj8Data &d) { d.batches[0].ranges[0].offset = 0xFFFFFFFFu; } },
		{ "a batch in a LOD the object doesn't have", [](Obj8Data &d) { d.batches[0].lod = 1; } },
		{ "a batch in a negative LOD", [](Obj8Data &d) { d.batches[0].lod = -2; } },
		{ "a light in a LOD without LODs", [](Obj8Data &d) { d.lods.clear(); d.batches[0].lod = -1; } },
		{ "a vertex that isn't finite", [](Obj8Data &d) { d.vertices[2].uv[1] = nan; } },
		{ "an infinite LOD distance", [](Obj8Data &d) { d.lods[0].farDistance = inf; } },
		{ "an infinite global", [](Obj8Data &d) { d.globalLuminance = inf; } },
		{ "an infinite light parameter", [](Obj8Data &d) { d.lights[0].params = { inf }; } },
		{ "a texture with a line break", [](Obj8Data &d) { d.texture = "a\nb.png"; } },
		{ "a texture with a carriage return", [](Obj8Data &d) { d.textureLit = "a\rb.png"; } },
		{ "a texture starting with a blank", [](Obj8Data &d) { d.texture = " a.png"; } },
		{ "a texture ending with a tab", [](Obj8Data &d) { d.textureNormal = "a.png\t"; } },
		{ "a texture with a '#'", [](Obj8Data &d) { d.textureDraped = "a#b.png"; } },
		{ "a particle system with a line break", [](Obj8Data &d) { d.particleSystem = "a\n"; } },
		{ "a light name of two words", [](Obj8Data &d) { d.lights[0].name = "taxi b"; } },
		{ "an empty light name", [](Obj8Data &d) { d.lights[0].name.clear(); } },
		{ "a named light with a dataref", [](Obj8Data &d) { d.lights[0].dataref = DatarefRef{ "sim/x", -1 }; } },
		{ "a light argument that reads back as a number", [](Obj8Data &d) { d.lights[0].extraArgs = { "12cd" }; } },
		{ "a light argument that is a number", [](Obj8Data &d) { d.lights[0].extraArgs = { "-1.5" }; } },
		{ "a light argument of two words", [](Obj8Data &d) { d.lights[0].extraArgs = { "a b" }; } },
		{ "a custom light with 8 numbers", [](Obj8Data &d) { d.lights.push_back(MakeCustomLight(Kind::Custom, 8)); } },
		{ "a named custom light", [](Obj8Data &d) { d.lights.push_back(MakeCustomLight(Kind::Custom, 9, "x")); } },
		{ "a custom light with word arguments", [](Obj8Data &d)
			{
				d.lights.push_back(MakeCustomLight(Kind::Custom, 9, "", { "x" }));
			} },
		{ "a custom light dataref of two words", [](Obj8Data &d)
			{
				d.lights.push_back(MakeCustomLight(Kind::Custom, 9, "", {}, DatarefRef{ "a b", -1 }));
			} },
		{ "a TEXTURE_MAP normal without a texture", [](Obj8Data &d) { d.normalFromTextureMap = true; } },
		{ "a TEXTURE_MAP normal with a ratio", [](Obj8Data &d)
			{
				d.textureNormal = "n.png";
				d.normalFromTextureMap = true;
				d.normalRatio = 2.0f;
			} },
		{ "a normal ratio without a normal map", [](Obj8Data &d) { d.normalRatio = 2.0f; } },
		{ "draped NORMAL_METALNESS without a draped normal map", [](Obj8Data &d) { d.drapedNormalMetalness = true; } },
		{ "a BLEND_HASH ratio without BLEND_HASH", [](Obj8Data &d) { d.blendHashRatio = 0.5f; } },
		{ "SNOW_ALBEDO_LUMA values without SNOW_ALBEDO_LUMA", [](Obj8Data &d) { d.snowAlbedoLuma[2] = 0.5f; } },
		{ "TEXTURE_TERRAIN scales without a texture", [](Obj8Data &d) { d.textureTerrainScale[0] = 100.0f; } },
		{ "a GLOBAL_no_blend value without GLOBAL_no_blend", [](Obj8Data &d) { d.globalNoBlend = 0.3f; } },
		{ "a GLOBAL_shadow_blend value without GLOBAL_shadow_blend", [](Obj8Data &d) { d.globalShadowBlend = 0.3f; } },
		{ "a GLOBAL_specular value without GLOBAL_specular", [](Obj8Data &d) { d.globalSpecular = 1.0f; } },
		{ "an empty layer group name", [](Obj8Data &d) { d.layerGroup.name.clear(); } },
		{ "a draped layer group name of two words", [](Obj8Data &d) { d.layerGroupDraped.name = "my group"; } },
		{ "a layer group offset too large to read back", [](Obj8Data &d) { d.layerGroup.offset = (1 << 24) + 1; } }
	};

	for (const auto &[name, breakIt] : cases)
	{
		Obj8Data d = MakeSimple();
		breakIt(d);
		std::string text = "left over";
		std::string error;
		INFO(name);
		CHECK_FALSE(WriteObj8(d, text, &error));
		CHECK_FALSE(error.empty());
		CHECK(text.empty());
		UNSCOPED_INFO(name << ": " << error);
	}

	// The error is optional
	Obj8Data animated = MakeSimple();
	animated.nodes.emplace_back();
	std::string text;
	CHECK_FALSE(WriteObj8(animated, text));
}

TEST_CASE("A sample of X-Plane 12's default scenery objects round trips through the OBJ8 writer",
	"[obj8][writer][xplane-install][library-sweep]")
{
	const fs::path xplane = FindXPlane();
	if (xplane.empty())
	{
		WARN("No X-Plane 12 install found (x-plane_install_12.txt): skipped");
		return;
	}
	const auto started = std::chrono::steady_clock::now();

	// Every OBJ in the default scenery packs, in a fixed order; a fixed sample of about 300 of them
	std::vector<fs::path> files;
	std::error_code ec;
	const fs::path scenery = xplane / "Resources" / "default scenery";
	const fs::recursive_directory_iterator end;
	for (auto it = fs::recursive_directory_iterator(scenery, ec); it != end; it.increment(ec))
	{
		if (ec)
			break;
		if (it->is_regular_file(ec) && it->path().extension() == ".obj")
			files.push_back(it->path());
	}
	const auto inOrder = [](const fs::path &a, const fs::path &b)
	{
		return a.generic_u8string() < b.generic_u8string();
	};
	std::ranges::sort(files, inOrder);
	REQUIRE(files.size() > 100);
	const size_t step = std::max<size_t>(1, files.size() / 300);

	size_t sampled = 0, unreadable = 0, compared = 0, withNewWarnings = 0;
	std::map<std::string, size_t> refusals;
	for (size_t i = 0; i < files.size(); i += step)
	{
		++sampled;
		Obj8Data obj;
		std::string error;
		if (!LoadObj8(files[i], obj, &error))
		{
			++unreadable;	// OBJ7 (version 700) files
			continue;
		}

		const RoundTrip trip = WriteAndRead(obj);
		if (!trip.written)
		{
			++refusals[RefusalKind(trip.error)];
			continue;
		}

		INFO(files[i].generic_string());
		INFO(trip.error);
		REQUIRE(trip.parsed);
		INFO(trip.diff);
		CHECK(trip.diff.empty());
		CHECK(trip.sameText);
		CHECK(NoExponents(trip.text));
		++compared;

		// The written file adds no warnings of its own
		for (const std::string &warning : trip.back.warnings)
		{
			const auto same = [&](const std::string &w) { return WarningText(w) == WarningText(warning); };
			if (!std::ranges::any_of(obj.warnings, same))
			{
				++withNewWarnings;
				UNSCOPED_INFO("new warning in " << files[i].generic_string() << ": " << warning);
				break;
			}
		}
	}
	CHECK(withNewWarnings == 0);

	const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
	size_t refused = 0;
	std::string kinds;
	for (const auto &[kind, count] : refusals)
	{
		refused += count;
		kinds += "\n  " + std::to_string(count) + " x " + kind;
	}
	WARN("X-Plane 12 default scenery: " << files.size() << " OBJs, " << sampled << " sampled (every " << step << "th), "
		<< compared << " written and read back the same, " << refused << " refused, " << unreadable << " unreadable, "
		<< seconds << " s" << kinds);
	CHECK(compared > sampled / 2);
}

TEST_CASE("Every piece of the AEP sign kit round trips through the OBJ8 writer", "[obj8][writer][sign-kit-aep]")
{
	const char *folder = std::getenv("SEDX_AEP_SIGN_KIT");
	if (!folder || !*folder)
		SKIP("SEDX_AEP_SIGN_KIT doesn't name the AEP sign kit folder");
	const fs::path kit(folder);
	REQUIRE(fs::is_directory(kit));

	size_t pieces = 0, lights = 0;
	std::error_code ec;
	const fs::recursive_directory_iterator end;
	for (auto it = fs::recursive_directory_iterator(kit, ec); it != end; it.increment(ec))
	{
		if (ec)
			break;
		if (!it->is_regular_file(ec) || it->path().extension() != ".obj")
			continue;

		Obj8Data piece;
		std::string error;
		INFO(it->path().generic_string());
		REQUIRE(LoadObj8(it->path(), piece, &error));
		const RoundTrip trip = WriteAndRead(piece);
		INFO(trip.error);
		REQUIRE(trip.written);
		REQUIRE(trip.parsed);
		INFO(trip.diff);
		CHECK(trip.diff.empty());
		CHECK(trip.sameText);
		++pieces;
		lights += piece.lights.size();
	}
	WARN("AEP sign kit: " << pieces << " pieces (" << lights << " lights) written and read back the same");
	CHECK(pieces > 0);
}

// -------------------------------------------------------
