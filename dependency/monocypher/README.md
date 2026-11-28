# Monocypher 4.0.2 (vendored)

Ed25519 signature checks and SHA-512 for release signatures
([`source/SceneryEditorX/update/update_signature.cpp`](../../source/SceneryEditorX/update/update_signature.cpp)).

- Source: <https://monocypher.org/download/monocypher-4.0.2.tar.gz>, the same file as the GitHub release
  <https://github.com/LoupVaillant/Monocypher/releases/tag/4.0.2>. SHA-512 of the tarball, as monocypher.org
  publishes it: `bf275d4c53ff94af6cdc723a4e002e9f080f4d1436c86c76bb37870b34807f1d7b32331d8ff8a1aeb369e946f3769021e03e63efac25b82efc5abf54dc084714`.
- Files, unchanged: `src/monocypher.c`, `src/monocypher.h`, `src/optional/monocypher-ed25519.c`,
  `src/optional/monocypher-ed25519.h`, `LICENCE.md`.
- Licence: CC0 1.0 or 2-clause BSD, either one (`LICENCE.md`).
- Monocypher was audited by Cure53 in 2020 (version 3; <https://monocypher.org/quality-assurance/audit>).

To update: download the new release, check its published checksum, replace these files unchanged, and run
`UpdateTests` (the signature cases cover the API used: `crypto_ed25519_check`, `crypto_sha512`).
