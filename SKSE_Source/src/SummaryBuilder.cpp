#include "PCH.h"

#include "SummaryBuilder.h"
#include "AwwwBridge.h"

#include <cmath>
#include <sstream>

namespace AwwwNet::SummaryBuilder {

namespace {

std::string Trim(std::string_view a_sv) {
    size_t start = 0;
    while (start < a_sv.size() && std::isspace(static_cast<unsigned char>(a_sv[start]))) ++start;
    size_t end = a_sv.size();
    while (end > start && std::isspace(static_cast<unsigned char>(a_sv[end - 1]))) --end;
    return std::string(a_sv.substr(start, end - start));
}

int ParseIntOr(const std::unordered_map<std::string, std::string>& a_map, const char* a_key, int a_def = 0) {
    auto it = a_map.find(a_key);
    if (it == a_map.end() || it->second.empty()) return a_def;
    try {
        return std::stoi(it->second);
    } catch (...) {
        return a_def;
    }
}

bool ParseBoolOr(const std::unordered_map<std::string, std::string>& a_map, const char* a_key, bool a_def = false) {
    auto it = a_map.find(a_key);
    if (it == a_map.end() || it->second.empty()) return a_def;
    return it->second == "1" || it->second == "true" || it->second == "True";
}

std::string ParseStringOr(const std::unordered_map<std::string, std::string>& a_map,
                          const char* a_key,
                          const char* a_def = "") {
    auto it = a_map.find(a_key);
    return (it != a_map.end()) ? it->second : std::string(a_def);
}

std::string JoinNaturalList(const std::vector<std::string>& a_items) {
    if (a_items.empty()) return "";
    if (a_items.size() == 1) return a_items[0];
    if (a_items.size() == 2) return a_items[0] + " and " + a_items[1];

    std::string out;
    for (size_t i = 0; i < a_items.size(); ++i) {
        if (i > 0) {
            out += (i + 1 == a_items.size()) ? ", and " : ", ";
        }
        out += a_items[i];
    }
    return out;
}

std::string FormatDuration(float a_seconds) {
    const int sec = static_cast<int>(std::round(a_seconds));
    if (sec < 5) return "a brief moment";
    if (sec < 60) return std::to_string(sec) + " seconds";
    const int mins = sec / 60;
    const int rem  = sec % 60;
    if (rem < 10) {
        return mins == 1 ? "about a minute" : ("about " + std::to_string(mins) + " minutes");
    }
    return std::to_string(mins) + (mins == 1 ? " minute and " : " minutes and ") + std::to_string(rem) + " seconds";
}

std::string PluralizeCount(int a_count, const char* a_singular, const char* a_plural) {
    if (a_count <= 1) return std::string(a_singular);
    return std::to_string(a_count) + " " + a_plural;
}

std::string FormatMoodLabel(std::string_view a_mood) {
    std::string out(a_mood);
    std::replace(out.begin(), out.end(), '_', ' ');
    return out;
}

int TrackedCount(const std::optional<ActiveScene>& a_tracked, const char* a_key) {
    if (!a_tracked) return 0;
    auto it = a_tracked->touchCounts.find(a_key);
    return (it != a_tracked->touchCounts.end()) ? it->second : 0;
}

}  // namespace

std::unordered_map<std::string, std::string> ParseKeyValueArgs(std::string_view a_strArg) {
    std::unordered_map<std::string, std::string> out;
    size_t pos = 0;
    while (pos < a_strArg.size()) {
        size_t semi = a_strArg.find(';', pos);
        if (semi == std::string_view::npos) semi = a_strArg.size();

        const std::string_view pair = a_strArg.substr(pos, semi - pos);
        const size_t           eq   = pair.find('=');
        if (eq != std::string_view::npos) {
            std::string key = Trim(pair.substr(0, eq));
            std::string val = Trim(pair.substr(eq + 1));
            if (!key.empty()) {
                out[std::move(key)] = std::move(val);
            }
        }
        pos = semi + 1;
    }
    return out;
}

SceneStartedPayload ParseSceneStarted(std::string_view a_strArg) {
    const auto kv = ParseKeyValueArgs(a_strArg);
    SceneStartedPayload p;
    p.version = ParseIntOr(kv, "v", 1);
    p.rel     = ParseStringOr(kv, "rel", "");
    p.lover   = ParseBoolOr(kv, "lover", false);
    p.seated  = ParseBoolOr(kv, "seated", false);
    p.asleep  = ParseBoolOr(kv, "asleep", false);
    return p;
}

TouchStartedPayload ParseTouchStarted(std::string_view a_strArg, float a_numArg) {
    const auto kv = ParseKeyValueArgs(a_strArg);
    TouchStartedPayload p;
    p.version = ParseIntOr(kv, "v", 1);
    p.touch   = ParseStringOr(kv, "touch", "");
    p.rel     = ParseStringOr(kv, "rel", "");
    p.lover   = ParseBoolOr(kv, "lover", false);
    p.held    = ParseBoolOr(kv, "held", false);
    p.sit     = ParseBoolOr(kv, "sit", false);
    p.count   = std::max(1, static_cast<int>(std::round(a_numArg)));
    return p;
}

SceneEndedPayload ParseSceneEnded(std::string_view a_strArg, float a_numArg) {
    const auto kv = ParseKeyValueArgs(a_strArg);
    SceneEndedPayload p;
    p.version        = ParseIntOr(kv, "v", 1);
    p.end            = ParseStringOr(kv, "end", "left");
    p.mood           = ParseStringOr(kv, "mood", "");
    p.rel            = ParseStringOr(kv, "rel", "");
    p.gentle         = ParseIntOr(kv, "gentle", 0);
    p.rough          = ParseIntOr(kv, "rough", 0);
    p.kisses         = ParseIntOr(kv, "kisses", 0);
    p.french         = ParseIntOr(kv, "french", 0);
    p.pecks          = ParseIntOr(kv, "pecks", 0);
    p.pokes          = ParseIntOr(kv, "pokes", 0);
    p.pinches        = ParseIntOr(kv, "pinches", 0);
    p.boops          = ParseIntOr(kv, "boops", 0);
    p.flicks         = ParseIntOr(kv, "flicks", 0);
    p.chin           = ParseIntOr(kv, "chin", 0);
    p.lap            = ParseIntOr(kv, "lap", 0);
    p.asleep         = ParseBoolOr(kv, "asleep", false);
    p.secondsTouched = std::max(0.0f, a_numArg);
    return p;
}

std::string BuildSceneStartDescription(const std::string& a_playerName,
                                       const std::string& a_npcName,
                                       const SceneStartedPayload& a_payload) {
    if (a_payload.asleep) {
        return a_playerName + " quietly leaned near the sleeping " + a_npcName +
               " and reached out to touch them gently.";
    }
    if (a_payload.seated) {
        return a_playerName + " leaned close beside " + a_npcName +
               " while they were seated, reaching out to offer gentle physical affection.";
    }
    return a_playerName + " stepped close to " + a_npcName +
           " and raised a hand to pat their head.";
}

std::string BuildTouchDescription(const std::string& a_playerName,
                                  const std::string& a_npcName,
                                  const TouchStartedPayload& a_payload) {
    const std::string& t      = a_payload.touch;
    const std::string  sitCtx = a_payload.sit ? " while sitting close together" : "";

    if (t == "pat") {
        if (a_payload.count <= 1) {
            return a_playerName + " gently patted " + a_npcName + "'s head" + sitCtx + ".";
        }
        return a_playerName + " continued stroking and patting " + a_npcName + "'s head" + sitCtx + ".";
    }
    if (t == "kiss") {
        if (a_payload.held) {
            return a_playerName + " leaned in and held " + a_npcName + " in a lingering kiss" + sitCtx + ".";
        }
        return a_playerName + " leaned in and kissed " + a_npcName + sitCtx + ".";
    }
    if (t == "french") {
        return a_playerName + " pulled " + a_npcName + " close for a deep, passionate French kiss" + sitCtx + ".";
    }
    if (t == "peck") {
        return a_playerName + " gave " + a_npcName + " a quick, affectionate peck" + sitCtx + ".";
    }
    if (t == "chin") {
        return a_playerName + " gently lifted " + a_npcName + "'s chin to meet their eyes" + sitCtx + ".";
    }
    if (t == "caress") {
        return a_playerName + " softly caressed " + a_npcName + "'s cheek" + sitCtx + ".";
    }
    if (t == "poke") {
        if (a_payload.count > 1) {
            return a_playerName + " playfully poked " + a_npcName + "'s cheek again" + sitCtx + ".";
        }
        return a_playerName + " playfully poked " + a_npcName + "'s cheek" + sitCtx + ".";
    }
    if (t == "pinch") {
        return a_playerName + " pinched " + a_npcName + "'s cheek" + sitCtx + ".";
    }
    if (t == "flick") {
        return a_playerName + " playfully flicked " + a_npcName + "'s forehead" + sitCtx + ".";
    }
    if (t == "boop") {
        return a_playerName + " booped " + a_npcName + " on the nose" + sitCtx + ".";
    }
    if (t == "ears") {
        return a_playerName + " gently scratched and rubbed " + a_npcName + "'s ears" + sitCtx + ".";
    }
    if (t == "hug") {
        return a_playerName + " wrapped their arms around " + a_npcName + " in a warm hug" + sitCtx + ".";
    }
    if (t == "lap") {
        return a_npcName + " lay back with their head resting in " + a_playerName + "'s lap.";
    }
    if (t == "sit") {
        return a_playerName + " invited " + a_npcName + " to sit closely together side by side.";
    }
    if (t == "feetup") {
        return a_npcName + " relaxed and rested their feet up while sitting beside " + a_playerName + ".";
    }
    if (t == "thigh") {
        return a_playerName + " rested a warm hand on " + a_npcName + "'s thigh" + sitCtx + ".";
    }

    return a_playerName + " touched " + a_npcName + " affectionately (" + t + ")" + sitCtx + ".";
}

std::string FormatDurationLabel(float a_seconds) {
    return FormatDuration(a_seconds);
}

std::string BuildGesturesPhrase(const std::string& a_playerName,
                                const SceneEndedPayload& a_payload,
                                const std::optional<ActiveScene>& a_tracked) {
    const int pats    = std::max(a_payload.gentle, TrackedCount(a_tracked, "pat"));
    const int rough   = a_payload.rough;
    const int kisses  = std::max(a_payload.kisses, TrackedCount(a_tracked, "kiss"));
    const int french  = std::max(a_payload.french, TrackedCount(a_tracked, "french"));
    const int pecks   = std::max(a_payload.pecks, TrackedCount(a_tracked, "peck"));
    const int hugs    = TrackedCount(a_tracked, "hug");
    const int laps    = std::max(a_payload.lap, TrackedCount(a_tracked, "lap"));
    const int sits    = TrackedCount(a_tracked, "sit");
    const int feetup  = TrackedCount(a_tracked, "feetup");
    const int thighs  = TrackedCount(a_tracked, "thigh");
    const int caress  = TrackedCount(a_tracked, "caress");
    const int chin    = std::max(a_payload.chin, TrackedCount(a_tracked, "chin"));
    const int ears    = TrackedCount(a_tracked, "ears");
    const int boops   = std::max(a_payload.boops, TrackedCount(a_tracked, "boop"));
    const int pokes   = std::max(a_payload.pokes, TrackedCount(a_tracked, "poke"));
    const int pinches = std::max(a_payload.pinches, TrackedCount(a_tracked, "pinch"));
    const int flicks  = std::max(a_payload.flicks, TrackedCount(a_tracked, "flick"));

    std::vector<std::string> gestures;
    if (pats > 0)    gestures.push_back(rough > pats ? "head pats" : "gentle head pats");
    if (caress > 0)  gestures.push_back(PluralizeCount(caress, "a cheek caress", "cheek caresses"));
    if (chin > 0)    gestures.push_back(PluralizeCount(chin, "a gentle chin lift", "chin touches"));
    if (ears > 0)    gestures.push_back(PluralizeCount(ears, "ear scratches", "ear scratches"));
    if (hugs > 0)    gestures.push_back(PluralizeCount(hugs, "a warm hug", "hugs"));
    if (sits > 0)    gestures.push_back("sitting closely together");
    if (laps > 0)    gestures.push_back("resting in " + a_playerName + "'s lap");
    if (feetup > 0)  gestures.push_back("putting their feet up");
    if (thighs > 0)  gestures.push_back(PluralizeCount(thighs, "a thigh touch", "thigh touches"));
    if (french > 0)  gestures.push_back(PluralizeCount(french, "a deep French kiss", "deep French kisses"));
    if (kisses > 0)  gestures.push_back(PluralizeCount(kisses, "a lingering kiss", "lingering kisses"));
    if (pecks > 0)   gestures.push_back(PluralizeCount(pecks, "a quick peck", "quick pecks"));
    if (boops > 0)   gestures.push_back(PluralizeCount(boops, "a nose boop", "nose boops"));
    if (pokes > 0)   gestures.push_back(PluralizeCount(pokes, "a cheek poke", "cheek pokes"));
    if (pinches > 0) gestures.push_back(PluralizeCount(pinches, "a cheek pinch", "cheek pinches"));
    if (flicks > 0)  gestures.push_back(PluralizeCount(flicks, "a forehead flick", "forehead flicks"));
    if (rough > 0 && gestures.empty()) {
        gestures.push_back("rough handling");
    }
    return JoinNaturalList(gestures);
}

std::string BuildEndingPhrase(const std::string& a_playerName,
                              const std::string& a_npcName,
                              const SceneEndedPayload& a_payload) {
    if (a_payload.end == "fight") {
        return a_npcName + " had completely had enough and started a fistfight with " + a_playerName + ".";
    }
    if (a_payload.end == "enough") {
        return a_npcName + " had enough and pushed " + a_playerName + " away to end it.";
    }
    if (a_payload.end == "cut") {
        return "The moment was abruptly interrupted.";
    }
    if (a_payload.asleep) {
        return a_npcName + " drifted off to sleep in the comfort of it.";
    }
    return a_playerName + " gently stepped back.";
}

std::string MapJevMoodToPhrase(std::string_view a_jevKey) {
    if (a_jevKey == "warm")          return "warm and affectionate";
    if (a_jevKey == "happy")         return "happy";
    if (a_jevKey == "flustered")     return "flustered";
    if (a_jevKey == "amused")        return "amused";
    if (a_jevKey == "relaxed")       return "calm and relaxed";
    if (a_jevKey == "content")       return "content";
    if (a_jevKey == "puzzled")       return "puzzled";
    if (a_jevKey == "wary")          return "wary";
    if (a_jevKey == "uncomfortable") return "uncomfortable";
    if (a_jevKey == "annoyed")       return "annoyed";
    if (a_jevKey == "furious")       return "furious";
    return FormatMoodLabel(a_jevKey);
}

std::string BuildSceneEndSummary(const std::string& a_playerName,
                                 const std::string& a_npcName,
                                 const SceneEndedPayload& a_payload,
                                 const std::optional<ActiveScene>& a_tracked,
                                 const std::string& a_moodOverride) {
    const std::string gesturesPhrase = BuildGesturesPhrase(a_playerName, a_payload, a_tracked);

    std::ostringstream ss;
    if (!gesturesPhrase.empty()) {
        ss << a_playerName << " shared a close moment with " << a_npcName << " (" << gesturesPhrase << ")";
    } else {
        ss << a_playerName << " spent a brief close moment patting " << a_npcName;
    }

    if (a_payload.secondsTouched >= 3.0f) {
        ss << " for " << FormatDuration(a_payload.secondsTouched);
    }
    ss << ".";

    if (a_payload.rough > 0 && a_payload.rough >= a_payload.gentle) {
        ss << " Some of the touching was rough.";
    }

    ss << " " << BuildEndingPhrase(a_playerName, a_npcName, a_payload);

    const std::string effectiveMood = !a_moodOverride.empty()
                                          ? MapJevMoodToPhrase(a_moodOverride)
                                          : FormatMoodLabel(a_payload.mood);
    const bool suppressRedundant =
        a_payload.end == "fight" ||
        a_payload.asleep ||
        (a_moodOverride.empty() && a_payload.end == "enough") ||
        effectiveMood == "had enough" ||
        effectiveMood == "wants a fight";

    if (!effectiveMood.empty() && !suppressRedundant) {
        ss << " By the end, " << a_npcName << " seemed " << effectiveMood << ".";
    }

    return ss.str();
}

std::string BuildSceneEndCue(const std::string& a_playerName,
                             const std::string& a_npcName,
                             const SceneEndedPayload& a_payload,
                             const std::optional<ActiveScene>& a_tracked,
                             const std::string& a_moodOverride) {
    if (a_payload.end == "fight") {
        return a_npcName + " completely lost patience with " + a_playerName +
               "'s unwanted touching and snapped into a fistfight!";
    }
    if (a_payload.end == "enough") {
        const std::string moodLabel = !a_moodOverride.empty()
                                          ? MapJevMoodToPhrase(a_moodOverride)
                                          : FormatMoodLabel(a_payload.mood);
        const bool        addMood   = !moodLabel.empty() && moodLabel != "had enough";
        return a_npcName + " had enough of " + a_playerName +
               "'s touching and pulled away, ending the interaction" +
               (addMood ? (" (feeling " + moodLabel + ").") : ".");
    }

    return BuildSceneEndSummary(a_playerName, a_npcName, a_payload, a_tracked, a_moodOverride);
}

std::string FormatRefusalsSummary(const std::vector<ActiveRefusalSnapshot>& a_refusals) {
    if (a_refusals.empty()) return "";

    std::unordered_set<std::string> keySet;
    for (const auto& r : a_refusals) keySet.insert(r.key);

    // Check if all 17 keys are blocked
    bool allBlocked = true;
    for (auto k : AwwwBridge::kAllTouchKeys) {
        if (!keySet.contains(std::string(k))) {
            allBlocked = false;
            break;
        }
    }
    if (allBlocked) {
        return "all head pats and physical affection";
    }

    std::vector<std::string> parts;
    std::unordered_set<std::string> consumed;

    if (keySet.contains("scene")) {
        parts.emplace_back("all patting/affection scenes");
        consumed.insert("scene");
    }

    const bool allKisses = keySet.contains("kiss") && keySet.contains("french") && keySet.contains("peck");
    if (allKisses) {
        parts.emplace_back("all kisses");
        consumed.insert("kiss");
        consumed.insert("french");
        consumed.insert("peck");
    }

    const bool allActions = keySet.contains("hug") && keySet.contains("lap") &&
                            keySet.contains("sit") && keySet.contains("feetup");
    if (allActions) {
        parts.emplace_back("hugs, lap resting, and sitting together");
        consumed.insert("hug");
        consumed.insert("lap");
        consumed.insert("sit");
        consumed.insert("feetup");
    }

    for (const auto& r : a_refusals) {
        if (consumed.contains(r.key)) continue;
        parts.emplace_back(AwwwBridge::GetHumanReadableKeyLabel(r.key));
    }

    return JoinNaturalList(parts);
}

}  // namespace AwwwNet::SummaryBuilder
