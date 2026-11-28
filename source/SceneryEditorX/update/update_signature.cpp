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
 * update_signature.cpp
 * -------------------------------------------------------
 * Created: 28/11/2026
 * -------------------------------------------------------
 */
#include "update_signature.h"
#include "update_release.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <SceneryEditorX/utils/sha256.h>
#include <monocypher-ed25519.h>

// -------------------------------------------------------

namespace SceneryEditorX::Update
{
	namespace
	{
		constexpr std::string_view ARMOR_BEGIN = "-----BEGIN SSH SIGNATURE-----";
		constexpr std::string_view ARMOR_END = "-----END SSH SIGNATURE-----";
		constexpr std::string_view SSHSIG_MAGIC = "SSHSIG";
		constexpr std::string_view KEY_TYPE = "ssh-ed25519";
		constexpr std::size_t MAX_SIGNATURE_TEXT = 16 << 10;	// An Ed25519 signature's armor is under 400 bytes

		bool IsSpace(const char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

		int Base64Value(const char c)
		{
			if (c >= 'A' && c <= 'Z') return c - 'A';
			if (c >= 'a' && c <= 'z') return c - 'a' + 26;
			if (c >= '0' && c <= '9') return c - '0' + 52;
			if (c == '+') return 62;
			if (c == '/') return 63;
			return -1;
		}

		/**
		 * @brief Strict base64 (RFC 4648: '=' padding, bits past the data zero), whitespace between characters
		 * ignored. nullopt for anything else.
		 */
		std::optional<std::vector<std::uint8_t>> DecodeBase64(const std::string_view text)
		{
			std::string chars;
			chars.reserve(text.size());
			for (const char c : text)
				if (!IsSpace(c))
					chars.push_back(c);
			if (chars.empty() || chars.size() % 4 != 0)
				return std::nullopt;
			std::size_t padding = 0;
			if (chars.back() == '=')
				padding = chars[chars.size() - 2] == '=' ? 2 : 1;
			std::vector<std::uint8_t> out;
			out.reserve(chars.size() / 4 * 3);
			for (std::size_t i = 0; i < chars.size(); i += 4)
			{
				const bool last = i + 4 == chars.size();
				const std::size_t data = last ? 4 - padding : 4;	// Characters of this group that carry data
				std::uint32_t group = 0;
				for (std::size_t j = 0; j < 4; ++j)
				{
					const char c = chars[i + j];
					int value = 0;
					if (j >= data)
					{
						if (c != '=')
							return std::nullopt;
					}
					else if ((value = Base64Value(c)) < 0)
						return std::nullopt;	// '=' inside the data, or not a base64 character
					group = group << 6 | static_cast<std::uint32_t>(value);
				}
				if ((padding == 1 && last && (group & 0xFF) != 0) || (padding == 2 && last && (group & 0xFFFF) != 0))
					return std::nullopt;
				out.push_back(static_cast<std::uint8_t>(group >> 16));
				if (data > 2)
					out.push_back(static_cast<std::uint8_t>(group >> 8));
				if (data > 3)
					out.push_back(static_cast<std::uint8_t>(group));
			}
			return out;
		}

		/* @brief Reads the SSH wire format (RFC 4251): uint32 and length-prefixed strings, never past the end. */
		class WireReader
		{
		public:
			explicit WireReader(std::span<const std::uint8_t> data) : m_Data(data) {}

			bool Raw(const std::size_t size, std::span<const std::uint8_t> &out)
			{
				if (m_Data.size() - m_Offset < size)
					return false;
				out = m_Data.subspan(m_Offset, size);
				m_Offset += size;
				return true;
			}

			bool U32(std::uint32_t &value)
			{
				std::span<const std::uint8_t> bytes;
				if (!Raw(4, bytes))
					return false;
				value = std::uint32_t(bytes[0]) << 24 | std::uint32_t(bytes[1]) << 16 | std::uint32_t(bytes[2]) << 8 | bytes[3];
				return true;
			}

			bool Bytes(std::span<const std::uint8_t> &out)
			{
				std::uint32_t size = 0;
				return U32(size) && Raw(size, out);
			}

			bool Text(std::string_view &out)
			{
				std::span<const std::uint8_t> bytes;
				if (!Bytes(bytes))
					return false;
				out = std::string_view(reinterpret_cast<const char *>(bytes.data()), bytes.size());
				return true;
			}

			bool AtEnd() const { return m_Offset == m_Data.size(); }

		private:
			std::span<const std::uint8_t> m_Data;
			std::size_t m_Offset = 0;
		};

		void PutU32(std::vector<std::uint8_t> &out, const std::uint32_t value)
		{
			out.push_back(static_cast<std::uint8_t>(value >> 24));
			out.push_back(static_cast<std::uint8_t>(value >> 16));
			out.push_back(static_cast<std::uint8_t>(value >> 8));
			out.push_back(static_cast<std::uint8_t>(value));
		}

		void PutBytes(std::vector<std::uint8_t> &out, const std::span<const std::uint8_t> bytes)
		{
			PutU32(out, static_cast<std::uint32_t>(bytes.size()));
			out.insert(out.end(), bytes.begin(), bytes.end());
		}

		void PutText(std::vector<std::uint8_t> &out, const std::string_view text)
		{
			PutBytes(out, std::span(reinterpret_cast<const std::uint8_t *>(text.data()), text.size()));
		}

		/* @brief An "ssh-ed25519" public key blob: the type and exactly 32 key bytes, nothing after. */
		std::optional<std::array<std::uint8_t, 32>> ReadKeyBlob(const std::span<const std::uint8_t> blob)
		{
			WireReader reader(blob);
			std::string_view type;
			std::span<const std::uint8_t> key;
			if (!reader.Text(type) || type != KEY_TYPE || !reader.Bytes(key) || key.size() != 32 || !reader.AtEnd())
				return std::nullopt;
			std::array<std::uint8_t, 32> bytes{};
			std::copy(key.begin(), key.end(), bytes.begin());
			return bytes;
		}

		std::string_view Trim(std::string_view text)
		{
			while (!text.empty() && IsSpace(text.front()))
				text.remove_prefix(1);
			while (!text.empty() && IsSpace(text.back()))
				text.remove_suffix(1);
			return text;
		}

		/* @brief The base64 between the armor lines; nullopt unless the text is one BEGIN ... END block. */
		std::optional<std::string_view> Unarmor(std::string_view text)
		{
			text = Trim(text);
			if (text.size() > MAX_SIGNATURE_TEXT || !text.starts_with(ARMOR_BEGIN) || !text.ends_with(ARMOR_END) ||
				text.size() < ARMOR_BEGIN.size() + ARMOR_END.size())
				return std::nullopt;
			text.remove_prefix(ARMOR_BEGIN.size());
			text.remove_suffix(ARMOR_END.size());
			if (text.find('-') != std::string_view::npos)
				return std::nullopt;	// A second armor block, or anything else with dashes
			return text;
		}
	}

	// -------------------------------------------------------

	std::optional<Ed25519PublicKey> ParseSshEd25519PublicKey(std::string_view line)
	{
		line = Trim(line);
		const std::size_t typeEnd = line.find_first_of(" \t");
		if (typeEnd == std::string_view::npos || line.substr(0, typeEnd) != KEY_TYPE)
			return std::nullopt;
		const std::string_view rest = Trim(line.substr(typeEnd));
		const std::size_t keyEnd = rest.find_first_of(" \t");
		const std::optional<std::vector<std::uint8_t>> blob = DecodeBase64(rest.substr(0, keyEnd));
		if (!blob)
			return std::nullopt;
		const std::optional<std::array<std::uint8_t, 32>> bytes = ReadKeyBlob(*blob);
		if (!bytes)
			return std::nullopt;
		Ed25519PublicKey key;
		key.bytes = *bytes;
		if (keyEnd != std::string_view::npos)
			key.comment = std::string(Trim(rest.substr(keyEnd)));
		return key;
	}

	const std::vector<Ed25519PublicKey> &ReleaseSigningKeys()
	{
		static const std::vector<Ed25519PublicKey> keys = []
		{
			std::vector<Ed25519PublicKey> parsed;
			for (const std::string_view line : RELEASE_SIGNING_KEYS)
				if (std::optional<Ed25519PublicKey> key = ParseSshEd25519PublicKey(line))
					parsed.push_back(std::move(*key));
			return parsed;
		}();
		return keys;
	}

	std::string_view DescribeSignatureCheck(const SignatureCheck check)
	{
		switch (check)
		{
			case SignatureCheck::Valid: return "the signature is valid";
			case SignatureCheck::Malformed: return "the signature file isn't an OpenSSH signature";
			case SignatureCheck::WrongNamespace: return "the signature wasn't made for Scenery Editor X releases";
			case SignatureCheck::UnsupportedKey: return "the signature isn't an Ed25519 signature";
			case SignatureCheck::UnsupportedHash: return "the signature uses an unsupported hash";
			case SignatureCheck::UnknownKey: return "the release wasn't signed with Scenery Editor X's release key";
			case SignatureCheck::BadSignature: return "the signature doesn't match the checksum listing";
		}
		return "the signature couldn't be checked";
	}

	SignatureCheck VerifySshSignature(const std::string_view message, const std::string_view armoredSignature,
		const std::string_view nameSpace, const std::span<const Ed25519PublicKey> trustedKeys)
	{
		const std::optional<std::string_view> base64 = Unarmor(armoredSignature);
		if (!base64)
			return SignatureCheck::Malformed;
		const std::optional<std::vector<std::uint8_t>> blob = DecodeBase64(*base64);
		if (!blob)
			return SignatureCheck::Malformed;

		// PROTOCOL.sshsig: byte[6] "SSHSIG", uint32 version, string publickey, string namespace, string reserved,
		// string hash_algorithm, string signature
		WireReader reader(*blob);
		std::span<const std::uint8_t> magic, publicKey, signature;
		std::string_view signedNamespace, reserved, hashAlgorithm;
		std::uint32_t version = 0;
		if (!reader.Raw(SSHSIG_MAGIC.size(), magic) ||
			std::string_view(reinterpret_cast<const char *>(magic.data()), magic.size()) != SSHSIG_MAGIC ||
			!reader.U32(version) || version != 1 || !reader.Bytes(publicKey) || !reader.Text(signedNamespace) ||
			!reader.Text(reserved) || !reader.Text(hashAlgorithm) || !reader.Bytes(signature) || !reader.AtEnd())
			return SignatureCheck::Malformed;

		const std::optional<std::array<std::uint8_t, 32>> key = ReadKeyBlob(publicKey);
		if (!key)
			return SignatureCheck::UnsupportedKey;

		// The signature: string "ssh-ed25519", string the 64 signature bytes
		WireReader sigReader(signature);
		std::string_view sigType;
		std::span<const std::uint8_t> sigBytes;
		if (!sigReader.Text(sigType) || !sigReader.Bytes(sigBytes) || !sigReader.AtEnd())
			return SignatureCheck::Malformed;
		if (sigType != KEY_TYPE || sigBytes.size() != 64)
			return SignatureCheck::UnsupportedKey;

		if (nameSpace.empty() || signedNamespace != nameSpace)
			return SignatureCheck::WrongNamespace;

		std::vector<std::uint8_t> digest;
		if (hashAlgorithm == "sha512")
		{
			digest.resize(64);
			crypto_sha512(digest.data(), reinterpret_cast<const std::uint8_t *>(message.data()), message.size());
		}
		else if (hashAlgorithm == "sha256")
		{
			Utils::Sha256 hasher;
			hasher.Update(message);
			const Utils::Sha256::Digest d = hasher.Finish();
			digest.assign(d.begin(), d.end());
		}
		else
			return SignatureCheck::UnsupportedHash;

		const bool trusted = std::any_of(trustedKeys.begin(), trustedKeys.end(),
			[&key](const Ed25519PublicKey &candidate) { return candidate.bytes == *key; });
		if (!trusted)
			return SignatureCheck::UnknownKey;

		// The signed data: byte[6] "SSHSIG", string namespace, string reserved, string hash_algorithm, string H(message)
		std::vector<std::uint8_t> signedData(SSHSIG_MAGIC.begin(), SSHSIG_MAGIC.end());
		PutText(signedData, signedNamespace);
		PutText(signedData, reserved);
		PutText(signedData, hashAlgorithm);
		PutBytes(signedData, digest);

		if (crypto_ed25519_check(sigBytes.data(), key->data(), signedData.data(), signedData.size()) != 0)
			return SignatureCheck::BadSignature;
		return SignatureCheck::Valid;
	}

	std::string SignedChecksum(const std::string_view listing, const std::string_view armoredSignature, const std::string_view fileName,
		const std::span<const Ed25519PublicKey> trustedKeys, SignatureCheck &check, std::string &error)
	{
		error.clear();
		check = VerifySshSignature(listing, armoredSignature, RELEASE_SIGNATURE_NAMESPACE, trustedKeys);
		if (check != SignatureCheck::Valid)
		{
			error = std::string(DescribeSignatureCheck(check));
			return {};
		}
		std::string hash = FindChecksum(listing, fileName);
		if (hash.empty())
			error = "the signed " + std::string(SIGNED_LISTING_NAME) + " doesn't list " + std::string(fileName);
		return hash;
	}
}

// -------------------------------------------------------
