# Changelog

## v1.1.2

### Changed

- **SKSE Runtime & Compatibility** — Rebuilt `AwwwNet.dll` against MIT-licensed `FatelessAI/CommonLibVR` with Address Library v5 support (covering Skyrim SE `1.5.97`, AE `1.6.x` / `1.7.x`, and VR).

## v1.1.1

### Added

- **Auto-reopen scene on relationship rank change** — Added **Auto-reopen scene if relationship level changes** (`awww.relationship.autoReopenOnRankChange`, enabled by default) under **Relationship Sync**. When pressing `G` on an NPC whose Jev-evaluated Awww! tier differs from what the scene opened with (e.g. `stranger` → `lover`) and no touch has started yet, AwwwNet briefly closes and reopens the scene once so kisses, hugs, lap resting, sitting together, and matching expressions unlock on the very first press (without recording a false end-of-scene summary).

### Changed

- **NPC affection invitations disabled by default** — Changed **Allow NPCs to invite affection scenes (`Awww_BeginAffection`)** (`awww.actions.allowBegin`) to default to `false` so NPCs no longer initiate Awww! scenes unless explicitly enabled in settings.

## v1.1.0

### Added

- **Dynamic Awww! 2.2.2+ relationship sync via SkyrimNet Jev** — Added **Sync Awww! relationship level via SkyrimNet Jev** (`awww.relationship.useJevSync`, enabled by default) using Awww! 2.2.2's new `AwwwRelationship` faction (`0x807~Awww.esp`). Zero background polling: runs pre-flight before `Awww_BeginAffection` launches (in parallel while the confirmation popup is open) and once on `Awww_SceneStarted` to set the NPC's Awww! tier (`stranger`, `friend`, `follower`, or `lover`) based on their SkyrimNet profile, relationship mods, memories, and recent dialogue (saved automatically with the NPC; gracefully no-ops on Awww! 2.2.1).
- **OStimNet `StartCareScene` compatibility mode** — Added **OStimNet StartCareScene compatibility** (`awww.actions.ostimNetBeginMode`) under **SkyrimNet Settings → Plugins → AwwwNet → NPC Agency** with three options (only applies when OStimNet is installed):
  - `defer_to_ostimnet` *(default)*: automatically hides `Awww_BeginAffection` whenever OStimNet's `StartCareScene` is active so the two actions never compete.
  - `headpats_only`: keeps `Awww_BeginAffection` available for head pats, lap resting, sitting together, and playful face touches while explicitly deferring hugs & kisses to OStimNet's `StartIntimateScenes`.
  - `allow_all`: exposes full `Awww_BeginAffection` alongside OStimNet.

### Fixed

- **Guard `Awww_BeginAffection` on Awww! v2.2.1+ API connection** — Prevents NPCs from popping up the `Awww_BeginAffection` modal when an outdated Awww! (< v2.2.1) is installed, and logs a clear startup warning if `Awww.dll` is loaded without `InterfaceV1`.
- **Humanoid (`ActorTypeNPC`) safeguard in event listener** — Added an explicit `ActorTypeNPC` check on `Awww_SceneStarted`, `Awww_TouchStarted`, and `Awww_SceneEnded` as defense-in-depth so animals/creatures can never trigger spoken reactions or summaries.
- **Independent Jev availability check** — Decoupled Jev API availability from the ending-mood toggle so ending mood and relationship sync can be enabled or disabled independently.

## v1.0.1

### Fixed

- **NPC affection & boundary actions now appear in SkyrimNet prompts** — Cleared unregistered eligibility tags (`awww`, `affection`, `boundary`) from `Awww_BeginAffection`, `Awww_EndAffection`, `Awww_InterruptTouch`, `Awww_RefuseTouch`, and `Awww_AllowTouch` so SkyrimNet's ActionManager no longer filters them out as ineligible.

## v1.0.0

### Added

- **Live mid-scene reactions with smart pacing** — NPCs react naturally out loud to notable gestures from Awww! (first head pat, kisses, French kisses, pecks, cheek caresses, chin lifts, ear scratches, nose boops, forehead flicks, cheek pinches, hugs, lap resting, sitting together, putting feet up, and thigh touches) while respecting cooldowns, avoiding talking over active speech, and never waking sleeping NPCs. Repeated gentle strokes quietly update the NPC's awareness without spamming dialogue.
- **End-of-scene summaries & closing reactions** — Summarizes completed Awww! interactions (gestures shared, duration, mood, falling asleep, or getting pushed too far) into SkyrimNet history, with optional closing dialogue for notable or conflict endings and an opt-in long-term memory toggle.
- **Smart Jev ending mood evaluation** — Uses a fast SkyrimNet Jev decision (`awwwnet_scene_mood`) combining the shared touches, character profile, and recent player–NPC dialogue to judge the NPC's genuine mood at the end of a scene (automatically falling back to Awww!'s built-in mood when no Decisions route is configured).
- **Full NPC agency (Start, End, Interrupt, Refuse & Allow)** — NPCs can invite you into an Awww! moment (`Awww_BeginAffection`), wrap up and step apart politely or firmly (`Awww_EndAffection`), pull back from a single touch (`Awww_InterruptTouch`), set boundaries refusing specific touches or groups with an in-character reason (`Awww_RefuseTouch`), and lift those boundaries when they warm up again (`Awww_AllowTouch`).
- **Save-persistent NPC boundaries** — Active timed and indefinite NPC refusals survive saving and reloading automatically.
- **Optional Magelight confirmation popup** — Clean Accept / Decline confirmation dialog when an NPC invites you into an Awww! scene (with customizable accept and decline cooldowns, plus graceful fallback when Magelight UI is not installed).
- **Live SkyrimNet Settings panel** — 35 in-game settings under **SkyrimNet Settings → Plugins → AwwwNet** covering cooldowns, touch categories, start/end reactions, Jev ending mood, and NPC agency controls.
