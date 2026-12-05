#pragma once
// 自动生成，勿手改：scripts/gen_sigs.py emit 从两个已知版本比对产出。
// 规则：保留全部定值字节；call/jmp 相对位移、绝对地址([140xxxxx])、RIP 相对([rip+x]) 通配成 ??。
// 每个模式都是函数入口，运行时从 .text 扫唯一命中；匹配不到就拒绝安装该 hook。
namespace ver { namespace sigpat {

// HomePageContent::isControlled()（movzx eax,[rcx+10Ah]）（4.49.0 RVA 0x2EED40 / 4.50.0 RVA 0x2EEF40，定值 32 字节）
inline constexpr const char* kIsCtrlNarrow =
    "0F B6 81 0A 01 00 00 C3 CC CC CC CC CC CC CC CC 0F B6 81 39 01 00 00 C3 CC CC CC CC CC CC CC CC";

// HomePageContent 命令分发器（call [rax+0F0h] 在其中）（4.49.0 RVA 0x2F8240 / 4.50.0 RVA 0x2F8440，定值 32 字节）
inline constexpr const char* kDispatcher =
    "40 53 55 56 57 41 54 41 56 41 57 48 81 EC 60 01 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 84 24 50 01 00 00";

// DeviceDesktopScene::render（4.49.0 RVA 0x432660 / 4.50.0 RVA 0x42F240，定值 32 字节）
inline constexpr const char* kDeviceSceneRender =
    "48 89 5C 24 18 48 89 74 24 20 57 48 83 EC 20 8B 42 60 4C 8D 44 24 30 89 81 C0 00 00 00 48 8B F2";

// DesktopButton 启用状态设置（4.49.0 RVA 0x7203B0 / 4.50.0 RVA 0x723FC0，定值 36 字节）
inline constexpr const char* kDeviceButtonState =
    "40 53 48 83 EC 20 48 8B D9 33 C0 84 D2 B9 03 00 00 00 0F 44 C1 48 8B CB 89 43 54 48 8B 03 FF 90 78 01 00 00";

// DeviceDetailPresenter::isToolEnabled（4.49.0 RVA 0xB4D400 / 4.50.0 RVA 0xB52AE0，定值 32 字节）
inline constexpr const char* kDeviceToolEnabled =
    "48 83 EC 28 44 8B D2 4C 8B C9 83 FA 04 75 ?? 8B 89 84 00 00 00 E8 ?? ?? ?? ?? 84 C0 74 ?? 41 80 B9 88 00 00 00 00";

// login_model user_info_query 落地（4.49.0 RVA 0x9332A0 / 4.50.0 RVA 0x938790，定值 34 字节）
inline constexpr const char* kMemberApply =
    "48 89 5C 24 10 55 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 B0 FE FF FF 48 81 EC 50 02 00 00 48 8B 05 ?? ?? ?? ??";

// login_model member_type()（4.49.0 RVA 0x932610 / 4.50.0 RVA 0x937B00，定值 33 字节）
inline constexpr const char* kMemberType =
    "80 B9 B4 08 00 00 00 74 ?? 8B 89 70 08 00 00 E9 ?? ?? ?? ?? B8 FF FF FF FF C3 CC CC CC CC CC CC 40 53 48 83 EC 40";

// login_model display_status()（4.49.0 RVA 0x9325F0 / 4.50.0 RVA 0x937AE0，定值 34 字节）
inline constexpr const char* kMemberStatus =
    "80 B9 B4 08 00 00 00 74 ?? 8B 89 74 08 00 00 E9 ?? ?? ?? ?? B8 FF FF FF FF C3 CC CC CC CC CC CC 80 B9 B4 08 00 00 00";

// login_model is_member()（4.49.0 RVA 0x933CD0 / 4.50.0 RVA 0x9391C0，定值 32 字节）
inline constexpr const char* kMemberActive =
    "48 83 EC 28 E8 ?? ?? ?? ?? FF C8 83 F8 01 0F 96 C0 48 83 C4 28 C3 CC CC CC CC CC CC CC CC CC CC 48 83 EC 28";

// login_model is_expired()（4.49.0 RVA 0x933CF0 / 4.50.0 RVA 0x9391E0，定值 32 字节）
inline constexpr const char* kMemberExpired =
    "48 83 EC 28 80 B9 B4 08 00 00 00 74 ?? E8 ?? ?? ?? ?? 83 F8 03 75 ?? B0 01 48 83 C4 28 C3 32 C0 48 83 C4 28 C3 CC";

// screen_quality_entitlement（4.49.0 RVA 0x110CB90 / 4.50.0 RVA 0x11137A0，定值 34 字节）
inline constexpr const char* kQualityCheck =
    "48 89 5C 24 10 48 89 6C 24 18 56 57 41 54 41 56 41 57 48 81 EC 60 01 00 00 45 8B E1 4D 8B F8 48 8B EA";

// screen_refresh_rate_entitlement（4.49.0 RVA 0x110CE90 / 4.50.0 RVA 0x1113AA0，定值 34 字节）
inline constexpr const char* kFpsCheck =
    "48 89 5C 24 10 48 89 6C 24 18 56 57 41 54 41 56 41 57 48 81 EC 50 01 00 00 45 8B E1 45 8B F8 48 8B EA";

// screen_custom_bitrate_entitlement（4.49.0 RVA 0x110BC50 / 4.50.0 RVA 0x1112860，定值 36 字节）
inline constexpr const char* kBitrateCheck =
    "48 89 5C 24 08 48 89 6C 24 10 56 57 41 56 48 81 EC 60 01 00 00 49 63 F0 48 8B D9 33 FF 89 BC 24 90 01 00 00";

// feature_enabled_entitlement（4.49.0 RVA 0xD189D0 / 4.50.0 RVA 0xD1ED80，定值 34 字节）
inline constexpr const char* kFeatureCheck =
    "48 89 5C 24 10 48 89 6C 24 18 56 57 41 54 41 56 41 57 48 81 EC 70 01 00 00 45 8B E1 41 8B E8 48 8B F2";

// screen_refresh_rate_limit（4.49.0 RVA 0x110DE70 / 4.50.0 RVA 0x1114A80，定值 32 字节）
inline constexpr const char* kFpsLimit =
    "48 8B C4 48 89 58 08 48 89 68 10 48 89 70 18 57 41 56 41 57 48 81 EC 50 01 00 00 45 8B F8 8B EA";

// screen_custom_bitrate_limit（4.49.0 RVA 0x110C390 / 4.50.0 RVA 0x1112FA0，定值 34 字节）
inline constexpr const char* kBitrateLimit =
    "48 89 5C 24 08 48 89 6C 24 18 56 57 41 54 41 56 41 57 48 81 EC 50 01 00 00 45 8B F8 4C 63 F2 48 8B E9";

// connection_membership_prompt_rule（reason -> feature/prompt_type）（4.49.0 RVA 0x1087550 / 4.50.0 RVA 0x108E160，定值 36 字节）
inline constexpr const char* kPromptRule =
    "40 55 53 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 E8 FE FF FF 48 81 EC 18 02 00 00 0F 29 B4 24 00 02 00 00";

// control_connection_session 的 peer_state 状态机（4.49.0 RVA 0x1206910 / 4.50.0 RVA 0x120DAB0，定值 34 字节）
inline constexpr const char* kPeerState =
    "48 89 5C 24 18 55 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 00 FF FF FF 48 81 EC 00 02 00 00 48 8B 05 ?? ?? ?? ??";

}}  // namespace ver::sigpat
