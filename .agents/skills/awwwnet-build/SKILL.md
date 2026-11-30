---
name: awwwnet-build
description: Build AwwwNet.dll with preconfigured VS2022 CMake, vcpkg, CommonLibSSE-NG, header hygiene checks, and locked-DLL handling.
---

# AwwwNet Build Skill

Run the build script from the repository root (`E:\Skyrim\development\mods\Awww for SkyrimNet`):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File ".agents/skills/awwwnet-build/scripts/build.ps1"
```

Options:
- `-Preset release|debug` (default: `release`)
- `-Reconfigure` — force CMake reconfigure after editing `CMakeLists.txt`, `CMakePresets.json`, or `vcpkg.json`
- `-SkipHygieneCheck` — skip PCH / `using namespace` static checks
