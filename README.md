<img src="docs/images/logo.png" width="96" align="right" alt="logo">

# PICO 手势与串流增强

适用于 **PICO 互联（PICO Connect）** 的社区增强工具，改进 PC VR 中的裸手手势操作与桌面串流。

> 非官方项目，与 PICO / 字节跳动无关。安装时会替换 PICO 互联的 SteamVR 驱动并代理一个 SDK 文件；安装前自动备份原文件，可一键卸载恢复。使用风险自负。

![手势与射线](docs/images/panel-gestures.png)

## 功能

**手势与射线**
- 左手掌心朝上 + 拇指食指捏合并保持 1 秒 → 打开 SteamVR Dashboard。
- 右手食指捏合 → 扳机（点击、拖拽）。“捏合点击防偏移”让射线停在手指开始合拢前的位置，轻点不偏。
- 右手握拳 → Grip 抓取。
- 屏蔽 PICO 自带的手部模拟扳机、按键、摇杆和系统手势，避免误触。
- 模拟手柄下倾角可调，方便 Dashboard / OVR Toolkit 中指向。
- 修复 VRChat 中裸手射线无法交互的问题。

**整手防抖**：对模拟手柄的位置与朝向做自适应（One Euro）滤波，静止更稳，快速移动仍跟手；手指骨骼保持原样。

**桌面串流码率**：自定义 PICO 互联“电脑桌面”的目标码率（每个桌面 5–300 Mbps）。

所有设置都在控制面板中实时调整，运行中的 SteamVR 约 1 秒内生效。实体手柄不受影响。

| 整手防抖 | 桌面串流 |
|---|---|
| ![整手防抖](docs/images/panel-smoothing.png) | ![桌面串流](docs/images/panel-desktop.png) |

## 兼容性

| 本工具 | PICO 互联 |
|---|---|
| 1.6.x | 已验证 20.6.7（串流服务 2.5.6.7）；其他版本以兼容模式安装 |
| 1.4.x – 1.5.x | 20.6.7（串流服务 2.5.6.7） |
| 1.3.4 | 20.6.5 |
| 1.3.3 | 20.6.2 |

1.6.0 起，PICO 互联更新后不必等待适配：遇到没有验证过的版本，安装器按文件结构识别 PICO 组件并以**兼容模式**安装。

- **手势驱动**：确认是 PICO 的 SteamVR 驱动后安装。VRChat 交互修复的补丁位置按特征定位；找不到唯一位置时只跳过这一项。
- **桌面码率**：模块在运行时按特征确认挂钩位置，确认不了就保持 PICO 默认流程。SDK 导出接口有变化时不改动 SDK。
- **备份与卸载**：安装前备份当前版本的原始文件，卸载时原样恢复。不是 PICO 组件的文件仍会拒绝安装，不做任何修改。

兼容模式没有在对应版本上实测过。安装后如果手势或串流异常，卸载即可恢复原版，并欢迎提 issue 说明版本号。1.5.x 及更早版本按 SHA-256 精确校验，只能安装在表中对应的版本上。

需要 Windows 10 / 11 64 位、SteamVR，以及 .NET Framework 4.x（Windows 自带）。

## 安装

> **前提：先在 PICO 互联里打开手势追踪。** 本工具的手势、射线和防抖都基于 PICO 上报的裸手数据；手势追踪关闭时，SteamVR 里没有手部输入，增强功能不会有任何效果。

1. 从 [Releases](../../releases/latest) 下载 `PicoEnhancements.exe`。
2. 双击运行。程序没有数字签名，Windows 可能弹出“Windows 已保护你的电脑”：点 **更多信息 → 仍要运行**。
3. 按安装向导的 4 步操作，每一步都会自动检查：
   1. **找到 PICO 互联**：自动寻找安装目录。未验证的版本会提示以兼容模式安装；找不到或无法识别时，向导会说明原因和处理方法。
   2. **退出相关程序**：PICO 互联、SteamVR、VRChat 都要完全退出。PICO 互联要在屏幕右下角托盘图标上右键 → 退出，只关窗口不够。也可以点向导里的“帮我关闭”。
   3. **安装**：Windows 会询问是否允许更改，选择“是”。安装前会自动备份 PICO 原始文件。
   4. **开始使用**：启动 PICO 互联，打开**手势追踪**，再启动 SteamVR，放下手柄、抬起双手。
4. 之后可从桌面的“PICO 增强控制面板”快捷方式打开控制面板，调整手势和防抖。

手势没反应时，先检查：PICO 互联的手势追踪是否开启、手是否在头显视野内、控制面板顶部的“增强总开关”是否打开、状态灯是否显示“驱动已连接”。

卸载：控制面板 → 安装管理… → **卸载并恢复原版**，或在 Windows“应用”中卸载。

PICO 互联更新会覆盖驱动文件。更新后如果手势失效，再运行一次安装 / 修复即可。

## 从源码构建

需要：
- [WinLibs](https://winlibs.com/) MinGW-w64 x86_64 g++（支持 C++17；已用 16.2.0 msvcrt posix-seh 验证）
- .NET Framework 4.x 自带的 `csc.exe`（`%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\`）

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Build-All.ps1 -Compiler "C:\mingw64\bin\g++.exe"
```

脚本依次构建手势驱动代理（`hand/`）与桌面 SDK 代理（`sdk/`），并运行它们的原生测试（约 2,700 项检查）。最后编译 C# 应用，输出 `app\build\PicoEnhancements.exe`。构建过程不安装任何东西，也不修改系统文件。

安装器 / 控制面板自测需要匹配版本的原始 PICO 文件：

```powershell
app\build\PicoEnhancements.exe --self-test "<原始 driver_pico.dll>" "<原始 ps_pico_connect_external_sdk.dll>" "<短路径输出目录>" ["<旧版 PicoEnhancements.exe，测试升级>"]
```

### 验证新的 PICO 互联版本

新版本默认以兼容模式工作，结构识别的代码在 `app/PeImage.cs`（安装器）和 `sdk/desktop_proxy.cpp` 的 `isSendJsonEventTable`（运行时挂钩）。要把某个版本登记为“已验证”，运行下面的脚本核对它的各项位置，把校验值填回 `app/InstallerCore.cs`（`Payload`）和 `sdk/desktop_proxy.cpp`（`ExpectedHash`），然后重新构建并跑完全部测试：

```powershell
pip install capstone pefile
python -I tools\locate_offsets.py "C:\Program Files\PICO Connect TMP"
```

## 工作原理

```
SteamVR ──► driver_pico.dll（本工具 hand/，代理）──► driver_pico.codex-base.dll（PICO 原版驱动）
                │  IVRDriverInput_003/_004、IVRServerDriverHost、IVRProperties 由代理接管：
                │  · 读取 PICO 上报的手部骨骼，识别手势，生成扳机 / Grip / System 输入
                │  · 屏蔽 PICO 自己模拟的手部按键；实体手柄输入原样转发
                │  · 对手部姿态滤波、下倾，提供射线姿态
PICO 互联 ──► ps_pico_connect_external_sdk.dll（本工具 sdk/，代理）──► 原版 SDK
                   · 在桌面串流启动时改写目标码率
```

| 目录 | 内容 |
|---|---|
| `hand/` | SteamVR 驱动代理：手势识别（`gesture_math.h`、`palm_gesture.h`）、点击防偏移（`click_stabilizer.h`）、姿态滤波（`hand_pose_filter.h`）、射线（`hand_ray_*.h`），以及全部回归测试 |
| `sdk/` | 桌面串流 SDK 代理与码率参数处理、测试 |
| `app/` | C# WinForms 控制面板与事务式安装 / 卸载（校验、备份、回滚、旧版迁移）、PICO 组件结构识别（`PeImage.cs`）、安装器自测 |
| `tools/` | `locate_offsets.py` 版本定位、`hooktest.cpp` SDK 挂钩测试、`make_sums.py` 校验清单 |
| `verification/` | 各版本的构建与核验记录 |

代码中的 `codex-` 前缀（日志标签、配置文件名 `codex-controls.ini`、`driver_pico.codex-base.dll`）是早期版本留下的命名。已安装的用户依赖这些名称升级，所以保留不改。

运行日志位于 `C:\Program Files (x86)\Steam\logs\vrserver.txt`，搜索 `[codex-gestures]` 即可。看到 `IVRDriverInput_004 routed through gesture engine` 表示驱动已接管手部输入。

## 许可

本项目源码以 [MIT 许可](LICENSE) 发布。

第三方组件：OpenVR 头文件，以及测试中使用的 SteamVR 参考手部骨骼数据（`hand/valve_left_reference.h`），版权归 Valve（OpenVR 为 BSD-3-Clause，见 `hand/OPENVR-LICENSE.txt`）；发布的二进制静态链接了 GCC / MinGW-w64 运行库（GCC Runtime Library Exception 等，见 `app/licenses/`）。本仓库不包含任何 PICO 原版文件，安装器只在用户本机修改并备份已安装的 PICO 组件。

PICO 与 PICO 互联是其各自所有者的商标。

---

## English summary

Community add-on for **PICO Connect** PC VR streaming (unofficial; not affiliated with PICO/ByteDance).
- **Hand gestures:** left palm-up pinch-and-hold opens the SteamVR Dashboard; right pinch acts as the trigger, with click stabilisation; a right fist acts as grip.
- **Blocks PICO's native emulation:** PICO's own emulated hand buttons are suppressed so they don't fire by accident.
- **Ray fixes:** adjustable ray tilt, and a VRChat interaction fix.
- **Smoothing and bitrate:** adaptive whole-hand smoothing, plus a custom target bitrate for desktop streaming.

**Turn on hand tracking in PICO Connect first:** all features use PICO's hand-tracking data. The installer backs up PICO's files before changing anything; uninstalling restores them. Verified on PICO Connect 20.6.7; from 1.6.0 other builds install in a compatibility mode that recognises PICO's components by structure instead of a fixed SHA-256. Build with `Build-All.ps1` (MinGW-w64 g++ plus the .NET Framework `csc.exe`). MIT licensed.
