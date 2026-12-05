#pragma once
#include <cstdint>
#include <wchar.h>

namespace ver {

// 4.40 只保留「被控期间仍可远控其他主机」。观看/仅浏览走官方能力。

// 4.50.0.6652 定位（SizeOfImage=0x4C1C000）：代码与 4.49.0 **逐字节等价**（只变了 call/jmp 相对位移、
//   绝对地址与数据段位置），RVA 整体漂移。逐项验证结果（scripts/gen_sigs.py 全函数掩码比对，差异 0 字节）：
//   isControlled      0x2EED40 -> 0x2EEF40      dispatcher 0x2F8240 -> 0x2F8440（call [rax+0F0h] 仍在 +0x47，
//                                              返回地址 = 函数 +0x4D）
//   render            0x432660 -> 0x42F240      DesktopButton setEnabled 0x7203B0 -> 0x723FC0
//   isToolEnabled     0xB4D400 -> 0xB52AE0
//   memberApply       0x9332A0 -> 0x938790      memberType 0x932610 -> 0x937B00
//   memberStatus      0x9325F0 -> 0x937AE0      is_member 0x933CD0 -> 0x9391C0
//   is_expired        0x933CF0 -> 0x9391E0
//   qualityCheck      0x110CB90-> 0x11137A0     fpsCheck 0x110CE90 -> 0x1113AA0
//   bitrateCheck      0x110BC50-> 0x1112860     featureCheck 0xD189D0 -> 0xD1ED80
//   fpsLimit          0x110DE70-> 0x1114A80     bitrateLimit 0x110C390 -> 0x1112FA0
//   会员字段偏移（+0x868/+0x870/+0x874/+0x8B4）在 4.50.0 同样没变（memberType 里 `mov eax,[rcx+870h]` 原样）。
//   下面的 RVA 只是**快路径**：装载时先用 signatures.h 校验，对不上就按特征码重新定位，
//   所以小版本更新一般不用改这张表（表的作用是省掉 35MB .text 的扫描时间并留档）。
// 4.49.0.6162 定位（IDA，SizeOfImage=0x4C12000）：
//   HomePageContent 次虚表 0x144071750，槽 +0xF0（4.42.1 为 +0xE0）是 thunk 0x1400C60EE -> sub_1402EED40
//   （movzx eax, byte ptr [rcx+10Ah]; ret，8 字节，可安全挂钩）
//   命令分发器 sub_1402F8240(this, logname, callback)（thunk 0x140014EBB）：
//   call [rax+0F0h] @ 0x2F8287，返回地址 0x2F828D。startRemoteAssist / startCloudDeviceAdd /
//   startCloudDeviceMarket 都走它。
//   DeviceDesktopScene::render @ 0x432660：字段偏移与 4.42.1 相同（+0x69/+0x6A/+0x8C/+0x8D/+0xD8），
//   但底部工具数组 +0xD8 每项从 8 字节扩成 12 字节（DWORD toolId, +4 启用, +5 上栏, +8 DWORD badge）。
//   DesktopButton setEnabled @ 0x7203B0（event @ 0x71FB40，state==3 丢鼠标事件）。
//   DeviceDetailPresenter::isToolEnabled @ 0xB4D400（onDeviceTool @ 0xB510A0，列表构建 @ 0xB4F370）。
// 4.42.1.2835 定位（IDA，SizeOfImage=0x4636000）：
//   HomePageContent 次虚表 0x143B53670，槽 +0xE0 是 thunk 0x1400BA9F6 -> sub_1402CEA70
//   （movzx eax,[rcx+0FAh]; ret，8 字节，可安全挂钩）
//   命令分发器 sub_1402D7B90(this, logname, callback)：被控时不跑 callback，转去收起被控窗口。
//   call [rax+0E0h] @ 0x2D7BD7，返回地址 0x2D7BDD。startRemoteAssist / startCloudDeviceAdd /
//   startCloudDeviceMarket 三个命令都走它，所以 connect / guard 两个返回值相同。
//   DeviceDesktopScene::render @ 0x3FF0B0：桌面区读 +0x69 / +0x6A；
//   外层用 +0x8C 决定是否画 a1+120 操作条，条内再读 +0x8D / +0x8E。
//   底部工具栏（观看模式/文件传输等）走 +0xD8 的 8 字节工具数组，不看 +0x8D。
// 4.40 定位（旧版保留）：isControlled @ 0x2C95E0，dispatcher ret @ 0x2D270D，render @ 0x3F96B0。
struct VerSet {
    const wchar_t* version;
    // HomePageContent 次对象上的 isControlled()：读一字节标志（4.40/4.42.1 为 +0xFA，4.49.0 为 +0x10A）。
    // 虚表槽 0xE0（4.49.0 为 0xF0），实现经 thunk 跳到这里。
    uintptr_t isCtrlNarrowRva;
    // 命令分发器 HomePageContent 包装（startRemoteAssist 等）里
    // call [vtable+slot] 之后的返回地址。只在这两处撒谎，收起被控页仍用真值。
    uintptr_t isCtrlConnectRetRva, isCtrlGuardRetRva;
    // DeviceDesktopScene::render(DeviceDetailViewData const&)
    uintptr_t deviceSceneRenderRva;
    // DeviceDetailViewData：platform 在 +0x60。
    // desktopAllowed=1 才不会画「该设备不允许被控」；desktopControlled=1 会藏进入桌面按钮。
    // actionAllowed=0 时 4.40 操作区不可用；4.42.1 起外层门是 +0x8C（render 用来 show/hide a1+120）。
    // 4.42.1 起 +0x8D 是该条启用样式（1=style 5，0=style 16），用 deviceActionEnabledOff 置 1。
    // +0x8E 是能力位，清零会把操作条关掉，所以 deviceActionControlledOff=0 表示跳过。
    // 底部工具栏：+0xD8/+0xE0 是工具项 vector（DWORD toolId, +4 启用, +5 上栏；
    // 4.42.1 步长 8 字节，4.49.0 新增 +8 DWORD badge 步长 12 字节）。
    // 被控时 +4 被清成 0，DesktopBottomWidget 把按钮画成灰的；+5 决定该项出不出现。
    // hook 只置 +4=1，出栏集合保持官方，布局不动。4.40 填 0 跳过。
    uintptr_t deviceDesktopAllowedOff, deviceDesktopControlledOff;
    uintptr_t deviceActionAllowedOff, deviceActionControlledOff;
    uintptr_t deviceActionEnabledOff, deviceBottomToolsVecOff, deviceBottomToolStride;
    // DesktopButton 的启用状态设置（setEnabled 语义：a2=0 置 state 3=禁用）。
    // 被控时数据层走这里把底栏按钮打成禁用，按钮就点不动了（DesktopButton::event
    // 里 state==3 直接跳过鼠标事件）。hook 成恒为启用即可。4.40 填 0 跳过。
    uintptr_t deviceBottomButtonStateRva;
    // DeviceDetailPresenter 的工具启用判定 isToolEnabled(presenter, toolId, hasSession)。
    // toolId 0-3（观看/文件/端口/终端）在 hasSession=1 时判 0；本机被控时
    // presenter+0x18 有入站会话，四个工具就全被压掉（数据层那份 +0xD8 数组的 +4
    // 同源，被控时也是 0）。转发时把会话参数当 0，能力判定原样保留。4.40 填 0 跳过。
    uintptr_t deviceToolEnabledCheckRva;
    uintptr_t imageSize;
};

inline const VerSet kVer[] = {
    // GameViewer 4.50.0.6652  SizeOfImage=0x4C1C000
    { L"4.50.0.6652", 0x2EEF40, 0x2F848D, 0x2F848D, 0x42F240, 0x69, 0x6a, 0x8c, 0, 0x8d, 0xd8, 12, 0x723FC0, 0xB52AE0, 0x4C1C000 },
    // GameViewer 4.49.0.6162  SizeOfImage=0x4C12000
    { L"4.49.0.6162", 0x2EED40, 0x2F828D, 0x2F828D, 0x432660, 0x69, 0x6a, 0x8c, 0, 0x8d, 0xd8, 12, 0x7203B0, 0xB4D400, 0x4C12000 },
    // GameViewer 4.42.1.2835  SizeOfImage=0x4636000
    { L"4.42.1.2835", 0x2CEA70, 0x2D7BDD, 0x2D7BDD, 0x3FF0B0, 0x69, 0x6a, 0x8c, 0, 0x8d, 0xd8, 8, 0x6B6D80, 0xA88B90, 0x4636000 },
    // GameViewer 4.40.1.2090  SizeOfImage=0x4570000
    // RVA 与 4.40.0.1780 相同：isControlled @ 0x2C95E0，dispatcher ret @ 0x2D270D，render @ 0x3F96B0
    { L"4.40.1.2090", 0x2C95E0, 0x2D270D, 0x2D270D, 0x3F96B0, 0x69, 0x6a, 0x8f, 0x90, 0, 0, 0, 0, 0, 0x4570000 },
    // GameViewer 4.40.0.1780  SizeOfImage=0x4570000
    { L"4.40.0.1780", 0x2C95E0, 0x2D270D, 0x2D270D, 0x3F96B0, 0x69, 0x6a, 0x8f, 0x90, 0, 0, 0, 0, 0, 0x4570000 },
};

inline const VerSet& pick(const wchar_t* v) {
    if (v) for (auto& s : kVer) if (!wcscmp(s.version, v)) return s;
    return kVer[0];
}

// ---------------------------------------------------------------------------
// 会员 / 权益解锁（4.49.0.6162 定位，旧版没有对应函数，表里留空即跳过）
//
// 会员状态：login_model 把「会员信息」放在模型对象 +0x800 起的一块结构里，
//   +0x868 qword  member_expired_at（有效期，秒或毫秒，见 entitlement.cpp 自适应）
//   +0x870 dword  member_type        0=免费 1=个人会员 2=全球会员
//   +0x874 dword  member_status      0..3，3 表示过期
//   +0x8B4 byte   has_member_info    1=会员信息已落地
//   +0x7F0 qword  同一份有效期的镜像（apply 里和 +0x868 一起从同一个值写入）
// 这些字段由 login_model.cpp 的 user_info_query 回调（0x9332A0）整体写入。
//
// 权益判定（entitlement / video 两套规则引擎）都收敛到 16 字节判定结构：
//   +0 allowed(u8)  +4 code(u32)  +8 has_value(u8)  +12 block_reason(u32)
// 把这几个判定函数钉成 allowed，等于本地放行全部受控权益。
// ---------------------------------------------------------------------------
struct EntSet {
    const wchar_t* version;
    // login_model.cpp: user_info_query 落地回调 (model, payload, generation, resp)
    uintptr_t memberInfoApplyRva;
    // login_model.cpp: member_type() / display_status() / is_member() / is_expired()
    uintptr_t memberTypeGetRva;
    uintptr_t memberStatusGetRva;
    uintptr_t memberActiveGetRva;
    uintptr_t memberExpiredGetRva;
    // video_entitlement_rule.cpp: screen_quality / screen_refresh_rate / screen_custom_bitrate 判定
    uintptr_t qualityCheckRva;
    uintptr_t refreshRateCheckRva;
    uintptr_t bitrateCheckRva;
    // feature_entitlement_rule.cpp: feature_enabled_entitlement（多通道/中继/观看模式等 23 项）
    uintptr_t featureCheckRva;
    // video_entitlement_rule.cpp: 帧率/码率上限收敛（返回请求值 = 不降级）
    uintptr_t refreshRateLimitRva;
    uintptr_t bitrateLimitRva;
    // connection_membership_prompt_rule(out, reason, member_type, member_status, can_use_trial, ctx)
    // 只用来观测（把拒绝原因和它映射到的 feature/prompt_type 打进日志），不改输出。
    uintptr_t promptRuleRva;
    // control_connection_session 的 peer_state 状态机：state 7 = unavailable(+reject_reason)。
    // 注意这个函数在二进制里有 9 份 ICF 同码副本，定位时必须用「离本表 RVA 最近」来挑。
    uintptr_t stateHandlerRva;
    uintptr_t imageSize;
};

inline const EntSet kEnt[] = {
    // GameViewer 4.50.0.6652  SizeOfImage=0x4C1C000
    { L"4.50.0.6652",
      0x938790, 0x937B00, 0x937AE0, 0x9391C0, 0x9391E0,
      0x11137A0, 0x1113AA0, 0x1112860, 0xD1ED80, 0x1114A80, 0x1112FA0,
      0x108E160, 0x120DAB0, 0x4C1C000 },
    // GameViewer 4.49.0.6162  SizeOfImage=0x4C12000
    { L"4.49.0.6162",
      0x9332A0,   // user_info_query apply（写 +0x868/+0x870/+0x874/+0x8B4）
      0x932610,   // member_type()      -> sub_140935110(model+2160)
      0x9325F0,   // display_status()   -> sub_140934FC0(model+2164)
      0x933CD0,   // is_member()        -> member_type-1 <= 1
      0x933CF0,   // is_expired()       -> display_status == 3
      0x110CB90,  // screen_quality_entitlement(out, model, quality, device_ctx)
      0x110CE90,  // screen_refresh_rate_entitlement(out, model, fps, device_ctx)
      0x110BC50,  // screen_custom_bitrate_entitlement(out, model, mbps)
      0x0D189D0,  // feature_enabled_entitlement(out, rule, feature, device_ctx)
      0x110DE70,  // screen_refresh_rate_limit(rule, fps, device_ctx) -> fps
      0x110C390,  // screen_custom_bitrate_limit(rule, service_mbps, ctx) -> mbps
      0x1087550,  // connection_membership_prompt_rule（只做日志观测）
      0x1206910,  // control_connection_session peer_state 状态机（9 份 ICF，取最近）
      0x4C12000 },
};

inline const EntSet* pick_ent(const wchar_t* v) {
    if (v) for (auto& s : kEnt) if (!wcscmp(s.version, v)) return &s;
    return nullptr;
}

// login_model 会员字段偏移（4.49.0.6162，来自 sub_1409332A0 / sub_140932610 / sub_140933CF0）
namespace login_model {
    constexpr uintptr_t kMemberExpiredAt   = 0x868;  // qword  有效期
    constexpr uintptr_t kMemberType        = 0x870;  // dword  会员类型
    constexpr uintptr_t kMemberStatus      = 0x874;  // dword  会员状态
    constexpr uintptr_t kMemberInfoValid   = 0x8B4;  // byte   会员信息有效
    constexpr uintptr_t kMemberExpiredAt2  = 0x7F0;  // qword  有效期镜像
}

}
