#pragma once
#include <cstdint>
#include "features/offsets.h"
#include "hook/hookset.h"

// 会员状态伪装 + 权益判定放行（4.49.0.6162 起）。
// 只改本地模型与本地判定结果，不伪造网络请求。
namespace entitlement {
    void install(uintptr_t base, const ver::EntSet& E, hookset::IRecorder& rec);
}
