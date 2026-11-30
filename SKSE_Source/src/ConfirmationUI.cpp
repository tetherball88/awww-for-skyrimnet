#include "PCH.h"

#include "ConfirmationUI.h"

#pragma warning(push, 0)
#include "api/MagelightUI_API.h"
#pragma warning(pop)

#include <thread>

namespace AwwwNet {

namespace {

std::filesystem::path GetModalHtmlFsPath() {
    wchar_t buf[MAX_PATH]{};
    ::GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return std::filesystem::path(buf).parent_path() /
           L"Data" / L"Magelight" / L"AwwwNet" / L"views" / L"AwwwNet" / L"index.html";
}

std::string PathToUtf8(const std::filesystem::path& a_path) {
    const auto u8 = a_path.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

bool CapabilitySupported(const MAGELIGHT_API::MagelightApi4* a_api,
                         std::uint32_t a_minVersion,
                         const char* a_capabilityName) noexcept {
    if (!a_api || a_api->hostVersionNumber < a_minVersion) {
        return false;
    }
    if (!a_capabilityName || !*a_capabilityName || !a_api->QueryCapability) {
        return true;
    }
    return a_api->QueryCapability(a_capabilityName) == 1;
}

}  // namespace

void ConfirmationUI::Initialize() {
    if (IsAvailable()) return;

    m_api = MAGELIGHT_API::RequestApi4();
    if (!m_api) {
        SKSE::log::info("ConfirmationUI: Magelight.dll v4 not installed — confirmation modal disabled (will start directly if enabled).");
        return;
    }

    if (m_modHandle == 0) {
        MAGELIGHT_API::ModDesc modDesc{};
        modDesc.size           = sizeof(MAGELIGHT_API::ModDesc);
        modDesc.modId          = "AwwwNet";
        modDesc.displayName    = "AwwwNet";
        modDesc.modVersion     = MAGELIGHT_API::PackVersion(1, 0, 0);
        modDesc.minHostVersion = MAGELIGHT_API::PackVersion(0, 28, 0);
        modDesc.callbackThread = MAGELIGHT_API::CallbackThread::GameThread;
        modDesc.onEvent        = &ConfirmationUI::OnMagelightEvent;
        modDesc.user           = this;

        const auto res = m_api->RegisterMod(&modDesc, &m_modHandle);
        if (res != MAGELIGHT_API::Result::Ok || m_modHandle == 0) {
            m_modHandle = 0;
            SKSE::log::warn("ConfirmationUI: Magelight RegisterMod failed (result={}).", static_cast<int>(res));
            return;
        }

        if (m_api->hostVersionNumber >= 3000 && m_api->SetNetworkPolicy) {
            m_api->SetNetworkPolicy(m_modHandle, MAGELIGHT_API::NetworkPolicy::FileOnly);
        }
    }

    if (m_api->hostVersionNumber >= 901 && m_api->SetUIModeExitCallback &&
        !m_exitCallbackRegistered.exchange(true, std::memory_order_acq_rel)) {
        m_api->SetUIModeExitCallback(&ConfirmationUI::OnUIModeExitCallback);
    }

    const auto        htmlFsPath = GetModalHtmlFsPath();
    const std::string htmlPath   = PathToUtf8(htmlFsPath);
    if (!std::filesystem::exists(htmlFsPath)) {
        SKSE::log::warn("ConfirmationUI: modal HTML not found at '{}'", htmlPath);
    }

    MAGELIGHT_API::ViewDesc viewDesc{};
    viewDesc.size         = sizeof(MAGELIGHT_API::ViewDesc);
    viewDesc.name         = "confirm";
    viewDesc.htmlPath     = htmlPath.c_str();
    viewDesc.anchor       = MAGELIGHT_API::Anchor::TopLeft;
    viewDesc.fullscreen   = true;
    viewDesc.clickThrough = false;
    viewDesc.startVisible = false;
    viewDesc.layer        = MAGELIGHT_API::Layer::Popup;
    viewDesc.uiScale      = 1.0f;

    MAGELIGHT_API::ViewId createdView = 0;
    const auto            viewRes     = m_api->CreateViewEx(m_modHandle, &viewDesc, &createdView);
    if (viewRes != MAGELIGHT_API::Result::Ok || createdView == 0) {
        const char* err = m_api->GetLastErrorMessage ? m_api->GetLastErrorMessage(m_modHandle) : "";
        SKSE::log::error("ConfirmationUI: CreateViewEx failed for '{}' (result={}, error='{}')",
                         htmlPath, static_cast<int>(viewRes), err ? err : "");
        return;
    }

    m_view = createdView;
    m_domReady.store(false, std::memory_order_release);
    m_viewShown.store(false, std::memory_order_release);

    if (CapabilitySupported(m_api, 2800, "escapecapture") && m_api->SetEscapeCapture) {
        m_api->SetEscapeCapture(m_view, true);
    }
    if (CapabilitySupported(m_api, 3111, "prepaint") && m_api->SetViewPrepaint) {
        m_api->SetViewPrepaint(m_view, true);
    }
    if (CapabilitySupported(m_api, 10600, "gamepad") && m_api->SetViewGamepad) {
        MAGELIGHT_API::GamepadConfig gp{};
        gp.size              = sizeof(MAGELIGHT_API::GamepadConfig);
        gp.enabled           = true;
        gp.style             = MAGELIGHT_API::kGamepadStyleKeys;
        gp.allowCursor       = true;
        gp.startInCursorMode = true;
        m_api->SetViewGamepad(m_view, &gp);
    }
    if (CapabilitySupported(m_api, 10900, "focusShare") && m_api->SetViewFocusSharing) {
        m_api->SetViewFocusSharing(m_view, MAGELIGHT_API::kFocusShareTake);
    }

    m_api->RegisterJSListener(m_view, "awwwnetAction", &ConfirmationUI::OnJsAction);

    if (!m_menuSinkRegistered.exchange(true, std::memory_order_acq_rel)) {
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->RemoveEventSink<RE::MenuOpenCloseEvent>(this);
            ui->AddEventSink<RE::MenuOpenCloseEvent>(this);
        } else {
            m_menuSinkRegistered.store(false, std::memory_order_release);
        }
    }

    SKSE::log::info("ConfirmationUI: Magelight view {} initialized (host={}).",
                    m_view, m_api->hostVersion ? m_api->hostVersion : "unknown");
}

void ConfirmationUI::Revert() {
    m_sessionEpoch.fetch_add(1, std::memory_order_acq_rel);
    m_failsafeGen.fetch_add(1, std::memory_order_acq_rel);

    {
        std::lock_guard lock(m_mutex);
        m_pending.reset();
        m_postReleaseTasks.clear();
    }

    if (IsAvailable() && m_domReady.load(std::memory_order_acquire)) {
        m_api->InteropCall(m_view, "clearAwwwNetConfirm", "");
    }
    ReleaseFocusAndHide();
}

bool ConfirmationUI::IsAvailable() const noexcept {
    return m_api != nullptr && m_modHandle != 0 && m_view != 0;
}

bool ConfirmationUI::HasPendingModal() const noexcept {
    std::lock_guard lock(m_mutex);
    return m_pending.has_value();
}

bool ConfirmationUI::ShowBeginConfirmation(const std::string& a_npcName,
                                           const std::string& a_reason,
                                           std::function<void()> a_onAccept,
                                           std::function<void()> a_onDecline) {
    if (!IsAvailable()) return false;

    const std::uint64_t modalId = m_nextModalId.fetch_add(1, std::memory_order_acq_rel);
    {
        std::lock_guard lock(m_mutex);
        if (m_pending.has_value()) {
            SKSE::log::debug("ConfirmationUI: modal already active, ignoring duplicate request for '{}'", a_npcName);
            return false;
        }
        m_pending = PendingModal{modalId, a_npcName, a_reason, std::move(a_onAccept), std::move(a_onDecline)};
    }

    if (m_domReady.load(std::memory_order_acquire)) {
        SendPendingModalToUI();
    }

    if (!m_viewShown.exchange(true, std::memory_order_acq_rel)) {
        m_api->ShowView(m_view, true);
    }
    m_api->RaiseView(m_view);

    std::uint32_t flags = MAGELIGHT_API::kUIModeFlagPause |
                          MAGELIGHT_API::kUIModeFlagQueue |
                          MAGELIGHT_API::kUIModeFlagNoTextEntry;
    if (m_releasePending.load(std::memory_order_acquire) &&
        CapabilitySupported(m_api, 10100, "uimodecancel") && m_api->CancelUIModeRequest) {
        flags |= MAGELIGHT_API::kUIModeFlagReclaim;
    }

    m_uiModeRequested.store(true, std::memory_order_release);
    const auto res = m_api->RequestUIMode(m_view, flags);
    if (res != MAGELIGHT_API::Result::Ok) {
        m_uiModeRequested.store(false, std::memory_order_release);
        SKSE::log::warn("ConfirmationUI: RequestUIMode failed (result={}), cancelling modal.", static_cast<int>(res));
        {
            std::lock_guard lock(m_mutex);
            m_pending.reset();
        }
        ReleaseFocusAndHide();
        return false;
    }

    m_releasePending.store(false, std::memory_order_release);
    SKSE::log::info("ConfirmationUI: displaying BeginAffection confirmation modal #{} for '{}'", modalId, a_npcName);
    return true;
}

void ConfirmationUI::SendPendingModalToUI() {
    if (!IsAvailable() || !m_domReady.load(std::memory_order_acquire)) return;

    nlohmann::json payload;
    {
        std::lock_guard lock(m_mutex);
        if (!m_pending.has_value()) return;
        payload["id"]      = m_pending->id;
        payload["npcName"] = m_pending->npcName;
        payload["reason"]  = m_pending->reason;
    }

    if (m_api->IsViewValid && !m_api->IsViewValid(m_view)) return;
    const std::string serialized = payload.dump();
    m_api->InteropCall(m_view, "showAwwwNetConfirm", serialized.c_str());
}

void ConfirmationUI::ReleaseFocusAndHide() {
    if (!IsAvailable()) {
        m_focusOwned.store(false, std::memory_order_release);
        m_uiModeRequested.store(false, std::memory_order_release);
        m_releasePending.store(false, std::memory_order_release);
        m_viewShown.store(false, std::memory_order_release);
        DrainPostReleaseTasks(true);
        return;
    }

    if (m_uiModeRequested.load(std::memory_order_acquire) &&
        CapabilitySupported(m_api, 10100, "uimodecancel") && m_api->CancelUIModeRequest) {
        if (m_api->CancelUIModeRequest(m_modHandle) == MAGELIGHT_API::Result::Ok) {
            m_uiModeRequested.store(false, std::memory_order_release);
        }
    }

    if (m_viewShown.exchange(false, std::memory_order_acq_rel)) {
        m_api->ShowView(m_view, false);
    }

    const bool ownsOrRequested = m_focusOwned.load(std::memory_order_acquire) ||
                                 m_uiModeRequested.load(std::memory_order_acquire);
    if (ownsOrRequested && !m_releasePending.exchange(true, std::memory_order_acq_rel)) {
        const auto relRes = m_api->ReleaseUIMode(m_modHandle);
        if (relRes != MAGELIGHT_API::Result::Ok) {
            m_releasePending.store(false, std::memory_order_release);
            m_focusOwned.store(false, std::memory_order_release);
            m_uiModeRequested.store(false, std::memory_order_release);
            DrainPostReleaseTasks();
        } else {
            ArmPostReleaseFailsafe();
        }
    } else if (!ownsOrRequested) {
        DrainPostReleaseTasks();
    }
}

void ConfirmationUI::HandleJsActionOnGameThread(std::uint64_t a_id, bool a_accepted) {
    std::function<void()> callback;
    {
        std::lock_guard lock(m_mutex);
        if (!m_pending.has_value() || (a_id != 0 && m_pending->id != a_id)) {
            return;
        }
        callback = a_accepted ? std::move(m_pending->onAccept) : std::move(m_pending->onDecline);
        m_pending.reset();
    }

    SKSE::log::info("ConfirmationUI: modal #{} resolved (accepted={})", a_id, a_accepted);

    if (callback) {
        std::lock_guard lock(m_mutex);
        m_postReleaseTasks.push_back(std::move(callback));
    }

    ReleaseFocusAndHide();
}

void ConfirmationUI::HandleUIModeExited() {
    m_focusOwned.store(false, std::memory_order_release);
    m_uiModeRequested.store(false, std::memory_order_release);
    m_releasePending.store(false, std::memory_order_release);

    if (m_viewShown.exchange(false, std::memory_order_acq_rel) && IsAvailable()) {
        m_api->ShowView(m_view, false);
    }

    // If UI mode exited externally (e.g. Escape / hotkey) while a modal was still awaiting user choice, treat as Decline
    std::function<void()> implicitDecline;
    {
        std::lock_guard lock(m_mutex);
        if (m_pending.has_value()) {
            SKSE::log::info("ConfirmationUI: UI mode exited externally while modal #{} open — treating as declined.",
                            m_pending->id);
            implicitDecline = std::move(m_pending->onDecline);
            m_pending.reset();
            if (IsAvailable() && m_domReady.load(std::memory_order_acquire)) {
                m_api->InteropCall(m_view, "clearAwwwNetConfirm", "");
            }
        }
        if (implicitDecline) {
            m_postReleaseTasks.push_back(std::move(implicitDecline));
        }
    }

    DrainPostReleaseTasks();
}

void ConfirmationUI::DrainPostReleaseTasks(bool a_forceIgnoreFocusMenu) {
    if (m_focusOwned.load(std::memory_order_acquire) ||
        m_uiModeRequested.load(std::memory_order_acquire) ||
        m_releasePending.load(std::memory_order_acquire)) {
        return;
    }

    {
        std::lock_guard lock(m_mutex);
        if (m_postReleaseTasks.empty()) return;
    }

    if (!a_forceIgnoreFocusMenu) {
        auto*      ui            = RE::UI::GetSingleton();
        const bool focusMenuOpen = ui && ui->IsMenuOpen("MagelightFocus");
        if (focusMenuOpen) {
            ArmPostReleaseFailsafe();
            return;
        }
    }

    std::vector<std::function<void()>> tasks;
    {
        std::lock_guard lock(m_mutex);
        tasks.swap(m_postReleaseTasks);
    }

    for (auto& fn : tasks) {
        if (fn) fn();
    }
}

void ConfirmationUI::ArmPostReleaseFailsafe() {
    const std::uint64_t gen   = m_failsafeGen.fetch_add(1, std::memory_order_acq_rel) + 1;
    const std::uint64_t epoch = m_sessionEpoch.load(std::memory_order_acquire);

    std::thread([this, gen, epoch]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        if (m_sessionEpoch.load(std::memory_order_acquire) != epoch ||
            m_failsafeGen.load(std::memory_order_acquire) != gen) {
            return;
        }
        PostToGameThread([this, gen, epoch]() {
            if (m_sessionEpoch.load(std::memory_order_acquire) != epoch ||
                m_failsafeGen.load(std::memory_order_acquire) != gen) {
                return;
            }
            m_focusOwned.store(false, std::memory_order_release);
            m_uiModeRequested.store(false, std::memory_order_release);
            m_releasePending.store(false, std::memory_order_release);
            DrainPostReleaseTasks(/*a_forceIgnoreFocusMenu=*/true);
        });
    }).detach();
}

RE::BSEventNotifyControl ConfirmationUI::ProcessEvent(const RE::MenuOpenCloseEvent* a_event,
                                                      RE::BSTEventSource<RE::MenuOpenCloseEvent>*) {
    if (a_event && !a_event->opening && a_event->menuName == "MagelightFocus") {
        // MagelightFocus menu just finished closing — safe to launch Awww.Begin now!
        PostToGameThread([this]() { DrainPostReleaseTasks(); });
    }
    return RE::BSEventNotifyControl::kContinue;
}

void ConfirmationUI::PostToGameThread(std::function<void()> a_task) {
    if (!a_task) return;
    auto* fn = new std::function<void()>(std::move(a_task));

    if (m_api && m_api->hostVersionNumber >= 3001 && m_api->PostGameTask) {
        if (m_api->PostGameTask(&ConfirmationUI::GameTaskTrampoline, fn) == MAGELIGHT_API::Result::Ok) {
            return;
        }
    }

    std::thread([fn]() {
        if (auto* taskIF = SKSE::GetTaskInterface()) {
            taskIF->AddTask([fn]() { ConfirmationUI::GameTaskTrampoline(fn); });
        } else {
            delete fn;
        }
    }).detach();
}

void ConfirmationUI::GameTaskTrampoline(void* a_userData) {
    std::unique_ptr<std::function<void()>> guard(static_cast<std::function<void()>*>(a_userData));
    if (guard && *guard) {
        (*guard)();
    }
}

void ConfirmationUI::OnJsAction(const char* a_argument) {
    std::uint64_t id       = 0;
    bool          accepted = false;
    if (a_argument && a_argument[0] != '\0') {
        const auto j = nlohmann::json::parse(a_argument, nullptr, false);
        if (j.is_object()) {
            if (j.contains("id") && j["id"].is_number_unsigned()) {
                id = j["id"].get<std::uint64_t>();
            }
            if (j.contains("accepted") && j["accepted"].is_boolean()) {
                accepted = j["accepted"].get<bool>();
            }
        }
    }

    auto& self = GetSingleton();
    self.PostToGameThread([&self, id, accepted]() {
        self.HandleJsActionOnGameThread(id, accepted);
    });
}

void ConfirmationUI::OnUIModeExitCallback(std::uint64_t a_view) {
    auto& self = GetSingleton();
    if (a_view != 0 && self.m_view == a_view) {
        self.HandleUIModeExited();
    }
}

void ConfirmationUI::OnMagelightEvent(const MAGELIGHT_API::EventData* a_ev, void* a_user) {
    if (!a_ev) return;
    auto* self = a_user ? static_cast<ConfirmationUI*>(a_user) : &GetSingleton();

    switch (a_ev->type) {
        case MAGELIGHT_API::Event::ViewDomReady:
        case MAGELIGHT_API::Event::ViewReloaded:
            if (self->IsAvailable() && a_ev->view == self->m_view) {
                self->m_api->RegisterJSListener(self->m_view, "awwwnetAction", &ConfirmationUI::OnJsAction);
                self->m_domReady.store(true, std::memory_order_release);
                self->SendPendingModalToUI();
            }
            break;

        case MAGELIGHT_API::Event::ViewLoadFailed:
            SKSE::log::error("ConfirmationUI: Magelight view load failed: {}",
                             a_ev->detail ? a_ev->detail : "");
            break;

        case MAGELIGHT_API::Event::ViewDestroyed:
            if (a_ev->view == self->m_view) {
                self->m_view = 0;
                self->m_domReady.store(false, std::memory_order_release);
                self->HandleUIModeExited();
            }
            break;

        case MAGELIGHT_API::Event::UIModeEntered:
            if (a_ev->view == self->m_view) {
                self->m_uiModeRequested.store(false, std::memory_order_release);
                self->m_releasePending.store(false, std::memory_order_release);
                self->m_focusOwned.store(true, std::memory_order_release);
                self->SendPendingModalToUI();
            }
            break;

        case MAGELIGHT_API::Event::UIModeExited:
        case MAGELIGHT_API::Event::UIModeRefused:
            if (a_ev->view == 0 || a_ev->view == self->m_view) {
                self->HandleUIModeExited();
            }
            break;

        default:
            break;
    }
}

}  // namespace AwwwNet
