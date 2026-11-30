#pragma once

namespace AwwwNet {

class AwwwEventListener : public RE::BSTEventSink<SKSE::ModCallbackEvent> {
public:
    static void Register();

protected:
    RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event,
                                          RE::BSTEventSource<SKSE::ModCallbackEvent>* a_source) override;

private:
    AwwwEventListener() = default;

    void HandleSceneStarted(RE::FormID a_actorId, const std::string& a_strArg);
    void HandleTouchStarted(RE::FormID a_actorId, const std::string& a_strArg, float a_numArg);
    void HandleSceneEnded(RE::FormID a_actorId, const std::string& a_strArg, float a_numArg);

    static bool IsTouchEligibleForSpokenReaction(const std::string& a_touchKey, int a_count);
};

}  // namespace AwwwNet
