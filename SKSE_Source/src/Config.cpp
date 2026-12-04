#include "PCH.h"

#include "Config.h"
#include "SkyrimNetIntegration.h"

#include <spdlog/spdlog.h>
#include <yaml-cpp/yaml.h>

namespace AwwwNet {

void Config::LoadManifestDefaults() {
    const std::filesystem::path manifestPath =
        "Data/SKSE/Plugins/SkyrimNet/config/plugins/AwwwNet/manifest.yaml";

    if (!std::filesystem::exists(manifestPath)) {
        SKSE::log::warn("AwwwNet: manifest.yaml not found at '{}', using hardcoded defaults",
                        manifestPath.string());
        return;
    }

    try {
        YAML::Node root   = YAML::LoadFile(manifestPath.string());
        YAML::Node fields = root["schema"]["fields"];
        if (!fields || !fields.IsSequence()) {
            SKSE::log::warn("AwwwNet: manifest.yaml has no schema.fields sequence");
            return;
        }

        m_defaults.clear();
        for (const auto& field : fields) {
            if (!field["path"] || !field["defaultValue"]) continue;
            m_defaults[field["path"].as<std::string>()] =
                field["defaultValue"].as<std::string>();
        }

        SKSE::log::info("AwwwNet: loaded {} default(s) from manifest.yaml", m_defaults.size());
    } catch (const YAML::Exception& e) {
        SKSE::log::error("AwwwNet: failed to parse manifest.yaml: {}", e.what());
    }
}

void Config::InitFromConfig() {
    LoadManifestDefaults();
    ApplyLogLevel();
}

void Config::ApplyLogLevel() const {
    const std::string level = GetValue("awww.general.logLevel", "info");
    spdlog::level::level_enum spdLevel = spdlog::level::info;
    if (level == "debug") {
        spdLevel = spdlog::level::debug;
    } else if (level == "warn") {
        spdLevel = spdlog::level::warn;
    } else if (level == "error") {
        spdLevel = spdlog::level::err;
    }
    if (auto logger = spdlog::default_logger()) {
        logger->set_level(spdLevel);
    }
    SKSE::log::info("AwwwNet: log level set to '{}'", level);
}

std::string Config::GetValue(const char* a_path, const char* a_hardcodedFallback) const {
    auto        it  = m_defaults.find(a_path);
    const char* def = (it != m_defaults.end()) ? it->second.c_str() : a_hardcodedFallback;
    return SkyrimNetIntegration::GetPluginConfigValue("AwwwNet", a_path, def);
}

bool Config::GetBool(const char* a_path, bool a_fallback) const {
    const std::string val = GetValue(a_path, a_fallback ? "true" : "false");
    return val == "true" || val == "1" || val == "True" || val == "TRUE";
}

int Config::GetInt(const char* a_path, int a_fallback, int a_min, int a_max) const {
    try {
        const std::string fallbackStr = std::to_string(a_fallback);
        const int         parsed      = std::stoi(GetValue(a_path, fallbackStr.c_str()));
        return std::clamp(parsed, a_min, a_max);
    } catch (...) {
        return a_fallback;
    }
}

float Config::GetFloat(const char* a_path, float a_fallback, float a_min, float a_max) const {
    try {
        const std::string fallbackStr = std::to_string(a_fallback);
        const float       parsed      = std::stof(GetValue(a_path, fallbackStr.c_str()));
        return std::clamp(parsed, a_min, a_max);
    } catch (...) {
        return a_fallback;
    }
}

// General
bool Config::Enabled() const { return GetBool("awww.general.enabled", true); }
bool Config::MuteSpokenReactions() const { return GetBool("awww.general.muteSpokenReactions", false); }

// Timing & Throttling
int   Config::TouchCooldownSeconds() const { return GetInt("awww.throttling.touchCooldownSeconds", 12, 0, 120); }
int   Config::InFlightGuardSeconds() const { return GetInt("awww.throttling.inFlightGuardSeconds", 6, 1, 30); }
float Config::MinEndSummarySeconds() const { return GetFloat("awww.throttling.minEndSummarySeconds", 1.5f, 0.0f, 30.0f); }
int   Config::ShortLivedTtlSeconds() const { return GetInt("awww.throttling.shortLivedTtlSeconds", 90, 15, 300); }

// Scene Start & End Narration
bool Config::EnableStartNarration() const { return GetBool("awww.narration.enableStartNarration", false); }
bool Config::EnableTouchNarration() const { return GetBool("awww.narration.enableTouchNarration", true); }
bool Config::EnableEndNarration() const { return GetBool("awww.narration.enableEndNarration", true); }
bool Config::EndReactOnEnough() const { return GetBool("awww.narration.endReactOnEnough", true); }
bool Config::EndReactOnFight() const { return GetBool("awww.narration.endReactOnFight", true); }
bool Config::EndReactOnIntimate() const { return GetBool("awww.narration.endReactOnIntimate", true); }
int  Config::EndIntimateMinSeconds() const { return GetInt("awww.narration.endIntimateMinSeconds", 10, 3, 180); }
bool Config::AddMemoryOnNotableEnd() const { return GetBool("awww.narration.addMemoryOnNotableEnd", false); }
bool Config::UseJevMood() const { return GetBool("awww.narration.useJevMood", true); }

// Mid-Scene Touch Categories
bool Config::TouchReactFirstPat() const { return GetBool("awww.touches.firstPat", true); }
bool Config::TouchReactKisses() const { return GetBool("awww.touches.kisses", true); }
bool Config::TouchReactAffectionateFace() const { return GetBool("awww.touches.affectionateFace", true); }
bool Config::TouchReactPlayfulTease() const { return GetBool("awww.touches.playfulTease", true); }
bool Config::TouchReactPoke() const { return GetBool("awww.touches.poke", false); }
bool Config::TouchReactCloseActions() const { return GetBool("awww.touches.closeActions", true); }

// Relationship Sync (Awww! 2.2.2+)
bool Config::UseJevRelationshipSync() const { return GetBool("awww.relationship.useJevSync", true); }
bool Config::AutoReopenOnRankChange() const { return GetBool("awww.relationship.autoReopenOnRankChange", true); }

// NPC Agency Actions
bool Config::AllowBeginAction() const { return GetBool("awww.actions.allowBegin", false); }
std::string Config::OStimNetBeginMode() const {
    const std::string val = GetValue("awww.actions.ostimNetBeginMode", "defer_to_ostimnet");
    if (val == "headpats_only" || val == "allow_all") {
        return val;
    }
    return "defer_to_ostimnet";
}
bool  Config::ConfirmBeginAction() const { return GetBool("awww.actions.confirmBegin", true); }
float Config::BeginMaxDistance() const {
    return static_cast<float>(GetInt("awww.actions.beginMaxDistance", 250, 100, 250));
}
int   Config::BeginCooldownSeconds() const { return GetInt("awww.actions.beginCooldownSeconds", 30, 0, 600); }
int   Config::BeginDeclineCooldownSeconds() const { return GetInt("awww.actions.beginDeclineCooldownSeconds", 90, 0, 1200); }
bool  Config::AllowEndAction() const { return GetBool("awww.actions.allowEnd", true); }
bool  Config::AllowInterruptAction() const { return GetBool("awww.actions.allowInterrupt", true); }
bool  Config::AllowRefuseAction() const { return GetBool("awww.actions.allowRefuse", true); }
bool  Config::AllowLiftRefusalAction() const { return GetBool("awww.actions.allowLiftRefusal", true); }
bool  Config::AllowRefuseOutsideScene() const { return GetBool("awww.actions.allowRefuseOutsideScene", true); }
float Config::RefuseOutsideSceneRadius() const {
    return static_cast<float>(GetInt("awww.actions.refuseOutsideSceneRadius", 600, 100, 3000));
}
float Config::DefaultRefusalSeconds() const {
    return static_cast<float>(GetInt("awww.actions.defaultRefusalSeconds", 600, 0, 86400));
}
float Config::MaxRefusalSeconds() const {
    return static_cast<float>(GetInt("awww.actions.maxRefusalSeconds", 0, 0, 86400));
}

}  // namespace AwwwNet
