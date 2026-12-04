#pragma once

#include <string>
#include <unordered_map>

namespace AwwwNet {

/**
 * Runtime configuration backed by SkyrimNet's plugin config system.
 * Source: Data/SKSE/Plugins/SkyrimNet/config/plugins/AwwwNet/manifest.yaml
 *
 * Each getter queries PublicGetPluginConfigValue live so edits in SkyrimNet's
 * Settings UI take effect immediately without reloading the game.
 */
class Config {
public:
    static Config& GetSingleton() {
        static Config instance;
        return instance;
    }

    void InitFromConfig();
    void ApplyLogLevel() const;

    // General
    bool Enabled() const;
    bool MuteSpokenReactions() const;

    // Timing & Throttling
    int   TouchCooldownSeconds() const;
    int   InFlightGuardSeconds() const;
    float MinEndSummarySeconds() const;
    int   ShortLivedTtlSeconds() const;

    // Scene Start & End Narration
    bool EnableStartNarration() const;
    bool EnableTouchNarration() const;
    bool EnableEndNarration() const;
    bool EndReactOnEnough() const;
    bool EndReactOnFight() const;
    bool EndReactOnIntimate() const;
    int  EndIntimateMinSeconds() const;
    bool AddMemoryOnNotableEnd() const;
    bool UseJevMood() const;

    // Mid-Scene Touch Categories (Spoken DirectNarration)
    bool TouchReactFirstPat() const;
    bool TouchReactKisses() const;
    bool TouchReactAffectionateFace() const;
    bool TouchReactPlayfulTease() const;
    bool TouchReactPoke() const;
    bool TouchReactCloseActions() const;

    // Relationship Sync (Awww! 2.2.2+)
    bool UseJevRelationshipSync() const;
    bool AutoReopenOnRankChange() const;

    // NPC Agency Actions (Begin / End / Interrupt / Refuse / Allow)
    bool        AllowBeginAction() const;
    std::string OStimNetBeginMode() const;
    bool        ConfirmBeginAction() const;
    float BeginMaxDistance() const;
    int   BeginCooldownSeconds() const;
    int   BeginDeclineCooldownSeconds() const;
    bool  AllowEndAction() const;
    bool  AllowInterruptAction() const;
    bool  AllowRefuseAction() const;
    bool  AllowLiftRefusalAction() const;
    bool  AllowRefuseOutsideScene() const;
    float RefuseOutsideSceneRadius() const;
    float DefaultRefusalSeconds() const;
    float MaxRefusalSeconds() const;

private:
    Config() = default;

    void        LoadManifestDefaults();
    std::string GetValue(const char* a_path, const char* a_hardcodedFallback) const;
    bool        GetBool(const char* a_path, bool a_fallback) const;
    int         GetInt(const char* a_path, int a_fallback, int a_min, int a_max) const;
    float       GetFloat(const char* a_path, float a_fallback, float a_min, float a_max) const;

    std::unordered_map<std::string, std::string> m_defaults;
};

}  // namespace AwwwNet
