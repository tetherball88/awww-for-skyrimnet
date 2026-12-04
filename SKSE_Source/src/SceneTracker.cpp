#include "PCH.h"

#include "SceneTracker.h"

namespace AwwwNet {

void SceneTracker::OnSceneStarted(RE::FormID a_actorId,
                                  const std::string& a_actorName,
                                  const std::string& a_rel,
                                  bool a_lover,
                                  bool a_seated,
                                  bool a_asleep) {
    if (a_actorId == 0) return;

    std::unique_lock lock(m_mutex);
    ActiveScene scene;
    scene.actorFormId   = a_actorId;
    scene.actorName     = a_actorName;
    scene.rel           = a_rel;
    scene.lover         = a_lover;
    scene.seated        = a_seated;
    scene.asleepAtStart = a_asleep;
    scene.startedAt     = std::chrono::steady_clock::now();

    m_activeScenes[a_actorId] = std::move(scene);
}

ActiveScene SceneTracker::OnTouchStarted(RE::FormID a_actorId,
                                         const std::string& a_actorName,
                                         const std::string& a_touchKey,
                                         const std::string& a_rel,
                                         bool a_lover,
                                         bool a_held,
                                         bool a_sit,
                                         int a_countFromAwww) {
    std::unique_lock lock(m_mutex);

    auto& scene = m_activeScenes[a_actorId];
    if (scene.actorFormId == 0) {
        scene.actorFormId = a_actorId;
        scene.startedAt   = std::chrono::steady_clock::now();
    }
    if (!a_actorName.empty()) scene.actorName = a_actorName;
    if (!a_rel.empty()) scene.rel = a_rel;
    scene.lover           = a_lover;
    scene.insideSitWithMe = a_sit;
    scene.lastTouchKey    = a_touchKey;
    scene.lastTouchHeld   = a_held;
    scene.totalTouches += 1;

    if (!a_touchKey.empty()) {
        int& count = scene.touchCounts[a_touchKey];
        count      = std::max(count + 1, a_countFromAwww);

        scene.recentTouches.push_back(a_touchKey);
        if (scene.recentTouches.size() > kMaxRecentTouches) {
            scene.recentTouches.erase(scene.recentTouches.begin());
        }
    }

    return scene;
}

std::optional<ActiveScene> SceneTracker::ConsumeSceneOnEnd(RE::FormID a_actorId) {
    std::unique_lock lock(m_mutex);
    auto             it = m_activeScenes.find(a_actorId);
    if (it == m_activeScenes.end()) {
        return std::nullopt;
    }
    ActiveScene snapshot = std::move(it->second);
    m_activeScenes.erase(it);
    return snapshot;
}

std::optional<ActiveScene> SceneTracker::GetActiveScene(RE::FormID a_actorId) const {
    std::shared_lock lock(m_mutex);
    auto             it = m_activeScenes.find(a_actorId);
    if (it == m_activeScenes.end()) {
        return std::nullopt;
    }
    return it->second;
}

bool SceneTracker::IsActorInActiveScene(RE::FormID a_actorId) const {
    std::shared_lock lock(m_mutex);
    return m_activeScenes.contains(a_actorId);
}

bool SceneTracker::HasAnyActiveScene() const {
    std::shared_lock lock(m_mutex);
    return !m_activeScenes.empty();
}

bool SceneTracker::CanTriggerSpokenReaction(RE::FormID a_actorId, int a_cooldownSeconds) const {
    std::shared_lock lock(m_mutex);
    auto             it = m_pacing.find(a_actorId);
    if (it == m_pacing.end()) {
        return true;
    }

    const auto now = std::chrono::steady_clock::now();
    if (now < it->second.inFlightUntil) {
        return false;
    }
    if (it->second.hasReacted && a_cooldownSeconds > 0) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - it->second.lastReactionAt).count();
        if (elapsed < a_cooldownSeconds) {
            return false;
        }
    }
    return true;
}

void SceneTracker::MarkReactionDispatched(RE::FormID a_actorId, int a_inFlightGuardSeconds) {
    std::unique_lock lock(m_mutex);
    const auto       now = std::chrono::steady_clock::now();
    auto&            p   = m_pacing[a_actorId];
    p.lastReactionAt     = now;
    p.inFlightUntil      = now + std::chrono::seconds(std::max(1, a_inFlightGuardSeconds));
    p.hasReacted         = true;
}

void SceneTracker::OnActorDialogueEmitted(RE::FormID a_actorId) {
    std::unique_lock lock(m_mutex);
    m_transientCues.erase(a_actorId);
    const auto postSpeechGuard = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    auto&      p               = m_pacing[a_actorId];
    if (postSpeechGuard > p.inFlightUntil) {
        p.inFlightUntil = postSpeechGuard;
    }
}

void SceneTracker::SetTransientCue(RE::FormID a_actorId,
                                   const std::string& a_type,
                                   const std::string& a_touchKey,
                                   const std::string& a_cue,
                                   int a_ttlSeconds) {
    if (a_actorId == 0 || a_cue.empty()) return;

    std::unique_lock lock(m_mutex);
    TransientCue     tc;
    tc.type      = a_type;
    tc.touchKey  = a_touchKey;
    tc.cue       = a_cue;
    tc.expiresAt = std::chrono::steady_clock::now() + std::chrono::seconds(std::max(1, a_ttlSeconds));
    m_transientCues[a_actorId] = std::move(tc);
}

std::optional<TransientCue> SceneTracker::GetTransientCue(RE::FormID a_actorId) const {
    std::shared_lock lock(m_mutex);
    auto             it = m_transientCues.find(a_actorId);
    if (it == m_transientCues.end()) {
        return std::nullopt;
    }
    if (std::chrono::steady_clock::now() > it->second.expiresAt) {
        return std::nullopt;
    }
    return it->second;
}

void SceneTracker::ClearTransientCue(RE::FormID a_actorId) {
    std::unique_lock lock(m_mutex);
    m_transientCues.erase(a_actorId);
}

bool SceneTracker::IsBeginOnCooldown(RE::FormID a_actorId) const {
    if (a_actorId == 0) return false;
    std::shared_lock lock(m_mutex);
    auto             it = m_beginCooldownUntil.find(a_actorId);
    if (it == m_beginCooldownUntil.end()) return false;
    return std::chrono::steady_clock::now() < it->second;
}

void SceneTracker::StartBeginCooldown(RE::FormID a_actorId, int a_cooldownSeconds) {
    if (a_actorId == 0 || a_cooldownSeconds <= 0) return;
    std::unique_lock lock(m_mutex);
    m_beginCooldownUntil[a_actorId] =
        std::chrono::steady_clock::now() + std::chrono::seconds(a_cooldownSeconds);
}

bool SceneTracker::TryClaimRelationshipSync(RE::FormID a_actorId, int a_dedupeSeconds) {
    if (a_actorId == 0) return false;
    std::unique_lock lock(m_mutex);
    const auto       now = std::chrono::steady_clock::now();
    auto             it  = m_lastRelSyncAt.find(a_actorId);
    if (it != m_lastRelSyncAt.end() && a_dedupeSeconds > 0) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - it->second).count();
        if (elapsed < a_dedupeSeconds) {
            return false;
        }
    }
    m_lastRelSyncAt[a_actorId] = now;
    return true;
}

void SceneTracker::MarkRelationshipSynced(RE::FormID a_actorId) {
    if (a_actorId == 0) return;
    std::unique_lock lock(m_mutex);
    m_lastRelSyncAt[a_actorId] = std::chrono::steady_clock::now();
}

void SceneTracker::SetPendingRefreshReopen(RE::FormID a_actorId, int a_ttlSeconds) {
    if (a_actorId == 0) return;
    std::unique_lock lock(m_mutex);
    m_pendingRefreshReopenUntil[a_actorId] =
        std::chrono::steady_clock::now() + std::chrono::seconds(std::max(1, a_ttlSeconds));
}

bool SceneTracker::ConsumePendingRefreshReopen(RE::FormID a_actorId) {
    if (a_actorId == 0) return false;
    std::unique_lock lock(m_mutex);
    auto             it = m_pendingRefreshReopenUntil.find(a_actorId);
    if (it == m_pendingRefreshReopenUntil.end()) return false;
    const bool valid = std::chrono::steady_clock::now() <= it->second;
    m_pendingRefreshReopenUntil.erase(it);
    return valid;
}

void SceneTracker::SetPendingRefreshStart(RE::FormID a_actorId, int a_ttlSeconds) {
    if (a_actorId == 0) return;
    std::unique_lock lock(m_mutex);
    m_pendingRefreshStartUntil[a_actorId] =
        std::chrono::steady_clock::now() + std::chrono::seconds(std::max(1, a_ttlSeconds));
}

bool SceneTracker::ConsumePendingRefreshStart(RE::FormID a_actorId) {
    if (a_actorId == 0) return false;
    std::unique_lock lock(m_mutex);
    auto             it = m_pendingRefreshStartUntil.find(a_actorId);
    if (it == m_pendingRefreshStartUntil.end()) return false;
    const bool valid = std::chrono::steady_clock::now() <= it->second;
    m_pendingRefreshStartUntil.erase(it);
    return valid;
}

void SceneTracker::ClearAll() {
    std::unique_lock lock(m_mutex);
    m_activeScenes.clear();
    m_pacing.clear();
    m_transientCues.clear();
    m_beginCooldownUntil.clear();
    m_lastRelSyncAt.clear();
    m_pendingRefreshReopenUntil.clear();
    m_pendingRefreshStartUntil.clear();
}

}  // namespace AwwwNet
