# Releasing Scenery Editor X

A release is a GitHub release made by [`.github/workflows/release.yml`](../.github/workflows/release.yml) from a tag on
the `release` branch. Installed editors find it by themselves: a few seconds after startup, at most once a day, they ask
GitHub for the newest release, and on Windows they offer to download, check and install its setup
(**Help › Check for Updates…** asks at any time). Nothing else publishes a release, and the workflow refuses a tag that
isn't a correct release tag.

```
feature branches ──PR──▶ dev ──PR──▶ release ──tag v0.2.130.631──▶ Release workflow ──▶ GitHub release ──▶ update check
```

| Branch / tag | What it is |
|---|---|
| `dev` | Day-to-day development. Feature branches are cut from it and come back to it through pull requests. |
| `master` | The GitHub default branch: issue forms, issue workflows and `Closes #N` follow it. Bring it up to date from `dev` at a release, as before; tags on it don't publish. |
| `release` | What has been, or is about to be, published. It only moves forward, through pull requests from `dev`. |
| `v<version>` | A release tag: `v` and `SEDX_VERSION_STRING` from `source/resource.h`, like `v0.2.130.631`. |

## Making a release

1. **Prepare it on `dev`** (a pull request like any other):
   - Bump the version in `source/resource.h`: `SEDX_PATCH` and `SEDX_BUILD` (or the major / minor parts),
     `SEDX_VERSION_STRING`, and the `SEDX_VERSION` hex, which is `major << 32 | minor << 24 | patch << 16 | build`
     (0.2.130.631 is `0x0002820277`). It must be newer than every release so far. The patch has one byte there, so from
     256 on it carries into the minor part: 0.2.256.757 is `0x00030002F5`, as 0.3.0.757 would be. Compare versions by
     `SEDX_VERSION_STRING`, as the update check does, never by the hex.
   - In `CHANGELOG.md`, rename `## Unreleased` to `## 0.2.130.631 - 2026-12-01` (the version and the date) and start a
     new, empty `## Unreleased` above it. That section becomes the release notes, and the editor shows them in its
     **Software Update** window.
2. **Merge `dev` into `release`** with a pull request (base `release`). The unit tests run on it on all three platforms.
3. **Tag the merge on `release`** and push the tag:

   ```bash
   git fetch origin release
   git tag -a v0.2.130.631 origin/release -m "Scenery Editor X 0.2.130.631"     # -s instead of -a to sign it
   git push origin v0.2.130.631
   ```

4. **Watch the workflow** (`gh run watch`, or the repository's Actions tab, workflow *Release*). It takes about an hour
   when the vcpkg ports have to be built and much less once they're cached:
   - **Release gate** checks the tag (below) and writes the release notes.
   - **No release for the tag yet** stops the run when the tag already has a release, a draft included (the gate's
     read-only token can't see drafts), before the long Windows build. The publish job checks again.
   - **Unit tests** run the Catch2 suites on Linux (g++), macOS (Apple clang) and Windows (MSYS2 g++).
   - **Windows installer** builds the Release editor and its NSIS setup, starts the staged editor with
     `--check-vulkan` to prove its files load, and writes the setup's SHA-256.
   - **Publish the release** runs only when all of the above passed: it checks the files against their SHA-256 and
     signs `SHA256SUMS.txt` with the release key (environment `release`, see
     [Release signatures](#release-signatures)) and creates the release, marked latest, with
     `SceneryEditorX-<version>-Alpha-Setup.exe`, its `.sha256`, `SHA256SUMS.txt` and `SHA256SUMS.txt.sig`.
5. **Check the release page.** Editors that check at startup offer the release within a day.

### When it fails

Nothing is published unless every job passed. Fix the problem, then move the tag to the fixed commit on `release`:

```bash
git push origin :refs/tags/v0.2.130.631       # delete the remote tag
git tag -d v0.2.130.631
# fix, merge into release, then tag and push again (step 3)
```

Never delete or move the tag of a release that **was** published, and never publish the same version twice: editors
remember the newest release they saw. Make a new version instead.

## What the gate checks

[`scripts/ci/release_gate.sh`](../scripts/ci/release_gate.sh) refuses the tag, with the reason, unless:

| Check | Why |
|---|---|
| The tag is `v<major>.<minor>.<patch>.<build>` and is the commit the workflow checked out | Only release tags publish; other `v*` tags (`v1-test`) stop at the gate |
| `source/resource.h` at that commit has the tag's version, and its four parts and hex agree | The editor compares this version with the release's; the setup and the exe's file version come from it |
| The commit is on the `release` branch | Releases only come from `release`, never from `dev` or a feature branch |
| The version is newer than every published release, and not published already | The update check only moves forward |
| `CHANGELOG.md` has a `## <version>` section with text in it | It becomes the release notes |

Try it locally: `bash scripts/ci/release_gate.sh` (a dry run: the version and the notes), or
`bash scripts/ci/release_gate.sh --tag v0.2.130.631 --release-ref origin/release --published <(gh release list --json tagName --jq '.[].tagName')`.

## Dry runs

Pull requests into `dev` or `release` that change the release pipeline (`release.yml`, `scripts/ci/release_gate.sh`,
`scripts/ci/build_release_windows.ps1`, `installer/**`) run the whole workflow except the publish job, and keep the
installer as a workflow artifact for two weeks. So does **Actions › Release › Run workflow** on any branch, once the
workflow is on the default branch. Test a pipeline change that way before tagging.

The Windows job runs [`scripts/ci/build_release_windows.ps1`](../scripts/ci/build_release_windows.ps1), which works the
same on a developer machine (Visual Studio, CMake, NSIS, the Vulkan SDK with `VULKAN_SDK` set and its GLM, Volk and
Vulkan Memory Allocator components installed):
`pwsh scripts\ci\build_release_windows.ps1` builds `build\` and leaves the setup in `build\installer\`.

## Prebuilt vcpkg packages

Building the vcpkg ports (`vcpkg.json`: curl, freetype, msdfgen, spdlog and what they pull in, 33 packages) takes
about an hour on a hosted runner. [`vcpkg-packages.yml`](../.github/workflows/vcpkg-packages.yml) builds them once
and keeps them as the workflow artifact `vcpkg-x64-windows` (about 250 MB): vcpkg's binary cache, one zip per
package, named by its ABI hash, with a `manifest.json` listing ports, versions and hashes. The Windows release job
downloads the newest set (`scripts/ci/vcpkg_prebuilt.ps1 -Fetch`) and gives it to vcpkg read-only, so every release,
patch, alpha or beta build restores the packages instead of compiling them. A package is used only when its ABI
(port version, features, triplet, compiler) matches; anything else is built from source as before, and with no set
at all the release still builds, just slower. The Actions cache couldn't do this: it's scoped to the ref that saved
it, and every release is a new tag.

| When the set is rebuilt | What happens |
|---|---|
| A push to `dev`, `release` or `master` that changes `vcpkg.json`, the vcpkg submodule, the Windows toolchain or the scripts | Starts from the newest set, builds only the ports that changed, drops the ones no longer used, uploads |
| Every Monday (from the default branch's copy of the workflow, building `dev`) | Catches runner compiler updates and keeps the artifact from expiring (90 days) |
| **Actions › vcpkg packages › Run workflow** | The same for any branch (`ref`, default `dev`) |
| A pull request that changes the dependencies | Built as a check; its set is kept 7 days and never used by other runs |

Only sets from pushes, the schedule and manual runs on `dev`, `release` or `master` are used (they need write access;
a manual run on another branch runs that branch's copy of the workflow), never a pull request's, so a
pull request can't slip its own binaries into a release. Before a release that changes dependencies, let the push to
`dev` (or a manual run) finish first; otherwise the release builds the new ports itself. Each release run's summary
names the run its packages came from. The contract is
[spec/spec-process-cicd-vcpkg-packages.md](../spec/spec-process-cicd-vcpkg-packages.md).

## What the editor relies on

The update check ([`source/SceneryEditorX/update/`](../source/SceneryEditorX/update), window in
[`source/Editor/core/editor_updates.cpp`](../source/Editor/core/editor_updates.cpp)) reads
`https://api.github.com/repos/The3dVehicleguy/Scenery-Editor-X/releases/latest`, so:

- **Don't mark releases as pre-releases or drafts.** GitHub leaves those out of "latest", and editors wouldn't see them.
- **Keep the setup's name** `SceneryEditorX-<version>-<channel>-Setup.exe`, with the tag's version: that's how the
  editor finds it. It downloads only files of this repository's releases (`https://github.com/<repo>/releases/download/…`)
  and installs a setup only when `SHA256SUMS.txt` lists it and `SHA256SUMS.txt.sig` is a valid signature of that
  listing by the release key ([Release signatures](#release-signatures)); a release without them can't be installed
  from the editor.
- A fork builds with `-DSEDX_UPDATE_REPOSITORY="owner/name"` (a compile definition) to follow its own releases.

To try the update window without publishing anything, serve a JSON file shaped like GitHub's answer on this
computer and start the editor with `--check-updates --update-url http://127.0.0.1:8000/latest.json`. Only a server
at `127.0.0.1` or `[::1]` (addresses: not `localhost`, which the hosts file decides) may use plain `http` and serve its
own downloads; any other `--update-url` must use `https`, and downloads still come only from this repository's releases.
[`source/Tests/update_tests/UpdateTests.cpp`](../source/Tests/update_tests/UpdateTests.cpp) has an example of the JSON.

### Release signatures

Every release's `SHA256SUMS.txt` is signed by the *publish* job with the repository's Ed25519 release key, and the
signature is published with it as `SHA256SUMS.txt.sig`:

```sh
ssh-keygen -Y sign -f release_key -n scenery-editor-x-release -O hashalg=sha512 SHA256SUMS.txt
```

The editor installs a setup only after it has downloaded `SHA256SUMS.txt` and `SHA256SUMS.txt.sig`, checked that the
signature is an OpenSSH signature (SSHSIG) for the namespace `scenery-editor-x-release` made by one of the public keys
built into it (`RELEASE_SIGNING_KEYS` in
[`update_signature.h`](../source/SceneryEditorX/update/update_signature.h); Ed25519 and SHA-512 from the vendored
[Monocypher](../dependency/monocypher) 4.0.2), and found the setup in that signed listing. The setup's SHA-256 comes only
from there: GitHub's own `digest` must agree, but on its own it is no longer enough, and `<setup>.sha256` isn't used. A
release without a signature, with a bad one or with one by a key the editor doesn't know isn't installed (the window
says why). So whoever can change a release's files but doesn't hold the key can't get anything installed; a damaged,
truncated or swapped download fails the SHA-256 as before. Requests may only be redirected to GitHub (`github.com`,
`api.github.com`, `*.githubusercontent.com` apart from the hosts serving what any user publishes).

Releases published before signing (up to 0.2.140.641) have no `.sig`: an editor with this check refuses them, which
only matters for installing an old version, and that is done by hand. A listing names each setup with its version,
and the editor looks up the file whose name carries the release tag's version, so an older signed listing attached to
a newer release doesn't list that release's setup and is refused too.

What it doesn't cover: the setup itself isn't code-signed (no Authenticode certificate yet), so Windows SmartScreen may
warn about it, and a setup downloaded by hand is checked only by whoever compares it with the signed listing:

```sh
echo "release ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIF5aU7RwYLDxnx0j9KASOUwjCiMGNEPWgHhIGSc3+jRx" > allowed_signers
ssh-keygen -Y verify -f allowed_signers -I release -n scenery-editor-x-release -s SHA256SUMS.txt.sig < SHA256SUMS.txt
sha256sum --check --ignore-missing SHA256SUMS.txt
```

#### The key and the `release` environment

- The private key is the secret **`SCENERY_EDITOR_X_RELEASE`** (the whole OpenSSH private key file, no passphrase) of
  the GitHub environment **`release`**, and only the *publish* job (`environment: release`) can read it. The job writes
  it to a private temporary file, checks that its public half is the key the editor trusts (`RELEASE_PUBLIC_KEY` in
  the workflow), signs, verifies the signature with `ssh-keygen -Y verify`, and deletes the file. It is never printed.
- **Environment settings (recommended):** deployment refs limited to the `v*` tags (no branches: only a tagged,
  gated release needs the key), and the maintainers as **required reviewers**, so every publish waits for an approval
  and nobody can sign with a workflow change on some branch.
- Keep an offline copy of the private key (a password manager or an encrypted drive). GitHub never shows a secret
  again: without a copy, a lost secret means a rotation.
- Make a key with `ssh-keygen -t ed25519 -N "" -C SceneryEditorX-Release -f release_key` on a trusted computer, paste
  `release_key` into the secret, put `release_key.pub` in `RELEASE_SIGNING_KEYS` and in the workflow's
  `RELEASE_PUBLIC_KEY`, and delete the local private file once it is stored safely.

#### Rotating the key

Editors trust only the keys built into them, so a new key must reach users before it signs anything:

1. Make the new key (above). Add its public line to `RELEASE_SIGNING_KEYS` next to the old one and release that
   version, still signed with the old key.
2. Once that release is out (and users had time to update), replace the secret with the new private key and
   `RELEASE_PUBLIC_KEY` with the new public key. Releases from then on are signed with the new key; editors with both
   keys accept them.
3. Remove the old key from `RELEASE_SIGNING_KEYS` in a later release.

Editors older than step 1 can't verify releases signed with the new key: their users install one release by hand.
**If the key leaks**, remove it from `RELEASE_SIGNING_KEYS` and the secret at once and release with a new key as
soon as possible; editors still trusting the leaked key are at risk until they update, so say so in the release notes.

To try signatures with the mock server, make a throwaway key (never the release key), sign the mock's
`SHA256SUMS.txt` with it, and start the editor with `--update-test-key <key.pub>` besides `--update-url`; the extra
key is accepted only together with a test server on `127.0.0.1` or `[::1]`.

## Repository settings

Set once by a repository administrator (the workflow can't change them):

- **The `release` branch ruleset.** The *version release* ruleset covers `release` (and `alpha`, `beta`, `stable`) with
  creation, update, deletion and force-push rules and signed commits required. Without a bypass nobody can create or
  update `release`; since 2026-11-27 the **Repository admin** role bypasses it (mode *Always*), so maintainers can
  create `release` from `dev` and merge into it, and everyone else is still blocked. *Always* is needed to create the
  branch (a push, not a pull request); once `release` exists you can switch the bypass to *For pull requests only*, so
  even admins change it only by merging a pull request. With signed commits required, merge pull requests with a
  merge or squash commit made on GitHub (GitHub signs those).
- **Who can push release tags (recommended).** A tag ruleset on `refs/tags/v*` that restricts creation, update and
  deletion to maintainers keeps anyone else with write access from starting the workflow. The gate checks every tag
  anyway, so a stray tag can't publish, but it would still run the build.
- **The `release` environment.** The *publish* job runs in it (`environment: release`) and it holds the signing key
  (secret `SCENERY_EDITOR_X_RELEASE`). Limit its deployment refs to the `v*` tags and add the maintainers as required
  reviewers: the workflow then waits for an approval before it signs and creates the release.
- **Actions.** The repository allows only GitHub's own actions and a few listed ones; the release workflow uses only
  `actions/*`. Its only secret is the signing key in the `release` environment; the publish job and the drafts check (which
  runs nothing from the repository) use the workflow's own token with `contents: write`.
