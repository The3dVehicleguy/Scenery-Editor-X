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
 * xp_obj8_writer.cpp
 * -------------------------------------------------------
 * Created: 30/11/2026
 * -------------------------------------------------------
 */
#include "xp_obj8_writer.h"
#include "xp_text.h"
#include <algorithm>
#include <charconv>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <initializer_list>
#include <string_view>
#include <utility>
#include <vector>
#include <SceneryEditorX/utils/float_chars.h>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace
	{
		constexpr size_t MAX_COUNT = static_cast<size_t>(INT_MAX);	// The reader reads counts and indices as int
		constexpr int MAX_FLOAT_INT = 1 << 24;						// ATTR_poly_os and layer offsets are read as floats

		const Obj8DrawState DEFAULT_STATE{};

		constexpr const char *NOT_ONE_WORD = " must be one word, without blanks or '#'";
		constexpr const char *TOO_LARGE = " is too large to read back";
		constexpr const char *MISREAD = " doesn't read back as written";

		/**
		 * @brief The shortest fixed-notation text that reads back as the same float ("0.1", "1024", "-0.00000061").
		 * False (nothing appended) when there is none: NaN / infinity (Check() refuses those first) or a failed
		 * conversion, so a bad number never slips into the file as "0", "nan" or "inf".
		 */
		bool AppendNumber(std::string &out, const float value)
		{
			if (!std::isfinite(value))
				return false;
			if (value == 0.0f)
			{
				out += '0';
				return true;
			}
			char buffer[128];	// A float needs at most 39 digits before the point or 45 after it
			const auto [end, ec] = Utils::FloatChars::ToChars(buffer, buffer + sizeof(buffer), value,
				std::chars_format::fixed);
			if (ec != std::errc())
				return false;
			out.append(buffer, end);
			return true;
		}

		/* @brief A whole number's text; false (nothing appended) if the conversion fails. */
		bool AppendInteger(std::string &out, const long long value)
		{
			char buffer[32];
			const auto [end, ec] = std::to_chars(buffer, buffer + sizeof(buffer), value);
			if (ec != std::errc())
				return false;
			out.append(buffer, end);
			return true;
		}

		/* @brief A number for a message ("nan" when it has no text). */
		std::string Number(const float value)
		{
			std::string out;
			if (!AppendNumber(out, value))
				out = std::isnan(value) ? "nan" : value > 0.0f ? "inf" : "-inf";
			return out;
		}

		std::string Str(const size_t value)
		{
			return std::to_string(value);
		}

		std::string Quoted(const std::string_view text)
		{
			return "\"" + std::string(text) + "\"";
		}

		/* @brief One word the reader reads back as written: no blank it splits on, no '#' (X-Plane's comment). */
		bool IsPlainWord(const std::string_view word)
		{
			const auto breaks = [](const char c) { return IsBlank(c) || c == '#'; };
			return !word.empty() && std::none_of(word.begin(), word.end(), breaks);
		}

		/**
		 * @brief Why a path (the rest of its line, trimmed) wouldn't read back as written; empty when it does. Lines
		 * break at CR / LF, and '#' starts a comment for X-Plane.
		 */
		std::string PathProblem(const std::string_view path)
		{
			if (path.empty())
				return {};
			if (IsBlank(path.front()) || IsBlank(path.back()))
				return "starts or ends with a blank";
			if (path.find_first_of("\r\n") != std::string_view::npos)
				return "holds a line break";
			if (path.find('#') != std::string_view::npos)
				return "holds a '#'";
			return {};
		}

		/* @brief A dataref the reader keeps: unset (written "none") or one word that reads back as the same one. */
		bool IsKeptDataref(const DatarefRef &ref)
		{
			if (!ref.IsSet())
				return ref == DatarefRef{};
			const std::string text = ref.ToString();
			return IsPlainWord(text) && DatarefRef::Parse(text) == ref;
		}

		/* @brief How the reader sorts a LIGHT_NAMED / LIGHT_PARAM argument: a number (its "cd" unit dropped) or not. */
		bool ReadsAsNumber(std::string_view word)
		{
			if (word.size() > 2 && word.ends_with("cd"))
				word.remove_suffix(2);
			float value = 0.0f;
			return TryParseFloat(word, value);
		}

		bool AllFinite(const std::initializer_list<float> values)
		{
			return std::ranges::all_of(values, [](const float value) { return std::isfinite(value); });
		}

		template<size_t N>
		bool AllFinite(const float (&values)[N])
		{
			return std::ranges::all_of(values, [](const float value) { return std::isfinite(value); });
		}

		// -------------------------------------------------------

		/**
		 * @class Obj8Writer
		 * @brief Checks an Obj8Data, then writes it in file order: header, tables, then the commands LOD by LOD.
		 */
		class Obj8Writer
		{
		public:
			Obj8Writer(const Obj8Data &data, std::string &out) : m_Data(data), m_Out(out) {}

			bool Write(std::string &error)
			{
				error = Check();
				if (!error.empty())
					return false;

				const Obj8Data &d = m_Data;
				m_Out.reserve(256 + d.vertices.size() * 96 + d.indices.size() * 7 + d.batches.size() * 64 +
					d.lights.size() * 128);
				WriteHeader();
				WriteTables();
				WriteCommands();
				if (m_BadNumber)
				{
					error = "A number in the object can't be written as text";
					return false;
				}
				return true;
			}

		private:
			// -------------------------------------------------------
			// What can't be written

			std::string Check() const
			{
				const Obj8Data &d = m_Data;

				if (!d.nodes.empty())
				{
					return "Animated object: " + Str(d.nodes.size()) +
						" animation groups (ANIM_begin); only static objects are written";
				}
				if (!d.visibility.empty())
					return "Hide / show rules (ANIM_hide / ANIM_show): only static objects are written";
				if (d.manipulatorCount > 0)
					return Str(d.manipulatorCount) + " manipulators (ATTR_manip_*): the reader doesn't keep them";
				if (!d.decals.empty())
				{
					return Str(d.decals.size()) + " decals (" + d.decals.front().directive +
						"): decal directives aren't written";
				}
				if (!d.lineVertices.empty() || d.linesCommandCount > 0)
					return "Lines (VLINE / LINES): only triangles are written";
				if (!d.lightVertices.empty())
					return "VLIGHT vertices (legacy LIGHTS): only named, parameterized and custom lights are written";
				if (d.unknownCommandCount > 0)
				{
					return Str(d.unknownCommandCount) +
						" commands the reader didn't know: writing would leave them out";
				}

				if (std::string problem = CheckSettings(); !problem.empty())
					return problem;
				if (std::string problem = CheckGeometry(); !problem.empty())
					return problem;
				for (size_t i = 0; i < d.batches.size(); ++i)
				{
					if (std::string problem = CheckBatch(d.batches[i]); !problem.empty())
						return "Batch " + Str(i) + ": " + problem;
				}
				for (size_t i = 0; i < d.lights.size(); ++i)
				{
					if (std::string problem = CheckLight(d.lights[i]); !problem.empty())
					{
						const std::string &name = d.lights[i].name;
						return "Light " + Str(i) + (name.empty() ? "" : " (" + name + ")") + ": " + problem;
					}
				}
				return {};
			}

			/* @brief Textures, material directives and the object-wide settings. */
			std::string CheckSettings() const
			{
				const Obj8Data &d = m_Data;

				const std::pair<const char *, const std::string *> paths[] =
				{
					{ "TEXTURE", &d.texture }, { "TEXTURE_LIT", &d.textureLit },
					{ "the normal texture", &d.textureNormal }, { "TEXTURE_DRAPED", &d.textureDraped },
					{ "TEXTURE_DRAPED_NORMAL", &d.textureDrapedNormal },
					{ "TEXTURE_MAP material_gloss", &d.textureMaterialGloss }, { "TEXTURE_MAP gloss", &d.textureGloss },
					{ "WEATHER", &d.weatherMask }, { "DECAL_LIB", &d.decalLibrary },
					{ "TEXTURE_CONTROL", &d.textureControl }, { "TEXTURE_MODULATOR", &d.textureModulator },
					{ "TEXTURE_TERRAIN", &d.textureTerrain }, { "PARTICLE_SYSTEM", &d.particleSystem }
				};
				for (const auto &[name, path] : paths)
				{
					if (const std::string problem = PathProblem(*path); !problem.empty())
						return std::string(name) + " path " + Quoted(*path) + " " + problem;
				}

				const std::pair<const char *, float> numbers[] =
				{
					{ "TEXTURE_NORMAL ratio", d.normalRatio }, { "BLEND_HASH", d.blendHashRatio },
					{ "SUPER_ROUGHNESS", d.superRoughness }, { "SNOW_ALBEDO_LUMA", d.snowAlbedoLuma[0] },
					{ "SNOW_ALBEDO_LUMA", d.snowAlbedoLuma[1] }, { "SNOW_ALBEDO_LUMA", d.snowAlbedoLuma[2] },
					{ "SNOW_ALBEDO_LUMA", d.snowAlbedoLuma[3] }, { "TEXTURE_TERRAIN scale", d.textureTerrainScale[0] },
					{ "TEXTURE_TERRAIN scale", d.textureTerrainScale[1] }, { "GLOBAL_no_blend", d.globalNoBlend },
					{ "GLOBAL_shadow_blend", d.globalShadowBlend }, { "GLOBAL_specular", d.globalSpecular },
					{ "GLOBAL_tint", d.globalTintAlbedo }, { "GLOBAL_tint", d.globalTintEmissive },
					{ "GLOBAL_luminance", d.globalLuminance }, { "ATTR_LOD_draped", d.lodDraped }
				};
				for (const auto &[name, value] : numbers)
				{
					if (!std::isfinite(value))
						return std::string(name) + " isn't a finite number";
				}

				// States no directive gives the reader
				const auto nonZero = [](const float value) { return value != 0.0f; };
				if (d.normalFromTextureMap && d.textureNormal.empty())
					return "A TEXTURE_MAP normal without a texture";
				if (d.normalRatio != 1.0f && (d.textureNormal.empty() || d.normalFromTextureMap))
				{
					return "A normal ratio of " + Number(d.normalRatio) +
						" needs a TEXTURE_NORMAL (a TEXTURE_MAP normal has none)";
				}
				if (d.drapedNormalMetalness && d.textureDrapedNormal.empty())
					return "NORMAL_METALNESS for draped geometry without a TEXTURE_DRAPED_NORMAL";
				if (!d.blendHash && d.blendHashRatio != 0.0f)
					return "A BLEND_HASH ratio without BLEND_HASH";
				if (!d.hasSnowAlbedoLuma && std::ranges::any_of(d.snowAlbedoLuma, nonZero))
					return "SNOW_ALBEDO_LUMA values without SNOW_ALBEDO_LUMA";
				if (d.textureTerrain.empty() && std::ranges::any_of(d.textureTerrainScale, nonZero))
					return "TEXTURE_TERRAIN scales without a texture";
				if (!d.hasGlobalNoBlend && d.globalNoBlend != 0.5f)
					return "A GLOBAL_no_blend value without GLOBAL_no_blend";
				if (!d.hasGlobalShadowBlend && d.globalShadowBlend != 0.5f)
					return "A GLOBAL_shadow_blend value without GLOBAL_shadow_blend";
				if (!d.hasGlobalSpecular && d.globalSpecular != 0.0f)
					return "A GLOBAL_specular value without GLOBAL_specular";

				const std::pair<const char *, const Obj8LayerGroup *> groups[] =
				{
					{ "ATTR_layer_group", &d.layerGroup }, { "ATTR_layer_group_draped", &d.layerGroupDraped }
				};
				for (const auto &[name, group] : groups)
				{
					if (!IsPlainWord(group->name))
						return std::string(name) + " name " + Quoted(group->name) + NOT_ONE_WORD;
					if (std::abs(group->offset) > MAX_FLOAT_INT)
						return std::string(name) + " offset " + std::to_string(group->offset) + TOO_LARGE;
				}
				return {};
			}

			/* @brief The vertex and index tables and the LODs. */
			std::string CheckGeometry() const
			{
				const Obj8Data &d = m_Data;
				if (d.vertices.size() > MAX_COUNT || d.indices.size() > MAX_COUNT)
				{
					return "Too many vertices or indices for an OBJ8 (" + Str(d.vertices.size()) + " / " +
						Str(d.indices.size()) + ")";
				}

				for (size_t i = 0; i < d.vertices.size(); ++i)
				{
					const Obj8Vertex &v = d.vertices[i];
					if (!AllFinite(v.position) || !AllFinite(v.normal) || !AllFinite(v.uv))
						return "Vertex " + Str(i) + " holds a number that isn't finite";
				}

				for (size_t i = 0; i < d.indices.size(); ++i)
				{
					if (d.indices[i] >= d.vertices.size())
					{
						return "Index " + Str(i) + " (" + Str(d.indices[i]) + ") is past the " +
							Str(d.vertices.size()) + " vertices";
					}
				}

				for (size_t i = 0; i < d.lods.size(); ++i)
				{
					if (!AllFinite({ d.lods[i].nearDistance, d.lods[i].farDistance }))
						return "LOD " + Str(i) + " has a distance that isn't finite";
				}
				return {};
			}

			std::string CheckLod(const int lod) const
			{
				if (lod < -1 || lod >= static_cast<int>(m_Data.lods.size()))
				{
					return "in LOD " + std::to_string(lod) + ", which the object doesn't have (" +
						Str(m_Data.lods.size()) + " LODs)";
				}
				return {};
			}

			std::string CheckBatch(const Obj8Batch &batch) const
			{
				if (batch.node >= 0)
					return "animated (in animation group " + std::to_string(batch.node) + ")";
				if (!batch.visibility.empty())
					return "has hide / show rules";
				if (std::string problem = CheckLod(batch.lod); !problem.empty())
					return problem;

				for (const Obj8Batch::Range &range : batch.ranges)
				{
					if (range.count % 3 != 0)
						return "TRIS count " + Str(range.count) + " isn't a multiple of 3";
					const uint64_t end = static_cast<uint64_t>(range.offset) + range.count;
					if (range.count > 0 && end > m_Data.indices.size())
					{
						return "TRIS " + Str(range.offset) + " " + Str(range.count) + " runs past the " +
							Str(m_Data.indices.size()) + " indices";
					}
				}

				const Obj8DrawState &s = batch.state;
				if (!AllFinite({ s.alphaCutoff, s.shinyRatio, s.lightLevelV1, s.lightLevelV2, s.lightLevelBrightness }))
					return "a draw state number isn't finite";
				if (!s.blend && s.shadowBlend)
					return "shadow blending without blending (no command gives that state)";
				if (s.cockpit)
					return "cockpit geometry (ATTR_cockpit*): the reader doesn't keep which panel it shows";
				if (!s.hard && (s.hardDeck || !s.hardSurface.empty()))
					return "a hard surface without ATTR_hard";
				if (s.hard && !s.hardSurface.empty() && !IsPlainWord(s.hardSurface))
					return "hard surface " + Quoted(s.hardSurface) + NOT_ONE_WORD;
				if (std::abs(s.polygonOffset) > MAX_FLOAT_INT)
					return "ATTR_poly_os " + std::to_string(s.polygonOffset) + TOO_LARGE;
				if (!s.hasLightLevel && s.lightLevelDataref != DatarefRef{})
					return "a light level dataref without ATTR_light_level";
				if (s.hasLightLevel && !IsKeptDataref(s.lightLevelDataref))
					return "light level dataref " + Quoted(s.lightLevelDataref.ToString()) + MISREAD;
				return {};
			}

			std::string CheckLight(const Obj8Light &light) const
			{
				if (light.node >= 0)
					return "animated (in animation group " + std::to_string(light.node) + ")";
				if (!light.visibility.empty())
					return "has hide / show rules";
				if (std::string problem = CheckLod(light.lod); !problem.empty())
					return problem;
				const auto finite = [](const float value) { return std::isfinite(value); };
				if (!AllFinite(light.position) || !std::ranges::all_of(light.params, finite))
					return "a number that isn't finite";

				switch (light.kind)
				{
					case Obj8Light::Kind::Named:
					case Obj8Light::Kind::Param:
					{
						if (!IsPlainWord(light.name))
							return "the name" + std::string(NOT_ONE_WORD);
						if (light.dataref != DatarefRef{})
							return "LIGHT_NAMED / LIGHT_PARAM take no dataref";
						for (const std::string &arg : light.extraArgs)
						{
							if (!IsPlainWord(arg))
								return "argument " + Quoted(arg) + NOT_ONE_WORD;
							if (ReadsAsNumber(arg))
								return "argument " + Quoted(arg) + " would read back as a number";
						}
						return {};
					}

					case Obj8Light::Kind::Custom:
					case Obj8Light::Kind::SpillCustom:
					{
						if (!light.name.empty() || !light.extraArgs.empty())
							return "a custom light takes no name or word arguments";
						if (light.params.size() != 9)
							return "a custom light takes 9 numbers after its position, not " + Str(light.params.size());
						if (!IsKeptDataref(light.dataref))
							return "dataref " + Quoted(light.dataref.ToString()) + MISREAD;
						return {};
					}

					case Obj8Light::Kind::Legacy:
						break;
				}
				return "a legacy LIGHTS light (VLIGHT table): only named, parameterized and custom lights are written";
			}

			// -------------------------------------------------------
			// Writing

			void Line(const std::string_view text)
			{
				m_Out += text;
				m_Out += '\n';
			}

			void Value(const float value)
			{
				m_Out += ' ';
				if (!AppendNumber(m_Out, value))
					m_BadNumber = true;
			}

			void Value(const long long value)
			{
				m_Out += ' ';
				if (!AppendInteger(m_Out, value))
					m_BadNumber = true;
			}

			void Word(const std::string_view word)
			{
				m_Out += ' ';
				m_Out += word;
			}

			/* @brief "COMMAND value" on a line of its own. */
			void Command(const std::string_view command, const float value)
			{
				m_Out += command;
				Value(value);
				Line("");
			}

			/* @brief "COMMAND path" for a set path; nothing for an empty one. */
			void Directive(const std::string_view command, const std::string &path)
			{
				if (path.empty())
					return;
				m_Out += command;
				Word(path);
				Line("");
			}

			/**
			 * @brief TEXTURE_NORMAL / TEXTURE_DRAPED_NORMAL. The reader takes a first word that is a number as the
			 * ratio when more words follow, so the ratio is written then (and when it isn't 1).
			 */
			void NormalDirective(const std::string_view command, const float ratio, const std::string &path)
			{
				std::vector<std::string_view> words;
				Tokenize(path, words);
				float value = 0.0f;
				const bool misread = words.size() > 1 && TryParseFloat(words[0], value);

				m_Out += command;
				if (ratio != 1.0f || misread)
					Value(ratio);
				Word(path);
				Line("");
			}

			void WriteHeader()
			{
				const Obj8Data &d = m_Data;
				Line("I");
				Line("800");
				Line("OBJ");
				Line("");

				Directive("TEXTURE", d.texture);
				Directive("TEXTURE_LIT", d.textureLit);
				if (!d.textureNormal.empty())
				{
					if (d.normalFromTextureMap)
						Directive("TEXTURE_MAP normal", d.textureNormal);
					else
						NormalDirective("TEXTURE_NORMAL", d.normalRatio, d.textureNormal);
				}
				if (d.normalMetalness)
					Line("NORMAL_METALNESS");	// Before TEXTURE_DRAPED_NORMAL: it applies to the normal map named last
				Directive("TEXTURE_MAP material_gloss", d.textureMaterialGloss);
				Directive("TEXTURE_MAP gloss", d.textureGloss);
				Directive("TEXTURE_DRAPED", d.textureDraped);
				if (!d.textureDrapedNormal.empty())
				{
					NormalDirective("TEXTURE_DRAPED_NORMAL", 1.0f, d.textureDrapedNormal);
					if (d.drapedNormalMetalness)
						Line("NORMAL_METALNESS");
				}
				if (d.normalTranslucency)
					Line("NORMAL_TRANSLUCENCY");
				Directive("TEXTURE_CONTROL", d.textureControl);
				Directive("TEXTURE_MODULATOR", d.textureModulator);
				if (!d.textureTerrain.empty())
				{
					m_Out += "TEXTURE_TERRAIN";
					Value(d.textureTerrainScale[0]);
					Value(d.textureTerrainScale[1]);
					Word(d.textureTerrain);
					Line("");
				}
				if (d.blendGlass)
					Line("BLEND_GLASS");
				if (d.blendHash)
				{
					m_Out += "BLEND_HASH";
					if (d.blendHashRatio != 0.0f)
						Value(d.blendHashRatio);
					Line("");
				}
				if (d.superRoughness != 0.0f)
					Command("SUPER_ROUGHNESS", d.superRoughness);
				Directive("WEATHER", d.weatherMask);
				if (d.weatherTransparent)
					Line("WEATHER_TRANSPARENT");
				if (d.hasSnowAlbedoLuma)
				{
					m_Out += "SNOW_ALBEDO_LUMA";
					for (const float value : d.snowAlbedoLuma)
						Value(value);
					Line("");
				}
				Directive("DECAL_LIB", d.decalLibrary);
				Directive("PARTICLE_SYSTEM", d.particleSystem);

				if (d.hasGlobalNoBlend)
					Command("GLOBAL_no_blend", d.globalNoBlend);
				if (d.hasGlobalShadowBlend)
					Command("GLOBAL_shadow_blend", d.globalShadowBlend);
				if (d.hasGlobalSpecular)
					Command("GLOBAL_specular", d.globalSpecular);
				if (d.globalTintAlbedo != 0.0f || d.globalTintEmissive != 0.0f)
				{
					m_Out += "GLOBAL_tint";
					Value(d.globalTintAlbedo);
					Value(d.globalTintEmissive);
					Line("");
				}
				if (d.globalLuminance != 0.0f)
					Command("GLOBAL_luminance", d.globalLuminance);
				if (d.globalNoShadow)
					Line("GLOBAL_no_shadow");
				if (d.globalCockpitLit)
					Line("GLOBAL_cockpit_lit");
				if (d.tilted)
					Line("TILTED");

				m_Out += "POINT_COUNTS";
				Value(static_cast<long long>(d.vertices.size()));
				Value(0ll);
				Value(0ll);
				Value(static_cast<long long>(d.indices.size()));
				Line("");
				Line("");
			}

			void WriteTables()
			{
				for (const Obj8Vertex &v : m_Data.vertices)
				{
					m_Out += "VT";
					for (const float value : v.position)
						Value(value);
					for (const float value : v.normal)
						Value(value);
					Value(v.uv[0]);
					Value(v.uv[1]);
					m_Out += '\n';
				}
				if (!m_Data.vertices.empty())
					Line("");

				// Rows of ten, then one index per row
				const std::vector<uint32_t> &indices = m_Data.indices;
				const size_t rows = indices.size() / 10 * 10;
				for (size_t i = 0; i < rows; i += 10)
				{
					m_Out += "IDX10";
					for (size_t j = i; j < i + 10; ++j)
						Value(static_cast<long long>(indices[j]));
					m_Out += '\n';
				}
				for (size_t i = rows; i < indices.size(); ++i)
				{
					m_Out += "IDX";
					Value(static_cast<long long>(indices[i]));
					m_Out += '\n';
				}
				if (!indices.empty())
					Line("");
			}

			void WriteCommands()
			{
				const Obj8Data &d = m_Data;
				const Obj8Data defaults;
				const auto layerGroup = [this](const std::string_view command, const Obj8LayerGroup &group,
					const Obj8LayerGroup &fallback)
				{
					if (group.name == fallback.name && group.offset == fallback.offset)
						return;
					m_Out += command;
					Word(group.name);
					Value(static_cast<long long>(group.offset));
					Line("");
				};
				layerGroup("ATTR_layer_group", d.layerGroup, defaults.layerGroup);
				layerGroup("ATTR_layer_group_draped", d.layerGroupDraped, defaults.layerGroupDraped);
				if (d.lodDraped != 0.0f)
					Command("ATTR_LOD_draped", d.lodDraped);

				// The reader's draw state: the default at the top of the commands, carried over each ATTR_LOD
				Obj8DrawState state;
				WriteLod(-1, state);
				for (size_t lod = 0; lod < d.lods.size(); ++lod)
				{
					m_Out += "ATTR_LOD";
					Value(d.lods[lod].nearDistance);
					Value(d.lods[lod].farDistance);
					Line("");
					WriteLod(static_cast<int>(lod), state);
				}
			}

			/* @brief The batches of one LOD (-1: outside any LOD) in order, then its lights. */
			void WriteLod(const int lod, Obj8DrawState &state)
			{
				bool lodStart = lod >= 0;
				for (const Obj8Batch &batch : m_Data.batches)
				{
					if (batch.lod != lod || batch.GetIndexCount() == 0)
						continue;

					WriteStateChange(state, batch.state, lodStart);
					state = batch.state;
					lodStart = false;
					for (const Obj8Batch::Range &range : batch.ranges)
					{
						if (range.count == 0)
							continue;
						m_Out += "TRIS";
						Value(static_cast<long long>(range.offset));
						Value(static_cast<long long>(range.count));
						Line("");
					}
				}

				for (const Obj8Light &light : m_Data.lights)
				{
					if (light.lod == lod)
						WriteLight(light);
				}
			}

			/**
			 * @brief The ATTR_* lines that take the reader's state `from` to `to`. Each group of settings is written
			 * with a command that sets the whole group. At an LOD start a setting that changes how X-Plane draws is
			 * also written when it differs from the default (in case a reader starts each LOD from it); values the
			 * reader keeps that don't (a blended batch's cutoff, a switched-off light level's range) follow the reader.
			 */
			void WriteStateChange(const Obj8DrawState &from, const Obj8DrawState &to, const bool lodStart)
			{
				Obj8DrawState current = from;
				const auto differs = [&](const auto &get)
				{
					return get(current) != get(to) || (lodStart && get(DEFAULT_STATE) != get(to));
				};

				// Blending: ATTR_no_blend / ATTR_shadow_blend set their cutoff, ATTR_blend keeps the reader's
				const auto blend = [](const Obj8DrawState &s) { return s.blend; };
				const auto shadowBlend = [](const Obj8DrawState &s) { return s.shadowBlend; };
				const auto cutoff = [](const Obj8DrawState &s) { return s.alphaCutoff; };
				const bool cutoffDraws = !to.blend || to.shadowBlend;
				const bool cutoffChanges = cutoffDraws ? differs(cutoff) : current.alphaCutoff != to.alphaCutoff;
				if (differs(blend) || differs(shadowBlend) || cutoffChanges)
				{
					if (!to.blend)
						Command("ATTR_no_blend", to.alphaCutoff);
					else if (to.shadowBlend)
						Command("ATTR_shadow_blend", to.alphaCutoff);
					else
					{
						if (current.alphaCutoff != to.alphaCutoff)
							Command("ATTR_no_blend", to.alphaCutoff);
						Line("ATTR_blend");
					}
					current.blend = to.blend;
					current.shadowBlend = to.shadowBlend;
					current.alphaCutoff = to.alphaCutoff;
				}

				const auto toggle = [&](bool Obj8DrawState::*field, std::string_view on, std::string_view off)
				{
					if (differs([field](const Obj8DrawState &s) { return s.*field; }))
					{
						Line(to.*field ? on : off);
						current.*field = to.*field;
					}
				};
				toggle(&Obj8DrawState::cull, "ATTR_cull", "ATTR_no_cull");
				toggle(&Obj8DrawState::depth, "ATTR_depth", "ATTR_no_depth");
				toggle(&Obj8DrawState::draped, "ATTR_draped", "ATTR_no_draped");
				toggle(&Obj8DrawState::castShadow, "ATTR_shadow", "ATTR_no_shadow");
				toggle(&Obj8DrawState::flatShading, "ATTR_shade_flat", "ATTR_shade_smooth");
				toggle(&Obj8DrawState::solidCamera, "ATTR_solid_camera", "ATTR_no_solid_camera");
				toggle(&Obj8DrawState::drawEnabled, "ATTR_draw_enable", "ATTR_draw_disable");

				const auto hard = [](const Obj8DrawState &s) { return s.hard; };
				const auto hardDeck = [](const Obj8DrawState &s) { return s.hardDeck; };
				const auto hardSurface = [](const Obj8DrawState &s) { return s.hardSurface; };
				if (differs(hard) || differs(hardDeck) || differs(hardSurface))
				{
					if (!to.hard)
						Line("ATTR_no_hard");
					else
					{
						m_Out += to.hardDeck ? "ATTR_hard_deck" : "ATTR_hard";
						if (!to.hardSurface.empty())
							Word(to.hardSurface);
						Line("");
					}
					current.hard = to.hard;
					current.hardDeck = to.hardDeck;
					current.hardSurface = to.hardSurface;
				}

				if (differs([](const Obj8DrawState &s) { return s.polygonOffset; }))
				{
					m_Out += "ATTR_poly_os";
					Value(static_cast<long long>(to.polygonOffset));
					Line("");
					current.polygonOffset = to.polygonOffset;
				}

				WriteLightLevelChange(current, to, lodStart);

				if (differs([](const Obj8DrawState &s) { return s.shinyRatio; }))
				{
					Command("ATTR_shiny_rat", to.shinyRatio);
					current.shinyRatio = to.shinyRatio;
				}
			}

			/**
			 * @brief ATTR_light_level and its resets. A light level that is off keeps the range (and, after
			 * ATTR_reset, the brightness) the reader last read, which only those two commands leave behind; ATTR_reset
			 * also zeroes the shininess, which the caller writes after this.
			 */
			void WriteLightLevelChange(Obj8DrawState &current, const Obj8DrawState &to, const bool lodStart)
			{
				const bool same = current.hasLightLevel == to.hasLightLevel &&
					current.lightLevelV1 == to.lightLevelV1 && current.lightLevelV2 == to.lightLevelV2 &&
					current.lightLevelDataref == to.lightLevelDataref &&
					current.lightLevelBrightness == to.lightLevelBrightness;
				if (same && !(lodStart && to.hasLightLevel))	// The default has the light level off
					return;

				const auto level = [this, &to](const float brightness)
				{
					m_Out += "ATTR_light_level";
					Value(to.lightLevelV1);
					Value(to.lightLevelV2);
					Word(to.lightLevelDataref.IsSet() ? to.lightLevelDataref.ToString() : std::string("none"));
					if (brightness != 0.0f)
						Value(brightness);
					Line("");
				};

				if (to.hasLightLevel)
				{
					level(to.lightLevelBrightness);
				}
				else if (to.lightLevelBrightness != 0.0f)
				{
					level(to.lightLevelBrightness);
					Line("ATTR_reset");
					current.shinyRatio = 0.0f;
				}
				else
				{
					if (current.lightLevelV1 != to.lightLevelV1 || current.lightLevelV2 != to.lightLevelV2)
						level(0.0f);
					Line("ATTR_light_level_reset");
				}

				current.hasLightLevel = to.hasLightLevel;
				current.lightLevelV1 = to.lightLevelV1;
				current.lightLevelV2 = to.lightLevelV2;
				current.lightLevelDataref = to.lightLevelDataref;
				current.lightLevelBrightness = to.lightLevelBrightness;
			}

			void WriteLight(const Obj8Light &light)
			{
				switch (light.kind)
				{
					case Obj8Light::Kind::Named:
					case Obj8Light::Kind::Param:
						m_Out += light.kind == Obj8Light::Kind::Named ? "LIGHT_NAMED" : "LIGHT_PARAM";
						Word(light.name);
						for (const float value : light.position)
							Value(value);
						for (const float value : light.params)
							Value(value);
						for (const std::string &arg : light.extraArgs)
							Word(arg);
						Line("");
						return;

					case Obj8Light::Kind::Custom:
					case Obj8Light::Kind::SpillCustom:
						m_Out += light.kind == Obj8Light::Kind::Custom ? "LIGHT_CUSTOM" : "LIGHT_SPILL_CUSTOM";
						for (const float value : light.position)
							Value(value);
						for (const float value : light.params)
							Value(value);
						Word(light.dataref.IsSet() ? light.dataref.ToString() : std::string("none"));
						Line("");
						return;

					case Obj8Light::Kind::Legacy:
						return;	// Refused by Check()
				}
			}

			const Obj8Data &m_Data;
			std::string &m_Out;
			bool m_BadNumber = false;			// A Value() that had no text (WriteObj8 then fails)
		};
	}

	// -------------------------------------------------------

	bool WriteObj8(const Obj8Data &data, std::string &out, std::string *error)
	{
		out.clear();
		std::string message;
		try
		{
			if (Obj8Writer(data, out).Write(message))
				return true;
		}
		catch (const std::exception &e)
		{
			message = std::string("Could not write the object: ") + e.what();
		}

		out.clear();
		if (error)
			*error = std::move(message);
		return false;
	}
}

// -------------------------------------------------------
