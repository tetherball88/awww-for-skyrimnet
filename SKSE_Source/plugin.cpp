#include "PCH.h"

#include "src/AwwwBridge.h"
#include "src/AwwwEventListener.h"
#include "src/Config.h"
#include "src/ConfirmationUI.h"
#include "src/RefusalManager.h"
#include "src/SceneTracker.h"
#include "src/SkyrimNetIntegration.h"

#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/spdlog.h>

namespace {

void SetupLogging() {
    auto logDir = SKSE::log::log_directory();
    if (!logDir) {
        return;
    }

    std::filesystem::path logPath = *logDir;
    if (!std::filesystem::is_directory(logPath)) {
        logPath = logPath.parent_path();
    }
    logPath /= "AwwwNet.log";

    std::error_code ec;
    std::filesystem::create_directories(logPath.parent_path(), ec);
    if (ec) {
        return;
    }

    auto sink   = std::make_shared<spdlog::sinks::basic_file_sink_mt>(logPath.string(), true);
    auto logger = std::make_shared<spdlog::logger>("AwwwNet", std::move(sink));
    logger->set_level(spdlog::level::info);
    logger->flush_on(spdlog::level::info);
    logger->set_pattern("[%H:%M:%S] [%l] %v");

    spdlog::set_default_logger(std::move(logger));
}

void OnSKSEMessage(SKSE::MessagingInterface::Message* a_message) {
    if (!a_message) return;

    switch (a_message->type) {
        case SKSE::MessagingInterface::kPostLoad:
            SKSE::log::info("AwwwNet: kPostLoad — registering listener for Awww! API.");
            AwwwNet::AwwwBridge::RegisterMessagingListener();
            break;

        case SKSE::MessagingInterface::kPostPostLoad:
            SKSE::log::info("AwwwNet: kPostPostLoad — Awww! API connected={} (v{}).",
                            AwwwNet::AwwwBridge::IsConnected(),
                            AwwwNet::AwwwBridge::GetAPIVersion());
            break;

        case SKSE::MessagingInterface::kDataLoaded: {
            SKSE::log::info("AwwwNet: kDataLoaded — initializing SkyrimNet integration.");
            if (AwwwNet::AwwwBridge::IsPluginDetected() && !AwwwNet::AwwwBridge::IsConnected()) {
                SKSE::log::warn(
                    "AwwwNet: Awww.dll is loaded, but did not send the v2.2.1+ C++ API (InterfaceV1). "
                    "Update Awww! to v2.2.1+ (v2.2.2+ for dynamic relationship sync) or reactions and NPC actions will not work.");
            }
            AwwwNet::AwwwBridge::InitRelationshipFaction();

            if (AwwwNet::SkyrimNetIntegration::InitSkyrimNetAPI()) {
                SKSE::log::info("AwwwNet: connected to SkyrimNet PublicAPI v{}.",
                                AwwwNet::SkyrimNetIntegration::GetSkyrimNetAPIVersion());
            } else {
                SKSE::log::warn("AwwwNet: SkyrimNet.dll not found — reactions and actions inactive.");
            }

            AwwwNet::Config::GetSingleton().InitFromConfig();
            AwwwNet::ConfirmationUI::GetSingleton().Initialize();
            AwwwNet::SkyrimNetIntegration::Register();
            AwwwNet::AwwwEventListener::Register();
            break;
        }

        case SKSE::MessagingInterface::kPreLoadGame:
            SKSE::log::debug("AwwwNet: kPreLoadGame — clearing active scene state.");
            AwwwNet::AwwwEventListener::Reset();
            AwwwNet::ConfirmationUI::GetSingleton().Revert();
            AwwwNet::SceneTracker::GetSingleton().ClearAll();
            break;

        case SKSE::MessagingInterface::kNewGame:
            SKSE::log::info("AwwwNet: kNewGame — resetting state and reloading config.");
            AwwwNet::AwwwEventListener::Reset();
            AwwwNet::ConfirmationUI::GetSingleton().Revert();
            AwwwNet::SceneTracker::GetSingleton().ClearAll();
            AwwwNet::RefusalManager::GetSingleton().ClearAll();
            AwwwNet::Config::GetSingleton().InitFromConfig();
            break;

        case SKSE::MessagingInterface::kPostLoadGame:
            SKSE::log::info("AwwwNet: kPostLoadGame — reloading config and scheduling refusal re-apply.");
            AwwwNet::Config::GetSingleton().InitFromConfig();
            if (auto* taskIF = SKSE::GetTaskInterface()) {
                taskIF->AddTask([]() {
                    AwwwNet::RefusalManager::GetSingleton().ReapplyAfterLoad();
                });
            } else {
                AwwwNet::RefusalManager::GetSingleton().ReapplyAfterLoad();
            }
            break;

        default:
            break;
    }
}

}  // namespace

SKSEPluginLoad(const SKSE::LoadInterface* a_skse) {
    SKSE::Init(a_skse);

    SetupLogging();
    SKSE::log::info("AwwwNet plugin loading...");

    AwwwNet::RefusalManager::GetSingleton().RegisterSerialization();

    if (const auto* messaging = SKSE::GetMessagingInterface()) {
        if (!messaging->RegisterListener(OnSKSEMessage)) {
            SKSE::log::critical("AwwwNet: failed to register SKSE messaging listener.");
            return false;
        }
    } else {
        SKSE::log::critical("AwwwNet: SKSE messaging interface unavailable.");
        return false;
    }

    return true;
}
