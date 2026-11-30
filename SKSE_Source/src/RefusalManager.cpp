#include "PCH.h"

#include "RefusalManager.h"
#include "AwwwBridge.h"
#include "Config.h"

namespace AwwwNet {

namespace {

constexpr std::uint32_t kMaxStringLen = 4096;

bool WriteString(SKSE::SerializationInterface* a_intfc, const std::string& a_str) {
    const auto len = static_cast<std::uint32_t>(std::min<size_t>(a_str.size(), kMaxStringLen));
    if (!a_intfc->WriteRecordData(len)) return false;
    if (len > 0 && !a_intfc->WriteRecordData(a_str.data(), len)) return false;
    return true;
}

bool ReadString(SKSE::SerializationInterface* a_intfc, std::string& a_out) {
    std::uint32_t len = 0;
    if (a_intfc->ReadRecordData(len) != sizeof(len)) return false;
    if (len > kMaxStringLen) return false;
    a_out.assign(len, '\0');
    if (len > 0 && a_intfc->ReadRecordData(a_out.data(), len) != len) return false;
    return true;
}

}  // namespace

void RefusalManager::RegisterSerialization() {
    auto* serialization = SKSE::GetSerializationInterface();
    if (!serialization) {
        SKSE::log::error("RefusalManager: SKSE SerializationInterface unavailable.");
        return;
    }

    serialization->SetUniqueID(kSerializationUniqueID);
    serialization->SetSaveCallback(OnSave);
    serialization->SetLoadCallback(OnLoad);
    serialization->SetRevertCallback(OnRevert);
    SKSE::log::info("RefusalManager: registered SKSE co-save serialization (UID='AWWN').");
}

bool RefusalManager::ApplyRefusal(RE::FormID a_actorId,
                                  const std::string& a_rawWhat,
                                  const std::string& a_reason,
                                  float a_seconds,
                                  std::vector<std::string>* a_outAppliedKeys) {
    if (a_actorId == 0 || !AwwwBridge::IsConnected()) {
        return false;
    }

    auto keys = AwwwBridge::ExpandWhatTokens(a_rawWhat);
    if (keys.empty()) {
        SKSE::log::warn("RefusalManager::ApplyRefusal: no valid touch keys in '{}'", a_rawWhat);
        return false;
    }

    // Apply optional max duration cap from config
    float effectiveSeconds = a_seconds;
    const float maxSec     = Config::GetSingleton().MaxRefusalSeconds();
    if (maxSec > 0.0f) {
        if (effectiveSeconds <= 0.0f || effectiveSeconds > maxSec) {
            effectiveSeconds = maxSec;
        }
    }

    const std::string joined = AwwwBridge::JoinKeys(keys);
    if (!AwwwBridge::Refuse(a_actorId, joined, a_reason, effectiveSeconds)) {
        SKSE::log::warn("RefusalManager::ApplyRefusal: Awww! refused call for actor=0x{:08X} what='{}'",
                        a_actorId, joined);
        return false;
    }

    const auto now        = std::chrono::steady_clock::now();
    const bool indefinite = (effectiveSeconds <= 0.0f);

    {
        std::unique_lock lock(m_mutex);
        PruneExpiredLocked(now);
        auto& actorMap = m_refusals[a_actorId];
        for (const auto& key : keys) {
            RefusalEntry entry;
            entry.reason                = a_reason;
            entry.indefinite            = indefinite;
            entry.savedRemainingSeconds = indefinite ? 0.0f : effectiveSeconds;
            if (!indefinite) {
                entry.expiresAt = now + std::chrono::milliseconds(static_cast<std::int64_t>(effectiveSeconds * 1000.0f));
            }
            actorMap[key] = std::move(entry);
        }
    }

    if (a_outAppliedKeys) {
        *a_outAppliedKeys = std::move(keys);
    }

    SKSE::log::info("RefusalManager::ApplyRefusal: actor=0x{:08X} what='{}' reason='{}' seconds={:.1f} (indefinite={})",
                    a_actorId, joined, a_reason, effectiveSeconds, indefinite);
    return true;
}

bool RefusalManager::LiftRefusal(RE::FormID a_actorId,
                                 const std::string& a_rawWhat,
                                 std::vector<std::string>* a_outLiftedKeys) {
    if (a_actorId == 0 || !AwwwBridge::IsConnected()) {
        return false;
    }

    auto keys = AwwwBridge::ExpandWhatTokens(a_rawWhat);
    if (keys.empty()) {
        SKSE::log::warn("RefusalManager::LiftRefusal: no valid touch keys in '{}'", a_rawWhat);
        return false;
    }

    const std::string joined     = AwwwBridge::JoinKeys(keys);
    const bool        awwwLifted = AwwwBridge::Allow(a_actorId, joined);

    std::vector<std::string> removedLocally;
    {
        std::unique_lock lock(m_mutex);
        PruneExpiredLocked(std::chrono::steady_clock::now());

        auto actorIt = m_refusals.find(a_actorId);
        if (actorIt != m_refusals.end()) {
            for (const auto& key : keys) {
                if (actorIt->second.erase(key) > 0) {
                    removedLocally.push_back(key);
                }
            }
            if (actorIt->second.empty()) {
                m_refusals.erase(actorIt);
            }
        }
    }

    if (a_outLiftedKeys) {
        *a_outLiftedKeys = removedLocally.empty() ? keys : removedLocally;
    }

    const bool anyLifted = awwwLifted || !removedLocally.empty();
    SKSE::log::info("RefusalManager::LiftRefusal: actor=0x{:08X} what='{}' awwwLifted={} localRemoved={}",
                    a_actorId, joined, awwwLifted, removedLocally.size());
    return anyLifted;
}

bool RefusalManager::HasActiveRefusals(RE::FormID a_actorId) const {
    if (a_actorId == 0) return false;

    std::shared_lock lock(m_mutex);
    auto             it = m_refusals.find(a_actorId);
    if (it == m_refusals.end()) return false;

    const auto now = std::chrono::steady_clock::now();
    for (const auto& [key, entry] : it->second) {
        if (entry.indefinite || now < entry.expiresAt) {
            return true;
        }
    }
    return false;
}

bool RefusalManager::IsKeyRefused(RE::FormID a_actorId, std::string_view a_key) const {
    if (a_actorId == 0 || a_key.empty()) return false;

    std::shared_lock lock(m_mutex);
    auto             actorIt = m_refusals.find(a_actorId);
    if (actorIt == m_refusals.end()) return false;

    auto keyIt = actorIt->second.find(std::string(a_key));
    if (keyIt == actorIt->second.end()) return false;

    return keyIt->second.indefinite || std::chrono::steady_clock::now() < keyIt->second.expiresAt;
}

std::vector<ActiveRefusalSnapshot> RefusalManager::GetActiveRefusals(RE::FormID a_actorId) const {
    std::vector<ActiveRefusalSnapshot> out;
    if (a_actorId == 0) return out;

    std::shared_lock lock(m_mutex);
    auto             it = m_refusals.find(a_actorId);
    if (it == m_refusals.end()) return out;

    const auto now = std::chrono::steady_clock::now();
    for (const auto& [key, entry] : it->second) {
        if (entry.indefinite) {
            out.push_back({key, entry.reason, true, 0.0f});
        } else if (now < entry.expiresAt) {
            const float rem = std::chrono::duration<float>(entry.expiresAt - now).count();
            out.push_back({key, entry.reason, false, rem});
        }
    }
    return out;
}

void RefusalManager::ReapplyAfterLoad() {
    if (!AwwwBridge::IsConnected()) {
        return;
    }

    struct PendingItem {
        RE::FormID  actorId;
        std::string key;
        std::string reason;
        float       seconds;
    };

    std::vector<PendingItem> items;
    const auto               now = std::chrono::steady_clock::now();
    {
        std::unique_lock lock(m_mutex);
        if (!m_pendingReapply) return;
        m_pendingReapply = false;

        for (auto actorIt = m_refusals.begin(); actorIt != m_refusals.end();) {
            for (auto keyIt = actorIt->second.begin(); keyIt != actorIt->second.end();) {
                auto& entry = keyIt->second;
                if (entry.indefinite) {
                    items.push_back({actorIt->first, keyIt->first, entry.reason, 0.0f});
                    ++keyIt;
                } else {
                    const float rem = entry.savedRemainingSeconds;
                    if (rem <= 1.0f) {
                        keyIt = actorIt->second.erase(keyIt);
                    } else {
                        entry.expiresAt = now + std::chrono::milliseconds(static_cast<std::int64_t>(rem * 1000.0f));
                        items.push_back({actorIt->first, keyIt->first, entry.reason, rem});
                        ++keyIt;
                    }
                }
            }
            if (actorIt->second.empty()) {
                actorIt = m_refusals.erase(actorIt);
            } else {
                ++actorIt;
            }
        }
    }

    size_t applied = 0;
    size_t failed  = 0;
    for (const auto& item : items) {
        if (AwwwBridge::Refuse(item.actorId, item.key, item.reason, item.seconds)) {
            ++applied;
        } else {
            ++failed;
            SKSE::log::debug("RefusalManager::ReapplyAfterLoad: failed to reapply actor=0x{:08X} key='{}'",
                             item.actorId, item.key);
        }
    }

    if (!items.empty()) {
        SKSE::log::info("RefusalManager::ReapplyAfterLoad: re-applied {} refusal(s) to Awww! ({} failed/unloaded)",
                        applied, failed);
    }
}

void RefusalManager::ClearAll() {
    std::unique_lock lock(m_mutex);
    m_refusals.clear();
    m_pendingReapply = false;
}

void RefusalManager::PruneExpiredLocked(std::chrono::steady_clock::time_point a_now) {
    for (auto actorIt = m_refusals.begin(); actorIt != m_refusals.end();) {
        for (auto keyIt = actorIt->second.begin(); keyIt != actorIt->second.end();) {
            if (!keyIt->second.indefinite && a_now >= keyIt->second.expiresAt) {
                keyIt = actorIt->second.erase(keyIt);
            } else {
                ++keyIt;
            }
        }
        if (actorIt->second.empty()) {
            actorIt = m_refusals.erase(actorIt);
        } else {
            ++actorIt;
        }
    }
}

void RefusalManager::OnSave(SKSE::SerializationInterface* a_intfc) {
    GetSingleton().SaveImpl(a_intfc);
}

void RefusalManager::OnLoad(SKSE::SerializationInterface* a_intfc) {
    GetSingleton().LoadImpl(a_intfc);
}

void RefusalManager::OnRevert(SKSE::SerializationInterface*) {
    GetSingleton().RevertImpl();
}

void RefusalManager::SaveImpl(SKSE::SerializationInterface* a_intfc) {
    if (!a_intfc) return;

    struct FlatRecord {
        RE::FormID   actorId;
        std::uint8_t indefinite;
        float        remainingSeconds;
        std::string  key;
        std::string  reason;
    };

    std::vector<FlatRecord> records;
    const auto              now = std::chrono::steady_clock::now();
    {
        std::unique_lock lock(m_mutex);
        PruneExpiredLocked(now);
        for (const auto& [actorId, actorMap] : m_refusals) {
            for (const auto& [key, entry] : actorMap) {
                float rem = 0.0f;
                if (!entry.indefinite) {
                    rem = std::chrono::duration<float>(entry.expiresAt - now).count();
                    if (rem <= 1.0f) continue;
                }
                records.push_back({
                    actorId,
                    static_cast<std::uint8_t>(entry.indefinite ? 1 : 0),
                    rem,
                    key,
                    entry.reason
                });
            }
        }
    }

    if (records.empty()) {
        SKSE::log::debug("RefusalManager::OnSave: no active refusals to save.");
        return;
    }

    if (!a_intfc->OpenRecord(kRefusalRecordType, kRefusalRecordVersion)) {
        SKSE::log::error("RefusalManager::OnSave: failed to open RFSL record.");
        return;
    }

    const auto count = static_cast<std::uint32_t>(records.size());
    if (!a_intfc->WriteRecordData(count)) {
        SKSE::log::error("RefusalManager::OnSave: failed to write record count.");
        return;
    }

    for (const auto& rec : records) {
        if (!a_intfc->WriteRecordData(rec.actorId) ||
            !a_intfc->WriteRecordData(rec.indefinite) ||
            !a_intfc->WriteRecordData(rec.remainingSeconds) ||
            !WriteString(a_intfc, rec.key) ||
            !WriteString(a_intfc, rec.reason)) {
            SKSE::log::error("RefusalManager::OnSave: failed writing refusal record for actor=0x{:08X}", rec.actorId);
            return;
        }
    }

    SKSE::log::info("RefusalManager::OnSave: serialized {} active refusal(s).", records.size());
}

void RefusalManager::LoadImpl(SKSE::SerializationInterface* a_intfc) {
    if (!a_intfc) return;

    std::unique_lock lock(m_mutex);
    m_refusals.clear();
    m_pendingReapply = false;

    std::uint32_t type    = 0;
    std::uint32_t version = 0;
    std::uint32_t length  = 0;
    size_t        loaded  = 0;
    size_t        skipped = 0;

    while (a_intfc->GetNextRecordInfo(type, version, length)) {
        if (type != kRefusalRecordType) continue;
        if (version != kRefusalRecordVersion) {
            SKSE::log::warn("RefusalManager::OnLoad: unsupported RFSL version {}, skipping.", version);
            continue;
        }

        std::uint32_t count = 0;
        if (a_intfc->ReadRecordData(count) != sizeof(count)) {
            SKSE::log::error("RefusalManager::OnLoad: truncated RFSL count.");
            break;
        }

        const auto now = std::chrono::steady_clock::now();
        for (std::uint32_t i = 0; i < count; ++i) {
            RE::FormID   savedFormId = 0;
            std::uint8_t indefinite  = 0;
            float        remSeconds  = 0.0f;
            std::string  key;
            std::string  reason;

            if (a_intfc->ReadRecordData(savedFormId) != sizeof(savedFormId) ||
                a_intfc->ReadRecordData(indefinite) != sizeof(indefinite) ||
                a_intfc->ReadRecordData(remSeconds) != sizeof(remSeconds) ||
                !ReadString(a_intfc, key) ||
                !ReadString(a_intfc, reason)) {
                SKSE::log::error("RefusalManager::OnLoad: truncated RFSL entry #{}.", i);
                break;
            }

            RE::FormID resolvedFormId = 0;
            if (!a_intfc->ResolveFormID(savedFormId, resolvedFormId) || resolvedFormId == 0) {
                ++skipped;
                continue;
            }
            if (!AwwwBridge::IsValidCanonicalKey(key)) {
                ++skipped;
                continue;
            }
            if (!indefinite && remSeconds <= 1.0f) {
                ++skipped;
                continue;
            }

            RefusalEntry entry;
            entry.reason                = std::move(reason);
            entry.indefinite            = (indefinite != 0);
            entry.savedRemainingSeconds = entry.indefinite ? 0.0f : remSeconds;
            if (!entry.indefinite) {
                entry.expiresAt = now + std::chrono::milliseconds(static_cast<std::int64_t>(remSeconds * 1000.0f));
            }
            m_refusals[resolvedFormId][std::move(key)] = std::move(entry);
            ++loaded;
        }
    }

    if (loaded > 0) {
        m_pendingReapply = true;
    }

    SKSE::log::info("RefusalManager::OnLoad: loaded {} refusal(s) from co-save ({} skipped).", loaded, skipped);
}

void RefusalManager::RevertImpl() {
    std::unique_lock lock(m_mutex);
    m_refusals.clear();
    m_pendingReapply = false;
    SKSE::log::debug("RefusalManager::OnRevert: cleared in-memory refusals.");
}

}  // namespace AwwwNet
