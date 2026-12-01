#include "PCH.h"

#include "AwwwBridge.h"
#include "api/AwwwApi.h"

#include <atomic>
#include <cctype>

namespace AwwwNet::AwwwBridge {

namespace {

std::atomic<const AwwwApi::InterfaceV1*> g_awww{nullptr};
std::atomic<bool>                        g_awwwPluginDetected{false};
std::atomic<RE::TESFaction*>             g_relationshipFaction{nullptr};

std::string ToLowerTrimmed(std::string_view a_sv) {
    size_t start = 0;
    while (start < a_sv.size() && std::isspace(static_cast<unsigned char>(a_sv[start]))) {
        ++start;
    }
    size_t end = a_sv.size();
    while (end > start && std::isspace(static_cast<unsigned char>(a_sv[end - 1]))) {
        --end;
    }
    std::string out;
    out.reserve(end - start);
    for (size_t i = start; i < end; ++i) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(a_sv[i]))));
    }
    return out;
}

void OnAwwwMessage(SKSE::MessagingInterface::Message* a_msg) {
    if (!a_msg) return;
    if (a_msg->type != AwwwApi::kInterfaceMessage) return;
    if (a_msg->dataLen != sizeof(void*) || !a_msg->data) {
        SKSE::log::warn("AwwwBridge: received AWAP message with unexpected size {}", a_msg->dataLen);
        return;
    }

    const auto* iface = *static_cast<const AwwwApi::InterfaceV1* const*>(a_msg->data);
    if (!iface) {
        SKSE::log::warn("AwwwBridge: received null InterfaceV1 pointer from Awww!");
        return;
    }
    if (iface->version < AwwwApi::kInterfaceVersion || iface->size < sizeof(AwwwApi::InterfaceV1)) {
        SKSE::log::warn("AwwwBridge: incompatible Awww! interface (version={}, size={})",
                        iface->version, iface->size);
        return;
    }
    if (!iface->Refuse || !iface->Allow || !iface->Interrupt) {
        SKSE::log::warn("AwwwBridge: Awww! InterfaceV1 has missing function pointers");
        return;
    }

    g_awww.store(iface, std::memory_order_release);
    SKSE::log::info("AwwwBridge: connected to Awww! InterfaceV1 (version={}, size={})",
                    iface->version, iface->size);
}

void AddUnique(std::vector<std::string>& a_out, std::string_view a_key) {
    if (std::find(a_out.begin(), a_out.end(), a_key) == a_out.end()) {
        a_out.emplace_back(a_key);
    }
}

}  // namespace

void RegisterMessagingListener() {
    if (const auto* messaging = SKSE::GetMessagingInterface()) {
        if (messaging->RegisterListener("Awww", OnAwwwMessage)) {
            g_awwwPluginDetected.store(true, std::memory_order_release);
            SKSE::log::info("AwwwBridge: registered SKSE messaging listener for 'Awww'.");
        } else {
            g_awwwPluginDetected.store(false, std::memory_order_release);
            SKSE::log::info("AwwwBridge: 'Awww' plugin not found at kPostLoad (events will still work if installed later, refusal API inactive).");
        }
    }
}

bool IsPluginDetected() {
    return g_awwwPluginDetected.load(std::memory_order_acquire);
}

bool IsConnected() {
    return g_awww.load(std::memory_order_acquire) != nullptr;
}

std::uint32_t GetAPIVersion() {
    const auto* iface = g_awww.load(std::memory_order_acquire);
    return iface ? iface->version : 0;
}

void InitRelationshipFaction() {
    RE::TESFaction* faction = nullptr;
    if (auto* dh = RE::TESDataHandler::GetSingleton()) {
        faction = dh->LookupForm<RE::TESFaction>(0x807, "Awww.esp");
    }
    if (!faction) {
        faction = RE::TESForm::LookupByEditorID<RE::TESFaction>("AwwwRelationship");
    }
    g_relationshipFaction.store(faction, std::memory_order_release);
    if (faction) {
        SKSE::log::info("AwwwBridge: resolved Awww! 2.2.2+ 'AwwwRelationship' faction (0x{:08X}).",
                        faction->GetFormID());
    } else {
        SKSE::log::info("AwwwBridge: 'AwwwRelationship' faction not found (requires Awww! 2.2.2+; dynamic relationship sync inactive).");
    }
}

bool HasRelationshipFaction() {
    return g_relationshipFaction.load(std::memory_order_acquire) != nullptr;
}

bool SetRelationshipRank(RE::FormID a_actorFormId, std::int8_t a_rank) {
    auto* faction = g_relationshipFaction.load(std::memory_order_acquire);
    if (!faction || a_actorFormId == 0) return false;

    auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_actorFormId);
    if (!actor || actor->IsPlayerRef()) return false;

    const std::int8_t clamped = std::clamp<std::int8_t>(a_rank, 0, 3);
    const bool        wasIn   = actor->IsInFaction(faction);
    const std::int32_t oldRank = wasIn ? actor->GetFactionRank(faction, false) : -2;
    if (wasIn && oldRank == clamped) {
        SKSE::log::debug("AwwwBridge::SetRelationshipRank: actor '{}' (0x{:08X}) already at rank {}.",
                         actor->GetName(), a_actorFormId, static_cast<int>(clamped));
        return true;
    }

    actor->AddToFaction(faction, clamped);
    SKSE::log::info("AwwwBridge::SetRelationshipRank: actor '{}' (0x{:08X}) AwwwRelationship rank {} -> {}",
                    actor->GetName(), a_actorFormId, oldRank, static_cast<int>(clamped));
    return true;
}

bool Refuse(RE::FormID a_actorFormId, const std::string& a_what, const std::string& a_reason, float a_seconds) {
    const auto* iface = g_awww.load(std::memory_order_acquire);
    if (!iface || a_actorFormId == 0) return false;
    return iface->Refuse(
        static_cast<std::uint32_t>(a_actorFormId),
        a_what.c_str(),
        a_reason.empty() ? nullptr : a_reason.c_str(),
        a_seconds);
}

bool Allow(RE::FormID a_actorFormId, const std::string& a_what) {
    const auto* iface = g_awww.load(std::memory_order_acquire);
    if (!iface || a_actorFormId == 0) return false;
    return iface->Allow(
        static_cast<std::uint32_t>(a_actorFormId),
        a_what.empty() ? nullptr : a_what.c_str());
}

bool Interrupt(RE::FormID a_actorFormId, const std::string& a_reason, bool a_endScene) {
    const auto* iface = g_awww.load(std::memory_order_acquire);
    if (!iface || a_actorFormId == 0) return false;
    return iface->Interrupt(
        static_cast<std::uint32_t>(a_actorFormId),
        a_reason.empty() ? nullptr : a_reason.c_str(),
        a_endScene);
}

bool Begin(RE::FormID a_actorFormId) {
    if (a_actorFormId == 0) return false;
    auto* target = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_actorFormId);
    if (!target) {
        SKSE::log::warn("AwwwBridge::Begin: could not resolve actor 0x{:08X}", a_actorFormId);
        return false;
    }
    auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
    if (!vm) {
        SKSE::log::warn("AwwwBridge::Begin: Papyrus VirtualMachine unavailable.");
        return false;
    }

    RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> nullCb;
    const bool ok = vm->DispatchStaticCall(
        "Awww",
        "Begin",
        RE::MakeFunctionArguments(std::move(target)),
        nullCb);
    SKSE::log::info("AwwwBridge::Begin: dispatched Awww.Begin(0x{:08X}) -> ok={}", a_actorFormId, ok);
    return ok;
}

bool IsValidCanonicalKey(std::string_view a_key) {
    return std::find(kAllTouchKeys.begin(), kAllTouchKeys.end(), a_key) != kAllTouchKeys.end();
}

std::vector<std::string> ExpandWhatTokens(std::string_view a_rawWhat) {
    std::vector<std::string> result;

    const std::string trimmed = ToLowerTrimmed(a_rawWhat);
    if (trimmed.empty()) {
        for (auto key : kAllTouchKeys) AddUnique(result, key);
        return result;
    }

    size_t pos = 0;
    while (pos < trimmed.size()) {
        while (pos < trimmed.size() &&
               (trimmed[pos] == ',' || trimmed[pos] == ';' || std::isspace(static_cast<unsigned char>(trimmed[pos])))) {
            ++pos;
        }
        if (pos >= trimmed.size()) break;

        size_t end = pos;
        while (end < trimmed.size() &&
               trimmed[end] != ',' && trimmed[end] != ';' && !std::isspace(static_cast<unsigned char>(trimmed[end]))) {
            ++end;
        }

        const std::string_view tok(trimmed.data() + pos, end - pos);
        pos = end;

        if (tok == "all" || tok == "everything") {
            for (auto key : kAllTouchKeys) AddUnique(result, key);
        } else if (tok == "touches") {
            for (auto key : kAllTouchKeys) {
                if (key != "scene") AddUnique(result, key);
            }
        } else if (tok == "kisses") {
            AddUnique(result, "kiss");
            AddUnique(result, "french");
            AddUnique(result, "peck");
        } else if (tok == "face") {
            for (std::string_view key : {"kiss", "french", "peck", "chin", "caress", "poke", "pinch", "flick", "boop"}) {
                AddUnique(result, key);
            }
        } else if (tok == "actions") {
            for (std::string_view key : {"hug", "lap", "sit", "feetup"}) {
                AddUnique(result, key);
            }
        } else if (IsValidCanonicalKey(tok)) {
            AddUnique(result, tok);
        } else {
            SKSE::log::debug("AwwwBridge::ExpandWhatTokens: ignoring unrecognized token '{}'", tok);
        }
    }

    return result;
}

std::string JoinKeys(const std::vector<std::string>& a_keys) {
    std::string out;
    for (size_t i = 0; i < a_keys.size(); ++i) {
        if (i > 0) out.push_back(' ');
        out += a_keys[i];
    }
    return out;
}

std::string_view GetHumanReadableKeyLabel(std::string_view a_key) {
    if (a_key == "scene")  return "any head-patting or physical affection scenes";
    if (a_key == "pat")    return "head pats";
    if (a_key == "kiss")   return "kisses";
    if (a_key == "french") return "deep/French kisses";
    if (a_key == "peck")   return "quick pecks";
    if (a_key == "chin")   return "chin touches";
    if (a_key == "caress") return "cheek caresses";
    if (a_key == "poke")   return "cheek pokes";
    if (a_key == "pinch")  return "cheek pinches";
    if (a_key == "flick")  return "forehead flicks";
    if (a_key == "boop")   return "nose boops";
    if (a_key == "ears")   return "ear scratches";
    if (a_key == "hug")    return "hugs";
    if (a_key == "lap")    return "resting in lap";
    if (a_key == "sit")    return "sitting together";
    if (a_key == "feetup") return "putting feet up";
    if (a_key == "thigh")  return "thigh touches";
    return a_key;
}

}  // namespace AwwwNet::AwwwBridge
