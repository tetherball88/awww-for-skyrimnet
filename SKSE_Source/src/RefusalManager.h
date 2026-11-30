#pragma once

#include <chrono>
#include <map>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace AwwwNet {

struct ActiveRefusalSnapshot {
    std::string key;
    std::string reason;
    bool        indefinite{false};
    float       remainingSeconds{0.0f};
};

/**
 * Tracks active Awww! refusals per actor and persists them across saves via
 * SKSE co-save serialization (re-applying them on kPostLoadGame because Awww!
 * clears indefinite refusals on save load).
 */
class RefusalManager {
public:
    static constexpr std::uint32_t kSerializationUniqueID = 'AWWN';
    static constexpr std::uint32_t kRefusalRecordType     = 'RFSL';
    static constexpr std::uint32_t kRefusalRecordVersion  = 1;

    static RefusalManager& GetSingleton() {
        static RefusalManager instance;
        return instance;
    }

    /// Registers SKSE Save/Load/Revert callbacks. Call once during SKSEPluginLoad.
    void RegisterSerialization();

    /// Applies refusal through Awww! API and records it for co-save persistence.
    /// Returns true if at least one valid key was refused.
    bool ApplyRefusal(RE::FormID a_actorId,
                      const std::string& a_rawWhat,
                      const std::string& a_reason,
                      float a_seconds,
                      std::vector<std::string>* a_outAppliedKeys = nullptr);

    /// Lifts refusals through Awww! API and updates our tracked table.
    /// Returns true if at least one refusal was lifted.
    bool LiftRefusal(RE::FormID a_actorId,
                     const std::string& a_rawWhat,
                     std::vector<std::string>* a_outLiftedKeys = nullptr);

    /// True if this actor currently has at least one non-expired refusal.
    bool HasActiveRefusals(RE::FormID a_actorId) const;

    /// True if the specific canonical key (e.g. "scene") is currently refused for this actor.
    bool IsKeyRefused(RE::FormID a_actorId, std::string_view a_key) const;

    /// Returns a snapshot of all non-expired refusals for this actor.
    std::vector<ActiveRefusalSnapshot> GetActiveRefusals(RE::FormID a_actorId) const;

    /// Re-applies all loaded refusals into Awww! after a save finishes loading.
    /// Must be called on the game thread at/after kPostLoadGame.
    void ReapplyAfterLoad();

    /// Clears all in-memory refusals (e.g. on NewGame or Revert).
    void ClearAll();

private:
    RefusalManager() = default;

    struct RefusalEntry {
        std::string                           reason;
        bool                                  indefinite{false};
        float                                 savedRemainingSeconds{0.0f};
        std::chrono::steady_clock::time_point expiresAt{};
    };

    static void OnSave(SKSE::SerializationInterface* a_intfc);
    static void OnLoad(SKSE::SerializationInterface* a_intfc);
    static void OnRevert(SKSE::SerializationInterface* a_intfc);

    void SaveImpl(SKSE::SerializationInterface* a_intfc);
    void LoadImpl(SKSE::SerializationInterface* a_intfc);
    void RevertImpl();

    void PruneExpiredLocked(std::chrono::steady_clock::time_point a_now);

    mutable std::shared_mutex                                              m_mutex;
    std::unordered_map<RE::FormID, std::map<std::string, RefusalEntry>>    m_refusals;
    bool                                                                   m_pendingReapply{false};
};

}  // namespace AwwwNet
