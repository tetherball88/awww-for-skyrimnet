# AGENTS.md

## Build & Verification Policy

- **C++ Build Without Path-Hunting:** Never search the filesystem for `cmake.exe`, Visual Studio, `vcpkg`, or `CommonLibSSE`. Activate [.agents/skills/awwwnet-build](.agents/skills/awwwnet-build/SKILL.md) and run:
  `powershell -NoProfile -ExecutionPolicy Bypass -File ".agents/skills/awwwnet-build/scripts/build.ps1"` (add `-Reconfigure` when changing CMake files, or `-Preset debug` for Debug builds).
- **Locked Target DLL (`SkyrimSE.exe` Open):** If Skyrim is running, `SKSE/Plugins/AwwwNet.dll` is locked by Windows, causing CMake's `POST_BUILD` copy (`MSB3073`) to fail *after* `SKSE_Source/build/release/Release/AwwwNet.dll` compiles and links cleanly. `build.ps1` detects this automatically — treat compilation as **succeeded**, never retry in a loop, and never kill `SkyrimSE.exe`; simply note that copying the new DLL awaits closing Skyrim.
- **Version Release Preparation:** When preparing a new `vX.Y.Z` release, bumping versions, or auditing release readiness, activate [.agents/skills/awwwnet-release](.agents/skills/awwwnet-release/SKILL.md) and run `prepare_release.ps1`.

## Coding Guidelines & Conventions

- **PCH & Header Hygiene:** Every `.cpp` under `SKSE_Source/src/` must begin with `#include "PCH.h"`, and headers under `SKSE_Source/src/` must never contain `using namespace`.
- **Thread Safety:**
  - `SKSE::ModCallbackEvent` `ProcessEvent` must copy all event data immediately and dispatch via `SKSE::GetTaskInterface()->AddTask(...)` so game-engine calls run cleanly on the game thread outside event-source locks.
  - SkyrimNet action eligibility callbacks and decorators can execute on SkyrimNet worker threads; keep them thread-safe and read-only on `RE::` state.
  - `AwwwApi::InterfaceV1` calls (`Refuse`, `Allow`, `Interrupt`) are thread-safe and non-blocking.
- **No Unsolicited Alias Functions:** Keep public/action/decorator names minimal and 1:1 with documented specifications.
