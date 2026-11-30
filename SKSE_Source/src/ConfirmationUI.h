#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace MAGELIGHT_API {
struct MagelightApi4;
struct EventData;
}  // namespace MAGELIGHT_API

namespace AwwwNet {

/**
 * Lightweight MagelightUI confirmation modal for NPC-initiated Awww.Begin actions.
 * Soft-depends on Magelight.dll v4: if Magelight is absent, IsAvailable() returns false
 * so callers can fall back to direct execution cleanly.
 */
class ConfirmationUI : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
public:
    static ConfirmationUI& GetSingleton() {
        static ConfirmationUI instance;
        return instance;
    }

    /// Connects to Magelight.dll v4 (if installed) and creates the hidden confirmation view.
    /// Call once at kDataLoaded.
    void Initialize();

    /// Cancels any active modal and releases focus. Call on kPreLoadGame / kNewGame.
    void Revert();

    /// True if Magelight v4 view was successfully created.
    bool IsAvailable() const noexcept;

    /// True if a confirmation modal is currently displayed or pending.
    bool HasPendingModal() const noexcept;

    /// Shows a non-blocking Magelight confirmation modal for an NPC-initiated Awww! scene.
    /// Callbacks always execute on the Skyrim game thread after Magelight UI mode exits.
    bool ShowBeginConfirmation(const std::string& a_npcName,
                               const std::string& a_reason,
                               std::function<void()> a_onAccept,
                               std::function<void()> a_onDecline);

protected:
    RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event,
                                          RE::BSTEventSource<RE::MenuOpenCloseEvent>* a_source) override;

private:
    ConfirmationUI() = default;

    struct PendingModal {
        std::uint64_t         id{0};
        std::string           npcName;
        std::string           reason;
        std::function<void()> onAccept;
        std::function<void()> onDecline;
    };

    static void OnMagelightEvent(const MAGELIGHT_API::EventData* a_ev, void* a_user);
    static void OnUIModeExitCallback(std::uint64_t a_view);
    static void OnJsAction(const char* a_argument);
    static void GameTaskTrampoline(void* a_userData);

    void PostToGameThread(std::function<void()> a_task);
    void HandleJsActionOnGameThread(std::uint64_t a_id, bool a_accepted);
    void HandleUIModeExited();
    void SendPendingModalToUI();
    void ReleaseFocusAndHide();
    void DrainPostReleaseTasks(bool a_forceIgnoreFocusMenu = false);
    void ArmPostReleaseFailsafe();

    const MAGELIGHT_API::MagelightApi4* m_api{nullptr};
    std::uint32_t                       m_modHandle{0};
    std::uint64_t                       m_view{0};

    std::atomic<bool>          m_domReady{false};
    std::atomic<bool>          m_viewShown{false};
    std::atomic<bool>          m_focusOwned{false};
    std::atomic<bool>          m_uiModeRequested{false};
    std::atomic<bool>          m_releasePending{false};
    std::atomic<bool>          m_menuSinkRegistered{false};
    std::atomic<bool>          m_exitCallbackRegistered{false};
    std::atomic<std::uint64_t> m_nextModalId{1};
    std::atomic<std::uint64_t> m_failsafeGen{0};
    std::atomic<std::uint64_t> m_sessionEpoch{1};

    mutable std::mutex                 m_mutex;
    std::optional<PendingModal>        m_pending;
    std::vector<std::function<void()>> m_postReleaseTasks;
};

}  // namespace AwwwNet
