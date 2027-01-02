#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "sdk/unchained.h"
#include "sdk/game.h"
#include "scaler.h"

extern char* Unchained_Image;

namespace skill_multiplier {

struct RawFString {
    wchar_t* data;
    int num, max;
};

struct RawFloatArray {
    float* data;
    int num, max;
};

struct RawActiveGeHandle {
    int32_t id;
    uint8_t passed;
    uint8_t pad[3];
};

static const UnchainedApi* g_api = nullptr;
static void* g_self = nullptr;
static bool g_on = false;
static Settings g_settings;
static int g_reapplyCount = 0;
static ULONGLONG g_nextTick = 0;
static ULONGLONG g_nextDiscover = 0;
static ULONGLONG g_nextCfgCheck = 0;
static std::filesystem::file_time_type g_cfgMtime{};
static uintmax_t g_cfgSize = 0;
static bool g_hasCfgStat = false;

static std::set<uint64_t> g_seenSkillAssets;
static std::map<uint64_t, std::string> g_skillCdoNames;  // CDO FName -> "Default__GE_*"
static std::map<void*, TrackedCdo> g_trackedCdos;
static std::set<std::pair<void*, int32_t>> g_reappliedHandles;  // convergence guard against non-converging GEs

static char* Base() {
    static char* b = reinterpret_cast<char*>(GetModuleHandleW(nullptr));
    return Unchained_Image ? Unchained_Image : b;
}

template <class F>
static F GameFn(uint32_t rva) {
    return reinterpret_cast<F>(Base() + rva);
}

template <class F>
static F VtFn(void* o, int offset) {
    return reinterpret_cast<F>(At<void**>(o, 0)[offset / 8]);
}

static uint64_t N(const char* text) {
    static std::map<std::string, uint64_t> known;
    auto [it, fresh] = known.try_emplace(text, 0);
    if (fresh) GameFn<void* (*)(uint64_t*, const char*, int)>(off::FNameCtor)(&it->second, text, 1);
    return it->second;
}

static uint64_t NameOf(void* o) { return At<uint64_t>(o, off::ObjectName); }

static uint64_t ClassOf(void* o) {
    void* c = At<void*>(o, off::ObjectClass);
    return c ? NameOf(c) : 0;
}

static bool IsA(void* o, uint64_t targetClassName) {
    if (!o) return false;
    int depth = 32;
    for (void* c = At<void*>(o, off::ObjectClass); c && depth--; c = At<void*>(c, off::StructSuper))
        if (NameOf(c) == targetClassName) return true;
    return false;
}

static void* Object(int i) {
    char** chunks = At<char**>(Base(), off::ObjectChunks);
    const int count = At<int>(Base(), off::ObjectCount);
    if (!chunks || i < 0 || i >= count) return nullptr;
    char* chunk = chunks[i >> 16];
    if (!chunk) return nullptr;
    char* item = chunk + 0x18ull * (i & 0xffff);
    return (At<int>(item, 8) & off::ObjectDead) ? nullptr : At<void*>(item, 0);
}

template <class F>
static void Each(F&& f) {
    const int num = At<int>(Base(), off::ObjectCount);
    char** chunks = At<char**>(Base(), off::ObjectChunks);
    if (!chunks) return;
    for (int i = 0; i < num; ++i) {
        char* c = chunks[i >> 16];
        if (!c) {
            i |= 0xffff;
            continue;
        }
        char* item = c + 0x18ull * (i & 0xffff);
        void* o = At<void*>(item, 0);
        if (o && !(At<int>(item, 8) & off::ObjectDead) && At<void*>(o, off::ObjectClass)) f(o, i);
    }
}

static std::string WideToUtf8(const wchar_t* w, int maxChars = 256) {
    if (!w || maxChars <= 0) return {};
    int len = 0;
    while (len < maxChars && w[len] != L'\0') ++len;
    if (len == 0) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, w, len, nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, len, out.data(), needed, nullptr, nullptr);
    return out;
}

static std::string NameText(uint64_t n) {
    if (!n) return {};
    static void* lib = nullptr;
    static void* fn = nullptr;
    if (!lib) {
        void* any = GameFn<void* (*)()>(off::MaterialClass)();
        void* cls = static_cast<char*>(At<void**>(any, off::ClassChain)[0]) - off::ClassChain;
        lib = GameFn<void* (*)(void*, void*, const wchar_t*, const wchar_t*, uint32_t, void*, bool, void*)>(
            off::StaticLoadObject)(cls, nullptr, L"/Script/Engine.Default__KismetStringLibrary", nullptr, 0, nullptr,
                                   true, nullptr);
        if (lib) fn = GameFn<void* (*)(void*, uint64_t)>(off::FindFunction)(lib, N("Conv_NameToString"));
    }
    if (!fn) return {};
    struct {
        uint64_t name;
        RawFString out;
    } p{n, {}};
    VtFn<void (*)(void*, void*, void*)>(lib, off::VtProcessEvent)(lib, fn, &p);
    std::string result;
    if (p.out.data && p.out.num > 1) result = WideToUtf8(p.out.data, p.out.num);
    if (p.out.data) GameFn<void (*)(void*)>(off::Free)(p.out.data);
    return result;
}

static bool GetConfigPath(std::filesystem::path& outPath) {
    if (!g_api || !g_api->folder) return false;
    const wchar_t* dir = g_api->folder(g_self);
    if (!dir || !dir[0]) return false;
    outPath = std::filesystem::path(dir) / L"config.ini";
    return true;
}

static void RecordConfigStat(const std::filesystem::path& cfgPath) {
    std::error_code ec1, ec2;
    const auto mt = std::filesystem::last_write_time(cfgPath, ec1);
    const auto sz = std::filesystem::file_size(cfgPath, ec2);
    g_hasCfgStat = (!ec1 && !ec2);
    if (g_hasCfgStat) {
        g_cfgMtime = mt;
        g_cfgSize = sz;
    }
}

static bool ReadSettings(bool keepPreviousOnError = false) {
    Settings s;
    const bool wantFile = g_api->setting(g_self, "UseConfigFile", 1) != 0;
    std::filesystem::path cfgPath;
    if (wantFile && GetConfigPath(cfgPath)) {
        std::error_code ec;
        const bool exists = std::filesystem::exists(cfgPath, ec);
        if (!ec && !exists) {
            std::ofstream out(cfgPath, std::ios::binary | std::ios::trunc);
            if (out) {
                const std::string text = FormatConfigIni(s);
                out.write(text.data(), static_cast<std::streamsize>(text.size()));
                out.flush();
                g_api->log(g_self, "skill-multiplier: created default config.ini");
                RecordConfigStat(cfgPath);
                s.useConfigFile = true;
                g_settings = s;
                return true;
            }
            if (keepPreviousOnError) {
                g_api->log(g_self, "skill-multiplier: failed to create config.ini during reload, keeping previous settings");
                return false;
            }
            g_api->log(g_self, "skill-multiplier: failed to create config.ini, falling back to UI settings");
        } else if (!ec && exists) {
            std::ifstream in(cfgPath, std::ios::binary);
            if (in) {
                std::ostringstream ss;
                ss << in.rdbuf();
                if (!in.bad()) {
                    ParseConfigIni(ss.str(), s);
                    RecordConfigStat(cfgPath);
                    s.useConfigFile = true;
                    g_settings = s;
                    return true;
                }
            }
            if (keepPreviousOnError) {
                g_api->log(g_self, "skill-multiplier: failed to open config.ini during reload, keeping previous settings");
                return false;
            }
            g_api->log(g_self, "skill-multiplier: failed to open config.ini, falling back to UI settings");
        } else {
            if (keepPreviousOnError) {
                g_api->log(g_self, "skill-multiplier: failed to stat config.ini during reload, keeping previous settings");
                return false;
            }
            g_api->log(g_self, "skill-multiplier: failed to stat config.ini, falling back to UI settings");
        }
    }
    if (keepPreviousOnError) return false;
    s.useConfigFile = false;
    g_hasCfgStat = false;
    s.buffScale = static_cast<float>(g_api->setting(g_self, "BuffMultiplier", 1.0));
    s.debuffScale = static_cast<float>(g_api->setting(g_self, "DebuffMultiplier", 1.0));
    for (int i = 0; i < kDomainCount; ++i)
        s.domainScale[i] = static_cast<float>(g_api->setting(g_self, kDomains[i].key, 1.0));
    s.logReport = g_api->setting(g_self, "LogReport", 0) != 0;
    g_settings = s;
    return true;
}

static bool CheckConfigFileModified() {
    if (!g_settings.useConfigFile) return false;
    std::filesystem::path cfgPath;
    if (!GetConfigPath(cfgPath)) return false;
    std::error_code ec1, ec2;
    const auto mt = std::filesystem::last_write_time(cfgPath, ec1);
    const auto sz = std::filesystem::file_size(cfgPath, ec2);
    if (ec1 || ec2) return false;
    if (!g_hasCfgStat || mt != g_cfgMtime || sz != g_cfgSize) {
        if (!ReadSettings(true)) return false;
        g_api->log(g_self, "skill-multiplier: reloaded modified config.ini");
        return true;
    }
    return false;
}

static void Log(const std::string& s) {
    if (g_api && g_self) g_api->log(g_self, s.c_str());
}

struct FoundCdo {
    void* obj;
    int objIndex;
    std::string name;
};

static bool ApplyCdos(const std::vector<FoundCdo>& found, bool restoreOnly) {
    bool anyChanged = false;
    auto readMeta = [](const char* m, std::string& ownerOut, std::string& attrOut) {
        const RawFString& rawName = At<RawFString>(const_cast<char*>(m), kModAttrName);
        if (rawName.data && rawName.num > 1 && rawName.num < 256) attrOut = WideToUtf8(rawName.data, rawName.num);
        if (attrOut.empty()) {
            if (void* prop = At<void*>(const_cast<char*>(m), kModAttrProp))
                attrOut = NameText(At<uint64_t>(prop, off::PropertyName));
        }
        if (void* owner = At<void*>(const_cast<char*>(m), kModAttrOwner)) ownerOut = NameText(NameOf(owner));
    };

    for (const auto& fc : found) {
        if (restoreOnly) {
            const auto it = g_trackedCdos.find(fc.obj);
            if (it == g_trackedCdos.end() || it->second.objIndex != fc.objIndex) continue;
            if (it->second.Restore(static_cast<char*>(fc.obj))) anyChanged = true;
            continue;
        }
        auto [it, fresh] = g_trackedCdos.try_emplace(fc.obj);
        const bool reused = !fresh && (it->second.objIndex != fc.objIndex);
        if (fresh || reused) it->second.Snapshot(static_cast<char*>(fc.obj), fc.objIndex, fc.name, readMeta);
        const bool ch = it->second.Apply(static_cast<char*>(fc.obj), g_settings);
        if (fresh || reused || ch) anyChanged = true;
    }
    return anyChanged;
}

static void RestoreTrackedCdos() {
    for (auto it = g_trackedCdos.begin(); it != g_trackedCdos.end();) {
        if (Object(it->second.objIndex) != it->first) {
            it = g_trackedCdos.erase(it);
            continue;
        }
        it->second.Restore(static_cast<char*>(it->first));
        ++it;
    }
}

static bool ReapplyOnAscs(const std::vector<void*>& playerAscs) {
    if (!g_api || g_api->joined()) return false;  // Host/server authoritative only
    if (g_trackedCdos.empty() || playerAscs.empty()) return false;

    struct ReapplyItem {
        void* asc;
        RawActiveGeHandle handle;
        void* geClass;
        float level;
        std::string cdoName;
    };
    std::vector<ReapplyItem> todo;

    for (void* asc : playerAscs) {
        const RawByteArray& active = At<RawByteArray>(asc, kAscActiveEffectsArray);
        if (!active.data || active.num <= 0 || active.num > 512) continue;

        for (int i = 0; i < active.num; ++i) {
            char* elem = active.data + size_t(i) * kActiveGeSize;
            void* def = At<void*>(elem, kActiveGeDef);
            const auto it = g_trackedCdos.find(def);
            if (it == g_trackedCdos.end()) continue;
            const TrackedCdo& tracked = it->second;
            if (tracked.durationPolicy != 1 || tracked.mods.empty()) continue;  // Infinite duration only

            const RawFloatArray& specMods = At<RawFloatArray>(elem, kActiveGeSpecMods);
            if (!specMods.data || specMods.num <= 0 || specMods.num > 256) continue;

            bool mismatch = false;
            for (const auto& tm : tracked.mods) {
                if (tm.index < specMods.num && std::fabs(specMods.data[tm.index] - tm.currentVal) > 1e-4f) {
                    mismatch = true;
                    break;
                }
            }
            if (!mismatch) continue;

            const RawActiveGeHandle handle = At<RawActiveGeHandle>(elem, kActiveGeHandle);
            if (handle.id <= 0) continue;
            if (g_reappliedHandles.count({asc, handle.id}) != 0) continue;
            void* geClass = At<void*>(def, off::ObjectClass);
            if (!geClass) continue;
            const float level = At<float>(elem, kActiveGeLevel);
            todo.push_back({asc, handle, geClass, level, tracked.cdoName});
        }
    }

    if (todo.empty()) return false;

    const uint64_t fnRemoveName = N("RemoveActiveGameplayEffect");
    const uint64_t fnApplyName = N("BP_ApplyGameplayEffectToSelf");
    bool didAny = false;

    for (const auto& item : todo) {
        void* fnRemove = GameFn<void* (*)(void*, uint64_t)>(off::FindFunction)(item.asc, fnRemoveName);
        void* fnApply = GameFn<void* (*)(void*, uint64_t)>(off::FindFunction)(item.asc, fnApplyName);
        if (!fnRemove || !fnApply) continue;

        struct {
            RawActiveGeHandle handle;
            int32_t stacks;
            uint8_t ret;
        } pRem{item.handle, 1, 0};
        VtFn<void (*)(void*, void*, void*)>(item.asc, off::VtProcessEvent)(item.asc, fnRemove, &pRem);
        if (!pRem.ret) {
            g_reappliedHandles.insert({item.asc, item.handle.id});
            continue;
        }

        struct {
            void* geClass;
            float level;
            uint32_t pad0;
            uint8_t ctx[0x18];
            RawActiveGeHandle ret;
        } pApp{item.geClass, item.level, 0, {}, {}};
        VtFn<void (*)(void*, void*, void*)>(item.asc, off::VtProcessEvent)(item.asc, fnApply, &pApp);
        if (pApp.ret.id > 0) g_reappliedHandles.insert({item.asc, pApp.ret.id});

        ++g_reapplyCount;
        didAny = true;
        if (g_settings.logReport) {
            char buf[256];
            std::snprintf(buf, sizeof(buf), "diag: reapplied %s (handle %d -> %d, level=%.2f)", item.cdoName.c_str(),
                          item.handle.id, pApp.ret.id, item.level);
            Log(buf);
        }
    }
    return didAny;
}

static void DumpReport(const char* reason, bool printToScreen) {
    if (!g_api || !g_self) return;
    char buf[512];
    std::snprintf(buf, sizeof(buf), "diag: === skill-multiplier report (%s) ===", reason ? reason : "manual");
    Log(buf);
    std::string activeDomains;
    for (int i = 0; i < kDomainCount; ++i) {
        if (std::fabs(g_settings.domainScale[i] - 1.0f) <= 1e-4f) continue;
        char d[64];
        std::snprintf(d, sizeof(d), activeDomains.empty() ? "%s=%.2fx" : ", %s=%.2fx", kDomains[i].shortName,
                      g_settings.domainScale[i]);
        activeDomains += d;
    }
    if (activeDomains.empty()) activeDomains = "all 1.00x";

    std::snprintf(buf, sizeof(buf),
                  "diag: config[%s]: Buff=%.2fx Debuff=%.2fx domains=[%s] Skills=%d TrackedCDOs=%d Reapplied=%d",
                  g_settings.useConfigFile ? "config.ini" : "ui",
                  g_settings.buffScale, g_settings.debuffScale, activeDomains.c_str(),
                  static_cast<int>(g_skillCdoNames.size()), static_cast<int>(g_trackedCdos.size()), g_reapplyCount);
    Log(buf);

    for (const auto& [ptr, tracked] : g_trackedCdos) {
        if (Object(tracked.objIndex) != ptr) continue;
        for (const auto& tm : tracked.mods) {
            std::snprintf(buf, sizeof(buf), "diag:   %s mod[%d] %s.%s [%s, %s%s] op=%s %.3f -> %.3f",
                          tracked.cdoName.c_str(), tm.index, tm.ownerName.c_str(), tm.attrName.c_str(),
                          PolarityName(tm.polarity), DomainName(tm.domain), tm.isInverse ? ",inv" : "",
                          ModOpName(tm.op), tm.origVal, tm.currentVal);
            Log(buf);
        }
        for (const auto& note : tracked.skippedNotes) {
            std::snprintf(buf, sizeof(buf), "diag:   %s %s", tracked.cdoName.c_str(), note.c_str());
            Log(buf);
        }
    }

    // Collect active player GameplayEffects before calling NameText.
    struct ActiveInfo {
        uint64_t defName;
        uint8_t dur;
        bool tracked;
        std::vector<float> evals;
    };
    std::vector<ActiveInfo> activeList;
    const uint64_t ascCls = N("AbilitySystemComponent");
    void* const playerVt = Base() + off::CharVt;
    Each([&](void* asc, int) {
        if (At<int>(asc, off::ObjectFlags) & 0x10) return;
        if (!IsA(asc, ascCls)) return;
        void* avatar = At<void*>(asc, kAscAvatarActor);
        if (!avatar || At<void*>(avatar, 0) != playerVt) return;
        const RawByteArray& active = At<RawByteArray>(asc, kAscActiveEffectsArray);
        if (!active.data || active.num <= 0 || active.num > 512) return;
        for (int i = 0; i < active.num; ++i) {
            char* elem = active.data + size_t(i) * kActiveGeSize;
            void* def = At<void*>(elem, kActiveGeDef);
            if (!def) continue;
            ActiveInfo info;
            info.defName = NameOf(def);
            info.dur = At<uint8_t>(def, kGeDurationPolicy);
            info.tracked = (g_trackedCdos.find(def) != g_trackedCdos.end());
            const RawFloatArray& specMods = At<RawFloatArray>(elem, kActiveGeSpecMods);
            if (specMods.data && specMods.num > 0 && specMods.num <= 32) {
                for (int m = 0; m < specMods.num; ++m) info.evals.push_back(specMods.data[m]);
            }
            activeList.push_back(std::move(info));
        }
    });

    if (!activeList.empty()) {
        std::snprintf(buf, sizeof(buf), "diag: active player GEs (%d):", static_cast<int>(activeList.size()));
        Log(buf);
        for (const auto& info : activeList) {
            std::string ev;
            for (size_t i = 0; i < info.evals.size(); ++i) {
                char num[32];
                std::snprintf(num, sizeof(num), i == 0 ? "%.3f" : ", %.3f", info.evals[i]);
                ev += num;
            }
            const std::string defStr = NameText(info.defName);
            std::snprintf(buf, sizeof(buf), "diag:   %s [%s] dur=%u eval=[%s]", defStr.c_str(),
                          info.tracked ? "TRACKED" : "UNTRACKED", static_cast<unsigned>(info.dur), ev.c_str());
            Log(buf);
        }
    }

    if (printToScreen) {
        wchar_t msg[256];
        const wchar_t* src = g_settings.useConfigFile ? L"config.ini" : L"ui";
        swprintf_s(msg, L"[skill-multiplier|%ls] Buff=%.2fx Debuff=%.2fx Skills=%d CDOs=%d Reapplied=%d (see unchained.log)",
                   src, g_settings.buffScale, g_settings.debuffScale, static_cast<int>(g_skillCdoNames.size()),
                   static_cast<int>(g_trackedCdos.size()), g_reapplyCount);
        g_api->print(g_self, msg);
    }
}

static bool SyncAll(const char* reason, bool restoreOnly = false, bool forceDiscover = false) {
    // Prune dead CDOs first
    for (auto it = g_trackedCdos.begin(); it != g_trackedCdos.end();) {
        if (Object(it->second.objIndex) != it->first)
            it = g_trackedCdos.erase(it);
        else
            ++it;
    }

    const ULONGLONG now = GetTickCount64();
    const bool doDiscover = !restoreOnly && (forceDiscover || g_skillCdoNames.empty() || now >= g_nextDiscover);
    if (doDiscover) g_nextDiscover = now + 5000;
    // Also collect player ASCs on restoreOnly (UC_DISABLE) so active infinite skill GEs revert to vanilla live.
    const bool collectAscs = g_api && !g_api->joined();

    const uint64_t skillDataCls = N("KPassiveSkillData");
    const uint64_t ascCls = N("AbilitySystemComponent");
    void* const playerVt = Base() + off::CharVt;

    std::vector<uint64_t> newAssetNames;
    std::vector<FoundCdo> foundCdos;
    std::vector<void*> playerAscs;

    // Single GUObjectArray pass: collect raw skill FNames, matching CDOs, and live player ASCs.
    Each([&](void* o, int idx) {
        const int flags = At<int>(o, off::ObjectFlags);
        if (flags & 0x10) {
            if (!g_skillCdoNames.empty()) {
                const auto it = g_skillCdoNames.find(NameOf(o));
                if (it != g_skillCdoNames.end()) foundCdos.push_back({o, idx, it->second});
            }
            return;
        }
        if (doDiscover && ClassOf(o) == skillDataCls) {
            const RawByteArray& effects = At<RawByteArray>(o, kSkillAppliedEffects);
            if (effects.data && effects.num > 0 && effects.num <= 64) {
                for (int i = 0; i < effects.num; ++i) {
                    const uint64_t assetName =
                        At<uint64_t>(effects.data + size_t(i) * kSoftClassPtrSize, kSoftClassAssetName);
                    if (assetName && g_seenSkillAssets.insert(assetName).second) newAssetNames.push_back(assetName);
                }
            }
        }
        if (collectAscs && IsA(o, ascCls)) {
            void* avatar = At<void*>(o, kAscAvatarActor);
            if (avatar && At<void*>(avatar, 0) == playerVt) playerAscs.push_back(o);
        }
    });

    bool addedNewNames = false;
    for (uint64_t assetName : newAssetNames) {
        std::string name = NameText(assetName);
        if (name.empty()) continue;
        if (name.size() < 2 || name.compare(name.size() - 2, 2, "_C") != 0) name += "_C";
        const std::string cdoName = "Default__" + name;
        const uint64_t cdoHash = N(cdoName.c_str());
        if (cdoHash && g_skillCdoNames.try_emplace(cdoHash, cdoName).second) addedNewNames = true;
    }

    // If new skill CDO names were just discovered, collect their loaded CDOs immediately.
    if (addedNewNames && !g_skillCdoNames.empty()) {
        foundCdos.clear();
        Each([&](void* o, int idx) {
            if (!(At<int>(o, off::ObjectFlags) & 0x10)) return;
            const auto it = g_skillCdoNames.find(NameOf(o));
            if (it != g_skillCdoNames.end()) foundCdos.push_back({o, idx, it->second});
        });
    }

    const bool cdoChanged = ApplyCdos(foundCdos, restoreOnly);
    if (cdoChanged || restoreOnly) g_reappliedHandles.clear();
    const bool reapplied = collectAscs ? ReapplyOnAscs(playerAscs) : false;
    if (g_settings.logReport && (cdoChanged || reapplied)) {
        DumpReport(reason, false);
        return true;
    }
    return false;
}

static bool HasWorld() { return !(g_api && g_api->world) || (g_api->world() != nullptr); }

static bool Load(const UnchainedApi* api, void* self) {
    g_api = api;
    g_self = self;
    ReadSettings();
    api->log(self, "skill-multiplier: ready");
    return true;
}

static bool Event(int event, intptr_t arg) {
    switch (event) {
        case UC_ENABLE:
            g_on = true;
            ReadSettings();
            if (g_api->joined())
                RestoreTrackedCdos();
            else if (HasWorld() || !g_trackedCdos.empty())
                SyncAll("enable", false, true);
            break;
        case UC_DISABLE:
            g_on = false;
            g_reappliedHandles.clear();
            if (!g_trackedCdos.empty()) SyncAll("disable", true, false);
            break;
        case UC_SETTINGS:
            ReadSettings();
            if (g_on) {
                if (g_api->joined()) {
                    RestoreTrackedCdos();
                } else if (HasWorld() || !g_trackedCdos.empty()) {
                    const bool dumped = SyncAll("settings", false, true);
                    if (g_settings.logReport && !dumped && !g_trackedCdos.empty())
                        DumpReport("settings-changed", false);
                }
            }
            break;
        case UC_LEVEL:
            // Always restore surviving CDOs before clearing snapshots so map transitions never compound scaling.
            if (!g_trackedCdos.empty()) RestoreTrackedCdos();
            g_trackedCdos.clear();
            g_reappliedHandles.clear();
            g_reapplyCount = 0;
            g_nextTick = 0;
            g_nextDiscover = 0;
            g_nextCfgCheck = 0;
            ReadSettings();
            break;
        case UC_TICK: {
            const ULONGLONG now = GetTickCount64();
            if (now < g_nextTick) break;
            g_nextTick = now + 1000;
            if (g_on) {
                if (g_api->joined()) {
                    if (!g_trackedCdos.empty()) RestoreTrackedCdos();
                } else {
                    bool cfgChanged = false;
                    if (now >= g_nextCfgCheck) {
                        g_nextCfgCheck = now + 5000;
                        cfgChanged = CheckConfigFileModified();
                    }
                    if (HasWorld() || (cfgChanged && !g_trackedCdos.empty())) {
                        const bool dumped = SyncAll(cfgChanged ? "config.ini-changed" : "tick", false, cfgChanged);
                        if (cfgChanged && g_settings.logReport && !dumped && !g_trackedCdos.empty())
                            DumpReport("config.ini-changed", false);
                    }
                }
            }
            break;
        }
        case UC_CHAT:
            if (g_on && arg && !_wcsicmp(reinterpret_cast<const wchar_t*>(arg), L"!skills")) {
                ReadSettings();
                if (!g_api->joined()) SyncAll("chat", false, true);
                DumpReport("chat:!skills", true);
                return true;
            }
            break;
        default:
            break;
    }
    return false;
}

}  // namespace skill_multiplier

#include "sdk/native.h"
UNCHAINED_NATIVE(skill_multiplier)
