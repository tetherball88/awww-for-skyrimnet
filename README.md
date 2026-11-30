# Awww for SkyrimNet (`AwwwNet`)

SKSE plugin + SkyrimNet external prompt & settings bundle integrating **Awww! (v2.2.1+)** with **SkyrimNet** — zero `.esp` and zero Papyrus scripts required.

## Features

- **Live Mid-Scene Reactions (`Awww_TouchStarted`)**
  - Notable touches (`kiss`, `french`, `peck`, `hug`, `lap`, `sit`, `feetup`, `thigh`, `boop`, `flick`, `pinch`, `chin`, `caress`, `ears`, and first `pat` of a scene) trigger ephemeral `DirectNarration("", npc, player)` paired with a one-shot `awww_transient_cue` decorator and keyed `RegisterShortLivedEvent` context.
  - Smart throttling respects per-actor cooldowns, in-flight LLM/TTS guards, active speech checks (`QSpeakingDone()` / `PublicIsActorBusy`), and sleeping state.
  - Routine repeated touches (subsequent `pat`s, `poke`, or touches arriving during cooldown/speech) log silently via keyed `RegisterShortLivedEvent` so the NPC stays aware without spamming TTS or event history.
- **Scene Start & End Summaries (`Awww_SceneStarted` / `Awww_SceneEnded`)**
  - Tracks active scene state and per-touch counts across all 17 touch keys, merging them with `Awww_SceneEnded`'s payload (`end`, `mood`, `rel`, duration, `asleep`, counts) to write one rich persistent summary via SkyrimNet's `persistent_generic` event API (plus optional first-class memory creation on notable endings).
  - Optional closing `DirectNarration` reaction for notable endings (`enough`, `fight`, or intimate/affectionate sessions; never wakes sleeping NPCs).
- **NPC Boundary & Interruption Agency (`AwwwApi::InterfaceV1`)**
  - Registers 3 native C++ SkyrimNet actions (`PublicRegisterCPPAction`):
    - `Awww_InterruptTouch` — stop the current touch/hug/lap/sit or end the whole scene immediately.
    - `Awww_RefuseTouch` — refuse specific touches or groups (`all`, `touches`, `kisses`, `face`, `actions`, or individual keys) with an in-character note and optional duration.
    - `Awww_AllowTouch` — lift active refusals when the NPC warms up or forgives the player.
  - **SKSE Co-Save Persistence (`AWWN` / `RFSL`):** Saves active indefinite and timed refusals (with remaining duration and `ResolveFormID` safety) in the SKSE co-save and re-applies them automatically to Awww! on `kPostLoadGame`.
- **Live In-Game Configuration**
  - Configured live in SkyrimNet's **Settings -> Plugins -> AwwwNet** via `SKSE/Plugins/SkyrimNet/config/plugins/AwwwNet/manifest.yaml`.

## Requirements

- Skyrim SE / AE + SKSE64 + Address Library for SKSE Plugins
- [Awww!](https://www.nexusmods.com/skyrimspecialedition) **v2.2.1+** (for `AwwwApi::InterfaceV1` refusals/interrupts and full event payloads)
- **SkyrimNet** Beta 25+ (PublicAPI v5+; v11+ recommended for native C++ `PublicRegisterEvent`)

## Building

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File ".agents/skills/awwwnet-build/scripts/build.ps1"
```

Compiled output is copied automatically to `SKSE/Plugins/AwwwNet.dll`.
