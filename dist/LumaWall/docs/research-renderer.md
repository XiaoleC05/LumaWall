# 渲染后端评估：frame-rust v2.1.1 与 webwallgl 3.3.0

结论：把 `frame-tools.exe` 作为隐藏的独立桌面壁纸工作进程，是本机低内存目标下唯一合适的方案；`webwallgl` 3.3.0 能离线渲染 `scene.pkg`，但即使去掉脚本，运行一个 3.26 MB 的 sample 也要约 544 MB 进程工作集（WS），不适合作为默认后端。

## 结论摘要

| 项目 | frame-rust v2.1.1 原生 worker | webwallgl 3.3.0 + WebView2 |
| --- | --- | --- |
| 形态 | Rust 原生 DX12 渲染；`frame-tools.exe` 可单独运行 | 浏览器 WebGL2 JS 库，必须寄生在 Chromium/WebView2 宿主 |
| 1080p、30 fps 轻量场景实测 | WS 24–30 MB；Private WS 15–21 MB；Commit 223–239 MB | 总 WS 539–548 MB；总 Private WS 166–175 MB；总 Commit 373–417 MB |
| 1080p 较重场景实测 | WS 71–74 MB；Private WS 55–58 MB；Commit 491–603 MB | 总 WS 657–727 MB；总 Private WS 253–322 MB；总 Commit 904–1000 MB |
| 离线加载本地 `scene.pkg` | 直接命令行传目录、Workshop ID 或 `.pkg` | 支持；用 `bytesSource(ArrayBuffer, projectObject, key)` |
| 单界面/隐藏 UI | `--no-tray` 后无托盘、无可见顶层窗口、无热键；只有隐藏观察窗口和嵌入桌面的壁纸子窗口 | 库本身无 UI；宿主 WebView2 可以隐藏，但进程树常驻 Chromium |
| 引入的新运行时 | 场景不需要 WebView2；视频需要约 103 MB 的 `libmpv-2.dll` | 必须安装 WebView2 Runtime；本机为 159.0.4402.55 |
| 安全边界 | SceneScript 在进程内 QuickJS 运行：32 MiB 堆、512 KiB 栈、50 ms/次调用；无命令行关闭开关 | `scripts:false` 可关闭场景脚本；开启时官方声明沙箱并非安全边界；WebView2 页面可访问外网 |
| 许可 | MIT OR Apache-2.0；第三方通知不完整，随包 `libmpv` 为 LGPL-2.1-or-later | 包为 MIT；global bundle 打包了 MPL-2.0 的 mediabunny，但包内没有其许可证或通知 |

## 测试环境与样本

- 系统：Windows 10.0.26300 x64，32 GB 内存，zh-CN 系统区域/UI 文化，会话 1 可交互。
- 显示：单显示器 1920×1080 @ 96 DPI；显卡报告为 NVIDIA GeForce RTX 4070 SUPER；原生场景走 DX12，`render-scene` 有一次选择 Vulkan 回退。
- 浏览器运行时：`C:/Program Files (x86)/Microsoft/EdgeWebView/Application/159.0.4402.55`；UA 为 Edge 159 / Chromium 159。
- 样本：全部来自本机 Workshop 431960，只做读取和临时目录复制，没有运行其中的 exe 或脚本。轻量样本 1959836574（3,258,010 B `scene.pkg`，12 层，11 组粒子）；较重样本 3413921910（29,488,333 B，3840×2160）。其余 webwallgl 样本为 1355236618、3418185490、2169968659、3388158617。所有样本只用数字 ID 标识。
- 临时产物目录：`%TEMP%\wp-render-research-20261217`。

## frame-rust v2.1.1

**获取与完整性。** 资产名 `frame-rust-v2.1.1-win64-portable.zip`，53,243,840 B。SHA-256 为 `db5d144b9b88aaa6efd5248cba1b044b2d4dd85e9ae2294d17c94d950fba4b4d`，与 GitHub Release API 的 digest 及官方 `SHA256SUMS.txt` 一致。本机直连 `release-assets.githubusercontent.com` 超时，zip 与校验文件经 `ghproxy.net` 镜像取得，随后在本地独立计算哈希。

zip 内只有 6 个文件：

| 文件 | 大小 | 说明 |
| --- | ---: | --- |
| `frame-rust.exe` | 5,003,264 B | 自带管理器 UI，Worker 方案不需要 |
| `bin/frame-tools.exe` | 18,495,488 B | 渲染 CLI + 桌面宿主，版本资源为空 |
| `bin/libmpv-2.dll` | 102,971,904 B | mpv `v0.42.0-282-g9880c3f7a`，动态加载 |
| `LICENSE-APACHE` | 10,126 B | Apache-2.0 正文 |
| `LICENSE-MIT` | 1,101 B | MIT 正文，Copyright (c) 2026 frame-rust Contributors |
| `THIRD_PARTY_NOTICES.txt` | 2,523 B | 第三方说明 |

三个 PE 的 Authenticode 状态均为 `NotSigned`。源码 tag `v2.1.1` 对应 commit `ddd0806ec33dfe6734740dc4bb8fff920ed1b7a6`。

**依赖。** 解析 `frame-tools.exe` 的 PE 导入表，全部为 Windows 系统/UCRT 组件（如 KERNEL32、USER32、GDI32、DWMAPI、combase、mfplat、mfreadwrite、mmdevapi 等；winhttp 出现在 frame-rust.exe，不在 frame-tools.exe），没有 VCRUNTIME、WebView2Loader 或其它随包 DLL；`frame-tools.exe` 的导入表也没有 `libmpv-2.dll`，它是运行时 `LoadLibrary`。`libmpv-2.dll` 的导入项为系统 DLL、UCRT 及 `vulkan-1.dll` 等系统可选组件。

**最小运行组合。** 把 `frame-tools.exe` 单独复制到 `%TEMP%\...\minimal-worker`，目录内仅此 1 个文件：`render-scene` 与真实桌面 `run-wallpaper` 都成功。对纯场景，本机不需要 `frame-rust.exe`、`libmpv-2.dll` 或任何额外 DLL。视频解码需要 `libmpv-2.dll`。DLL 查找顺序（`video/src/mpv_ffi.rs`）为：`--mpv-dll`、环境变量 `FRAME_MPV_DLL`、exe 同目录、exe 同目录的 `bin\`、`third_party/mpv/`、当前目录和 `PATH`。因此沿用 `bin\frame-tools.exe` + `bin\libmpv-2.dll` 布局即可。

**命令行实测。** 顶层 `frame-tools.exe --help` 退出码 0；`list-library --help` 会忽略 `--help` 并直接列库；`run-wallpaper --help` 会把 `--help` 当查询并报无壁纸；`render-scene --help` 返回用法帮助且退出码 1。

```powershell
# 1. 列库：退出 0；扫描 2 个 root，195 条 = Scene 133 / Video 56 / Web 5 / Application 0
bin\frame-tools.exe list-library
# 其中 Workshop 177 条（Scene 117 / Video 56 / Web 3 / Preset 1），WE Preset 18 条（Scene 16 / Web 2），Warnings 0

# 2. 离屏渲染：退出 0；实际参数与输出
bin\frame-tools.exe render-scene "<scene-dir>" --out "<out.png>" --size 960x540 --time 1.0
# 输出 1,002,686 B，PNG 签名有效，960x540；GPU Vulkan；Layers rendered=12, skipped=0；
# load=127.9 ms, render+save=5.5 ms；SHA-256 6fab1437032692c50779f669534603456b89b74b53d720debbf3ea6d71f6b391

# 3. 真实桌面嵌入（不是 --synthetic）：退出 0，150 帧 / 5.07 s
bin\frame-tools.exe run-wallpaper 1959836574 --fps 30 --no-pause --no-tray --seconds 5

# 4. 中文 + 空格路径：复制样本到临时目录后，离屏与真实桌面均退出 0
bin\frame-tools.exe render-scene "%TEMP%\wp-render-research-20261217\中文 路径 样本\森林 场景" --out "%TEMP%\wp-render-research-20261217\中文 路径 样本\渲染 输出\测试 结果.png" --size 960x540 --time 1.0
bin\frame-tools.exe run-wallpaper "%TEMP%\wp-render-research-20261217\中文 路径 样本\森林 场景" --fps 30 --no-pause --no-tray --seconds 3
# 渲染输出 PNG 960x540 有效；真实桌面 90 帧 / 3.05 s，正常退出 0
```

`run-wallpaper` 的可用查询是 Workshop ID、已发现标题、目录路径或已保存配置。`--help` 不会显示帮助。`--seconds N` 只是计时自动退出，省略后持续运行到 Ctrl-C 或终止。常用转发选项（源码 `crates/tools/src/phase5.rs:419–443`）：`--fps N`、`--mute`、`--volume`、`--monitor`、`--ready-event <name>`、`--no-pause`、`--no-tray`、`--synthetic`、`--devtools`、`--span`。`--save` 会写设置文件，测试中没有使用。

**真实桌面宿主。** 在本机 `RaisedDesktopProgmanChild` 模式下：

- 嵌入窗口：一个 `FrameRustWallpaperWindow_1`，样式 `WS_CHILD | WS_VISIBLE | ...`，父窗口 `Progman`，位于 `SHELLDLL_DefView` 正后方；扩展样式包含 `WS_EX_NOACTIVATE`、`WS_EX_TOOLWINDOW`、`WS_EX_NOREDIRECTIONBITMAP`。它没有任务栏按钮，不抢焦点。
- 另一个 `FrameRustObserverWindow_1` 是隐藏的顶层工具窗口（`Visible=False`）；进程还有系统 IME 隐藏窗口。没有可见的顶层窗口、没有菜单或对话框。
- `--no-tray` 仅跳过 `SystemTrayIcon`；没有托盘图标，没有 `RegisterHotKey` 调用。整个源码中 `RegisterHotKey` 只出现在 `crates/ui/src/hotkeys.rs`，属于 `frame-rust.exe`，不在 `frame-tools` 链接路径。实测 Worker 存活期间，外部进程可以成功注册 Ctrl+Alt+P、Ctrl+Alt+M、Ctrl+Alt+N，进一步确认 Worker 没有占用这些热键。
- `--ready-event <name>`：实测首帧后 560 ms 发出命名事件，此时 Worker 仍存活；之后 `--seconds 4` 自然退出 0，共 120 帧 / 4.05 s。源码中窗口初始隐藏，首帧成功呈现后 `reveal_windows()` 再 `SetEvent`，可用于无缝切换旧 Worker。
- 不要使用 `--devtools`；该选项会启用 WebView2 调试、右键菜单与浏览器快捷键。

**终止与桌面恢复。** 直接调用 `Process.Kill()`（Windows 上等价于 `QProcess::kill` 的强制终止路径），样本 1959836574 在运行约 7.5 s 后被终止：退出码 -1、进程不存活；等待 2.5 s 后，系统中 `FrameRust*` 窗口数为 0，隐藏观察窗口、嵌入窗口全部消失；`Progman`、`SHELLDLL_DefView` 与其它 Explorer/WorkerW 窗口仍在；桌面壁纸注册表保持原值（Spotlight 图片、Style 10、Tile 0）。正常 `--seconds` 退出则打印 `Clean shutdown complete: rendered_frames=150, paused_ticks=0, elapsed=5.07s`，无残留窗口，无残留 WebView2 进程。恢复判定使用 Win32 窗口树与注册表，不使用全屏截图。

**实际内存。** 单位 MB；Private WS 来自 `Win32_PerfRawData_PerfProc_Process.WorkingSetPrivate`，Commit 为进程 `PrivateMemorySize64`，Peak WS 为 `PeakWorkingSet64`。原生模式只有一个 `frame-tools.exe` 进程。

| 场景/运行 | 采样稳定值 WS | Private WS | Commit | Peak WS | 帧率/结果 |
| --- | ---: | ---: | ---: | ---: | --- |
| 1959836574，真实桌面，约 7.5 s 后硬杀 | 24.8–29.8 | 15.7–20.6 | 223–239 | 265.9 | 30 fps 目标，启动到窗口约 1.2 s |
| 1959836574，真实桌面，`--seconds 5` 正常退出 | 23.6–24.3 | 14.5–15.3 | 228–235 | 255.1 | 150 帧 / 5.07 s = 29.6 fps；退出 0 |
| 1959836574，中文路径副本，`--seconds 3` | 24.8 | 15.8 | 225.5 | — | 90 帧 / 3.05 s = 29.5 fps；退出 0 |
| 3413921910，较重场景，`--seconds 8` 正常退出 | 71–74（启动瞬间 320） | 55–58 | 491–603 | 566.2 | 240 帧 / 8.09 s = 29.7 fps；退出 0 |

较重样本的原生渲染报告：`ortho=3840x2160, layers=35 (skipped=10), effects=9 (12 passes), particles=5, texts=3, scripts=3, sounds=1, bc_tex=24, uncomp_tex=17, we_shaders=37`。稳定后 WS 比轻量样本高约 2.5 倍，但仍远低于 WebView2 方案。输出报告 `skipped=10` 是兼容性风险信号，说明不能承诺所有工坊场景都能完整还原。

**SceneScript 边界。** 源码 `crates/script/src/lib.rs` 显示：每个场景一个 QuickJS-NG `Runtime` + `Context`，硬编码 `SCRIPT_MEMORY_LIMIT_BYTES=32 MiB`、`SCRIPT_STACK_LIMIT_BYTES=512 KiB`、`SCRIPT_CALL_TIMEOUT_MS=50 ms`，通过 interrupt handler 限制每次调用。Preamble 只提供 WE 的数学、属性、场景图层、音频缓冲、`setTimeout`/`setInterval`、内存态 `localStorage` 等 shim；没有向脚本暴露文件系统、网络、进程或 `require` 宿主 API。Script 源中的 `import` 由预处理器转成闭包工厂，不走 QuickJS 模块加载器。

它在 Worker 进程内运行，属于“有内存/栈/时间上限的进程内 JS 沙箱”，不是 OS 安全边界。`frame-tools` 没有 `--no-scripts`、配置开关或环境变量可关闭场景脚本；`SceneScriptEngine::new` 在加载带脚本的场景时无条件初始化（`scene_renderer.rs:7258`）。若必须禁用脚本，只能由上层拒绝带脚本的场景或改源码。

**WebView2 与外网。** `run-wallpaper` 对 Web 类型转发到 `run-web`。`crates/web/src/host.rs` 使用 wry 0.58.2 + webview2-com 0.39.1，自定义协议为 `https://frame.localhost/...`，只做本地根目录静态映射并拒绝 `..`。浏览器启动参数增加了 `--disable-background-networking`、`--disable-component-update`、`--disable-sync` 等，但没有网络白名单、域名解析封锁或 `WebResourceRequested` 过滤器；命令行也没有断网开关，`--devtools` 仅开关调试能力。

实测（`run-web` 加载临时探测页）：页面 `origin=https://frame.localhost`；`fetch('http://127.0.0.1:18765/ping')` 返回 200；`fetch('https://example.com/', {mode:'no-cors'})` 完成并返回 opaque 响应，耗时约 1.4 s。结论：Web 壁纸页面可以访问外网。若支持不可信 Web 壁纸，必须在自研 WebView2 宿主里拦截请求，或接受由网络策略阻断；当前 `frame-tools` CLI 无法限制。

**WebView2Loader。** zip 内没有 `WebView2Loader.dll`；`frame-tools.exe` 与 `frame-rust.exe` 的 PE 导入表都没有该 DLL，也没有 delay-load 导入项；wry 0.58.2 / webview2-com 0.39.1 组合下 loader 为静态链接进 exe。WebView2 Runtime 仍是独立的系统依赖：本机已安装 159.0.4402.55，`run-web` 才可运行；干净 Windows 10 需引导安装 Evergreen Runtime。

**许可证。** `LICENSE-MIT` 与 `LICENSE-APACHE` 正文齐全，包内声明 dual-license。`THIRD_PARTY_NOTICES.txt` 说明：`bin/libmpv-2.dll` 为 LGPL-2.1-or-later、以 `-Dgpl=false` 构建、可替换、可用 `FRAME_MPV_DLL` 指定，并给出 mpv/FFmpeg/zhongfly 的链接；Symphonia 为 MPL-2.0；其余 Rust crates 为宽松许可。

缺口：没有附 LGPL-2.1 全文和随包 libmpv 的对应源码/构建脚本副本；没有附 Symphonia 的 MPL-2.0 文本来满足通知义务；没有逐 crate 许可清单。若分发含 `libmpv-2.dll` 的包，需要补齐 LGPL 合规材料并保持动态链接可替换；若只分发纯场景所需的 `frame-tools.exe`，可不带 libmpv，但仍需处理 Worker 内 MPL 组件与其它静态依赖的归属。以上为工程评估，不构成法律意见。

**其它风险。** 仓库 2026-12-13 创建，v2.1.1 发布于 2026-12-16；查询时 17 star、0 fork、0 open issue。二进制未签名，新项目 API/行为可能变化。建议固定版本和 SHA-256、将二进制放入自有发布物，并对实际启用的工坊场景做人工回归。

## webwallgl 3.3.0

**包与依赖。** npm tarball `webwallgl-3.3.0.tgz`，972,190 B；解包 2,856,566 B；shasum `a79d10b93fcfc80ae378f109a13434d73df76685`；npm 元数据带 GitHub Actions trusted publishing 与 SLSA provenance，gitHead `e99e675333cf2ab02b8b05634e83051f7e69172a`。包内文件：

- `webwallgl.global.min.js` 1,133,421 B：UMD，挂到 `window.WebWallGL`，已内含 mediabunny，可直接 `<script src>` 离线使用。
- `webwallgl.mjs` 1,448,227 B：ESM，第一行 `import { ... } from "mediabunny"`；使用它需要同时安装/打包 mediabunny。
- `webwallgl.d.ts` 3,362 B、`types.d.ts` 64,758 B、`README.md` 7,862 B、`LICENSE`（MIT，Copyright (c) 2026 oneincase）、`package.json`，以及两张捐赠二维码 PNG（非运行必需）。
- 唯一 npm 依赖 `mediabunny@^1.56.0`：MPL-2.0，1.56.0 元数据 unpackedSize 10,551,118 B。

仓库 2026-09-04 创建，查询时 29 star、12 fork、2 open issue；npm 3.3.0 于 2026-12-15 发布，GitHub Release `3.3.0` 同日发布。

**离线 API。** 从发布的 `webwallgl.mjs` / `.d.ts` 读取的实际实现：

```js
// global bundle: window.WebWallGL
const project = await (await fetch('project.json')).json();        // 本地读取，由宿主提供
const pkg = await (await fetch('scene.pkg')).arrayBuffer();        // 本地读取，由宿主提供
const inst = await WebWallGL.mount(document.getElementById('wallpaper'), {
  source: WebWallGL.bytesSource(pkg, project, 'offline-key'),
  scripts: false, fit: 'cover', renderDpr: 1, fps: 30,
  onReady: info => {}, onError: err => {}, onDiagnostic: (msg, level) => {}
});
await inst.captureAsync(960);   // 返回 JPEG dataURL 或 null
inst.pause(); inst.resume(); inst.setFps(30); inst.setQuality({ postProcessing: 'low' });
inst.destroy({ releasePkgCache: true }); // 换场景/卸载时释放解析缓存
```

`bytesSource(pkg2, project, key)` 返回 `{ key, scenePkg: async () => pkg2, project: async () => project ?? null }`；`fileSource(file, project)` 需要用户选择 `File/Blob`；`httpSource(baseUrl)` 用 `fetch` 取 `project.json`、`scene.pkg` 和松散目录资源。对无人值守的本地场景，`bytesSource` 是直接入口，宿主需把 `project.json` 与包字节交给页面。

`MountOptions` 关键项：`scripts`（默认 `true`，类型声明明确说沙箱并非安全边界，`Function`/`eval` 无法遮蔽）、`webSandbox`（只影响网页壁纸）、`localAssets`（缺省生产 `off`；WE 官方素材/字体需宿主提供 `/api/local-assets` 才能开启）、`quality`、`autoQuality`（默认开，低帧率自动降后处理档）、`renderDpr`、`mountTimeoutMs`（默认 60 s）。`SceneInstance` 提供 `pause/resume`、`setFps`、`setRenderDpr`、`setQuality`、`setAudio`、`setMedia`、`pushPointer`、`setOcclusion`、`captureAsync`、`load`、`release/restore`、`destroy`。

**WebView2 离线实测。** 用 `frame-tools.exe run-web <temp-dir>` 作为 WebView2 宿主，`https://frame.localhost` 只提供临时目录内的 `index.html`、`webwallgl.global.min.js`、复制的 `project.json` 与 `scene.pkg`；页面用 `bytesSource` 挂载，默认质量（AA off、particles high、post high），`fps:30`、`renderDpr:1`、`scripts:false`、`fit:cover`，目标真实桌面 1920×1080。结果 6/6 场景 `mount` 成功，3 s 时 `captureAsync(960)` 都返回有效非空 JPEG；没有 `mount-rejected` 或 `error`。

| 样本 ID | `scene.pkg` 字节 | `SceneInfo`（层数/特性） | 3 s 时 FPS | 7–8 s 时 FPS | 诊断/截图 |
| --- | ---: | --- | ---: | ---: | --- |
| 1959836574 | 3,258,010 | 3833×2270，12 层，粒子 | 24.4 | 27.5（8 s） | 无 warning；JPEG 102,196 B |
| 1355236618 | 7,160,207 | 2560×1440，1 层 | 22.4 | 25.3 | autoQuality 把 postProcessing 从 high 降为 medium；JPEG 99,901 B |
| 3418185490 | 16,548,835 | 3840×2160，6 层，文字 | 29.8 | 30.3 | `scripts disabled: skipped 3`；JPEG 90,842 B |
| 2169968659 | 2,296,610 | 3840×2160，33 层，粒子+文字 | 30.5 | 30.3 | `scripts disabled: skipped 18`；JPEG 17,279 B |
| 3388158617 | 18,955,674 | 3840×2160，9 层，粒子 | 30.5 | 30.2 | 0 warning；JPEG 70,470 B |
| 3413921910 | 29,488,333 | 3840×2160，46 层，粒子+文字 | 30.9 | 30.7 | `scripts disabled: skipped 3`；JPEG 86,441 B |

FPS 为库自身 `inst.stats.fps` 读数，不是外部帧计数；测试机为 RTX 4070 SUPER，不能外推到低端核显。6 张 960×540 截图全部非黑：亮度均值 31.6–137.0、标准差 19.1–59.7、采样颜色数 118–241。脚本关闭时，依赖脚本的时钟、文字、效果开关停在快照值；`localAssets` 默认关闭，官方字体/公共贴图没有接入，部分场景可能出现字形或素材回退。6 条样本只能证明本机这批样本可加载、可出帧，不能证明全量兼容。

**内存实测（WebView2）。** 同一真实 WebView2 环境，`run-web --fps 30 --no-pause`，1920×1080；每个采样值 = `frame-tools.exe` 自身 + 其所有 `msedgewebview2.exe` 后代进程之和。第 5 秒的浏览器命令行确认是 `msedgewebview2.exe --webview-exe-name=frame-tools.exe --user-data-dir=...\AppData\Local\frame-rust\webview-wallpaper\EBWebView`，没有把其它应用的 WebView2 计入。进程退出后遗留的相关 WebView2 进程数为 0。

| 页面/运行 | 采样时刻 | 进程数 | 总 WS | 总 Private WS | 总 Commit |
| --- | --- | ---: | ---: | ---: | ---: |
| 空白 HTML，WebView2 基线 | 4–8 s | 6 个 WV2 + Worker | 约 331.6 MB | 约 71.9 MB | 约 167.1 MB |
| webwallgl + 1959836574 | 4–11 s 稳定段 | 7 个 WV2 + Worker | 538.9–547.5 MB，均值 544.5 | 166.4–175.4 MB，均值 172.7 | 373.3–417.0 MB，均值 397.0 |
| webwallgl + 3413921910 | 4–11 s 稳定段 | 7 个 WV2 + Worker | 657.5–727.1 MB，均值 707.4 | 252.7–322.4 MB，均值 304.3 | 904.5–1000.1 MB，均值 971.0 |

说明：

- “总 WS”是各进程 WorkingSet64 直接相加，包含共享页，跨进程会重复计数；Private WS 是各进程私有工作集之和；Commit 是各进程私有提交之和。它们都不能与单一原生进程的 WS 完全等价，但量级差异足够明确。
- 第 5 秒的轻量场景分解：Worker 自身 WS 29.1 MB；WebView2 的浏览器进程 WS 123.0 MB、GPU 进程 155.5 MB、渲染进程 149.7 MB，加上 crashpad 与 3 个 utility 进程约 10.3 + 35.9 + 19.6 + 24.4 MB；WebView2 合计 WS 约 516 MB。后续模型统计量随运行在 504–548 MB 间波动。
- 库自己报告的轻量样本资源预算为 `gpu≈15.4MB`、bake 缓存产物 6.1 MB、解码驻留 0；这只覆盖场景纹理，不包含 Chromium 进程树。
- 相比空白 WebView2 基线，加载该轻量场景约多 213 MB 总 WS、101 MB Private WS、230 MB Commit；较重样本约多 376 MB 总 WS、232 MB Private WS、804 MB Commit。若用更低的 `renderDpr`、关闭后处理或降低粒子质量，可能降低部分占用，但 Chromium 固定开销仍在。
- 上述数据已包含 `frame-tools` 作为宿主的约 29 MB WS；若换成 Qt Widgets + 自嵌 WebView2，还需加 Qt 主界面自身内存，同时具体 WebView2 进程数可能因宿主集成方式略有差异。

**许可。** `webwallgl` 包内 `LICENSE` 是 MIT 正文；`webwallgl.global.min.js` 实际内含 mediabunny（UMD 尾部可见其 ID3 等解析代码），但包内没有 mediabunny 的 MPL-2.0 文本、NOTICE 或源码提供说明。若分发 global bundle，需自行补齐 mediabunny 的 MPL-2.0 通知与源码获取方式；使用 ESM 并单独安装依赖也一样需要处理依赖许可。

## 建议的集成方式

**定位。** Qt Widgets 只做单界面管理壳；不链接 Rust，不嵌入 WebView2 做场景渲染；`frame-tools.exe` 作为隐藏子进程，独占自己的 `Progman/WorkerW` 嵌入窗口。`webwallgl` 不进入默认依赖链，只保留为后续针对少量原生渲染失败场景的可选实验后端。

建议发布目录（只列运行必需文件）：

```text
WallpaperApp/
  WallpaperApp.exe                  自研 Qt/Win32 单界面
  bin/frame-tools.exe               frame-rust v2.1.1，固定 SHA-256
  bin/libmpv-2.dll                  仅当要支持视频/带视频纹理的场景时随包；保留动态加载
  licenses/                          MIT、Apache-2.0、THIRD_PARTY_NOTICES 及补齐的第三方许可
```

**启动约定。**

```text
bin\frame-tools.exe run-wallpaper <scene-dir-or-ID> --fps 30 --no-tray [--mute] [--no-pause] --ready-event <app-named-event>
# 纯测试或限时任务才加 --seconds N；生产不要加。
# 视频类型自动走视频路径，需要 libmpv-2.dll。
```

- 用 `--no-tray`：不创建托盘、不注册热键，Worker 无可见顶层窗口；主界面由自研程序独占。
- 是否传 `--no-pause`：默认策略会在全屏/最大化应用、电池或锁屏时暂停；若希望壁纸在其他应用最大化时仍持续播放，传 `--no-pause`。该决定应由产品定义，不要盲目禁用。
- `--ready-event <name>`：主程序创建同名手动复位 Win32 Event；先启动新 Worker，等事件（本机热缓存约 560 ms）后再结束旧 Worker，减少切换时露桌面。需要先实现 Win32 Event，单纯 QProcess 启动不需要该参数。
- 进程生命周期：明确保存 PID；退出、切换、崩溃恢复都执行 `terminate`→短等待→`kill`，确认进程结束后再启动下一个。建议把 Worker 放入带 `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE` 的 Job Object，主程序崩溃时由内核自动回收；在下一次启动时扫描并清理孤儿 Worker。QProcess 的父子关系不足以覆盖主程序被强杀的情况。
- 配置隔离：Worker 默认读 `%APPDATA%\frame-rust\settings.json`，并可能写 `%LOCALAPPDATA%\frame-rust` 下的着色器缓存与 `webview-wallpaper` 目录。建议给 Worker 传独立 `--config <appdata>\worker-settings.json`（源码支持；参数放在壁纸查询之后更稳妥），避免与用户单独安装的 frame-rust 共享设置。不要传 `--save`，除非确实要修改该配置。
- 输出解码：Worker stdout 为 UTF-8 文本（含中文路径/标题）。QProcess 读出的字节按 UTF-8 解码；不要依赖系统 ANSI 代码页。实测 zh-CN 下含中文和空格的目录、输出文件名均正常。
- 没有可用于运行期热控的 IPC/控制协议：`frame-tools run-wallpaper` 只接受启动参数；托盘命令仅在其内部循环存在，`--no-tray` 后不暴露给外部。切场景、调 FPS/静音需要重启 Worker；自动暂停策略由 Worker 内部执行。若产品需要主界面实时调属性/暂停，需要另加控制层（超出本次只读评估）。

**风险与缓解。**

| 风险 | 证据 | 缓解 |
| --- | --- | --- |
| 新项目、未签名二进制、供应链 | 仓库创建 4 天即 v2.1.1；3 个 PE 均未签名；当前网络需镜像下载 | 固定版本+哈希，自托管已核验二进制，记录来源；不跟随自动升级 |
| 场景视觉还原不完整 | 较重样本原生报告 `layers=35 (skipped=10)`；README 也列出 shader/3D 阴影差异 | 选择可用的场景白名单；保留离屏截图/回归；对失败场景降级或隐藏 |
| SceneScript 进程内执行，无关闭开关 | QuickJS 限额 32 MiB/512 KiB/50 ms，但仍是同进程 JS，无 CLI 禁用项 | 仅信任可信工坊内容；把 Worker 当不可信内容处理，考虑低权限/沙箱账户或 Job；不接受未知来源场景脚本能力时只允许白名单 |
| Web 壁纸可访问外网；WebView2 内存高 | 探测页外部 fetch opaque 成功；空白 WebView2 已约 332 MB WS | 首发不做 Web 类型；若要做，由自研 WebView2 宿主加请求过滤/白名单、独立 profile、禁 DevTools；接受高内存或不做 |
| libmpv LGPL 与 Rust 依赖许可 | 包内缺 LGPL 全文/对应源码、MPL 全文，通知只给链接 | 只发布场景时可不带 libmpv；带视频时补齐 LGPL 合规材料与第三方许可清单，法务确认后再发布 |
| 复杂/低端 GPU 性能 | 本机 4070 SUPER；1355236618 在 webwallgl 中 22.4→25.3 fps 并自动降后处理；原生较重场景为 29.7 fps | 以目标机最低配置压测；限制分辨率/帧率；建立可接受场景列表 |

**webwallgl 的适用位置。** 如果未来确实需要原生 Worker 无法还原、而 webwallgl 能还原的少数场景，可做按需可选模块：WebView2 独立用户数据目录、只允许本地虚拟主机、`scripts:false`、`fps:30`、`renderDpr:1`、较低后处理与粒子质量、`destroy({releasePkgCache:true})`；启用前需实测目标机内存和帧率。它不应成为默认场景渲染后端，也不适合作为低内存目标的第一版功能。

## 证据位置

- 临时下载/解包：`%TEMP%\wp-render-research-20261217\frame-rust-v2.1.1\`；源码克隆（仅研究）：`%TEMP%\wp-render-research-20261217\frame-rust-src\`。
- npm 解包：`%TEMP%\wp-render-research-20261217\webwallgl-3.3.0\package\`。
- 原生内存/窗口 JSON：`scene_desktop_hardkill.json`、`scene_desktop_graceful.json`、`scene_chinese_path.json`、`scene_3413921910_native.json`。
- WebView2 内存 JSON：`webgl_mem_1959836574.json`、`webmem_heavy-3413921910.json`、`webmem_blank-baseline.json`。
- WebView2 功能日志：`webgl_1959836574.jsonl`、`webgl_<其余 5 个 ID>.jsonl`；截图在 `webgl_shots\`（960×540 JPEG，本报告只引用统计，不嵌入）。
- 网络探测：`web-net-test\index.html`、`net_reports.jsonl`。
- 上游来源：https://github.com/aliumutidiz/frame-rust/releases/tag/v2.1.1 ；https://www.npmjs.com/package/webwallgl/v/3.3.0 ；https://github.com/oneincase/webwallgl/releases/tag/3.3.0 。
