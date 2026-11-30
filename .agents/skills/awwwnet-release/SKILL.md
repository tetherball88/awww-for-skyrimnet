---
name: awwwnet-release
description: >-
  Prepare, bump, and verify a new Awww for SkyrimNet (AwwwNet) version release (vX.Y.Z). Activate when asked to prepare a release, bump version numbers, generate or finalize CHANGELOG.md for a release, audit release readiness (AwwwNet.dll, Magelight modal, manifest.json, manifest.yaml parity, requirements), or prepare GitHub/Nexus release notes.
---

# AwwwNet Version Release Runbook

Use this workflow whenever preparing a new AwwwNet release (`vX.Y.Z`).

## How AwwwNet Releases Work

- Pushing a `v*` tag (`.\tag-push.bat vX.Y.Z`) triggers [.github/workflows/release-zip.yml](../../../.github/workflows/release-zip.yml) on `ubuntu-latest`.
- The workflow **does not compile code in CI**; it directly packages the committed `Magelight/` and `SKSE/` directories into `AwwwNet_vX.Y.Z.zip`.
- On a live tag push (or `workflow_dispatch` with `dry_run: false`), the workflow:
  1. Extracts the `## vX.Y.Z` section from `CHANGELOG.md` (and converts it to plain text for Nexus).
  2. Creates the GitHub Release with `AwwwNet_vX.Y.Z.zip` attached.
  3. If `vars.NEXUSMODS_MOD_ID` is configured in GitHub, renames the archive to `AwwwNet_X.Y.Z.zip` and publishes it to **Nexus Mods** via `Nexus-Mods/upload-action@v1.0.0-beta.11` using the `nexusmods` environment (`secrets.NEXUSMODS_API_KEY`, `vars.NEXUSMODS_MOD_ID`, `vars.NEXUSMODS_FILE_ID`).
- You can run a manual `workflow_dispatch` with `dry_run: true` on GitHub Actions to verify packaging and changelog extraction without publishing.
- Every compiled artifact (`SKSE/Plugins/AwwwNet.dll`) **must** be up to date and committed before tagging.

---

## Release Preparation Steps

### 1. Inspect Changes Since Previous Release

```powershell
git tag --list "v*" --sort=-creatordate | Select-Object -First 5
git log <prev_tag>..HEAD --stat
git status -s
```

### 2. Bump Version Metadata

Run [prepare_release.ps1](./scripts/prepare_release.ps1) with `-ApplyVersion`:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File ".agents/skills/awwwnet-release/scripts/prepare_release.ps1" -Version vX.Y.Z -ApplyVersion
```

This updates version strings across:
- `SKSE/Plugins/SkyrimNet/external/tetherball88.awwwnet/manifest.json` (`"version"`)
- `SKSE/Plugins/SkyrimNet/config/plugins/AwwwNet/manifest.yaml` (`plugin.version`)
- `SKSE_Source/CMakeLists.txt` (`project(AwwwNet VERSION ... LANGUAGES CXX)`)
- `SKSE_Source/version.rc` (`FILEVERSION`, `PRODUCTVERSION`, `FileVersion`, `ProductVersion`)

### 3. Update `CHANGELOG.md` & Docs

1. Prepend a `## vX.Y.Z` section (`### Added`, `### Changed`, `### Fixed`) above the previous release in `CHANGELOG.md`.
2. Update `README.md` and `NEXUS_DESCRIPTION.bbcode` if features, settings, or requirements changed.

### 4. Rebuild `AwwwNet.dll`

Activate [awwwnet-build](../awwwnet-build/SKILL.md) and rebuild with `-Reconfigure` so updated `version.rc` / `CMakeLists.txt` version metadata is embedded in `AwwwNet.dll`:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File ".agents/skills/awwwnet-build/scripts/build.ps1" -Reconfigure
```

Ensure `SkyrimSE.exe` is closed so `SKSE/Plugins/AwwwNet.dll` receives the post-build copy cleanly.

### 5. Run Full Pre-Release Audit

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File ".agents/skills/awwwnet-release/scripts/prepare_release.ps1" -Version vX.Y.Z
```

Confirm all checks report `[PASS]`.

### 6. Release Commands (Only When Requested)

```powershell
git add -A
git commit -m "release vX.Y.Z"
git push
.\tag-push.bat vX.Y.Z
```
