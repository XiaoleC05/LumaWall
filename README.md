# LumaWall 轻壁

Windows 10/11 的轻量动态壁纸管理器：一个窗口完成本地导入、Steam 已订阅壁纸一键导入、安全检查、定时轮播和桌面播放控制，全程无音频输出。

![LumaWall 主界面](docs/screenshots/library.png)

## 立即运行

1. 双击 `dist\LumaWall\LumaWall.exe`。免安装、不需要管理员权限。
2. 首次打开点击右上角「一键导入 Steam 订阅」，只会导入 Wallpaper Engine 当前账号「已安装」里的工坊壁纸，并自动完成安全检查。
3. 在左侧选壁纸，中间查看预览与安全检查，点击「设为桌面壁纸」。右侧设置轮播间隔、随机顺序和全屏暂停。
4. 「添加本地」可添加图片、GIF、视频、HTML、`.pkg` 或带 `project.json` 的文件夹。
5. 关闭窗口默认只隐藏到系统托盘，壁纸继续播放；右键托盘图标选择「退出 LumaWall」才会结束。右侧控制面板可切换「关闭窗口后留在托盘」和「开机自启动」。

运行要求：Windows 10/11 x64；网页、GIF 与图片壁纸需要系统已安装 WebView2 Runtime（Windows 11 通常自带，Windows 10 可从微软官网获取）；视频由随包的 `libmpv-2.dll` 解码。

用户数据、壁纸库、扫描报告和日志位于 `%LOCALAPPDATA%\LumaWall\`。可用 `--data-dir <目录>` 指定独立数据目录，不会影响正式配置。

![桌面播放状态](docs/screenshots/playing_scene.png)

## 功能

| 能力 | 实际行为 |
| --- | --- |
| 单一窗口 | 左侧壁纸库（搜索、按场景/视频/网页/图片/GIF/已阻止筛选）；中间预览、类型、工坊 ID、体积与安全结果；右侧播放开关、下一张、间隔、随机、全屏暂停与实时内存。没有第二个控制窗口。 |
| 支持的壁纸 | 静态图片（PNG/JPG/JPEG/BMP/WebP）、GIF、视频（MP4/WebM/MKV/MOV/AVI 等由 libmpv 解码）、Wallpaper Engine 场景（`scene.pkg`，含工坊预设的叠加）、网页壁纸（HTML/CSS/JS）。 |
| 阻止的类型 | Wallpaper Engine 的「应用程序」类壁纸（`.exe` 等）一律只导入、检查、列出，不执行，也不能设为壁纸；Live2D、未知类型与未通过静态检查的条目不可应用。 |
| 一键导入 | 读取 Steam 注册表路径与 `steamapps/libraryfolders.vdf`，并读取 Wallpaper Engine 用户缓存 `steamapps/common/wallpaper_engine/bin/workshopcache.json`；只导入当前账号「已安装」列表里 `status=installed` 的 `431960/<id>` 工坊项目，跳过其他账号或未安装的目录。缓存缺失或损坏时回退为全量导入并提示。只读本地内容，不登录 Steam、不调用 Steam Web API、不联网下载。 |
| 轮播 | 间隔 1–1440 分钟，快捷按钮 15 分钟 / 30 分钟 / 1 小时 / 2 小时。应用壁纸后按间隔倒计时；修改间隔后从当前时刻重新计时；关闭自动轮播不计时；手动「下一张」立即切换并重置计时。 |
| 随机与顺序 | 「随机顺序」开启时从所有可播放壁纸里随机选一张（不会重复当前）；关闭后按库中顺序轮播。不可播放或已阻止的壁纸会被跳过。 |
| 全屏暂停 | 检测到其他应用的全屏前台窗口时，结束隐藏渲染进程、释放其内存并暂停倒计时；退出全屏后自动重新启动当前壁纸并接着计时。 |
| 无声音 | 场景、视频、网页全部以静音参数启动：`--mute`、`--volume 0`，WebView2 另带 `--mute-audio`。UI 不提供音量或音频设置。 |
| 本地导入 | 支持多选文件与添加文件夹；读取本地 `project.json` 或按扩展名推断类型。 |
| 托盘常驻 | 默认关闭窗口只隐藏到系统托盘，壁纸继续播放，轮播与全屏暂停照常工作；托盘菜单可「打开 LumaWall」/「退出 LumaWall」。关闭后界面按需销毁并释放物理工作集，再次打开时重建并恢复搜索、筛选与选中项。 |
| 开机自启动 | 控制面板开关写入当前用户 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` 的 `LumaWall` 值，命令为 `"<当前 exe>" --autostart`；登录 Windows 后静默进入托盘并恢复上次壁纸，不弹出窗口。关闭开关会删除该值。 |
| 单实例 | 同一数据目录只运行一个实例；再次双击快捷方式会在约 0.2–0.3 秒内唤醒已有窗口，不会重复创建托盘图标或播放 worker；`--autostart` 的重复请求不会打扰已隐藏的实例。 |
| 持久化 | 设置与壁纸库保存在 `settings.json` / `library.json`；每次导入或复核后更新 `security-report.json`。重新打开会恢复上次使用的壁纸和计时设置。 |
| 安全复核 | 导入时逐项执行离线静态检查；选中条目后可点击「Defender 复核」调用本机 Windows Defender 自定义扫描。不删除文件、不上传内容。 |

## 安全模型

LumaWall 的基本原则是：**先检查再播放，永不执行壁纸目录中的程序**。

| 检查层 | 做什么 | 结果如何影响播放 |
| --- | --- | --- |
| 文件类型 | 识别 `.exe/.dll/.scr/.com/.pif/.msi/.lnk/.bat/.cmd/.ps1/.vbs/.vbe/.wsf/.wsh/.hta/.reg/.ahk/.jar` 等；对脚本和可执行扩展名分类。 | 可执行文件或可自动执行的脚本/快捷方式 → 整张壁纸「已阻止」，不能应用。 |
| 魔数与伪装 | 检查文件头 PE（`MZ` + `e_lfanew` → `PE\0\0`）；对小于 4 MB 的媒体搜索嵌入 PE；符号链接跳过内容读取。 | 伪装成图片的视频/图片扩展名可执行文件 → 已阻止；媒体中嵌入 PE 头 → 需要留意并用 Defender 复核。 |
| 脚本行为 | 扫描 HTML/JS 等脚本文本：编码或隐藏 PowerShell、`WScript.Shell`、远程脚本加载、`certutil`/`bitsadmin`、修改 Defender 排除项、`eval` 搭配解码或大段 Base64、十六进制混淆字符串表等。 | 命中危险调用 → 需要留意；仅命中普通混淆/外链也会提高风险等级。 |
| 网页网络 | 所有网页壁纸都会提示「运行时可以访问网络」；脚本里出现外部 URL 时再单独列出主机。 | 网页壁纸一律为「需要留意」，允许应用；只对可信来源启用。 |
| 工坊预设 | 预设目录与依赖的基础壁纸会一起接受静态检查。 | 预设一律提示兼容性/加载差异风险（需要留意），不会阻止。 |
| Defender 复核 | 按需运行 `MpCmdRun.exe -Scan -ScanType 3 -File <壁纸目录> -DisableRemediation`，退出码 0 = 未发现威胁，2 = 检出威胁。 | 检出威胁 → 已阻止；若正在播放会立即停止并解除当前壁纸。其他错误显示为扫描异常。 |

风险等级的含义：**未发现风险**（绿色，允许应用）；**需要留意**（琥珀色，允许应用，应阅读检查结果后决定）；**已阻止**（红色，应用按钮禁用，播放内核不会被启动）。所有检查都是离线静态规则加可选的本地 Defender，不调用云端接口、不上传壁纸。

需要知道的边界：

- 静态规则与 Defender 都不能证明壁纸绝对无害。
- 场景壁纸的 SceneScript 由第三方渲染内核在独立 worker 进程的 QuickJS 运行时里执行，有时间/内存限制，未暴露文件、网络或命令 API；但它是进程内 JS 沙箱，不是操作系统安全边界。
- 网页壁纸在 WebView2/Chromium 沙箱中运行，不能访问本机命令接口或壁纸目录之外的文件；当前播放内核**无法阻断其向外的网络请求**。LumaWall 因此把所有网页壁纸标为「需要留意」。
- 图片/GIF 在内核的零 DLL 媒体路径中通过 WebView2 容器显示；它们不执行壁纸目录里的程序，但同样需要 WebView2 Runtime。
- 程序类（`.exe`）壁纸直接「已阻止」，LumaWall 不提供放行按钮。

## 已检查的本机订阅库

对 `D:\07_Game\Steam\steamall\steamapps\workshop\content\431960` 的 177 个已订阅项目做了只读审计，全程没有运行壁纸中的任何程序或脚本。详细证据见 [静态安全审计报告](docs/security-audit.md)。

| 项目 | 结果 |
| --- | --- |
| 总量 | 177 个项目 / 720 个文件 / 26,641,515,356 字节（24.812 GiB） |
| 类型 | 场景 118（117 个 Scene + 1 个依赖基础场景的 Preset）、视频 56、网页 3 |
| 直接执行载荷 | 顶层 0 个 exe/dll/scr/bat/cmd/ps1/vbs/lnk/hta/jar 等；全量字节检查未发现有效 PE/ELF/Mach-O/OLE/LNK 文件头 |
| Scene 包 | 117 / 117 个 `scene.pkg` 解析成功；5,322 个包内条目无 `.exe/.dll/.js/.html`。51 个场景含 SceneScript，只导入 `WEColor`/`WEMath` 与引擎 API，无网络/命令/`eval`/动态 import |
| LumaWall 静态检查 | 173 个未发现风险、4 个需要留意、0 个已阻止；全部 177 个可应用 |
| Defender 复核 | 3 个网页、预设 3309112190、其基础场景 2902406982、示例场景 1155728109 均返回 0（未发现威胁）；其余项目只做了静态检查，未逐项跑 Defender |

4 个「需要留意」的工坊 ID：

| 工坊 ID | 类型 | 原因 | 置信度 |
| --- | --- | --- | --- |
| 884307090 | 网页 | 运行期向天气站点发起外联，返回字段直接拼入 `innerHTML`；包含休眠的远程脚本/`eval` 能力；另有 `.idea` 残留与零字节媒体。未发现窃密、命令执行或持久化载荷。 | 中高 |
| 1828698678 | 网页 | 脚本高度混淆（至少 200 个十六进制转义 + `eval`），静态还原后访问维基百科 REST 接口并把远程 HTML 放入 `srcdoc` 渲染；未发现命令执行或数据回传。 | 中 |
| 3818149086 | 网页 | 大段 Base64 数据与 Spine 运行时中的 `eval` 被规则命中；静态复核确认 Base64 是本地 PNG，`fetch` 只加载本地资源，无外链。主要因为网页运行时可能联网而保留提醒。 | 中 |
| 3309112190 | 工坊预设 | 依赖基础场景 2902406982。预设本身只有配置/预览；但基础场景为 4K、155 段脚本、55 遍效果，实测加载很慢，不适合作为轻量首选。 | 高 |

对 884307090、1828698678、3818149086 的 Defender 自定义扫描均为 0；Defender 在临时 EICAR 文本上验证可正确返回 2（审计过程记录，样本已删除）。应用内也可以对任意单个壁纸再点「Defender 复核」。

## 内存与性能实测

测试环境：Windows 11 x64、1920×1080、NVIDIA GeForce RTX 4070 SUPER、32 GB 内存，Release 构建。下表是 1.0.1 与 1.0.0（提交 `fabc9d0`）同机交替实测；完整方法、样本数与复现步骤见 [性能复测](docs/performance.md)。

| 场景 | 1.0.0 | 1.0.1 | 变化 |
| --- | ---: | ---: | ---: |
| 35 项已安装壁纸库（未播放，聚焦窗口） | 界面 43.82 MB | 界面 40.48 MB | −3.34 MB（−7.6%） |
| 177 项旧工坊库（未播放，聚焦窗口） | 界面 46.38 MB | 界面 43.70 MB | −2.68 MB（−5.8%） |
| 活动场景 2964778792（播放中） | 界面 40 + 渲染 35 = 75 MB | 界面 37 + 渲染 35 = 72 MB | 界面 −3 MB |

界面列为专用工作集（`WorkingSetPrivateSize`）：未播放两行为 4 轮均值，活动场景行为界面实时读数（整数 MB）单次截图；渲染为 worker 进程树。1.0.1 没有改渲染内核。

| 交互 / 效率指标 | 1.0.0 | 1.0.1 | 变化 |
| --- | ---: | ---: | ---: |
| 177 项库：搜索槽（每次查询） | 4.92 ms | 2.63 ms | −47% |
| 177 项库：筛选槽（每次切换） | 4.58 ms | 1.18 ms | −74% |
| 活动 worker：内存读数 onMemoryTick | 11.6–23.0 ms | 7.2 ms | 最多约 3.2× |
| 活动场景 + 倒计时：界面 CPU / 8 秒 | 0.099 s | 0.052 s | −47% |
| Steam 一键导入：写库耗时 / 项目数 | 2.26–3.17 s / 177 项 | 1.40–1.43 s / 35 项 | −38%～−55% |

搜索/筛选的槽耗时由 `--bench-ui` 测得；含事件循环重绘的端到端均值同样下降（177 项搜索 13.98→11.16 ms、筛选 12.40→8.36 ms）。导入实测以 `workshopcache.json` 的 35 个已安装项为准，进程 CPU 1.75–1.88 s→0.98 s。视频、图片、网页壁纸的渲染内存沿用 1.0.0 记录（界面约 40 MB、渲染约 72–102 MB），本次未改渲染内核，也未逐项重测。旧版“177 项导入加全部静态检查 2.8 秒”属于首版审计场景，1.0.1 的导入范围已改为当前账号已安装的 35 项。

**1.1.0 托盘常驻续优化（同机实测）**

| 场景 | 预构建 UI 仅隐藏（`37fe9b0`） | 1.1.0 | 变化 |
| --- | ---: | ---: | ---: |
| `--autostart` 空闲托盘（PrivateWS / PrivateBytes） | 28.2 / 32.2 MB | 0.34 / 6.66 MB | PrivateWS −98.8% |
| `--autostart` 活动场景的 UI 进程 | 28.2 / 32.4 MB | 0.58 / 6.15 MB | PrivateWS −97.9%，worker 保持不变 |
| 关闭窗口到托盘（关闭前可见 34.4 MB） | 36.9 / 41.3 MB | 2.77 / 37.44 MB | PrivateWS −92.5% |
| 可见空闲窗口（新增两个开关后） | 35.7 / 40.3 MB | 35.8 / 40.4 MB | 持平 |

托盘化通过「界面从未构建」或「关闭时销毁整个 centralWidget 并清空 QPixmapCache」实现；销毁后调用 `SetProcessWorkingSetSize(-1,-1)` 把物理页交还系统，所以 PrivateWS 大幅下降。Windows 堆会保留已释放的私有提交，关闭到托盘的 PrivateBytes 仍约 37 MB（空闲页可被换出）；重新打开界面时再按需复用。隐藏态 UI 进程 8 秒 CPU 增量低于计时精度，活动场景仍在后台静音渲染。完整方法、回归细节见 [性能复测](docs/performance.md)。

壁纸切换不会先关闭当前壁纸：新 worker 带着每次独立的 `--ready-event` 隐藏启动，首帧就绪并显示后才退役旧 worker，旧画面全程留在 Progman 的嵌入层里；视频、网页与图片在事件后再保留 350 ms 让首帧落盘。退役旧 worker、发布新 worker 和 UI 更新都不阻塞 Qt 事件循环。每个 worker 使用独立 Job Object，替换旧 worker 时关闭它的 Job 即可静默回收旧进程与 WebView2 子进程，不调用 `SPI_SETDESKWALLPAPER`。启动失败、提前退出或首帧超时只淘汰候选，原壁纸与 `activeKey` 保持不变。

停止播放或退出时仍走 `CTRL_BREAK` 让 worker 自行恢复桌面；1.5 秒未退出则强制结束其 Job Object，并且仅在没有任何替代 worker 时重新应用 Windows 桌面壁纸。Job Object 带 `KILL_ON_JOB_CLOSE`，主程序崩溃也不会留下播放进程或 WebView2 子进程。

日期/年月 Scene 兼容：带 effects 的固定尺寸动态 Text 层会在首次播放前解析 `scene.json`，仅对 `limitwidth!=true` 且脚本含日期逻辑的层扩宽本地占位 box，生成缓存在数据目录 `scene-compat/` 的副本并交给 worker，原工坊文件不修改；解析、解包与缓存写入在后台线程执行，不阻塞界面。全屏暂停会忽略透明/非激活/分层的截图叠加层和常见截图工具窗口，并要求全屏连续保持 3 个 750 ms tick（约 2 秒）才暂停，截图或快速切换窗口不再停止 worker 导致 Windows 壁纸闪现。

## 文件与构建

| 路径 | 用途 |
| --- | --- |
| `dist\LumaWall\LumaWall.exe` | 可直接运行的便携版入口 |
| `dist\LumaWall\engine\` | 隐藏播放内核 `frame-tools.exe` 与 `libmpv-2.dll` |
| `src\core\` | 数据模型、设置持久化、Steam/VDF 导入、静态安全检查、Defender 桥接、轮播选择 |
| `src\app\` | Qt Widgets 单窗口 UI、后台播放进程管理、内存/全屏检测 |
| `tests\test_main.cpp` | 核心单元测试（146 个断言检查） |
| `scripts\build.ps1` / `scripts\package.ps1` | 构建、测试、部署 Qt 运行时并打包 ZIP |
| `docs\security-audit.md` | 177 项订阅的详细只读审计 |
| `docs\research-renderer.md` | 两个候选渲染内核的实测对比与安全/许可评估 |
| `docs\performance.md` | 1.0.1 内存/交互 A/B 与 1.1.0 托盘常驻复测方法、结果与限制 |
| `docs\screenshots\` | 本机运行截图 |
| `third_party\frame-rust\` | 固定版本内核、许可证正文与来源哈希 |

从源码重建（需要 CMake、Ninja、MinGW 13.1、Qt 6.11；本机分别位于 `D:\01_DevTools\QT\Tools` 与 `D:\01_DevTools\QT\6.11.0\mingw_64`，脚本可用环境变量 `LUMAWALL_QT_TOOLS`、`LUMAWALL_QT_PREFIX` 覆盖）：

```powershell
pwsh -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1
build\lumawall_tests.exe
pwsh -NoProfile -ExecutionPolicy Bypass -File scripts\package.ps1 -SkipBuild
```

`package.ps1` 会重建 `dist\LumaWall` 并生成 `dist\LumaWall-1.1.2-win64.zip` 与哈希。界面截图和自动化验收可以用 `LumaWall.exe` 的开发参数复现：`--data-dir <目录>`、`--auto-import`、`--auto-key <key>`、`--auto-apply`、`--auto-defender`、`--auto-next`、`--auto-next-delay <ms>`、`--auto-search <text>`、`--auto-toggle <objectName>`、`--auto-quit`、`--auto-tray-cycle`、`--capture <png>`、`--bench-ui <json>`；另有 `--autostart`/`--tray` 静默进托盘。这些参数只调用与真实按钮相同的槽函数，不会绕过安全检查。`--auto-next-delay` 用于把「下一张」推迟到当前壁纸已出首帧之后，便于自动化验证真实热切换。

## 已验证与未覆盖

已在本机实际验证：

- 146 个单元断言全部通过：遮挡/跳过规则、顺序与随机轮播、间隔换算、设置与壁纸库往返（含 closeToTray）、Steam 项目解析、Wallpaper Engine 已安装缓存解析与过滤、自启动命令与 HKCU Run 临时值往返、路径穿越拒绝、预设依赖、伪装 PE、脚本阻断、网页警告、worker 启动参数与 `--ready-event` 透传、日期 Scene Text 层宽补丁等。
- 通过自动化驱动真实界面完成：空库引导、演示库 7 项渲染、177 项首版订阅导入与 1.0.1 按「已安装」导入 35 项、应用场景、视频、GIF、网页、阻止程序类条目、Defender 复核通过；1.0.1 回归覆盖重新导入、应用、暂停与 worker 清理。
- 1.1.0 回归：UI 开关写入并移除 HKCU Run 启动项；`closeToTray=false` 关闭窗口正常退出；关闭到托盘后进程存活且二次启动 0.2–0.3 秒唤醒；托盘态可恢复活动场景 worker；隐藏态 1 分钟自动轮播成功切换；关闭到托盘时活动 worker 保持同一 PID，`--auto-quit` 退出后 worker 清理；重新打开后搜索 `4K` 仍为 6/35。
- 真实桌面嵌入：worker 窗口 `FrameRustWallpaperWindow_1` 出现在 `Progman`/`WorkerW` 的 `SHELLDLL_DefView` 之后，没有可见的顶层播放窗口。
- 轮播：将间隔设为 1 分钟后应用「极光山谷」，61 秒后自动切到下一项「流萤森林」，`settings.json` 的 `activeKey` 与日志均更新，退出码 0。
- 全屏暂停：用另一个全屏窗口覆盖屏幕，2.5 秒内 worker 从 1 个变为 0 个；全屏关闭后 worker 自动恢复，应用退出后无残留。
- 热切换（1.1.1）：8–16 ms 采样 Progman 下可嵌入的 `FrameRustWallpaperWindow_*` 与主窗口 `WM_NULL` 响应，Scene→Scene、Scene→Video、Scene→Web、Video→Scene 与 60 秒自动轮播期间可见壁纸窗口从未归零，`uiTimeoutSamples=0`，切换阶段 UI 往返延迟低于 20 ms；候选路径无效时旧壁纸、旧 PID 与 `activeKey` 保持不变，无残留 worker。
- 正常停止或退出时 worker 日志出现 `Clean shutdown complete`、`Stopped ... cleanly` 与 `EXIT code=0 status=normal`；被替换的旧 worker 通过独立 Job 异步退役（`RETIRE`/`EXIT stopping=yes`），不触发桌面重绘，也没有残留 `frame-tools` 或 WebView2 子进程；模拟强制结束时 `FrameRust*` 窗口数为 0。
- 日期 Scene 兼容（1.1.2）：对已安装 34 项扫描得到 8 个 Scene、15 个受影响的日期/年月 Text 层；`inZOI SKY.` 与 `Ancient Remnants 21:9 w lofi` 经 `render-scene` 复测，星期与日期年份恢复单行；经真实 LumaWall 启动日志确认使用 `scene-compat` 副本，首次解包+打补丁在后台线程完成，UI 探针最大往返 18.5 ms、超时 0。
- 截图叠加层（1.1.2）：4.2 秒置顶半透明截图样式全屏窗成为前台时，worker PID 保持不变且日志无 `STOP`；普通非层叠全屏测试窗口仍触发 `STOP`→`EXIT`，关闭后 `START`→`READY`。
- Defender 界面复核 1155728109 返回未发现威胁，并写入 `library.json` 的 `defender: clean`。

未覆盖或已知限制：

- 177 项全部做了文件级静态审计，但只抽样播放了场景、视频、GIF、网页、预设等代表项；没有逐张观看全部 177 项。
- 复杂场景的还原度与加载速度取决于第三方 frame-rust 内核。4K、多脚本、多效果场景可能跳过图层、与 Wallpaper Engine 画面存在差异，甚至加载很慢；遇到无响应的壁纸点「下一张」，或从托盘菜单「退出 LumaWall」，程序会强制回收 worker、恢复 Windows 壁纸。
- 3309112190 这个预设依赖的 4K 基础场景在本机实测持续高 CPU 运行超过 25 秒，`--seconds 8` 也未按预期退出；程序会在停止时等待 1.5 秒后强制终止它。它仍可尝试播放，但不建议在轻量场景使用。
- 未实现多显示器独立壁纸、锁屏壁纸、托盘全局热键、播放列表编辑、壁纸商店在线下载或 Live2D；这些是有意省略的范围。
- 所有本机订阅视频为 MP4；其它编码/容器的视频依赖随包 libmpv 的解码支持，未逐格式测试。
- 模板里的 `添加本地文件/文件夹` 原生对话框没有做自动化点击测试；其背后的导入与安全检查路径由单元测试覆盖。

## 第三方与许可

播放内核来自开源项目 [frame-rust](https://github.com/aliumutidiz/frame-rust) v2.1.1（MIT OR Apache-2.0），使用固定 tag 的官方 portable 发布包并核对了 SHA-256；随包的 `libmpv-2.dll` 为 LGPL-2.1-or-later，Symphonia 为 MPL-2.0。本项目不包含 frame-rust 的管理器 `frame-rust.exe`，只用其隐藏 worker `frame-tools.exe`。

完整的版本、哈希、许可证全文、可替换 DLL 的说明在 `dist\LumaWall\licenses\frame-rust\ORIGIN.md`、`third_party\frame-rust\`。两个 PE 均未做 Authenticode 签名；如组织策略只允许签名二进制，请从上游源码自行构建 `frame-tools.exe` 并替换 `engine` 目录中的同名文件。

LumaWall 自身没有联网代码、遥测、自动更新或安装器；它只在本机读写数据目录、Steam 壁纸目录和资源管理器位置。
