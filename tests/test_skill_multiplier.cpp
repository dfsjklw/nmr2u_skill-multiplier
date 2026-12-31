#include "../src/scaler.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

static int g_failures = 0;

static bool Near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }

static void Expect(bool ok, const char* what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}

int main() {
    using namespace skill_multiplier;

    // 1. Inverse attribute classification
    Expect(IsInverseAttribute("KAttributeSet_Stamina", "RegenDelay"), "RegenDelay is inverse");
    Expect(!IsInverseAttribute("KAttributeSet_Stamina", "StaminaRefundedUponDamageTaken"),
           "StaminaRefundedUponDamageTaken is positive");
    Expect(IsInverseAttribute("KAttributeSet_Item", "SpreadDecayDelay"), "SpreadDecayDelay is inverse");
    Expect(!IsInverseAttribute("KAttributeSet_Item", "SpreadDecayRate"), "SpreadDecayRate is positive exception");
    Expect(!IsInverseAttribute("KAttributeSet_Item", "RecoilDecayPercent"), "RecoilDecayPercent is positive exception");
    Expect(IsInverseAttribute("KAttributeSet_Item", "RecoilPitch"), "RecoilPitch is inverse");
    Expect(IsInverseAttribute("KAttributeSet_Health", "IncomingDamageModifier"), "IncomingDamageModifier is inverse");
    Expect(!IsInverseAttribute("KAttributeSet_Character", "InfectionResistance"), "InfectionResistance is positive");
    Expect(IsInverseAttribute("KAttributeSet_Inventory", "AmmoHandgun9mmWeightMultiplier"),
           "WeightMultiplier is inverse");
    Expect(!IsInverseAttribute("KAttributeSet_Inventory", "MaxWeightAttribute"), "MaxWeightAttribute is positive");
    Expect(!IsInverseAttribute("KAttributeSet_Item", "Damage"), "Damage is positive");
    Expect(!IsInverseAttribute("KAttributeSet_Item", "HeavyAttackDamage"), "HeavyAttackDamage is positive");

    // 2. ClassifyDomain across all 12 domains + priority edge cases
    Expect(ClassifyDomain("KAttributeSet_Item", "Damage") == Domain::Damage, "Damage -> Damage");
    Expect(ClassifyDomain("KAttributeSet_Item", "HeavyAttackHeadshotDamage") == Domain::Headshot,
           "HeavyAttackHeadshotDamage -> Headshot");
    Expect(ClassifyDomain("KAttributeSet_Item", "HeavyAttackStabilityDamage") == Domain::Stability,
           "HeavyAttackStabilityDamage -> Stability");
    Expect(ClassifyDomain("KAttributeSet_Item", "ShoveStabilityDamage") == Domain::Shove,
           "ShoveStabilityDamage -> Shove");
    Expect(ClassifyDomain("KAttributeSet_Item", "ShoveStaminaCost") == Domain::Stamina,
           "ShoveStaminaCost -> Stamina (takes priority over Shove)");
    Expect(ClassifyDomain("KAttributeSet_Item", "ReloadSpeed") == Domain::Firearm, "ReloadSpeed -> Firearm");
    Expect(ClassifyDomain("KAttributeSet_Item", "FalloffMultiplier") == Domain::Firearm, "FalloffMultiplier -> Firearm");
    Expect(ClassifyDomain("KAttributeSet_Item", "DamageFalloff") == Domain::Firearm, "DamageFalloff -> Firearm");
    Expect(ClassifyDomain("KAttributeSet_Item", "OverheadCheck") == Domain::Other,
           "OverheadCheck does not falsely match Headshot");
    Expect(ClassifyDomain("KAttributeSet_Character", "RecoilStrength") == Domain::RecoilSpread,
           "RecoilStrength -> RecoilSpread");
    Expect(ClassifyDomain("KAttributeSet_Item", "AttackAndComboPlayRate") == Domain::ActionSpeed,
           "AttackAndComboPlayRate -> ActionSpeed");
    Expect(ClassifyDomain("KAttributeSet_Resistance", "ZombieSwipeDamageResistance") == Domain::HealthDefense,
           "ZombieSwipeDamageResistance -> HealthDefense");
    Expect(ClassifyDomain("KAttributeSet_Item", "HealModifier") == Domain::MedicalInfection,
           "Item.HealModifier -> MedicalInfection");
    Expect(ClassifyDomain("KAttributeSet_Character", "GunshotStimMultiplier") == Domain::MovementStealth,
           "GunshotStimMultiplier -> MovementStealth");
    Expect(ClassifyDomain("KAttributeSet_Item", "Durability") == Domain::InventoryUtility,
           "Item.Durability -> InventoryUtility");
    Expect(ClassifyDomain("KAttributeSet_Unknown", "MysteryAttr") == Domain::Other, "Unknown -> Other");

    // 3. ClassifyAndScale across ops, slider values, and domain multipliers
    Settings s2_0;
    s2_0.buffScale = 2.0f;
    s2_0.debuffScale = 0.0f;
    Settings s10_10;
    s10_10.buffScale = 10.0f;
    s10_10.debuffScale = 10.0f;
    Settings s0_1;
    s0_1.buffScale = 0.0f;
    s0_1.debuffScale = 1.0f;
    Settings s05_05;
    s05_05.buffScale = 0.5f;
    s05_05.debuffScale = 0.5f;
    Polarity pol = Polarity::Neutral;

    // Positive Mul > 1 (e.g. TeddyBear StabilityDamage 1.30)
    Expect(Near(ClassifyAndScale(1, 1.30f, false, Domain::Stability, s2_0, pol), 1.60f) && pol == Polarity::Buff,
           "Mul 1.30 buff x2 -> 1.60");
    Expect(Near(ClassifyAndScale(1, 1.30f, false, Domain::Stability, s10_10, pol), 4.00f) && pol == Polarity::Buff,
           "Mul 1.30 buff x10 -> 4.00");
    Expect(Near(ClassifyAndScale(1, 1.30f, false, Domain::Stability, s0_1, pol), 1.00f) && pol == Polarity::Buff,
           "Mul 1.30 buff x0 -> 1.00");
    Expect(Near(ClassifyAndScale(1, 1.30f, false, Domain::Stability, s05_05, pol), 1.15f) && pol == Polarity::Buff,
           "Mul 1.30 buff x0.5 -> 1.15");

    // Domain multiplier combined with global multiplier (clamped to 10.0)
    Settings domMix;
    domMix.buffScale = 2.0f;
    domMix.debuffScale = 0.0f;
    domMix.domainScale[static_cast<int>(Domain::Stability)] = 3.0f;  // 2 * 3 = 6
    domMix.domainScale[static_cast<int>(Domain::Damage)] = 8.0f;     // 2 * 8 -> clamped 10
    Expect(Near(ClassifyAndScale(1, 1.30f, false, Domain::Stability, domMix, pol), 2.80f),
           "Global 2x * Stability 3x = 6x -> 1.30 becomes 2.80");
    Expect(Near(ClassifyAndScale(1, 1.30f, false, Domain::Damage, domMix, pol), 4.00f),
           "Global 2x * Damage 8x clamps to 10x -> 1.30 becomes 4.00");

    // Positive Mul < 1 (e.g. TeddyBear Damage 0.85 debuff)
    Expect(Near(ClassifyAndScale(1, 0.85f, false, Domain::Damage, s2_0, pol), 1.00f) && pol == Polarity::Debuff,
           "Mul 0.85 debuff x0 -> 1.00 (immune)");
    Expect(Near(ClassifyAndScale(1, 0.85f, false, Domain::Damage, s10_10, pol), std::pow(0.85f, 10.0f)) &&
               pol == Polarity::Debuff,
           "Mul 0.85 debuff x10 -> pow(0.85,10)");

    // Inverse Mul < 1 (e.g. Guts RegenDelay 0.50 buff)
    Expect(Near(ClassifyAndScale(1, 0.50f, true, Domain::Stamina, s2_0, pol), 0.25f) && pol == Polarity::Buff,
           "Inverse Mul 0.50 buff x2 -> 0.25");
    Expect(Near(ClassifyAndScale(1, 0.50f, true, Domain::Stamina, s10_10, pol), 0.05f) && pol == Polarity::Buff,
           "Inverse Mul 0.50 buff x10 clamps >= 0.05");

    // Inverse Mul > 1 (e.g. recoil multiplier 1.20 debuff)
    Expect(Near(ClassifyAndScale(1, 1.20f, true, Domain::RecoilSpread, s2_0, pol), 1.00f) && pol == Polarity::Debuff,
           "Inverse Mul 1.20 debuff x0 -> 1.00");
    Expect(Near(ClassifyAndScale(1, 1.20f, true, Domain::RecoilSpread, s10_10, pol), 3.00f) && pol == Polarity::Debuff,
           "Inverse Mul 1.20 debuff x10 -> 3.00");

    // AddBase (op=0) & Override (op=3) & DivideAdditive (op=2) & MulCompound (op=4)
    Expect(Near(ClassifyAndScale(0, 0.02f, false, Domain::Stamina, s10_10, pol), 0.20f) && pol == Polarity::Buff,
           "AddBase +0.02 buff x10 -> +0.20");
    Expect(Near(ClassifyAndScale(0, -10.0f, true, Domain::Stamina, s2_0, pol), -20.0f) && pol == Polarity::Buff,
           "Inverse AddBase -10 buff x2 -> -20");
    Expect(Near(ClassifyAndScale(2, 2.0f, true, Domain::Firearm, s10_10, pol), 11.0f) && pol == Polarity::Buff,
           "Inverse DivAdd 2.0 buff x10 -> 11.0");
    Expect(Near(ClassifyAndScale(4, 1.50f, false, Domain::Damage, s2_0, pol), 2.00f) && pol == Polarity::Buff,
           "MulCompound 1.50 buff x2 -> 2.00");
    Expect(Near(ClassifyAndScale(3, 99.0f, false, Domain::Damage, s10_10, pol), 99.0f) && pol == Polarity::Neutral,
           "Override left untouched");

    // 3. Mock UGameplayEffect CDO Snapshot -> Apply -> Restore
    std::vector<char> cdo(0x400, 0);
    std::vector<char> mods(2 * kModInfoSize, 0);

    // mod[0]: TeddyBear StabilityDamage * 1.30 (buff)
    mods[0 + kModOp] = 1;
    mods[0 + kModCalcType] = 0;
    float v0 = 1.30f;
    std::memcpy(mods.data() + kModScalableValue, &v0, sizeof(v0));

    // mod[1]: TeddyBear Damage * 0.85 (debuff)
    mods[kModInfoSize + kModOp] = 1;
    mods[kModInfoSize + kModCalcType] = 0;
    float v1 = 0.85f;
    std::memcpy(mods.data() + kModInfoSize + kModScalableValue, &v1, sizeof(v1));

    RawByteArray arr{mods.data(), 2, 2};
    cdo[kGeDurationPolicy] = 1;  // Infinite
    std::memcpy(cdo.data() + kGeModifiers, &arr, sizeof(arr));

    TrackedCdo tracked;
    int metaIdx = 0;
    tracked.Snapshot(cdo.data(), 42, "Default__GE_TeddyBear_Ultimate_C",
                     [&](const char*, std::string& owner, std::string& attr) {
                         owner = "KAttributeSet_Item";
                         attr = (metaIdx++ == 0) ? "StabilityDamage" : "Damage";
                     });
    Expect(tracked.mods.size() == 2, "Snapshot captures both ScalableFloat modifiers");

    const bool changed1 = tracked.Apply(cdo.data(), s2_0);
    Expect(changed1, "Apply(buff=2, debuff=0) reports change");
    Expect(Near(TrackedCdo::ReadFloat(mods.data(), kModScalableValue), 1.60f), "Mock StabilityDamage -> 1.60");
    Expect(Near(TrackedCdo::ReadFloat(mods.data(), kModInfoSize + kModScalableValue), 1.00f), "Mock Damage -> 1.00");

    const bool changed2 = tracked.Apply(cdo.data(), s10_10);
    Expect(changed2, "Apply(buff=10, debuff=10) reports change");
    Expect(Near(TrackedCdo::ReadFloat(mods.data(), kModScalableValue), 4.00f), "Mock StabilityDamage -> 4.00");
    Expect(Near(TrackedCdo::ReadFloat(mods.data(), kModInfoSize + kModScalableValue), std::pow(0.85f, 10.0f)),
           "Mock Damage -> pow(0.85, 10)");

    const bool restored = tracked.Restore(cdo.data());
    Expect(restored, "Restore reports change");
    Expect(Near(TrackedCdo::ReadFloat(mods.data(), kModScalableValue), 1.30f), "Restore returns StabilityDamage=1.30");
    Expect(Near(TrackedCdo::ReadFloat(mods.data(), kModInfoSize + kModScalableValue), 0.85f),
           "Restore returns Damage=0.85");

    // Re-snapshotting a surviving CDO after Restore (simulating UC_LEVEL travel) must not compound scaling
    TrackedCdo afterTravel;
    int travelIdx = 0;
    afterTravel.Snapshot(cdo.data(), 42, "Default__GE_TestTeddyBear_C",
                         [&](const char*, std::string& owner, std::string& attr) {
                             owner = "KAttributeSet_Item";
                             attr = (travelIdx++ == 0) ? "StabilityDamage" : "Damage";
                         });
    afterTravel.Apply(cdo.data(), s2_0);
    Expect(Near(TrackedCdo::ReadFloat(mods.data(), kModScalableValue), 1.60f),
           "Post-restore re-snapshot applies 2x without compounding (stays 1.60)");
    afterTravel.Restore(cdo.data());

    // Domain-specific mock TeddyBear test: Stability=10x, Damage=2x, Buff=1, Debuff=0
    Settings tb;
    tb.buffScale = 1.0f;
    tb.debuffScale = 0.0f;
    tb.domainScale[static_cast<int>(Domain::Stability)] = 10.0f;
    tb.domainScale[static_cast<int>(Domain::Damage)] = 2.0f;
    tracked.Apply(cdo.data(), tb);
    Expect(Near(TrackedCdo::ReadFloat(mods.data(), kModScalableValue), 4.00f),
           "Mock TeddyBear Stability x10 -> 4.00");
    Expect(Near(TrackedCdo::ReadFloat(mods.data(), kModInfoSize + kModScalableValue), 1.00f),
           "Mock TeddyBear Damage debuff stays immune at 1.00");

    // 4. Skipped modifiers (Override and CurveTable) are recorded in skippedNotes
    std::vector<char> cdoSkip(0x400, 0);
    std::vector<char> modsSkip(3 * kModInfoSize, 0);
    // mod[0]: valid Mul 1.30
    modsSkip[kModOp] = 1;
    modsSkip[kModCalcType] = 0;
    float sv0 = 1.30f;
    std::memcpy(modsSkip.data() + kModScalableValue, &sv0, sizeof(sv0));
    // mod[1]: Override 5.0
    modsSkip[kModInfoSize + kModOp] = 3;
    modsSkip[kModInfoSize + kModCalcType] = 0;
    float sv1 = 5.0f;
    std::memcpy(modsSkip.data() + kModInfoSize + kModScalableValue, &sv1, sizeof(sv1));
    // mod[2]: CurveTable != null
    modsSkip[2 * kModInfoSize + kModOp] = 1;
    modsSkip[2 * kModInfoSize + kModCalcType] = 0;
    void* fakeCurve = reinterpret_cast<void*>(0x12345678);
    std::memcpy(modsSkip.data() + 2 * kModInfoSize + kModScalableCurve, &fakeCurve, sizeof(fakeCurve));

    RawByteArray arrSkip{modsSkip.data(), 3, 3};
    cdoSkip[kGeDurationPolicy] = 1;
    std::memcpy(cdoSkip.data() + kGeModifiers, &arrSkip, sizeof(arrSkip));
    TrackedCdo trackedSkip;
    int sIdx = 0;
    trackedSkip.Snapshot(cdoSkip.data(), 43, "Default__GE_TestSkip_C",
                         [&](const char*, std::string& owner, std::string& attr) {
                             owner = "KAttributeSet_Item";
                             attr = (sIdx == 0) ? "Damage" : (sIdx == 1) ? "MaxAmmo" : "Range";
                             ++sIdx;
                         });
    Expect(trackedSkip.mods.size() == 1, "Snapshot captures only the 1 scalable modifier");
    Expect(trackedSkip.skippedNotes.size() == 2, "Snapshot records 2 skippedNotes (Override + CurveTable)");

    // 5. INI config parse + format round-trip
    Settings iniSrc;
    iniSrc.buffScale = 2.5f;
    iniSrc.debuffScale = 0.5f;
    iniSrc.domainScale[static_cast<int>(Domain::Damage)] = 3.25f;
    iniSrc.domainScale[static_cast<int>(Domain::Stamina)] = 0.0f;
    iniSrc.logReport = true;
    const std::string iniText = FormatConfigIni(iniSrc);
    Settings iniDst;
    const int parsedCount = ParseConfigIni(iniText, iniDst);
    Expect(parsedCount == 15, "FormatConfigIni -> ParseConfigIni reads all 15 settings");
    Expect(Near(iniDst.buffScale, 2.5f) && Near(iniDst.debuffScale, 0.5f) &&
               Near(iniDst.domainScale[static_cast<int>(Domain::Damage)], 3.25f) &&
               Near(iniDst.domainScale[static_cast<int>(Domain::Stamina)], 0.0f) && iniDst.logReport,
           "INI round-trip preserves values");

    Settings iniEdge;
    ParseConfigIni(
        "\xEF\xBB\xBF# comment\n[Settings]\nBuffMultiplier = 99 ; clamp\nDebuffMultiplier = -2 # clamp\n"
        "LogReport = yes ; inline comment\nDamageScale = 3.5xyz\nHeadshotScale = 2.25 ; inline\n",
        iniEdge);
    Expect(Near(iniEdge.buffScale, 10.0f), "INI clamps BuffMultiplier to 10 (with inline comment)");
    Expect(Near(iniEdge.debuffScale, 0.0f), "INI clamps DebuffMultiplier to 0 (with inline comment)");
    Expect(iniEdge.logReport, "INI parses 'yes' with inline comment as true");
    Expect(Near(iniEdge.domainScale[static_cast<int>(Domain::Damage)], 1.0f),
           "INI rejects float with trailing garbage (3.5xyz)");
    Expect(Near(iniEdge.domainScale[static_cast<int>(Domain::Headshot)], 2.25f),
           "INI parses HeadshotScale with inline comment");

    if (g_failures == 0)
        printf("test_skill_multiplier ok\n");
    else
        printf("test_skill_multiplier failed: %d\n", g_failures);
    return g_failures ? 1 : 0;
}
