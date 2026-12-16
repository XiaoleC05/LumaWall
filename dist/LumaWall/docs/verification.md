# LumaWall 验收记录

本文件记录最终实现的构建、单元测试、界面自动化和真实订阅库验证。所有结果来自本机 2026-12-17 的实测；数据目录只用于测试，不随发布包提供。

## 测试环境

- 系统：Windows 11 x64（Build 26300），zh-CN，32 GB 内存。
- 显示：单显示器 1920×1080；NVIDIA GeForce RTX 4070 SUPER；NVIDIA 驱动与 D3D11/DX12 可用。
- 工具链：Qt 6.11.0 (MinGW 13.1.0)、CMake 3.30.5、Ninja 1.12.1、GCC 13.1.0。
- WebView2 Runtime：159.0.4402.55；Windows Defender 签名：1.467.26.0。
- 订阅库：Steam app 431960，177 个项目，24.812 GiB；审计只读，未运行壁纸代码。

## 构建与测试

最终发布包由 `scripts\package.ps1` 生成；归档路径与 SHA-256 见发布目录旁的 `dist\SHA256SUMS.txt`（不把归档自身的哈希写进归档内文档，避免循环依赖）。

- `scripts\build.ps1`：CMake Release 配置与编译成功。
- `build\lumawall_tests.exe`：`ALL TESTS PASSED checks=110 failures=0`。
- 核心覆盖：Wallpapers 轮播跳过已阻止项、随机不选中当前项、单张不重复；静态扫描安全/警告/阻止；假 PE 伪装；脚本型壁纸阻断；网页外链与混淆；设置/库/扫描报告 JSON 往返；Steam 项目解析；预览/入口路径穿越拒绝；预设继承基础类型并合并扫描；本地图片/网页文件夹推断。
- 无项目级 clang-format/lint 配置；使用 `-Wall -Wextra` 编译，无项目源码警告（测试文件有一处 `QFile::open` 返回值忽略警告，不影响结果）。

## 界面自动化证据

应用自带以下开发参数，直接调用真实按钮对应的槽函数，截图来自 `window.grab()`，只抓取 LumaWall 窗口：

```powershell
LumaWall.exe --data-dir <dir> [--auto-import] [--auto-key <key>] [--auto-apply] [--auto-defender] [--capture <png>] [--capture-delay <ms>] [--exit-after <ms>]
```

| 验证 | 结果 | 证据 |
| --- | --- | --- |
| 空库初次启动 | 窗口正常显示引导，内存 35 MB 左右 | `docs/screenshots/empty.png` |
| 演示库 7 项（含 3 个真实 Steam 预览与 4 个生成项） | 卡片、徽标、缩略图、搜索与筛选、详情、安全框、操作按钮全部显示 | `docs/screenshots/library.png` |
| 应用场景 `steam:1155728109` | 状态为「桌面播放中」，剩余时间倒计时；安全框绿色；按钮变为「正在桌面播放」；内存 53–54 MB | `docs/screenshots/playing_scene.png` |
| 应用程序类条目 `local:blocked-app` | 安全框红色，显示「已阻止」，应用按钮禁用；toast 提示无法播放；没有启动新的 worker | `docs/screenshots/blocked.png` |
| 选中网页条目 `local:tide` | 安全框琥珀色「需要留意」，提示网页可能联网；仍允许应用 | `docs/screenshots/caution.png` |
| 对 `steam:1155728109` 点击 Defender 复核 | 按钮与脚注显示复核中→完成；`library.json` 中 `defender: clean`；toast 提示通过 | `docs/screenshots/defender.png` |
| 真实订阅一键导入（正式发布包） | 177 项，118 场景 / 56 视频 / 3 网页；173 安全 / 4 留意 / 0 阻止；库与扫描报告已落盘 | 本次测试的 `real-data` 数据；已清理，不随包 |

## 真实桌面与进程验证

1. **桌面嵌入**：应用 `steam:1155728109` 后，Win32 窗口枚举在 `Progman` / `WorkerW` 的子窗口中找到了 `FrameRustWallpaperWindow_1`。该 worker 没有可见的顶层窗口；`--no-tray` 不创建托盘、不注册全局热键。
2. **场景**：`frame-tools` 输出 `Host Mode: RaisedDesktopProgmanChild`，30 FPS，实际渲染 354 帧。界面进程专用工作集 37.6 MB，worker 14.5 MB。
3. **视频**：`青蓝`（1080p H.264 MP4）日志显示 `libmpv 2.7`、`hwdec=d3d11va`、尺寸 1920×1080、25 FPS；未传入 `--unmute`，静音。界面 40.2 MB + worker 101.6 MB。
4. **GIF / 图片**：`流萤森林`、`极光山谷` 走内核内置媒体路径，日志 `built-in zero-DLL media wallpaper running`；界面 40 MB，含 WebView2 子进程的渲染树约 72 MB。
5. **网页**：`潮汐流体` 日志 `Phase 3 web wallpaper running`；界面约 37 MB，worker 与 5 个 WebView2 子进程共约 87 MB。退出后此前列出的 WebView2 子进程 PID 全部不存在。
6. **轮播**：将 `intervalMinutes` 设为 1、`shuffle=false`，`local:aurora` 于 04:39:12 启动；04:40:13 自动停止旧 worker 并启动 `local:forest`（61 秒后），`settings.json.activeKey` 更新为 `local:forest`，退出码 0，无残留 worker。
7. **全屏暂停**：`local:forest` 运行后，用另一个全屏窗口覆盖 4.5 秒；worker 数量由 1 → 0 → 1 自动恢复，日志两次 `START local:forest` 与中间一次干净停止；应用退出码 0，无残留。
8. **退出与清理**：正常停止 worker 日志 `Clean shutdown complete: rendered_frames=...` 与 `EXIT code=0 status=normal`；应用退出后 `frame-tools` 数量为 0。1.5 秒内未响应 `CTRL_BREAK` 的 worker 会被强制结束并重新应用 Windows 桌面壁纸；强制终止 3309112190 的卡慢基础场景后 `FrameRust*` 窗口数为 0。
9. **异常残留检查**：GIF/网页测试后检查对应 worker、WebView2 与 conhost PID，全部不存在。

## 真实订阅库审计结果

- 详情见 [security-audit.md](security-audit.md)。177 项目 / 720 文件 / 26,641,515,356 字节。
- 顶层及 Scene 包内无 exe/dll/scr/bat/cmd/ps1/vbs/lnk/hta/jar；无有效 PE/ELF/Mach-O/OLE/LNK/ZIP；媒体无尾部附加。
- 所有 117 个 `.pkg` 解析成功；51 个场景的 666 段 SceneScript 无网络、命令、动态代码或路径穿越。
- 产品静态规则结果：173 个 `safe`、4 个 `caution`、0 个 `blocked`。4 个 caution 为 3 个网页（884307090、1828698678、3818149086）与 1 个工坊预设（3309112190，基础场景 2902406982）。
- Defender 自定义扫描：1828698678、884307090、3818149086、3309112190、2902406982、1155728109 均退出 0；审计阶段另在临时 EICAR 文件上验证退出 2（检出 Virus:DOS:EICAR_Test_File），样本已删除。
- 没有对 177 项逐一运行 Defender，也没有运行任何壁纸内的 exe/脚本。

## 性能与限制

Private WS 来自 `Win32_PerfRawData_PerfProc_Process.WorkingSetPrivate`（MB）：

| 状态 | 界面 | worker 进程树 | 合计 |
| --- | ---: | ---: | ---: |
| 空库 | 35 | — | 35 |
| 7 项演示库，未播放 | 38–44 | — | 38–44 |
| 场景 1155728109 | 37–39 | 14–15 | 52–54 |
| 视频 3002317425 | 40–42 | 约 102 | 约 142 |
| GIF/图片 | 约 40 | 约 72（WebView2 子进程） | 约 112 |
| 网页 tide | 37–45 | 72–87 | 约 117–124 |

限制：复杂工坊场景的还原度与加载速度由 frame-rust 决定；3309112190 所依赖的 4K 场景实测高 CPU 超过 25 秒且未按 `--seconds 8` 退出，LumaWall 会在 1.5 秒后强制终止并恢复桌面。网页壁纸在 WebView2 中可以访问外网；所有网页壁纸因此标为「需要留意」。未测试多显示器逐屏壁纸、高 DPI 混合缩放、Live2D、开机自启和托盘热键——这些不在本次范围内。
