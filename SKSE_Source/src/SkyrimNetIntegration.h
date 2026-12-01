#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace AwwwNet::SkyrimNetIntegration {

/// Load SkyrimNet.dll and resolve exported PublicAPI functions. Call once at kDataLoaded.
bool InitSkyrimNetAPI();

/// Returns connected SkyrimNet API version, or 0 if not connected.
int GetSkyrimNetAPIVersion();

/// Reads a single setting from SkyrimNet's plugin config (`Plugin_AwwwNet`).
std::string GetPluginConfigValue(const char* a_plugin, const char* a_path, const char* a_defaultValue);

/// Registers all AwwwNet C++ actions, decorators, and dialogue event callbacks.
void Register();

/// True if actor is currently speaking, marked busy by SkyrimNet, or asleep.
bool IsActorBusyOrSpeaking(RE::Actor* a_actor);

/// True if actor is sleeping (bed/lap sleep state).
bool IsActorSleeping(RE::Actor* a_actor);

/// Registers/updates a keyed short-lived context event via SkyrimNetApi.RegisterShortLivedEvent.
/// Keeps the NPC aware of ongoing routine/throttled touches without spamming TTS or event history.
void RegisterSilentContext(RE::Actor* a_npc,
                           RE::Actor* a_player,
                           const std::string& a_description,
                           const std::string& a_keySuffix = "touch");

/// Sets a 15s transient cue (read by awww_transient_cue decorator), updates keyed short-lived context,
/// and triggers an ephemeral DirectNarration("", npc, player) so the NPC reacts aloud without bloating history.
void DispatchEphemeralReaction(RE::Actor* a_npc,
                               RE::Actor* a_player,
                               const std::string& a_cueType,
                               const std::string& a_touchKey,
                               const std::string& a_cueText,
                               const std::string& a_shortLivedDesc);

/// Persists a completed scene summary to SkyrimNet's event history (without forcing dialogue).
void RegisterPersistentSummary(RE::Actor* a_npc,
                               RE::Actor* a_player,
                               const std::string& a_summary);

/// Optionally adds a first-class vector-embedded memory for a notable scene ending.
void AddNotableMemory(RE::Actor* a_npc,
                      RE::Actor* a_player,
                      const std::string& a_summary,
                      float a_importance,
                      const std::string& a_memoryType,
                      const std::string& a_emotion);

/// True if SkyrimNet exposes Jev Decisions (PublicAPI v12+) and UUID lookup.
bool IsJevAvailable();

/// Asynchronously evaluates the NPC's ending mood using SkyrimNet's Jev decision template (`awwwnet_scene_mood`)
/// combining the shared gestures, duration, ending cause, character profile, and recent player-NPC dialogue.
/// `a_onResolved` is called on a SkyrimNet worker thread with the chosen mood key (e.g. "warm", "flustered")
/// or "" if Jev failed / no decisions route is configured. Do NOT call RE:: functions directly in `a_onResolved`.
/// Returns false immediately (callback NOT invoked) if the decision task could not be queued.
bool EvaluateSceneEndMood(RE::FormID a_actorId,
                          const std::string& a_playerName,
                          const std::string& a_npcName,
                          const std::string& a_gesturesSummary,
                          const std::string& a_durationSummary,
                          const std::string& a_endSummary,
                          std::function<void(std::string moodKey)> a_onResolved);

/// Asynchronously evaluates which Awww! 2.2.2 `AwwwRelationship` faction rank (0=stranger, 1=friend,
/// 2=follower, 3=lover) fits how this NPC currently relates to the player using `awwwnet_relationship_level`.
/// `a_onResolved` is called on a SkyrimNet worker thread with (rank, levelKey) — rank is std::nullopt on failure.
/// Do NOT call RE:: functions directly in `a_onResolved`.
bool EvaluateRelationshipLevel(RE::FormID a_actorId,
                               const std::string& a_playerName,
                               const std::string& a_npcName,
                               const std::string& a_gameHints,
                               std::function<void(std::optional<std::int8_t> rank, std::string levelKey)> a_onResolved);

}  // namespace AwwwNet::SkyrimNetIntegration
