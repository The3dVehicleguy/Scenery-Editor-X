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
 * xp_dsf.cpp
 * -------------------------------------------------------
 * Created: 18/10/2026
 * -------------------------------------------------------
 */
#include "xp_dsf.h"
#include "xp_7z.h"
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/utils/float_chars.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	namespace
	{
		constexpr uint32_t FourCC(const char a, const char b, const char c, const char d)
		{
			return (static_cast<uint32_t>(static_cast<uint8_t>(a)) << 24) | (static_cast<uint32_t>(static_cast<uint8_t>(b)) << 16) |
				   (static_cast<uint32_t>(static_cast<uint8_t>(c)) << 8) | static_cast<uint32_t>(static_cast<uint8_t>(d));
		}

		/**
		 * @brief Reads the number a property's text starts with, after blanks and a '+', whatever decimal point the system uses.
		 * @param text Left with what follows the number.
		 * @return False, with value and text unchanged, when it doesn't start with one.
		 */
		bool ReadNumber(std::string_view &text, double &value)
		{
			std::string_view number = text.substr(std::min(text.find_first_not_of(" \t\r\n"), text.size()));
			if (number.size() > 1 && number[0] == '+' && number[1] != '-')
				number.remove_prefix(1);
			const auto [end, ec] = Utils::FloatChars::FromChars(number.data(), number.data() + number.size(), value);
			if (ec != std::errc())
				return false;
			text = number.substr(static_cast<size_t>(end - number.data()));
			return true;
		}

		/** @brief The number a property's text starts with, 0 when it doesn't start with one. */
		double ToNumber(std::string_view text)
		{
			double value = 0.0;
			ReadNumber(text, value);
			return value;
		}

		constexpr uint32_t ATOM_HEAD = FourCC('H', 'E', 'A', 'D');
		constexpr uint32_t ATOM_PROP = FourCC('P', 'R', 'O', 'P');
		constexpr uint32_t ATOM_DEFN = FourCC('D', 'E', 'F', 'N');
		constexpr uint32_t ATOM_TERT = FourCC('T', 'E', 'R', 'T');
		constexpr uint32_t ATOM_OBJT = FourCC('O', 'B', 'J', 'T');
		constexpr uint32_t ATOM_POLY = FourCC('P', 'O', 'L', 'Y');
		constexpr uint32_t ATOM_NETW = FourCC('N', 'E', 'T', 'W');
		constexpr uint32_t ATOM_DEMN = FourCC('D', 'E', 'M', 'N');
		constexpr uint32_t ATOM_GEOD = FourCC('G', 'E', 'O', 'D');
		constexpr uint32_t ATOM_POOL = FourCC('P', 'O', 'O', 'L');
		constexpr uint32_t ATOM_SCAL = FourCC('S', 'C', 'A', 'L');
		constexpr uint32_t ATOM_PO32 = FourCC('P', 'O', '3', '2');
		constexpr uint32_t ATOM_SC32 = FourCC('S', 'C', '3', '2');
		constexpr uint32_t ATOM_CMDS = FourCC('C', 'M', 'D', 'S');
		constexpr uint32_t ATOM_DEMS = FourCC('D', 'E', 'M', 'S');
		constexpr uint32_t ATOM_DEMI = FourCC('D', 'E', 'M', 'I');
		constexpr uint32_t ATOM_DEMD = FourCC('D', 'E', 'M', 'D');

		// Command ids
		enum : uint8_t
		{
			CMD_RESERVED = 0,
			CMD_POOL_SELECT = 1,
			CMD_JUNCTION_OFFSET_SELECT = 2,
			CMD_SET_DEFINITION8 = 3,
			CMD_SET_DEFINITION16 = 4,
			CMD_SET_DEFINITION32 = 5,
			CMD_SET_ROAD_SUBTYPE8 = 6,
			CMD_OBJECT = 7,
			CMD_OBJECT_RANGE = 8,
			CMD_NETWORK_CHAIN = 9,
			CMD_NETWORK_CHAIN_RANGE = 10,
			CMD_NETWORK_CHAIN32 = 11,
			CMD_POLYGON = 12,
			CMD_POLYGON_RANGE = 13,
			CMD_NESTED_POLYGON = 14,
			CMD_NESTED_POLYGON_RANGE = 15,
			CMD_TERRAIN_PATCH = 16,
			CMD_TERRAIN_PATCH_FLAGS = 17,
			CMD_TERRAIN_PATCH_FLAGS_LOD = 18,
			CMD_TRIANGLE = 23,
			CMD_TRIANGLE_CROSS_POOL = 24,
			CMD_TRIANGLE_RANGE = 25,
			CMD_TRIANGLE_STRIP = 26,
			CMD_TRIANGLE_STRIP_CROSS_POOL = 27,
			CMD_TRIANGLE_STRIP_RANGE = 28,
			CMD_TRIANGLE_FAN = 29,
			CMD_TRIANGLE_FAN_CROSS_POOL = 30,
			CMD_TRIANGLE_FAN_RANGE = 31,
			CMD_COMMENT8 = 32,
			CMD_COMMENT16 = 33,
			CMD_COMMENT32 = 34
		};

		constexpr uint16_t COMMENT_FILTER = 1;
		constexpr uint16_t COMMENT_AGL = 2;

		// Pool plane encodings
		constexpr uint8_t ENCODE_RAW = 0;
		constexpr uint8_t ENCODE_DIFFERENCED = 1;
		constexpr uint8_t ENCODE_RLE = 2;
		constexpr uint8_t ENCODE_RLE_DIFFERENCED = 3;

		/* @brief Bounds-checked little-endian reader. */
		class Reader
		{
		public:
			Reader(const uint8_t *data, const size_t size) : m_Data(data), m_Size(size) {}

			[[nodiscard]] bool Done() const { return m_Position >= m_Size; }
			[[nodiscard]] bool Overrun() const { return m_Overrun; }
			[[nodiscard]] size_t GetPosition() const { return m_Position; }
			[[nodiscard]] size_t GetRemaining() const { return m_Position < m_Size ? m_Size - m_Position : 0; }
			[[nodiscard]] const uint8_t *GetData() const { return m_Data; }
			[[nodiscard]] size_t GetSize() const { return m_Size; }

			uint8_t U8()
			{
				if (m_Position + 1 > m_Size) { m_Overrun = true; return 0; }
				return m_Data[m_Position++];
			}

			uint16_t U16()
			{
				if (m_Position + 2 > m_Size) { m_Overrun = true; m_Position = m_Size; return 0; }
				const uint16_t value = static_cast<uint16_t>(m_Data[m_Position] | (m_Data[m_Position + 1] << 8));
				m_Position += 2;
				return value;
			}

			uint32_t U32()
			{
				if (m_Position + 4 > m_Size) { m_Overrun = true; m_Position = m_Size; return 0; }
				const uint32_t value = static_cast<uint32_t>(m_Data[m_Position]) | (static_cast<uint32_t>(m_Data[m_Position + 1]) << 8) |
									   (static_cast<uint32_t>(m_Data[m_Position + 2]) << 16) | (static_cast<uint32_t>(m_Data[m_Position + 3]) << 24);
				m_Position += 4;
				return value;
			}

			int32_t S32() { return static_cast<int32_t>(U32()); }

			float F32()
			{
				const uint32_t bits = U32();
				float value;
				std::memcpy(&value, &bits, sizeof(value));
				return value;
			}

			void Skip(const size_t bytes)
			{
				if (m_Position + bytes > m_Size) { m_Overrun = true; m_Position = m_Size; return; }
				m_Position += bytes;
			}

			Reader Sub(const size_t bytes)
			{
				if (m_Position + bytes > m_Size) { m_Overrun = true; const Reader empty(m_Data, 0); m_Position = m_Size; return empty; }
				Reader sub(m_Data + m_Position, bytes);
				m_Position += bytes;
				return sub;
			}

		private:
			const uint8_t *m_Data;
			size_t m_Size;
			size_t m_Position = 0;
			bool m_Overrun = false;
		};

		struct Atom
		{
			uint32_t id = 0;
			Reader content{ nullptr, 0 };
		};

		/* @brief Reads the next "id, size (including this header), payload" atom. */
		bool NextAtom(Reader &reader, Atom &atom)
		{
			if (reader.GetRemaining() < 8)
				return false;
			atom.id = reader.U32();
			const uint32_t size = reader.U32();
			if (size < 8 || size - 8 > reader.GetRemaining())
				return false;
			atom.content = reader.Sub(size - 8);
			return true;
		}

		void ReadStringTable(Reader reader, std::vector<std::string> &out)
		{
			std::string current;
			while (!reader.Done())
			{
				const char c = static_cast<char>(reader.U8());
				if (c == '\0')
				{
					out.push_back(current);
					current.clear();
				}
				else
					current.push_back(c);
			}
			if (!current.empty())
				out.push_back(current);
		}

		// What one step of a pool's raw values is of its scale
		constexpr double REDUCE16 = 1.0 / 65535.0;
		constexpr double REDUCE32 = 1.0 / 4294967295.0;

		/**
		 * @brief The number a raw pool value stands for. Reading and writing share it: a point goes back on its scale when this gives the very same number.
		 * @note Compilers for processors with fused multiply-add (Apple silicon, newer x86-64) would add the offset to the product
		 * before it is rounded: whole numbers such as a road's level come out a last digit off then, and tiles read differently
		 * from one platform to the next. The volatile product is rounded first everywhere, whatever the compiler's flags are. Reading
		 * a tile takes as long as without it (GCC, Clang and MSVC, tiles of 27 and 208 MB): the values come one at a time anyway.
		 */
		double DecodeValue(const double raw, const double scale, const double offset, const double reduce)
		{
			if (scale == 0.0)
				return raw;
			const volatile double product = raw * scale * reduce;
			return product + offset;
		}

		/* @brief Counts what a read doesn't keep, for DsfFile::leftOut. */
		class LeftOut
		{
		public:
			void Add(const std::string_view what, const uint64_t count = 1)
			{
				if (count == 0)
					return;
				const auto it = std::ranges::find(m_Parts, what, &std::pair<std::string, uint64_t>::first);
				if (it != m_Parts.end())
					it->second += count;
				else if (m_Parts.size() < MOST_PARTS)
					m_Parts.emplace_back(std::string(what), count);
				else
					m_Others += count;
			}

			/* @brief "terrain patches (16427)", in the order they came up. */
			[[nodiscard]] std::vector<std::string> List() const
			{
				std::vector<std::string> list;
				const auto add = [&list](const std::string &what, const uint64_t count) { list.push_back(count > 1 ? what + " (" + std::to_string(count) + ")" : what); };
				for (const auto &[what, count] : m_Parts)
					add(what, count);
				if (m_Others != 0)
					add("other parts", m_Others);
				return list;
			}

		private:
			static constexpr size_t MOST_PARTS = 32;	// Told apart: only a garbled file has more

			std::vector<std::pair<std::string, uint64_t>> m_Parts;
			uint64_t m_Others = 0;
		};

		/* @brief An atom's id as text ("DEMS"), '?' for what can't be printed. */
		std::string GetAtomName(const uint32_t id)
		{
			std::string name;
			for (int shift = 24; shift >= 0; shift -= 8)
			{
				const char c = static_cast<char>(id >> shift);
				name.push_back(c >= ' ' && c <= '~' ? c : '?');
			}
			return name;
		}

		struct Pool
		{
			uint32_t count = 0;
			uint8_t planes = 0;
			std::vector<double> values;		// count * planes, interleaved per point, already scaled
		};

		/* @brief Decodes one plane of a pool into out[plane + i * planes]. */
		template<typename T>
		bool DecodePlane(Reader &reader, const uint32_t count, const uint8_t planes, const uint8_t plane, std::vector<double> &out, const double scale, const double offset, const double reduce)
		{
			const uint8_t encoding = reader.U8();
			if (encoding > ENCODE_RLE_DIFFERENCED)
				return false;
			const bool differenced = encoding == ENCODE_DIFFERENCED || encoding == ENCODE_RLE_DIFFERENCED;
			const bool rle = encoding == ENCODE_RLE || encoding == ENCODE_RLE_DIFFERENCED;

			const auto read = [&reader]() -> T
			{
				if constexpr (sizeof(T) == 2)
					return static_cast<T>(reader.U16());
				else
					return static_cast<T>(reader.U32());
			};

			T last = 0;
			uint32_t produced = 0;
			const auto emit = [&](T raw)
			{
				if (differenced)
				{
					raw = static_cast<T>(last + raw);
					last = raw;
				}
				out[static_cast<size_t>(plane) + static_cast<size_t>(produced) * planes] = DecodeValue(static_cast<double>(raw), scale, offset, reduce);
				++produced;
			};

			if (!rle)
			{
				for (uint32_t i = 0; i < count; ++i)
					emit(read());
			}
			else
			{
				while (produced < count && !reader.Overrun())
				{
					const uint8_t header = reader.U8();
					if (header & 0x80)
					{
						// A run: one value repeated
						uint32_t run = header & 0x7F;
						const T value = read();
						while (run-- > 0 && produced < count)
							emit(value);
					}
					else
					{
						uint32_t literal = header;
						while (literal-- > 0 && produced < count)
							emit(read());
					}
				}
			}
			return !reader.Overrun() && produced == count;
		}

		template<typename T>
		bool ReadPool(Reader reader, const std::vector<std::pair<float, float>> &scaling, Pool &pool, const double reduce)
		{
			pool.count = reader.U32();
			pool.planes = reader.U8();
			// Any number of planes: Ortho4XP's overlay patches have 9 (lon, lat, elevation, normal x / y, the photo's s / t,
			// the border's s / t). The values are bounded instead (as many as 50 million points of 8 planes)
			if (reader.Overrun() || static_cast<uint64_t>(pool.count) * pool.planes > 400'000'000ull)
				return false;
			if (pool.count == 0 || pool.planes == 0)
			{
				// Empty pools are written for unused pool slots (networks in overlays, for instance). Points without planes
				// are no points
				pool.count = 0;
				pool.values.clear();
				return true;
			}
			// Before making room: the count has to fit the bytes left. A plane takes its encoding and either its raw values or
			// runs of up to 127, each a length and one value
			const uint64_t raw = static_cast<uint64_t>(pool.count) * sizeof(T), runs = (static_cast<uint64_t>(pool.count) + 126) / 127 * (1 + sizeof(T));
			if ((1 + std::min(raw, runs)) * pool.planes > reader.GetRemaining())
				return false;
			pool.values.assign(static_cast<size_t>(pool.count) * pool.planes, 0.0);
			for (uint8_t plane = 0; plane < pool.planes; ++plane)
			{
				const double scale = plane < scaling.size() ? scaling[plane].first : 0.0;
				const double offset = plane < scaling.size() ? scaling[plane].second : 0.0;
				if (!DecodePlane<T>(reader, pool.count, pool.planes, plane, pool.values, scale, offset, reduce))
					return false;
			}
			return true;
		}

		DsfPoint PointOf(const Pool &pool, const uint32_t index)
		{
			DsfPoint point;
			if (index >= pool.count)
				return point;
			point.planes = static_cast<uint8_t>(std::min<size_t>(pool.planes, point.v.size()));	// Planes past 8 aren't kept
			for (uint8_t plane = 0; plane < point.planes; ++plane)
				point.v[plane] = pool.values[static_cast<size_t>(index) * pool.planes + plane];
			return point;
		}

		bool Fail(std::string *error, const std::string &message)
		{
			if (error)
				*error = message;
			return false;
		}
	}

	// -------------------------------------------------------

	std::string_view DsfFile::GetProperty(const std::string_view key) const
	{
		for (const auto &[name, value] : properties)
		{
			if (name == key)
				return value;
		}
		return {};
	}

	bool DsfFile::IsOverlay() const
	{
		return GetProperty("sim/overlay") == "1";
	}

	std::vector<std::pair<std::string, std::string>> DsfFile::GetExclusions() const
	{
		std::vector<std::pair<std::string, std::string>> exclusions;
		for (const auto &[name, value] : properties)
		{
			if (name.starts_with("sim/exclude_"))
				exclusions.emplace_back(name, value);
		}
		return exclusions;
	}

	std::vector<DsfExclusion> DsfFile::GetExclusionZones() const
	{
		std::vector<DsfExclusion> zones;
		for (const auto &[name, value] : properties)
		{
			DsfExclusion zone;
			if (ParseDsfExclusion(name, value, zone))
				zones.push_back(std::move(zone));
		}
		return zones;
	}

	bool ParseDsfExclusion(const std::string_view key, const std::string_view value, DsfExclusion &out)
	{
		constexpr std::string_view PREFIX = "sim/exclude_";
		if (!key.starts_with(PREFIX) || key.size() == PREFIX.size())
			return false;
		out = DsfExclusion();
		out.kind = std::string(key.substr(PREFIX.size()));

		// Numbers in order: the box, then (after ';') the polygon's pairs, whatever separates them ("/" or ",")
		const auto numbers = [](const std::string_view text, std::vector<double> &values)
		{
			size_t at = 0;
			while (at < text.size())
			{
				while (at < text.size() && (text[at] == '/' || text[at] == ',' || text[at] == ' ' || text[at] == '\t'))
					++at;
				if (at >= text.size())
					break;
				const std::string_view token = text.substr(at, std::min(text.find_first_of("/, \t", at), text.size()) - at);
				std::string_view rest = token;
				double number = 0.0;
				if (!ReadNumber(rest, number) || !rest.empty())
					return false;
				values.push_back(number);
				at += token.size();
			}
			return true;
		};

		const size_t split = value.find(';');
		std::vector<double> box, polygon;
		if (!numbers(value.substr(0, split), box) || box.size() != 4)
			return false;
		out.west = std::min(box[0], box[2]);
		out.east = std::max(box[0], box[2]);
		out.south = std::min(box[1], box[3]);
		out.north = std::max(box[1], box[3]);
		if (split != std::string_view::npos)
		{
			if (!numbers(value.substr(split + 1), polygon) || polygon.size() % 2 != 0)
				return false;
			if (polygon.size() >= 6)
			{
				for (size_t i = 0; i + 1 < polygon.size(); i += 2)
					out.polygon.emplace_back(polygon[i], polygon[i + 1]);
			}
		}
		return true;
	}

	bool DsfExclusion::Contains(const double longitude, const double latitude) const
	{
		if (longitude < west || longitude > east || latitude < south || latitude > north)
			return false;
		if (polygon.size() < 3)
			return true;
		bool inside = false;
		for (size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++)
		{
			const auto [xi, yi] = polygon[i];
			const auto [xj, yj] = polygon[j];
			if ((yi > latitude) != (yj > latitude) && longitude < (xj - xi) * (latitude - yi) / (yj - yi) + xi)
				inside = !inside;
		}
		return inside;
	}

	// -------------------------------------------------------

	const DsfRaster *DsfFile::FindRaster(const std::string_view name) const
	{
		for (const DsfRaster &raster : rasters)
		{
			if (raster.name == name)
				return &raster;
		}
		return nullptr;
	}

	float DsfRaster::At(const uint32_t x, const uint32_t y) const
	{
		if (width == 0 || height == 0 || values.size() < static_cast<size_t>(width) * height)
			return 0.0f;
		return values[static_cast<size_t>(std::min(y, height - 1)) * width + std::min(x, width - 1)];
	}

	namespace
	{
		/* @brief A point of the tile bounds in raster cells, clamped to the edges; false for an empty raster or bounds. */
		bool ToRasterCell(const DsfRaster &raster, const double longitude, const double latitude, const double west, const double south, const double east, const double north,
						  double &x, double &y)
		{
			if (raster.width == 0 || raster.height == 0 || east <= west || north <= south)
				return false;
			const double u = (longitude - west) / (east - west);
			const double v = (latitude - south) / (north - south);
			if (raster.IsPostCentric())
			{
				x = u * static_cast<double>(raster.width - 1);
				y = v * static_cast<double>(raster.height - 1);
			}
			else
			{
				x = u * static_cast<double>(raster.width) - 0.5;
				y = v * static_cast<double>(raster.height) - 0.5;
			}
			x = std::clamp(x, 0.0, static_cast<double>(raster.width - 1));
			y = std::clamp(y, 0.0, static_cast<double>(raster.height - 1));
			return true;
		}
	}

	float DsfRaster::Sample(const double longitude, const double latitude, const double west, const double south, const double east, const double north) const
	{
		double x, y;
		if (!ToRasterCell(*this, longitude, latitude, west, south, east, north, x, y))
			return 0.0f;
		const uint32_t x0 = static_cast<uint32_t>(x), y0 = static_cast<uint32_t>(y);
		const uint32_t x1 = std::min(x0 + 1, width - 1), y1 = std::min(y0 + 1, height - 1);
		const float fx = static_cast<float>(x - x0), fy = static_cast<float>(y - y0);
		const float bottom = At(x0, y0) + (At(x1, y0) - At(x0, y0)) * fx;
		const float top = At(x0, y1) + (At(x1, y1) - At(x0, y1)) * fx;
		return bottom + (top - bottom) * fy;
	}

	float DsfRaster::SampleNearest(const double longitude, const double latitude, const double west, const double south, const double east, const double north) const
	{
		double x, y;
		if (!ToRasterCell(*this, longitude, latitude, west, south, east, north, x, y))
			return 0.0f;
		return At(static_cast<uint32_t>(std::lround(x)), static_cast<uint32_t>(std::lround(y)));
	}

	// -------------------------------------------------------
	// Reading

	namespace
	{
		/** @brief The planes of one SCAL / SC32 atom: a scale and an offset each. */
		using PoolScaling = std::vector<std::pair<float, float>>;

		/** @brief The point pool atoms of one width: the nth scaling belongs to the nth pool. */
		struct PoolAtoms
		{
			std::vector<Reader> pools;
			std::vector<PoolScaling> scales;
		};

		/** @brief What the walk over the atoms finds that is decoded afterwards. */
		struct DsfAtoms
		{
			PoolAtoms narrow;				// 16-bit: POOL and SCAL
			PoolAtoms wide;					// 32-bit: PO32 and SC32
			std::vector<Reader> dems;		// DEMS atoms, only when rasters are wanted
			bool haveRasters = false;
			Reader commands{ nullptr, 0 };
			bool haveCommands = false;
		};

		/** @brief Counts an atom the editor doesn't know. */
		void NoteUnknownAtom(LeftOut &leftOut, const uint32_t id)
		{
			leftOut.Add("atoms the editor doesn't know: " + GetAtomName(id));
		}

		/** @brief Counts what a container atom holds past its last whole atom. */
		void NoteRest(LeftOut &leftOut, const Reader &container)
		{
			if (!container.Done())
				leftOut.Add("data after a damaged atom");
		}

		/** @brief HEAD: the properties. */
		void ReadHeadAtom(Reader head, DsfFile &out, LeftOut &leftOut)
		{
			Atom inner;
			while (NextAtom(head, inner))
			{
				if (inner.id != ATOM_PROP)
				{
					NoteUnknownAtom(leftOut, inner.id);
					continue;
				}
				std::vector<std::string> strings;
				ReadStringTable(inner.content, strings);
				for (size_t i = 0; i + 1 < strings.size(); i += 2)
					out.properties.emplace_back(strings[i], strings[i + 1]);
				leftOut.Add("a property without a value", strings.size() % 2);
			}
			NoteRest(leftOut, head);
		}

		/** @brief DEFN: the definition names. */
		void ReadDefinitionsAtom(Reader definitions, DsfFile &out, LeftOut &leftOut)
		{
			Atom inner;
			while (NextAtom(definitions, inner))
			{
				switch (inner.id)
				{
					case ATOM_TERT: ReadStringTable(inner.content, out.terrainDefinitions); break;
					case ATOM_OBJT: ReadStringTable(inner.content, out.objectDefinitions); break;
					case ATOM_POLY: ReadStringTable(inner.content, out.polygonDefinitions); break;
					case ATOM_NETW: ReadStringTable(inner.content, out.networkDefinitions); break;
					case ATOM_DEMN: ReadStringTable(inner.content, out.rasterDefinitions); break;
					default: NoteUnknownAtom(leftOut, inner.id); break;
				}
			}
			NoteRest(leftOut, definitions);
		}

		PoolScaling ReadScaling(Reader atom)
		{
			PoolScaling planes;
			while (atom.GetRemaining() >= 8)
			{
				const float scale = atom.F32();
				const float offset = atom.F32();
				planes.emplace_back(scale, offset);
			}
			return planes;
		}

		/** @brief GEOD: the point pools and their scaling, kept to be decoded when a command uses them. */
		void ReadGeodataAtom(Reader geodata, DsfAtoms &atoms, LeftOut &leftOut)
		{
			Atom inner;
			while (NextAtom(geodata, inner))
			{
				switch (inner.id)
				{
					case ATOM_POOL: atoms.narrow.pools.push_back(inner.content); break;
					case ATOM_PO32: atoms.wide.pools.push_back(inner.content); break;
					case ATOM_SCAL: atoms.narrow.scales.push_back(ReadScaling(inner.content)); break;
					case ATOM_SC32: atoms.wide.scales.push_back(ReadScaling(inner.content)); break;
					default: NoteUnknownAtom(leftOut, inner.id); break;
				}
			}
			NoteRest(leftOut, geodata);
		}

		/** @brief Walks the atoms between the header and the footer. */
		DsfAtoms ReadAtoms(Reader reader, const bool wantRasters, DsfFile &out, LeftOut &leftOut)
		{
			DsfAtoms atoms;
			Atom atom;
			while (NextAtom(reader, atom))
			{
				switch (atom.id)
				{
					case ATOM_HEAD: ReadHeadAtom(atom.content, out, leftOut); break;
					case ATOM_DEFN: ReadDefinitionsAtom(atom.content, out, leftOut); break;
					case ATOM_GEOD: ReadGeodataAtom(atom.content, atoms, leftOut); break;
					case ATOM_CMDS:
						if (atoms.haveCommands)
							leftOut.Add("commands before the last command atom");
						atoms.commands = atom.content;
						atoms.haveCommands = true;
						break;
					case ATOM_DEMS:
						atoms.haveRasters = true;
						if (wantRasters)
							atoms.dems.push_back(atom.content);
						break;
					default:
						NoteUnknownAtom(leftOut, atom.id);	// Anything newer
						break;
				}
			}
			NoteRest(leftOut, reader);
			return atoms;
		}

		// ------------------------------------------------------- Raster layers

		/** @brief DEMI: a raster layer without its name and values. */
		DsfRaster ReadRasterHeader(Reader &info)
		{
			DsfRaster raster;
			raster.version = info.U8();
			raster.bytesPerPixel = info.U8();
			raster.flags = info.U16();
			raster.width = info.U32();
			raster.height = info.U32();
			raster.scale = info.F32();
			raster.offset = info.F32();
			return raster;
		}

		/**
		 * @brief One stored raster cell, before the layer's scale and offset.
		 * @param type 0 float, 1 signed, 2 unsigned.
		 */
		double ReadStoredCell(Reader &cells, const uint32_t type, const uint32_t bytes)
		{
			if (type == 0)
				return cells.F32();
			if (bytes == 1)
				return type == 1 ? static_cast<double>(static_cast<int8_t>(cells.U8())) : static_cast<double>(cells.U8());
			if (bytes == 2)
				return type == 1 ? static_cast<double>(static_cast<int16_t>(cells.U16())) : static_cast<double>(cells.U16());
			return type == 1 ? static_cast<double>(cells.S32()) : static_cast<double>(cells.U32());
		}

		/** @brief DEMD: fills a layer's values; false when the header and the data don't fit each other. */
		bool ReadRasterValues(Reader &cells, DsfRaster &raster, LeftOut &leftOut)
		{
			const uint32_t type = raster.flags & 3u;
			const uint32_t bytes = raster.bytesPerPixel;
			const bool sizeOk = (type == 0 && bytes == 4) || ((type == 1 || type == 2) && (bytes == 1 || bytes == 2 || bytes == 4));
			const uint64_t count = static_cast<uint64_t>(raster.width) * raster.height;
			// 0 x 0 is a layer with nothing in it: Global Scenery tiles without people have such a soundscape
			if (!sizeOk || count > (1ull << 26) || cells.GetRemaining() < count * bytes)
				return false;

			raster.values.resize(static_cast<size_t>(count));
			double lowest = 0.0, highest = 0.0;
			for (float &value : raster.values)
			{
				const double stored = ReadStoredCell(cells, type, bytes);
				value = static_cast<float>(stored * raster.scale + raster.offset);
				lowest = std::min(lowest, stored);
				highest = std::max(highest, stored);
			}
			if (type != 0 && count != 0)
			{
				// Whole cells come back from the values when a float's rounding stays below half a cell step
				const double scale = raster.scale, offset = raster.offset;
				const double largest = std::max(std::abs(lowest * scale + offset), std::abs(highest * scale + offset));
				if (!(largest * std::numeric_limits<float>::epsilon() < 0.5 * std::abs(scale)))
					leftOut.Add("digits of raster layer '" + raster.name + "' a float can't hold");
			}
			return true;
		}

		/**
		 * @brief The raster layers: a DEMI (header) and DEMD (data) atom per layer, in the order DEMN names them.
		 */
		class RasterLayers
		{
		public:
			RasterLayers(const DsfReadOptions &options, DsfFile &out, LeftOut &leftOut) : m_Options(options), m_Out(out), m_LeftOut(leftOut) {}

			/** @brief Reads the layers of one DEMS atom; false, with the reason, for a corrupt one. */
			bool Read(Reader dems, std::string *error)
			{
				Atom inner;
				DsfRaster raster;
				bool haveInfo = false;
				while (NextAtom(dems, inner))
				{
					if (inner.id == ATOM_DEMI)
					{
						if (haveInfo)
							m_LeftOut.Add("raster headers without their data");
						raster = ReadRasterHeader(inner.content);
						haveInfo = !inner.content.Overrun();
						if (!haveInfo)
							m_LeftOut.Add("raster headers cut short");
					}
					else if (inner.id != ATOM_DEMD)
						NoteUnknownAtom(m_LeftOut, inner.id);
					else if (!haveInfo)
						m_LeftOut.Add("raster data without its header");
					else
					{
						haveInfo = false;
						if (!AddLayer(std::move(raster), inner.content, error))
							return false;
					}
				}
				NoteRest(m_LeftOut, dems);
				if (haveInfo)
					m_LeftOut.Add("raster headers without their data");
				return true;
			}

			/** @brief Once every DEMS atom is read: notes names and data that don't pair up. */
			void Finish()
			{
				if (m_Options.rasters && m_Count != m_Out.rasterDefinitions.size())
					m_LeftOut.Add("raster layers without a name or without data");
			}

		private:
			/** @brief Names the next layer and, when the options want it, reads and keeps it. */
			bool AddLayer(DsfRaster &&raster, Reader &data, std::string *error)
			{
				raster.name = m_Count < m_Out.rasterDefinitions.size() ? m_Out.rasterDefinitions[m_Count] : "raster" + std::to_string(m_Count);
				++m_Count;
				if (!m_Options.rasterNames.empty() && std::ranges::find(m_Options.rasterNames, raster.name) == m_Options.rasterNames.end())
				{
					m_LeftOut.Add("raster layer '" + raster.name + "'");
					return true;
				}
				if (!ReadRasterValues(data, raster, m_LeftOut))
					return Fail(error, "Corrupt DSF raster '" + raster.name + "'");
				m_Out.rasters.push_back(std::move(raster));
				return true;
			}

			const DsfReadOptions &m_Options;
			DsfFile &m_Out;
			LeftOut &m_LeftOut;
			uint32_t m_Count = 0;		// Layers with a header and data so far
		};

		// ------------------------------------------------------- Point pools

		/** @brief The tile's bounds (DsfFile::west ... north) from its properties. */
		void ReadBounds(DsfFile &out)
		{
			for (const auto &[key, value] : out.properties)
			{
				if (key == "sim/west") out.west = ToNumber(value);
				else if (key == "sim/south") out.south = ToNumber(value);
				else if (key == "sim/east") out.east = ToNumber(value);
				else if (key == "sim/north") out.north = ToNumber(value);
			}
		}

		/** @brief True when a box (degrees) reaches into the area (or there is none). */
		bool BoxInArea(const DsfReadOptions &options, const double west, const double south, const double east, const double north)
		{
			return !options.HasArea() || !(east < options.areaWest || west > options.areaEast || north < options.areaSouth || south > options.areaNorth);
		}

		/** @brief The box around the points added to it; west > east while there are none. */
		struct PointBox
		{
			double west = 1e9;
			double east = -1e9;
			double south = 1e9;
			double north = -1e9;

			void Add(const double longitude, const double latitude)
			{
				west = std::min(west, longitude);
				east = std::max(east, longitude);
				south = std::min(south, latitude);
				north = std::max(north, latitude);
			}
		};

		/**
		 * @brief The pools of one width, decoded when a command first uses one: a read limited to an area never decodes the
		 * pools of the rest of the tile.
		 * @tparam T The type of a raw value: uint16_t or uint32_t.
		 */
		template<typename T>
		class PoolSet
		{
		public:
			explicit PoolSet(const PoolAtoms &atoms) : m_Atoms(atoms), m_Pools(atoms.pools.size()), m_States(atoms.pools.size(), State::Unread) {}

			[[nodiscard]] size_t GetCount() const { return m_Pools.size(); }
			[[nodiscard]] const std::vector<PoolScaling> &GetScales() const { return m_Atoms.scales; }

			/** @brief A pool, or nullptr when there is none or it is corrupt; the first corrupt one is named in error. */
			const Pool *Get(const uint32_t index, std::string &error)
			{
				if (index >= m_Pools.size())
					return nullptr;
				if (m_States[index] == State::Unread)
				{
					const bool read = ReadPool<T>(m_Atoms.pools[index], m_Atoms.scales[index], m_Pools[index], REDUCE);
					m_States[index] = read ? State::Read : State::Corrupt;
					if (!read && error.empty())
						error = "Corrupt " + std::to_string(sizeof(T) * 8) + "-bit point pool " + std::to_string(index);
				}
				return m_States[index] == State::Read ? &m_Pools[index] : nullptr;
			}

		private:
			enum class State : uint8_t { Unread, Read, Corrupt };
			static constexpr double REDUCE = sizeof(T) == 2 ? REDUCE16 : REDUCE32;

			const PoolAtoms &m_Atoms;
			std::vector<Pool> m_Pools;
			std::vector<State> m_States;
		};

		/**
		 * @brief The tile's point pools as the commands see them: 32-bit ones for road chains, 16-bit ones for the rest.
		 * Also notes their scales for DsfFile::poolScales.
		 */
		class PointPools
		{
		public:
			PointPools(const DsfAtoms &atoms, const DsfReadOptions &options, DsfFile &out)
				: m_Options(options), m_Out(out), m_Narrow(atoms.narrow), m_Wide(atoms.wide),
				  m_NotedNarrow(atoms.narrow.pools.size(), 0), m_NotedWide(atoms.wide.pools.size(), 0)
			{
			}

			/** @brief True when either width has a pool of this number. */
			[[nodiscard]] bool Has(const uint32_t index) const { return index < m_Narrow.GetCount() || index < m_Wide.GetCount(); }

			/** @brief Why the first corrupt pool couldn't be read; empty while there is none. */
			[[nodiscard]] const std::string &GetError() const { return m_Error; }

			const Pool *Get(const DsfPoolScale::Content content, const uint32_t index)
			{
				return IsWide(content) ? m_Wide.Get(index, m_Error) : m_Narrow.Get(index, m_Error);
			}

			/** @brief True when a pool's box (from its scaling) lies wholly outside the area. */
			[[nodiscard]] bool IsOutsideArea(const DsfPoolScale::Content content, const uint32_t index) const
			{
				const std::vector<PoolScaling> &scales = GetScales(content);
				if (!m_Options.HasArea() || index >= scales.size())
					return false;
				const PoolScaling &scaling = scales[index];
				if (scaling.size() < 2 || scaling[0].first == 0.0f || scaling[1].first == 0.0f)
					return false;
				const double west = scaling[0].second, east = west + scaling[0].first;
				const double south = scaling[1].second, north = south + scaling[1].first;
				return !BoxInArea(m_Options, west, south, east, north);
			}

			/** @brief Adds a pool's scales to DsfFile::poolScales: once per pool and kind of content, each different one once. */
			void NoteScale(const DsfPoolScale::Content content, const uint32_t index, const uint8_t planes)
			{
				uint8_t &noted = (IsWide(content) ? m_NotedWide : m_NotedNarrow)[index];
				const uint8_t bit = static_cast<uint8_t>(1u << static_cast<uint8_t>(content));
				if (noted & bit)
					return;
				noted |= bit;
				DsfPoolScale scale;
				scale.content = content;
				const PoolScaling &source = GetScales(content)[index];
				for (size_t plane = 0; plane < planes; ++plane)
					scale.planes.push_back(plane < source.size() ? DsfPlaneScale{ source[plane].first, source[plane].second } : DsfPlaneScale{});
				if (planes == 0)
					return;
				std::string key(1, static_cast<char>(content));
				for (const DsfPlaneScale &plane : scale.planes)
				{
					key.append(reinterpret_cast<const char *>(&plane.scale), sizeof(plane.scale));
					key.append(reinterpret_cast<const char *>(&plane.offset), sizeof(plane.offset));
				}
				if (m_Seen.insert(std::move(key)).second)
					m_Out.poolScales.push_back(std::move(scale));
			}

		private:
			static bool IsWide(const DsfPoolScale::Content content) { return content == DsfPoolScale::Content::Road; }

			[[nodiscard]] const std::vector<PoolScaling> &GetScales(const DsfPoolScale::Content content) const
			{
				return IsWide(content) ? m_Wide.GetScales() : m_Narrow.GetScales();
			}

			const DsfReadOptions &m_Options;
			DsfFile &m_Out;
			PoolSet<uint16_t> m_Narrow;
			PoolSet<uint32_t> m_Wide;
			std::vector<uint8_t> m_NotedNarrow, m_NotedWide;	// Per pool, a bit for each kind of content noted
			std::unordered_set<std::string> m_Seen;				// Their content and the bytes of their numbers
			std::string m_Error;
		};

		/** @brief What the commands select for the ones after them. */
		struct CommandState
		{
			uint32_t pool = 0;
			uint32_t definition = 0;
			uint32_t junctionOffset = 0;
			uint8_t roadSubtype = 0;
			DsfObjectPlacement::Mode objectMode = DsfObjectPlacement::Mode::Msl;
			int32_t filter = -1;
		};

		// ------------------------------------------------------- Objects, roads and polygons

		/**
		 * @brief The overlay commands: objects, road chains and polygons. None are kept from an overlay tile when only the
		 * base mesh's are wanted, none from pools outside the area.
		 */
		class OverlayCommands
		{
		public:
			OverlayCommands(const DsfReadOptions &options, const CommandState &state, PointPools &pools, DsfFile &out, LeftOut &leftOut)
				: m_Options(options), m_State(state), m_Pools(pools), m_Out(out), m_LeftOut(leftOut),
				  m_Wanted(options.overlays && !(options.overlaysOnlyInBaseMesh && out.IsOverlay()))
			{
			}

			/** @brief Reads the arguments of an OBJECT, NETWORK_CHAIN or POLYGON command and keeps what it places. */
			void Read(const uint8_t command, Reader &commands)
			{
				switch (command)
				{
					case CMD_OBJECT: ReadObject(commands); break;
					case CMD_OBJECT_RANGE: ReadObjectRange(commands); break;
					case CMD_NETWORK_CHAIN:
					case CMD_NETWORK_CHAIN32: ReadChain(command, commands); break;
					case CMD_NETWORK_CHAIN_RANGE: ReadChainRange(commands); break;
					case CMD_POLYGON: ReadPolygon(commands); break;
					case CMD_POLYGON_RANGE: ReadPolygonRange(commands); break;
					case CMD_NESTED_POLYGON: ReadNestedPolygon(commands); break;
					case CMD_NESTED_POLYGON_RANGE: ReadNestedPolygonRange(commands); break;
					default: break;
				}
			}

			/** @brief After the last command. */
			void Finish()
			{
				if (!m_Wanted)
					m_Out.polygons.clear();	// Commands walked for their length only
				m_LeftOut.Add("objects, polygons and roads", m_Passed);
			}

		private:
			/** @brief The selected pool, or nullptr when what a command places from it isn't kept. */
			const Pool *UsePool(const DsfPoolScale::Content content)
			{
				if (!m_Wanted)
				{
					++m_Passed;
					return nullptr;
				}
				if (m_Pools.IsOutsideArea(content, m_State.pool))
					return nullptr;
				const Pool *used = m_Pools.Get(content, m_State.pool);
				if (used)
					m_Pools.NoteScale(content, m_State.pool, used->planes);
				else
					m_LeftOut.Add("objects, polygons and roads whose pool the file doesn't have");
				return used;
			}

			void AddObject(const Pool &pool, const uint32_t index)
			{
				if (index >= pool.count)
				{
					m_LeftOut.Add("objects whose point the file doesn't have");
					return;
				}
				if (pool.planes > 4)
					m_LeftOut.Add("object planes past the 4th");
				const DsfPoint point = PointOf(pool, index);
				if (!BoxInArea(m_Options, point.v[0], point.v[1], point.v[0], point.v[1]))
					return;
				DsfObjectPlacement placement;
				placement.definition = m_State.definition;
				placement.longitude = point.v[0];
				placement.latitude = point.v[1];
				placement.heading = pool.planes > 2 ? point.v[2] : 0.0;
				if (pool.planes >= 4)
				{
					placement.elevation = point.v[3];
					placement.mode = m_State.objectMode;
				}
				else
					placement.mode = DsfObjectPlacement::Mode::Draped;
				placement.filter = m_State.filter;
				m_Out.objects.push_back(placement);
			}

			void ReadObject(Reader &commands)
			{
				const uint32_t index = commands.U16();
				if (const Pool *pool = UsePool(DsfPoolScale::Content::Overlay))
					AddObject(*pool, index);
			}

			void ReadObjectRange(Reader &commands)
			{
				const uint32_t first = commands.U16();
				const uint32_t last = commands.U16();
				if (const Pool *pool = UsePool(DsfPoolScale::Content::Overlay))
				{
					for (uint32_t index = first; index < last; ++index)
						AddObject(*pool, index);
				}
			}

			/** @brief NETWORK_CHAIN (16-bit indices from the junction offset) and NETWORK_CHAIN32. */
			void ReadChain(const uint8_t command, Reader &commands)
			{
				const uint32_t count = commands.U8();
				std::vector<uint32_t> indices;
				indices.reserve(count);
				for (uint32_t i = 0; i < count; ++i)
					indices.push_back(command == CMD_NETWORK_CHAIN ? m_State.junctionOffset + commands.U16() : commands.U32());
				if (const Pool *pool = UsePool(DsfPoolScale::Content::Road))
					AddChain(*pool, indices);
			}

			void ReadChainRange(Reader &commands)
			{
				// 64 bits: a damaged junction offset may carry the range past 2^32
				const uint64_t first = static_cast<uint64_t>(m_State.junctionOffset) + commands.U16();
				const uint64_t last = static_cast<uint64_t>(m_State.junctionOffset) + commands.U16();
				const Pool *pool = UsePool(DsfPoolScale::Content::Road);
				if (!pool)
					return;
				const uint64_t end = std::min<uint64_t>(last, pool->count);
				std::vector<uint32_t> indices;
				for (uint64_t index = first; index < end; ++index)
					indices.push_back(static_cast<uint32_t>(index));
				if (last > std::max(first, end))
					m_LeftOut.Add("road points the file doesn't have", last - std::max(first, end));
				AddChain(*pool, indices);
			}

			/**
			 * @brief A network chain: junctions (id plane non-zero) split it into segments; shape points between them are
			 * vertices, or bezier control points (4 planes: the level plane 1; 7 planes: the point's own control lon / lat).
			 */
			void AddChain(const Pool &pool, const std::vector<uint32_t> &indices)
			{
				std::optional<DsfRoadSegment> segment;
				if (pool.planes != 4 && !indices.empty())
					m_LeftOut.Add("road chains with other than 4 planes a point, as the file has them");
				for (size_t i = 0; i < indices.size(); ++i)
				{
					if (indices[i] >= pool.count)
					{
						m_LeftOut.Add("road points the file doesn't have");
						continue;
					}
					const DsfPoint point = PointOf(pool, indices[i]);
					const uint32_t junction = point.planes >= 4 ? static_cast<uint32_t>(std::max(0.0, std::round(point.v[3]))) : 0u;
					const int level = point.planes >= 3 ? static_cast<int>(std::lround(point.v[2])) : 0;
					if (point.planes >= 3 && (junction != 0 ? point.v[2] != static_cast<double>(level) || level < 0 : point.v[2] != 0.0 && point.v[2] != 1.0))
						m_LeftOut.Add("road levels that aren't whole numbers from 0");
					if (junction != 0)
						AddJunction(segment, point, junction, level, i + 1 < indices.size());
					else if (segment)
						AddShapePoint(*segment, point);
					else
						m_LeftOut.Add("road points outside two junctions");	// Shape points before the first one: not part of a segment
				}
				if (segment)
					m_LeftOut.Add("road points outside two junctions", segment->points.size());	// The chain ends without a junction
			}

			/** @brief A junction ends the open segment and, unless it is the chain's last point, starts the next one. */
			void AddJunction(std::optional<DsfRoadSegment> &segment, const DsfPoint &point, const uint32_t junction, const int level, const bool more)
			{
				const DsfRoadPoint vertex{ point.v[0], point.v[1], false };
				if (segment)
				{
					segment->points.push_back(vertex);
					segment->endJunction = junction;
					segment->endLevel = level;
					AddSegment(std::move(*segment));
					segment.reset();
				}
				if (!more)
					return;
				segment.emplace();
				segment->definition = m_State.definition;
				segment->subtype = m_State.roadSubtype;
				segment->startJunction = junction;
				segment->startLevel = level;
				segment->filter = m_State.filter;
				segment->points.push_back(vertex);
			}

			static void AddShapePoint(DsfRoadSegment &segment, const DsfPoint &point)
			{
				if (point.planes >= 7)
				{
					segment.points.push_back({ point.v[0], point.v[1], false });
					if (point.v[4] != point.v[0] || point.v[5] != point.v[1])
						segment.points.push_back({ point.v[4], point.v[5], true });
				}
				else
					segment.points.push_back({ point.v[0], point.v[1], point.planes >= 3 && point.v[2] >= 0.5 });
			}

			void AddSegment(DsfRoadSegment &&segment)
			{
				if (m_Options.HasArea())
				{
					PointBox box;
					for (const DsfRoadPoint &point : segment.points)
						box.Add(point.longitude, point.latitude);
					if (!BoxInArea(m_Options, box.west, box.south, box.east, box.north))
						return;
				}
				m_Out.roads.push_back(std::move(segment));
			}

			void BeginPolygon(const uint16_t parameter, const Pool *pool)
			{
				const uint8_t planes = pool ? pool->planes : 2;
				if (planes > DsfPoint().v.size())
					m_LeftOut.Add("polygon planes past the 8th");
				DsfPolygonPlacement polygon;
				polygon.definition = m_State.definition;
				polygon.parameter = parameter;
				polygon.planes = static_cast<uint8_t>(std::min<size_t>(planes, DsfPoint().v.size()));	// As PointOf keeps them
				polygon.filter = m_State.filter;
				m_Out.polygons.push_back(std::move(polygon));
			}

			/** @brief With an area: the polygon just read goes unless its box reaches into it (it is kept whole when it does). */
			void EndPolygon()
			{
				if (!m_Wanted || !m_Options.HasArea() || m_Out.polygons.empty())
					return;
				PointBox box;
				for (const std::vector<DsfPoint> &winding : m_Out.polygons.back().windings)
				{
					for (const DsfPoint &point : winding)
						box.Add(point.v[0], point.v[1]);
				}
				if (box.west > box.east || !BoxInArea(m_Options, box.west, box.south, box.east, box.north))
					m_Out.polygons.pop_back();
			}

			void AddCorner(std::vector<DsfPoint> &winding, const Pool &pool, const uint32_t index)
			{
				if (index >= pool.count)
					m_LeftOut.Add("polygon points the file doesn't have");
				winding.push_back(PointOf(pool, index));
			}

			/** @brief Adds the winding of the next count point indices to the polygon (empty without a pool). */
			void ReadWinding(Reader &commands, const Pool *pool, const uint32_t count)
			{
				std::vector<DsfPoint> winding;
				for (uint32_t i = 0; i < count; ++i)
				{
					const uint32_t index = commands.U16();
					if (pool)
						AddCorner(winding, *pool, index);
				}
				m_Out.polygons.back().windings.push_back(std::move(winding));
			}

			/** @brief Adds the winding of the points first up to last to the polygon (empty without a pool). */
			void AddRangeWinding(const Pool *pool, const uint32_t first, const uint32_t last)
			{
				std::vector<DsfPoint> winding;
				if (pool)
				{
					for (uint32_t index = first; index < last; ++index)
						AddCorner(winding, *pool, index);
				}
				m_Out.polygons.back().windings.push_back(std::move(winding));
			}

			void ReadPolygon(Reader &commands)
			{
				const uint16_t parameter = commands.U16();
				const uint32_t count = commands.U8();
				const Pool *pool = UsePool(DsfPoolScale::Content::Overlay);
				BeginPolygon(parameter, pool);
				ReadWinding(commands, pool, count);
				EndPolygon();
			}

			void ReadPolygonRange(Reader &commands)
			{
				const uint16_t parameter = commands.U16();
				const uint32_t first = commands.U16();
				const uint32_t last = commands.U16();
				const Pool *pool = UsePool(DsfPoolScale::Content::Overlay);
				BeginPolygon(parameter, pool);
				AddRangeWinding(pool, first, last);
				EndPolygon();
			}

			void ReadNestedPolygon(Reader &commands)
			{
				const uint16_t parameter = commands.U16();
				const uint32_t windings = commands.U8();
				const Pool *pool = UsePool(DsfPoolScale::Content::Overlay);
				BeginPolygon(parameter, pool);
				for (uint32_t w = 0; w < windings; ++w)
				{
					const uint32_t count = commands.U8();
					ReadWinding(commands, pool, count);
				}
				EndPolygon();
			}

			void ReadNestedPolygonRange(Reader &commands)
			{
				const uint16_t parameter = commands.U16();
				const uint32_t windings = commands.U8();
				uint32_t first = commands.U16();
				const Pool *pool = UsePool(DsfPoolScale::Content::Overlay);
				BeginPolygon(parameter, pool);
				for (uint32_t w = 0; w < windings; ++w)
				{
					const uint32_t last = commands.U16();
					AddRangeWinding(pool, first, last);
					first = last;
				}
				EndPolygon();
			}

			const DsfReadOptions &m_Options;
			const CommandState &m_State;
			PointPools &m_Pools;
			DsfFile &m_Out;
			LeftOut &m_LeftOut;
			const bool m_Wanted;
			uint64_t m_Passed = 0;		// Commands passed over because overlays aren't wanted
		};

		// ------------------------------------------------------- Terrain

		/**
		 * @brief The terrain commands. A patch takes the current definition (and flags / LOD, which carry over to the next
		 * patch); its triangles follow.
		 */
		class TerrainCommands
		{
		public:
			TerrainCommands(const DsfReadOptions &options, const CommandState &state, PointPools &pools, DsfFile &out, LeftOut &leftOut)
				: m_Options(options), m_State(state), m_Pools(pools), m_Out(out), m_LeftOut(leftOut)
			{
			}

			/** @brief Reads the arguments of a TERRAIN_PATCH command and starts the patch. */
			void ReadPatch(const uint8_t command, Reader &commands)
			{
				if (command != CMD_TERRAIN_PATCH)
					m_Flags = commands.U8();
				if (command == CMD_TERRAIN_PATCH_FLAGS_LOD)
				{
					m_LodStart = commands.F32();
					m_LodEnd = commands.F32();
				}
				BeginPatch();
			}

			/** @brief Reads the point references of a triangle, strip or fan command and adds its triangles. */
			void ReadTriangles(const uint8_t command, Reader &commands)
			{
				// Ids in threes: a list, a strip and a fan, each as indices, as pool and index pairs, and as a range
				const int mode = command < CMD_TRIANGLE_STRIP ? 0 : (command < CMD_TRIANGLE_FAN ? 1 : 2);
				const int form = (command - CMD_TRIANGLE) % 3;
				m_Refs.clear();
				if (form == 2)
				{
					const uint32_t first = commands.U16();
					const uint32_t last = commands.U16();
					for (uint32_t index = first; index < last; ++index)
						m_Refs.emplace_back(m_State.pool, index);
				}
				else
				{
					const uint32_t count = commands.U8();
					for (uint32_t i = 0; i < count; ++i)
					{
						const uint32_t pool = form == 1 ? commands.U16() : m_State.pool;
						m_Refs.emplace_back(pool, commands.U16());
					}
				}
				AddTriangles(mode);
			}

			/** @brief Removes the last patch when nothing of it was kept. */
			void DropEmptyPatch()
			{
				if (!m_Out.terrainPatches.empty() && m_Out.terrainPatches.back().indices.empty())
					m_Out.terrainPatches.pop_back();
			}

		private:
			using PointRef = std::pair<uint32_t, uint32_t>;		// Pool, index
			using Corners = std::array<PointRef, 3>;
			using CornerPools = std::array<const Pool *, 3>;

			void BeginPatch()
			{
				++m_Out.terrainPatchCount;
				m_Open = true;
				if (!m_Options.terrain)
					return;
				DropEmptyPatch();	// Nothing of the last one in the area
				m_PatchPoints.clear();
				DsfTerrainPatch &patch = m_Out.terrainPatches.emplace_back();
				patch.definition = m_State.definition;
				patch.flags = m_Flags;
				patch.lodStart = m_LodStart;
				patch.lodEnd = m_LodEnd;
			}

			/** @brief Adds triangles to the open patch: the references as a list (0), a strip (1) or a fan (2). */
			void AddTriangles(const int mode)
			{
				const size_t count = m_Refs.size();
				const size_t triangles = mode == 0 ? count / 3 : (count >= 3 ? count - 2 : 0);
				m_Out.terrainTriangleCount += static_cast<uint32_t>(triangles);
				if (!m_Options.terrain)
					return;
				if (mode == 0 ? count % 3 != 0 : count == 1 || count == 2)
					m_LeftOut.Add("terrain corners without a triangle");
				if (triangles != 0 && !m_Open)
					m_LeftOut.Add("terrain triangles before the first patch", triangles);
				if (!m_Open || m_Out.terrainPatches.empty() || triangles == 0)
					return;
				DsfTerrainPatch &patch = m_Out.terrainPatches.back();
				for (size_t t = 0; t < triangles; ++t)
					AddTriangle(patch, GetCorners(mode, t));
			}

			[[nodiscard]] Corners GetCorners(const int mode, const size_t t) const
			{
				if (mode == 0)
					return { m_Refs[t * 3], m_Refs[t * 3 + 1], m_Refs[t * 3 + 2] };
				if (mode == 1)
					return { m_Refs[(t & 1) ? t + 1 : t], m_Refs[(t & 1) ? t : t + 1], m_Refs[t + 2] };
				return { m_Refs[0], m_Refs[t + 1], m_Refs[t + 2] };
			}

			/** @brief Points first: a triangle needs all three, and its box must reach into the area. */
			void AddTriangle(DsfTerrainPatch &patch, const Corners &corners)
			{
				CornerPools pools{};
				if (!FindPools(corners, pools))
				{
					if (!m_Options.HasArea())
						m_LeftOut.Add("terrain triangles with a corner the file doesn't have");
					return;
				}
				if (m_Options.HasArea() && !IsInArea(corners, pools))
					return;
				for (size_t c = 0; c < corners.size(); ++c)
					AddPoint(patch, corners[c], *pools[c]);
			}

			/** @brief The pool of each corner; false when one has no point to use. */
			bool FindPools(const Corners &corners, CornerPools &pools)
			{
				const auto outside = [this](const PointRef &ref) { return m_Pools.IsOutsideArea(DsfPoolScale::Content::Terrain, ref.first); };
				for (size_t c = 0; c < corners.size(); ++c)
				{
					const auto [poolIndex, pointIndex] = corners[c];
					// A point in a pool outside the area: the triangle can still reach into it only when another of its
					// points doesn't (cross-pool triangles along pool edges); keep it simple and test its box
					if (outside(corners[c]) && std::ranges::all_of(corners, outside))
						return false;
					pools[c] = m_Pools.Get(DsfPoolScale::Content::Terrain, poolIndex);
					if (!pools[c] || pointIndex >= pools[c]->count || pools[c]->planes < 2)		// (a place, at least)
						return false;
				}
				return true;
			}

			[[nodiscard]] bool IsInArea(const Corners &corners, const CornerPools &pools) const
			{
				PointBox box;
				for (size_t c = 0; c < corners.size(); ++c)
				{
					const double *point = pools[c]->values.data() + static_cast<size_t>(corners[c].second) * pools[c]->planes;
					box.Add(point[0], point[1]);
				}
				return BoxInArea(m_Options, box.west, box.south, box.east, box.north);
			}

			/** @brief Adds a corner to the patch, taking its point over the first time it is used. */
			void AddPoint(DsfTerrainPatch &patch, const PointRef &ref, const Pool &source)
			{
				const auto [poolIndex, pointIndex] = ref;
				const uint64_t key = (static_cast<uint64_t>(poolIndex) << 32) | pointIndex;
				const auto [it, added] = m_PatchPoints.try_emplace(key, 0u);
				if (added)
				{
					m_Pools.NoteScale(DsfPoolScale::Content::Terrain, poolIndex, source.planes);
					if (patch.planes == 0)
						patch.planes = source.planes;
					else if (patch.planes != source.planes)
						m_LeftOut.Add("terrain corners with other planes than the rest of their patch");
					it->second = patch.GetPointCount();
					const double *point = source.values.data() + static_cast<size_t>(pointIndex) * source.planes;
					for (uint8_t plane = 0; plane < patch.planes; ++plane)
						patch.points.push_back(plane < source.planes ? point[plane] : 0.0);
				}
				patch.indices.push_back(it->second);
			}

			const DsfReadOptions &m_Options;
			const CommandState &m_State;
			PointPools &m_Pools;
			DsfFile &m_Out;
			LeftOut &m_LeftOut;
			uint8_t m_Flags = DsfTerrainPatch::Physical;
			float m_LodStart = 0.0f, m_LodEnd = -1.0f;
			bool m_Open = false;
			std::unordered_map<uint64_t, uint32_t> m_PatchPoints;	// Where each pool point the open patch uses landed in it
			std::vector<PointRef> m_Refs;							// Of the triangle command being read
		};

		// ------------------------------------------------------- Command stream

		/** @brief Runs the CMDS atom. */
		class CommandStream
		{
		public:
			CommandStream(const DsfAtoms &atoms, const DsfReadOptions &options, DsfFile &out, LeftOut &leftOut)
				: m_Options(options), m_Out(out), m_LeftOut(leftOut), m_Commands(atoms.commands), m_Pools(atoms, options, out),
				  m_Overlays(options, m_State, m_Pools, out, leftOut), m_Terrain(options, m_State, m_Pools, out, leftOut)
			{
			}

			/** @brief Reads every command; false, with the reason, when the stream or a pool it uses is damaged. */
			bool Run(std::string *error)
			{
				while (!m_Commands.Done() && !m_Commands.Overrun())
				{
					if (!ReadCommand(m_Commands.U8(), error))
						return false;
					if (!m_Pools.GetError().empty())
						return Fail(error, m_Pools.GetError());
				}
				if (m_Commands.Overrun())
					return Fail(error, "The DSF command stream ends in the middle of a command");
				Finish();
				return true;
			}

		private:
			/** @brief One command. The ids come in blocks by what they are about. */
			bool ReadCommand(const uint8_t command, std::string *error)
			{
				if (command == CMD_RESERVED)
					return Fail(error, "Reserved DSF command at byte " + std::to_string(m_Commands.GetPosition()));
				if (command == CMD_POOL_SELECT)
					return SelectPool(error);

				if (command <= CMD_SET_ROAD_SUBTYPE8)
					ReadSelection(command);
				else if (command <= CMD_NESTED_POLYGON_RANGE)
					m_Overlays.Read(command, m_Commands);
				else if (command <= CMD_TERRAIN_PATCH_FLAGS_LOD)
					m_Terrain.ReadPatch(command, m_Commands);
				else if (command >= CMD_TRIANGLE && command <= CMD_TRIANGLE_FAN_RANGE)
					m_Terrain.ReadTriangles(command, m_Commands);
				else if (command >= CMD_COMMENT8 && command <= CMD_COMMENT32)
					ReadComment(command);
				else
					return Fail(error, "Unknown DSF command " + std::to_string(command) + " at byte " + std::to_string(m_Commands.GetPosition()));
				return true;
			}

			bool SelectPool(std::string *error)
			{
				m_State.pool = m_Commands.U16();
				if (!m_Pools.Has(m_State.pool))
					return Fail(error, "DSF pool " + std::to_string(m_State.pool) + " out of range");
				return true;
			}

			/** @brief The commands that only set what later ones use. */
			void ReadSelection(const uint8_t command)
			{
				switch (command)
				{
					case CMD_JUNCTION_OFFSET_SELECT: m_State.junctionOffset = m_Commands.U32(); break;
					case CMD_SET_DEFINITION8: m_State.definition = m_Commands.U8(); break;
					case CMD_SET_DEFINITION16: m_State.definition = m_Commands.U16(); break;
					case CMD_SET_DEFINITION32: m_State.definition = m_Commands.U32(); break;
					case CMD_SET_ROAD_SUBTYPE8: m_State.roadSubtype = m_Commands.U8(); break;
					default: break;
				}
			}

			/** @brief A comment: the airport filter and the AGL switch are kept, anything else is counted. */
			void ReadComment(const uint8_t command)
			{
				uint32_t remaining = command == CMD_COMMENT8 ? m_Commands.U8() : (command == CMD_COMMENT16 ? m_Commands.U16() : m_Commands.U32());
				bool known = false;
				if (remaining >= 2)
				{
					const uint16_t type = m_Commands.U16();
					remaining -= 2;
					if ((type == COMMENT_FILTER || type == COMMENT_AGL) && remaining == 4)
					{
						const int32_t value = m_Commands.S32();
						remaining -= 4;
						known = true;
						if (type == COMMENT_AGL)
							m_State.objectMode = value ? DsfObjectPlacement::Mode::Agl : DsfObjectPlacement::Mode::Msl;
						else
							m_State.filter = value;
					}
				}
				m_Commands.Skip(remaining);
				if (!known)
					m_LeftOut.Add("comments the editor doesn't know");
			}

			/** @brief After the last command: tidies up and notes what the options left out. */
			void Finish()
			{
				m_Terrain.DropEmptyPatch();
				m_Overlays.Finish();
				if (!m_Options.terrain)
					m_LeftOut.Add("terrain patches", m_Out.terrainPatchCount);
				if (m_Options.HasArea())
					m_LeftOut.Add("everything outside the area read");
			}

			const DsfReadOptions &m_Options;
			DsfFile &m_Out;
			LeftOut &m_LeftOut;
			Reader m_Commands;
			CommandState m_State;
			PointPools m_Pools;
			OverlayCommands m_Overlays;
			TerrainCommands m_Terrain;
		};

		/** @brief Decodes the atoms of an unpacked DSF, between its header and its footer. */
		bool DecodeDsf(const Reader reader, DsfFile &out, const DsfReadOptions &options, std::string *error)
		{
			LeftOut leftOut;
			const DsfAtoms atoms = ReadAtoms(reader, options.rasters, out, leftOut);
			if (atoms.haveRasters && !options.rasters)
				leftOut.Add("raster layers", std::max<size_t>(out.rasterDefinitions.size(), 1));

			RasterLayers rasters(options, out, leftOut);
			for (const Reader &dems : atoms.dems)
			{
				if (!rasters.Read(dems, error))
					return false;
			}
			rasters.Finish();
			ReadBounds(out);

			if (!atoms.haveCommands)
				return Fail(error, "The DSF has no command atom");
			if (atoms.narrow.scales.size() < atoms.narrow.pools.size() || atoms.wide.scales.size() < atoms.wide.pools.size())
				return Fail(error, "The DSF has pools without scaling atoms");

			CommandStream commands(atoms, options, out, leftOut);
			if (!commands.Run(error))
				return false;
			out.leftOut = leftOut.List();
			return true;
		}
	}

	bool ReadDsf(const uint8_t *data, const size_t size, DsfFile &out, std::string *error)
	{
		return ReadDsf(data, size, out, DsfReadOptions{}, error);
	}

	bool ReadDsf(const uint8_t *data, const size_t size, DsfFile &out, const DsfReadOptions &options, std::string *error)
	{
		out = DsfFile();
		if (Is7zArchive(data, size))
		{
			std::vector<uint8_t> unpacked;
			std::string unpackError;
			if (!Extract7zFirstFile(data, size, unpacked, &unpackError))
				return Fail(error, "The compressed DSF can't be unpacked: " + unpackError);
			return ReadDsf(unpacked.data(), unpacked.size(), out, options, error);
		}
		if (!data || size < 8 + 4 + 16)
			return Fail(error, "Not a DSF file (too small)");
		if (std::memcmp(data, "XPLNEDSF", 8) != 0)
			return Fail(error, "Not a DSF file (bad signature)");

		// Header, atoms, then a 16-byte MD5 footer
		Reader reader(data + 8, size - 8 - 16);
		const uint32_t version = reader.U32();
		if (version != 1)
			return Fail(error, "Unsupported DSF version " + std::to_string(version));
		return DecodeDsf(reader, out, options, error);
	}

	bool LoadDsf(const std::filesystem::path &path, DsfFile &out, std::string *error)
	{
		return LoadDsf(path, out, DsfReadOptions{}, error);
	}

	bool LoadDsf(const std::filesystem::path &path, DsfFile &out, const DsfReadOptions &options, std::string *error)
	{
		std::string bytes;
		std::string readError;
		if (!VFS::ReadFile(path, bytes, &readError))
			return Fail(error, readError);
		if (!ReadDsf(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size(), out, options, &readError))
			return Fail(error, VFS::ToUtf8(path.filename()) + ": " + readError);
		return true;
	}

	bool IsDsfCompressed(const std::filesystem::path &path)
	{
		std::ifstream file(path, std::ios::binary);
		char signature[6] = {};
		if (!file || !file.read(signature, sizeof(signature)))
			return false;
		return std::memcmp(signature, "7z\xBC\xAF\x27\x1C", 6) == 0;
	}

	// -------------------------------------------------------
	// Writing

	namespace
	{
		/* @brief Little-endian byte sink with atoms (id, size including the 8-byte header, payload). */
		class Writer
		{
		public:
			void U8(const uint8_t value) { m_Bytes.push_back(value); }
			void U16(const uint16_t value) { U8(static_cast<uint8_t>(value)); U8(static_cast<uint8_t>(value >> 8)); }
			void U32(const uint32_t value)
			{
				for (int shift = 0; shift < 32; shift += 8)
					U8(static_cast<uint8_t>(value >> shift));
			}
			void S32(const int32_t value) { U32(static_cast<uint32_t>(value)); }
			void F32(const float value)
			{
				uint32_t bits;
				std::memcpy(&bits, &value, sizeof(bits));
				U32(bits);
			}
			void Bytes(const void *data, const size_t size)
			{
				const auto *bytes = static_cast<const uint8_t *>(data);
				m_Bytes.insert(m_Bytes.end(), bytes, bytes + size);
			}
			void String(const std::string_view text)
			{
				Bytes(text.data(), text.size());
				U8(0);
			}

			[[nodiscard]] size_t BeginAtom(const uint32_t id)
			{
				const size_t start = m_Bytes.size();
				U32(id);
				U32(0);
				return start;
			}
			void EndAtom(const size_t start)
			{
				const auto size = static_cast<uint32_t>(m_Bytes.size() - start);
				for (int i = 0; i < 4; ++i)
					m_Bytes[start + 4 + i] = static_cast<uint8_t>(size >> (8 * i));
			}
			void StringTableAtom(const uint32_t id, const std::vector<std::string> &strings)
			{
				const size_t atom = BeginAtom(id);
				for (const std::string &text : strings)
					String(text);
				EndAtom(atom);
			}

			[[nodiscard]] std::vector<uint8_t> &Data() { return m_Bytes; }

		private:
			std::vector<uint8_t> m_Bytes;
		};

		/**
		 * @brief Scale and offset for values from @p minimum to @p maximum, chosen as floats (what the file stores) that
		 * still cover the range, so quantizing against them loses only the 16-bit step. Whole numbers in 0..65535 use
		 * scale 65535 / offset 0: every raw value decodes to itself.
		 */
		DsfPlaneScale ChoosePlaneScale(const double minimum, const double maximum, const bool whole)
		{
			if (whole)
				return { 65535.0f, 0.0f };
			constexpr float infinity = std::numeric_limits<float>::infinity();
			DsfPlaneScale scale;
			scale.offset = static_cast<float>(minimum);
			if (static_cast<double>(scale.offset) > minimum)
				scale.offset = std::nextafter(scale.offset, -infinity);
			scale.scale = static_cast<float>(maximum - static_cast<double>(scale.offset));
			while (static_cast<double>(scale.offset) + static_cast<double>(scale.scale) < maximum)
				scale.scale = std::nextafter(scale.scale, infinity);
			if (!(scale.scale > 0.0f))
				scale.scale = 1.0f;		// A constant plane: raw 0 decodes to the offset
			return scale;
		}

		uint16_t QuantizePlane(const double value, const DsfPlaneScale &scale)
		{
			const double raw = std::round((value - static_cast<double>(scale.offset)) / static_cast<double>(scale.scale) * 65535.0);
			return static_cast<uint16_t>(std::clamp(raw, 0.0, 65535.0));
		}

		/* @brief 32-bit pools: scale 0 stores whole numbers as they are (junction ids, levels, control flags). */
		uint32_t QuantizePlane32(const double value, const DsfPlaneScale &scale)
		{
			if (scale.scale == 0.0f)
				return static_cast<uint32_t>(std::clamp(std::round(value), 0.0, 4294967295.0));
			const double raw = std::round((value - static_cast<double>(scale.offset)) / static_cast<double>(scale.scale) * 4294967295.0);
			return static_cast<uint32_t>(std::clamp(raw, 0.0, 4294967295.0));
		}

		/* @brief A 16-bit point pool being filled: one plane count, one kind of content (objects or polygons). */
		struct PoolBuild
		{
			bool objects = false;
			uint8_t planes = 0;
			std::vector<DsfPoint> points;
			std::array<double, 8> minimum{};	// Per plane
			std::array<double, 8> maximum{};
		};

		/* @brief Assigns content to pools: the open pool of its kind while the pool stays small, else a new one. */
		class PoolPlanner
		{
		public:
			/**
			 * @brief Puts points into a pool.
			 * @param pool Receives the pool's index.
			 * @param first Receives the index of the first point in it.
			 * @return False when the points don't fit any pool (over 65535).
			 */
			bool Place(const bool objects, const uint8_t planes, const std::vector<DsfPoint> &points, uint32_t &pool, uint32_t &first)
			{
				if (points.empty() || points.size() > 65535)
					return false;
				std::array<double, 8> minimum{}, maximum{};
				for (uint8_t plane = 0; plane < planes; ++plane)
				{
					minimum[plane] = maximum[plane] = points[0].v[plane];
					for (const DsfPoint &point : points)
					{
						minimum[plane] = std::min(minimum[plane], point.v[plane]);
						maximum[plane] = std::max(maximum[plane], point.v[plane]);
					}
				}

				// Join the open pool while it stays small: lon / lat within DSF_POOL_SPAN, and no other plane widened
				// past what either side needs (a UV plane never shares a pool with bezier coordinates in that plane)
				const uint32_t key = (objects ? 0x100u : 0u) | planes;
				size_t index = m_Pools.size();
				if (const auto it = m_Open.find(key); it != m_Open.end())
				{
					const PoolBuild &open = m_Pools[it->second];
					bool fits = open.points.size() + points.size() <= 65535;
					for (uint8_t plane = 0; plane < planes && fits; ++plane)
					{
						const double merged = std::max(open.maximum[plane], maximum[plane]) - std::min(open.minimum[plane], minimum[plane]);
						const double allowed = plane < 2 ? DSF_POOL_SPAN :
							std::max({ DSF_POOL_SPAN, open.maximum[plane] - open.minimum[plane], maximum[plane] - minimum[plane] });
						fits = merged <= allowed;
					}
					if (fits)
						index = it->second;
				}
				if (index == m_Pools.size())
				{
					PoolBuild &created = m_Pools.emplace_back();
					created.objects = objects;
					created.planes = planes;
					created.minimum = minimum;
					created.maximum = maximum;
					m_Open[key] = index;
				}

				PoolBuild &target = m_Pools[index];
				for (uint8_t plane = 0; plane < planes; ++plane)
				{
					target.minimum[plane] = std::min(target.minimum[plane], minimum[plane]);
					target.maximum[plane] = std::max(target.maximum[plane], maximum[plane]);
				}
				pool = static_cast<uint32_t>(index);
				first = static_cast<uint32_t>(target.points.size());
				for (DsfPoint point : points)
				{
					point.planes = planes;
					target.points.push_back(point);
				}
				return true;
			}

			[[nodiscard]] const std::vector<PoolBuild> &GetPools() const { return m_Pools; }

		private:
			std::vector<PoolBuild> m_Pools;
			std::map<uint32_t, size_t> m_Open;
		};

		/* @brief How far a number may lie from a raw value and still be stored as that value. */
		enum class Fit : uint8_t
		{
			Exact,			// The very same number, as one read from the DSF is
			LastDigits,		// What a last-digit rounding comes to
			Nearest			// Any number within the scale's range: at most half a step off
		};

		constexpr double SAME_POINT = 1e-3;			// Fit::LastDigits in steps ...
		constexpr double LAST_DIGITS = 1e-8;		// ... and never more than this: 0.04 inch (1 mm) in degrees, where a step can be a whole one
		constexpr double NEAREST = 0.5 + 1e-6;		// Fit::Nearest in steps
		constexpr double HALF_STEP = 5e-7;			// How far below a half step, in steps, a number still counts as one
		constexpr double TERRAIN_BAND = 771.0;		// Meters (2,530 ft) the heights of new terrain corners are scaled to: steps of 771 / 65535 = 1/85 m (0.46 inch)

		/**
		 * @brief The raw pool value for a number.
		 * @param top The largest raw value: 65535, or 4294967295 in a 32-bit pool.
		 * @return False when the scale has no value that fits.
		 */
		bool FindRaw(const double value, const DsfPlaneScale &scale, const double top, const Fit fit, uint32_t &raw)
		{
			const double span = scale.scale, offset = scale.offset;
			// Half steps go up, and so does what lies a last digit below one: patches may hold the same corner in pools of
			// other offsets, a last digit apart, and have to keep meeting there
			const double nearest = std::floor((span != 0.0 ? (value - offset) / span * top : value) + 0.5 + HALF_STEP);
			if (!(nearest >= 0.0 && nearest <= top))
				return false;
			const double step = span != 0.0 ? std::abs(span) / top : 1.0;
			const double off = fit == Fit::Exact ? 0.0 : fit == Fit::LastDigits ? std::min(SAME_POINT * step, LAST_DIGITS) : NEAREST * step;
			if (!(std::abs(DecodeValue(nearest, span, offset, 1.0 / top) - value) <= off))
				return false;
			raw = static_cast<uint32_t>(nearest);
			return true;
		}

		/* @brief Looks up which scales may hold a place, by 1/8 degree squares: a tile has hundreds of scales and a million points. */
		class ScaleIndex
		{
		public:
			/* @brief Adds entry number @p entry, whose pool covers the longitudes and latitudes of these scales. */
			void Add(const DsfPlaneScale &longitude, const DsfPlaneScale &latitude, const uint32_t entry)
			{
				const auto range = [](const DsfPlaneScale &scale, int &first, int &last)
				{
					const double from = scale.offset, to = from + static_cast<double>(scale.scale);
					if (scale.scale == 0.0f || !std::isfinite(from) || !std::isfinite(to) || std::abs(from) > 1000.0 || std::abs(to) > 1000.0)
						return false;
					first = static_cast<int>(std::floor(std::min(from, to) * SQUARES - EDGE));
					last = static_cast<int>(std::floor(std::max(from, to) * SQUARES + EDGE));
					return last - first <= 2 * SQUARES;
				};
				int west = 0, east = 0, south = 0, north = 0;
				if (!range(longitude, west, east) || !range(latitude, south, north))
				{
					m_Anywhere.push_back(entry);
					return;
				}
				for (int y = south; y <= north; ++y)
				{
					for (int x = west; x <= east; ++x)
						m_Squares[Key(x, y)].push_back(entry);
				}
			}

			/* @brief Calls visit(entry) for the entries that may cover a place, in the order added, until it returns true. */
			template<typename Visit>
			bool Find(const double longitude, const double latitude, Visit &&visit) const
			{
				if (!(std::abs(longitude) <= 1000.0 && std::abs(latitude) <= 1000.0))
					return false;
				const auto it = m_Squares.find(Key(static_cast<int>(std::floor(longitude * SQUARES)), static_cast<int>(std::floor(latitude * SQUARES))));
				if (it != m_Squares.end() && std::ranges::any_of(it->second, visit))
					return true;
				return std::ranges::any_of(m_Anywhere, visit);
			}

		private:
			static constexpr int SQUARES = 8;		// Per degree
			static constexpr double EDGE = 1e-6;	// A place on a square's edge finds the scales on both sides

			static uint64_t Key(const int x, const int y) { return (static_cast<uint64_t>(static_cast<uint32_t>(y)) << 32) | static_cast<uint32_t>(x); }

			std::unordered_map<uint64_t, std::vector<uint32_t>> m_Squares;
			std::vector<uint32_t> m_Anywhere;		// Scales wider than two degrees, or unusual ones
		};

		/* @brief A 16-bit point pool on scales known beforehand, holding raw values. */
		struct GridPool
		{
			std::vector<DsfPlaneScale> scales;
			std::vector<uint16_t> raw;			// count * planes, point after point
			uint32_t count = 0;
			std::vector<uint32_t> known;		// Hash table of the points in it (index + 1; 0 free), for terrain corners

			[[nodiscard]] size_t GetPlanes() const { return scales.size(); }
		};

		constexpr uint32_t POOL_POINTS = 65535;	// A range command's end is a 16-bit index too

		/* @brief The 16-bit pools on known scales. Points of one scale share a pool until it is full. */
		class GridPools
		{
		public:
			/* @brief Adds points as they are, one after another. @p first receives the first one's index, the pool's number is returned. */
			uint32_t Append(const std::vector<DsfPlaneScale> &scales, const std::vector<uint16_t> &raw, uint32_t &first)
			{
				const uint32_t points = static_cast<uint32_t>(raw.size() / scales.size());
				std::vector<uint32_t> &pools = PoolsOn('p', scales);
				if (pools.empty() || m_Pools[pools.back()].count + points > POOL_POINTS)
					pools.push_back(Create(scales));
				GridPool &pool = m_Pools[pools.back()];
				first = pool.count;
				pool.raw.insert(pool.raw.end(), raw.begin(), raw.end());
				pool.count += points;
				return pools.back();
			}

			/* @brief Adds a terrain corner, or finds the same one: corners at one place with the same values are one point. */
			uint32_t Share(const std::vector<DsfPlaneScale> &scales, const uint16_t *raw, uint32_t &index)
			{
				std::vector<uint32_t> &pools = PoolsOn('t', scales);
				for (const uint32_t number : pools)
				{
					if (FindOrAdd(m_Pools[number], raw, index))
						return number;
				}
				pools.push_back(Create(scales));
				FindOrAdd(m_Pools[pools.back()], raw, index);
				return pools.back();
			}

			[[nodiscard]] const std::vector<GridPool> &GetPools() const { return m_Pools; }

		private:
			uint32_t Create(const std::vector<DsfPlaneScale> &scales)
			{
				m_Pools.emplace_back().scales = scales;
				return static_cast<uint32_t>(m_Pools.size() - 1);
			}

			std::vector<uint32_t> &PoolsOn(const char kind, const std::vector<DsfPlaneScale> &scales)
			{
				static_assert(sizeof(DsfPlaneScale) == 2 * sizeof(float));
				m_Key.assign(1, kind);
				m_Key.append(reinterpret_cast<const char *>(scales.data()), scales.size() * sizeof(DsfPlaneScale));
				return m_ByScales[m_Key];
			}

			/* @brief False when the pool is full and doesn't have the point. */
			static bool FindOrAdd(GridPool &pool, const uint16_t *raw, uint32_t &index)
			{
				const size_t planes = pool.GetPlanes();
				const auto hash = [planes](const uint16_t *point)
				{
					uint64_t value = 1469598103934665603ull;
					for (size_t plane = 0; plane < planes; ++plane)
						value = (value ^ point[plane]) * 1099511628211ull;
					return static_cast<size_t>(value ^ (value >> 29));
				};
				if ((static_cast<size_t>(pool.count) + 1) * 2 > pool.known.size())
				{
					pool.known.assign(std::max<size_t>(64, pool.known.size() * 2), 0);
					for (uint32_t i = 0; i < pool.count; ++i)
					{
						size_t slot = hash(&pool.raw[i * planes]) & (pool.known.size() - 1);
						while (pool.known[slot] != 0)
							slot = (slot + 1) & (pool.known.size() - 1);
						pool.known[slot] = i + 1;
					}
				}
				size_t slot = hash(raw) & (pool.known.size() - 1);
				for (; pool.known[slot] != 0; slot = (slot + 1) & (pool.known.size() - 1))
				{
					index = pool.known[slot] - 1;
					if (std::equal(raw, raw + planes, &pool.raw[index * planes]))
						return true;
				}
				if (pool.count >= POOL_POINTS)
					return false;
				index = pool.count++;
				pool.known[slot] = index + 1;
				pool.raw.insert(pool.raw.end(), raw, raw + planes);
				return true;
			}

			std::vector<GridPool> m_Pools;
			std::unordered_map<std::string, std::vector<uint32_t>> m_ByScales;	// Pools of each kind and set of scales
			std::string m_Key;
		};

		/* @brief The scales objects and polygons of a DSF that was read lie on. */
		class OverlayScales
		{
		public:
			explicit OverlayScales(const std::vector<DsfPoolScale> &scales)
			{
				for (const DsfPoolScale &scale : scales)
				{
					if (scale.content != DsfPoolScale::Content::Overlay || scale.planes.size() < 2)
						continue;
					m_Index.Add(scale.planes[0], scale.planes[1], static_cast<uint32_t>(m_Scales.size()));
					m_Scales.push_back(&scale.planes);
				}
			}

			/* @brief The scales that hold all the points, with their raw values; nullptr when none do. */
			const std::vector<DsfPlaneScale> *Find(const std::vector<DsfPoint> &points, const uint8_t planes, std::vector<uint16_t> &raw) const
			{
				if (m_Scales.empty() || points.empty() || points.size() > POOL_POINTS)
					return nullptr;
				const std::vector<DsfPlaneScale> *found = nullptr;
				for (const Fit fit : { Fit::Exact, Fit::LastDigits })
				{
					const auto holds = [&](const uint32_t entry)
					{
						const std::vector<DsfPlaneScale> &scales = *m_Scales[entry];
						if (scales.size() != planes)
							return false;
						raw.clear();
						for (const DsfPoint &point : points)
						{
							for (uint8_t plane = 0; plane < planes; ++plane)
							{
								uint32_t value = 0;
								if (!FindRaw(point.v[plane], scales[plane], 65535.0, fit, value))
									return false;
								raw.push_back(static_cast<uint16_t>(value));
							}
						}
						found = &scales;
						return true;
					};
					if (m_Index.Find(points[0].v[0], points[0].v[1], holds))
						return found;
				}
				return nullptr;
			}

			/**
			 * @brief True when points became others by being written: one of these scales holds the others, and none of them lies
			 * further from its own number than that scale rounds. Every item is held to the scale it is on, since the same plane is
			 * a heading in one pool and a longitude in the next.
			 * @param heading Plane 2 is a heading, written as 0 up to 360.
			 */
			[[nodiscard]] bool IsRounded(const std::span<const DsfPoint> from, const std::span<const DsfPoint> to, const uint8_t planes, const bool heading) const
			{
				if (to.empty() || from.size() != to.size())
					return false;
				return m_Index.Find(to[0].v[0], to[0].v[1], [&](const uint32_t entry)
				{
					const std::vector<DsfPlaneScale> &scales = *m_Scales[entry];
					if (scales.size() != planes)
						return false;
					for (size_t i = 0; i < to.size(); ++i)
					{
						for (uint8_t plane = 0; plane < planes; ++plane)
						{
							uint32_t raw = 0;
							if (!FindRaw(to[i].v[plane], scales[plane], 65535.0, Fit::Exact, raw))
								return false;
							const double step = scales[plane].scale != 0.0f ? std::abs(static_cast<double>(scales[plane].scale)) / 65535.0 : 1.0;
							double off = from[i].v[plane] - to[i].v[plane];
							if (heading && plane == 2)
								off = std::remainder(off, 360.0);
							// Steps of one are for whole numbers only (ChoosePlaneScale), which aren't rounded
							if (!(std::abs(off) <= (step == 1.0 ? LAST_DIGITS : NEAREST * step) + 1e-12 * std::max(1.0, std::abs(to[i].v[plane]))))
								return false;
						}
					}
					return true;
				});
			}

		private:
			std::vector<const std::vector<DsfPlaneScale> *> m_Scales;
			ScaleIndex m_Index;
		};

		/**
		 * @brief Finds the pool scales of terrain corners. X-Plane joins triangles where their corners have the very same
		 * longitude, latitude and elevation, so how each is stored depends only on the corner's place and height: every
		 * patch that has the corner stores it alike, whatever its other planes hold.
		 */
		class TerrainScales
		{
		public:
			TerrainScales(const std::vector<DsfPoolScale> &scales, const double west, const double south, const double east, const double north) :
				m_West(west), m_South(south), m_East(east), m_North(north)
			{
				for (const DsfPoolScale &scale : scales)
				{
					if (scale.content != DsfPoolScale::Content::Terrain || scale.planes.size() < 5)
						continue;
					const auto same = [&scale](const Cell &cell) { return Same(cell.longitude, scale.planes[0]) && Same(cell.latitude, scale.planes[1]); };
					auto cell = std::ranges::find_if(m_Cells, same);
					if (cell == m_Cells.end())
					{
						m_Index.Add(scale.planes[0], scale.planes[1], static_cast<uint32_t>(m_Cells.size()));
						cell = m_Cells.insert(m_Cells.end(), Cell{ scale.planes[0], scale.planes[1], {} });
					}
					cell->planes.resize(std::max(cell->planes.size(), scale.planes.size()));
					for (size_t plane = 2; plane < scale.planes.size(); ++plane)
					{
						std::vector<DsfPlaneScale> &known = cell->planes[plane];
						if (std::ranges::none_of(known, [&](const DsfPlaneScale &other) { return Same(other, scale.planes[plane]); }))
							known.push_back(scale.planes[plane]);
					}
				}
			}

			/**
			 * @brief The scales and raw values of a corner.
			 * @param problem Receives what is wrong with a corner no DSF can hold.
			 */
			bool Find(const double *point, const uint8_t planes, std::vector<DsfPlaneScale> &scales, std::vector<uint16_t> &raw, std::string &problem)
			{
				scales.resize(planes);
				raw.resize(planes);

				// The cells that hold the place, the first exact one storing it. A place on an edge is in several, and its other
				// planes may lie on the scales of any of them
				m_Holding.clear();
				bool exact = false;
				m_Index.Find(point[0], point[1], [&](const uint32_t entry)
				{
					const Cell &cell = m_Cells[entry];
					uint16_t longitude = 0, latitude = 0;
					const bool same = Store(point[0], cell.longitude, Fit::Exact, longitude) && Store(point[1], cell.latitude, Fit::Exact, latitude);
					if (!same && !(Store(point[0], cell.longitude, Fit::LastDigits, longitude) && Store(point[1], cell.latitude, Fit::LastDigits, latitude)))
						return false;
					if (m_Holding.empty() || (same && !exact))
					{
						scales[0] = cell.longitude;
						scales[1] = cell.latitude;
						raw[0] = longitude;
						raw[1] = latitude;
						exact = same;
					}
					m_Holding.push_back(&cell);
					return false;	// On to the next
				});
				if (m_Holding.empty())
				{
					// A new place: the cells' lower edges are multiples of 1/64 degree, exact in a float
					if (!(point[0] >= m_West - 1e-9 && point[0] <= m_East + 1e-9 && point[1] >= m_South - 1e-9 && point[1] <= m_North + 1e-9))
					{
						problem = "a corner at " + std::to_string(point[1]) + ", " + std::to_string(point[0]) + ", outside the tile";
						return false;
					}
					const auto place = [](const double value, const double from, const double to, DsfPlaneScale &scale, uint16_t &stored)
					{
						const double inside = std::clamp(value, from, to);
						const double cells = std::round((to - from) / DSF_TERRAIN_CELL);
						const double number = std::clamp(std::floor((inside - from) / DSF_TERRAIN_CELL), 0.0, std::max(cells - 1.0, 0.0));
						scale = { static_cast<float>(DSF_TERRAIN_CELL), static_cast<float>(from + number * DSF_TERRAIN_CELL) };
						return Store(inside, scale, Fit::Nearest, stored);
					};
					if (!place(point[0], m_West, m_East, scales[0], raw[0]) || !place(point[1], m_South, m_North, scales[1], raw[1]))
					{
						problem = "a corner whose place can't be stored";
						return false;
					}
				}

				for (uint8_t plane = 2; plane < planes; ++plane)
				{
					if (StoreKnown(point[plane], plane, scales[plane], raw[plane]))
						continue;
					if (!StoreNew(point[plane], plane, scales[plane], raw[plane]))
					{
						problem = (plane == 2 ? "an elevation of " : plane < 5 ? "a normal of " : "a texture coordinate of ") + std::to_string(point[plane]);
						return false;
					}
				}
				return true;
			}

		private:
			/* @brief The pools of one square of the tile that was read: their place, and every scale their other planes have. */
			struct Cell
			{
				DsfPlaneScale longitude, latitude;
				std::vector<std::vector<DsfPlaneScale>> planes;		// By plane, from 2
			};

			static bool Same(const DsfPlaneScale &a, const DsfPlaneScale &b) { return a.scale == b.scale && a.offset == b.offset; }

			static bool Store(const double value, const DsfPlaneScale &scale, const Fit fit, uint16_t &raw)
			{
				uint32_t stored = 0;
				if (!FindRaw(value, scale, 65535.0, fit, stored))
					return false;
				raw = static_cast<uint16_t>(stored);
				return true;
			}

			/* @brief A plane on one of the scales the cells holding the place have for it. */
			bool StoreKnown(const double value, const size_t plane, DsfPlaneScale &scale, uint16_t &raw) const
			{
				for (const Fit fit : { Fit::Exact, Fit::LastDigits })
				{
					for (const Cell *cell : m_Holding)
					{
						if (plane >= cell->planes.size())
							continue;
						for (const DsfPlaneScale &known : cell->planes[plane])
						{
							if (Store(value, known, fit, raw))
							{
								scale = known;
								return true;
							}
						}
					}
				}
				return false;
			}

			/* @brief Scales for numbers the tile's own don't hold, chosen by the number alone. */
			static bool StoreNew(const double value, const size_t plane, DsfPlaneScale &scale, uint16_t &raw)
			{
				if (plane == 2)
				{
					// Bands from sea level
					if (value == DSF_ELEVATION_FROM_RASTER)
						scale = { 65535.0f, -32768.0f };
					else if (value > DSF_ELEVATION_FROM_RASTER && value <= 32767.0)
						scale = { static_cast<float>(TERRAIN_BAND), static_cast<float>(std::floor(value / TERRAIN_BAND) * TERRAIN_BAND) };
					else
						return false;
				}
				else if (plane < 5)
					scale = { 2.0f, -1.0f };
				else if (value >= 0.0 && value <= 1.0)
					scale = { 1.0f, 0.0f };
				else if (std::abs(value) <= 1.0e6)
					scale = { 1.0f, static_cast<float>(std::floor(value)) };		// Textures that repeat
				else
					return false;
				return Store(value, scale, Fit::Nearest, raw);
			}

			double m_West, m_South, m_East, m_North;
			std::vector<Cell> m_Cells;
			ScaleIndex m_Index;
			std::vector<const Cell *> m_Holding;	// Of the corner being looked up
		};

		/**
		 * @brief Writes a raster layer's header and data atoms.
		 * @param problem Receives the reason, worded to follow "Raster layer 'elevation'".
		 */
		bool WriteRaster(const DsfRaster &raster, Writer &out, std::string &problem)
		{
			const uint32_t type = raster.flags & 3u;
			const uint32_t bytes = raster.bytesPerPixel;
			if (!((type == 0 && bytes == 4) || ((type == 1 || type == 2) && (bytes == 1 || bytes == 2 || bytes == 4))))
			{
				problem = "has cells of " + std::to_string(bytes) + " bytes of type " + std::to_string(type) + ", which no DSF has";
				return false;
			}
			if (static_cast<uint64_t>(raster.width) * raster.height != raster.values.size())
			{
				problem = "is " + std::to_string(raster.width) + " x " + std::to_string(raster.height) + " cells but has " + std::to_string(raster.values.size()) + " values";
				return false;
			}
			if (raster.values.size() > (1ull << 26))
			{
				problem = "has more than 67 million cells";
				return false;
			}
			if (!std::isfinite(raster.scale) || !std::isfinite(raster.offset) || (raster.scale == 0.0f && !raster.values.empty()))
			{
				problem = "has no usable scale";
				return false;
			}

			const size_t header = out.BeginAtom(ATOM_DEMI);
			out.U8(raster.version);
			out.U8(raster.bytesPerPixel);
			out.U16(raster.flags);
			out.U32(raster.width);
			out.U32(raster.height);
			out.F32(raster.scale);
			out.F32(raster.offset);
			out.EndAtom(header);

			const double range = std::exp2(8.0 * bytes);
			const double lowest = type == 1 ? -range / 2.0 : 0.0, highest = type == 1 ? range / 2.0 - 1.0 : range - 1.0;
			const size_t data = out.BeginAtom(ATOM_DEMD);
			for (const float value : raster.values)
			{
				double stored = (static_cast<double>(value) - raster.offset) / raster.scale;
				if (type != 0)
					stored = std::round(stored);
				if (type == 0 ? !std::isfinite(stored) : !(stored >= lowest && stored <= highest))
				{
					problem = "has a value of " + std::to_string(value) + ", which its cells can't hold";
					return false;
				}
				if (type == 0)
					out.F32(static_cast<float>(stored));
				else
				{
					const auto cell = static_cast<uint32_t>(static_cast<int64_t>(stored));
					for (uint32_t byte = 0; byte < bytes; ++byte)
						out.U8(static_cast<uint8_t>(cell >> (8 * byte)));
				}
			}
			out.EndAtom(data);
			return true;
		}

		/* @brief A 32-bit pool of road points: on the scales of a pool that was read, or (no scales) on ones chosen once it is filled. */
		struct RoadPool
		{
			const std::vector<DsfPlaneScale> *scales = nullptr;
			std::vector<DsfPoint> points;
		};

		/* @brief "w/s/e/n[;...]" exclusion bounds. */
		bool ParseExclusionBounds(std::string_view value, double &west, double &south, double &east, double &north)
		{
			for (double *bound : { &west, &south, &east, &north })
			{
				if (bound != &west)
				{
					if (!value.starts_with('/'))
						return false;
					value.remove_prefix(1);
				}
				if (!ReadNumber(value, *bound))
					return false;
			}
			return true;
		}

		/* @brief Last whole-degree tile index a range [from, to] reaches (a range ending on a tile edge stays below it). */
		int LastTile(const double from, const double to)
		{
			const double edge = std::floor(to);
			return static_cast<int>(edge == to && to > from ? edge - 1.0 : edge);
		}
	}

	std::array<uint8_t, 16> Md5(const uint8_t *data, const size_t size)
	{
		static constexpr uint32_t K[64] = {
			0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
			0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
			0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
			0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
			0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
			0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
			0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
			0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391 };
		static constexpr uint8_t R[64] = {
			7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
			5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
			4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
			6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21 };

		// The message, a 1 bit, zeros to 56 bytes mod 64, then its length in bits: whole blocks are read where they are
		// (a base mesh is over 100 MB), the last ones from a copy
		const size_t whole = size / 64 * 64;
		std::vector<uint8_t> tail(data + whole, data + size);
		tail.push_back(0x80);
		while (tail.size() % 64 != 56)
			tail.push_back(0);
		const uint64_t bits = static_cast<uint64_t>(size) * 8u;
		for (int i = 0; i < 8; ++i)
			tail.push_back(static_cast<uint8_t>(bits >> (8 * i)));

		uint32_t h[4] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 };
		for (size_t chunk = 0; chunk < whole + tail.size(); chunk += 64)
		{
			const uint8_t *block = chunk < whole ? data + chunk : tail.data() + (chunk - whole);
			uint32_t m[16];
			for (int i = 0; i < 16; ++i)
			{
				const uint8_t *word = block + static_cast<size_t>(i) * 4;
				m[i] = static_cast<uint32_t>(word[0]) | (static_cast<uint32_t>(word[1]) << 8) | (static_cast<uint32_t>(word[2]) << 16) | (static_cast<uint32_t>(word[3]) << 24);
			}
			uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
			for (int i = 0; i < 64; ++i)
			{
				uint32_t f = 0, g = 0;
				if (i < 16) { f = (b & c) | (~b & d); g = static_cast<uint32_t>(i); }
				else if (i < 32) { f = (d & b) | (~d & c); g = static_cast<uint32_t>(5 * i + 1) % 16u; }
				else if (i < 48) { f = b ^ c ^ d; g = static_cast<uint32_t>(3 * i + 5) % 16u; }
				else { f = c ^ (b | ~d); g = static_cast<uint32_t>(7 * i) % 16u; }
				f += a + K[i] + m[g];
				a = d;
				d = c;
				c = b;
				b += (f << R[i]) | (f >> (32 - R[i]));
			}
			h[0] += a;
			h[1] += b;
			h[2] += c;
			h[3] += d;
		}

		std::array<uint8_t, 16> digest{};
		for (int i = 0; i < 16; ++i)
			digest[static_cast<size_t>(i)] = static_cast<uint8_t>(h[i / 4] >> (8 * (i % 4)));
		return digest;
	}

	bool WriteDsf(const DsfFile &dsf, std::vector<uint8_t> &out, std::string *error)
	{
		out.clear();
		if (!dsf.leftOut.empty())
		{
			std::string parts;
			for (size_t i = 0; i < std::min<size_t>(dsf.leftOut.size(), 3); ++i)
				parts += (i ? ", " : "") + dsf.leftOut[i];
			if (dsf.leftOut.size() > 3)
				parts += " and " + std::to_string(dsf.leftOut.size() - 3) + " more";
			return Fail(error, "The DSF was read without " + parts + ": writing it would lose them");
		}

		// Pools are numbered in the order content first needs them: planned ones (scales chosen once they are filled), and
		// ones on the scales the content was read from
		PoolPlanner planner;
		GridPools gridPools;
		std::vector<std::pair<bool, uint32_t>> poolOrder;	// On known scales, number there
		std::vector<uint32_t> plannedNumbers, gridNumbers;
		const auto numberOf = [&poolOrder](const bool grid, std::vector<uint32_t> &numbers, const uint32_t pool)
		{
			if (pool == numbers.size())
			{
				numbers.push_back(static_cast<uint32_t>(poolOrder.size()));
				poolOrder.emplace_back(grid, pool);
			}
			return numbers[pool];
		};
		const OverlayScales overlayScales(dsf.poolScales);
		std::vector<uint16_t> rawPoints;

		Writer commands;
		uint32_t currentPool = std::numeric_limits<uint32_t>::max();
		uint32_t currentDefinition = std::numeric_limits<uint32_t>::max();
		uint32_t junctionOffset = std::numeric_limits<uint32_t>::max();
		bool agl = false;	// Readers start out MSL
		int32_t currentFilter = -1;

		const auto selectPool = [&](const uint32_t pool)
		{
			if (pool == currentPool)
				return;
			commands.U8(CMD_POOL_SELECT);
			commands.U16(static_cast<uint16_t>(pool));
			currentPool = pool;
		};
		const auto selectFilter = [&](const int32_t filter)
		{
			if (filter == currentFilter)
				return;
			commands.U8(CMD_COMMENT8);
			commands.U8(6);
			commands.U16(COMMENT_FILTER);
			commands.S32(filter);
			currentFilter = filter;
		};
		const auto selectDefinition = [&](const uint32_t definition)
		{
			if (definition == currentDefinition)
				return;
			if (definition <= 0xFFu)
			{
				commands.U8(CMD_SET_DEFINITION8);
				commands.U8(static_cast<uint8_t>(definition));
			}
			else if (definition <= 0xFFFFu)
			{
				commands.U8(CMD_SET_DEFINITION16);
				commands.U16(static_cast<uint16_t>(definition));
			}
			else
			{
				commands.U8(CMD_SET_DEFINITION32);
				commands.U32(definition);
			}
			currentDefinition = definition;
		};

		// Objects: lon, lat, heading (draped) plus the elevation (MSL / AGL)
		for (const DsfObjectPlacement &object : dsf.objects)
		{
			if (object.definition >= dsf.objectDefinitions.size())
				return Fail(error, "An object uses definition " + std::to_string(object.definition) + ", which the DSF doesn't define");
			const bool elevated = object.mode != DsfObjectPlacement::Mode::Draped;
			DsfPoint point;
			point.v[0] = object.longitude;
			point.v[1] = object.latitude;
			point.v[2] = std::fmod(std::fmod(object.heading, 360.0) + 360.0, 360.0);
			point.v[3] = object.elevation;
			const uint8_t planes = elevated ? 4 : 3;

			uint32_t pool = 0, index = 0;
			DsfPoint asRead = point;
			asRead.v[2] = object.heading;
			if (const std::vector<DsfPlaneScale> *scales = overlayScales.Find({ asRead }, planes, rawPoints))
				pool = numberOf(true, gridNumbers, gridPools.Append(*scales, rawPoints, index));
			else if (planner.Place(true, planes, { point }, pool, index))
				pool = numberOf(false, plannedNumbers, pool);
			else
				return Fail(error, "Too many object placements for one DSF");
			selectPool(pool);
			selectDefinition(object.definition);
			selectFilter(object.filter);
			if (elevated && agl != (object.mode == DsfObjectPlacement::Mode::Agl))
			{
				agl = object.mode == DsfObjectPlacement::Mode::Agl;
				commands.U8(CMD_COMMENT8);
				commands.U8(6);
				commands.U16(COMMENT_AGL);
				commands.S32(agl ? 1 : 0);
			}
			commands.U8(CMD_OBJECT);
			commands.U16(static_cast<uint16_t>(index));
		}

		// Polygons, in order (draped ones draw in file order): each one's windings back to back in one pool
		for (size_t p = 0; p < dsf.polygons.size(); ++p)
		{
			const DsfPolygonPlacement &polygon = dsf.polygons[p];
			if (polygon.definition >= dsf.polygonDefinitions.size())
				return Fail(error, "Polygon " + std::to_string(p) + " uses definition " + std::to_string(polygon.definition) + ", which the DSF doesn't define");
			if (polygon.windings.empty() || polygon.windings.size() > 255)
				return Fail(error, "Polygon " + std::to_string(p) + " (" + dsf.polygonDefinitions[polygon.definition] + ") has " +
					std::to_string(polygon.windings.size()) + " windings; a DSF polygon has 1 to 255");
			if (polygon.planes < 2 || polygon.planes > 8)
				return Fail(error, "Polygon " + std::to_string(p) + " has " + std::to_string(polygon.planes) + " planes per point");

			std::vector<DsfPoint> points;
			for (const std::vector<DsfPoint> &winding : polygon.windings)
			{
				if (winding.empty())
					return Fail(error, "Polygon " + std::to_string(p) + " (" + dsf.polygonDefinitions[polygon.definition] + ") has an empty winding");
				points.insert(points.end(), winding.begin(), winding.end());
			}

			uint32_t pool = 0, first = 0;
			if (const std::vector<DsfPlaneScale> *scales = overlayScales.Find(points, polygon.planes, rawPoints))
				pool = numberOf(true, gridNumbers, gridPools.Append(*scales, rawPoints, first));
			else if (planner.Place(false, polygon.planes, points, pool, first))
				pool = numberOf(false, plannedNumbers, pool);
			else
				return Fail(error, "Polygon " + std::to_string(p) + " (" + dsf.polygonDefinitions[polygon.definition] + ") has " +
					std::to_string(points.size()) + " points; a DSF polygon holds at most 65535");
			selectPool(pool);
			selectDefinition(polygon.definition);
			selectFilter(polygon.filter);
			if (polygon.windings.size() == 1)
			{
				commands.U8(CMD_POLYGON_RANGE);
				commands.U16(polygon.parameter);
				commands.U16(static_cast<uint16_t>(first));
				commands.U16(static_cast<uint16_t>(first + points.size()));
			}
			else
			{
				commands.U8(CMD_NESTED_POLYGON_RANGE);
				commands.U16(polygon.parameter);
				commands.U8(static_cast<uint8_t>(polygon.windings.size()));
				commands.U16(static_cast<uint16_t>(first));
				uint32_t end = first;
				for (const std::vector<DsfPoint> &winding : polygon.windings)
				{
					end += static_cast<uint32_t>(winding.size());
					commands.U16(static_cast<uint16_t>(end));
				}
			}
		}

		// Terrain patches, in order (overlay patches draw over the ones before them)
		if (!dsf.terrainPatches.empty())
		{
			if (dsf.IsOverlay())
				return Fail(error, "An overlay DSF (sim/overlay 1) can't have terrain patches");
			const auto bound = [&dsf](const std::string_view key) { return ToNumber(dsf.GetProperty(key)); };
			const double west = bound("sim/west"), south = bound("sim/south"), east = bound("sim/east"), north = bound("sim/north");
			if (!(west < east && south < north))
				return Fail(error, "The DSF has terrain but no bounds (sim/west, sim/south, sim/east, sim/north)");

			TerrainScales terrainScales(dsf.poolScales, west, south, east, north);
			std::vector<DsfPlaneScale> scales;
			std::vector<std::pair<uint32_t, uint32_t>> corners;		// Pool and index of each of the patch's points
			std::optional<DsfTerrainPatch> last;					// Flags and LOD carry over from patch to patch
			for (size_t p = 0; p < dsf.terrainPatches.size(); ++p)
			{
				const DsfTerrainPatch &patch = dsf.terrainPatches[p];
				const std::string what = "Terrain patch " + std::to_string(p);
				if (patch.indices.empty())
					continue;
				if (patch.definition >= dsf.terrainDefinitions.size())
					return Fail(error, what + " uses definition " + std::to_string(patch.definition) + ", which the DSF doesn't define");
				if (patch.planes < 5)
					return Fail(error, what + " has " + std::to_string(patch.planes) + " planes per point; terrain has at least 5 (place, elevation, normal)");
				if (patch.points.size() % patch.planes != 0 || patch.indices.size() % 3 != 0)
					return Fail(error, what + " has a point or triangle cut short");
				if (std::ranges::any_of(patch.indices, [&patch](const uint32_t index) { return index >= patch.GetPointCount(); }))
					return Fail(error, what + " has a triangle whose corner isn't among its points");
				if (!std::isfinite(patch.lodStart) || !std::isfinite(patch.lodEnd))
					return Fail(error, what + " has no usable LOD range");

				corners.clear();
				for (uint32_t i = 0; i < patch.GetPointCount(); ++i)
				{
					std::string problem;
					if (!terrainScales.Find(patch.GetPoint(i), patch.planes, scales, rawPoints, problem))
						return Fail(error, what + " (" + dsf.terrainDefinitions[patch.definition] + ") has " + problem);
					uint32_t index = 0;
					const uint32_t pool = numberOf(true, gridNumbers, gridPools.Share(scales, rawPoints.data(), index));
					corners.emplace_back(pool, index);
				}

				// The pool first: a reader may take the patch's planes from the one selected where it starts
				selectPool(corners[patch.indices[0]].first);
				selectDefinition(patch.definition);
				if (last && last->flags == patch.flags && last->lodStart == patch.lodStart && last->lodEnd == patch.lodEnd)
					commands.U8(CMD_TERRAIN_PATCH);
				else
				{
					commands.U8(CMD_TERRAIN_PATCH_FLAGS_LOD);
					commands.U8(patch.flags);
					commands.F32(patch.lodStart);
					commands.F32(patch.lodEnd);
					last.emplace();
					last->flags = patch.flags;
					last->lodStart = patch.lodStart;
					last->lodEnd = patch.lodEnd;
				}

				// Triangles in order, as many to a command as it counts (255 corners): of one pool, or naming each corner's
				constexpr size_t MOST = 255;
				const auto poolOfTriangle = [&](const size_t at) -> std::optional<uint32_t>
				{
					const uint32_t pool = corners[patch.indices[at]].first;
					if (corners[patch.indices[at + 1]].first != pool || corners[patch.indices[at + 2]].first != pool)
						return std::nullopt;
					return pool;
				};
				for (size_t at = 0; at < patch.indices.size();)
				{
					const std::optional<uint32_t> pool = poolOfTriangle(at);
					size_t end = at + 3;
					while (end < patch.indices.size() && end - at < MOST && poolOfTriangle(end) == pool)
						end += 3;
					if (pool)
						selectPool(*pool);
					commands.U8(pool ? CMD_TRIANGLE : CMD_TRIANGLE_CROSS_POOL);
					commands.U8(static_cast<uint8_t>(end - at));
					for (; at < end; ++at)
					{
						const auto [cornerPool, index] = corners[patch.indices[at]];
						if (!pool)
							commands.U16(static_cast<uint16_t>(cornerPool));
						commands.U16(static_cast<uint16_t>(index));
					}
				}
			}
		}

		// Road segments: 32-bit pools of lon, lat, level (or for shape points the control flag), junction id; each segment a
		// contiguous range from its start junction to its end junction. One pool for roads read from each of the DSF's
		// scales, one for the others
		std::vector<RoadPool> roadPools;
		std::vector<DsfPoint> roadPoints;
		int32_t currentSubtype = -1;
		for (size_t r = 0; r < dsf.roads.size(); ++r)
		{
			const DsfRoadSegment &road = dsf.roads[r];
			const std::string what = "Road " + std::to_string(r);
			if (road.definition >= dsf.networkDefinitions.size())
				return Fail(error, what + " uses network definition " + std::to_string(road.definition) + ", which the DSF doesn't define");
			if (road.subtype > 255)
				return Fail(error, what + " has subtype " + std::to_string(road.subtype) + "; a DSF road subtype is 0 to 255");
			if (road.points.size() < 2 || road.points.front().control || road.points.back().control)
				return Fail(error, what + " needs a vertex at each end");
			if (road.points.size() > 65535)
				return Fail(error, what + " has " + std::to_string(road.points.size()) + " points; a DSF network chain holds at most 65535");
			if (road.startJunction == 0 || road.endJunction == 0)
				return Fail(error, what + " has no junction id at an end (ids start at 1)");

			roadPoints.clear();
			for (size_t i = 0; i < road.points.size(); ++i)
			{
				const DsfRoadPoint &source = road.points[i];
				DsfPoint point;
				point.planes = 4;
				point.v[0] = source.longitude;
				point.v[1] = source.latitude;
				if (i == 0 || i + 1 == road.points.size())
				{
					point.v[2] = std::max(0, i == 0 ? road.startLevel : road.endLevel);
					point.v[3] = i == 0 ? road.startJunction : road.endJunction;
				}
				else
					point.v[2] = source.control ? 1.0 : 0.0;
				roadPoints.push_back(point);
			}

			// The scale read that keeps most of the road where it is: all of its points, or its ends, or one of them, or one
			// that covers it. On another scale the junctions of an edited road would lie a last digit off the other roads there
			const std::vector<DsfPlaneScale> *scales = nullptr;
			int best = 0;
			for (const DsfPoolScale &known : dsf.poolScales)
			{
				if (known.content != DsfPoolScale::Content::Road || known.planes.size() != 4)
					continue;
				const auto holds = [&known](const DsfPoint &point, const Fit fit)
				{
					uint32_t raw = 0;
					for (size_t plane = 0; plane < 4; ++plane)
					{
						if (!FindRaw(point.v[plane], known.planes[plane], 4294967295.0, plane < 2 ? fit : Fit::Exact, raw))
							return false;
					}
					return true;
				};
				if (!std::ranges::all_of(roadPoints, [&holds](const DsfPoint &point) { return holds(point, Fit::Nearest); }))
					continue;
				const int ends = (holds(roadPoints.front(), Fit::Exact) ? 1 : 0) + (holds(roadPoints.back(), Fit::Exact) ? 1 : 0);
				const bool all = ends == 2 && std::ranges::all_of(roadPoints, [&holds](const DsfPoint &point) { return holds(point, Fit::Exact); });
				if (const int fit = all ? 4 : 1 + ends; fit > best)
				{
					best = fit;
					scales = &known.planes;
				}
				if (all)
					break;
			}
			auto roadPool = std::ranges::find(roadPools, scales, &RoadPool::scales);
			if (roadPool == roadPools.end())
			{
				roadPool = roadPools.insert(roadPools.end(), RoadPool{});
				roadPool->scales = scales;
			}
			const uint32_t first = static_cast<uint32_t>(roadPool->points.size());
			roadPool->points.insert(roadPool->points.end(), roadPoints.begin(), roadPoints.end());
			const uint32_t end = first + static_cast<uint32_t>(roadPoints.size());

			selectPool(static_cast<uint32_t>(roadPool - roadPools.begin()));	// The pool index selects the 32-bit pool for network commands
			selectDefinition(road.definition);
			selectFilter(road.filter);
			if (static_cast<int32_t>(road.subtype) != currentSubtype)
			{
				commands.U8(CMD_SET_ROAD_SUBTYPE8);
				commands.U8(static_cast<uint8_t>(road.subtype));
				currentSubtype = static_cast<int32_t>(road.subtype);
			}
			if (first < junctionOffset || end - junctionOffset > 65535)
			{
				commands.U8(CMD_JUNCTION_OFFSET_SELECT);
				commands.U32(first);
				junctionOffset = first;
			}
			commands.U8(CMD_NETWORK_CHAIN_RANGE);
			commands.U16(static_cast<uint16_t>(first - junctionOffset));
			commands.U16(static_cast<uint16_t>(end - junctionOffset));
		}

		if (poolOrder.size() > 65535)
			return Fail(error, "The DSF needs more than 65535 point pools");

		// Raster layers, matched to their names by order
		if (dsf.rasters.size() != dsf.rasterDefinitions.size())
			return Fail(error, "The DSF names " + std::to_string(dsf.rasterDefinitions.size()) + " raster layers and has " + std::to_string(dsf.rasters.size()));
		Writer rasters;
		for (size_t r = 0; r < dsf.rasters.size(); ++r)
		{
			const DsfRaster &raster = dsf.rasters[r];
			const std::string what = "Raster layer '" + raster.name + "'";
			if (raster.name != dsf.rasterDefinitions[r])
				return Fail(error, what + " is in the place of '" + dsf.rasterDefinitions[r] + "'");
			std::string problem;
			if (!WriteRaster(raster, rasters, problem))
				return Fail(error, what + " " + problem);
		}

		Writer file;
		file.Bytes("XPLNEDSF", 8);
		file.U32(1);

		const size_t head = file.BeginAtom(ATOM_HEAD);
		{
			const size_t prop = file.BeginAtom(ATOM_PROP);
			for (const auto &[key, value] : dsf.properties)
			{
				file.String(key);
				file.String(value);
			}
			file.EndAtom(prop);
		}
		file.EndAtom(head);

		const size_t defn = file.BeginAtom(ATOM_DEFN);
		file.StringTableAtom(ATOM_TERT, dsf.terrainDefinitions);
		file.StringTableAtom(ATOM_OBJT, dsf.objectDefinitions);
		file.StringTableAtom(ATOM_POLY, dsf.polygonDefinitions);
		file.StringTableAtom(ATOM_NETW, dsf.networkDefinitions);
		file.StringTableAtom(ATOM_DEMN, dsf.rasterDefinitions);
		file.EndAtom(defn);

		const size_t geod = file.BeginAtom(ATOM_GEOD);
		const auto writeScales = [&file](const uint32_t id, const auto &scales)
		{
			const size_t atom = file.BeginAtom(id);
			for (const DsfPlaneScale &scale : scales)
			{
				file.F32(scale.scale);
				file.F32(scale.offset);
			}
			file.EndAtom(atom);
		};
		for (const auto &[grid, number] : poolOrder)
		{
			if (grid)
			{
				const GridPool &pool = gridPools.GetPools()[number];
				const size_t planes = pool.GetPlanes();
				const size_t poolAtom = file.BeginAtom(ATOM_POOL);
				file.U32(pool.count);
				file.U8(static_cast<uint8_t>(planes));
				for (size_t plane = 0; plane < planes; ++plane)
				{
					file.U8(ENCODE_RAW);
					for (size_t at = plane; at < pool.raw.size(); at += planes)
						file.U16(pool.raw[at]);
				}
				file.EndAtom(poolAtom);
				writeScales(ATOM_SCAL, pool.scales);
				continue;
			}

			const PoolBuild &pool = planner.GetPools()[number];
			std::vector<DsfPlaneScale> scales(pool.planes);
			for (uint8_t plane = 0; plane < pool.planes; ++plane)
			{
				double minimum = std::numeric_limits<double>::max(), maximum = std::numeric_limits<double>::lowest();
				bool whole = true;
				for (const DsfPoint &point : pool.points)
				{
					const double value = point.v[plane];
					minimum = std::min(minimum, value);
					maximum = std::max(maximum, value);
					whole = whole && value >= 0.0 && value <= 65535.0 && value == std::floor(value);
				}
				scales[plane] = ChoosePlaneScale(minimum, maximum, whole);
			}

			const size_t poolAtom = file.BeginAtom(ATOM_POOL);
			file.U32(static_cast<uint32_t>(pool.points.size()));
			file.U8(pool.planes);
			for (uint8_t plane = 0; plane < pool.planes; ++plane)
			{
				file.U8(ENCODE_RAW);
				for (const DsfPoint &point : pool.points)
					file.U16(QuantizePlane(point.v[plane], scales[plane]));
			}
			file.EndAtom(poolAtom);

			writeScales(ATOM_SCAL, scales);
		}
		for (const RoadPool &pool : roadPools)
		{
			constexpr uint8_t planes = 4;
			std::array<DsfPlaneScale, planes> scales{};
			for (uint8_t plane = 0; plane < planes; ++plane)
			{
				if (pool.scales)
				{
					scales[plane] = (*pool.scales)[plane];
					continue;
				}
				double minimum = std::numeric_limits<double>::max(), maximum = std::numeric_limits<double>::lowest();
				bool whole = true;
				for (const DsfPoint &point : pool.points)
				{
					minimum = std::min(minimum, point.v[plane]);
					maximum = std::max(maximum, point.v[plane]);
					whole = whole && point.v[plane] >= 0.0 && point.v[plane] == std::floor(point.v[plane]);
				}
				// Lon / lat scaled to their range; ids, levels and flags stored as whole numbers (scale 0)
				scales[plane] = plane >= 2 && whole ? DsfPlaneScale{ 0.0f, 0.0f } : ChoosePlaneScale(minimum, maximum, false);
			}

			const size_t poolAtom = file.BeginAtom(ATOM_PO32);
			file.U32(static_cast<uint32_t>(pool.points.size()));
			file.U8(planes);
			for (uint8_t plane = 0; plane < planes; ++plane)
			{
				file.U8(ENCODE_RAW);
				for (const DsfPoint &point : pool.points)
					file.U32(QuantizePlane32(point.v[plane], scales[plane]));
			}
			file.EndAtom(poolAtom);

			writeScales(ATOM_SC32, scales);
		}
		file.EndAtom(geod);

		const size_t cmds = file.BeginAtom(ATOM_CMDS);
		file.Bytes(commands.Data().data(), commands.Data().size());
		file.EndAtom(cmds);

		if (!dsf.rasters.empty())
		{
			const size_t dems = file.BeginAtom(ATOM_DEMS);
			file.Bytes(rasters.Data().data(), rasters.Data().size());
			file.EndAtom(dems);
		}
		if (file.Data().size() > std::numeric_limits<uint32_t>::max() - 16u)
			return Fail(error, "The DSF is over 4 GB, more than its format can hold");

		const std::array<uint8_t, 16> digest = Md5(file.Data().data(), file.Data().size());
		file.Bytes(digest.data(), digest.size());
		out = std::move(file.Data());
		return true;
	}

	std::string FindDsfDifference(const DsfFile &a, const DsfFile &b, const DsfMatch match)
	{
		// Equal but for the last digits: 1e-10 degrees is 0.0004 inch (0.01 mm)
		const auto same = [](const double x, const double y, const double rounding = 0.0)
		{
			return x == y || std::abs(x - y) <= rounding + 1e-12 * std::max({ 1.0, std::abs(x), std::abs(y) });
		};
		// What writing rounds a number by: half a step of the scale in the file written that an object or polygon is on, of the
		// coarsest one for roads (less than the last digits of a place) ...
		const OverlayScales overlay(b.poolScales);
		std::array<double, 2> road{};
		for (const DsfPoolScale &scale : b.poolScales)
		{
			for (size_t plane = 0; plane < road.size() && match == DsfMatch::Written && scale.content == DsfPoolScale::Content::Road && scale.planes.size() == 4; ++plane)
				road[plane] = std::max(road[plane], NEAREST * std::abs(static_cast<double>(scale.planes[plane].scale)) / 4294967295.0);
		}
		// ... and in the terrain, where a tile's own scales can be far coarser than those new points get, half of theirs
		const auto terrainRounding = [match](const size_t plane)
		{
			if (match != DsfMatch::Written)
				return 0.0;
			const double scale = plane < 2 ? DSF_TERRAIN_CELL : plane == 2 ? TERRAIN_BAND : plane < 5 ? 2.0 : 1.0;	// Then normals, then textures, however many
			return NEAREST * scale / 65535.0;
		};

		const auto counts = [](const std::string &what, const size_t x, const size_t y) { return std::to_string(x) + " " + what + " against " + std::to_string(y); };
		const auto numbered = [](const std::string &what, const size_t index) { return what + " " + std::to_string(index) + ": "; };

		if (a.properties.size() != b.properties.size())
			return counts("properties", a.properties.size(), b.properties.size());
		for (size_t i = 0; i < a.properties.size(); ++i)
		{
			if (a.properties[i] != b.properties[i])
				return "property " + a.properties[i].first + " = " + a.properties[i].second + " against " + b.properties[i].first + " = " + b.properties[i].second;
		}
		const std::tuple<const char *, const std::vector<std::string> &, const std::vector<std::string> &> definitions[] = {
			{ "terrain definitions", a.terrainDefinitions, b.terrainDefinitions }, { "object definitions", a.objectDefinitions, b.objectDefinitions },
			{ "polygon definitions", a.polygonDefinitions, b.polygonDefinitions }, { "network definitions", a.networkDefinitions, b.networkDefinitions },
			{ "raster names", a.rasterDefinitions, b.rasterDefinitions } };
		for (const auto &[what, x, y] : definitions)
		{
			if (x.size() != y.size())
				return counts(what, x.size(), y.size());
			if (x != y)
				return std::string(what) + " that aren't the same";
		}

		if (a.objects.size() != b.objects.size())
			return counts("objects", a.objects.size(), b.objects.size());
		for (size_t i = 0; i < a.objects.size(); ++i)
		{
			const DsfObjectPlacement &x = a.objects[i], &y = b.objects[i];
			if (x.definition != y.definition || x.mode != y.mode || x.filter != y.filter)
				return numbered("object", i) + "another definition, elevation mode or airport filter";
			if (same(x.longitude, y.longitude) && same(x.latitude, y.latitude) && same(x.heading, y.heading) && same(x.elevation, y.elevation))
				continue;
			const auto point = [](const DsfObjectPlacement &object)
			{
				DsfPoint place;
				place.v = { object.longitude, object.latitude, object.heading, object.elevation };
				return place;
			};
			const DsfPoint from = point(x), to = point(y);
			if (match != DsfMatch::Written || !overlay.IsRounded({ &from, 1 }, { &to, 1 }, x.mode == DsfObjectPlacement::Mode::Draped ? 3 : 4, true))
				return numbered("object", i) + "another place, heading or elevation";
		}

		if (a.polygons.size() != b.polygons.size())
			return counts("polygons", a.polygons.size(), b.polygons.size());
		for (size_t i = 0; i < a.polygons.size(); ++i)
		{
			const DsfPolygonPlacement &x = a.polygons[i], &y = b.polygons[i];
			if (x.definition != y.definition || x.parameter != y.parameter || x.filter != y.filter || x.planes != y.planes)
				return numbered("polygon", i) + "another definition, parameter, airport filter or number of planes";
			if (!std::ranges::equal(x.windings, y.windings, {}, &std::vector<DsfPoint>::size, &std::vector<DsfPoint>::size))
				return numbered("polygon", i) + "other windings";
			size_t winding = 0, furthest = 0, coordinate = 0;	// The point furthest off, and how far
			double off = 0.0;
			for (size_t w = 0; w < x.windings.size(); ++w)
			{
				for (size_t p = 0; p < x.windings[w].size(); ++p)
				{
					for (uint8_t plane = 0; plane < x.planes && plane < x.windings[w][p].v.size(); ++plane)
					{
						const double from = x.windings[w][p].v[plane], to = y.windings[w][p].v[plane];
						if (same(from, to) || std::abs(from - to) <= off)
							continue;
						off = std::abs(from - to);
						winding = w;
						furthest = p;
						coordinate = plane;
					}
				}
			}
			if (off == 0.0)
				continue;
			// All the windings of a polygon are in one pool
			std::vector<DsfPoint> from, to;
			for (size_t w = 0; w < x.windings.size(); ++w)
			{
				from.insert(from.end(), x.windings[w].begin(), x.windings[w].end());
				to.insert(to.end(), y.windings[w].begin(), y.windings[w].end());
			}
			if (match != DsfMatch::Written || !overlay.IsRounded(from, to, x.planes, false))
				return numbered("polygon", i) + "point " + std::to_string(furthest) + " of winding " + std::to_string(winding) + " differs in plane " + std::to_string(coordinate);
		}

		if (a.roads.size() != b.roads.size())
			return counts("roads", a.roads.size(), b.roads.size());
		for (size_t i = 0; i < a.roads.size(); ++i)
		{
			const DsfRoadSegment &x = a.roads[i], &y = b.roads[i];
			if (x.definition != y.definition || x.subtype != y.subtype || x.filter != y.filter)
				return numbered("road", i) + "another definition, type or airport filter";
			if (x.startJunction != y.startJunction || x.endJunction != y.endJunction || x.startLevel != y.startLevel || x.endLevel != y.endLevel)
				return numbered("road", i) + "other junctions or levels";
			const auto samePoint = [&](const DsfRoadPoint &p, const DsfRoadPoint &q)
			{
				return same(p.longitude, q.longitude, road[0]) && same(p.latitude, q.latitude, road[1]) && p.control == q.control;
			};
			if (!std::ranges::equal(x.points, y.points, samePoint))
				return numbered("road", i) + "other points";
		}

		// Patches without triangles draw nothing, and aren't written
		const auto drawn = [](const DsfFile &dsf)
		{
			std::vector<const DsfTerrainPatch *> patches;
			for (const DsfTerrainPatch &patch : dsf.terrainPatches)
			{
				if (!patch.indices.empty())
					patches.push_back(&patch);
			}
			return patches;
		};
		const std::vector<const DsfTerrainPatch *> patchesA = drawn(a), patchesB = drawn(b);
		if (patchesA.size() != patchesB.size())
			return counts("terrain patches", patchesA.size(), patchesB.size());
		for (size_t i = 0; i < patchesA.size(); ++i)
		{
			const DsfTerrainPatch &x = *patchesA[i], &y = *patchesB[i];
			if (x.definition != y.definition || x.flags != y.flags || x.lodStart != y.lodStart || x.lodEnd != y.lodEnd || x.planes != y.planes)
				return numbered("terrain patch", i) + "another definition, flags, LOD range or number of planes";
			if (x.indices.size() != y.indices.size())
				return numbered("terrain patch", i) + counts("triangles", x.indices.size() / 3, y.indices.size() / 3);
			for (size_t c = 0; c < x.indices.size(); ++c)
			{
				if (x.indices[c] >= x.GetPointCount() || y.indices[c] >= y.GetPointCount())
					return numbered("terrain patch", i) + "triangle " + std::to_string(c / 3) + " has a corner that isn't among its points";
				const double *p = x.GetPoint(x.indices[c]), *q = y.GetPoint(y.indices[c]);
				for (uint8_t plane = 0; plane < x.planes; ++plane)
				{
					if (!same(p[plane], q[plane], terrainRounding(plane)))
						return numbered("terrain patch", i) + "triangle " + std::to_string(c / 3) + " differs in plane " + std::to_string(plane) + ", " +
							std::to_string(p[plane]) + " against " + std::to_string(q[plane]);
				}
			}
		}

		if (a.rasters.size() != b.rasters.size())
			return counts("raster layers", a.rasters.size(), b.rasters.size());
		for (size_t i = 0; i < a.rasters.size(); ++i)
		{
			const DsfRaster &x = a.rasters[i], &y = b.rasters[i];
			const std::string what = "raster layer '" + x.name + "': ";
			if (x.name != y.name || x.version != y.version || x.bytesPerPixel != y.bytesPerPixel || x.flags != y.flags || x.width != y.width || x.height != y.height ||
				x.scale != y.scale || x.offset != y.offset)
				return what + "another name, size or cell format";
			// Whole-number cells are rounded to their steps, and read as the float nearest to their number; the others are divided
			// and multiplied as floats, by a scale and offset that are floats too
			const auto sameCell = [&](const float p, const float q)
			{
				if (p == q || match != DsfMatch::Written)
					return p == q;
				const bool whole = (x.flags & 3u) != 0;
				const double step = whole ? NEAREST * std::abs(static_cast<double>(x.scale)) : 0.0;
				const double digits = std::numeric_limits<float>::epsilon() * std::max({ std::abs(p), std::abs(q), std::abs(x.offset) });
				return std::abs(static_cast<double>(p) - static_cast<double>(q)) <= step + (whole ? 1.0 : 4.0) * digits;
			};
			if (x.values.size() != y.values.size())
				return what + counts("values", x.values.size(), y.values.size());
			for (size_t cell = 0; cell < x.values.size(); ++cell)
			{
				if (!sameCell(x.values[cell], y.values[cell]))
					return what + "cell " + std::to_string(cell) + " is " + std::to_string(x.values[cell]) + " against " + std::to_string(y.values[cell]);
			}
		}
		return {};
	}

	size_t AppendDsf(DsfFile &into, const DsfFile &from)
	{
		size_t dropped = 0;
		// Where each of from's definitions lands in into's list (one entry per path)
		const auto map = [](std::vector<std::string> &target, const std::vector<std::string> &source)
		{
			std::vector<uint32_t> indices;
			indices.reserve(source.size());
			for (const std::string &definition : source)
			{
				const auto found = std::ranges::find(target, definition);
				indices.push_back(static_cast<uint32_t>(found - target.begin()));
				if (found == target.end())
					target.push_back(definition);
			}
			return indices;
		};
		const std::vector<uint32_t> objects = map(into.objectDefinitions, from.objectDefinitions);
		const std::vector<uint32_t> polygons = map(into.polygonDefinitions, from.polygonDefinitions);
		const std::vector<uint32_t> networks = map(into.networkDefinitions, from.networkDefinitions);

		const bool hadContent = !into.objects.empty() || !into.polygons.empty() || !into.roads.empty() || into.west != into.east;

		// Filters are dropped: a placement's filter indexes its own tile's sim/filter/aptid properties, which aren't merged
		// (two tiles may number the same airport differently). The merged DSF is read for its placements (a Gateway pack's
		// all belong to its one airport); writing a DSF again assigns filters from the project (ExportSceneryPack).
		for (DsfObjectPlacement object : from.objects)
		{
			if (object.definition >= objects.size())
			{
				++dropped;
				continue;
			}
			object.definition = objects[object.definition];
			object.filter = -1;
			into.objects.push_back(object);
		}
		for (DsfPolygonPlacement polygon : from.polygons)
		{
			if (polygon.definition >= polygons.size())
			{
				++dropped;
				continue;
			}
			polygon.definition = polygons[polygon.definition];
			polygon.filter = -1;
			into.polygons.push_back(std::move(polygon));
		}
		// Junction ids are 1 and up (in a DSF's road pool 0 marks a shape point, and WriteDsf refuses a segment end without
		// one): from's ids move past into's highest, so the two networks don't join at junctions that only share a number,
		// while segments that meet at a junction inside from still meet. An end left at 0 (not set) stays 0.
		uint32_t junctionOffset = 0;
		for (const DsfRoadSegment &road : into.roads)
			junctionOffset = std::max({ junctionOffset, road.startJunction, road.endJunction });
		for (DsfRoadSegment road : from.roads)
		{
			if (road.definition >= networks.size())
			{
				++dropped;
				continue;
			}
			road.definition = networks[road.definition];
			road.startJunction += road.startJunction != 0 ? junctionOffset : 0;
			road.endJunction += road.endJunction != 0 ? junctionOffset : 0;
			road.filter = -1;
			into.roads.push_back(std::move(road));
		}
		for (const auto &property : from.properties)
		{
			if (property.first.starts_with("sim/exclude_") && std::ranges::find(into.properties, property) == into.properties.end())
				into.properties.push_back(property);
		}

		if (!hadContent)
		{
			into.west = from.west;
			into.south = from.south;
			into.east = from.east;
			into.north = from.north;
		}
		else if (from.west != from.east)
		{
			into.west = std::min(into.west, from.west);
			into.south = std::min(into.south, from.south);
			into.east = std::max(into.east, from.east);
			into.north = std::max(into.north, from.north);
		}
		return dropped;
	}

	std::vector<DsfFile> SplitDsfByTile(const DsfFile &dsf, std::vector<std::string> *warnings)
	{
		using TileKey = std::pair<int, int>;	// south, west
		struct Tile
		{
			DsfFile file;
			std::map<uint32_t, uint32_t> objectDefinitions;
			std::map<uint32_t, uint32_t> polygonDefinitions;
			std::map<uint32_t, uint32_t> networkDefinitions;
		};
		std::map<TileKey, Tile> tiles;
		const auto tileOf = [](const double latitude, const double longitude)
		{
			return TileKey{ static_cast<int>(std::floor(latitude)), static_cast<int>(std::floor(longitude)) };
		};
		const auto remap = [](std::map<uint32_t, uint32_t> &map, std::vector<std::string> &names, const std::vector<std::string> &source, const uint32_t definition)
		{
			const auto [it, added] = map.try_emplace(definition, static_cast<uint32_t>(names.size()));
			if (added)
				names.push_back(definition < source.size() ? source[definition] : std::string());
			return it->second;
		};

		for (const DsfObjectPlacement &object : dsf.objects)
		{
			Tile &tile = tiles[tileOf(object.latitude, object.longitude)];
			DsfObjectPlacement copy = object;
			copy.definition = remap(tile.objectDefinitions, tile.file.objectDefinitions, dsf.objectDefinitions, object.definition);
			tile.file.objects.push_back(copy);
		}

		for (const DsfPolygonPlacement &polygon : dsf.polygons)
		{
			if (polygon.windings.empty() || polygon.windings[0].empty())
				continue;
			const DsfPoint &anchor = polygon.windings[0][0];
			const TileKey key = tileOf(anchor.Latitude(), anchor.Longitude());
			bool crosses = false;
			for (const std::vector<DsfPoint> &winding : polygon.windings)
			{
				for (const DsfPoint &point : winding)
					crosses = crosses || tileOf(point.Latitude(), point.Longitude()) != key;
			}
			if (crosses && warnings)
			{
				const std::string name = polygon.definition < dsf.polygonDefinitions.size() ? dsf.polygonDefinitions[polygon.definition] : std::string("a polygon");
				warnings->push_back(name + " crosses a tile edge; it is written to tile " + GetDsfTileName(anchor.Latitude(), anchor.Longitude()) + " whole");
			}
			Tile &tile = tiles[key];
			DsfPolygonPlacement copy = polygon;
			copy.definition = remap(tile.polygonDefinitions, tile.file.polygonDefinitions, dsf.polygonDefinitions, polygon.definition);
			tile.file.polygons.push_back(std::move(copy));
		}

		// Road segments go to the tile of their start junction (junction ids stay as they are: unique in each tile too)
		for (const DsfRoadSegment &road : dsf.roads)
		{
			if (road.points.empty())
				continue;
			const DsfRoadPoint &anchor = road.points.front();
			const TileKey key = tileOf(anchor.latitude, anchor.longitude);
			const bool crosses = std::ranges::any_of(road.points, [&](const DsfRoadPoint &point) { return tileOf(point.latitude, point.longitude) != key; });
			if (crosses && warnings)
			{
				const std::string name = road.definition < dsf.networkDefinitions.size() ? dsf.networkDefinitions[road.definition] : std::string("a road");
				warnings->push_back(name + " segment crosses a tile edge; it is written to tile " + GetDsfTileName(anchor.latitude, anchor.longitude) + " whole");
			}
			Tile &tile = tiles[key];
			DsfRoadSegment copy = road;
			copy.definition = remap(tile.networkDefinitions, tile.file.networkDefinitions, dsf.networkDefinitions, road.definition);
			tile.file.roads.push_back(std::move(copy));
		}

		// Exclusions go to every tile they touch (a tile may hold nothing but exclusions)
		std::vector<std::pair<std::string, std::string>> shared;
		std::vector<std::pair<TileKey, std::pair<std::string, std::string>>> exclusions;
		for (const auto &[key, value] : dsf.properties)
		{
			if (key == "sim/west" || key == "sim/east" || key == "sim/north" || key == "sim/south")
				continue;
			if (!key.starts_with("sim/exclude_"))
			{
				shared.emplace_back(key, value);
				continue;
			}
			double west = 0.0, south = 0.0, east = 0.0, north = 0.0;
			if (!ParseExclusionBounds(value, west, south, east, north))
			{
				if (warnings)
					warnings->push_back(key + " \"" + value + "\" isn't west/south/east/north; it was left out");
				continue;
			}
			for (int lat = static_cast<int>(std::floor(south)); lat <= LastTile(south, north); ++lat)
			{
				for (int lon = static_cast<int>(std::floor(west)); lon <= LastTile(west, east); ++lon)
				{
					tiles.try_emplace(TileKey{ lat, lon });
					exclusions.emplace_back(TileKey{ lat, lon }, std::make_pair(key, value));
				}
			}
		}

		std::vector<DsfFile> out;
		for (auto &[key, tile] : tiles)
		{
			DsfFile &file = tile.file;
			file.south = key.first;
			file.west = key.second;
			file.north = file.south + 1.0;
			file.east = file.west + 1.0;

			// Points stay on the scales they were read from; WriteDsf refuses a tile that lacks something
			file.poolScales = dsf.poolScales;
			file.leftOut = dsf.leftOut;
			if (!dsf.terrainPatches.empty())
				file.leftOut.push_back("terrain patches (" + std::to_string(dsf.terrainPatches.size()) + ")");
			if (!dsf.rasters.empty())
				file.leftOut.push_back("raster layers (" + std::to_string(dsf.rasters.size()) + ")");

			// Bounds after sim/overlay when it leads (WorldEditor's order), else first
			file.properties = shared;
			const std::pair<std::string, std::string> bounds[] = {
				{ "sim/west", std::to_string(key.second) }, { "sim/east", std::to_string(key.second + 1) },
				{ "sim/north", std::to_string(key.first + 1) }, { "sim/south", std::to_string(key.first) } };
			const size_t at = !file.properties.empty() && file.properties[0].first == "sim/overlay" ? 1 : 0;
			file.properties.insert(file.properties.begin() + static_cast<std::ptrdiff_t>(at), std::begin(bounds), std::end(bounds));
			for (const auto &[tileKey, property] : exclusions)
			{
				if (tileKey == key)
					file.properties.push_back(property);
			}
			out.push_back(std::move(file));
		}
		return out;
	}

	std::string GetDsfTileName(const double latitude, const double longitude)
	{
		const int lat = static_cast<int>(std::floor(latitude));
		const int lon = static_cast<int>(std::floor(longitude));
		char buffer[32];
		snprintf(buffer, sizeof(buffer), "%+03d%+04d", lat, lon);
		return buffer;
	}

	std::string GetDsfTileFolderName(const double latitude, const double longitude)
	{
		const int lat = static_cast<int>(std::floor(std::floor(latitude) / 10.0)) * 10;
		const int lon = static_cast<int>(std::floor(std::floor(longitude) / 10.0)) * 10;
		char buffer[32];
		snprintf(buffer, sizeof(buffer), "%+03d%+04d", lat, lon);
		return buffer;
	}

	std::filesystem::path GetDsfTilePath(const std::filesystem::path &packageFolder, const double latitude, const double longitude)
	{
		return packageFolder / "Earth nav data" / GetDsfTileFolderName(latitude, longitude) / (GetDsfTileName(latitude, longitude) + ".dsf");
	}
}

// -------------------------------------------------------
