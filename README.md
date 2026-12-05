# UU远程增强

给 [UU远程](https://uuyc.163.com/)（GameViewer）加官方没有的功能。DLL 代理（伪装 `version.dll`，和 ReShade 一个套路）：丢进安装目录生效，删掉恢复。

> **本项目仅供学习与研究用途。** 个人逆向研究项目，与网易无关，未获官方授权。说明见文末「边界与风险」。

[![Release](https://img.shields.io/github/v/release/MiaM1ku/uu-enhance?style=flat-square&labelColor=24292F&color=3B434E)](https://github.com/MiaM1ku/uu-enhance/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/MiaM1ku/uu-enhance/total?style=flat-square&labelColor=24292F&color=3B434E)](https://github.com/MiaM1ku/uu-enhance/releases)
[![Build](https://img.shields.io/github/actions/workflow/status/MiaM1ku/uu-enhance/release.yml?style=flat-square&labelColor=24292F&color=3B434E)](https://github.com/MiaM1ku/uu-enhance/actions/workflows/release.yml)
[![LINUX DO](https://img.shields.io/badge/LINUX%20DO-%E7%A4%BE%E5%8C%BA-3B434E?style=flat-square&labelColor=24292F)](https://linux.do)

## 支持版本

| GameViewer | 状态 |
| --- | --- |
| **4.50.0.6652** | 当前适配 |
| 4.49.0.6162 | 适配（会员/权益解锁从这版开始） |
| 4.42.1.2835 | 兼容（仅「被控期间仍可远控」） |
| 4.40.1.2090 / 4.40.0.1780 | 兼容（仅「被控期间仍可远控」） |

**小版本更新通常直接可用**：装载时每个钩子都先用特征码校验一遍（函数入口 + 定值 32 字节，`call/jmp` 相对位移与绝对地址已通配），RVA 漂移就在 `.text` 里现场重新定位，所以「只重链接、代码没变」的更新不用等新版补丁（4.49.0 → 4.50.0 就是这种，16 个钩子函数全函数掩码比对差异 0 字节）。定位不全或布局守卫（两个锚点字符串）不过时不会安装任何 hook，直接放弃，不会把进程改坏。

## 功能

### 1. 被控期间仍可远控其他主机

本机正在被别人控制时，设备列表仍可点「进入桌面」，并继续发起对其它主机的远控。被控页的收起/展开不受影响。4.42.1 起，底栏的观看模式 / 文件传输 / 端口映射 / 终端也不再置灰（按钮仍在原位置，出栏集合与官方一致）。

只对「提交连接 / 发起远控保护」两处判定撒谎，其余调用点仍拿真值；渲染钩子只在 `render` 期间临时改标志，返回后恢复。

### 2. 会员状态伪装 + 权益判定放行（4.49.0.6162）

在**本地**把未开通的账号当成「全球会员，有效期 2099-12-31」，并放行受控权益的本地判定：

| 权益 | 效果 |
| --- | --- |
| `screen_quality` | 1080p / 2K / 蓝光不再被降级 |
| `screen_refresh_rate` | 帧率上限（30fps）解除 |
| `screen_custom_bitrate` | 自定义码率可用，只受服务端上限约束 |
| `relay_connection` | 中继服务器选项放行 |
| `multi_window` / `viewing_mode` / `port_mapping` / `keymapping` / `screen_wall` / `screensaver` … | 一并通过（共 23 项） |

实现方式：会员字段（`member_type` / `member_status` / `member_expired_at`）在 `user_info_query` 落地后原地覆写；画质、帧率、码率、通用 feature 四类权益判定统一改成 `allowed`。不改网络请求，不伪造登录态。

**开关**：没有界面（v1.3.2 起不再启动托盘图标）。首次运行会在 `%ProgramData%\uu-enhance\uu-enhance.ini` 写出默认值，改完重启 GameViewer 生效：

```ini
[general]
unlock_member=1        ; 会员状态伪装（全球会员 / 2099-12-31）
bypass_entitlement=1   ; 放行画质·帧率·码率·中继权益
ignore_peer_unavailable=0 ; 实验：吞掉对端 unavailable（见下）
```

改 `0` 关掉对应功能。

## 关于「服务端拒绝建房间」

多通道这类**准入**判定不在客户端：拒绝以 `peer_state state=7 reason=N` 的形式从线上回来，客户端只是把 `reason` 翻成会员弹窗然后退房间（`control_connection_session`）。本地没有任何一处代码参与这个决定，所以改本地状态不会让它放行。

`ignore_peer_unavailable=1` 是给这条链路留的**实验开关**：吞掉 state 7 事件（不记录、不上报 `code=5`、不退房间），用来验证「被拒之后到底还有没有可用的传输通道」。日志会打出完整状态序列：

```
peer_state state=5 reason=0        <- p2p_connected，说明通道已经建起来了
peer_state state=7 reason=2 -> ignored (uu-enhance)
```

如果 7 之前出现过 5，说明传输已经通了、只是被准入判定踢掉，这个开关有实际意义；如果只有 7，说明服务端根本没分配对端/中继地址，吞掉也没东西可连，界面会停在连接中。默认关闭。

## 日志

日志同时写到两个地方，内容一样：

- **文件**：`C:\ProgramData\uu-enhance\uu-enhance.log`（每次启动追加，超过 4 MB 下次启动自动清空）
- **实时**：用 [DebugView](https://learn.microsoft.com/sysinternals/downloads/debugview) 以管理员运行，勾 `Capture → Capture Global Win32`，过滤 `uu-enhance`

开头的 `[+1234ms]` 是进程启动后的毫秒数。`config ...` 那行会打印 ini 的实际路径。会员字段要等切账号或重新登录才落地，权益判定在下次启动生效。

## 安装

从 [Releases](https://github.com/MiaM1ku/uu-enhance/releases) 下载 `uu-enhance-installer-<版本>.exe`，双击安装/卸载，自动定位 GameViewer；DLL 被占用时会列出进程并可一键关闭/重启。也可手动把 `version.dll` 放进 `GameViewer\bin\`。

## 构建

Visual Studio 2022 + CMake：

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

产物在 `build/Release/`：`version.dll` 和 `uu-enhance-installer-<版本>.exe`（DLL 已内嵌）。

## 边界与风险

- **仅供学习与研究用途**：请勿用于商业用途、二次分发牟利，或任何违反服务条款的场景。
- 本补丁只改**本机内存里的模型与本地判定结果**，不发伪造请求。服务端下发的权益快照、对端返回的拒绝（例如多主控端 `reject_reason=2` → `multi_channel`、`3` → `international_connect`）仍按原样生效。
- 因此：画质 / 帧率 / 码率由本机决定，本地放行即真实生效；中继节点分配若走服务端策略则以服务端为准；**多通道（多个主控端同时远控）由对端判定，本地改不动**。
- 效果可能随版本更新失效；与服务端行为相关的部分不做保证。
- 修改客户端可能与用户协议冲突，账号与使用风险自负。

## 反馈与交流

问题、适配新版本请开 [Issue](https://github.com/MiaM1ku/uu-enhance/issues)，附上 GameViewer 版本号（`文件属性 → 详细信息`）和 DebugView 里 `uu-enhance` 前缀的日志，能省一轮往返。

也欢迎在 [LINUX DO](https://linux.do) 社区交流使用心得、反馈问题。

## License

[MIT](LICENSE) · 依赖 [MinHook](https://github.com/TsudaKageyu/minhook)
