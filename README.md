# [NMRiH2: Unchained] Skill Multiplier

A standalone native C++ mod for [NMRiH2: Unchained](https://github.com/dysphie/nmrih2_unchained) that discovers both **stock and hidden skills** via `UKPassiveSkillData -> Default__GE_*_C` and scales their `UGameplayEffect::Modifiers` with two independent sliders (**Buff Multiplier** and **Debuff Multiplier**, `0.0x` to `10.0x`).

一个独立的 C++ 原生模组，通过 `UKPassiveSkillData -> Default__GE_*_C` 自动接管**原版与隐藏技能**的 `UGameplayEffect::Modifiers`，提供独立的**增益倍率**与**减益倍率**滑块（`0.0 ~ 10.0` 倍），**不占用** `api->responders`，可与原版 `Progression` 或 `hidden-skills` 同时启用。

---

## Features / 功能特性

- **Independent Buff / Debuff sliders (`0x` – `10x`)**
  - `BuffMultiplier = 0`: disable all positive skill bonuses
  - `BuffMultiplier = 10`: 10× bonus delta
  - `DebuffMultiplier = 0`: become immune to negative skill penalties (e.g. Teddy Bear's `Damage × 0.85` becomes `1.00`)
  - `DebuffMultiplier = 10`: 10× penalty delta
- **Safe delta scaling**
  - Additive (`AddBase` / `AddFinal`): `val × scale`
  - Multiplicative increase (`> 1.0`): `1 + (val - 1) × scale`
  - Multiplicative reduction (`0 < val < 1`): `pow(val, scale)` clamped `≥ 0.05` (prevents negative multipliers)
  - `Override` modifiers are left untouched
- **Automatic inverse-attribute detection**
  - Recognizes lower-is-better attributes (`Delay`, `Cooldown`, `Drain`, `StaminaCost`, `WeightMultiplier`, `IncomingDamage`, `Recoil*`, `Spread*`, `Falloff`, etc.) with explicit positive exceptions (`SpreadDecayRate`, `RecoilDecayPercent`, `StaminaRefundedUponDamageTaken`, `ReloadSpeed`, `Resistance`, `Mitigation`, `MaxWeight`, `Outgoing*`, etc.).
- **Live re-application**
  - Automatically re-applies infinite-duration player `ActiveGameplayEffects` on the host when modifiers change.
- **Diagnostics**
  - `LogReport` setting logs every scaled modifier and active GE re-application to `game\Unchained\unchained.log`.
  - Type `!skills` in chat anytime to dump a live report to screen and log.

---

## Limitations / 局限性

- Only constant `ScalableFloat` modifiers on skill `UGameplayEffect` CDOs are scaled. Curve-table modifiers or pure Blueprint/ability logic without numeric modifiers are not affected.

---

## Installing / 安装方法

1. Put `skill-multiplier.zip` through **MODS > ADD MOD** in Unchained.
2. Enable **Skill Multiplier** and approve the native C++ mod prompt.
3. Host-only (`Side=host`); works alongside either **Progression** or **Hidden Skills**.

---

## Building / 从源码构建

Requires Visual Studio C++ (MSVC, C++20) and `nmrih2_unchained` cloned next to this folder:

```text
workspace/
  nmrih2_unchained/
  nmr2u_skill-multiplier/
```

- `build.bat` — compiles `mod.dll`
- `build.bat test` — compiles and runs `tests\test_skill_multiplier.cpp`
- `build.bat zip` — packs `skill-multiplier.zip` from `HEAD` + `mod.dll`

---

## License

PolyForm Noncommercial License 1.0.0 — see [LICENSE](LICENSE).
