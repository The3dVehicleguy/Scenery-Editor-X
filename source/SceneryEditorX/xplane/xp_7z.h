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
 * xp_7z.h
 * -------------------------------------------------------
 * Created: 22/10/2026
 * -------------------------------------------------------
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// -------------------------------------------------------

namespace SceneryEditorX::XPlane
{
	/**
	 * 7-zip archives as X-Plane ships its Global Scenery DSF tiles: one file in one folder, compressed with LZMA (or
	 * LZMA2, which tools such as Ortho4XP's 7-zip calls write), the archive header plain or itself LZMA packed. The
	 * decoder follows the LZMA format as Igor Pavlov describes it in the public domain LZMA SDK (lzma-specification.txt);
	 * it is written for SEDX, standard library only.
	 */

	/* @brief The six-byte signature every 7-zip archive starts with. */
	inline constexpr uint8_t SEVEN_ZIP_SIGNATURE[6] = { '7', 'z', 0xBC, 0xAF, 0x27, 0x1C };

	/* @brief True when the bytes start with the 7-zip signature. */
	bool Is7zArchive(const uint8_t *data, size_t size);

	/**
	 * @brief Unpacks the first file of a 7-zip archive held in memory. Coders: LZMA, LZMA2 and copy (one per folder; BCJ
	 * and other filter chains, encryption and multi-volume archives are reported, not decoded). The unpacked bytes are
	 * checked against the archive's CRC32 when it carries one.
	 */
	bool Extract7zFirstFile(const uint8_t *data, size_t size, std::vector<uint8_t> &out, std::string *error = nullptr);

	/**
	 * @brief Unpacks only the first bytes of an archive's first file, reading no more of the archive than that takes: well under a
	 * millisecond for a few kilobytes of a tile that takes half a second to unpack.
	 * @param count How many bytes; out gets fewer when the file is shorter.
	 * @note Damage after those bytes isn't noticed, and there is no CRC for a part of a file.
	 * @return False (with the reason) for what Extract7zFirstFile refuses, and for an archive whose header is packed too: only
	 * unpacking it whole tells more.
	 */
	bool Extract7zFirstFileStart(const std::filesystem::path &file, size_t count, std::vector<uint8_t> &out, std::string *error = nullptr);

	/** @brief What an archive records about a file in it. */
	struct SevenZipFileInfo
	{
		uint64_t size = 0;		// Unpacked
		uint32_t crc = 0;		// CRC-32 of the unpacked bytes
	};

	/**
	 * @brief Looks up the first file's size and CRC-32 in an archive's end header; nothing is unpacked, and nothing but the header checked.
	 * @param info Empty when the archive doesn't say in plain sight: its header is packed too, it has no CRC of the file, or the file
	 * went through more than one coder. Extract7zFirstFile tells then.
	 * @return False (with the reason) for a damaged header or bytes that are no 7-zip archive.
	 */
	bool Read7zFirstFileInfo(const uint8_t *data, size_t size, std::optional<SevenZipFileInfo> &info, std::string *error = nullptr);

	/** @brief The same for a file, of which it reads two small parts: the first 32 bytes and the end header (98 bytes in X-Plane's tiles). */
	bool Read7zFirstFileInfo(const std::filesystem::path &file, std::optional<SevenZipFileInfo> &info, std::string *error = nullptr);

	/** @brief How much of a stream a decoder unpacks. */
	enum class LzmaPart : uint8_t
	{
		Whole,		// All of it: out is as long as the stream unpacks to
		Start		// Its first bytes, as many as out holds. The data may end after the part they take
	};

	/**
	 * @brief Decodes an LZMA stream (as 7-zip stores it: no header, no end marker needed) into out, which must be sized to
	 * the unpacked length, or to the part of it asked for.
	 * @param properties The coder properties: the lc / lp / pb byte, then the dictionary size (4 bytes little-endian).
	 */
	bool DecodeLzma(const uint8_t *properties, size_t propertiesSize, const uint8_t *data, size_t size, uint8_t *out, size_t outSize, std::string *error = nullptr,
		LzmaPart part = LzmaPart::Whole);

	/** @brief Decodes an LZMA2 stream (a chunked LZMA container) into out, sized to the unpacked length or to the part of it asked for. */
	bool DecodeLzma2(const uint8_t *data, size_t size, uint8_t *out, size_t outSize, std::string *error = nullptr, LzmaPart part = LzmaPart::Whole);

	/* @brief CRC-32 (IEEE 802.3, the one zip and 7-zip use). */
	uint32_t Crc32(const uint8_t *data, size_t size, uint32_t crc = 0);
}

// -------------------------------------------------------
