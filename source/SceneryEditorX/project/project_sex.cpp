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
 * project_sex.cpp
 * -------------------------------------------------------
 * Created: 18/10/2026
 * -------------------------------------------------------
 */
#include "project_sex.h"
#include "project_archive.h"
#include <unordered_set>

// -------------------------------------------------------

namespace SceneryEditorX::ProjectFile
{
	namespace
	{
		constexpr uint8_t MAGIC[8] = { 0x89, 'S', 'E', 'X', 0x0D, 0x0A, 0x1A, 0x0A };

		constexpr const char *TAG_INFO = "INFO";
		constexpr const char *TAG_LIBRARIES = "LIBS";
		constexpr const char *TAG_SIGN_KITS = "SKIT";
		constexpr const char *TAG_AIRPORT = "APRT";
		constexpr const char *TAG_ITEMS = "ITEM";
		constexpr const char *TAG_LIBRARY = "LIBR";
		constexpr const char *TAG_ENVIRONMENT = "ENVR";
		constexpr const char *TAG_LIBRARY_FILTERS = "LFLT";
		constexpr const char *TAG_VIEW = "VIEW";
		constexpr const char *TAG_TERRAIN = "TERR";
		constexpr const char *TAG_TERRAIN_HEIGHTS = "THGT";

		constexpr uint32_t CHUNK_VERSION = 1;

		/* @brief The INFO chunk's payload. */
		struct ProjectHeader
		{
			ProjectInfo info;
			GeoReference datum;
			PropertyList wedPreferences;
			PropertyList properties;
		};

		template<typename A> void Visit(A &a, ProjectHeader &v)
		{
			a.Field("info", v.info);
			a.Field("datum", v.datum);
			a.Properties("wed-preferences", v.wedPreferences);
			a.Properties("properties", v.properties);
		}

		/** @brief The TERR chunk's payload. The areas are the project's own: with their heights they are too big to copy. */
		struct TerrainRecord
		{
			std::vector<TerrainEditArea> *areas = nullptr;
			std::vector<std::string> layersWithHeights;		// Ids, each with a THGT chunk: what is missing can be told
		};

		template<typename A> void Visit(A &a, TerrainRecord &v)
		{
			a.Field("areas", *v.areas);
			a.Field("layers-with-heights", v.layersWithHeights);
		}

		/** @brief A THGT chunk's payload. */
		struct TerrainHeightsRecord
		{
			std::string layer;								// TerrainLayer::id
			XPlane::TerrainHeights *heights = nullptr;
		};

		template<typename A> void Visit(A &a, TerrainHeightsRecord &v)
		{
			a.Field("layer", v.layer);
			a.Field("heights", *v.heights);
		}

		template<typename T>
		std::string Encode(const T &value)
		{
			std::string bytes;
			BinaryWriter writer(bytes);
			writer.Write(value);
			return bytes;
		}

		template<typename T>
		bool Decode(const std::string_view bytes, T &value, std::string &error)
		{
			BinaryReader reader(bytes.data(), bytes.size());
			reader.Read(value);
			if (!reader.Ok())
			{
				error = reader.GetError();
				return false;
			}
			return true;
		}

		template<typename T>
		void Put(std::string &out, const T value)
		{
			BinaryWriter writer(out);
			writer.WriteScalar(value);
		}

		template<typename T>
		T Get(const uint8_t *data)
		{
			T value{};
			BinaryReader reader(data, sizeof(T));
			reader.ReadScalar(value);
			return value;
		}

		/* @brief A section's bytes: from the cache when its revision is unchanged, encoded (and cached) otherwise. */
		template<typename T>
		std::string EncodeCached(const T &value, const SexWriteOptions &options, const std::string &key, const uint64_t revision)
		{
			if (!options.cache || revision == 0)
				return Encode(value);
			if (const std::string *cached = options.cache->Find(key, revision))
				return *cached;
			std::string bytes = Encode(value);
			options.cache->Store(key, revision, bytes);
			return bytes;
		}

		struct PendingChunk
		{
			std::string tag;
			std::string bytes;
		};

		/**
		 * @brief Gives the terrain layers the heights read from their own chunks, by id. What doesn't fit together (chunks lost
		 * to damage) is a warning: a layer keeps its place without its heights, heights whose layer is gone are left out.
		 */
		void AttachTerrainHeights(SceneryProject &project, std::vector<std::pair<std::string, XPlane::TerrainHeights>> &heights,
			const std::vector<std::string> &layersWithHeights, std::vector<std::string> *warnings)
		{
			std::unordered_set<std::string> expected(layersWithHeights.begin(), layersWithHeights.end());
			for (TerrainEditArea &area : project.terrainAreas)
			{
				for (TerrainLayer &layer : area.layers)
				{
					// Layers sharing an id (NormalizeProject gives the second another one) take theirs in the order written
					const auto it = std::ranges::find(heights, layer.id, &std::pair<std::string, XPlane::TerrainHeights>::first);
					if (it != heights.end())
					{
						layer.heights = std::move(it->second);
						heights.erase(it);
					}
					else if (expected.contains(layer.id) && warnings)
						warnings->push_back("Terrain layer '" + layer.name + "' of area '" + area.name + "' lost its heights");
				}
			}
			for (const auto &[layer, blocks] : heights)
			{
				if (warnings)
					warnings->push_back("The heights of the terrain layer " + layer + " were left out: the layer itself was lost");
			}
		}
	}

	// -------------------------------------------------------

	const std::string *SexEncodeCache::Find(const std::string &key, const uint64_t revision)
	{
		const auto it = m_Entries.find(key);
		if (it == m_Entries.end() || it->second.revision != revision)
		{
			++m_Misses;
			return nullptr;
		}
		++m_Hits;
		return &it->second.bytes;
	}

	void SexEncodeCache::Store(const std::string &key, const uint64_t revision, std::string bytes)
	{
		m_Entries[key] = Entry{ revision, std::move(bytes) };
	}

	// -------------------------------------------------------

	std::string WriteSex(const SceneryProject &project, const SexWriteOptions &options)
	{
		const SexSectionRevisions none;
		const SexSectionRevisions &revisions = options.revisions ? *options.revisions : none;

		std::vector<PendingChunk> chunks;
		{
			ProjectHeader header{ project.info, project.datum, project.wedPreferences, project.properties };
			header.info.formatVersion = FORMAT_VERSION;
			chunks.push_back({ TAG_INFO, EncodeCached(header, options, TAG_INFO, revisions.info) });
		}
		chunks.push_back({ TAG_LIBRARIES, EncodeCached(project.libraries, options, TAG_LIBRARIES, revisions.libraries) });
		if (!project.signKits.empty())
			chunks.push_back({ TAG_SIGN_KITS, Encode(project.signKits) });
		for (size_t i = 0; i < project.airports.size(); ++i)
		{
			const uint64_t revision = i < revisions.airports.size() ? revisions.airports[i] : 0;
			// Keyed by the airport id, so reordering airports still hits the cache.
			chunks.push_back({ TAG_AIRPORT, EncodeCached(project.airports[i], options, std::string(TAG_AIRPORT) + ":" + project.airports[i].airport.id, revision) });
		}
		chunks.push_back({ TAG_ITEMS, EncodeCached(project.items, options, TAG_ITEMS, revisions.items) });
		if (project.library)
			chunks.push_back({ TAG_LIBRARY, EncodeCached(*project.library, options, TAG_LIBRARY, revisions.library) });
		if (project.environment)
			chunks.push_back({ TAG_ENVIRONMENT, Encode(*project.environment) });
		if (!project.libraryFilters.empty())
			chunks.push_back({ TAG_LIBRARY_FILTERS, Encode(project.libraryFilters) });
		if (!project.view.IsEmpty())
			chunks.push_back({ TAG_VIEW, Encode(project.view) });
		if (!project.terrainAreas.empty())
		{
			TerrainRecord record{ const_cast<std::vector<TerrainEditArea> *>(&project.terrainAreas), {} };	// Only read
			std::vector<PendingChunk> heights;
			std::unordered_set<std::string> written;
			for (const TerrainEditArea &area : project.terrainAreas)
			{
				for (const TerrainLayer &layer : area.layers)
				{
					if (layer.heights.empty())
						continue;
					record.layersWithHeights.push_back(layer.id);
					// Keyed by the layer's id, like the airports. A second layer with that id must not get the first one's bytes
					const auto revision = revisions.terrainHeights.find(layer.id);
					const bool known = written.insert(layer.id).second && revision != revisions.terrainHeights.end();
					const TerrainHeightsRecord entry{ layer.id, const_cast<XPlane::TerrainHeights *>(&layer.heights) };
					heights.push_back({ TAG_TERRAIN_HEIGHTS,
						EncodeCached(entry, options, std::string(TAG_TERRAIN_HEIGHTS) + ":" + layer.id, known ? revision->second : 0) });
				}
			}
			chunks.push_back({ TAG_TERRAIN, Encode(record) });
			chunks.insert(chunks.end(), std::make_move_iterator(heights.begin()), std::make_move_iterator(heights.end()));
		}
		for (const SexExtraChunk &extra : options.extraChunks)
			chunks.push_back({ extra.tag, extra.bytes });

		// Header, then the table, then the payloads in table order
		std::string table;
		uint64_t offset = SEX_HEADER_SIZE + chunks.size() * SEX_CHUNK_ENTRY_SIZE;
		uint64_t total = offset;
		for (const PendingChunk &chunk : chunks)
			total += chunk.bytes.size();

		for (const PendingChunk &chunk : chunks)
		{
			char tag[4] = { ' ', ' ', ' ', ' ' };
			for (size_t i = 0; i < 4 && i < chunk.tag.size(); ++i)
				tag[i] = chunk.tag[i];
			table.append(tag, 4);
			Put<uint32_t>(table, CHUNK_VERSION);
			Put<uint64_t>(table, offset);
			Put<uint64_t>(table, chunk.bytes.size());
			Put<uint32_t>(table, Crc32(chunk.bytes.data(), chunk.bytes.size()));
			Put<uint32_t>(table, 0);
			offset += chunk.bytes.size();
		}

		std::string out;
		out.reserve(static_cast<size_t>(total));
		out.append(reinterpret_cast<const char *>(MAGIC), sizeof(MAGIC));
		Put<uint16_t>(out, SEX_FORMAT_MAJOR);
		Put<uint16_t>(out, SEX_FORMAT_MINOR);
		Put<uint32_t>(out, 0);
		Put<uint32_t>(out, static_cast<uint32_t>(chunks.size()));
		Put<uint32_t>(out, Crc32(table.data(), table.size()));
		Put<uint64_t>(out, total);
		out.append(table);
		for (const PendingChunk &chunk : chunks)
			out.append(chunk.bytes);
		return out;
	}

	bool IsSexData(const void *data, const size_t size)
	{
		return data && size >= sizeof(MAGIC) && std::memcmp(data, MAGIC, sizeof(MAGIC)) == 0;
	}

	bool ReadSexChunkTable(const void *data, const size_t size, std::vector<SexChunkInfo> &chunks, std::string *error)
	{
		chunks.clear();
		const auto fail = [error](const std::string &message)
		{
			if (error)
				*error = message;
			return false;
		};

		if (!IsSexData(data, size))
		{
			// A git checkout with text conversion turns the magic's CR LF into LF: say so, it's the usual cause.
			const auto *bytes = static_cast<const uint8_t *>(data);
			if (data && size >= 7 && bytes[0] == 0x89 && bytes[1] == 'S' && bytes[2] == 'E' && bytes[3] == 'X' && bytes[4] == 0x0A)
				return fail("The .sex file was converted as text (line endings changed, for example by git without '*.sex binary' in .gitattributes)");
			return fail("Not a Scenery Editor X binary project (.sex)");
		}
		if (size < SEX_HEADER_SIZE)
			return fail("The .sex file is truncated (no header)");

		const auto *bytes = static_cast<const uint8_t *>(data);
		const uint16_t major = Get<uint16_t>(bytes + 8);
		const uint32_t count = Get<uint32_t>(bytes + 16);
		const uint32_t tableCrc = Get<uint32_t>(bytes + 20);
		const uint64_t total = Get<uint64_t>(bytes + 24);

		if (major > SEX_FORMAT_MAJOR)
			return fail("The .sex file was written by a newer Scenery Editor X (format " + std::to_string(major) + ")");
		if (total > size)
			return fail("The .sex file is truncated (" + std::to_string(size) + " of " + std::to_string(total) + " bytes)");

		const uint64_t tableSize = static_cast<uint64_t>(count) * SEX_CHUNK_ENTRY_SIZE;
		if (SEX_HEADER_SIZE + tableSize > size)
			return fail("The .sex chunk table is truncated");
		if (Crc32(bytes + SEX_HEADER_SIZE, static_cast<size_t>(tableSize)) != tableCrc)
			return fail("The .sex chunk table is damaged (checksum mismatch)");

		chunks.reserve(count);
		for (uint32_t i = 0; i < count; ++i)
		{
			const uint8_t *entry = bytes + SEX_HEADER_SIZE + static_cast<size_t>(i) * SEX_CHUNK_ENTRY_SIZE;
			SexChunkInfo chunk;
			chunk.tag.assign(reinterpret_cast<const char *>(entry), 4);
			chunk.version = Get<uint32_t>(entry + 4);
			chunk.offset = Get<uint64_t>(entry + 8);
			chunk.size = Get<uint64_t>(entry + 16);
			chunk.crc = Get<uint32_t>(entry + 24);
			if (chunk.offset > size || chunk.size > size - chunk.offset)
				return fail("The .sex chunk " + chunk.tag + " points past the end of the file");
			chunks.push_back(std::move(chunk));
		}
		return true;
	}

	bool ParseSex(const void *data, const size_t size, SceneryProject &out, std::vector<std::string> *warnings, std::string *error, const SexReadOptions &options)
	{
		out = SceneryProject{};
		std::vector<SexChunkInfo> chunks;
		if (!ReadSexChunkTable(data, size, chunks, error))
			return false;

		const auto *bytes = static_cast<const uint8_t *>(data);
		bool sawInfo = false;
		size_t airportIndex = 0, heightsIndex = 0;
		std::vector<std::string> layersWithHeights;
		std::vector<std::pair<std::string, XPlane::TerrainHeights>> terrainHeights;		// By layer id, until every chunk is read
		for (const SexChunkInfo &chunk : chunks)
		{
			const std::string_view payload(reinterpret_cast<const char *>(bytes + chunk.offset), static_cast<size_t>(chunk.size));
			std::string label = chunk.tag;
			if (chunk.tag == TAG_AIRPORT)
				label += " " + std::to_string(airportIndex++);
			else if (chunk.tag == TAG_TERRAIN_HEIGHTS)
				label += " " + std::to_string(heightsIndex++);

			const auto damaged = [&](const std::string &reason)
			{
				const std::string message = "Chunk " + label + " is damaged: " + reason;
				if (!options.allowPartial)
				{
					if (error)
						*error = message;
					return false;
				}
				if (warnings)
					warnings->push_back(message + " (skipped)");
				return true;
			};

			if (Crc32(payload.data(), payload.size()) != chunk.crc)
			{
				if (!damaged("checksum mismatch"))
					return false;
				continue;
			}

			std::string decodeError;
			bool decoded = true;
			if (chunk.tag == TAG_INFO)
			{
				ProjectHeader header;
				decoded = Decode(payload, header, decodeError);
				if (decoded)
				{
					out.info = std::move(header.info);
					out.datum = header.datum;
					out.wedPreferences = std::move(header.wedPreferences);
					out.properties = std::move(header.properties);
					sawInfo = true;
				}
			}
			else if (chunk.tag == TAG_LIBRARIES)
				decoded = Decode(payload, out.libraries, decodeError);
			else if (chunk.tag == TAG_SIGN_KITS)
			{
				decoded = Decode(payload, out.signKits, decodeError);
				if (!decoded)
					out.signKits.clear();
			}
			else if (chunk.tag == TAG_AIRPORT)
			{
				ProjectAirport airport;
				decoded = Decode(payload, airport, decodeError);
				if (decoded)
					out.airports.push_back(std::move(airport));
			}
			else if (chunk.tag == TAG_ITEMS)
				decoded = Decode(payload, out.items, decodeError);
			else if (chunk.tag == TAG_LIBRARY)
			{
				out.library.emplace();
				decoded = Decode(payload, *out.library, decodeError);
				if (!decoded)
					out.library.reset();
			}
			else if (chunk.tag == TAG_ENVIRONMENT)
			{
				out.environment.emplace();
				decoded = Decode(payload, *out.environment, decodeError);
				if (!decoded)
					out.environment.reset();
			}
			else if (chunk.tag == TAG_LIBRARY_FILTERS)
			{
				decoded = Decode(payload, out.libraryFilters, decodeError);
				if (!decoded)
					out.libraryFilters.clear();
			}
			else if (chunk.tag == TAG_VIEW)
			{
				decoded = Decode(payload, out.view, decodeError);
				if (!decoded)
					out.view = {};
			}
			else if (chunk.tag == TAG_TERRAIN)
			{
				TerrainRecord record{ &out.terrainAreas, {} };
				decoded = Decode(payload, record, decodeError);
				if (decoded)
					layersWithHeights = std::move(record.layersWithHeights);
				else
					out.terrainAreas.clear();
			}
			else if (chunk.tag == TAG_TERRAIN_HEIGHTS)
			{
				XPlane::TerrainHeights heights;
				TerrainHeightsRecord record{ {}, &heights };
				decoded = Decode(payload, record, decodeError);
				if (decoded)
				{
					const size_t lost = std::erase_if(heights, [](const XPlane::TerrainHeightBlock &block) { return !XPlane::IsTerrainBlockOnGlobe(block.x, block.y); });
					if (lost > 0 && warnings)
						warnings->push_back(std::to_string(lost) + " height blocks of the terrain layer " + record.layer + " aren't on the globe and were left out");
					terrainHeights.emplace_back(std::move(record.layer), std::move(heights));
				}
			}
			// Other tags: extra data (cache stamps) or chunks from a newer editor

			if (!decoded && !damaged(decodeError))
				return false;
		}

		if (!sawInfo)
		{
			if (!options.allowPartial)
			{
				if (error)
					*error = "The .sex file has no project header (INFO chunk)";
				return false;
			}
			if (warnings)
				warnings->push_back("The project header was lost; defaults were used");
		}

		if (out.info.formatVersion > FORMAT_VERSION && warnings)
			warnings->push_back("Written by a newer editor (format " + std::to_string(out.info.formatVersion) + "); data it added may not be kept");
		out.info.formatVersion = FORMAT_VERSION;

		AttachTerrainHeights(out, terrainHeights, layersWithHeights, warnings);
		const std::vector<std::string> changes = NormalizeProject(out);
		if (warnings)
			warnings->insert(warnings->end(), changes.begin(), changes.end());
		return true;
	}

	bool ReadSexInfo(const void *data, const size_t size, ProjectInfo &info, std::string *error)
	{
		std::string payload;
		if (!FindSexChunk(data, size, TAG_INFO, payload))
		{
			if (error && error->empty())
				*error = "No readable project header";
			return false;
		}
		ProjectHeader header;
		std::string decodeError;
		if (!Decode(payload, header, decodeError))
		{
			if (error)
				*error = decodeError;
			return false;
		}
		info = std::move(header.info);
		return true;
	}

	bool FindSexChunk(const void *data, const size_t size, const std::string_view tag, std::string &bytes)
	{
		std::vector<SexChunkInfo> chunks;
		if (!ReadSexChunkTable(data, size, chunks, nullptr))
			return false;
		const auto *base = static_cast<const uint8_t *>(data);
		for (const SexChunkInfo &chunk : chunks)
		{
			if (chunk.tag != tag)
				continue;
			const auto *payload = reinterpret_cast<const char *>(base + chunk.offset);
			if (Crc32(payload, static_cast<size_t>(chunk.size)) != chunk.crc)
				return false;
			bytes.assign(payload, static_cast<size_t>(chunk.size));
			return true;
		}
		return false;
	}
}

// -------------------------------------------------------
