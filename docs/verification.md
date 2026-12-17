# LumaWall 验收记录

本文件记录构建、单元测试、界面自动化和真实订阅库验证。前文是 1.0.0 首版验收记录及 1.0.1 性能优化复测，文末是 1.1.0 托盘常驻与开机自启动的增量验证；所有结果来自本机 2026-12-17 的实测，数据目录只用于测试，不随发布包提供。

## 测试环境

- 系统：Windows 11 x64（Build 26300），zh-CN，32 GB 内存。
- 显示：单显示器 1920×1080；NVIDIA GeForce RTX 4070 SUPER；NVIDIA 驱动与 D3D11/DX12 可用。
- 工具链：Qt 6.11.0 (MinGW 13.1.0)、CMake 3.30.5、Ninja 1.12.1、GCC 13.1.0。
- WebView2 Runtime：159.0.4402.55；Windows Defender 签名：1.467.26.0。
- 订阅库：Steam app 431960，177 个项目，24.812 GiB；审计只读，未运行壁纸代码。

## 构建与测试

最终发布包由 `scripts\package.ps1` 生成；归档路径与 SHA-256 见发布目录旁的 `dist\SHA256SUMS.txt`（不把归档自身的哈希写进归档内文档，避免循环依赖）。

- `scripts\build.ps1`：CMake Release 配置与编译成功。
- `build\lumawall_tests.exe`：`ALL TESTS PASSED checks=126 failures=0`（1.0.0 为 110 项，1.0.1 为 118 项，1.1.0 新增 8 项自启动/托盘设置断言）。
- 核心覆盖：Wallpapers 轮播跳过已阻止项、随机不选中当前项、单张不重复；静态扫描安全/警告/阻止；假 PE 伪装；脚本型壁纸阻断；网页外链与混淆；设置/库/扫描报告 JSON 往返（含 closeToTray）；Steam 项目解析；Wallpaper Engine 已安装缓存解析与过滤（数字/字符串/路径 ID、损坏缓存）；自启动命令引号/路径与 HKCU Run 临时值写入/删除；预览/入口路径穿越拒绝；预设继承基础类型并合并扫描；本地图片/网页文件夹推断。
- 无项目级 clang-format/lint 配置；使用 `-Wall -Wextra` 编译，无项目源码警告（测试文件有一处 `QFile::open` 返回值忽略警告，不影响结果）。

## 界面自动化证据

应用自带以下开发参数，直接调用真实按钮对应的槽函数，截图来自 `window.grab()`，只抓取 LumaWall 窗口：

```powershell
LumaWall.exe --data-dir <dir> [--auto-import] [--auto-key <key>] [--auto-apply] [--auto-defender] [--auto-search <text>] [--auto-toggle <objectName>] [--auto-quit] [--auto-tray-cycle] [--autostart] [--capture <png>] [--capture-delay <ms>] [--exit-after <ms>] [--bench-ui <json>]
```

| 验证 | 结果 | 证据 |
| --- | --- | --- |
| 空库初次启动 | 窗口正常显示引导，内存 35 MB 左右 | `docs/screenshots/empty.png` |
| 演示库 7 项（含 3 个真实 Steam 预览与 4 个生成项） | 卡片、徽标、缩略图、搜索与筛选、详情、安全框、操作按钮全部显示 | `docs/screenshots/library.png` |
| 应用场景 `steam:1155728109` | 状态为「桌面播放中」，剩余时间倒计时；安全框绿色；按钮变为「正在桌面播放」；内存 53–54 MB | `docs/screenshots/playing_scene.png` |
| 应用程序类条目 `local:blocked-app` | 安全框红色，显示「已阻止」，应用按钮禁用；toast 提示无法播放；没有启动新的 worker | `docs/screenshots/blocked.png` |
| 选中网页条目 `local:tide` | 安全框琥珀色「需要留意」，提示网页可能联网；仍允许应用 | `docs/screenshots/caution.png` |
| 对 `steam:1155728109` 点击 Defender 复核 | 按钮与脚注显示复核中→完成；`library.json` 中 `defender: clean`；toast 提示通过 | `docs/screenshots/defender.png` |
| 真实订阅一键导入（1.0.0 首版） | 177 项，118 场景 / 56 视频 / 3 网页；173 安全 / 4 留意 / 0 阻止；库与扫描报告已落盘 | 首版测试的 `real-data` 数据；已清理，不随包 |
| 真实订阅一键导入（1.0.1，按「已安装」过滤） | 35 项，与 `workshopcache.json` 的已安装集合完全一致；忽略 142 个未安装/其他账号目录；库与扫描报告均 35 项 | 独立临时数据目录；原始 177 项备份保留在测试机 |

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

## 首版（1.0.0）性能参考与限制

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

## 1.0.1 优化复测

完整方法、样本量、限制与复现命令见 [performance.md](performance.md)。核心结果如下（1.0.0 基线由 `fabc9d0` 加相同基准驱动构建，同机交替实测）：

- **界面内存（专用工作集，聚焦窗口 4 轮均值）**：35 项库 43.82→40.48 MB（−7.6%）；177 项库 46.38→43.70 MB（−5.8%）；未聚焦态同向下降约 3 MB。
- **活动场景总内存**：`steam:2964778792` 界面 40→37 MB，渲染 worker 树 35→35 MB，合计 75→72 MB。
- **搜索/筛选（177 项，3 轮均值）**：搜索槽 4.92→2.63 ms，筛选槽 4.58→1.18 ms；含事件循环重绘的均值 13.98→11.16 ms 与 12.40→8.36 ms。
- **内存采样（活动 worker）**：`onMemoryTick` 23.01/11.61→7.17/7.20 ms；倒计时期间 UI CPU 8 秒均值 0.099→0.052 s。
- **Steam 导入**：177→35 项，首次写出库 2261/3168→1397/1428 ms，进程 CPU 1.75/1.88→0.98 s；重复导入现有库仍为 35 项。
- **回归**：118 项单测通过；应用 `steam:2757590678` 成功启动并在退出后清理 worker；`--auto-pause` 停止播放并清理 worker；默认、搜索 `4K`（6/35）、无结果（0/35）、177 项搜索 `天气`（2/177）与活动播放截图检查通过。

本轮未改 `frame-tools.exe`、`libmpv-2.dll` 与渲染参数；视频、图片/GIF、网页壁纸的渲染内存沿用首版记录，未逐类重测。

## 1.1.0 托盘常驻与开机自启动复测

内存方法、同机对照数据与限制见 [performance.md](performance.md) 的「1.1.0 托盘常驻、自启动与按需 UI 复测」；核心验证如下：

- **构建与单测**：Release 构建无新增编译警告；`ALL TESTS PASSED checks=126 failures=0`。
- **开机自启动**：`--auto-toggle autoStartToggle` 经真实 UI 开关槽写入 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\LumaWall`，命令为 `"D:\05_Code\LumaWall\build\LumaWall.exe" --autostart`；再次切换后值被移除；写后校验由应用内 `setAutoStartEnabled` 完成。当前用户最终启动项使用 `dist\LumaWall\LumaWall.exe --autostart`。
- **关闭到托盘**：`closeToTray` 默认 true 并成功持久化往返；点击窗口关闭后进程存活、窗口句柄归零并隐藏到托盘；`closeToTray=false` 时关闭窗口 6 秒内退出且退出码 0；托盘退出路径 `--auto-quit` 退出码 0。
- **单实例唤醒**：关闭到托盘后再次启动同一数据目录，新进程约 222 ms 退出，原进程在 5 秒内重新出现主窗口（句柄非零）；`--autostart` 重复启动约 78–1116 ms 退出，且不会把已隐藏实例弹出窗口。不同 `--data-dir` 拥有独立单实例命名空间，测试互不干扰。
- **隐藏启动与播放**：`--autostart` 不显示主窗口（句柄 0）且进程存活；带活动场景时可启动 `frame-tools` worker；隐藏态 1 分钟自动轮播在 60785 ms 从 `steam:2964778792` 切换到 `steam:3464637529`，日志产生 2 个 worker，退出后无残留。
- **托盘播放连续性**：活动场景播放中关闭窗口到托盘，worker PID 18548 保持不变；再次启动同一数据目录唤醒窗口后仍是同一 worker、界面恢复；`--auto-quit` 退出后 worker 已清理。
- **界面重建恢复**：关闭到托盘前搜索 `4K`（6/35），唤醒后通过 `--auto-tray-cycle` 抓图仍为搜索 `4K`、显示 6/35，筛选芯片、卡片、概览、详情与两个新开关布局正确；`--bench-ui` 重新跑通搜索/筛选/选择（select_runs=8）。
- **内存**：`--autostart` 空闲托盘 PrivateWS 28.2→0.34 MB（PrivateBytes 32.2→6.66 MB）；关闭到托盘（关闭前可见 34.39 MB）→2.77 MB WS（原仅隐藏为 36.92 MB）；隐藏态活动场景 UI 0.58 MB + worker 进程树约 34.5–38.2 MB；隐藏态 8 秒 UI CPU 增量低于 15.6 ms 计时精度；可见空闲窗口 35.8 MB 与对照 35.7 MB 持平。

## 1.1.1 壁纸热切换回归

本轮改造 `EngineManager`：每个请求单独保存 `Worker{process,pid,job,event,timers,tail}`，先启动隐藏的新 worker 并用唯一 `Local\LumaWallWorkerReady.<pid>.<seq>` 手动复位事件等 `frame-tools --ready-event`；事件到达后新窗口已显示，再关闭旧 worker 的独立 Job Object，UI 线程不做 `waitForFinished`。播放/退出仍走 `CTRL_BREAK` 优雅停止；只有原壁纸停止且无替代 worker 时才对 1.5 秒超时 worker 调用 `SPI_SETDESKWALLPAPER`。

- **构建与单测**：`scripts/build.ps1` Release 构建通过；`ALL TESTS PASSED checks=135 failures=0`（新增 9 项 `buildWorkerArguments` 断言：保持 headless/静音/fps 夹取、可选 `--ready-event <name>` 透传）。
- **热切换稳定性**：用 8–16 ms 外部探针枚举 Progman 的 `FrameRustWallpaperWindow_*` 并调用 `SendMessageTimeout(WM_NULL)`，同时新增 `--auto-next-delay` 等待首帧后触发真实「下一张」：

| 切换 | 探针时长 | 最大 UI 往返 | UI 超时采样 | 可见壁纸窗口归零采样 | 过渡期最大窗口数 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Scene→Scene（延迟下一张） | 10.5 s | 42.6 ms（含首次构建 UI） | 0 | 0 | 2（旧 + 隐藏新） |
| Scene→Video（含 350 ms settle） | 8.5 s | 14.9 ms | 0 | 0 | 2 → 1 |
| Scene→Web（含 350 ms settle） | 8.5 s | 17.5 ms | 0 | 0 | 2 → 1 |
| Video→Scene | 8.5 s | 11.2 ms | 0 | 0 | 2 → 1 |
| 60 s 自动轮播（4303 行探针） | 66 s | 16.7 ms | 0 | 0 | 2 → 1 |

探针逐行状态：新进程创建时子窗口为 hidden（旧窗口仍 visible）；`READY` 后新窗口 visible，`RETIRE`/`EXIT` 紧接其后；整个正常切换过程中不存在两个窗口都不可见的采样。首帧事件后旧 worker 被异步终止，没有 `Clean shutdown complete` 的 Drop 刷新；退出时仍可看到 `Clean shutdown complete`、`Stopped ... cleanly` 与 `EXIT code=0 status=normal`。

- **失败回退**：将下一张的 `targetPath` 指向不存在路径后触发切换，新 worker 以 code 1 退出，日志出现 `EXIT ... stopping=no` 且无 `READY`；旧 worker PID 保持可见、探针 0 次可见窗口归零，`settings.json.activeKey` 自动回到旧壁纸 `steam:3469390911`。
- **竞态与退出**：`--auto-next`（850 ms 时首个候选尚未 READY）触发 `SUPERSEDED`，旧隐藏候选被取消、最新候选接管；`--auto-quit`、`--auto-pause`、切换到新壁纸后 `--exit-after` 退出均无 `LumaWall`/`frame-tools` 残余进程，退出码 0。
- **仍未覆盖**：多显示器混合 DPI、应用/Live2D（产品当前拒绝）、Web 页面首绘完成信号的逐帧视觉证明；`--ready-event` 对 Web/Video 仅表示播放器/视图已创建，因此额外保留 350 ms settle，未对每个壁纸逐帧录屏。

## 1.1.2 日期文字兼容与截图闪屏回归

本轮修复 `frame-tools` 上游 v2.1.1 在带 effects 的固定尺寸动态 Text 层上的日期文字换行：`rasterize_text_rgba` 仍以纹理宽度作为行宽，导致 `limitwidth=false` 的作者占位框把运行时日期拆成两行。LumaWall 不修改第三方内核或原壁纸，而是在 `scene-compat/<hash>` 生成副本，仅扩大受影响 Text 层的本地占位框。

- **扫描覆盖**：对已安装 34 项解析 `scene.pkg/scene.json`，命中 8 个 Scene、15 个带日期脚本且 `effects` 非空的固定尺寸 Text 层（如 `inZOI SKY.` 的 Day 400→1248、Date 596→1728；`Ancient Remnants` 的 Date 522→1536）；不含 `getMonth/getDate/getFullYear` 等日期逻辑的 Clock 与无 effects 的文本层不改，原包内 `scene.json` 尺寸保持原值。
- **渲染验证**：`frame-tools render-scene` 修复前 `| F R I D A Y |` 被拆成 `| F R I D` / `A Y |`，`18 DEC 2026` 被拆成两行并叠到时钟上；修复后 `inZOI SKY.` 显示单行 `| F R I D A Y |` / `18 DEC 2026` / `07:27`，`Ancient Remnants` 显示单行 `18 DEC 2026`。日志 `COMPAT` 指向 `scene-compat` 副本，worker 日志确认实际以副本启动。
- **首次兼容准备不阻塞 UI**：首版同步准备时 `WM_NULL` 探针在切换瞬间出现 123.6 ms 往返；改为 `QtConcurrent` 后台解析/解包后重新测量（清空缓存、首次切换至未缓存的 `Ancient Remnants`）624 行采样，最大 UI 往返 **18.5 ms**、超时采样 **0**，新 worker 的 `READY` 仍早于旧 worker `RETIRE`。
- **截图叠加层**：合成的全屏置顶半透明（`WS_EX_LAYERED`）窗口显示 4.2 秒并成功取得前台（进程 PID 匹配）；期间 worker PID 不变，`engine.log` 的 `STOP/EXIT` 行数为 0，界面无暂停/恢复重启。
- **真实全屏仍暂停**：非层叠 `scripts/fullscreen_test_window.ps1` 覆盖屏幕后约 2.3 秒触发 `STOP`→`EXIT`；脚本关闭后出现 `START`→`READY`，退出后无 `LumaWall`/`frame-tools` 残留。
- **单测**：`ALL TESTS PASSED checks=146 failures=0`（新增 11 项 `patchSceneTextWrapping` 断言：日期/星期固定尺寸层扩宽、objects pointsize 解析、effects 保留、Clock/limitwidth=true/无 effects 层不改动、空 scene 与非法 JSON 行为）。
- **限制**：兼容补丁依赖 `scene.pkg` 或直接目录中的 `scene.json`，未覆盖仅存在压缩非标准包的场景；日期文字宽度按 `pointsize*48` 留余量，极长自定义脚本文本仍需按需扩展系数；未对 15 个受影响层逐一做前后视觉截图。
