#include <windows.h>
#include <string>
#include <vector>
#include <mutex>
#include <cstdint>
#include <intrin.h>
#include "MinHook.h"
#include "offsets.h"
#include "config.h"
#include "log.h"
#include "resolver.h"
#include "hookset.h"
#include "session.h"
#include "entitlement.h"
#include "sig.h"
#include "signatures.h"

// 4.40：只绕过「本机已被控时禁止再当主控」。
// isControlled() 本身仍返回真值，被控页收起/展开不受影响。

static uintptr_t g_gvBase = 0;

// HomePageContent 次对象上的 isControlled()：读一字节被控标志。
// 虚表槽 0xE0（4.49.0 为 0xF0），实现经 thunk 跳到这里。
using fn_is_ctrl436_t = bool(__fastcall*)(void*);
static fn_is_ctrl436_t o_isCtrlNarrow436 = nullptr;
static uintptr_t g_isCtrlConnectRet436 = 0;
static uintptr_t g_isCtrlGuardRet436 = 0;
static bool __fastcall h_isCtrlNarrow436(void* thiz) {
    const uintptr_t ret = (uintptr_t)_ReturnAddress();
    if (ret == g_isCtrlConnectRet436 || ret == g_isCtrlGuardRet436) return false;
    return o_isCtrlNarrow436(thiz);
}

// DeviceDesktopScene::render：同步渲染期间改成「允许且未被控」。
// +0x69=0 会画「该设备不允许被控」；+0x6a=1 会藏进入桌面按钮。
// 4.42.1 起底部工具栏（观看模式/文件传输）走 +0xD8 工具数组，不看 +0x8D。
// 数组每项：DWORD toolId，+4 按钮启用，+5 是否上底栏（4.42.1 步长 8 字节，4.49.0 步长 12 字节）。
// 只改 +4：改 +5 会改掉出栏集合，DesktopBottomWidget 的集合 diff 就整套重建按钮，
// 7 个 137px 的按钮加一个 52px 的「更多」塞不进 680px 宽的底栏，会挤成一排。
using fn_device_scene_render436_t = void(__fastcall*)(void*, unsigned char*);
static fn_device_scene_render436_t o_deviceSceneRender436 = nullptr;
static uintptr_t g_deviceDesktopAllowedOff436 = 0;
static uintptr_t g_deviceDesktopControlledOff436 = 0;
static uintptr_t g_deviceActionAllowedOff436 = 0;
static uintptr_t g_deviceActionControlledOff436 = 0;
static uintptr_t g_deviceActionEnabledOff436 = 0;
static uintptr_t g_deviceBottomToolsVecOff436 = 0;
static uintptr_t g_deviceBottomToolStride436 = 0;
static void __fastcall h_deviceSceneRender436(void* scene, unsigned char* data) {
    struct SavedFlag {
        unsigned char* ptr;
        unsigned char value;
    } saved[32]{};
    size_t savedCount = 0;
    __try {
        if (data && g_deviceDesktopAllowedOff436 && g_deviceDesktopControlledOff436) {
            const unsigned int platform = *(unsigned int*)(data + 0x60);
            if (platform == 1 || platform == 4 || platform == 8) {
                auto overridePtr = [&](unsigned char* ptr, unsigned char value) {
                    if (!ptr || savedCount >= sizeof(saved) / sizeof(saved[0])) return;
                    saved[savedCount++] = { ptr, *ptr };
                    *ptr = value;
                };
                auto overrideFlag = [&](uintptr_t off, unsigned char value) {
                    if (!off) return;
                    overridePtr(data + off, value);
                };
                overrideFlag(g_deviceDesktopAllowedOff436, 1);
                overrideFlag(g_deviceDesktopControlledOff436, 0);
                overrideFlag(g_deviceActionAllowedOff436, 1);
                overrideFlag(g_deviceActionControlledOff436, 0);
                overrideFlag(g_deviceActionEnabledOff436, 1);
                if (g_deviceBottomToolsVecOff436 && g_deviceBottomToolStride436 >= 8) {
                    unsigned char* begin = *(unsigned char**)(data + g_deviceBottomToolsVecOff436);
                    unsigned char* end = *(unsigned char**)(data + g_deviceBottomToolsVecOff436 + 8);
                    const size_t stride = g_deviceBottomToolStride436;
                    if (begin && end && end >= begin && (size_t)(end - begin) <= stride * 16) {
                        for (unsigned char* p = begin; p + stride <= end; p += stride) overridePtr(p + 4, 1);
                    }
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        savedCount = 0;
    }

    o_deviceSceneRender436(scene, data);

    __try {
        while (savedCount) {
            --savedCount;
            *saved[savedCount].ptr = saved[savedCount].value;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// DesktopButton 的启用状态（setEnabled 语义：a2=0 置 state 3=禁用）。
// 被控时数据层走这里把底栏那几个工具设成禁用，而 DesktopButton::event 里
// state==3 会直接跳过鼠标事件，表现就是点了没反应。钉成恒为启用。
using fn_button_state436_t = void(__fastcall*)(void*, char);
static fn_button_state436_t o_buttonState436 = nullptr;
static void __fastcall h_buttonState436(void* button, char enabled) {
    (void)enabled;
    if (o_buttonState436) o_buttonState436(button, 1);
}

// 工具启用判定 DeviceDetailPresenter::isToolEnabled(presenter, toolId, hasSession)。
// 被「已有会话」压掉：本机被控时 presenter+0x18 有入站会话，第三个参数为 1，
// 底栏四个工具（观看/文件传输/端口/终端，toolId 0-3）就全部判为不可用。
// onDeviceTool 每次点击都用它现算「已发布工具」列表，+4 为 0 直接 not_published 拒绝。
// 转发时把会话参数强制当 0（当作没有会话）：设备能力判定和云设备分支（toolId=4 的平台/能力检查）
// 都原样保留。
using fn_tool_enabled436_t = unsigned char(__fastcall*)(void*, unsigned int, unsigned char);
static fn_tool_enabled436_t o_toolEnabled436 = nullptr;
static unsigned char __fastcall h_toolEnabled436(void* presenter, unsigned int toolId, unsigned char hasSession) {
    (void)hasSession;
    return o_toolEnabled436 ? o_toolEnabled436(presenter, toolId, 0) : 0;
}

static std::mutex g_dbgMtx;
static std::vector<HookStat> g_hookStats;
static std::wstring g_gvVersion;
static bool g_verKnown = false;

struct InProcRecorder : hookset::IRecorder {
    void record(const char* name, void* addr, const char* how, bool ok) override {
        std::lock_guard<std::mutex> lk(g_dbgMtx);
        g_hookStats.push_back({ name, addr, how, ok });
    }
};

// 用特征码给表里的 RVA 上保险：表值能对上就不扫（快路径），对不上说明是新版重链接，
// 直接在 .text 里把函数入口扫出来，并就地改写这份临时版本表。
static bool pin_rva(const resolver::ModRange& r, uintptr_t base, const char* name, const char* pat,
                    uintptr_t preferAbs, uintptr_t* rva) {
    const uintptr_t tableEa = *rva ? base + *rva : 0;
    if (tableEa && tableEa >= r.text_beg && tableEa + 64 <= r.text_end && sig::match_at(tableEa, pat))
        return true;
    const uintptr_t ea = sig::locate(r, name, pat, preferAbs);
    if (!ea) {
        uu_log("%s: signature not found, skip", name);
        return false;
    }
    if (tableEa) uu_log("%s: RVA moved 0x%llX -> 0x%llX", name,
                       (unsigned long long)*rva, (unsigned long long)(ea - base));
    else         uu_log("%s: RVA 0x%llX (sig)", name, (unsigned long long)(ea - base));
    *rva = ea - base;
    return true;
}

// 会员/权益组（4.49+ 才有）逐项定位：缺一个只丢对应功能，不整体放弃。
static void resolve_ent(const resolver::ModRange& r, uintptr_t base, ver::EntSet& E) {
    if (E.memberTypeGetRva) {
        if (!pin_rva(r, base, "memberType", ver::sigpat::kMemberType, 0, &E.memberTypeGetRva)) E.memberTypeGetRva = 0;
    }
    if (E.memberStatusGetRva) {
        if (!pin_rva(r, base, "memberStatus", ver::sigpat::kMemberStatus, 0, &E.memberStatusGetRva)) E.memberStatusGetRva = 0;
    }
    // memberApply 与另一处 ICF 折叠出来的同码函数字节相同，取离 memberType 最近的那个
    if (E.memberInfoApplyRva) {
        const uintptr_t nearAbs = E.memberTypeGetRva ? base + E.memberTypeGetRva : 0;
        if (!pin_rva(r, base, "memberApply", ver::sigpat::kMemberApply, nearAbs, &E.memberInfoApplyRva)) E.memberInfoApplyRva = 0;
    }
    if (E.memberActiveGetRva && !pin_rva(r, base, "memberActive", ver::sigpat::kMemberActive, 0, &E.memberActiveGetRva)) E.memberActiveGetRva = 0;
    if (E.memberExpiredGetRva && !pin_rva(r, base, "memberExpired", ver::sigpat::kMemberExpired, 0, &E.memberExpiredGetRva)) E.memberExpiredGetRva = 0;
    if (E.qualityCheckRva && !pin_rva(r, base, "entQualityCheck", ver::sigpat::kQualityCheck, 0, &E.qualityCheckRva)) E.qualityCheckRva = 0;
    if (E.refreshRateCheckRva && !pin_rva(r, base, "entRefreshRateCheck", ver::sigpat::kFpsCheck, 0, &E.refreshRateCheckRva)) E.refreshRateCheckRva = 0;
    if (E.bitrateCheckRva && !pin_rva(r, base, "entBitrateCheck", ver::sigpat::kBitrateCheck, 0, &E.bitrateCheckRva)) E.bitrateCheckRva = 0;
    if (E.featureCheckRva && !pin_rva(r, base, "entFeatureCheck", ver::sigpat::kFeatureCheck, 0, &E.featureCheckRva)) E.featureCheckRva = 0;
    if (E.refreshRateLimitRva && !pin_rva(r, base, "entRefreshRateLimit", ver::sigpat::kFpsLimit, 0, &E.refreshRateLimitRva)) E.refreshRateLimitRva = 0;
    if (E.bitrateLimitRva && !pin_rva(r, base, "entBitrateLimit", ver::sigpat::kBitrateLimit, 0, &E.bitrateLimitRva)) E.bitrateLimitRva = 0;
}

void install_hooks(uintptr_t base) {
    if (MH_Initialize() != MH_OK) { uu_log("MH_Initialize failed"); return; }
    std::wstring vs = cfg::exe_version();
    const ver::VerSet& Vp = ver::pick(vs.c_str());
    g_verKnown = (!vs.empty() && vs == Vp.version);
    g_gvBase = base;
    g_gvVersion = vs.empty() ? L"?" : vs;
    uu_log("GameViewer version=%ls known=%d", vs.empty() ? L"?" : vs.c_str(), (int)g_verKnown);

    // 未知版本也继续：下面靠特征码现场定位，定位不全再放弃
    ver::VerSet V = Vp;
    const ver::EntSet* Ep = ver::pick_ent(vs.c_str());
    ver::EntSet E = Ep ? *Ep : ver::kEnt[0];
    if (!Ep) uu_log("entitlement: version not in table, will resolve by signature");

    resolver::ModRange r{};
    resolver::get_ranges((HMODULE)base, r);
    // 版本无关的布局守卫：这两个字符串是 4.4x~4.5x 一直在的锚点
    if (!resolver::find_string(r, "startRemoteAssist: device data is not init, return")
        || !resolver::find_string(r, "control_mode_switch")) {
        uu_log("GameViewer: layout guard mismatch, refusing hooks");
        return;
    }
    // 4.49+ / 未知版本走「表值校验 + 特征码兜底」；更老的版本（4.40/4.42.1）没有会员权益那套代码，
    // 继续信版本表（当年逐项手工核对过），但要先过 SizeOfImage 守卫。
    const bool useSig = (Ep != nullptr) || !g_verKnown;
    if (!useSig && r.img_end - r.img_beg != V.imageSize) {
        uu_log("GameViewer: SizeOfImage mismatch (0x%llX != 0x%llX), refusing",
               (unsigned long long)(r.img_end - r.img_beg), (unsigned long long)V.imageSize);
        return;
    }
    if (useSig && r.img_end - r.img_beg != V.imageSize) {
        uu_log("GameViewer: SizeOfImage 0x%llX != 0x%llX, resolving by signature",
               (unsigned long long)(r.img_end - r.img_beg), (unsigned long long)V.imageSize);
    }

    bool ok = true;
    // 特征码模式：表值对不上就在 .text 里重新定位；旧版本模式：表值即真，缺了就算失败。
    auto need = [&](const char* name, const char* pat, uintptr_t* rva) -> bool {
        if (useSig) return pin_rva(r, base, name, pat, 0, rva);
        if (!*rva) { uu_log("%s: missing for this build, skip", name); return false; }
        return true;
    };
    // 命令分发器：表里存的是 call [rax+0F0h] 之后的返回地址，等于函数入口 + 0x4D
    {
        uintptr_t dispRva = V.isCtrlConnectRetRva > 0x4D ? V.isCtrlConnectRetRva - 0x4D : 0;
        if (need("dispatcher", ver::sigpat::kDispatcher, &dispRva)) {
            V.isCtrlConnectRetRva = dispRva + 0x4D;
            V.isCtrlGuardRetRva = dispRva + 0x4D;
        } else ok = false;
    }
    ok &= need("isCtrlNarrow", ver::sigpat::kIsCtrlNarrow, &V.isCtrlNarrowRva);
    ok &= need("deviceSceneRender", ver::sigpat::kDeviceSceneRender, &V.deviceSceneRenderRva);
    if (V.deviceBottomButtonStateRva)
        ok &= need("deviceButtonState", ver::sigpat::kDeviceButtonState, &V.deviceBottomButtonStateRva);
    if (V.deviceToolEnabledCheckRva)
        ok &= need("deviceToolEnabled", ver::sigpat::kDeviceToolEnabled, &V.deviceToolEnabledCheckRva);
    if (!ok) {
        uu_log("GameViewer: core hooks unresolved, refusing to patch");
        return;
    }

    // 会员/权益组（4.49+ 才有）
    if (useSig) resolve_ent(r, base, E);

    InProcRecorder rec;
    g_isCtrlConnectRet436 = base + V.isCtrlConnectRetRva;
    g_isCtrlGuardRet436 = base + V.isCtrlGuardRetRva;
    hookset::install_at((void*)(base + V.isCtrlNarrowRva), "isControlledConnectOnly", "rva",
                        (void*)h_isCtrlNarrow436, (void**)&o_isCtrlNarrow436, rec);
    g_deviceDesktopAllowedOff436 = V.deviceDesktopAllowedOff;
    g_deviceDesktopControlledOff436 = V.deviceDesktopControlledOff;
    g_deviceActionAllowedOff436 = V.deviceActionAllowedOff;
    g_deviceActionControlledOff436 = V.deviceActionControlledOff;
    g_deviceActionEnabledOff436 = V.deviceActionEnabledOff;
    g_deviceBottomToolsVecOff436 = V.deviceBottomToolsVecOff;
    g_deviceBottomToolStride436 = V.deviceBottomToolStride;
    if (V.deviceBottomButtonStateRva)
        hookset::install_at((void*)(base + V.deviceBottomButtonStateRva), "deviceBottomButtonState", "rva",
                            (void*)h_buttonState436, (void**)&o_buttonState436, rec);
    if (V.deviceToolEnabledCheckRva)
        hookset::install_at((void*)(base + V.deviceToolEnabledCheckRva), "deviceToolEnabledCheck", "rva",
                            (void*)h_toolEnabled436, (void**)&o_toolEnabled436, rec);
    hookset::install_at((void*)(base + V.deviceSceneRenderRva), "deviceDesktopControlAllowed", "rva",
                        (void*)h_deviceSceneRender436, (void**)&o_deviceSceneRender436, rec);
    // 会员状态伪装 + 权益判定放行
    entitlement::install(base, E, rec);
    uu_log("install_hooks done");
}

DebugInfo debug_snapshot() {
    std::lock_guard<std::mutex> lk(g_dbgMtx);
    DebugInfo d;
    d.gvVersion = g_gvVersion;
    d.gvKnown = g_verKnown;
    for (const auto& h : g_hookStats)
        d.hooks.push_back({ L"ctl", h.name, h.how, h.addr ? (unsigned long long)((uintptr_t)h.addr - g_gvBase) : 0, h.ok });
    return d;
}
