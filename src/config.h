#pragma once
#include <atomic>
#include <string>

namespace cfg {
    extern std::atomic<bool> g_autoUpdate;
    // 会员/权益本地解锁（4.49.0 起）：会员状态伪装 + 权益判定放行
    extern std::atomic<bool> g_unlockMember;
    extern std::atomic<bool> g_bypassEntitlement;

    void load();
    void save();
    std::wstring config_path();
    std::wstring exe_version();
}
