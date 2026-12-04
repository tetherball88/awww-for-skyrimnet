#include "PCH.h"

#include "AwwwEventListener.h"
#include "AwwwBridge.h"
#include "Config.h"
#include "SceneTracker.h"
#include "SkyrimNetIntegration.h"
#include "SummaryBuilder.h"

#include <chrono>
#include <format>
#include <thread>

namespace AwwwNet {

namespace {

std::int8_t MapAwwwRelToRank(const std::string& a_rel, bool a_lover) {
    if (a_lover || a_rel == "spouse" || a_rel == "wife" || a_rel == "lover") {
        return 3;
    }
    if (a_rel == "follower") return 2;
    if (a_rel == "friend")   return 1;
    return 0;
}

bool IsHumanoidNpc(RE::Actor* a_actor) {
    if (!a_actor || a_actor->IsPlayerRef()) return false;
    static RE::BGSKeyword* s_actorTypeNpc = RE::TESForm::LookupByEditorID<RE::BGSKeyword>("ActorTypeNPC");
    if (s_actorTypeNpc && !a_actor->HasKeyword(s_actorTypeNpc)) {
        return false;
    }
    return true;
}

std::string BuildSceneGameHints(RE::Actor* a_actor, const std::string& a_awwwRel) {
    if (!a_actor) return "";
    static RE::TESFaction* s_marriedFac  = RE::TESForm::LookupByID<RE::TESFaction>(0x000C6472);
    static RE::TESFaction* s_followerFac = RE::TESForm::LookupByID<RE::TESFaction>(0x0005C84E);

    const bool married  = s_marriedFac && a_actor->IsInFaction(s_marriedFac);
    const bool follower = a_actor->IsPlayerTeammate() || (s_followerFac && a_actor->IsInFaction(s_followerFac));

    return std::format("Awww! opened with rel='{}', vanilla married={}, follower/teammate={}",
                       a_awwwRel,
                       married ? "yes" : "no",
                       follower ? "yes" : "no");
}

std::string GetActorName(RE::Actor* a_actor, const char* a_fallback = "Someone") {
    if (!a_actor) return a_fallback;
    if (const char* name = a_actor->GetDisplayFullName(); name && name[0] != '\0') {
        return name;
    }
    if (const char* name = a_actor->GetName(); name && name[0] != '\0') {
        return name;
    }
    return a_fallback;
}

int CountFromTracked(const std::optional<ActiveScene>& a_tracked, const char* a_key) {
    if (!a_tracked) return 0;
    auto it = a_tracked->touchCounts.find(a_key);
    return (it != a_tracked->touchCounts.end()) ? it->second : 0;
}

}  // namespace

AwwwEventListener& AwwwEventListener::GetSingleton() {
    static AwwwEventListener instance;
    return instance;
}

void AwwwEventListener::Register() {
    if (auto* source = SKSE::GetModCallbackEventSource()) {
        source->AddEventSink(&GetSingleton());
        SKSE::log::info("AwwwEventListener: registered for Awww! SKSE ModCallback events.");
    } else {
        SKSE::log::error("AwwwEventListener: SKSE ModCallbackEventSource unavailable.");
    }
}

void AwwwEventListener::Reset() {
    GetSingleton().m_sessionEpoch.fetch_add(1, std::memory_order_relaxed);
}

std::uint64_t AwwwEventListener::GetSessionEpoch() {
    return GetSingleton().m_sessionEpoch.load(std::memory_order_relaxed);
}

RE::BSEventNotifyControl AwwwEventListener::ProcessEvent(const SKSE::ModCallbackEvent* a_event,
                                                         RE::BSTEventSource<SKSE::ModCallbackEvent>*) {
    if (!a_event) return RE::BSEventNotifyControl::kContinue;

    const std::string_view name(a_event->eventName);
    if (name != "Awww_SceneStarted" &&
        name != "Awww_TouchStarted" &&
        name != "Awww_SceneEnded") {
        return RE::BSEventNotifyControl::kContinue;
    }

    const std::string eventName(name);
    const std::string strArg(a_event->strArg.c_str() ? a_event->strArg.c_str() : "");
    const float       numArg   = a_event->numArg;
    const RE::FormID  senderId = a_event->sender ? a_event->sender->GetFormID() : 0;

    // Copy event payload and dispatch on game thread outside ModCallbackEventSource's lock.
    if (auto* taskIF = SKSE::GetTaskInterface()) {
        taskIF->AddTask([this, eventName, strArg, numArg, senderId]() {
            if (eventName == "Awww_SceneStarted") {
                HandleSceneStarted(senderId, strArg);
            } else if (eventName == "Awww_TouchStarted") {
                HandleTouchStarted(senderId, strArg, numArg);
            } else if (eventName == "Awww_SceneEnded") {
                HandleSceneEnded(senderId, strArg, numArg);
            }
        });
    }

    return RE::BSEventNotifyControl::kContinue;
}

bool AwwwEventListener::IsTouchEligibleForSpokenReaction(const std::string& a_touchKey, int a_count) {
    const auto& cfg = Config::GetSingleton();
    if (!cfg.EnableTouchNarration()) return false;

    if (a_touchKey == "pat") {
        return a_count == 1 && cfg.TouchReactFirstPat();
    }
    if (a_touchKey == "kiss" || a_touchKey == "french" || a_touchKey == "peck") {
        return cfg.TouchReactKisses();
    }
    if (a_touchKey == "chin" || a_touchKey == "caress" || a_touchKey == "ears") {
        return cfg.TouchReactAffectionateFace();
    }
    if (a_touchKey == "boop" || a_touchKey == "flick" || a_touchKey == "pinch") {
        return cfg.TouchReactPlayfulTease();
    }
    if (a_touchKey == "poke") {
        return cfg.TouchReactPoke();
    }
    if (a_touchKey == "hug" || a_touchKey == "lap" || a_touchKey == "sit" ||
        a_touchKey == "feetup" || a_touchKey == "thigh") {
        return cfg.TouchReactCloseActions();
    }
    return false;
}

void AwwwEventListener::HandleSceneStarted(RE::FormID a_actorId, const std::string& a_strArg) {
    const auto& cfg = Config::GetSingleton();
    if (!cfg.Enabled() || a_actorId == 0) return;

    auto* npc    = RE::TESForm::LookupByID<RE::Actor>(a_actorId);
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!IsHumanoidNpc(npc)) return;

    const auto        payload         = SummaryBuilder::ParseSceneStarted(a_strArg);
    const std::string npcName         = GetActorName(npc);
    const std::string playerName      = GetActorName(player, "Player");
    const bool        isRefreshReopen = SceneTracker::GetSingleton().ConsumePendingRefreshStart(a_actorId);

    SceneTracker::GetSingleton().OnSceneStarted(
        a_actorId, npcName, payload.rel, payload.lover, payload.seated, payload.asleep);

    if (isRefreshReopen) {
        SKSE::log::info("Awww_SceneStarted: reopened '{}' (0x{:08X}) after relationship refresh (rel='{}', lover={}).",
                        npcName, a_actorId, payload.rel, payload.lover);
    } else {
        SKSE::log::debug("Awww_SceneStarted: npc='{}' (0x{:08X}) rel='{}' lover={} seated={} asleep={}",
                         npcName, a_actorId, payload.rel, payload.lover, payload.seated, payload.asleep);
    }

    const std::string desc = SummaryBuilder::BuildSceneStartDescription(playerName, npcName, payload);

    if (!isRefreshReopen &&
        cfg.EnableStartNarration() &&
        !cfg.MuteSpokenReactions() &&
        !payload.asleep &&
        !SkyrimNetIntegration::IsActorBusyOrSpeaking(npc) &&
        SceneTracker::GetSingleton().CanTriggerSpokenReaction(a_actorId, cfg.TouchCooldownSeconds())) {
        SkyrimNetIntegration::DispatchEphemeralReaction(npc, player, "scene_started", "", desc, desc);
    } else {
        SkyrimNetIntegration::RegisterSilentContext(npc, player, desc, "touch");
    }

    // On-open Jev relationship sync (Awww! 2.2.2+): zero polling — runs once when Awww! opens
    // (skipped on synthetic refresh reopens or if BeginAffection pre-flight just synced within 15s).
    if (!isRefreshReopen &&
        cfg.UseJevRelationshipSync() &&
        AwwwBridge::HasRelationshipFaction() &&
        SkyrimNetIntegration::IsJevAvailable() &&
        SceneTracker::GetSingleton().TryClaimRelationshipSync(a_actorId, 15)) {
        const std::uint64_t epoch      = m_sessionEpoch.load(std::memory_order_relaxed);
        const std::int8_t   openedRank = MapAwwwRelToRank(payload.rel, payload.lover);
        const bool          asleep     = payload.asleep;
        const std::string   gameHints  = BuildSceneGameHints(npc, payload.rel);
        SkyrimNetIntegration::EvaluateRelationshipLevel(
            a_actorId,
            playerName,
            npcName,
            gameHints,
            [this, epoch, a_actorId, npcName, openedRank, asleep](std::optional<std::int8_t> a_rank, std::string) {
                if (!a_rank.has_value()) return;
                if (auto* taskIF = SKSE::GetTaskInterface()) {
                    const std::int8_t resolvedRank = *a_rank;
                    taskIF->AddTask([this, epoch, a_actorId, npcName, openedRank, asleep, resolvedRank]() {
                        if (epoch != m_sessionEpoch.load(std::memory_order_relaxed)) return;
                        const auto& liveCfg = Config::GetSingleton();
                        if (!liveCfg.Enabled()) return;

                        AwwwBridge::SetRelationshipRank(a_actorId, resolvedRank);

                        // If the resolved tier differs from what Awww! opened with and the player
                        // hasn't started touching yet, briefly close & reopen once so the new tier
                        // (e.g. kisses/hugs/warm moods) takes effect immediately on this first open.
                        if (!liveCfg.AutoReopenOnRankChange() || asleep || resolvedRank == openedRank) {
                            return;
                        }
                        if (!AwwwBridge::IsConnected()) return;

                        auto active = SceneTracker::GetSingleton().GetActiveScene(a_actorId);
                        if (!active || active->totalTouches > 0) {
                            SKSE::log::info("Awww_SceneStarted: rank changed ({} -> {}) for '{}', skipping auto-reopen (scene inactive or touch already started).",
                                            static_cast<int>(openedRank), static_cast<int>(resolvedRank), npcName);
                            return;
                        }

                        SKSE::log::info("Awww_SceneStarted: rank changed ({} -> {}) for '{}' — closing and reopening scene to apply new tier.",
                                        static_cast<int>(openedRank), static_cast<int>(resolvedRank), npcName);
                        SceneTracker::GetSingleton().SetPendingRefreshReopen(a_actorId, 6);
                        if (!AwwwBridge::Interrupt(a_actorId, "Syncing relationship...", /*a_endScene=*/true)) {
                            SceneTracker::GetSingleton().ConsumePendingRefreshReopen(a_actorId);
                            SKSE::log::warn("Awww_SceneStarted: Interrupt failed during auto-reopen for '{}'.", npcName);
                        }
                    });
                }
            });
    }
}

void AwwwEventListener::HandleTouchStarted(RE::FormID a_actorId, const std::string& a_strArg, float a_numArg) {
    const auto& cfg = Config::GetSingleton();
    if (!cfg.Enabled() || a_actorId == 0) return;

    auto* npc    = RE::TESForm::LookupByID<RE::Actor>(a_actorId);
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!IsHumanoidNpc(npc)) return;

    const auto        payload    = SummaryBuilder::ParseTouchStarted(a_strArg, a_numArg);
    const std::string npcName    = GetActorName(npc);
    const std::string playerName = GetActorName(player, "Player");

    const auto activeScene = SceneTracker::GetSingleton().OnTouchStarted(
        a_actorId, npcName, payload.touch, payload.rel, payload.lover, payload.held, payload.sit, payload.count);

    SKSE::log::debug("Awww_TouchStarted: npc='{}' (0x{:08X}) touch='{}' count={} held={} sit={} rel='{}'",
                     npcName, a_actorId, payload.touch, payload.count, payload.held, payload.sit, payload.rel);

    const std::string desc = SummaryBuilder::BuildTouchDescription(playerName, npcName, payload);

    const bool isMajor      = IsTouchEligibleForSpokenReaction(payload.touch, payload.count);
    const bool isSleeping   = SkyrimNetIntegration::IsActorSleeping(npc);
    const bool isSpeaking   = SkyrimNetIntegration::IsActorBusyOrSpeaking(npc);
    const bool offCooldown  = SceneTracker::GetSingleton().CanTriggerSpokenReaction(a_actorId, cfg.TouchCooldownSeconds());

    if (isMajor && !cfg.MuteSpokenReactions() && !isSleeping && !isSpeaking && offCooldown) {
        SkyrimNetIntegration::DispatchEphemeralReaction(npc, player, "touch", payload.touch, desc, desc);
    } else {
        // Routine repeated strokes or throttled/overlapping touches stay silent in context
        SkyrimNetIntegration::RegisterSilentContext(npc, player, desc, "touch");
        if (isMajor) {
            SKSE::log::info("Awww_TouchStarted: major touch '{}' on '{}' logged silently (muted={}, sleeping={}, busyOrSpeaking={}, offCooldown={})",
                            payload.touch, npcName, cfg.MuteSpokenReactions(), isSleeping, isSpeaking, offCooldown);
        }
    }
    (void)activeScene;
}

void AwwwEventListener::HandleSceneEnded(RE::FormID a_actorId, const std::string& a_strArg, float a_numArg) {
    const auto& cfg = Config::GetSingleton();
    auto        tracked = SceneTracker::GetSingleton().ConsumeSceneOnEnd(a_actorId);
    if (!cfg.Enabled() || a_actorId == 0) return;

    auto* npc    = RE::TESForm::LookupByID<RE::Actor>(a_actorId);
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!IsHumanoidNpc(npc)) return;

    // Synthetic close triggered by on-open relationship rank refresh: suppress end summary/narration
    // and reopen Awww! once Awww.dll finishes transitioning Restore -> Idle (~75ms).
    if (SceneTracker::GetSingleton().ConsumePendingRefreshReopen(a_actorId)) {
        const std::uint64_t epoch   = m_sessionEpoch.load(std::memory_order_relaxed);
        const std::string   npcName = GetActorName(npc);
        SKSE::log::info("Awww_SceneEnded: synthetic refresh close for '{}' — reopening Awww! in 220ms.", npcName);

        std::thread([this, epoch, a_actorId, npcName]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(220));
            if (auto* taskIF = SKSE::GetTaskInterface()) {
                taskIF->AddTask([this, epoch, a_actorId, npcName]() {
                    if (epoch != m_sessionEpoch.load(std::memory_order_relaxed)) return;
                    if (!Config::GetSingleton().Enabled()) return;
                    if (SceneTracker::GetSingleton().HasAnyActiveScene()) return;
                    SceneTracker::GetSingleton().SetPendingRefreshStart(a_actorId, 6);
                    if (!AwwwBridge::Begin(a_actorId)) {
                        SceneTracker::GetSingleton().ConsumePendingRefreshStart(a_actorId);
                        SKSE::log::warn("Awww_SceneEnded: refresh reopen Awww.Begin failed for '{}'.", npcName);
                    }
                });
            }
        }).detach();
        return;
    }

    const auto        payload    = SummaryBuilder::ParseSceneEnded(a_strArg, a_numArg);
    const std::string npcName    = GetActorName(npc);
    const std::string playerName = GetActorName(player, "Player");

    SKSE::log::info("Awww_SceneEnded: npc='{}' (0x{:08X}) end='{}' mood='{}' rel='{}' duration={:.1f}s asleep={}",
                    npcName, a_actorId, payload.end, payload.mood, payload.rel, payload.secondsTouched, payload.asleep);

    const bool isConflict = (payload.end == "enough" || payload.end == "fight");
    const bool hadNotableTouch =
        payload.kisses > 0 || payload.french > 0 || payload.pecks > 0 || payload.lap > 0 ||
        CountFromTracked(tracked, "hug") > 0 || CountFromTracked(tracked, "sit") > 0 ||
        CountFromTracked(tracked, "thigh") > 0 || CountFromTracked(tracked, "feetup") > 0;
    const int  teaseCount = payload.flicks + payload.pinches + payload.boops + payload.pokes;

    // Skip only truly empty/accidental instant-cancel scenes with zero touches and negligible duration.
    // Note: Awww! reports secondsTouched=0.0 for discrete touches (flicks/pokes/boops/pinches/pecks),
    // so any recorded touch always persists a summary.
    const bool hasAnyTouches = payload.gentle > 0 || payload.rough > 0 || teaseCount > 0 ||
                               payload.chin > 0 || hadNotableTouch || (tracked && tracked->totalTouches > 0);
    if (!isConflict && !hasAnyTouches && payload.secondsTouched < cfg.MinEndSummarySeconds()) {
        SKSE::log::debug("Awww_SceneEnded: skipping trivial zero-touch scene ({:.1f}s)", payload.secondsTouched);
        return;
    }

    const std::uint64_t epoch = m_sessionEpoch.load(std::memory_order_relaxed);

    // Use SkyrimNet's fast Jev decision model to judge genuine ending mood from gestures + recent dialogue,
    // bypassing Awww!'s vanilla RelationshipRank-only mood for custom followers. Sleep and fight endings are
    // already unambiguous and skip the async call.
    if (cfg.UseJevMood() &&
        !payload.asleep &&
        payload.end != "fight" &&
        SkyrimNetIntegration::IsJevAvailable()) {
        const std::string gesturesSummary = SummaryBuilder::BuildGesturesPhrase(playerName, payload, tracked);
        const std::string durationSummary = SummaryBuilder::FormatDurationLabel(payload.secondsTouched);
        const std::string endSummary      = SummaryBuilder::BuildEndingPhrase(playerName, npcName, payload);

        const bool queued = SkyrimNetIntegration::EvaluateSceneEndMood(
            a_actorId,
            playerName,
            npcName,
            gesturesSummary,
            durationSummary,
            endSummary,
            [this, epoch, a_actorId, playerName, npcName, payload, tracked](std::string a_moodKey) {
                if (auto* taskIF = SKSE::GetTaskInterface()) {
                    taskIF->AddTask([this,
                                     epoch,
                                     a_actorId,
                                     playerName,
                                     npcName,
                                     payload,
                                     tracked,
                                     moodKey = std::move(a_moodKey)]() {
                        FinalizeSceneEnded(epoch, a_actorId, playerName, npcName, payload, tracked, moodKey);
                    });
                }
            });

        if (queued) {
            SKSE::log::debug("Awww_SceneEnded: queued Jev mood evaluation for '{}' (fallback awww mood='{}').",
                             npcName, payload.mood);
            return;
        }
    }

    FinalizeSceneEnded(epoch, a_actorId, playerName, npcName, payload, tracked, "");
}

void AwwwEventListener::FinalizeSceneEnded(std::uint64_t a_epoch,
                                           RE::FormID a_actorId,
                                           const std::string& a_playerName,
                                           const std::string& a_npcName,
                                           const SceneEndedPayload& a_payload,
                                           const std::optional<ActiveScene>& a_tracked,
                                           const std::string& a_moodOverride) {
    if (a_epoch != m_sessionEpoch.load(std::memory_order_relaxed)) {
        SKSE::log::debug("Awww_SceneEnded: discarding stale async finalization for '{}' after save load/new game.",
                         a_npcName);
        return;
    }

    const auto& cfg = Config::GetSingleton();
    if (!cfg.Enabled() || a_actorId == 0) return;

    auto* npc    = RE::TESForm::LookupByID<RE::Actor>(a_actorId);
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!npc || npc->IsPlayerRef()) return;

    const bool isConflict = (a_payload.end == "enough" || a_payload.end == "fight");
    const bool hadNotableTouch =
        a_payload.kisses > 0 || a_payload.french > 0 || a_payload.pecks > 0 || a_payload.lap > 0 ||
        CountFromTracked(a_tracked, "hug") > 0 || CountFromTracked(a_tracked, "sit") > 0 ||
        CountFromTracked(a_tracked, "thigh") > 0 || CountFromTracked(a_tracked, "feetup") > 0;
    const int teaseCount = a_payload.flicks + a_payload.pinches + a_payload.boops + a_payload.pokes;

    const std::string summary =
        SummaryBuilder::BuildSceneEndSummary(a_playerName, a_npcName, a_payload, a_tracked, a_moodOverride);
    const char* moodSource = a_moodOverride.empty() ? "awww" : "jev";
    SKSE::log::info("Awww_SceneEnded: persisting summary for '{}' (moodSource={}): {}",
                    a_npcName, moodSource, summary);
    SkyrimNetIntegration::RegisterPersistentSummary(npc, player, summary);

    // Determine whether this ending qualifies as notable
    const bool isNotableSession =
        hadNotableTouch ||
        a_payload.asleep ||
        a_payload.rough > 0 ||
        teaseCount >= 2 ||
        (a_payload.secondsTouched >= static_cast<float>(cfg.EndIntimateMinSeconds()) && a_payload.end == "left");

    // Optional first-class SkyrimNet memory on notable endings
    if (cfg.AddMemoryOnNotableEnd() && (isConflict || isNotableSession)) {
        const std::string memType    = isConflict ? "EXPERIENCE" : "RELATIONSHIP";
        const float       importance = (a_payload.end == "fight") ? 0.75f
                                                                  : (isConflict || a_payload.french > 0 ? 0.6f : 0.45f);
        const std::string emotion    = !a_moodOverride.empty() ? a_moodOverride : a_payload.mood;
        SkyrimNetIntegration::AddNotableMemory(npc, player, summary, importance, memType, emotion);
    }

    // Optional spoken closing reaction (never wake/force speech if NPC fell asleep or already started a new scene)
    if (!cfg.EnableEndNarration() || cfg.MuteSpokenReactions() || a_payload.asleep) {
        return;
    }
    if (SceneTracker::GetSingleton().IsActorInActiveScene(a_actorId)) {
        SKSE::log::debug("Awww_SceneEnded: skipping delayed closing reaction for '{}' because a new scene is active.",
                         a_npcName);
        return;
    }

    bool shouldReact = false;
    if (a_payload.end == "fight" && cfg.EndReactOnFight()) {
        shouldReact = true;
    } else if (a_payload.end == "enough" && cfg.EndReactOnEnough()) {
        shouldReact = true;
    } else if (isNotableSession && cfg.EndReactOnIntimate()) {
        shouldReact = true;
    }

    if (shouldReact && !SkyrimNetIntegration::IsActorBusyOrSpeaking(npc)) {
        // Conflict endings bypass normal touch cooldown; notable endings use a shorter guard (in-flight only)
        const int endCooldown = isConflict ? 0 : std::min(4, cfg.TouchCooldownSeconds());
        if (SceneTracker::GetSingleton().CanTriggerSpokenReaction(a_actorId, endCooldown)) {
            const std::string cue =
                SummaryBuilder::BuildSceneEndCue(a_playerName, a_npcName, a_payload, a_tracked, a_moodOverride);
            SkyrimNetIntegration::DispatchEphemeralReaction(npc, player, "scene_ended", a_payload.end, cue, summary);
        }
    }
}

}  // namespace AwwwNet
