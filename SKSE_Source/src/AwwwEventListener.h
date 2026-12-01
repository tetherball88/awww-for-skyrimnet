#pragma once

#include "SummaryBuilder.h"

#include <atomic>
#include <cstdint>
#include <optional>
#include <string>

namespace AwwwNet {

class AwwwEventListener : public RE::BSTEventSink<SKSE::ModCallbackEvent> {
public:
    static AwwwEventListener& GetSingleton();
    static void               Register();
    static void               Reset();
    static std::uint64_t      GetSessionEpoch();

protected:
    RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event,
                                          RE::BSTEventSource<SKSE::ModCallbackEvent>* a_source) override;

private:
    AwwwEventListener() = default;

    void HandleSceneStarted(RE::FormID a_actorId, const std::string& a_strArg);
    void HandleTouchStarted(RE::FormID a_actorId, const std::string& a_strArg, float a_numArg);
    void HandleSceneEnded(RE::FormID a_actorId, const std::string& a_strArg, float a_numArg);

    void FinalizeSceneEnded(std::uint64_t a_epoch,
                            RE::FormID a_actorId,
                            const std::string& a_playerName,
                            const std::string& a_npcName,
                            const SceneEndedPayload& a_payload,
                            const std::optional<ActiveScene>& a_tracked,
                            const std::string& a_moodOverride);

    static bool IsTouchEligibleForSpokenReaction(const std::string& a_touchKey, int a_count);

    std::atomic<std::uint64_t> m_sessionEpoch{1};
};

}  // namespace AwwwNet
