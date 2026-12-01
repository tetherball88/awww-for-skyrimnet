#include "PCH.h"

#include "SkyrimNetIntegration.h"
#include "AwwwBridge.h"
#include "AwwwEventListener.h"
#include "Config.h"
#include "ConfirmationUI.h"
#include "RefusalManager.h"
#include "SceneTracker.h"
#include "SummaryBuilder.h"

#pragma warning(push, 0)
#include "api/SkyrimNet_PublicAPI.h"
#pragma warning(pop)

#include <cctype>
#include <cmath>
#include <format>

namespace AwwwNet::SkyrimNetIntegration {

namespace {

bool g_dialogueCallbacksRegistered = false;

std::string GetSafeActorName(RE::Actor* a_actor, const char* a_fallback = "Someone") {
    if (!a_actor) return a_fallback;
    if (const char* name = a_actor->GetDisplayFullName(); name && name[0] != '\0') {
        return name;
    }
    if (const char* name = a_actor->GetName(); name && name[0] != '\0') {
        return name;
    }
    return a_fallback;
}

bool IsHumanoidAdultNpc(RE::Actor* a_actor) {
    if (!a_actor || a_actor->IsPlayerRef()) return false;
    if (a_actor->IsDead() || a_actor->IsChild() || a_actor->IsInCombat()) return false;

    static RE::BGSKeyword* s_actorTypeNpc = RE::TESForm::LookupByEditorID<RE::BGSKeyword>("ActorTypeNPC");
    if (s_actorTypeNpc && !a_actor->HasKeyword(s_actorTypeNpc)) {
        return false;
    }
    return true;
}

bool IsNearPlayer(RE::Actor* a_actor, float a_maxDistance) {
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!a_actor || !player) return false;
    if (a_actor->GetParentCell() != player->GetParentCell()) {
        // Both in exterior worldspace: check worldspace match
        if (!a_actor->GetWorldspace() || a_actor->GetWorldspace() != player->GetWorldspace()) {
            return false;
        }
    }
    const float distSq = a_actor->GetPosition().GetSquaredDistance(player->GetPosition());
    return distSq <= (a_maxDistance * a_maxDistance);
}

bool IsInOStimScene(RE::Actor* a_actor) {
    if (!a_actor) return false;
    static RE::TESFaction* s_ostimFaction = RE::TESForm::LookupByEditorID<RE::TESFaction>("OStimActorCountFaction");
    return s_ostimFaction && a_actor->IsInFaction(s_ostimFaction);
}

bool IsOStimNetLoaded() {
    static const bool s_hasDll = (GetModuleHandleA("OStimNet.dll") != nullptr);
    if (s_hasDll) return true;
    return PublicHasDecorator && PublicHasDecorator("is_start_care_scene_available");
}

bool IsOStimNetCareActive() {
    if (!IsOStimNetLoaded()) return false;
    static RE::TESGlobal* s_ostimPlayerGlobal =
        RE::TESForm::LookupByEditorID<RE::TESGlobal>("skyrimnet_sexlab_ostim_player");
    if (s_ostimPlayerGlobal && static_cast<int>(s_ostimPlayerGlobal->value) != 1) {
        return false;
    }
    return true;
}

bool CanPlayerStartAwwwScene() {
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player) return false;
    if (player->IsDead() || player->IsInCombat() || player->IsOnMount()) return false;
    auto* state = player->AsActorState();
    if (!state || state->IsSwimming() || state->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) {
        return false;
    }
    if (IsInOStimScene(player)) return false;
    return true;
}

void RegisterDecoratorSafe(const char* a_name,
                           const char* a_description,
                           std::function<std::string(RE::Actor*)> a_callback) {
    if (!PublicRegisterDecorator) return;
    if (PublicRegisterDecorator(a_name, a_description, std::move(a_callback))) {
        SKSE::log::info("SkyrimNetIntegration: registered decorator '{}'", a_name);
    } else {
        SKSE::log::error("SkyrimNetIntegration: failed to register decorator '{}'", a_name);
    }
}

void DispatchPapyrusShortLived(RE::FormID a_npcId,
                               RE::FormID a_playerId,
                               const std::string& a_eventId,
                               const std::string& a_description,
                               int a_ttlMs) {
    auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
    if (!vm) return;

    auto* npc    = a_npcId ? RE::TESForm::LookupByID<RE::Actor>(a_npcId) : nullptr;
    auto* player = a_playerId ? RE::TESForm::LookupByID<RE::Actor>(a_playerId) : RE::PlayerCharacter::GetSingleton();
    if (!npc) return;

    RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> nullCb;
    auto evId   = RE::BSFixedString(a_eventId);
    auto evType = RE::BSFixedString("awww_touch");
    auto desc   = RE::BSFixedString(a_description);
    auto data   = RE::BSFixedString("");
    std::int32_t ttl = a_ttlMs;

    vm->DispatchStaticCall(
        "SkyrimNetApi",
        "RegisterShortLivedEvent",
        RE::MakeFunctionArguments(
            std::move(evId), std::move(evType), std::move(desc), std::move(data),
            std::move(ttl), std::move(npc), std::move(player)),
        nullCb);
}

// =============================================================================
// SkyrimNet Custom C++ Actions
// =============================================================================

std::string BuildActorGameHints(RE::Actor* a_actor) {
    if (!a_actor) return "";
    static RE::TESFaction* s_marriedFac  = RE::TESForm::LookupByID<RE::TESFaction>(0x000C6472);
    static RE::TESFaction* s_followerFac = RE::TESForm::LookupByID<RE::TESFaction>(0x0005C84E);

    const bool married  = s_marriedFac && a_actor->IsInFaction(s_marriedFac);
    const bool follower = a_actor->IsPlayerTeammate() || (s_followerFac && a_actor->IsInFaction(s_followerFac));

    return std::format("vanilla married={}, follower/teammate={}",
                       married ? "yes" : "no",
                       follower ? "yes" : "no");
}

bool ExecuteBeginAffection(RE::Actor* a_actor, std::string a_jsonParams) {
    if (!a_actor || !AwwwBridge::IsConnected() || !CanPlayerStartAwwwScene()) return false;
    if (SceneTracker::GetSingleton().HasAnyActiveScene()) return false;

    const auto  j = nlohmann::json::parse(a_jsonParams, nullptr, false);
    std::string reason;
    if (j.is_object() && j.contains("reason") && j["reason"].is_string()) {
        reason = j["reason"].get<std::string>();
    }

    const RE::FormID    actorId    = a_actor->GetFormID();
    const std::string   npcName    = GetSafeActorName(a_actor);
    auto*               player     = RE::PlayerCharacter::GetSingleton();
    const std::string   playerName = GetSafeActorName(player, "Player");
    const std::string   gameHints  = BuildActorGameHints(a_actor);
    const auto&         cfg        = Config::GetSingleton();
    const int           cooldown   = cfg.BeginCooldownSeconds();
    const int           declineCd  = cfg.BeginDeclineCooldownSeconds();
    const std::uint64_t epoch      = AwwwEventListener::GetSessionEpoch();
    const bool          wantSync   = cfg.UseJevRelationshipSync() &&
                                     AwwwBridge::HasRelationshipFaction() &&
                                     IsJevAvailable();

    if (cfg.ConfirmBeginAction() && ConfirmationUI::GetSingleton().IsAvailable()) {
        auto onAccept = [actorId, npcName, cooldown]() {
            SceneTracker::GetSingleton().StartBeginCooldown(actorId, cooldown);
            if (!CanPlayerStartAwwwScene() || SceneTracker::GetSingleton().HasAnyActiveScene()) {
                SKSE::log::info("Action Awww_BeginAffection: accepted for '{}' but scene state changed, aborting.", npcName);
                return;
            }
            AwwwBridge::Begin(actorId);
        };

        auto onDecline = [actorId, npcName, declineCd]() {
            SceneTracker::GetSingleton().StartBeginCooldown(actorId, declineCd);
            auto* npc    = RE::TESForm::LookupByID<RE::Actor>(actorId);
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (npc) {
                const std::string playerName = GetSafeActorName(player, "the player");
                RegisterSilentContext(
                    npc,
                    player,
                    playerName + " gently declined " + npcName + "'s invitation to get close right now.",
                    "action");
            }
            SKSE::log::info("Action Awww_BeginAffection: player declined modal for '{}' (cooldown={}s).",
                            npcName, declineCd);
        };

        const bool shown = ConfirmationUI::GetSingleton().ShowBeginConfirmation(
            npcName, reason, std::move(onAccept), std::move(onDecline));
        if (shown) {
            // Run pre-flight Jev relationship sync while the modal is on screen so AwwwRelationship
            // is already updated before the player clicks Accept (zero added latency).
            if (wantSync && SceneTracker::GetSingleton().TryClaimRelationshipSync(actorId, 15)) {
                EvaluateRelationshipLevel(
                    actorId,
                    playerName,
                    npcName,
                    gameHints,
                    [epoch, actorId](std::optional<std::int8_t> a_rank, std::string) {
                        if (!a_rank.has_value()) return;
                        if (auto* taskIF = SKSE::GetTaskInterface()) {
                            const std::int8_t rank = *a_rank;
                            taskIF->AddTask([epoch, actorId, rank]() {
                                if (epoch != AwwwEventListener::GetSessionEpoch()) return;
                                AwwwBridge::SetRelationshipRank(actorId, rank);
                            });
                        }
                    });
            }
            return true;
        }
        // If another modal was already active, don't bypass confirmation
        if (ConfirmationUI::GetSingleton().HasPendingModal()) {
            return false;
        }
    }

    SceneTracker::GetSingleton().StartBeginCooldown(actorId, cooldown);

    // No modal: run pre-flight Jev relationship check right before calling Awww.Begin so
    // Awww! opens with the resolved relationship level on the first try.
    if (wantSync && SceneTracker::GetSingleton().TryClaimRelationshipSync(actorId, 15)) {
        const bool queued = EvaluateRelationshipLevel(
            actorId,
            playerName,
            npcName,
            gameHints,
            [epoch, actorId, npcName](std::optional<std::int8_t> a_rank, std::string) {
                if (auto* taskIF = SKSE::GetTaskInterface()) {
                    taskIF->AddTask([epoch, actorId, npcName, a_rank]() {
                        if (epoch != AwwwEventListener::GetSessionEpoch()) return;
                        if (a_rank.has_value()) {
                            AwwwBridge::SetRelationshipRank(actorId, *a_rank);
                        }
                        if (!CanPlayerStartAwwwScene() || SceneTracker::GetSingleton().HasAnyActiveScene()) {
                            SKSE::log::info("Action Awww_BeginAffection: pre-flight finished for '{}' but scene state changed, aborting.",
                                            npcName);
                            return;
                        }
                        AwwwBridge::Begin(actorId);
                    });
                }
            });
        if (queued) {
            return true;
        }
    }

    return AwwwBridge::Begin(actorId);
}

bool ExecuteEndAffection(RE::Actor* a_actor, std::string a_jsonParams) {
    if (!a_actor || !AwwwBridge::IsConnected()) return false;

    const auto  j = nlohmann::json::parse(a_jsonParams, nullptr, false);
    std::string reason;
    if (j.is_object() && j.contains("reason") && j["reason"].is_string()) {
        reason = j["reason"].get<std::string>();
    }

    const RE::FormID actorId = a_actor->GetFormID();
    const bool       ok      = AwwwBridge::Interrupt(actorId, reason, /*a_endScene=*/true);
    SKSE::log::info("Action Awww_EndAffection: actor='{}' (0x{:08X}) reason='{}' -> ok={}",
                    GetSafeActorName(a_actor), actorId, reason, ok);

    if (ok) {
        auto*             player     = RE::PlayerCharacter::GetSingleton();
        const std::string npcName    = GetSafeActorName(a_actor);
        const std::string playerName = GetSafeActorName(player, "the player");
        std::string       note       = npcName + " stepped back and ended the close moment with " + playerName;
        if (!reason.empty()) {
            note += " (" + reason + ")";
        }
        note += ".";
        RegisterSilentContext(a_actor, player, note, "action");
    }

    return ok;
}

bool ExecuteInterruptTouch(RE::Actor* a_actor, std::string a_jsonParams) {
    if (!a_actor || !AwwwBridge::IsConnected()) return false;

    const auto j = nlohmann::json::parse(a_jsonParams, nullptr, false);
    std::string reason;
    bool        endScene = false;
    if (j.is_object()) {
        if (j.contains("reason") && j["reason"].is_string()) {
            reason = j["reason"].get<std::string>();
        }
        if (j.contains("end_scene") && j["end_scene"].is_boolean()) {
            endScene = j["end_scene"].get<bool>();
        }
    }

    const RE::FormID actorId = a_actor->GetFormID();
    const bool       ok      = AwwwBridge::Interrupt(actorId, reason, endScene);
    SKSE::log::info("Action Awww_InterruptTouch: actor='{}' (0x{:08X}) end_scene={} reason='{}' -> ok={}",
                    GetSafeActorName(a_actor), actorId, endScene, reason, ok);

    if (ok) {
        auto* player = RE::PlayerCharacter::GetSingleton();
        const std::string npcName    = GetSafeActorName(a_actor);
        const std::string playerName = GetSafeActorName(player, "the player");
        std::string       note       = npcName + (endScene ? " ended the affectionate interaction with "
                                                           : " pulled back from " + playerName + "'s touch");
        if (endScene) {
            note += playerName;
        }
        if (!reason.empty()) {
            note += " (" + reason + ")";
        }
        note += ".";
        RegisterSilentContext(a_actor, player, note, "action");
    }

    return ok;
}

bool ExecuteRefuseTouch(RE::Actor* a_actor, std::string a_jsonParams) {
    if (!a_actor || !AwwwBridge::IsConnected()) return false;

    const auto j = nlohmann::json::parse(a_jsonParams, nullptr, false);
    if (!j.is_object()) return false;

    std::string what;
    std::string reason;
    float       duration = Config::GetSingleton().DefaultRefusalSeconds();

    if (j.contains("what") && j["what"].is_string()) {
        what = j["what"].get<std::string>();
    }
    if (j.contains("reason") && j["reason"].is_string()) {
        reason = j["reason"].get<std::string>();
    }
    if (j.contains("duration_seconds") && j["duration_seconds"].is_number()) {
        duration = std::max(0.0f, j["duration_seconds"].get<float>());
    }

    const RE::FormID         actorId = a_actor->GetFormID();
    std::vector<std::string> appliedKeys;
    const bool ok = RefusalManager::GetSingleton().ApplyRefusal(actorId, what, reason, duration, &appliedKeys);
    if (!ok) {
        return false;
    }

    // If the NPC is currently in a scene and just refused the whole scene (or the current touch),
    // immediately interrupt the ongoing interaction so the refusal takes visible effect right away.
    if (auto active = SceneTracker::GetSingleton().GetActiveScene(actorId)) {
        const bool refusedScene = std::find(appliedKeys.begin(), appliedKeys.end(), "scene") != appliedKeys.end();
        const bool refusedCurrentTouch = !active->lastTouchKey.empty() &&
            std::find(appliedKeys.begin(), appliedKeys.end(), active->lastTouchKey) != appliedKeys.end();
        if (refusedScene) {
            AwwwBridge::Interrupt(actorId, reason, /*a_endScene=*/true);
        } else if (refusedCurrentTouch) {
            AwwwBridge::Interrupt(actorId, reason, /*a_endScene=*/false);
        }
    }

    auto* player = RE::PlayerCharacter::GetSingleton();
    const std::string npcName    = GetSafeActorName(a_actor);
    const std::string playerName = GetSafeActorName(player, "the player");
    const std::string summary =
        SummaryBuilder::FormatRefusalsSummary(RefusalManager::GetSingleton().GetActiveRefusals(actorId));
    std::string eventMsg = npcName + " set a boundary with " + playerName + " refusing " +
                           (summary.empty() ? what : summary);
    if (!reason.empty()) {
        eventMsg += " (" + reason + ")";
    }
    eventMsg += ".";
    RegisterPersistentSummary(a_actor, player, eventMsg);

    return true;
}

bool ExecuteAllowTouch(RE::Actor* a_actor, std::string a_jsonParams) {
    if (!a_actor || !AwwwBridge::IsConnected()) return false;

    const auto j = nlohmann::json::parse(a_jsonParams, nullptr, false);
    std::string what = "all";
    if (j.is_object() && j.contains("what") && j["what"].is_string() && !j["what"].get<std::string>().empty()) {
        what = j["what"].get<std::string>();
    }

    const RE::FormID         actorId = a_actor->GetFormID();
    std::vector<std::string> liftedKeys;
    const bool ok = RefusalManager::GetSingleton().LiftRefusal(actorId, what, &liftedKeys);
    if (!ok) {
        return false;
    }

    auto* player = RE::PlayerCharacter::GetSingleton();
    const std::string npcName    = GetSafeActorName(a_actor);
    const std::string playerName = GetSafeActorName(player, "the player");
    const bool        allLifted  = !RefusalManager::GetSingleton().HasActiveRefusals(actorId);
    const std::string eventMsg   = allLifted
        ? (npcName + " lifted their physical boundaries with " + playerName + " and is open to affection again.")
        : (npcName + " relaxed some physical boundaries with " + playerName + " (" + what + ").");
    RegisterPersistentSummary(a_actor, player, eventMsg);

    return true;
}

}  // namespace

bool InitSkyrimNetAPI() {
    return FindFunctions();
}

int GetSkyrimNetAPIVersion() {
    return PublicGetVersion ? PublicGetVersion() : 0;
}

std::string GetPluginConfigValue(const char* a_plugin, const char* a_path, const char* a_defaultValue) {
    if (!PublicGetPluginConfigValue) {
        return a_defaultValue ? a_defaultValue : "";
    }
    return PublicGetPluginConfigValue(a_plugin, a_path, a_defaultValue);
}

void Register() {
    const int apiVersion = GetSkyrimNetAPIVersion();
    if (apiVersion <= 0) {
        SKSE::log::warn("SkyrimNetIntegration::Register: SkyrimNet not connected, skipping registration.");
        return;
    }

    // -------------------------------------------------------------------------
    // 1. Decorators (v5+)
    // -------------------------------------------------------------------------
    if (PublicRegisterDecorator) {
        RegisterDecoratorSafe(
            "awww_active_scene",
            "JSON describing this NPC's currently active Awww! head-pat/affection scene with the player "
            "(active, rel, lover, seated, asleep, insideSit, lastTouch, lastTouchLabel, lastTouchHeld, "
            "totalTouches, durationSeconds, recentTouches). Returns {\"active\":false} when idle.",
            [](RE::Actor* a_actor) -> std::string {
                if (!a_actor) return R"({"active":false})";
                auto scene = SceneTracker::GetSingleton().GetActiveScene(a_actor->GetFormID());
                if (!scene) return R"({"active":false})";

                const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::steady_clock::now() - scene->startedAt).count();

                nlohmann::json j;
                j["active"]          = true;
                j["rel"]             = scene->rel;
                j["lover"]           = scene->lover;
                j["seated"]          = scene->seated;
                j["asleep"]          = scene->asleepAtStart || IsActorSleeping(a_actor);
                j["insideSit"]       = scene->insideSitWithMe;
                j["lastTouch"]       = scene->lastTouchKey;
                j["lastTouchLabel"]  = scene->lastTouchKey.empty()
                                           ? ""
                                           : std::string(AwwwBridge::GetHumanReadableKeyLabel(scene->lastTouchKey));
                j["lastTouchHeld"]   = scene->lastTouchHeld;
                j["totalTouches"]    = scene->totalTouches;
                j["durationSeconds"] = elapsed;
                j["recentTouches"]   = scene->recentTouches;
                return j.dump();
            });

        RegisterDecoratorSafe(
            "awww_active_refusals",
            "JSON listing this NPC's currently active Awww! physical touch boundaries/refusals "
            "(hasRefusals, summary, items[{key, label, reason, indefinite, remainingMinutes}]).",
            [](RE::Actor* a_actor) -> std::string {
                if (!a_actor) return R"({"hasRefusals":false,"summary":"","items":[]})";
                auto refusals = RefusalManager::GetSingleton().GetActiveRefusals(a_actor->GetFormID());
                if (refusals.empty()) {
                    return R"({"hasRefusals":false,"summary":"","items":[]})";
                }

                nlohmann::json j;
                j["hasRefusals"] = true;
                j["summary"]     = SummaryBuilder::FormatRefusalsSummary(refusals);
                auto items       = nlohmann::json::array();
                for (const auto& r : refusals) {
                    items.push_back({
                        {"key", r.key},
                        {"label", std::string(AwwwBridge::GetHumanReadableKeyLabel(r.key))},
                        {"reason", r.reason},
                        {"indefinite", r.indefinite},
                        {"remainingMinutes", r.indefinite ? 0 : static_cast<int>(std::ceil(r.remainingSeconds / 60.0f))}
                    });
                }
                j["items"] = std::move(items);
                return j.dump();
            });

        RegisterDecoratorSafe(
            "awww_transient_cue",
            "One-shot transient reaction cue for an Awww! touch or scene ending "
            "({hasCue, type, touchKey, cue}). Auto-cleared once the NPC speaks.",
            [](RE::Actor* a_actor) -> std::string {
                if (!a_actor) return R"({"hasCue":false,"type":"","touchKey":"","cue":""})";
                auto cue = SceneTracker::GetSingleton().GetTransientCue(a_actor->GetFormID());
                if (!cue) {
                    return R"({"hasCue":false,"type":"","touchKey":"","cue":""})";
                }
                nlohmann::json j;
                j["hasCue"]   = true;
                j["type"]     = cue->type;
                j["touchKey"] = cue->touchKey;
                j["cue"]      = cue->cue;
                return j.dump();
            });
    } else {
        SKSE::log::warn("SkyrimNetIntegration::Register: PublicRegisterDecorator unavailable (SkyrimNet v5+ required).");
    }

    // -------------------------------------------------------------------------
    // 2. Native C++ Actions (v2+)
    // -------------------------------------------------------------------------
    if (PublicRegisterCPPAction) {
        const bool        ostimNetLoaded  = IsOStimNetLoaded();
        const std::string ostimBeginMode  = Config::GetSingleton().OStimNetBeginMode();
        // When OStimNet is installed and not in 'allow_all' mode, register the scoped head-pats/lap/sit
        // description so live toggling between 'defer_to_ostimnet' and 'headpats_only' works immediately
        // without competing with OStimNet's StartCareScene (hugs & kisses).
        const bool narrowBeginDesc = ostimNetLoaded && (ostimBeginMode != "allow_all");

        const std::string beginSchema = narrowBeginDesc
            ? R"({
            "type": "object",
            "properties": {
                "reason": {
                    "type": "string",
                    "description": "Short in-character description of what you are inviting (e.g. 'leans in for a head pat', 'wants to sit close together', 'wants to rest in your lap')."
                }
            },
            "required": ["reason"]
        })"
            : R"({
            "type": "object",
            "properties": {
                "reason": {
                    "type": "string",
                    "description": "Short in-character description of what you are inviting (e.g. 'wants a warm hug', 'leans in for a head pat', 'wants to sit close together')."
                }
            },
            "required": ["reason"]
        })";

        const std::string beginDescription = narrowBeginDesc
            ? "Invite the player into a close Awww! physical affection moment for gestures OStimNet does not cover — "
              "head pats, sitting closely together, resting in their lap, cheek caresses, or playful face touches "
              "(nose boops, pokes). Do NOT use this for standard hugs or kisses (use StartIntimateScenes instead). "
              "Use ONLY when you genuinely want this closeness with the player right now and are standing close to them."
            : "Invite the player into a close physical affection / head-patting interaction (so they can pat your head, "
              "hug you, kiss you, sit closely together, or let you rest in their lap). Use ONLY when you genuinely want "
              "physical closeness with the player right now and are standing close to them.";

        const bool regBegin = PublicRegisterCPPAction(
            "Awww_BeginAffection",
            beginDescription,
            [](RE::Actor* a_actor) -> bool {
                const auto& cfg = Config::GetSingleton();
                if (!cfg.Enabled() || !cfg.AllowBeginAction()) return false;
                if (!AwwwBridge::IsConnected()) return false;
                if (cfg.OStimNetBeginMode() == "defer_to_ostimnet" && IsOStimNetCareActive()) return false;
                if (SceneTracker::GetSingleton().HasAnyActiveScene()) return false;
                if (ConfirmationUI::GetSingleton().HasPendingModal()) return false;
                if (!IsHumanoidAdultNpc(a_actor) || IsActorSleeping(a_actor) || a_actor->IsOnMount()) return false;
                if (IsInOStimScene(a_actor) || !CanPlayerStartAwwwScene()) return false;
                const RE::FormID actorId = a_actor->GetFormID();
                if (RefusalManager::GetSingleton().IsKeyRefused(actorId, "scene")) return false;
                if (SceneTracker::GetSingleton().IsBeginOnCooldown(actorId)) return false;
                return IsNearPlayer(a_actor, cfg.BeginMaxDistance());
            },
            ExecuteBeginAffection,
            "",
            "CPP",
            45,
            beginSchema,
            "",
            "",
            "");

        SKSE::log::info("SkyrimNetIntegration: Awww_BeginAffection OStimNet detected={}, mode='{}', scope='{}'",
                        ostimNetLoaded, ostimBeginMode, narrowBeginDesc ? "headpats_only" : "full");

        const std::string endSchema = R"({
            "type": "object",
            "properties": {
                "reason": {
                    "type": "string",
                    "description": "Short in-character note shown as you step apart (e.g. 'She smiles and steps back.' or 'That is enough for now.')."
                }
            },
            "required": ["reason"]
        })";

        const bool regEnd = PublicRegisterCPPAction(
            "Awww_EndAffection",
            "End the current physical affection / head-patting scene with the player and step apart right now. "
            "Use when you want to wrap up the moment — whether warmly because it's time to move on, or firmly "
            "because you've had enough.",
            [](RE::Actor* a_actor) -> bool {
                if (!Config::GetSingleton().Enabled() || !Config::GetSingleton().AllowEndAction()) return false;
                if (!AwwwBridge::IsConnected() || !IsHumanoidAdultNpc(a_actor)) return false;
                return SceneTracker::GetSingleton().IsActorInActiveScene(a_actor->GetFormID());
            },
            ExecuteEndAffection,
            "",
            "CPP",
            60,
            endSchema,
            "",
            "",
            "");

        const std::string interruptSchema = R"({
            "type": "object",
            "properties": {
                "reason": {
                    "type": "string",
                    "description": "Short in-character note shown to the player explaining why you pulled back (e.g. 'She pulls back, flustered.' or 'Not right now.')."
                },
                "end_scene": {
                    "type": "boolean",
                    "description": "False (default) to stop only the current touch, hug, lap, or sit while staying in the scene; true to also end the whole scene."
                }
            },
            "required": ["reason"]
        })";

        const bool regInterrupt = PublicRegisterCPPAction(
            "Awww_InterruptTouch",
            "Immediately pull back from the player's current physical touch, kiss, hug, lap rest, or sitting-together "
            "action without necessarily leaving the scene (use Awww_EndAffection to end the entire scene). Use ONLY "
            "when you want the current touch to stop right this moment.",
            [](RE::Actor* a_actor) -> bool {
                if (!Config::GetSingleton().Enabled() || !Config::GetSingleton().AllowInterruptAction()) return false;
                if (!AwwwBridge::IsConnected() || !IsHumanoidAdultNpc(a_actor)) return false;
                return SceneTracker::GetSingleton().IsActorInActiveScene(a_actor->GetFormID());
            },
            ExecuteInterruptTouch,
            "",
            "CPP",
            58,
            interruptSchema,
            "",
            "",
            "");

        const std::string refuseSchema = R"({
            "type": "object",
            "properties": {
                "what": {
                    "type": "string",
                    "description": "Space-separated touch keys or groups to refuse. Groups: 'all', 'touches', 'kisses', 'face', 'actions'. Keys: 'scene', 'pat', 'kiss', 'french', 'peck', 'chin', 'caress', 'poke', 'pinch', 'flick', 'boop', 'ears', 'hug', 'lap', 'sit', 'feetup', 'thigh'."
                },
                "reason": {
                    "type": "string",
                    "description": "Short in-character note shown to the player if they try that touch (e.g. 'She is still upset with you.' or 'Not in public.')."
                },
                "duration_seconds": {
                    "type": "number",
                    "minimum": 0,
                    "description": "Optional duration in seconds. Omit for default cooldown; pass 0 for indefinite until you explicitly allow it again."
                }
            },
            "required": ["what", "reason"]
        })";

        const bool regRefuse = PublicRegisterCPPAction(
            "Awww_RefuseTouch",
            "Set a physical boundary refusing specific touches or all physical affection from the player (such as "
            "kisses, hugs, face touches, head pats, lap resting, sitting together, or the whole affection scene). "
            "Use when upset, uncomfortable, annoyed, wanting space, or establishing personal boundaries.",
            [](RE::Actor* a_actor) -> bool {
                if (!Config::GetSingleton().Enabled() || !Config::GetSingleton().AllowRefuseAction()) return false;
                if (!AwwwBridge::IsConnected() || !IsHumanoidAdultNpc(a_actor)) return false;
                if (SceneTracker::GetSingleton().IsActorInActiveScene(a_actor->GetFormID())) return true;
                if (!Config::GetSingleton().AllowRefuseOutsideScene()) return false;
                return IsNearPlayer(a_actor, Config::GetSingleton().RefuseOutsideSceneRadius());
            },
            ExecuteRefuseTouch,
            "",
            "CPP",
            50,
            refuseSchema,
            "",
            "",
            "");

        const std::string allowSchema = R"({
            "type": "object",
            "properties": {
                "what": {
                    "type": "string",
                    "description": "Space-separated touch keys or groups to allow again ('all', 'touches', 'kisses', 'face', 'actions', or individual keys)."
                }
            },
            "required": ["what"]
        })";

        const bool regAllow = PublicRegisterCPPAction(
            "Awww_AllowTouch",
            "Lift previously set physical touch boundaries so the player can pat, hug, kiss, or be physically "
            "affectionate with you again. Use when you have forgiven the player, warmed up, or changed your mind.",
            [](RE::Actor* a_actor) -> bool {
                if (!Config::GetSingleton().Enabled() || !Config::GetSingleton().AllowLiftRefusalAction()) return false;
                if (!AwwwBridge::IsConnected() || !IsHumanoidAdultNpc(a_actor)) return false;
                return RefusalManager::GetSingleton().HasActiveRefusals(a_actor->GetFormID());
            },
            ExecuteAllowTouch,
            "",
            "CPP",
            50,
            allowSchema,
            "",
            "",
            "");

        SKSE::log::info("SkyrimNetIntegration: registered C++ actions (Begin={}, End={}, Interrupt={}, Refuse={}, Allow={})",
                        regBegin, regEnd, regInterrupt, regRefuse, regAllow);
    } else {
        SKSE::log::warn("SkyrimNetIntegration::Register: PublicRegisterCPPAction unavailable.");
    }

    // -------------------------------------------------------------------------
    // 3. Dialogue Event Callbacks (auto-clear transient cue & in-flight guard)
    // -------------------------------------------------------------------------
    if (!g_dialogueCallbacksRegistered && PublicRegisterEventCallback) {
        auto onDialogue = [](const char* a_eventJson) {
            if (!a_eventJson || a_eventJson[0] == '\0') return;
            const auto j = nlohmann::json::parse(a_eventJson, nullptr, false);
            if (!j.is_object()) return;

            std::uint32_t formId = 0;
            if (j.contains("originatingActorFormId") && j["originatingActorFormId"].is_number_unsigned()) {
                formId = j["originatingActorFormId"].get<std::uint32_t>();
            } else if (j.contains("originatingActorUUID") && j["originatingActorUUID"].is_number_unsigned() &&
                       PublicUUIDToFormID) {
                formId = PublicUUIDToFormID(j["originatingActorUUID"].get<std::uint64_t>());
            }
            if (formId != 0) {
                SceneTracker::GetSingleton().OnActorDialogueEmitted(static_cast<RE::FormID>(formId));
            }
        };

        const std::uint64_t cb1 = PublicRegisterEventCallback("dialogue", onDialogue);
        const std::uint64_t cb2 = PublicRegisterEventCallback("dialogue_npc", onDialogue);
        g_dialogueCallbacksRegistered = (cb1 != 0 || cb2 != 0);
        SKSE::log::info("SkyrimNetIntegration: registered dialogue callbacks (dialogue={}, dialogue_npc={})", cb1, cb2);
    }
}

bool IsActorSleeping(RE::Actor* a_actor) {
    if (!a_actor) return false;
    const auto sleepState = a_actor->AsActorState()->GetSitSleepState();
    return sleepState == RE::SIT_SLEEP_STATE::kIsSleeping ||
           sleepState == RE::SIT_SLEEP_STATE::kWaitingForSleepAnim;
}

bool IsActorVoicePlaying(RE::Actor* a_actor) {
    if (!a_actor) return false;
    if (auto* proc = a_actor->GetActorRuntimeData().currentProcess) {
        if (auto* high = proc->high) {
            // soundHandles[0] is the actor's active dialogue voice handle
            if (high->soundHandles[0].IsValid() && high->soundHandles[0].IsPlaying()) {
                return true;
            }
        }
    }
    return false;
}

bool IsActorBusyOrSpeaking(RE::Actor* a_actor) {
    if (!a_actor) return true;
    if (IsActorSleeping(a_actor)) return true;
    if (IsActorVoicePlaying(a_actor)) return true;
    if (PublicIsActorBusy && PublicIsActorBusy(static_cast<std::uint32_t>(a_actor->GetFormID()))) {
        return true;
    }
    return false;
}

void RegisterSilentContext(RE::Actor* a_npc,
                           RE::Actor* a_player,
                           const std::string& a_description,
                           const std::string& a_keySuffix) {
    if (!a_npc || a_description.empty()) return;

    const RE::FormID  npcId    = a_npc->GetFormID();
    const RE::FormID  playerId = a_player ? a_player->GetFormID() : 0x14;
    const std::string key      = std::format("awww_{}_{:08X}", a_keySuffix, static_cast<std::uint32_t>(npcId));
    const int         ttlMs    = Config::GetSingleton().ShortLivedTtlSeconds() * 1000;

    DispatchPapyrusShortLived(npcId, playerId, key, a_description, ttlMs);
}

void DispatchEphemeralReaction(RE::Actor* a_npc,
                               RE::Actor* a_player,
                               const std::string& a_cueType,
                               const std::string& a_touchKey,
                               const std::string& a_cueText,
                               const std::string& a_shortLivedDesc) {
    if (!a_npc || a_cueText.empty()) return;

    const RE::FormID npcId    = a_npc->GetFormID();
    const RE::FormID playerId = a_player ? a_player->GetFormID() : 0x14;

    SceneTracker::GetSingleton().SetTransientCue(npcId, a_cueType, a_touchKey, a_cueText, 15);
    SceneTracker::GetSingleton().MarkReactionDispatched(npcId, Config::GetSingleton().InFlightGuardSeconds());

    if (!a_shortLivedDesc.empty()) {
        RegisterSilentContext(a_npc, a_player, a_shortLivedDesc, "touch");
    }

    auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
    if (!vm) {
        SKSE::log::warn("DispatchEphemeralReaction: Papyrus VirtualMachine unavailable.");
        return;
    }

    auto* spk = RE::TESForm::LookupByID<RE::Actor>(npcId);
    auto* tgt = playerId ? RE::TESForm::LookupByID<RE::Actor>(playerId) : RE::PlayerCharacter::GetSingleton();
    if (!spk) return;

    RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> nullCb;
    auto emptyContent = RE::BSFixedString("");
    const bool ok = vm->DispatchStaticCall(
        "SkyrimNetApi",
        "DirectNarration",
        RE::MakeFunctionArguments(std::move(emptyContent), std::move(spk), std::move(tgt)),
        nullCb);

    SKSE::log::info("DispatchEphemeralReaction: type='{}' touch='{}' npc='{}' (0x{:08X}) -> ok={}",
                    a_cueType, a_touchKey, GetSafeActorName(a_npc), npcId, ok);
}

void RegisterPersistentSummary(RE::Actor* a_npc,
                               RE::Actor* a_player,
                               const std::string& a_summary) {
    if (!a_npc || a_summary.empty()) return;

    const std::uint32_t npcId    = static_cast<std::uint32_t>(a_npc->GetFormID());
    const std::uint32_t playerId = a_player ? static_cast<std::uint32_t>(a_player->GetFormID()) : 0x14u;

    if (PublicRegisterEvent) {
        const int eventId = PublicRegisterEvent("persistent_generic", a_summary.c_str(), npcId, playerId, nullptr, 0);
        SKSE::log::debug("RegisterPersistentSummary (C++ API): npc=0x{:08X} eventId={} text='{}'",
                         npcId, eventId, a_summary);
        return;
    }

    // Fallback for SkyrimNet < v11
    auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
    if (!vm) return;

    RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> nullCb;
    auto content = RE::BSFixedString(a_summary);
    auto* spk    = a_npc;
    auto* tgt    = a_player ? a_player : RE::PlayerCharacter::GetSingleton();
    vm->DispatchStaticCall(
        "SkyrimNetApi",
        "RegisterPersistentEvent",
        RE::MakeFunctionArguments(std::move(content), std::move(spk), std::move(tgt)),
        nullCb);
}

void AddNotableMemory(RE::Actor* a_npc,
                      RE::Actor* a_player,
                      const std::string& a_summary,
                      float a_importance,
                      const std::string& a_memoryType,
                      const std::string& a_emotion) {
    if (!a_npc || a_summary.empty()) return;
    if (!PublicAddMemory || !PublicIsMemorySystemReady || !PublicIsMemorySystemReady()) return;

    const std::uint32_t npcId    = static_cast<std::uint32_t>(a_npc->GetFormID());
    const std::uint32_t playerId = a_player ? static_cast<std::uint32_t>(a_player->GetFormID()) : 0x14u;

    std::string location;
    if (auto* loc = a_npc->GetCurrentLocation(); loc && loc->GetName() && loc->GetName()[0] != '\0') {
        location = loc->GetName();
    }

    const nlohmann::json tags    = {"awww", "affection"};
    const nlohmann::json related = {playerId};

    const int memId = PublicAddMemory(
        npcId,
        a_summary.c_str(),
        std::clamp(a_importance, 0.0f, 1.0f),
        a_memoryType.c_str(),
        a_emotion.empty() ? nullptr : a_emotion.c_str(),
        location.empty() ? nullptr : location.c_str(),
        tags.dump().c_str(),
        related.dump().c_str());

    SKSE::log::debug("AddNotableMemory: npc=0x{:08X} memId={} type='{}' emotion='{}'",
                     npcId, memId, a_memoryType, a_emotion);
}

bool IsJevAvailable() {
    return PublicSendCustomDecisionToLLM != nullptr && PublicFormIDToUUID != nullptr;
}

namespace {

std::string NormalizeMoodKey(std::string_view a_raw) {
    size_t start = 0;
    while (start < a_raw.size() && std::isspace(static_cast<unsigned char>(a_raw[start]))) ++start;
    size_t end = a_raw.size();
    while (end > start && std::isspace(static_cast<unsigned char>(a_raw[end - 1]))) --end;

    std::string out(a_raw.substr(start, end - start));
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

std::string FormatRecentDialogueForJev(RE::FormID a_actorId,
                                       const std::string& a_playerName,
                                       const std::string& a_npcName) {
    if (!PublicGetRecentDialogue) return "";
    if (PublicIsMemorySystemReady && !PublicIsMemorySystemReady()) return "";

    const std::string raw = PublicGetRecentDialogue(static_cast<std::uint32_t>(a_actorId), 8);
    if (raw.empty() || raw == "[]") return "";

    const auto arr = nlohmann::json::parse(raw, nullptr, false);
    if (!arr.is_array() || arr.empty()) return "";

    constexpr size_t kMaxTotalChars = 1600;
    std::string      out;
    for (const auto& item : arr) {
        if (!item.is_object()) continue;

        std::string lineText;
        if (item.contains("data")) {
            if (item["data"].is_string()) {
                lineText = item["data"].get<std::string>();
            } else if (item["data"].is_object() && item["data"].contains("dialogue") &&
                       item["data"]["dialogue"].is_string()) {
                lineText = item["data"]["dialogue"].get<std::string>();
            }
        }
        if (lineText.empty()) continue;

        // Collapse embedded newlines into spaces to keep the state block clean
        for (char& c : lineText) {
            if (c == '\r' || c == '\n') c = ' ';
        }

        std::string speakerLabel = a_npcName;
        if (item.contains("speaker") && item["speaker"].is_string() &&
            item["speaker"].get<std::string>() == "player") {
            speakerLabel = a_playerName;
        } else if (item.contains("npcName") && item["npcName"].is_string() &&
                   !item["npcName"].get<std::string>().empty()) {
            speakerLabel = item["npcName"].get<std::string>();
        }

        const std::string formatted = speakerLabel + ": " + lineText;
        if (!out.empty() && out.size() + 1 + formatted.size() > kMaxTotalChars) {
            break;
        }
        if (!out.empty()) out.push_back('\n');
        out += formatted;
    }

    return out;
}

std::string FormatRelevantMemoriesForJev(RE::FormID a_actorId, const std::string& a_playerName) {
    if (!PublicGetMemoriesForActor || a_playerName.empty()) return "";
    if (PublicIsMemorySystemReady && !PublicIsMemorySystemReady()) return "";

    const std::string raw = PublicGetMemoriesForActor(static_cast<std::uint32_t>(a_actorId), 4, a_playerName.c_str());
    if (raw.empty() || raw == "[]") return "";

    const auto arr = nlohmann::json::parse(raw, nullptr, false);
    if (!arr.is_array() || arr.empty()) return "";

    constexpr size_t kMaxTotalChars = 600;
    std::string      out;
    for (const auto& item : arr) {
        if (!item.is_object() || !item.contains("text") || !item["text"].is_string()) continue;
        std::string text = item["text"].get<std::string>();
        if (text.empty()) continue;
        for (char& c : text) {
            if (c == '\r' || c == '\n') c = ' ';
        }
        const std::string line = "- " + text;
        if (!out.empty() && out.size() + 1 + line.size() > kMaxTotalChars) break;
        if (!out.empty()) out.push_back('\n');
        out += line;
    }
    return out;
}

std::optional<std::int8_t> ParseRelationshipRankKey(std::string_view a_key) {
    if (a_key == "stranger") return static_cast<std::int8_t>(0);
    if (a_key == "friend")   return static_cast<std::int8_t>(1);
    if (a_key == "follower") return static_cast<std::int8_t>(2);
    if (a_key == "lover")    return static_cast<std::int8_t>(3);
    return std::nullopt;
}

}  // namespace

bool EvaluateSceneEndMood(RE::FormID a_actorId,
                          const std::string& a_playerName,
                          const std::string& a_npcName,
                          const std::string& a_gesturesSummary,
                          const std::string& a_durationSummary,
                          const std::string& a_endSummary,
                          std::function<void(std::string moodKey)> a_onResolved) {
    if (!IsJevAvailable() || a_actorId == 0 || !a_onResolved) {
        return false;
    }

    const std::uint64_t npcUUID = PublicFormIDToUUID(static_cast<std::uint32_t>(a_actorId));
    if (npcUUID == 0) {
        SKSE::log::debug("EvaluateSceneEndMood: actor 0x{:08X} ('{}') has no SkyrimNet UUID yet; falling back.",
                         a_actorId, a_npcName);
        return false;
    }

    const std::string recentDialogue = FormatRecentDialogueForJev(a_actorId, a_playerName, a_npcName);

    nlohmann::json ctx;
    ctx["npcUUID"]         = npcUUID;
    ctx["playerName"]      = a_playerName;
    ctx["gesturesSummary"] = a_gesturesSummary.empty() ? "brief gentle affection" : a_gesturesSummary;
    ctx["durationSummary"] = a_durationSummary.empty() ? "a brief moment" : a_durationSummary;
    ctx["endSummary"]      = a_endSummary;
    ctx["recentDialogue"]  = recentDialogue;

    const std::string ctxJson = ctx.dump();

    auto cb = [npcName = a_npcName, onResolved = std::move(a_onResolved)](
                  const char* a_answer, const char* a_resultJson, int a_success) {
        if (a_success == 1 && a_answer && a_answer[0] != '\0') {
            const std::string moodKey = NormalizeMoodKey(a_answer);
            SKSE::log::info("EvaluateSceneEndMood: Jev resolved mood='{}' for '{}'", moodKey, npcName);
            if (a_resultJson && a_resultJson[0] != '\0') {
                SKSE::log::debug("EvaluateSceneEndMood: raw Jev result for '{}': {}", npcName, a_resultJson);
            }
            onResolved(moodKey);
            return;
        }

        std::string errCode = "unknown";
        std::string errMsg;
        if (a_resultJson && a_resultJson[0] != '\0') {
            const auto j = nlohmann::json::parse(a_resultJson, nullptr, false);
            if (j.is_object()) {
                if (j.contains("error") && j["error"].is_string()) {
                    errCode = j["error"].get<std::string>();
                }
                if (j.contains("message") && j["message"].is_string()) {
                    errMsg = j["message"].get<std::string>();
                }
            }
        }

        if (errCode == "no_decisions_route" || errCode == "ai_disabled") {
            SKSE::log::debug("EvaluateSceneEndMood: Jev unavailable ({}) for '{}'; falling back to Awww! mood.",
                             errCode, npcName);
        } else {
            SKSE::log::warn("EvaluateSceneEndMood: Jev failed ({}: {}) for '{}'; falling back to Awww! mood.",
                            errCode, errMsg, npcName);
        }
        onResolved("");
    };

    const bool queued = PublicSendCustomDecisionToLLM("awwwnet_scene_mood", ctxJson.c_str(), 3, std::move(cb));
    if (!queued) {
        SKSE::log::warn("EvaluateSceneEndMood: PublicSendCustomDecisionToLLM refused to queue task for '{}'.",
                        a_npcName);
    }
    return queued;
}

bool EvaluateRelationshipLevel(RE::FormID a_actorId,
                               const std::string& a_playerName,
                               const std::string& a_npcName,
                               const std::string& a_gameHints,
                               std::function<void(std::optional<std::int8_t> rank, std::string levelKey)> a_onResolved) {
    if (!IsJevAvailable() || a_actorId == 0 || !a_onResolved) {
        return false;
    }

    const std::uint64_t npcUUID = PublicFormIDToUUID(static_cast<std::uint32_t>(a_actorId));
    if (npcUUID == 0) {
        SKSE::log::debug("EvaluateRelationshipLevel: actor 0x{:08X} ('{}') has no SkyrimNet UUID yet; skipping.",
                         a_actorId, a_npcName);
        return false;
    }

    const std::string recentDialogue   = FormatRecentDialogueForJev(a_actorId, a_playerName, a_npcName);
    const std::string relevantMemories = FormatRelevantMemoriesForJev(a_actorId, a_playerName);

    nlohmann::json ctx;
    ctx["npcUUID"]          = npcUUID;
    ctx["playerName"]       = a_playerName;
    ctx["gameHints"]        = a_gameHints;
    ctx["relevantMemories"] = relevantMemories;
    ctx["recentDialogue"]   = recentDialogue;

    const std::string ctxJson = ctx.dump();

    auto cb = [npcName = a_npcName, onResolved = std::move(a_onResolved)](
                  const char* a_answer, const char* a_resultJson, int a_success) {
        if (a_success == 1 && a_answer && a_answer[0] != '\0') {
            const std::string key  = NormalizeMoodKey(a_answer);
            const auto        rank = ParseRelationshipRankKey(key);
            if (rank.has_value()) {
                SKSE::log::info("EvaluateRelationshipLevel: Jev resolved '{}' (rank {}) for '{}'",
                                key, static_cast<int>(*rank), npcName);
            } else {
                SKSE::log::warn("EvaluateRelationshipLevel: Jev returned unrecognized key '{}' for '{}'",
                                key, npcName);
            }
            if (a_resultJson && a_resultJson[0] != '\0') {
                SKSE::log::debug("EvaluateRelationshipLevel: raw Jev result for '{}': {}", npcName, a_resultJson);
            }
            onResolved(rank, key);
            return;
        }

        std::string errCode = "unknown";
        std::string errMsg;
        if (a_resultJson && a_resultJson[0] != '\0') {
            const auto j = nlohmann::json::parse(a_resultJson, nullptr, false);
            if (j.is_object()) {
                if (j.contains("error") && j["error"].is_string()) {
                    errCode = j["error"].get<std::string>();
                }
                if (j.contains("message") && j["message"].is_string()) {
                    errMsg = j["message"].get<std::string>();
                }
            }
        }

        if (errCode == "no_decisions_route" || errCode == "ai_disabled") {
            SKSE::log::debug("EvaluateRelationshipLevel: Jev unavailable ({}) for '{}'; leaving Awww! rank unchanged.",
                             errCode, npcName);
        } else {
            SKSE::log::warn("EvaluateRelationshipLevel: Jev failed ({}: {}) for '{}'; leaving Awww! rank unchanged.",
                            errCode, errMsg, npcName);
        }
        onResolved(std::nullopt, "");
    };

    const bool queued = PublicSendCustomDecisionToLLM("awwwnet_relationship_level", ctxJson.c_str(), 4, std::move(cb));
    if (!queued) {
        SKSE::log::warn("EvaluateRelationshipLevel: PublicSendCustomDecisionToLLM refused to queue task for '{}'.",
                        a_npcName);
    }
    return queued;
}

}  // namespace AwwwNet::SkyrimNetIntegration
