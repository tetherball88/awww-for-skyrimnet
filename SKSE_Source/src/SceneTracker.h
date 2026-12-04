#pragma once

#include <chrono>
#include <optional>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace AwwwNet {

struct ActiveScene {
    RE::FormID                            actorFormId{0};
    std::string                           actorName;
    std::string                           rel;
    bool                                  lover{false};
    bool                                  seated{false};
    bool                                  asleepAtStart{false};
    bool                                  insideSitWithMe{false};
    std::chrono::steady_clock::time_point startedAt{};
    std::string                           lastTouchKey;
    bool                                  lastTouchHeld{false};
    int                                   totalTouches{0};
    std::unordered_map<std::string, int>  touchCounts;
    std::vector<std::string>              recentTouches;
};

struct TransientCue {
    std::string                           type;      // "scene_started", "touch", "scene_ended"
    std::string                           touchKey;  // e.g. "kiss", "hug", or ""
    std::string                           cue;
    std::chrono::steady_clock::time_point expiresAt{};
};

class SceneTracker {
public:
    static SceneTracker& GetSingleton() {
        static SceneTracker instance;
        return instance;
    }

    void OnSceneStarted(RE::FormID a_actorId,
                        const std::string& a_actorName,
                        const std::string& a_rel,
                        bool a_lover,
                        bool a_seated,
                        bool a_asleep);

    ActiveScene OnTouchStarted(RE::FormID a_actorId,
                               const std::string& a_actorName,
                               const std::string& a_touchKey,
                               const std::string& a_rel,
                               bool a_lover,
                               bool a_held,
                               bool a_sit,
                               int a_countFromAwww);

    std::optional<ActiveScene> ConsumeSceneOnEnd(RE::FormID a_actorId);

    std::optional<ActiveScene> GetActiveScene(RE::FormID a_actorId) const;
    bool                       IsActorInActiveScene(RE::FormID a_actorId) const;
    bool                       HasAnyActiveScene() const;

    // Smart reaction throttling & anti-overlap guard
    bool CanTriggerSpokenReaction(RE::FormID a_actorId, int a_cooldownSeconds) const;
    void MarkReactionDispatched(RE::FormID a_actorId, int a_inFlightGuardSeconds);

    // Per-actor cooldown for NPC-initiated Awww_BeginAffection
    bool IsBeginOnCooldown(RE::FormID a_actorId) const;
    void StartBeginCooldown(RE::FormID a_actorId, int a_cooldownSeconds);

    // Short dedupe guard so BeginAffection pre-flight -> SceneStarted (or rapid reopen) won't double-fire Jev
    bool TryClaimRelationshipSync(RE::FormID a_actorId, int a_dedupeSeconds);
    void MarkRelationshipSynced(RE::FormID a_actorId);

    // Synthetic close-and-reopen handshake when Jev resolves a different relationship rank on scene open
    void SetPendingRefreshReopen(RE::FormID a_actorId, int a_ttlSeconds = 6);
    bool ConsumePendingRefreshReopen(RE::FormID a_actorId);
    void SetPendingRefreshStart(RE::FormID a_actorId, int a_ttlSeconds = 6);
    bool ConsumePendingRefreshStart(RE::FormID a_actorId);

    // Called when SkyrimNet emits a "dialogue" / "dialogue_npc" event for an actor
    void OnActorDialogueEmitted(RE::FormID a_actorId);

    // One-shot transient cue consumed by awww_transient_cue decorator
    void                        SetTransientCue(RE::FormID a_actorId,
                                                const std::string& a_type,
                                                const std::string& a_touchKey,
                                                const std::string& a_cue,
                                                int a_ttlSeconds = 15);
    std::optional<TransientCue> GetTransientCue(RE::FormID a_actorId) const;
    void                        ClearTransientCue(RE::FormID a_actorId);

    void ClearAll();

private:
    SceneTracker() = default;

    struct ReactionPacing {
        std::chrono::steady_clock::time_point lastReactionAt{};
        std::chrono::steady_clock::time_point inFlightUntil{};
        bool                                  hasReacted{false};
    };

    static constexpr size_t kMaxRecentTouches = 8;

    mutable std::shared_mutex                                            m_mutex;
    std::unordered_map<RE::FormID, ActiveScene>                          m_activeScenes;
    std::unordered_map<RE::FormID, ReactionPacing>                       m_pacing;
    std::unordered_map<RE::FormID, TransientCue>                         m_transientCues;
    std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> m_beginCooldownUntil;
    std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> m_lastRelSyncAt;
    std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> m_pendingRefreshReopenUntil;
    std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> m_pendingRefreshStartUntil;
};

}  // namespace AwwwNet
