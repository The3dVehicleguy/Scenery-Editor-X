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
 * update_signature.h
 * -------------------------------------------------------
 * Created: 28/11/2026
 * -------------------------------------------------------
 */
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// -------------------------------------------------------

/**
 * Release signatures, standard library only (plus the vendored Monocypher in dependency/monocypher for Ed25519 and
 * SHA-512) so UpdateTests checks them on every platform.
 *
 * .github/workflows/release.yml signs each release's SHA256SUMS.txt with the repository's Ed25519 release key:
 * `ssh-keygen -Y sign -n scenery-editor-x-release`, an OpenSSH SSHSIG signature published as SHA256SUMS.txt.sig.
 * The editor takes a setup's SHA-256 only from a listing whose signature is valid for one of RELEASE_SIGNING_KEYS,
 * so whoever can change a release's files (but doesn't hold the key) can't make the editor install them.
 * docs/RELEASING.md says how the key is kept and rotated.
 */
namespace SceneryEditorX::Update
{
	/* @brief The SSHSIG namespace of release signatures (ssh-keygen -Y sign -n ...). */
	inline constexpr std::string_view RELEASE_SIGNATURE_NAMESPACE = "scenery-editor-x-release";

	/* @brief The signed listing and its signature, as attached to a release. */
	inline constexpr std::string_view SIGNED_LISTING_NAME = "SHA256SUMS.txt";
	inline constexpr std::string_view SIGNED_LISTING_SIGNATURE_NAME = "SHA256SUMS.txt.sig";

	/**
	 * @brief The public keys a release may be signed with, as OpenSSH public key lines. A rotation adds the new key
	 * here first (a release later), then signs with it, and removes the old key once no supported build needs it.
	 * The signing key's public line is also RELEASE_PUBLIC_KEY in .github/workflows/release.yml: keep the two equal
	 * (the workflow refuses to sign with a key that isn't there).
	 */
	inline constexpr std::array<std::string_view, 1> RELEASE_SIGNING_KEYS = {
		"ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIF5aU7RwYLDxnx0j9KASOUwjCiMGNEPWgHhIGSc3+jRx SceneryEditorX-Release",
	};

	/* @brief An Ed25519 public key. */
	struct Ed25519PublicKey
	{
		std::array<std::uint8_t, 32> bytes{};
		std::string comment;	// The text after the key in its OpenSSH line ("" for none)

		bool operator==(const Ed25519PublicKey &other) const { return bytes == other.bytes; }
	};

	/**
	 * @brief An OpenSSH public key line, "ssh-ed25519 <base64> [comment]" (as in a .pub file). nullopt for any other key
	 * type, bad base64, or a blob that isn't exactly the key type and a 32-byte key.
	 */
	std::optional<Ed25519PublicKey> ParseSshEd25519PublicKey(std::string_view line);

	/* @brief RELEASE_SIGNING_KEYS, parsed. */
	const std::vector<Ed25519PublicKey> &ReleaseSigningKeys();

	enum class SignatureCheck : std::uint8_t
	{
		Valid,
		Malformed,			// Not an armored SSHSIG signature of version 1, or a blob that doesn't read
		WrongNamespace,		// Signed for some other purpose (another -n)
		UnsupportedKey,		// Not an Ed25519 key or signature
		UnsupportedHash,	// A hash algorithm other than sha512 / sha256
		UnknownKey,			// A valid structure, but signed with a key that isn't trusted
		BadSignature		// A trusted key, but the signature doesn't match the message
	};

	/* @brief A sentence for the update window ("the signature doesn't match the checksum listing"). */
	std::string_view DescribeSignatureCheck(SignatureCheck check);

	/**
	 * @brief Checks an OpenSSH signature (`ssh-keygen -Y sign`, "-----BEGIN SSH SIGNATURE-----" armor) of message:
	 * namespace nameSpace, made by one of trustedKeys, Ed25519 over the SSHSIG signed data with the message's SHA-512
	 * (ssh-keygen's default) or SHA-256. Valid only when all of that holds; nothing else makes a signature valid.
	 */
	SignatureCheck VerifySshSignature(std::string_view message, std::string_view armoredSignature, std::string_view nameSpace,
		std::span<const Ed25519PublicKey> trustedKeys);

	/**
	 * @brief The SHA-256 a signed listing gives a file: the listing's signature must be valid (VerifySshSignature with
	 * RELEASE_SIGNATURE_NAMESPACE and trustedKeys), then FindChecksum. Empty, with check / error set, when either fails.
	 */
	std::string SignedChecksum(std::string_view listing, std::string_view armoredSignature, std::string_view fileName,
		std::span<const Ed25519PublicKey> trustedKeys, SignatureCheck &check, std::string &error);
}

// -------------------------------------------------------
