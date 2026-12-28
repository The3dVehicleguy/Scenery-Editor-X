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
 * TileIdentityTests.cpp
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 */
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <SceneryEditorX/filesystem/vfs.h>
#include <SceneryEditorX/project/scenery_project.h>
#include <SceneryEditorX/xplane/xp_7z.h>
#include <SceneryEditorX/xplane/xp_base_mesh.h>
#include <SceneryEditorX/xplane/xp_dsf.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>

// -------------------------------------------------------

using namespace SceneryEditorX;
using namespace SceneryEditorX::ProjectFile;
using namespace SceneryEditorX::XPlane;
namespace fs = std::filesystem;

namespace
{
#include "../xplane_tests/LzmaFixtures.inc"

	using Bytes = std::vector<uint8_t>;

	struct Scratch
	{
		fs::path path;

		Scratch()
		{
			path = fs::temp_directory_path() / ("sedx_tile_tests_" + MakeItemId());
			fs::create_directories(path);
		}

		~Scratch()
		{
			std::error_code ec;
			fs::remove_all(path, ec);
		}
	};

	fs::path WriteBytes(const fs::path &path, const Bytes &bytes)
	{
		fs::create_directories(path.parent_path());
		std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
		return path;
	}

	Bytes ToBytes(const std::string &text) { return { text.begin(), text.end() }; }

	uint32_t CrcOf(const Bytes &bytes) { return Crc32(bytes.data(), bytes.size()); }

	/** @brief "crc32:89abcdef", written another way than the reader does. */
	std::string CrcText(const Bytes &bytes)
	{
		std::string digits;
		for (uint32_t crc = CrcOf(bytes), i = 0; i < 8; ++i, crc >>= 4)
			digits.insert(digits.begin(), "0123456789abcdef"[crc & 15]);
		return "crc32:" + digits;
	}

	// -------------------------------------------------------
	// 7-zip archives

	void PutU32(Bytes &out, const uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(v >> (8 * i))); }
	void PutU64(Bytes &out, const uint64_t v) { for (int i = 0; i < 8; ++i) out.push_back(static_cast<uint8_t>(v >> (8 * i))); }

	/** @brief 7-zip's variable-length number, always in its nine-byte form. */
	void PutNumber(Bytes &out, const uint64_t value)
	{
		out.push_back(0xFF);
		PutU64(out, value);
	}

	void Append(Bytes &out, const Bytes &more) { out.insert(out.end(), more.begin(), more.end()); }

	/**
	 * @brief Compresses bytes as LZMA (lc 3, lp 0, pb 2) from literals alone: longer than what a real encoder makes, but as valid.
	 */
	Bytes PackLzma(const Bytes &bytes)
	{
		Bytes out;
		uint64_t low = 0, pending = 1;
		uint32_t range = 0xFFFFFFFFu;
		uint8_t cache = 0;
		const auto shiftLow = [&]
		{
			if (low < 0xFF000000u || low > 0xFFFFFFFFu)
			{
				for (; pending > 0; --pending, cache = 0xFF)
					out.push_back(static_cast<uint8_t>(cache + (low >> 32)));
				cache = static_cast<uint8_t>(low >> 24);
			}
			++pending;
			low = (low & 0x00FFFFFFu) << 8;
		};
		const auto encode = [&](uint16_t &probability, const uint32_t bit)
		{
			const uint32_t bound = (range >> 11) * probability;
			if (bit == 0)
			{
				range = bound;
				probability = static_cast<uint16_t>(probability + ((2048 - probability) >> 5));
			}
			else
			{
				low += bound;
				range -= bound;
				probability = static_cast<uint16_t>(probability - (probability >> 5));
			}
			for (; range < (1u << 24); range <<= 8)
				shiftLow();
		};

		std::array<uint16_t, 4> isMatch{ 1024, 1024, 1024, 1024 };
		std::vector<uint16_t> literals(0x300 * 8, 1024);
		for (size_t i = 0; i < bytes.size(); ++i)
		{
			encode(isMatch[i & 3], 0);
			uint16_t *probabilities = &literals[0x300u * (i > 0 ? bytes[i - 1] >> 5 : 0)];
			for (uint32_t symbol = 1, bit = 8; bit-- > 0;)
			{
				encode(probabilities[symbol], (bytes[i] >> bit) & 1);
				symbol = (symbol << 1) | ((bytes[i] >> bit) & 1);
			}
		}
		for (int i = 0; i < 5; ++i)
			shiftLow();
		return out;
	}

	/** @brief Bytes as an LZMA2 stream of stored chunks. */
	Bytes PackLzma2(const Bytes &bytes)
	{
		Bytes out;
		for (size_t at = 0; at < bytes.size();)
		{
			const size_t chunk = std::min<size_t>(1000, bytes.size() - at);
			out.insert(out.end(), { static_cast<uint8_t>(at == 0 ? 0x01 : 0x02), static_cast<uint8_t>((chunk - 1) >> 8), static_cast<uint8_t>(chunk - 1) });
			out.insert(out.end(), bytes.begin() + static_cast<std::ptrdiff_t>(at), bytes.begin() + static_cast<std::ptrdiff_t>(at + chunk));
			at += chunk;
		}
		out.push_back(0x00);
		return out;
	}

	enum class Method : uint8_t { Lzma, Lzma2, Copy };
	enum class CrcPlace : uint8_t { File, Folder, None };		// 7-zip gives a single file's CRC with the files, not with their folder

	/** @brief How MakeArchive puts files into an archive; as X-Plane's tiles are, unless told otherwise. */
	struct ArchiveOptions
	{
		Method method = Method::Lzma;
		CrcPlace crc = CrcPlace::File;
		bool packedHeader = false;
		bool filter = false;			// A second coder over the first
		std::vector<Bytes> more = {};	// Files after the first in the same folder
		uint32_t wrongCrc = 0;			// Bits flipped in the CRC recorded
		uint64_t packPosition = 0;		// Where the header says the packed data is
		Bytes folder = {};				// The folder's coders and their unpacked sizes, as written here instead
	};

	/** @brief One packed stream of one folder, up to the end of the folder's own properties. */
	Bytes MakeStreams(const uint64_t packPosition, const uint64_t packedSize, const uint64_t unpackedSize, const Method method, const bool filter, const Bytes &folder = {})
	{
		Bytes out = { 0x06 };
		PutNumber(out, packPosition);
		out.insert(out.end(), { 0x01, 0x09 });
		PutNumber(out, packedSize);
		out.insert(out.end(), { 0x00, 0x07, 0x0B, 0x01, 0x00 });
		if (!folder.empty())
		{
			Append(out, folder);
			return out;
		}
		out.push_back(static_cast<uint8_t>(filter ? 0x02 : 0x01));
		switch (method)
		{
			case Method::Lzma: Append(out, { 0x23, 0x03, 0x01, 0x01, 0x05, 0x5D, 0x00, 0x00, 0x00, 0x01 }); break;
			case Method::Lzma2: Append(out, { 0x21, 0x21, 0x01, 0x18 }); break;
			case Method::Copy: Append(out, { 0x01, 0x00 }); break;
		}
		if (filter)
			Append(out, { 0x04, 0x03, 0x03, 0x01, 0x03, 0x01, 0x00 });		// BCJ x86, bound to the first coder
		out.push_back(0x0C);
		for (int i = 0; i < (filter ? 2 : 1); ++i)
			PutNumber(out, unpackedSize);
		return out;
	}

	Bytes MakeArchive(const Bytes &file, const ArchiveOptions &options = {})
	{
		Bytes all = file;
		for (const Bytes &more : options.more)
			Append(all, more);
		const Bytes packed = options.method == Method::Lzma ? PackLzma(all) : options.method == Method::Lzma2 ? PackLzma2(all) : all;

		Bytes header = { 0x01, 0x04 };
		Append(header, MakeStreams(options.packPosition, packed.size(), all.size(), options.method, options.filter, options.folder));
		if (options.crc == CrcPlace::Folder)
		{
			header.insert(header.end(), { 0x0A, 0x01 });
			PutU32(header, CrcOf(all) ^ options.wrongCrc);
		}
		header.insert(header.end(), { 0x00, 0x08 });
		if (!options.more.empty())
		{
			header.insert(header.end(), { 0x0D, static_cast<uint8_t>(options.more.size() + 1), 0x09 });
			PutNumber(header, file.size());
			for (size_t i = 0; i + 1 < options.more.size(); ++i)
				PutNumber(header, options.more[i].size());
		}
		if (options.crc == CrcPlace::File)
		{
			header.insert(header.end(), { 0x0A, 0x01 });
			PutU32(header, CrcOf(file) ^ options.wrongCrc);
			for (const Bytes &more : options.more)
				PutU32(header, CrcOf(more));
		}
		Append(header, { 0x00, 0x00, 0x05, 0x01, 0x00, 0x00 });		// The list of files, which nobody reads

		Bytes streams = packed;
		if (options.packedHeader)
		{
			Bytes outer = { 0x17 };
			Append(outer, MakeStreams(packed.size(), header.size(), header.size(), Method::Copy, false));
			outer.insert(outer.end(), { 0x0A, 0x01 });
			PutU32(outer, CrcOf(header));
			Append(outer, { 0x00, 0x00 });
			Append(streams, header);
			header = outer;
		}

		Bytes start;
		PutU64(start, streams.size());
		PutU64(start, header.size());
		PutU32(start, CrcOf(header));
		Bytes archive(std::begin(SEVEN_ZIP_SIGNATURE), std::end(SEVEN_ZIP_SIGNATURE));
		archive.insert(archive.end(), { 0x00, 0x04 });
		PutU32(archive, CrcOf(start));
		Append(archive, start);
		Append(archive, streams);
		Append(archive, header);
		return archive;
	}

	// -------------------------------------------------------
	// Tiles

	constexpr const char *TILE = "Earth nav data/+40-130/+47-123.dsf";

	/**
	 * @brief Tile +47-123 as bytes: a base mesh, or an overlay when it has sim/overlay 1.
	 * @param definitions Terrain definitions (a mesh) or object definitions (an overlay): what makes a tile long.
	 * @param zones Exclusion zones in the properties, as a large airport has them.
	 */
	Bytes MakeTile(const bool overlay, const int definitions = 1, const int zones = 0)
	{
		DsfFile dsf;
		dsf.properties = { { "sim/planet", "earth" }, { "sim/west", "-123" }, { "sim/east", "-122" }, { "sim/north", "48" }, { "sim/south", "47" } };
		for (int i = 0; i < zones; ++i)
			dsf.properties.emplace_back("sim/exclude_obj", "-122.5/47.25/-122.25/47.5");
		if (overlay)
			dsf.properties.emplace_back("sim/overlay", "1");
		for (int i = 0; i < definitions; ++i)
			(overlay ? dsf.objectDefinitions : dsf.terrainDefinitions).push_back("lib/art" + std::to_string(i * 7919) + (overlay ? ".obj" : ".ter"));
		if (overlay)
		{
			DsfObjectPlacement object;
			object.longitude = -122.5;
			object.latitude = 47.5;
			dsf.objects = { object };
		}
		else
		{
			DsfTerrainPatch patch;
			patch.planes = 5;
			patch.points = { -122.5, 47.5, 120.0, 0.0, 0.0, -122.375, 47.5, 120.0, 0.0, 0.0, -122.375, 47.625, 120.0, 0.0, 0.0 };
			patch.indices = { 0, 1, 2 };
			dsf.terrainPatches = { patch };
		}
		Bytes bytes;
		std::string error;
		REQUIRE(WriteDsf(dsf, bytes, &error));
		return bytes;
	}

	/** @brief A tile's atoms, each with its id and size, without what comes before and after them. */
	std::vector<Bytes> GetAtoms(const Bytes &tile)
	{
		std::vector<Bytes> atoms;
		for (size_t at = 12; at + 8 <= tile.size() - 16;)
		{
			const size_t size = tile[at + 4] | (static_cast<size_t>(tile[at + 5]) << 8) | (static_cast<size_t>(tile[at + 6]) << 16);
			REQUIRE(size >= 8);
			REQUIRE(size <= tile.size() - 16 - at);
			atoms.emplace_back(tile.begin() + static_cast<std::ptrdiff_t>(at), tile.begin() + static_cast<std::ptrdiff_t>(at + size));
			at += size;
		}
		return atoms;
	}

	/** @brief The tile with these atoms, its footer right. */
	Bytes JoinAtoms(const Bytes &tile, const std::vector<Bytes> &atoms)
	{
		Bytes joined(tile.begin(), tile.begin() + 12);
		for (const Bytes &atom : atoms)
			Append(joined, atom);
		const auto md5 = Md5(joined.data(), joined.size());
		joined.insert(joined.end(), md5.begin(), md5.end());
		return joined;
	}

	/** @brief What reading a whole tile says about it. */
	bool IsOverlayByWholeRead(const fs::path &file, bool &overlay, std::string &error)
	{
		DsfReadOptions options;
		options.overlays = false;
		DsfFile dsf;
		if (!LoadDsf(file, dsf, options, &error))
			return false;
		overlay = dsf.IsOverlay();
		return true;
	}

	/** @brief The text the LZMA fixtures hold (TerrainTests.cpp packed it). */
	Bytes LzmaSample()
	{
		std::string text;
		char line[128];
		for (int i = 0; i < 300; ++i)
		{
			std::snprintf(line, sizeof(line), "TERRAIN %d lib/g10/terrain10/urban_tmp_wet%d.ter %s\n", i, i % 13, std::string(static_cast<size_t>(i % 7), 'x').c_str());
			text += line;
		}
		return ToBytes(text);
	}
}

// -------------------------------------------------------

TEST_CASE("A stream decodes as far as asked, wherever that ends", "[tile-identity][7z]")
{
	const Bytes expected = LzmaSample();
	const uint8_t properties[5] = { 0x5D, 0x00, 0x00, 0x01, 0x00 };
	const bool second = GENERATE(false, true);
	const Bytes packed = second ? Bytes(std::begin(LZMA2_SAMPLE), std::end(LZMA2_SAMPLE)) : Bytes(std::begin(LZMA1_SAMPLE), std::end(LZMA1_SAMPLE));
	std::string error;
	const auto decode = [&](Bytes &out, const size_t outSize, const size_t packedSize, const LzmaPart part)
	{
		return second ? DecodeLzma2(packed.data(), packedSize, out.data(), outSize, &error, part) :
						DecodeLzma(properties, sizeof(properties), packed.data(), packedSize, out.data(), outSize, &error, part);
	};
	INFO((second ? "LZMA2" : "LZMA"));

	// The text repeats itself a lot: nearly every end lies inside a match
	size_t refusedWhole = 0, wrong = 0;
	for (size_t size = 1; size <= expected.size(); size += size < 700 ? 1 : 101)
	{
		Bytes out(size + 300, 0xAB);
		if (!decode(out, size, packed.size(), LzmaPart::Start) || !std::equal(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(size), expected.begin()) ||
			!std::all_of(out.begin() + static_cast<std::ptrdiff_t>(size), out.end(), [](const uint8_t byte) { return byte == 0xAB; }))
			++wrong;
		refusedWhole += !decode(out, size, packed.size(), LzmaPart::Whole);
	}
	CHECK(wrong == 0);
	CHECK(refusedWhole > 500);		// A match past the recorded size is still an error where the size is the whole stream's

	// The data may stop too, but not before the bytes asked for
	Bytes out(expected.size());
	CHECK(decode(out, 60, 100, LzmaPart::Start));
	CHECK(std::equal(out.begin(), out.begin() + 60, expected.begin()));
	CHECK_FALSE(decode(out, 5000, 100, LzmaPart::Start));
	CHECK(decode(out, expected.size(), packed.size(), LzmaPart::Start));
	CHECK(out == expected);
	CHECK(decode(out, expected.size(), packed.size(), LzmaPart::Whole));
	CHECK_FALSE(decode(out, expected.size(), 100, LzmaPart::Whole));
}

TEST_CASE("The start of an LZMA2 stream may end in any chunk", "[tile-identity][7z]")
{
	const Bytes stored = { 0x01, 0x00, 0x02, 'a', 'b', 'c', 0x02, 0x00, 0x01, 'd', 'e', 0x00 };
	const std::string text = "abcde";
	std::string error;
	for (size_t size = 1; size <= text.size(); ++size)
	{
		std::string out(size, '?');
		CHECK(DecodeLzma2(stored.data(), stored.size(), reinterpret_cast<uint8_t *>(out.data()), out.size(), &error, LzmaPart::Start));
		CHECK(out == text.substr(0, size));
	}
	std::string out(4, '?');
	CHECK(DecodeLzma2(stored.data(), 10, reinterpret_cast<uint8_t *>(out.data()), out.size(), &error, LzmaPart::Start));		// Up to the d
	CHECK(out == "abcd");
	CHECK_FALSE(DecodeLzma2(stored.data(), 9, reinterpret_cast<uint8_t *>(out.data()), out.size(), &error, LzmaPart::Start));
	out.assign(6, '?');
	CHECK_FALSE(DecodeLzma2(stored.data(), stored.size(), reinterpret_cast<uint8_t *>(out.data()), out.size(), &error, LzmaPart::Start));	// It has five
}

TEST_CASE("The CRC-32 is the same in one piece and in several", "[tile-identity][7z]")
{
	const Bytes sample = LzmaSample();
	CHECK(Crc32(reinterpret_cast<const uint8_t *>("123456789"), 9) == 0xCBF43926u);		// The standard check value
	CHECK(Crc32(sample.data(), 0) == 0);
	uint32_t byByte = 0;
	for (size_t size = 1; size <= 200; ++size)
	{
		byByte = Crc32(&sample[size - 1], 1, byByte);
		CHECK(Crc32(sample.data(), size) == byByte);
		CHECK(Crc32(sample.data() + size, sample.size() - size, byByte) == CrcOf(sample));
	}
}

TEST_CASE("An archive's end header tells the size and CRC of its first file", "[tile-identity][7z]")
{
	const Scratch scratch;
	const Bytes tile = MakeTile(false, 300), other = ToBytes("another file"), third = ToBytes("and one more");
	std::string error;
	std::optional<SevenZipFileInfo> info;
	const auto read = [&](const Bytes &archive)
	{
		// From memory and from a file, which must agree
		std::string fileError;
		std::optional<SevenZipFileInfo> fromFile;
		const bool ok = Read7zFirstFileInfo(archive.data(), archive.size(), info, &error);
		CHECK(Read7zFirstFileInfo(WriteBytes(scratch.path / "archive.7z", archive), fromFile, &fileError) == ok);
		CHECK(info.has_value() == fromFile.has_value());
		CHECK((!info || (info->size == fromFile->size && info->crc == fromFile->crc)));
		CHECK((ok || error == fileError));
		return ok;
	};
	const auto tells = [&](const Bytes &archive) { return read(archive) && info && info->size == tile.size() && info->crc == CrcOf(tile); };

	for (const Method method : { Method::Lzma, Method::Lzma2, Method::Copy })
	{
		CHECK(tells(MakeArchive(tile, { .method = method })));
		CHECK(tells(MakeArchive(tile, { .method = method, .crc = CrcPlace::Folder })));
		CHECK(tells(MakeArchive(tile, { .method = method, .more = { other, third } })));
	}

	// Sound archives that don't say, which is no error
	for (const ArchiveOptions &options : { ArchiveOptions{ .packedHeader = true }, ArchiveOptions{ .crc = CrcPlace::None }, ArchiveOptions{ .filter = true },
										   ArchiveOptions{ .crc = CrcPlace::Folder, .more = { other } } })		// That CRC is of both files together
	{
		error.clear();
		CHECK(read(MakeArchive(tile, options)));
		CHECK_FALSE(info);
		CHECK(error.empty());
	}

	CHECK_FALSE(read(tile));
	CHECK(error == "Not a 7-zip archive");
	CHECK_FALSE(read({}));
	CHECK_FALSE(Read7zFirstFileInfo(scratch.path / "missing.7z", info, &error));
	CHECK_FALSE(Read7zFirstFileInfo(scratch.path, info, &error));		// A folder
}

TEST_CASE("A damaged archive header is refused, whatever it says", "[tile-identity][7z]")
{
	const Bytes tile = MakeTile(false), archive = MakeArchive(tile);
	std::optional<SevenZipFileInfo> info;
	for (size_t size = 0; size < archive.size(); ++size)
	{
		const Bytes cut(archive.begin(), archive.begin() + static_cast<std::ptrdiff_t>(size));	// Its own memory: reading past it shows
		if (Read7zFirstFileInfo(cut.data(), cut.size(), info))
			FAIL_CHECK("taken at " << size << " of " << archive.size() << " bytes");
	}

	// Any byte of the headers changed: refused, or one that doesn't matter (the start header's own CRC and the minor version)
	size_t header = 0;
	for (size_t i = 0; i < 8; ++i)
		header |= static_cast<size_t>(archive[12 + i]) << (8 * i);
	header += 32;
	const Scratch scratch;
	size_t taken = 0;
	for (size_t at = 0; at < archive.size(); at = at == 31 ? header : at + 1)
	{
		Bytes changed = archive;
		changed[at] ^= 0x11;
		std::optional<SevenZipFileInfo> fromFile;
		const bool ok = Read7zFirstFileInfo(changed.data(), changed.size(), info);
		CHECK(Read7zFirstFileInfo(WriteBytes(scratch.path / "archive.7z", changed), fromFile) == ok);
		if (ok)
		{
			++taken;
			CHECK((info && info->size == tile.size() && info->crc == CrcOf(tile)));
		}
	}
	CHECK(taken == 5);

	// Changes the CRC doesn't give away: any answer will do, as long as nothing is read outside the header
	size_t answers = 0;
	for (size_t at = header; at < archive.size(); ++at)
	{
		for (const int value : { 0x00, 0x01, 0x0A, 0x7F, 0x80, 0xFE, 0xFF })
		{
			Bytes changed = archive;
			changed[at] = static_cast<uint8_t>(value);
			const uint32_t crc = Crc32(changed.data() + header, changed.size() - header);
			for (size_t i = 0; i < 4; ++i)
				changed[28 + i] = static_cast<uint8_t>(crc >> (8 * i));
			answers += Read7zFirstFileInfo(changed.data(), changed.size(), info);
		}
	}
	CHECK(answers > 0);

	// A place for the end header that is past the file, or wraps around
	for (const uint64_t place : { static_cast<uint64_t>(archive.size()), std::numeric_limits<uint64_t>::max(), std::numeric_limits<uint64_t>::max() - 31 })
	{
		for (const size_t field : { size_t{ 12 }, size_t{ 20 } })
		{
			Bytes changed = archive;
			for (size_t i = 0; i < 8; ++i)
				changed[field + i] = static_cast<uint8_t>(place >> (8 * i));
			std::string error;
			CHECK_FALSE(Read7zFirstFileInfo(changed.data(), changed.size(), info, &error));
			CHECK(error.find("truncated") != std::string::npos);
		}
	}

	// The same for the place of the packed data
	for (const uint64_t place : { static_cast<uint64_t>(archive.size()), std::numeric_limits<uint64_t>::max(), std::numeric_limits<uint64_t>::max() - 31 })
	{
		const Bytes changed = MakeArchive(tile, { .method = Method::Copy, .packPosition = place });
		Bytes out;
		std::string error;
		CHECK_FALSE(Extract7zFirstFile(changed.data(), changed.size(), out, &error));
		CHECK(error == "The 7-zip archive is truncated");
		CHECK_FALSE(Extract7zFirstFileStart(WriteBytes(scratch.path / "archive.7z", changed), 100, out, &error));
		CHECK(error == "The 7-zip archive is truncated");
	}
}

TEST_CASE("Only one coder with one stream in and out is unpacked", "[tile-identity][7z]")
{
	const Bytes tile = MakeTile(false);
	const Scratch scratch;
	const auto refuses = [&](const Bytes &folder, const std::string &reason)
	{
		const Bytes archive = MakeArchive(tile, { .method = Method::Copy, .folder = folder });
		Bytes out;
		std::string error;
		CHECK_FALSE(Extract7zFirstFile(archive.data(), archive.size(), out, &error));
		CHECK(error == reason);
		CHECK_FALSE(Extract7zFirstFileStart(WriteBytes(scratch.path / "archive.7z", archive), 100, out, &error));
		CHECK(error == reason);
		std::optional<SevenZipFileInfo> info;
		Read7zFirstFileInfo(archive.data(), archive.size(), info);
		CHECK_FALSE(info);
	};

	// Two coders whose stream counts add up to one each, past the largest number
	Bytes wraps = { 0x02 };
	for (const uint64_t count : { std::numeric_limits<uint64_t>::max(), uint64_t{ 2 } })
	{
		Append(wraps, { 0x11, 0x00 });
		PutNumber(wraps, count);
		PutNumber(wraps, count);
	}
	wraps.push_back(0x0C);
	PutNumber(wraps, tile.size());
	refuses(wraps, "Corrupt 7-zip folder");

	// One coder with two streams in and two out, one of them bound to the other: which size is the file's isn't said
	Bytes two = { 0x01, 0x11, 0x00 };
	PutNumber(two, 2);
	PutNumber(two, 2);
	Append(two, { 0x00, 0x01, 0x0C });
	PutNumber(two, 100);
	PutNumber(two, tile.size());
	refuses(two, "7-zip filter chains (BCJ, encryption) aren't supported");
}

TEST_CASE("Unpacking checks the CRC of the file, wherever the archive has it", "[tile-identity][7z]")
{
	const Bytes tile = MakeTile(false, 50), other = ToBytes("another file");
	const CrcPlace place = GENERATE(CrcPlace::File, CrcPlace::Folder);
	const Method method = GENERATE(Method::Lzma, Method::Lzma2, Method::Copy);
	Bytes out;
	std::string error;
	const Bytes good = MakeArchive(tile, { .method = method, .crc = place });
	REQUIRE(Extract7zFirstFile(good.data(), good.size(), out, &error));
	CHECK(out == tile);
	const Bytes bad = MakeArchive(tile, { .method = method, .crc = place, .wrongCrc = 1 });
	CHECK_FALSE(Extract7zFirstFile(bad.data(), bad.size(), out, &error));
	CHECK(error == "The 7-zip archive fails its CRC check");
	const Bytes two = MakeArchive(tile, { .method = method, .crc = place, .more = { other } });
	REQUIRE(Extract7zFirstFile(two.data(), two.size(), out, &error));
	CHECK(out == tile);
}

TEST_CASE("The start of an archive's first file is read without the rest", "[tile-identity][7z]")
{
	const Scratch scratch;
	const Bytes tile = MakeTile(false, 2000);
	const Method method = GENERATE(Method::Lzma, Method::Lzma2, Method::Copy);
	Bytes archive = MakeArchive(tile, { .method = method }), start;
	const fs::path file = scratch.path / "archive.7z";
	WriteBytes(file, archive);
	std::string error;
	for (const size_t count : { size_t{ 0 }, size_t{ 1 }, size_t{ 20 }, size_t{ 999 }, size_t{ 1000 }, size_t{ 1001 }, size_t{ 4096 }, tile.size(), tile.size() + 1, size_t{ 1 } << 40 })
	{
		INFO(count << " " << error);
		REQUIRE(Extract7zFirstFileStart(file, count, start, &error));
		CHECK(start == Bytes(tile.begin(), tile.begin() + static_cast<std::ptrdiff_t>(std::min(count, tile.size()))));
	}

	// What comes later in the archive doesn't matter to it
	std::fill(archive.begin() + 32 + 8192, archive.begin() + 32 + 12000, static_cast<uint8_t>(0));
	WriteBytes(file, archive);
	REQUIRE(Extract7zFirstFileStart(file, 4096, start, &error));
	CHECK(std::equal(start.begin(), start.end(), tile.begin()));
	CHECK_FALSE(Extract7zFirstFile(archive.data(), archive.size(), start, &error));

	archive.resize(archive.size() - 1);
	CHECK_FALSE(Extract7zFirstFileStart(WriteBytes(file, archive), 4096, start, &error));
	CHECK(start.empty());
	CHECK_FALSE(Extract7zFirstFileStart(WriteBytes(file, tile), 4096, start, &error));
	CHECK_FALSE(Extract7zFirstFileStart(scratch.path / "missing.7z", 4096, start, &error));
	CHECK_FALSE(Extract7zFirstFileStart(WriteBytes(file, MakeArchive(tile, { .packedHeader = true })), 4096, start, &error));
}

// -------------------------------------------------------

TEST_CASE("A tile's identity is the size and checksum of its DSF", "[tile-identity]")
{
	const Scratch scratch;
	const Bytes tile = MakeTile(false, 300);
	const fs::path file = scratch.path / TILE;
	std::string error;
	const auto read = [&](const Bytes &bytes)
	{
		TileIdentity identity;
		INFO(error);
		REQUIRE(ReadTileIdentity(WriteBytes(file, bytes), identity, &error));
		return identity;
	};

	const TileIdentity plain = read(tile);
	const auto md5 = Md5(tile.data(), tile.size() - 16);
	std::string digits;
	for (const uint8_t byte : md5)
	{
		digits += "0123456789abcdef"[byte >> 4];
		digits += "0123456789abcdef"[byte & 15];
	}
	CHECK(plain.size == tile.size());
	CHECK(plain.checksum == "md5:" + digits);

	const TileIdentity packed = { tile.size(), CrcText(tile) };
	CHECK(read(MakeArchive(tile)) == packed);
	CHECK(read(MakeArchive(tile, { .crc = CrcPlace::Folder })) == packed);
	CHECK(read(MakeArchive(tile, { .method = Method::Lzma2 })) == packed);
	CHECK(read(MakeArchive(tile, { .packedHeader = true })) == packed);		// Unpacked for it: the same all the same
	CHECK(read(MakeArchive(tile, { .crc = CrcPlace::None })) == packed);
	CHECK(packed != plain);

	// Another version of the tile
	const Bytes edited = MakeTile(false, 301);
	CHECK(read(edited) != plain);
	CHECK(read(MakeArchive(edited)) != packed);
	CHECK(TileIdentity{ packed.size + 1, packed.checksum } != packed);
	CHECK(read({ tile }) == plain);

	// Every digit of a small CRC is there
	CHECK(read(MakeArchive(tile, { .wrongCrc = CrcOf(tile) ^ 0xABCu })).checksum == "crc32:00000abc");

	// Spelled as another system would
	WriteBytes(file, tile);
	TileIdentity identity;
	REQUIRE(ReadTileIdentity(scratch.path / "earth NAV data" / "+40-130" / "+47-123.DSF", identity, &error));
	CHECK(identity == plain);
}

TEST_CASE("Files without an identity are refused", "[tile-identity]")
{
	const Scratch scratch;
	const Bytes tile = MakeTile(false);
	const fs::path file = scratch.path / TILE;
	const TileIdentity before = { 7, "md5:before" };
	TileIdentity identity = before;
	std::string error;
	const auto refused = [&](const Bytes &bytes)
	{
		error.clear();
		const bool ok = ReadTileIdentity(WriteBytes(file, bytes), identity, &error);
		CHECK(identity == before);
		return ok ? "taken" : error;
	};
	Bytes archive = MakeArchive(tile);

	CHECK(refused(ToBytes("A text file, which is no tile but long enough for one")) == "+47-123.dsf: Not a DSF file (bad signature)");
	CHECK(refused(ToBytes("XPLNEDSF")) == "+47-123.dsf: Not a DSF file (too small)");
	CHECK(refused({}) == "+47-123.dsf: Not a DSF file (too small)");
	CHECK(refused(ToBytes("7z\xBC\xAF\x27\x1C")) == "+47-123.dsf: The compressed DSF can't be unpacked: Not a 7-zip archive");
	CHECK(refused(MakeArchive(tile, { .filter = true })).find("filter chains") != std::string::npos);
	CHECK(refused(MakeArchive(tile, { .crc = CrcPlace::Folder, .packedHeader = true, .wrongCrc = 1 })).find("CRC") != std::string::npos);
	archive.pop_back();
	CHECK(refused(archive).find("truncated") != std::string::npos);

	CHECK_FALSE(ReadTileIdentity(scratch.path / "missing.dsf", identity, &error));
	CHECK(error.find("Could not open") != std::string::npos);
	CHECK_FALSE(ReadTileIdentity(scratch.path, identity, &error));
	CHECK_FALSE(ReadTileIdentity(scratch.path, identity));
	CHECK(identity == before);
}

// -------------------------------------------------------

TEST_CASE("Whether a tile is an overlay shows at its start", "[tile-identity]")
{
	const Scratch scratch;
	const fs::path file = scratch.path / TILE;
	const bool overlay = GENERATE(false, true);
	const int zones = GENERATE(0, 400);		// 400 take 17 KB of properties: far more than is unpacked at first
	const Bytes tile = MakeTile(overlay, 800, zones);
	const std::vector<Bytes> files = { tile, MakeArchive(tile), MakeArchive(tile, { .method = Method::Lzma2 }), MakeArchive(tile, { .method = Method::Copy }),
									   MakeArchive(tile, { .packedHeader = true }), MakeArchive(tile, { .crc = CrcPlace::None, .more = { tile } }) };
	for (size_t i = 0; i < files.size(); ++i)
	{
		INFO("file " << i << ", " << zones << " zones");
		bool found = !overlay;
		std::string error;
		CHECK(ReadIsOverlay(WriteBytes(file, files[i]), found, &error));
		CHECK(found == overlay);
		CHECK(error.empty());
	}
}

TEST_CASE("A tile that doesn't start with its properties is read whole", "[tile-identity]")
{
	const Scratch scratch;
	const bool overlay = GENERATE(false, true);
	const Bytes tile = MakeTile(overlay);
	std::vector<Bytes> atoms = GetAtoms(tile);
	REQUIRE(atoms.size() > 2);
	REQUIRE(JoinAtoms(tile, atoms) == tile);
	std::swap(atoms[0], atoms[1]);
	const Bytes moved = JoinAtoms(tile, atoms);
	for (const Bytes &bytes : { moved, MakeArchive(moved) })
	{
		bool found = !overlay;
		CHECK(ReadIsOverlay(WriteBytes(scratch.path / TILE, bytes), found));
		CHECK(found == overlay);
	}
}

TEST_CASE("Damage at the start of a tile is reported as by reading all of it", "[tile-identity]")
{
	const Scratch scratch;
	const fs::path file = scratch.path / TILE;
	const Bytes tile = MakeTile(true);
	const auto same = [&](const Bytes &bytes)
	{
		WriteBytes(file, bytes);
		bool quick = false, whole = false;
		std::string quickError, wholeError;
		const bool quickOk = ReadIsOverlay(file, quick, &quickError), wholeOk = IsOverlayByWholeRead(file, whole, wholeError);
		return quickOk == wholeOk && quick == whole && quickError == wholeError;
	};

	// A plain tile cut short, at every length
	size_t refused = 0;
	for (size_t size = 0; size < tile.size(); ++size)
	{
		const Bytes cut(tile.begin(), tile.begin() + static_cast<std::ptrdiff_t>(size));
		if (!same(cut))
			FAIL_CHECK("cut at " << size << " of " << tile.size());
		bool found = false;
		refused += !ReadIsOverlay(file, found);
	}
	CHECK(refused > tile.size() / 2);

	// Any byte changed up to the end of the first atom, whose size is at 16
	const size_t headEnd = 12 + (tile[16] | (static_cast<size_t>(tile[17]) << 8));
	REQUIRE(headEnd < tile.size());
	for (size_t at = 0; at < headEnd; ++at)
	{
		Bytes changed = tile;
		changed[at] ^= at % 2 == 0 ? 0x01 : 0x80;
		if (!same(changed))
			FAIL_CHECK("byte " << at << " changed");
	}

	// A compressed one: cut short, with a damaged start, and not a DSF inside
	const Bytes archive = MakeArchive(tile);
	for (const size_t size : { size_t{ 5 }, size_t{ 6 }, size_t{ 31 }, size_t{ 32 }, size_t{ 40 }, archive.size() / 2, archive.size() - 1 })
	{
		CHECK(same(Bytes(archive.begin(), archive.begin() + static_cast<std::ptrdiff_t>(size))));
		bool found = false;
		CHECK_FALSE(ReadIsOverlay(file, found));
	}
	Bytes damaged = archive;
	damaged[32] = 1;		// An LZMA stream starts with a zero
	CHECK(same(damaged));
	CHECK(same(MakeArchive(ToBytes("Some text that is no DSF, packed as if it were one"))));
	CHECK(same(MakeArchive(tile, { .filter = true })));
	bool found = false;
	std::string error;
	CHECK_FALSE(ReadIsOverlay(scratch.path / "missing.dsf", found, &error));
	CHECK(error.find("Could not open") != std::string::npos);
}

TEST_CASE("Damage further into a tile is left to those who read it", "[tile-identity]")
{
	const Scratch scratch;
	const fs::path file = scratch.path / TILE;
	const bool overlay = GENERATE(false, true);
	const Bytes tile = MakeTile(overlay, 3000);
	Bytes archive = MakeArchive(tile);
	std::fill(archive.begin() + 32 + 9000, archive.begin() + 32 + 9100, static_cast<uint8_t>(0xFF));
	WriteBytes(file, archive);

	bool found = !overlay;
	CHECK(ReadIsOverlay(file, found));
	CHECK(found == overlay);
	DsfFile dsf;
	std::string error;
	CHECK_FALSE(LoadDsf(file, dsf, &error));
	CHECK(error.find("can't be unpacked") != std::string::npos);

	// A plain one whose geometry is garbage, which only those notice who read as far as that
	std::vector<Bytes> atoms = GetAtoms(tile);
	const auto geometry = std::ranges::find_if(atoms, [](const Bytes &atom) { return std::equal(atom.begin(), atom.begin() + 4, "DOEG"); });
	REQUIRE(geometry != atoms.end());
	REQUIRE(geometry->size() > 16);
	std::fill(geometry->begin() + 8, geometry->end(), static_cast<uint8_t>(0xFF));
	WriteBytes(file, JoinAtoms(tile, atoms));
	found = !overlay;
	CHECK(ReadIsOverlay(file, found));
	CHECK(found == overlay);
	CHECK_FALSE(LoadDsf(file, dsf));
}

// -------------------------------------------------------

TEST_CASE("The base mesh is looked for below several packs", "[tile-identity][mesh-pack]")
{
	const Scratch scratch;
	std::vector<LibraryPackage> packages;
	const auto add = [&](const std::string &name, const Bytes &tile)
	{
		LibraryPackage package;
		package.name = name;
		package.path = scratch.path / name;
		package.source = PackageSource::CustomScenery;
		package.priority = static_cast<int>(packages.size());
		packages.push_back(package);
		WriteBytes(package.path / TILE, tile);
	};
	const Bytes mesh = MakeTile(false);
	add("First", MakeArchive(mesh));
	add("Airport", MakeTile(true));
	add("Second", mesh);
	add("Third", MakeArchive(mesh, { .packedHeader = true }));
	const auto pack = [&](const char *name) { return scratch.path / name; };

	fs::path file;
	std::string error;
	const auto find = [&](const auto &except) { return FindBaseMesh(packages, 47, -123, except, file, &error) ? VFS::ToUtf8(GetTilePack(file).filename()) : error; };
	const std::vector<fs::path> none;
	CHECK(find(none) == "First");
	CHECK(find(fs::path()) == "First");
	CHECK(find(std::vector<fs::path>{ {}, {} }) == "First");
	CHECK(find(pack("First")) == "Second");
	CHECK(find(std::vector<fs::path>{ pack("Second") }) == "First");
	CHECK(find(std::vector<fs::path>{ pack("Second"), pack("First") }) == "Third");
	CHECK(find(std::vector<fs::path>{ {}, pack("First") / "", pack("Elsewhere"), pack("Second") }) == "Third");
	CHECK(find(std::vector<fs::path>{ pack("First"), pack("Second"), pack("Third") }) == "No scenery pack has terrain for the tile +47-123");

	// One that can't be read is an error, not a reason to take the next one, unless it is passed over
	Bytes cut = mesh;
	cut.resize(cut.size() - 40);
	WriteBytes(pack("First") / TILE, cut);
	CHECK(find(none).find("Can't tell which terrain X-Plane draws") == 0);
	CHECK(find(pack("First")) == "Second");
	Bytes archive = MakeArchive(mesh);
	archive.resize(archive.size() - 1);
	WriteBytes(pack("First") / TILE, archive);
	CHECK(find(none).find("Can't tell which terrain X-Plane draws") == 0);
	CHECK(find(std::vector<fs::path>{ pack("Third") }).find("can't be read") != std::string::npos);
}

TEST_CASE("X-Plane's tiles say in their archives what they unpack to", "[tile-identity][xplane-install]")
{
	std::ifstream list(VFS::GetXPlaneInstallList(12));
	std::string line;
	size_t checked = 0;
	while (std::getline(list, line))
	{
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		const fs::path tiles = VFS::FromUtf8(line) / "Global Scenery" / "X-Plane 12 Global Scenery" / "Earth nav data";
		for (const char *name : { "+40-130/+47-123.dsf", "+40-080/+41-073.dsf" })
		{
			std::error_code ec;
			if (line.empty() || !fs::exists(tiles / name, ec))
				continue;
			INFO(name);
			std::string error;
			std::optional<SevenZipFileInfo> info;
			REQUIRE(Read7zFirstFileInfo(tiles / name, info, &error));
			REQUIRE(info);
			std::string bytes;
			Bytes dsf;
			REQUIRE(VFS::ReadFile(tiles / name, bytes, &error));
			REQUIRE(Extract7zFirstFile(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size(), dsf, &error));
			TileIdentity identity;
			REQUIRE(ReadTileIdentity(tiles / name, identity, &error));
			CHECK(identity == TileIdentity{ dsf.size(), CrcText(dsf) });
			bool overlay = true;
			CHECK(ReadIsOverlay(tiles / name, overlay, &error));
			CHECK_FALSE(overlay);
			++checked;
		}
	}
	if (checked == 0)
		WARN("No X-Plane 12 Global Scenery found: skipped");
}

// -------------------------------------------------------
