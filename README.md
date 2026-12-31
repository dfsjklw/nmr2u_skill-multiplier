# [NMRiH2: Unchained] Skill Multiplier

A standalone native C++ mod for [NMRiH2: Unchained](https://github.com/dysphie/nmrih2_unchained) that discovers both **stock and hidden skills** via `UKPassiveSkillData -> Default__GE_*_C` and scales their `UGameplayEffect::Modifiers` with global **Buff / Debuff** sliders plus **12 independent domain sliders** (`0.0x` to `10.0x`, `Step=0.25`).

一个独立的 C++ 原生模组，通过 `UKPassiveSkillData -> Default__GE_*_C` 自动接管**原版与隐藏技能**的 `UGameplayEffect::Modifiers`，提供**全局增益/减益总滑块**与 **12 个独立分类滑块**（`0.0 ~ 10.0` 倍，统一步进 `0.25`），**不占用** `api->responders`，可与原版 `Progression` 或 `hidden-skills` 同时启用。

---

## Configuration Mode (`config.ini` vs UI) / 配置来源切换

- **`UseConfigFile`（默认开启 / Default ON）**：
  - **ON（推荐托管服务器使用）**：自动读取 mod 目录下的 `config.ini`（首次启动若不存在会自动生成默认模板）。编辑 `config.ini` 后会在运行中约 5 秒内自动热重载，也可在切图或聊天输入 `!skills` 时立即重载。
  - **OFF**：改用游戏内 **MODS > Skill Multiplier** 页面上的滑块与开关。

## Sliders / 滑块列表

- **Global / 全局总控**
  - `BuffMultiplier`（全局增益倍率）：`0` = 关闭所有增益，`10` = 10 倍加成幅度
  - `DebuffMultiplier`（全局减益倍率）：`0` = 免疫所有负面惩罚，`10` = 10 倍惩罚幅度
- **12 Independent Domains / 12 个独立分类**（最终倍率 = `clamp(全局倍率 × 分类倍率, 0, 10)`）

| Setting Key | English | 中文 | Covers |
| :--- | :--- | :--- | :--- |
| `DamageScale` | Body & Melee Damage | 普通/身体伤害倍率 | `Damage`, `Heavy/StrongAttackDamage`, `Cleave`, `Limb`, `Throw` |
| `HeadshotScale` | Headshot Damage | 爆头伤害倍率 | `HeadshotDamage`, `Heavy/StrongAttackHeadshotDamage`, firearm headshot |
| `StabilityScale` | Stability & Stagger | 韧性/击倒伤害倍率 | `StabilityDamage`, `StabilityDamageModifier`, `Strong/HeavyAttackStabilityDamage` |
| `ShoveScale` | Shove & Doorbreak | 推击与破门倍率 | `Shove*`, `HeavyShove*`, `WorldShove*`, `MaxShoveTargets` |
| `FirearmScale` | Firearm & Reload | 枪械火力/装填/穿透倍率 | `ReloadSpeed`, `RateOfFire`, `Cooldown`, `AmmoCapacity`, `BulletsPerShot`, `Range`, `Penetration` |
| `RecoilSpreadScale` | Recoil & Spread | 后坐力与散布倍率 | `Recoil*`, `CrouchRecoil*`, `Spread*`, `InitialADSSpread` |
| `ActionSpeedScale` | Action & Interaction Speed | 攻速/切枪/交互倍率 | `PlayRate`, `SwapWeaponSpeed`, `InteractionSpeed`, `SelfRevive` |
| `HealthDefenseScale` | Health & Defense | 生命/减伤/倒地倍率 | `MaxHealth`, `Shield`, `Mitigation`, `IncomingDamage`, `ZombieSwipe*`, `Downed`, `FriendlyFire` |
| `StaminaScale` | Stamina & Cost | 耐力与耗耐倍率 | `MaxStamina`, `RegenDelay`, `RegenRate`, `DrainRate`, `StaminaCost`, `StaminaRefunded` |
| `MedicalInfectionScale` | Medical & Infection | 医疗/药丸/感染倍率 | `Heal*`, `Pill*`, `Infection*`, `BleedingDamage` |
| `MovementStealthScale` | Movement & Stealth | 移速与潜行噪音倍率 | `MovementSpeed*`, `SprintingSpeed`, `NoiseStimuli`, `GunshotStim` |
| `InventoryUtilityScale` | Inventory & Utility | 背包/负重/堆叠/手电倍率 | `Backpack`, `QuickSlot`, `MaxWeight`, `StackSize`, `WeightMultiplier`, `Battery`, `Durability` |

- **Diagnostics / 诊断日志**
  - `LogReport`（日志报告，默认关闭）：写入缩放前后数值、所属分类、跳过原因及活动 GE 重应用记录到 `game\Unchained\unchained.log`。
  - Chat command `!skills` dumps the live report anytime to screen and log.

---

## Scaling Rules / 缩放规则

- Additive (`AddBase` / `AddFinal`): `val × scale`
- Multiplicative increase (`> 1.0`): `1 + (val - 1) × scale`
- Multiplicative reduction (`0 < val < 1`): `pow(val, scale)` clamped `≥ 0.05` (never turns negative)
- `Override` and `CurveTable` modifiers are skipped safely and reported in `!skills`.

---

## Building / 从源码构建

Requires Visual Studio C++ (MSVC, C++20) and `nmrih2_unchained` cloned next to this folder:

- `build.bat` — compiles `mod.dll`
- `build.bat test` — compiles and runs `tests\test_skill_multiplier.cpp`
- `build.bat zip` — packs `skill-multiplier.zip` from `HEAD` + `mod.dll`

---

## License

PolyForm Noncommercial License 1.0.0 — see [LICENSE](LICENSE).
