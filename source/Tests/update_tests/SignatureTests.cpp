/**
 * -------------------------------------------------------
 * Scenery Editor X - Release signature tests
 * -------------------------------------------------------
 * Copyright (c) 2026 Thomas Ray
 * Copyright (c) 2026 Coalition of Freeware Developers
 * -------------------------------------------------------
 * SignatureTests.cpp
 * -------------------------------------------------------
 * SceneryEditorX/update/update_signature.*: OpenSSH Ed25519 public keys, SSHSIG signatures (ssh-keygen -Y sign) of
 * a release's SHA256SUMS.txt, and the SHA-256 taken only from a listing with a valid signature.
 *
 * The fixtures were made with OpenSSH 10.3 and throwaway keys that exist nowhere else (never the release key):
 *   ssh-keygen -t ed25519 -N "" -C SEDX-Test-Key -f testkey        (and SEDX-Other-Key -f otherkey)
 *   ssh-keygen -Y sign -f testkey -n scenery-editor-x-release SHA256SUMS.txt
 *   ssh-keygen -Y sign -f testkey -n file SHA256SUMS.txt
 *   ssh-keygen -Y sign -f testkey  -n scenery-editor-x-release -O hashalg=sha256 SHA256SUMS.txt
 *   ssh-keygen -Y sign -f otherkey -n scenery-editor-x-release -O hashalg=sha256 SHA256SUMS.txt
 * and the first one checked with ssh-keygen -Y verify.
 * -------------------------------------------------------
 */
#include <catch2/catch_all.hpp>
#include <SceneryEditorX/update/update_release.h>
#include <SceneryEditorX/update/update_signature.h>
#include <algorithm>
#include <string>
#include <vector>

using namespace SceneryEditorX::Update;

namespace
{
	constexpr const char *SETUP = "SceneryEditorX-0.2.141.642-Alpha-Setup.exe";
	constexpr const char *SETUP_HASH = "a1b2c3d4e5f60718293a4b5c6d7e8f90a1b2c3d4e5f60718293a4b5c6d7e8f90";

	/* @brief The signed file: one sha256sum line, as release.yml writes it. */
	const std::string LISTING = std::string(SETUP_HASH) + "  " + SETUP + "\n";

	constexpr const char *TEST_KEY = "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIPPyAvgcK4p4yywXWxyDyqkIg753U2lys6aEbM3aFjR0 SEDX-Test-Key";
	constexpr const char *OTHER_KEY = "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIDvNApbCFx8cvOZ+7e8NdDmABUZJEBKBRMwpHlV5VoFN SEDX-Other-Key";

	/* @brief testkey, namespace scenery-editor-x-release, sha512 (ssh-keygen's default). */
	constexpr const char *SIG_SHA512 =
		"-----BEGIN SSH SIGNATURE-----\n"
		"U1NIU0lHAAAAAQAAADMAAAALc3NoLWVkMjU1MTkAAAAg8/IC+BwrinjLLBdbHIPKqQiDvn\n"
		"dTaXKzpoRszdoWNHQAAAAYc2NlbmVyeS1lZGl0b3IteC1yZWxlYXNlAAAAAAAAAAZzaGE1\n"
		"MTIAAABTAAAAC3NzaC1lZDI1NTE5AAAAQEvAt6lhvad27pOztOke3CIQNsmefIlkbIYfX/\n"
		"R4H338qDEJ14IKKxtfKTRBOptRf86qEphZ61kaCdO7D7/+eQM=\n"
		"-----END SSH SIGNATURE-----\n";

	/* @brief testkey, namespace "file" (ssh-keygen's usual example): the same message signed for something else. */
	constexpr const char *SIG_FILE_NAMESPACE =
		"-----BEGIN SSH SIGNATURE-----\n"
		"U1NIU0lHAAAAAQAAADMAAAALc3NoLWVkMjU1MTkAAAAg8/IC+BwrinjLLBdbHIPKqQiDvn\n"
		"dTaXKzpoRszdoWNHQAAAAEZmlsZQAAAAAAAAAGc2hhNTEyAAAAUwAAAAtzc2gtZWQyNTUx\n"
		"OQAAAEB8jYtThs2BkIv123uGcGiO9oC5JSmv/s4kXF0MboLFd+znqzvAD8oX+8rdfrSiMd\n"
		"eH/lQ0FMG/XNKaAsBNpKEI\n"
		"-----END SSH SIGNATURE-----\n";

	/* @brief testkey, namespace scenery-editor-x-release, sha256. */
	constexpr const char *SIG_SHA256 =
		"-----BEGIN SSH SIGNATURE-----\n"
		"U1NIU0lHAAAAAQAAADMAAAALc3NoLWVkMjU1MTkAAAAg8/IC+BwrinjLLBdbHIPKqQiDvn\n"
		"dTaXKzpoRszdoWNHQAAAAYc2NlbmVyeS1lZGl0b3IteC1yZWxlYXNlAAAAAAAAAAZzaGEy\n"
		"NTYAAABTAAAAC3NzaC1lZDI1NTE5AAAAQB6f2/TzRmWpMuApccYLuxGseXDPOBZMPpxPKb\n"
		"/44VYKjyFPYmS/iTEjoPX3q3WAwEa8+VITI/GG1/8RrErAcAk=\n"
		"-----END SSH SIGNATURE-----\n";

	/* @brief otherkey, namespace scenery-editor-x-release, sha256. */
	constexpr const char *SIG_OTHER_KEY =
		"-----BEGIN SSH SIGNATURE-----\n"
		"U1NIU0lHAAAAAQAAADMAAAALc3NoLWVkMjU1MTkAAAAgO80ClsIXHxy85n7t7w10OYAFRk\n"
		"kQEoFEzCkeVXlWgU0AAAAYc2NlbmVyeS1lZGl0b3IteC1yZWxlYXNlAAAAAAAAAAZzaGEy\n"
		"NTYAAABTAAAAC3NzaC1lZDI1NTE5AAAAQK7ma8Q2QH6G7WkMHUssRfbIhMMo5VCcgMS4CP\n"
		"hBPma6PLBXW50Gufz9MN78LivIBqNOTCme0UHBzKATHDg//wg=\n"
		"-----END SSH SIGNATURE-----\n";

	std::vector<Ed25519PublicKey> Keys(std::initializer_list<const char *> lines)
	{
		std::vector<Ed25519PublicKey> keys;
		for (const char *line : lines)
		{
			std::optional<Ed25519PublicKey> key = ParseSshEd25519PublicKey(line);
			REQUIRE(key);
			keys.push_back(*key);
		}
		return keys;
	}

	SignatureCheck Verify(const std::string &message, const std::string &signature, std::initializer_list<const char *> keys = { TEST_KEY })
	{
		return VerifySshSignature(message, signature, RELEASE_SIGNATURE_NAMESPACE, Keys(keys));
	}

	/* @brief The body (base64) lines of an armored signature joined, and the armor put back around a body. */
	std::string Body(const std::string &armored)
	{
		std::string body;
		const std::size_t begin = armored.find('\n') + 1;
		const std::size_t end = armored.find("-----END");
		for (std::size_t i = begin; i < end; ++i)
			if (armored[i] != '\n')
				body.push_back(armored[i]);
		return body;
	}

	std::string Armor(const std::string &body)
	{
		return "-----BEGIN SSH SIGNATURE-----\n" + body + "\n-----END SSH SIGNATURE-----\n";
	}

	/* @brief Base64 encode / decode for building malformed blobs from a real one. */
	constexpr const char *B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

	std::string Encode(const std::vector<std::uint8_t> &data)
	{
		std::string out;
		for (std::size_t i = 0; i < data.size(); i += 3)
		{
			const std::uint32_t n = std::uint32_t(data[i]) << 16 | (i + 1 < data.size() ? std::uint32_t(data[i + 1]) << 8 : 0) |
				(i + 2 < data.size() ? data[i + 2] : 0);
			out += B64[n >> 18 & 63];
			out += B64[n >> 12 & 63];
			out += i + 1 < data.size() ? B64[n >> 6 & 63] : '=';
			out += i + 2 < data.size() ? B64[n & 63] : '=';
		}
		return out;
	}

	std::vector<std::uint8_t> Decode(const std::string &text)
	{
		std::vector<std::uint8_t> out;
		std::uint32_t buffer = 0;
		int bits = 0;
		for (const char c : text)
		{
			if (c == '=')
				break;
			buffer = buffer << 6 | static_cast<std::uint32_t>(std::string_view(B64).find(c));
			bits += 6;
			if (bits >= 8)
			{
				bits -= 8;
				out.push_back(static_cast<std::uint8_t>(buffer >> bits));
			}
		}
		return out;
	}

	std::vector<std::uint8_t> Blob(const char *armored) { return Decode(Body(armored)); }
	std::string Rearmor(const std::vector<std::uint8_t> &blob) { return Armor(Encode(blob)); }
}

// -------------------------------------------------------

TEST_CASE("OpenSSH Ed25519 public keys parse", "[update][signature]")
{
	const std::optional<Ed25519PublicKey> key = ParseSshEd25519PublicKey(TEST_KEY);
	REQUIRE(key);
	CHECK(key->comment == "SEDX-Test-Key");
	CHECK(key->bytes[0] == 0xF3);	// The key's first byte (base64 "8/IC" after the type)

	// A line from a .pub file: trailing newline, CRLF, no comment
	CHECK(ParseSshEd25519PublicKey(std::string(TEST_KEY) + "\r\n"));
	const std::optional<Ed25519PublicKey> bare = ParseSshEd25519PublicKey("ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIPPyAvgcK4p4yywXWxyDyqkIg753U2lys6aEbM3aFjR0");
	REQUIRE(bare);
	CHECK(bare->comment.empty());
	CHECK(*bare == *key);

	CHECK_FALSE(ParseSshEd25519PublicKey(""));
	CHECK_FALSE(ParseSshEd25519PublicKey("ssh-ed25519"));
	CHECK_FALSE(ParseSshEd25519PublicKey("ssh-rsa AAAAC3NzaC1lZDI1NTE5AAAAIPPyAvgcK4p4yywXWxyDyqkIg753U2lys6aEbM3aFjR0"));
	CHECK_FALSE(ParseSshEd25519PublicKey("ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIPPyAvgcK4p4yywXWxyDyqkIg753U2lys6aEbM3aFjR"));	// Truncated
	CHECK_FALSE(ParseSshEd25519PublicKey("ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIPPyAvgcK4p4yywXWxyDyqkIg753U2lys6aEbM3aFj!0"));
	// The blob's own type must say ssh-ed25519 too ("ssh-ed25518" inside)
	CHECK_FALSE(ParseSshEd25519PublicKey("ssh-ed25519 AAAAC3NzaC1lZDI1NTE4AAAAIPPyAvgcK4p4yywXWxyDyqkIg753U2lys6aEbM3aFjR0"));
}

TEST_CASE("The built-in release keys parse", "[update][signature]")
{
	REQUIRE(ReleaseSigningKeys().size() == RELEASE_SIGNING_KEYS.size());
	CHECK(ReleaseSigningKeys().front().comment == "SceneryEditorX-Release");
	// The throwaway test key is not one of them
	CHECK(std::find(ReleaseSigningKeys().begin(), ReleaseSigningKeys().end(), *ParseSshEd25519PublicKey(TEST_KEY)) == ReleaseSigningKeys().end());
}

TEST_CASE("A signature made by ssh-keygen verifies", "[update][signature]")
{
	CHECK(Verify(LISTING, SIG_SHA512) == SignatureCheck::Valid);
	CHECK(Verify(LISTING, SIG_SHA256) == SignatureCheck::Valid);
	// Either key of a list (a rotation keeps the old key and adds the new one)
	CHECK(Verify(LISTING, SIG_SHA512, { OTHER_KEY, TEST_KEY }) == SignatureCheck::Valid);
	CHECK(Verify(LISTING, SIG_OTHER_KEY, { TEST_KEY, OTHER_KEY }) == SignatureCheck::Valid);
	// CRLF line ends and no trailing newline in the signature file
	std::string crlf;
	for (const char c : std::string(SIG_SHA512))
		crlf += c == '\n' ? std::string("\r\n") : std::string(1, c);
	CHECK(Verify(LISTING, crlf) == SignatureCheck::Valid);
	CHECK(Verify(LISTING, std::string(SIG_SHA512).substr(0, std::string(SIG_SHA512).size() - 1)) == SignatureCheck::Valid);
}

TEST_CASE("A changed message fails", "[update][signature]")
{
	std::string changed = LISTING;
	changed[0] = changed[0] == 'a' ? 'b' : 'a';	// Another hash for the setup
	CHECK(Verify(changed, SIG_SHA512) == SignatureCheck::BadSignature);
	CHECK(Verify(changed, SIG_SHA256) == SignatureCheck::BadSignature);
	CHECK(Verify(LISTING + "\n", SIG_SHA512) == SignatureCheck::BadSignature);
	CHECK(Verify(LISTING + "0000000000000000000000000000000000000000000000000000000000000000  evil.exe\n", SIG_SHA512) == SignatureCheck::BadSignature);
	CHECK(Verify("", SIG_SHA512) == SignatureCheck::BadSignature);
}

TEST_CASE("A changed signature fails", "[update][signature]")
{
	const std::vector<std::uint8_t> blob = Blob(SIG_SHA512);
	REQUIRE(blob.size() > 64);
	// Each byte of the 64-byte Ed25519 signature (the blob's end), flipped one bit at a time
	for (std::size_t i = blob.size() - 64; i < blob.size(); ++i)
	{
		std::vector<std::uint8_t> tampered = blob;
		tampered[i] ^= static_cast<std::uint8_t>(1u << (i % 8));
		INFO("byte " << i);
		CHECK(Verify(LISTING, Rearmor(tampered)) == SignatureCheck::BadSignature);
	}
	// The hash algorithm swapped (sha512 -> sha256 in the blob, same signature bytes): signs other data
	std::vector<std::uint8_t> swapped = blob;
	const std::string sha512 = "sha512";
	const auto at = std::search(swapped.begin(), swapped.end(), sha512.begin(), sha512.end());
	REQUIRE(at != swapped.end());
	std::copy_n("sha256", 6, at);
	CHECK(Verify(LISTING, Rearmor(swapped)) == SignatureCheck::BadSignature);
}

TEST_CASE("A signature for another namespace fails", "[update][signature]")
{
	CHECK(Verify(LISTING, SIG_FILE_NAMESPACE) == SignatureCheck::WrongNamespace);
	CHECK(VerifySshSignature(LISTING, SIG_FILE_NAMESPACE, "file", Keys({ TEST_KEY })) == SignatureCheck::Valid);
	CHECK(VerifySshSignature(LISTING, SIG_SHA512, "scenery-editor-x-releasE", Keys({ TEST_KEY })) == SignatureCheck::WrongNamespace);
	CHECK(VerifySshSignature(LISTING, SIG_SHA512, "", Keys({ TEST_KEY })) == SignatureCheck::WrongNamespace);
}

TEST_CASE("A signature by a key that isn't trusted fails", "[update][signature]")
{
	CHECK(Verify(LISTING, SIG_OTHER_KEY) == SignatureCheck::UnknownKey);
	CHECK(Verify(LISTING, SIG_SHA512, { OTHER_KEY }) == SignatureCheck::UnknownKey);
	CHECK(VerifySshSignature(LISTING, SIG_SHA512, RELEASE_SIGNATURE_NAMESPACE, {}) == SignatureCheck::UnknownKey);
	// The release keys don't trust the test key's signature
	CHECK(VerifySshSignature(LISTING, SIG_SHA512, RELEASE_SIGNATURE_NAMESPACE, ReleaseSigningKeys()) == SignatureCheck::UnknownKey);

	// The embedded public key replaced by a trusted one, signature unchanged: the trusted key doesn't verify it
	std::vector<std::uint8_t> blob = Blob(SIG_OTHER_KEY);
	const Ed25519PublicKey other = *ParseSshEd25519PublicKey(OTHER_KEY);
	const Ed25519PublicKey test = *ParseSshEd25519PublicKey(TEST_KEY);
	const auto at = std::search(blob.begin(), blob.end(), other.bytes.begin(), other.bytes.end());
	REQUIRE(at != blob.end());
	std::copy(test.bytes.begin(), test.bytes.end(), at);
	CHECK(Verify(LISTING, Rearmor(blob)) == SignatureCheck::BadSignature);
}

TEST_CASE("Malformed signature files fail", "[update][signature]")
{
	const std::string body = Body(SIG_SHA512);
	const std::vector<std::uint8_t> blob = Blob(SIG_SHA512);
	CHECK(Rearmor(blob) == Armor(Encode(blob)));
	REQUIRE(Verify(LISTING, Rearmor(blob)) == SignatureCheck::Valid);	// The helpers rebuild the real signature

	CHECK(Verify(LISTING, "") == SignatureCheck::Malformed);
	CHECK(Verify(LISTING, "garbage") == SignatureCheck::Malformed);
	CHECK(Verify(LISTING, body) == SignatureCheck::Malformed);								// No armor
	CHECK(Verify(LISTING, "-----BEGIN SSH SIGNATURE-----\n" + body) == SignatureCheck::Malformed);	// No END
	CHECK(Verify(LISTING, Armor("")) == SignatureCheck::Malformed);
	CHECK(Verify(LISTING, Armor(body + "@")) == SignatureCheck::Malformed);					// Not base64
	CHECK(Verify(LISTING, Armor(body.substr(0, body.size() - 1))) == SignatureCheck::Malformed);	// Not a multiple of 4
	CHECK(Verify(LISTING, Armor("====")) == SignatureCheck::Malformed);
	CHECK(Verify(LISTING, std::string(SIG_SHA512) + SIG_SHA512) == SignatureCheck::Malformed);	// Two blocks
	CHECK(Verify(LISTING, "-----BEGIN PGP SIGNATURE-----\n" + body + "\n-----END PGP SIGNATURE-----\n") == SignatureCheck::Malformed);
	CHECK(Verify(LISTING, Armor(std::string(20000, 'A'))) == SignatureCheck::Malformed);	// Far larger than any signature

	// Every truncation of the blob, and trailing bytes after it
	for (std::size_t size = 0; size < blob.size(); ++size)
	{
		INFO("size " << size);
		const std::vector<std::uint8_t> cut(blob.begin(), blob.begin() + static_cast<std::ptrdiff_t>(size));
		CHECK(Verify(LISTING, Rearmor(cut)) != SignatureCheck::Valid);
	}
	std::vector<std::uint8_t> longer = blob;
	longer.push_back(0);
	CHECK(Verify(LISTING, Rearmor(longer)) == SignatureCheck::Malformed);

	// Magic, version
	std::vector<std::uint8_t> magic = blob;
	magic[0] = 'X';
	CHECK(Verify(LISTING, Rearmor(magic)) == SignatureCheck::Malformed);
	std::vector<std::uint8_t> version = blob;
	version[9] = 2;	// uint32 version after "SSHSIG"
	CHECK(Verify(LISTING, Rearmor(version)) == SignatureCheck::Malformed);

	// A length prefix far past the end (the public key's)
	std::vector<std::uint8_t> huge = blob;
	huge[10] = 0x7F;
	CHECK(Verify(LISTING, Rearmor(huge)) == SignatureCheck::Malformed);
	std::vector<std::uint8_t> wrap = blob;
	wrap[10] = wrap[11] = wrap[12] = wrap[13] = 0xFF;	// 4 GB - 1: no wrap-around in the bounds check
	CHECK(Verify(LISTING, Rearmor(wrap)) == SignatureCheck::Malformed);

	// The key type inside the public key and inside the signature
	std::vector<std::uint8_t> keyType = blob;
	const std::string type = "ssh-ed25519";
	auto first = std::search(keyType.begin(), keyType.end(), type.begin(), type.end());
	REQUIRE(first != keyType.end());
	*(first + 10) = '8';
	CHECK(Verify(LISTING, Rearmor(keyType)) == SignatureCheck::UnsupportedKey);
	std::vector<std::uint8_t> sigType = blob;
	auto second = std::search(std::search(sigType.begin(), sigType.end(), type.begin(), type.end()) + 1, sigType.end(), type.begin(), type.end());
	REQUIRE(second != sigType.end());
	*(second + 10) = '8';
	CHECK(Verify(LISTING, Rearmor(sigType)) == SignatureCheck::UnsupportedKey);

	// An unknown hash algorithm ("sha511")
	std::vector<std::uint8_t> hash = blob;
	const std::string sha512 = "sha512";
	auto algorithm = std::search(hash.begin(), hash.end(), sha512.begin(), sha512.end());
	REQUIRE(algorithm != hash.end());
	*(algorithm + 5) = '1';
	CHECK(Verify(LISTING, Rearmor(hash)) == SignatureCheck::UnsupportedHash);

	// Every byte of the blob changed in turn: nothing but the real signature is ever valid
	for (std::size_t i = 0; i < blob.size(); ++i)
	{
		std::vector<std::uint8_t> changed = blob;
		changed[i] ^= 0x01;
		INFO("byte " << i);
		CHECK(Verify(LISTING, Rearmor(changed)) != SignatureCheck::Valid);
	}
	CHECK_FALSE(DescribeSignatureCheck(SignatureCheck::BadSignature).empty());
}

TEST_CASE("The setup's SHA-256 comes only from a validly signed listing", "[update][signature]")
{
	const std::vector<Ed25519PublicKey> keys = Keys({ TEST_KEY });
	SignatureCheck check = SignatureCheck::Malformed;
	std::string error;

	CHECK(SignedChecksum(LISTING, SIG_SHA512, SETUP, keys, check, error) == SETUP_HASH);
	CHECK(check == SignatureCheck::Valid);
	CHECK(error.empty());

	// Valid signature, but the file isn't listed
	CHECK(SignedChecksum(LISTING, SIG_SHA512, "SceneryEditorX-9.9.9.9-Alpha-Setup.exe", keys, check, error).empty());
	CHECK(check == SignatureCheck::Valid);
	CHECK_FALSE(error.empty());

	// A listing that isn't the signed one, an unsigned listing, the wrong key, the wrong namespace
	std::string changed = LISTING;
	changed[1] = changed[1] == '1' ? '2' : '1';
	CHECK(SignedChecksum(changed, SIG_SHA512, SETUP, keys, check, error).empty());
	CHECK(check == SignatureCheck::BadSignature);
	CHECK(SignedChecksum(LISTING, "", SETUP, keys, check, error).empty());
	CHECK(check == SignatureCheck::Malformed);
	CHECK(SignedChecksum(LISTING, SIG_OTHER_KEY, SETUP, keys, check, error).empty());
	CHECK(check == SignatureCheck::UnknownKey);
	CHECK(SignedChecksum(LISTING, SIG_FILE_NAMESPACE, SETUP, keys, check, error).empty());
	CHECK(check == SignatureCheck::WrongNamespace);
	CHECK_FALSE(error.empty());
	// With only the built-in release keys, the test key's signature is refused
	CHECK(SignedChecksum(LISTING, SIG_SHA512, SETUP, ReleaseSigningKeys(), check, error).empty());
	CHECK(check == SignatureCheck::UnknownKey);
}
