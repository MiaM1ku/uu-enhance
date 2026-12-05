// 会员 / 权益本地解锁（GameViewer 4.49.0.6162）
//
// 目标：把未开通会员的账号在本地当成「全球会员，有效期 2099-12-31」，
//       并放行 screen_quality(0)、screen_refresh_rate(1)、screen_custom_bitrate(2)、
//       relay_connection(10)、multi_channel(14)、viewing_mode(21) 等 23 项受控权益的本地判定。
//
// 只动两处：
//   1) login_model 里的会员字段（member_type / member_status / member_expired_at）；
//   2) video_entitlement_rule.cpp 与 feature_entitlement_rule.cpp 的判定输出。
//
// 不伪造网络请求：服务端 / 被控端拿到的是它自己算出来的快照，
// 所以「对端拒绝」这一类限制不在本模块作用域内（见 CLAUDE.md 的说明）。
#include <windows.h>
#include <cstdint>
#include <atomic>
#include "MinHook.h"
#include "features/offsets.h"
#include "hook/hookset.h"
#include "core/config.h"
#include "core/log.h"
#include "features/entitlement.h"

namespace entitlement {
namespace {

// 判定结果：video_entitlement_rule.cpp / feature_entitlement_rule.cpp 共用 16 字节
//   +0  allowed(uint8)  +4 code/grant_type(u32)  +8 has_value(uint8)  +12 block_reason(u32)
// 允许分支由 0x140D186D0 写入，拒绝分支由 0x140D18D50 写入，两边都是这个布局。
struct Decision {
    unsigned char allowed;
    unsigned char pad0[3];
    unsigned int  code;
    unsigned char has_value;
    unsigned char pad1[3];
    unsigned int  block_reason;
};
static_assert(sizeof(Decision) == 16, "entitlement decision must be 16 bytes");

// 2099-12-31 23:59:59 UTC
constexpr unsigned long long kExpireSec = 4102444799ULL;
constexpr unsigned long long kExpireMs = 4102444799ULL * 1000ULL;

inline bool member_on() { return cfg::g_unlockMember.load(std::memory_order_relaxed); }
inline bool ent_on()    { return cfg::g_bypassEntitlement.load(std::memory_order_relaxed); }

// 把判定改成 allowed：保留 code（显示用），清 block_reason。
inline void force_allowed(void* out) {
    if (!out) return;
    auto* d = static_cast<Decision*>(out);
    d->allowed = 1;
    d->has_value = 1;
    d->block_reason = 0;
}

// 会员信息落地后覆写字段。有效期单位跟随原值（秒 / 毫秒自适应），
// 避免把 2099 写成 1970 或者溢出成负数。
void stamp_member(void* model) {
    if (!model || !member_on()) return;
    auto* m = static_cast<unsigned char*>(model);

    const unsigned long long old = *reinterpret_cast<unsigned long long*>(m + ver::login_model::kMemberExpiredAt);
    const unsigned long long expiry = (old > 100000000000ULL) ? kExpireMs : kExpireSec;

    *reinterpret_cast<unsigned long long*>(m + ver::login_model::kMemberExpiredAt) = expiry;
    *reinterpret_cast<unsigned long long*>(m + ver::login_model::kMemberExpiredAt2) = expiry;
    *reinterpret_cast<unsigned int*>(m + ver::login_model::kMemberType) = 2;   // 全球会员
    *reinterpret_cast<unsigned int*>(m + ver::login_model::kMemberStatus) = 1; // 正常在期
    *reinterpret_cast<unsigned char*>(m + ver::login_model::kMemberInfoValid) = 1;
}

// ---- login_model.cpp ------------------------------------------------------

// user_info_query 回调：模型、响应体、generation、http 结果
using fn_member_apply_t = long long(__fastcall*)(void*, void*, unsigned long long, void*);
fn_member_apply_t o_memberApply = nullptr;
long long __fastcall h_memberApply(void* model, void* payload, unsigned long long gen, void* resp) {
    const long long r = o_memberApply ? o_memberApply(model, payload, gen, resp) : 0;
    stamp_member(model);
    return r;
}

using fn_member_get_t = long long(__fastcall*)(void*);
fn_member_get_t o_memberType = nullptr;
fn_member_get_t o_memberStatus = nullptr;
long long __fastcall h_memberType(void* model) {
    if (member_on()) return 2;
    return o_memberType ? o_memberType(model) : -1;
}
long long __fastcall h_memberStatus(void* model) {
    if (member_on()) return 1;
    return o_memberStatus ? o_memberStatus(model) : -1;
}

using fn_member_flag_t = bool(__fastcall*)(void*);
fn_member_flag_t o_memberActive = nullptr;
fn_member_flag_t o_memberExpired = nullptr;
bool __fastcall h_memberActive(void* model) {
    if (member_on()) return true;
    return o_memberActive ? o_memberActive(model) : false;
}
bool __fastcall h_memberExpired(void* model) {
    if (member_on()) return false;
    return o_memberExpired ? o_memberExpired(model) : false;
}

// ---- video_entitlement_rule.cpp ------------------------------------------

// screen_quality_entitlement(out, model, quality*, device_ctx)
using fn_quality_check_t = void*(__fastcall*)(void*, void*, void*, unsigned int);
fn_quality_check_t o_qualityCheck = nullptr;
void* __fastcall h_qualityCheck(void* out, void* model, void* quality, unsigned int ctx) {
    void* r = o_qualityCheck ? o_qualityCheck(out, model, quality, ctx) : out;
    if (ent_on()) force_allowed(out);
    return r;
}

// screen_refresh_rate_entitlement(out, model, fps, device_ctx)
using fn_fps_check_t = void*(__fastcall*)(void*, void*, unsigned int, unsigned int);
fn_fps_check_t o_fpsCheck = nullptr;
void* __fastcall h_fpsCheck(void* out, void* model, unsigned int fps, unsigned int ctx) {
    void* r = o_fpsCheck ? o_fpsCheck(out, model, fps, ctx) : out;
    if (ent_on()) force_allowed(out);
    return r;
}

// screen_custom_bitrate_entitlement(out, model, mbps)
using fn_bitrate_check_t = void*(__fastcall*)(void*, void*, int);
fn_bitrate_check_t o_bitrateCheck = nullptr;
void* __fastcall h_bitrateCheck(void* out, void* model, int mbps) {
    void* r = o_bitrateCheck ? o_bitrateCheck(out, model, mbps) : out;
    if (ent_on()) force_allowed(out);
    return r;
}

// screen_refresh_rate_limit(rule, fps, device_ctx) -> 生效帧率
using fn_fps_limit_t = unsigned int(__fastcall*)(void*, unsigned int, unsigned int);
fn_fps_limit_t o_fpsLimit = nullptr;
unsigned int __fastcall h_fpsLimit(void* rule, unsigned int fps, unsigned int ctx) {
    if (ent_on()) return fps;  // 不降级
    return o_fpsLimit ? o_fpsLimit(rule, fps, ctx) : fps;
}

// screen_custom_bitrate_limit(rule, service_mbps, ctx) -> 生效码率
using fn_bitrate_limit_t = int(__fastcall*)(void*, int, void*);
fn_bitrate_limit_t o_bitrateLimit = nullptr;
int __fastcall h_bitrateLimit(void* rule, int serviceMbps, void* ctx) {
    if (ent_on()) return serviceMbps > 0 ? serviceMbps : 1;  // 只受服务端上限约束
    return o_bitrateLimit ? o_bitrateLimit(rule, serviceMbps, ctx) : serviceMbps;
}

// ---- feature_entitlement_rule.cpp ----------------------------------------

// feature_enabled_entitlement(out, rule, feature, device_ctx)
using fn_feature_check_t = void*(__fastcall*)(void*, void*, unsigned int, unsigned int);
fn_feature_check_t o_featureCheck = nullptr;
void* __fastcall h_featureCheck(void* out, void* rule, unsigned int feature, unsigned int ctx) {
    void* r = o_featureCheck ? o_featureCheck(out, rule, feature, ctx) : out;
    if (ent_on()) force_allowed(out);
    return r;
}

}  // namespace

void install(uintptr_t base, const ver::EntSet& E, hookset::IRecorder& rec) {
    if (!E.memberInfoApplyRva && !E.qualityCheckRva) {
        uu_log("entitlement: no offsets for this build, skip");
        return;
    }
    auto at = [&](uintptr_t rva) { return (void*)(base + rva); };

    if (E.memberInfoApplyRva)
        hookset::install_at(at(E.memberInfoApplyRva), "memberInfoApply", "rva",
                            (void*)h_memberApply, (void**)&o_memberApply, rec);
    if (E.memberTypeGetRva)
        hookset::install_at(at(E.memberTypeGetRva), "memberType", "rva",
                            (void*)h_memberType, (void**)&o_memberType, rec);
    if (E.memberStatusGetRva)
        hookset::install_at(at(E.memberStatusGetRva), "memberStatus", "rva",
                            (void*)h_memberStatus, (void**)&o_memberStatus, rec);
    if (E.memberActiveGetRva)
        hookset::install_at(at(E.memberActiveGetRva), "memberActive", "rva",
                            (void*)h_memberActive, (void**)&o_memberActive, rec);
    if (E.memberExpiredGetRva)
        hookset::install_at(at(E.memberExpiredGetRva), "memberExpired", "rva",
                            (void*)h_memberExpired, (void**)&o_memberExpired, rec);
    if (E.qualityCheckRva)
        hookset::install_at(at(E.qualityCheckRva), "entQualityCheck", "rva",
                            (void*)h_qualityCheck, (void**)&o_qualityCheck, rec);
    if (E.refreshRateCheckRva)
        hookset::install_at(at(E.refreshRateCheckRva), "entRefreshRateCheck", "rva",
                            (void*)h_fpsCheck, (void**)&o_fpsCheck, rec);
    if (E.bitrateCheckRva)
        hookset::install_at(at(E.bitrateCheckRva), "entBitrateCheck", "rva",
                            (void*)h_bitrateCheck, (void**)&o_bitrateCheck, rec);
    if (E.featureCheckRva)
        hookset::install_at(at(E.featureCheckRva), "entFeatureCheck", "rva",
                            (void*)h_featureCheck, (void**)&o_featureCheck, rec);
    if (E.refreshRateLimitRva)
        hookset::install_at(at(E.refreshRateLimitRva), "entRefreshRateLimit", "rva",
                            (void*)h_fpsLimit, (void**)&o_fpsLimit, rec);
    if (E.bitrateLimitRva)
        hookset::install_at(at(E.bitrateLimitRva), "entBitrateLimit", "rva",
                            (void*)h_bitrateLimit, (void**)&o_bitrateLimit, rec);
    uu_log("entitlement: hooks installed (member=%d entitlements=%d)",
           (int)cfg::g_unlockMember.load(), (int)cfg::g_bypassEntitlement.load());
}

}  // namespace entitlement
