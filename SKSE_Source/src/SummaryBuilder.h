#pragma once

#include "RefusalManager.h"
#include "SceneTracker.h"

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace AwwwNet {

struct SceneStartedPayload {
    int         version{1};
    std::string rel;
    bool        lover{false};
    bool        seated{false};
    bool        asleep{false};
};

struct TouchStartedPayload {
    int         version{1};
    std::string touch;
    std::string rel;
    bool        lover{false};
    bool        held{false};
    bool        sit{false};
    int         count{1};
};

struct SceneEndedPayload {
    int         version{1};
    std::string end;     // left | enough | fight | cut
    std::string mood;
    std::string rel;
    int         gentle{0};
    int         rough{0};
    int         kisses{0};
    int         french{0};
    int         pecks{0};
    int         pokes{0};
    int         pinches{0};
    int         boops{0};
    int         flicks{0};
    int         chin{0};
    int         lap{0};
    bool        asleep{false};
    float       secondsTouched{0.0f};
};

namespace SummaryBuilder {

/// Parses Awww!'s `;`-delimited `key=value` payload into a map (forward-compatible with appended keys).
std::unordered_map<std::string, std::string> ParseKeyValueArgs(std::string_view a_strArg);

SceneStartedPayload ParseSceneStarted(std::string_view a_strArg);
TouchStartedPayload ParseTouchStarted(std::string_view a_strArg, float a_numArg);
SceneEndedPayload   ParseSceneEnded(std::string_view a_strArg, float a_numArg);

/// Natural-language description when an Awww! scene starts.
std::string BuildSceneStartDescription(const std::string& a_playerName,
                                       const std::string& a_npcName,
                                       const SceneStartedPayload& a_payload);

/// Natural-language description for a single touch interaction (used for cues & silent context).
std::string BuildTouchDescription(const std::string& a_playerName,
                                  const std::string& a_npcName,
                                  const TouchStartedPayload& a_payload);

/// Concise gestures phrase (e.g. "gentle head pats, a cheek poke, and 5 forehead flicks") for Jev mood context.
std::string BuildGesturesPhrase(const std::string& a_playerName,
                                const SceneEndedPayload& a_payload,
                                const std::optional<ActiveScene>& a_tracked);

/// Readable duration label (e.g. "10 seconds", "a brief moment").
std::string FormatDurationLabel(float a_seconds);

/// Readable ending cause summary for Jev mood context.
std::string BuildEndingPhrase(const std::string& a_playerName,
                              const std::string& a_npcName,
                              const SceneEndedPayload& a_payload);

/// Maps a Jev mood key (e.g. "warm", "flustered") to a natural English phrase.
std::string MapJevMoodToPhrase(std::string_view a_jevKey);

/// Rich natural-language summary of a completed Awww! scene, merging Awww_SceneEnded with SceneTracker counts.
/// If a_moodOverride is non-empty (e.g. from Jev Decisions), it replaces Awww!'s built-in mood.
std::string BuildSceneEndSummary(const std::string& a_playerName,
                                 const std::string& a_npcName,
                                 const SceneEndedPayload& a_payload,
                                 const std::optional<ActiveScene>& a_tracked,
                                 const std::string& a_moodOverride = "");

/// Concise sensory/emotional cue for notable scene endings.
std::string BuildSceneEndCue(const std::string& a_playerName,
                             const std::string& a_npcName,
                             const SceneEndedPayload& a_payload,
                             const std::optional<ActiveScene>& a_tracked,
                             const std::string& a_moodOverride = "");

/// Formats an actor's active refusals into a clean readable phrase for prompts/logs.
std::string FormatRefusalsSummary(const std::vector<ActiveRefusalSnapshot>& a_refusals);

}  // namespace SummaryBuilder

}  // namespace AwwwNet
