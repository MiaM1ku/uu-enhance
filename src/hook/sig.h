#pragma once
#include <cstdint>
#include "hook/resolver.h"

// 特征码定位：把 signatures.h 里的模式在 .text 里扫成唯一函数入口。
// 用于「小版本更新」——RVA 全部漂移但代码没变的情况下，不必改版本表。
namespace sig {
    // 在 r 的 .text 里找 pattern 的唯一命中，返回绝对地址；找不到返回 0。
    // pattern 形如 "48 8B ?? 05 ..."，"??" 为通配字节。
    // preferNear 非 0 时（绝对地址），多个命中取离它最近的那个。
    uintptr_t locate(const resolver::ModRange& r, const char* name, const char* pattern,
                     uintptr_t preferNear = 0);

    // 校验 ea 处是否就是 pattern 描述的函数入口。
    bool match_at(uintptr_t ea, const char* pattern);

    // ea 是否落在 .pdata 描述的函数起点上（叶子函数可能没有条目，返回 false 不代表非法）。
    bool is_func_start(const resolver::ModRange& r, uintptr_t ea);
}
