#pragma once

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace AwwwNet::AwwwBridge {

/// All 17 canonical Awww! 2.2.1 refusal/touch keys.
inline constexpr std::array<std::string_view, 17> kAllTouchKeys = {
    "scene", "pat",   "kiss",  "french", "peck", "chin",  "caress", "poke", "pinch",
    "flick", "boop",  "ears",  "hug",    "lap",  "sit",   "feetup", "thigh"
};

/// Register SKSE messaging listener for "Awww" (call at kPostLoad).
void RegisterMessagingListener();

/// True if Awww! 2.2.1+ delivered a valid InterfaceV1 at kPostPostLoad.
bool IsConnected();

/// Returns Awww! API version, or 0 if not connected.
std::uint32_t GetAPIVersion();

/// Thread-safe wrappers around AwwwApi::InterfaceV1.
bool Refuse(RE::FormID a_actorFormId, const std::string& a_what, const std::string& a_reason, float a_seconds);
bool Allow(RE::FormID a_actorFormId, const std::string& a_what);
bool Interrupt(RE::FormID a_actorFormId, const std::string& a_reason, bool a_endScene);

/// Starts an Awww! scene targeting a_actorFormId by calling Awww.Begin(ObjectReference) via Papyrus VM.
/// Must be called on the Skyrim game thread.
bool Begin(RE::FormID a_actorFormId);

/// Expands a comma/space-separated `what` string (including group aliases:
/// `all` / `""`, `touches`, `kisses`, `face`, `actions`) into deduplicated
/// canonical keys in deterministic order. Unknown tokens are ignored.
std::vector<std::string> ExpandWhatTokens(std::string_view a_rawWhat);

/// Joins canonical keys with spaces (the format expected by Awww!).
std::string JoinKeys(const std::vector<std::string>& a_keys);

/// Returns true if a_key is one of the 17 canonical keys.
bool IsValidCanonicalKey(std::string_view a_key);

/// Human-readable label for a canonical refusal/touch key (e.g. "lap" -> "lying in lap").
std::string_view GetHumanReadableKeyLabel(std::string_view a_key);

}  // namespace AwwwNet::AwwwBridge
