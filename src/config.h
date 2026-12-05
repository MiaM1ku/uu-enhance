#pragma once
#include <atomic>
#include <string>

namespace cfg {
    // 会员/权益本地解锁（4.49.0 起）：会员状态伪装 + 权益判定放行
    extern std::atomic<bool> g_unlockMember;
    extern std::atomic<bool> g_bypassEntitlement;
    // 实验开关：忽略对端的 peer_state=unavailable（服务端拒绝建房间时客户端会退房间）
    extern std::atomic<bool> g_ignorePeerUnavailable;

    void load();
    void save();
    std::wstring config_path();
    std::wstring exe_version();
}
