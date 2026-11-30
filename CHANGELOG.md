# Changelog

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
