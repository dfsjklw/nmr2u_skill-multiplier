#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace skill_multiplier {

// Verified offsets for NMRiH2-Win64-Shipping.exe, Steam build 27282489.
constexpr int kSkillAppliedEffects = 0x38;  // UKPassiveSkillData::ConfigData (0x30) + AppliedEffects (0x08)
constexpr int kSoftClassPtrSize = 0x28;     // sizeof(TSoftClassPtr<UGameplayEffect>)
constexpr int kSoftClassAssetName = 0x10;   // FTopLevelAssetPath::AssetName inside TSoftClassPtr

constexpr int kGeDurationPolicy = 0x30;     // uint8_t: 0=Instant, 1=Infinite, 2=HasDuration
constexpr int kGeModifiers = 0x248;         // TArray<FGameplayModifierInfo>
constexpr int kModInfoSize = 0x338;         // sizeof(FGameplayModifierInfo)
constexpr int kModAttrName = 0x00;          // FGameplayAttribute::AttributeName (FString)
constexpr int kModAttrProp = 0x10;          // FGameplayAttribute::Attribute (FProperty*)
constexpr int kModAttrOwner = 0x30;         // FGameplayAttribute::AttributeOwner (UStruct*)
constexpr int kModOp = 0x38;                // uint8_t EGameplayModOp::Type
constexpr int kModCalcType = 0x40;          // uint8_t EGameplayEffectMagnitudeCalculation
constexpr int kModScalableValue = 0x48;     // FScalableFloat::Value (float)
constexpr int kModScalableCurve = 0x50;     // FScalableFloat::Curve.CurveTable (void*)

constexpr int kAscAvatarActor = 0x3f0;          // UAbilitySystemComponent::AvatarActor
constexpr int kAscActiveEffectsArray = 0x9d8;   // ActiveGameplayEffects (0x8a0) + GameplayEffects_Internal (0x138)
constexpr int kActiveGeSize = 0x368;            // sizeof(FActiveGameplayEffect)
constexpr int kActiveGeHandle = 0x0c;           // FActiveGameplayEffectHandle (8 bytes)
constexpr int kActiveGeDef = 0x18;              // Spec (0x18) + Def (0x00)
constexpr int kActiveGeSpecMods = 0x1c8;        // Spec (0x18) + Modifiers (0x1b0) = TArray<FModifierSpec>
constexpr int kActiveGeLevel = 0x2a8;           // Spec (0x18) + Level (0x290) = float

enum class Polarity : uint8_t { Neutral, Buff, Debuff };

enum class Domain : uint8_t {
    Damage,
    Headshot,
    Stability,
    Shove,
    Firearm,
    RecoilSpread,
    ActionSpeed,
    HealthDefense,
    Stamina,
    MedicalInfection,
    MovementStealth,
    InventoryUtility,
    Other,
};

constexpr int kDomainCount = 12;

struct DomainMeta {
    const char* key;
    const char* shortName;
};

inline constexpr DomainMeta kDomains[kDomainCount] = {
    {"DamageScale", "Damage"},
    {"HeadshotScale", "Headshot"},
    {"StabilityScale", "Stability"},
    {"ShoveScale", "Shove"},
    {"FirearmScale", "Firearm"},
    {"RecoilSpreadScale", "RecoilSpread"},
    {"ActionSpeedScale", "ActionSpeed"},
    {"HealthDefenseScale", "HealthDefense"},
    {"StaminaScale", "Stamina"},
    {"MedicalInfectionScale", "MedicalInfection"},
    {"MovementStealthScale", "MovementStealth"},
    {"InventoryUtilityScale", "InventoryUtility"},
};

inline const char* DomainName(Domain d) {
    const int idx = static_cast<int>(d);
    return (idx >= 0 && idx < kDomainCount) ? kDomains[idx].shortName : "Other";
}

struct Settings {
    float buffScale = 1.0f;
    float debuffScale = 1.0f;
    float domainScale[kDomainCount] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    bool logReport = false;
    bool useConfigFile = true;

    float ScaleFor(Domain d) const {
        const int idx = static_cast<int>(d);
        return (idx >= 0 && idx < kDomainCount) ? domainScale[idx] : 1.0f;
    }
};

struct RawByteArray {
    char* data;
    int num, max;
};

inline std::string ToLowerAscii(std::string_view s) {
    std::string out(s.size(), '\0');
    for (size_t i = 0; i < s.size(); ++i)
        out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[i])));
    return out;
}

inline std::string_view TrimAscii(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

inline std::string_view StripInlineComment(std::string_view s) {
    const size_t semi = s.find(';');
    const size_t hash = s.find('#');
    const size_t cut = std::min(semi, hash);
    if (cut != std::string_view::npos) s = s.substr(0, cut);
    return TrimAscii(s);
}

inline bool ParseBoolValue(std::string_view v, bool fallback) {
    const std::string l = ToLowerAscii(StripInlineComment(v));
    if (l == "1" || l == "true" || l == "yes" || l == "on") return true;
    if (l == "0" || l == "false" || l == "no" || l == "off") return false;
    return fallback;
}

inline bool ParseFloatValue(std::string_view v, float& out) {
    const std::string tmp(StripInlineComment(v));
    if (tmp.empty()) return false;
    char* end = nullptr;
    const float val = std::strtof(tmp.c_str(), &end);
    if (end == tmp.c_str() || *end != '\0' || !std::isfinite(val)) return false;
    out = val;
    return true;
}

inline int ParseConfigIni(std::string_view text, Settings& s) {
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
        text.remove_prefix(3);
    }
    int applied = 0;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string_view::npos) nl = text.size();
        std::string_view line = TrimAscii(text.substr(pos, nl - pos));
        pos = (nl == text.size()) ? text.size() + 1 : nl + 1;
        if (line.empty() || line.front() == ';' || line.front() == '#' || line.front() == '[') continue;
        const size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        const std::string key = ToLowerAscii(TrimAscii(line.substr(0, eq)));
        const std::string_view val = StripInlineComment(line.substr(eq + 1));
        float f = 0.0f;
        if (key == "buffmultiplier" && ParseFloatValue(val, f)) {
            s.buffScale = std::clamp(f, 0.0f, 10.0f);
            ++applied;
        } else if (key == "debuffmultiplier" && ParseFloatValue(val, f)) {
            s.debuffScale = std::clamp(f, 0.0f, 10.0f);
            ++applied;
        } else if (key == "logreport") {
            s.logReport = ParseBoolValue(val, s.logReport);
            ++applied;
        } else {
            for (int i = 0; i < kDomainCount; ++i) {
                if (key == ToLowerAscii(kDomains[i].key) && ParseFloatValue(val, f)) {
                    s.domainScale[i] = std::clamp(f, 0.0f, 10.0f);
                    ++applied;
                    break;
                }
            }
        }
    }
    return applied;
}

inline std::string FormatConfigIni(const Settings& s) {
    std::string out;
    out.reserve(1024);
    out += "; skill-multiplier configuration file (used when UseConfigFile=1 in mod settings)\n";
    out += "; Edit values below: auto-reloads within ~5s, on map change, or immediately via !skills in chat.\n\n";
    out += "[Settings]\n";
    char buf[128];
    std::snprintf(buf, sizeof(buf), "BuffMultiplier=%.2f\nDebuffMultiplier=%.2f\n\n", s.buffScale, s.debuffScale);
    out += buf;
    for (int i = 0; i < kDomainCount; ++i) {
        std::snprintf(buf, sizeof(buf), "%s=%.2f\n", kDomains[i].key, s.domainScale[i]);
        out += buf;
    }
    std::snprintf(buf, sizeof(buf), "\nLogReport=%d\n", s.logReport ? 1 : 0);
    out += buf;
    return out;
}

inline bool ContainsAny(std::string_view text, std::initializer_list<std::string_view> needles) {
    for (std::string_view n : needles) {
        if (text.find(n) != std::string_view::npos) return true;
    }
    return false;
}

// Returns true when a LOWER value is better for the player (e.g. RegenDelay, Cooldown, Drain, Recoil, Spread,
// IncomingDamage). Checked case-insensitively with positive exceptions evaluated first.
inline bool IsInverseAttribute(std::string_view /*owner*/, std::string_view attr) {
    const std::string a = ToLowerAscii(attr);
    if (a.empty()) return false;

    static constexpr std::initializer_list<std::string_view> kPositiveExceptions = {
        "spreaddecayrate",
        "recoildecaypercent",
        "recoildecayfullpercent",
        "staminarefunded",
        "reloadspeed",
        "interactionspeed",
        "swapweaponspeed",
        "playrate",
        "resistance",
        "mitigation",
        "maxweight",
        "stacksize",
        "maxstack",
        "outgoing",
    };
    if (ContainsAny(a, kPositiveExceptions)) return false;

    static constexpr std::initializer_list<std::string_view> kInversePatterns = {
        "delay",
        "cooldown",
        "drain",
        "staminacost",
        "weightmultiplier",
        "incomingdamage",
        "incomingzombiedamage",
        "environmentdamage",
        "friendlyfire",
        "selfexplosivedamage",
        "falloff",
        "noisestimuli",
        "gunshotstim",
        "infectionchance",
        "pillreductionperusage",
        "pillresistanceresettime",
        "speedreductionpercent",
        "bleedingdamage",
        "recoilstrength",
        "crouchrecoil",
        "recoilpitch",
        "recoilyaw",
        "recoilroll",
        "recoillimit",
        "recoilgaintime",
        "recoildecaytime",
        "spreaddegrees",
        "spreadmultiplier",
        "spreadincrease",
        "spreadgaintime",
        "initialadsspread",
    };
    return ContainsAny(a, kInversePatterns);
}

inline Domain ClassifyDomain(std::string_view owner, std::string_view attr) {
    const std::string o = ToLowerAscii(owner);
    const std::string a = ToLowerAscii(attr);

    if (o.find("stamina") != std::string::npos ||
        ContainsAny(a, {"staminacost", "staminadrain", "staminastarved", "staminarefunded", "regendelay", "regenrate",
                        "drainrate"}))
        return Domain::Stamina;

    if (ContainsAny(a, {"heal", "pill", "infection", "infectious", "bleeding"})) return Domain::MedicalInfection;

    if (o.find("inventory") != std::string::npos ||
        ContainsAny(a, {"backpack", "quickslot", "maxweight", "weightmultiplier", "stacksize", "maxstack",
                        "ammoreceived", "battery", "durability"}))
        return Domain::InventoryUtility;

    if (o.find("movement") != std::string::npos ||
        ContainsAny(a, {"movementspeed", "sprintingspeed", "noisestimuli", "gunshotstim"}))
        return Domain::MovementStealth;

    if (o.find("health") != std::string::npos ||
        ContainsAny(a, {"maxhealth", "shield", "mitigation", "incomingdamage", "incomingzombiedamage",
                        "environmentdamage", "zombieswipedamage", "friendlyfire", "selfexplosive", "downed",
                        "blockdamageangle", "damageblockangle"}))
        return Domain::HealthDefense;

    if (ContainsAny(a, {"playrate", "swapweaponspeed", "interactionspeed", "selfrevive", "turnrate", "lookuprate"}))
        return Domain::ActionSpeed;

    if (ContainsAny(a, {"recoil", "spread"})) return Domain::RecoilSpread;

    if (a.find("shove") != std::string::npos) return Domain::Shove;

    if (a.find("headshot") != std::string::npos) return Domain::Headshot;

    if (o.find("stability") != std::string::npos || a.find("stability") != std::string::npos) return Domain::Stability;

    if (ContainsAny(a, {"reload", "rateoffire", "cooldown", "ammocapacity", "ammochamberable", "bulletspershot",
                        "penetration", "range", "falloff"}))
        return Domain::Firearm;

    if (ContainsAny(a, {"damage", "cleave", "limb", "throw"})) return Domain::Damage;

    return Domain::Other;
}

inline const char* PolarityName(Polarity p) {
    switch (p) {
        case Polarity::Buff:
            return "Buff";
        case Polarity::Debuff:
            return "Debuff";
        default:
            return "Neutral";
    }
}

inline const char* ModOpName(uint8_t op) {
    switch (op) {
        case 0:
            return "AddBase";
        case 1:
            return "MulAdd";
        case 2:
            return "DivAdd";
        case 3:
            return "Override";
        case 4:
            return "MulCompound";
        case 5:
            return "AddFinal";
        default:
            return "?";
    }
}

// Scales a modifier's delta magnitude based on Buff/Debuff polarity, domain scale, and op type.
// For multiplicative reductions (0 < val < 1), uses pow(val, scale) clamped >= 0.05 to avoid negative values.
inline float ClassifyAndScale(uint8_t op, float origVal, bool isInverse, Domain domain, const Settings& s,
                              Polarity& outPolarity) {
    outPolarity = Polarity::Neutral;
    if (!std::isfinite(origVal)) return origVal;

    auto effectiveScale = [&](bool isBuff) {
        const float globalScale = std::clamp(isBuff ? s.buffScale : s.debuffScale, 0.0f, 10.0f);
        const float domScale = std::clamp(s.ScaleFor(domain), 0.0f, 10.0f);
        return std::clamp(globalScale * domScale, 0.0f, 10.0f);
    };

    if (op == 0 || op == 5) {  // AddBase / AddFinal
        if (std::fabs(origVal) < 1e-6f) return origVal;
        const bool isBuff = isInverse ? (origVal < 0.0f) : (origVal > 0.0f);
        outPolarity = isBuff ? Polarity::Buff : Polarity::Debuff;
        return origVal * effectiveScale(isBuff);
    }

    if (op == 1 || op == 4) {  // MultiplyAdditive / MultiplyCompound
        if (std::fabs(origVal - 1.0f) < 1e-6f || origVal <= 0.0f) return origVal;
        const bool isBuff = isInverse ? (origVal < 1.0f) : (origVal > 1.0f);
        outPolarity = isBuff ? Polarity::Buff : Polarity::Debuff;
        const float scale = effectiveScale(isBuff);
        if (origVal > 1.0f) return std::clamp(1.0f + (origVal - 1.0f) * scale, 1.0f, 100.0f);
        return std::clamp(std::pow(origVal, scale), 0.05f, 1.0f);
    }

    if (op == 2) {  // DivideAdditive
        if (std::fabs(origVal - 1.0f) < 1e-6f || origVal <= 0.0f) return origVal;
        const bool isBuff = isInverse ? (origVal > 1.0f) : (origVal < 1.0f);
        outPolarity = isBuff ? Polarity::Buff : Polarity::Debuff;
        const float scale = effectiveScale(isBuff);
        if (origVal > 1.0f) return std::clamp(1.0f + (origVal - 1.0f) * scale, 1.0f, 100.0f);
        return std::clamp(std::pow(origVal, scale), 0.05f, 1.0f);
    }

    return origVal;  // Override or unknown
}

struct TrackedMod {
    int index = 0;
    uint8_t op = 0;
    float origVal = 0.0f;
    float currentVal = 0.0f;
    bool isInverse = false;
    Domain domain = Domain::Other;
    Polarity polarity = Polarity::Neutral;
    std::string ownerName;
    std::string attrName;
};

struct TrackedCdo {
    void* cdo = nullptr;
    int objIndex = -1;
    std::string cdoName;
    uint8_t durationPolicy = 0;
    std::vector<TrackedMod> mods;
    std::vector<std::string> skippedNotes;

    static float ReadFloat(const char* mem, int offset) {
        float v = 0.0f;
        std::memcpy(&v, mem + offset, sizeof(v));
        return v;
    }

    static uint8_t ReadByte(const char* mem, int offset) {
        uint8_t v = 0;
        std::memcpy(&v, mem + offset, sizeof(v));
        return v;
    }

    static void WriteFloat(char* mem, int offset, float v) { std::memcpy(mem + offset, &v, sizeof(v)); }

    template <class ReadMetaFn>
    void Snapshot(char* cdoMem, int objectIdx, std::string name, ReadMetaFn&& readMeta) {
        cdo = cdoMem;
        objIndex = objectIdx;
        cdoName = std::move(name);
        mods.clear();
        skippedNotes.clear();
        if (!cdoMem) return;

        durationPolicy = ReadByte(cdoMem, kGeDurationPolicy);
        RawByteArray arr{};
        std::memcpy(&arr, cdoMem + kGeModifiers, sizeof(arr));
        if (!arr.data || arr.num < 0 || arr.num > 256) return;
        if (arr.num == 0) {
            skippedNotes.push_back("no modifiers (mods=0)");
            return;
        }

        for (int i = 0; i < arr.num; ++i) {
            const char* m = arr.data + size_t(i) * kModInfoSize;
            const uint8_t calcType = ReadByte(m, kModCalcType);
            const uint8_t op = ReadByte(m, kModOp);
            void* curveTable = nullptr;
            std::memcpy(&curveTable, m + kModScalableCurve, sizeof(curveTable));

            std::string ownerName;
            std::string attrName;
            readMeta(m, ownerName, attrName);

            if (calcType != 0) {
                skippedNotes.push_back("mod[" + std::to_string(i) + "] " + ownerName + "." + attrName +
                                       " skipped (calcType=" + std::to_string(calcType) + ")");
                continue;
            }
            if (curveTable != nullptr) {
                skippedNotes.push_back("mod[" + std::to_string(i) + "] " + ownerName + "." + attrName +
                                       " skipped (CurveTable)");
                continue;
            }
            if (op == 3) {
                skippedNotes.push_back("mod[" + std::to_string(i) + "] " + ownerName + "." + attrName +
                                       " skipped (Override)");
                continue;
            }

            TrackedMod tm;
            tm.index = i;
            tm.op = op;
            tm.origVal = ReadFloat(m, kModScalableValue);
            tm.currentVal = tm.origVal;
            tm.ownerName = std::move(ownerName);
            tm.attrName = std::move(attrName);
            tm.isInverse = IsInverseAttribute(tm.ownerName, tm.attrName);
            tm.domain = ClassifyDomain(tm.ownerName, tm.attrName);
            Polarity dummy = Polarity::Neutral;
            ClassifyAndScale(tm.op, tm.origVal, tm.isInverse, tm.domain, Settings{}, dummy);
            tm.polarity = dummy;
            mods.push_back(std::move(tm));
        }
    }

    // Applies scaled modifier magnitudes. Returns true if any float changed.
    bool Apply(char* cdoMem, const Settings& s) {
        if (!cdoMem || mods.empty()) return false;
        RawByteArray arr{};
        std::memcpy(&arr, cdoMem + kGeModifiers, sizeof(arr));
        if (!arr.data || arr.num <= 0 || arr.num > 256) return false;

        bool changed = false;
        for (auto& tm : mods) {
            if (tm.index < 0 || tm.index >= arr.num) continue;
            Polarity pol = Polarity::Neutral;
            const float target = ClassifyAndScale(tm.op, tm.origVal, tm.isInverse, tm.domain, s, pol);
            tm.polarity = pol;
            char* m = arr.data + size_t(tm.index) * kModInfoSize;
            const float live = ReadFloat(m, kModScalableValue);
            if (std::fabs(live - target) > 1e-5f) {
                WriteFloat(m, kModScalableValue, target);
                changed = true;
            }
            tm.currentVal = target;
        }
        return changed;
    }

    // Restores exact original modifier magnitudes. Returns true if any float changed.
    bool Restore(char* cdoMem) {
        if (!cdoMem || mods.empty()) return false;
        RawByteArray arr{};
        std::memcpy(&arr, cdoMem + kGeModifiers, sizeof(arr));
        if (!arr.data || arr.num <= 0 || arr.num > 256) return false;

        bool changed = false;
        for (auto& tm : mods) {
            if (tm.index < 0 || tm.index >= arr.num) continue;
            char* m = arr.data + size_t(tm.index) * kModInfoSize;
            const float live = ReadFloat(m, kModScalableValue);
            if (std::fabs(live - tm.origVal) > 1e-5f) {
                WriteFloat(m, kModScalableValue, tm.origVal);
                changed = true;
            }
            tm.currentVal = tm.origVal;
        }
        return changed;
    }
};

}  // namespace skill_multiplier
