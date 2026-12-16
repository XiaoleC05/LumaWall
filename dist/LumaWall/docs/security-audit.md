# Wallpaper Engine 订阅壁纸静态安全审计报告

本报告对 431960 订阅目录内 177 个 Wallpaper Engine 项目完成只读静态盘点与恶意迹象筛查，全程未执行壁纸中的任何程序或脚本。

- 审计日期：2026-12-17（UTC+8）
- 审计对象：`D:\07_Game\Steam\steamall\steamapps\workshop\content\431960`
- 标识与隐私：正文只使用公开的创意工坊物品 ID、类型与通用文件名；不展示壁纸标题、描述、作者信息、Steam 账户信息或本机用户路径。
- 总结论：**阻止 0 个；警告 2 个（884307090、1828698678，均为 Web）；可安全播放 175 个。**
- 交付范围：本次审计在工作区只新增本报告 `docs/security-audit.md`；壁纸目录只读，未改动任何壁纸文件，未访问外链。

## 审计方法与覆盖

| 检查面 | 覆盖量 | 说明 |
| --- | ---: | --- |
| 文件清单与体积 | 177 个项目 / 720 个文件 / 26,641,515,356 字节 | 递归统计全部项目，含隐藏目录与零字节文件 |
| 文件魔数与嵌入签名 | 720 个文件全部读取（约 26.6 GB） | 校验文件头；全量搜索并验证 PE 头（MZ + `e_lfanew` → `PE\0\0`）；检查 ELF/Mach-O 头；检查 JPEG/PNG/GIF 尾部附加数据 |
| Scene 包解析 | 117 / 117 个 `scene.pkg` 解析成功 | 5,322 个条目，表偏移连续、总长与文件一致；零解析失败、零异常条目名 |
| 文本与脚本静态扫描 | 4,201 个文本单元 / 9,255,694 字节 | 225 个松散文本单元（2,919,408 字节）+ 3,976 个包内文本条目（6,336,286 字节，取自 `.json/.vert/.frag`） |
| Web 运行期代码复核 | 3 个 Web 项目 / 21 个 `.js` / 4 个 `.html` / 4 个 `.css` | 人工复核全部命中；对 2 个混淆/压缩文件做纯静态解码，未运行代码 |
| Microsoft Defender | 仅状态核查与小样本命令行验证 | 按要求未扫描整个壁纸库或全盘；样本与 EICAR 文本均在临时目录创建并清理 |

静态扫描不能证明「绝对无恶意」；限制见文末。本文的「可安全播放」指在本次静态规则下未发现恶意指示，且依赖 Wallpaper Engine 自身的沙箱与系统更新。

## 一、盘点结果

**类型、数量与体积**（`project.json` 中 `scene/Scene`、`video/Video`、`web/Web` 大小写混用，已按语义归一；1 个未写 `type` 但含 `preset` 字段的项目归为 Preset）：

| 类型 | 项目数 | 文件数 | 精确字节 | GiB | MiB | 体积占比 | 项目均值 MiB |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Scene | 117 | 351 | 2,499,437,227 | 2.328 | 2,383.65 | 9.38% | 20.37 |
| Video | 56 | 168 | 23,453,494,726 | 21.843 | 22,367.00 | 88.03% | 399.41 |
| Web | 3 | 198 | 685,537,297 | 0.638 | 653.78 | 2.57% | 217.93 |
| Preset | 1 | 3 | 3,046,106 | 0.003 | 2.90 | 0.01% | 2.90 |
| **合计** | **177** | **720** | **26,641,515,356** | **24.812** | **25,407.33** | **100%** | — |

- 合计亦可写作 26.64 GB（十进制）；Video 占体积的 88.03%，是库存主体。
- 177 个 `project.json` 全部可解析；176 个含 `file` 字段，均为项目内相对路径，未含绝对路径、`..`、URL 或盘符；Video/Web 的 `file` 目标文件均存在，Scene 的 `file` 指向包内 `scene.json`。
- 3309112190（Preset）没有 `type`，仅含 `preset` 配置、预览图和 `project.json`；`dependency` 为 2902406982，该基础 Scene 项目已在库内。

**扩展名分布**：`.json` 178、`.jpg` 142、`.pkg` 117、`.gif` 68、`.mp4` 56、`.webm` 54、`.png` 39、`.js` 21、`.ogg` 14、`.xml` 6、`.html` 4、`.css` 4、`.txt` 4、`.wav` 3、无扩展名 2、`.atlas` 2、`.skel` 2、`.md` 1、`.iml` 1、`.test` 1、`.old` 1。

**最大项目（按体积前 10）**：

| 排名 | ID | 类型 | 大小 GiB | 文件数 |
| ---: | --- | --- | ---: | ---: |
| 1 | 2764073490 | Video | 2.754 | 3 |
| 2 | 2568376921 | Video | 2.660 | 3 |
| 3 | 2131095242 | Video | 1.961 | 3 |
| 4 | 2917302436 | Video | 1.483 | 3 |
| 5 | 2531776421 | Video | 1.230 | 3 |
| 6 | 2458768577 | Video | 1.216 | 3 |
| 7 | 2203221773 | Video | 1.209 | 3 |
| 8 | 2295359111 | Video | 1.190 | 3 |
| 9 | 2862067264 | Video | 0.915 | 3 |
| 10 | 2811910042 | Video | 0.894 | 3 |

- 全库最大：2764073490（Video，2.754 GiB，3 个文件：1 个 MP4 + 预览图 + `project.json`）。前 10 均为 Video。
- 各类型最大：Video 2764073490（2.754 GiB）；Web 884307090（0.623 GiB）；Scene 3279667428（0.157 GiB）；Preset 3309112190（2.90 MiB）。

## 二、高风险扩展名与脚本载荷

**直接文件检查**：

| 检查项 | 数量 | 结论 |
| --- | ---: | --- |
| `exe/dll/scr/bat/cmd/ps1/psm1/psd1/vbs/vbe/jse/wsf/wsh/hta/lnk/jar/msi/msp/mst/com/pif/cpl/reg/scf/inf/url/chm/msc` 等可执行或脚本扩展 | 0 | 未发现 |
| 归档或镜像类扩展名（zip/rar/7z/iso/cab 等） | 0 | 未发现；JPEG/PNG/GIF 尾部均未发现附加数据 |
| OLE 复合文档（宏文档常见）、LNK 快捷方式、PE、ELF、Mach-O | 0 | 全量字节扫描 + 头校验均未发现有效文件 |
| 独立 `.js` | 21 | 全部位于 3 个 Web 项目：1828698678（1）、3818149086（5）、884307090（15）；Scene/Video/Preset 松散文件为 0 |
| `.html` | 4 | 全部位于 Web 项目（3 个 `index.html` + 1 个 `error.html`） |
| 残留备份 `.old` / `.test` | 2 | 均在 884307090：`js/jquery.particles.js.old`、`js/jquery.audiovisualizer.js.test`；`index.html` 未引用 |
| 零字节文件 | 5 | 均在 884307090：`video.webm`、`audio/06-Audio.ogg`、`audio/07-Audio.ogg`、`audio/08-Audio.ogg`、`audio/09-Audio.ogg`；属打包残缺，不是恶意载荷 |

**Scene 包内条目**：117 个包共 5,322 个条目，扩展名仅 `.json`（2,764）、`.tex`（1,166）、`.vert`（606）、`.frag`（606）、`.mp3`（69）、`.ttf`（38）、`.mdl`（34）、`.otf`（23）、`.ogg`（6）、`.flac`（5）、`.wav`（4）、`.ttc`（1）。无 `.exe/.dll/.js/.html` 等条目。

**类型 × 代码形态（区分正常网页 JS 与文件型壁纸脚本）**：

| 类型 | 项目数 | 松散 JS | HTML | 内嵌 SceneScript | 说明 |
| --- | ---: | ---: | ---: | --- | --- |
| Scene | 117 | 0 | 0 | 51 个项目 / 666 段 | 常规代码在 `scene.pkg` 的 `scene.json` 的 `script` 字段中，由 Wallpaper Engine 场景脚本虚拟机执行；非 Node.js，也非浏览器 DOM 脚本 |
| Video | 56 | 0 | 0 | 0 | 仅 MP4 + 预览图/GIF + `project.json`，无可执行脚本载荷 |
| Web | 3 | 21 | 4 | 0 | 按网页壁纸处理：JS 在 CEF/WebView 中运行，需看网络与动态执行行为 |
| Preset | 1 | 0 | 0 | 0 | 仅配置/预览数据 |

**SceneScript 复核**：117 个 `scene.json` 均解析成功；51 个 Scene 项目含 666 段可识别脚本（约 913,916 字符；`script` 字段共 668 处，全部 `scene.json` 已纳入文本扫描）。这些脚本的导入只有 `WEColor`（31 次）与 `WEMath`（26 次）；导出入口集中在 `update/init/cursor*/media*/applyUserProperties`；对 `fetch/XMLHttpRequest/WebSocket/sendBeacon/require/import()`、`eval/new Function`、`child_process/fs`、命令执行、外部 URL、`file://`、`../`、绝对路径均无命中。4 个 Scene 项目（3385676097、3451125409、3469390911、3846170330）的脚本使用 `localStorage` 保存/读取本地状态，属引擎内置 API；未见越权访问。

## 三、可疑指标扫描结果

**高置信度命令与下载器指标（全部文本：松散文件 + 包内文本 + IDE/备份/元数据）**：

| 指标 | 命中 | 复核结论 |
| --- | ---: | --- |
| `powershell/pwsh`、`-EncodedCommand`、`-enc`、`-w hidden`、`-ExecutionPolicy Bypass` | 0 | 未发现 |
| `cmd.exe`、`WScript.Shell`、`WScript.CreateObject`、`Shell.Application`、`ActiveXObject` 创建调用 | 0（`ActiveXObject` 仅 1 处库特性检测） | 未发现；884307090 的 `jquery-2.1.1.min.js` 中 `ActiveXObject` 为 jQuery 旧版卸载清理特性检测 |
| `DownloadString`、`DownloadFile`、`WebClient`、`FromBase64String`、`Invoke-Expression/IEX`、`Invoke-WebRequest`、`Start-Process` | 0 | 未发现 |
| `mshta`、`regsvr32`、`rundll32`、`certutil`、`bitsadmin`、`schtasks`、`wmic`、`reg add`/Run 键 | 0 | 未发现 |
| `child_process`、`os.system`、`execSync/spawnSync`、`fs` 模块、`process.env`、`WebAssembly` | 0 | 未发现 |
| `new Function`、`execScript`、`javascript:`/`vbscript:`、长串 HTML 实体混淆 | 0 | 未发现 |

**混淆、编码与动态执行**：

| 指标 | 原始命中 | 复核结论 |
| --- | ---: | --- |
| `eval(` | 5 | 1828698678 `js/no1pt.js` 2 处（用于索引本地元素数据表）；884307090 `js/main.js` 1 处（把字符码数组还原成工坊 ID 字符串）；`js/jquery.leoweather.min.js` 1 处（P.A.C.K.E.R. 压缩壳，静态解包后还有格式化 `eval`）；`js/time.js` 1 处在注释中。未发现远程内容进入 `eval` 的路径 |
| `atob(` | 2 | 位于 3818149086 的 Spine 4.0.31 / 4.1.56 运行时，只用于 `data:` URI 转字节；未见异常 payload |
| `unescape(` | 0 | 未发现 |
| `fromCharCode` / 长 `\xNN` 转义 | 17 / 2 | 主要来自混淆代码、jQuery/Spine 内部；长转义只在 1828698678 的混淆字符串中出现 |
| 长度 ≥400 字符的 Base64 块 | 8 | 全部在 3818149086，长度 1,000–10,500 字符；解码后全部是 PNG 图片；无 PE/ELF/ZIP/OLE/脚本类结果；同项目 8 个 `data:` URI 对应这 8 块 |
| 动态创建 `<script>` | 3 | 3818149086 的 `wallpaper.js` 1 处，只加载硬编码本地路径 `cubism/Core/live2dcubismcore.min.js`、`cubism/Framework/live2d.min.js`；884307090 的 jQuery 2.1.1 / 3.2.1 各 1 处 `globalEval` 内部机制 |
| `require('jquery')` | 3（+2 个备份） | 884307090 三个 jQuery 插件的 UMD 头；浏览器分支不走 CommonJS，未见 Node 运行环境 |

**网络调用与 HTTP(S) 链接**：

| 所在范围 | URL 命中数 | 说明 |
| --- | ---: | --- |
| `project.json` 元数据 | 221（53 个项目：Scene 39、Video 12、Web 2；其中 HTTP 34） | 仅在描述/标签/工坊链接等元数据中，不被运行期脚本自动加载；含图片托管、Bilibili、Pixiv、Steam、YouTube、Ko-fi 等。3324181838（Scene）的描述含 1 个 Google Drive 文件分享链接，仅元数据，未参与运行 |
| Web 运行期松散文件 | 14（12 HTTP + 2 HTTPS） | 全部来自 884307090；其中真正发起请求的明文 URL 为 `i.tianqi.com`（HTTP）与 `autodev.openspeech.cn`（HTTPS）各 1 个有效调用；其余为注释、许可说明或 XML 命名空间（w3.org、jQuery/particles/backstretch 头部链接等） |
| Scene 包内文本 | 4 | 仅 2 个 Scene 项目（2757590678、3064634330）的着色器/素材注释含 shadertoy.com、creativecommons.org，无请求代码 |
| 许可/说明文档 | 5 | `esotericsoftware.com` 许可链接 4、Codepen 出处 1；不被 `index.html` 加载 |
| `.old` / `.test` 备份 | 4 | 与 884307090 的库文件注释重复，未被引用 |
| **原始正则合计** | **248 次 / 50 个主机** | 元数据占 221 次；运行期真正外联须看下列静态解码结果 |

**静态解码补出的隐藏端点**（原始字符串正则扫不到，已纯静态还原，未访问）：

- 1828698678 / Web：`js/no1pt.js` 的 3,706 项字符串表解码后，唯一 `fetch` 目标为 `https://en.wikipedia.org/api/rest_v1/page/html/<元素名>`；无其他外链、POST、WebSocket 或回传代码。
- 884307090 / Web：`js/jquery.leoweather.min.js` 解包后含 `http://php.weather.sina.com.cn/iframe/index/w_cl.php` 的 jQuery `ajax({dataType: "script"})` 调用（HTTP 远程脚本 + `eval` 格式化）。当前源码未发现对 `leoweather()` 的有效调用，相关调用行均被注释；该文件仍被 `index.html` 以 `<script>` 加载，属于休眠能力。

**路径穿越、隐藏目录与伪装文件**：

| 检查项 | 结果 |
| --- | --- |
| `../` / `..\` / 编码穿越 / 深层穿越 | 运行期仅 1 处 `../`：884307090 `style/default.css` 的 `url(../imgs/1.jpg)`，从 `style/` 解析到项目根内 `imgs/`，未越出项目根；Scene 包条目名与 SceneScript 为 0；无编码穿越与 `..\` |
| 绝对路径 / 环境变量 / 敏感路径 | 运行期真实 0（1828698678 的 2 处 `windows_abs_path` 是 `t:\x20` 形态的十六进制 CSS 字符串误报；3818149086 的 2 处 `sensitive_path` 是 `CubismFramework.startUp()` 关键词误报）；无 `%APPDATA%`、`System32`、`Startup` 等 |
| `file://` | 运行期 24 处，全部在 884307090（`main.js` 5、`slide.js` 17、`jquery.particles.js` 2），用于把 Wallpaper Engine 用户属性中选择的本地背景/视频/音频路径转成媒体 URL，未发现主动读取敏感文件或外传；IDE 元数据 15 处、备份 1 处，不运行 |
| 隐藏/点目录 | 仅 884307090 的 `.idea/`：8 个文件（`.name`、`encodings.xml`、`misc.xml`、`modules.xml`、`new.iml`、`vcs.xml`、`workspace.xml`、`scopes/scope_settings.xml`）。无 Windows Hidden/System 属性文件或目录，无重解析点；无 `.git/.vscode/node_modules` 等 |
| 文件名欺骗 | 无 Unicode 双向控制符、无尾随点/空格、无 NTFS ADS 冒号；所有项目 ID 目录均为纯数字 |
| 魔数 / 伪装 | 所有文件起始魔数无 PE/MZ/ELF/Mach-O/LNK/OLE/ZIP/RAR；全量扫描无有效 PE 头（压缩媒体中出现 403,433 个 `MZ` 字节对，全部未通过 PE 头校验；5 处 `\x7fELF` 字节序列的 EI_CLASS/EI_DATA 非法，属压缩数据巧合）；142 JPEG / 68 GIF / 39 PNG 均无尾部附加；56 MP4 均为 `ftyp`；53 WebM 有效 + 1 个零字节；10 OGG 有效 + 4 个零字节；3 WAV 为 RIFF/WAVE；2 SKEL 为 Spine 二进制资源；117 PKGV 包全部通过表结构校验 |

## 四、项目级判定与重点复核

| 处置 | 数量 | 项目 ID（仅 ID/类型） | 含义 |
| --- | ---: | --- | --- |
| 阻止 | 0 | 无 | 未发现明确的恶意执行载荷 |
| 警告 | 2 | 884307090（Web）、1828698678（Web） | 不是「已证实恶意」；因主动外联/明文字段注入/高度混淆/远程内容渲染等风险，建议默认不自动播放，提示用户确认并在沙箱内运行 |
| 可安全播放 | 175 | 见附录 A | 静态检查未见恶意代码、外联请求或可执行载荷；保留引擎沙箱与系统补丁 |

**884307090 / Web — 警告（不阻止）**

- 自研代码与库共存：`.js` 15 个，包含 jQuery 2.1.1、jQuery 3.2.1、backstretch、particles、leoweather、自研音频可视化/背景/时间模块。旧版 jQuery 的 `eval/ActiveXObject/XMLHttpRequest` 命中为库内部实现，未见恶意行为。
- 工坊 ID 校验（`js/main.js:193`）：`wallpaperInit()` 读取本地 `project.json`，把 `verificationCode` 静态解码为工坊 ID 884307090 并与 `workshopid` 比较，不匹配则跳转 `error.html`；属于防篡改/防搬运逻辑，未发现数据回传。静态解码结果与项目元数据一致。
- 主动外联（`js/time.js`）：`$.get(http://i.tianqi.com/index.php..., ...)` 获取城市，再用 `$.get(https://autodev.openspeech.cn/csp/api/v2.1/weather?...&city=..., ...)` 获取天气，把返回的 `city/temp/weather/wind/...` 直接拼进 `weather.innerHTML`。`weather_show` 属性默认 `false`，但天气相关属性（如 `weather_Format`）下发会触发 `getWeather()`；开启天气时会有 HTTP 明文城市探测、第三方 API 请求与未转义 HTML 注入面。
- 休眠的远程脚本能力：`js/jquery.leoweather.min.js` 经静态解包发现 `http://php.weather.sina.com.cn/...` 的 JSONP 式 `dataType: "script"` 加载与 `eval`；当前源码未发现对 `leoweather()` 的有效调用（相关调用均被注释）；文件仍被 `index.html` 以 `<script>` 加载。
- 本地 `file:///` 用作用户属性媒体路径的显示（自定义背景/视频/音频），未发现外传代码；`localStorage` 与 `document.cookie` 未见窃取逻辑（`document.cookie` 0 命中）。
- 打包卫生：`.idea/` 8 个 IDE 文件残留；`jquery.particles.js.old`、`jquery.audiovisualizer.js.test` 2 个未引用备份；5 个零字节媒体文件（1 WebM + 4 OGG）。这些不是恶意代码，但应提示包体不干净并建议清理/重打包。
- 判定：**警告**。未发现窃密、命令执行或持久化载荷；风险来自明文外联、返回数据直接进 `innerHTML`、混淆逻辑与休眠的 HTTP 远程脚本加载，且用户难以从界面判断这些行为。

**1828698678 / Web — 警告（不阻止）**

- `js/no1pt.js`（196,749 字节，单行）使用典型 string-array/控制流混淆，原始文本无明文 URL；静态解码其 3,706 项字符串表后，唯一外联是 `https://en.wikipedia.org/api/rest_v1/page/html/<元素名>`。
- `eval(` 2 处：一处用动态生成语句访问本地 `atomicInfo` 数据结构，另一处把 `settings.atomicInfo` 拼成属性访问；未发现外部数据进入 `eval`。
- 代码创建 `iframe` 并通过 `srcdoc` 渲染经 `DOMParser` 过滤的 Wikipedia REST HTML；该远程内容注入面是主要风险；未见 `script` 外链加载、POST、凭据读取、WebSocket、`sendBeacon` 或下载/执行负载。
- 其余文件仅本地 CSS、预览资源与 `LICENCE`（含 1 个 Codepen 出处链接，非运行期）。
- 判定：**警告**。这是「高度混淆 + `eval` + 主动拉取远程 HTML 渲染」的可疑实现，但静态证据不足以定性为恶意；建议告知用户它会访问维基百科并渲染远程内容，默认在断网沙箱/受限 WebView 中运行，或仅允许本地内容。

**3818149086 / Web — 可安全播放（低风险）**

- 包含 4 个版本的 Spine 运行时（3.7.94、3.8.95、4.0.31、4.1.56）与自研 `wallpaper.js`（116,904 字节）、`gifuct-js` 解压代码；全部运行期文本未发现外部 URL，`fetch` 只加载项目内相对资源（`.json/.skel/.atlas/.wav/.gif` 等）。
- `atob` 2 处仅用于 Spine 4.x 的 `data:` URI 字节解码；8 个大 Base64 块均解出 PNG；`index.html` 内嵌场景 JSON 无外链。
- `wallpaper.js` 的动态 `<script>` 注入仅指向本地 `cubism/Core/live2dcubismcore.min.js`、`cubism/Framework/live2d.min.js`（当前未随包附带）；`localStorage` 仅保存本机展示状态。
- `index.html` 注释声称「不访问 localStorage、IndexedDB、清单端点或网络」，但 `wallpaper.js` 实际调用了 `localStorage` 并 `fetch` 本地资源；属注释与实现不一致，不是恶意行为。第三方运行时体积较大，建议保留 Web 沙箱并关注后续版本。
- 判定：**可安全播放（低风险）**；建议产品提示「使用第三方 Spine 运行时、本地存储」，无需阻止。

**3309112190 / Preset — 可安全播放**

- 仅 `project.json`、预览 JPG、PNG 三个文件；无脚本、无网络、无可执行扩展名。`preset` 配置和 `dependency` 指向已存在的 Scene 2902406982，应用预设即可。

**56 个 Video 与 117 个 Scene — 可安全播放（保留引擎沙箱）**

- 56 个 Video 仅 MP4、预览图/GIF、`project.json`；无脚本、无网络调用、无可执行载荷；大体积本身不构成风险。
- 117 个 Scene 仅 `project.json`、`scene.pkg`、预览图/GIF；包内无脚本/可执行扩展名条目；51 个含 SceneScript 的项目已逐段静态扫描，仅使用引擎 API，无网络/命令/动态代码/敏感路径。风险边界在 Wallpaper Engine 的场景/脚本运行时，保持其更新即可。

## 五、Microsoft Defender 可用性与命令行验证

**可用性（只读状态查询）**：

| 项目 | 观测值 |
| --- | --- |
| 安全产品 | Windows Defender（SecurityCenter2 仅登记此产品） |
| 核心开关 | AMServiceEnabled=True、AntivirusEnabled=True、RealTimeProtectionEnabled=True、BehaviorMonitorEnabled=True、IoavProtectionEnabled=True、OnAccessProtectionEnabled=True、NISEnabled=True、IsTamperProtected=False |
| 版本 | 产品 4.18.26110.10；引擎 1.1.26110.10；签名 1.467.26.0（签名更新时间 2026-12-16 16:57:33） |
| 扫描记录 | QuickScanAge=0（结束时间 2026-12-16 16:40:45）；FullScanAge=4294967295、FullScanEndTime 为空（无全盘扫描记录）；ComputerState=0；RebootRequired=False |
| 偏好设置 | DisableRealtimeMonitoring=False、DisableIOAVProtection=False、DisableScriptScanning=False；MAPSReporting=0、SubmitSamplesConsent=0；已配置排除项：1 个路径、1 个进程、1 个扩展名（未修改，值与本次报告无关，略） |

**MpCmdRun 路径**：

| 路径 | 版本 | 大小 | 备注 |
| --- | --- | ---: | --- |
| `C:\ProgramData\Microsoft\Windows Defender\Platform\CurrentVersion\MpCmdRun.exe` | 4.18.26110.10 | 2,076,680 字节 | 推荐入口；解析到 4.18.26110.10-0 目录，与当前产品版本一致 |
| `C:\Program Files\Windows Defender\MpCmdRun.exe` | 4.18.25080.5 | 1,778,248 字节 | 旧版兼容路径，可能落后于当前平台版本；PowerShell `Get-Command` 可能优先解析到它 |
| 其他版本目录 | 4.18.26100.4、4.18.26110.10 | — | 位于 `C:\ProgramData\Microsoft\Windows Defender\Platform\`，存在多版本并存 |

**命令行能力**：`MpCmdRun.exe -h` 确认支持 `-Scan [-ScanType #] [-File <path>] [-DisableRemediation] [-CpuThrottling] [-ReturnHR]`；`-ScanType 3` 为文件/目录自定义扫描（需 `-File`）。返回码 `0` 表示未发现恶意软件，`2` 表示发现未清除的恶意软件或扫描错误。`-DisableRemediation` 仅对自定义扫描有效：忽略排除项、扫描归档、不执行清除动作、不写事件日志、在控制台列出检出。

**小样本实测（临时目录 `%TEMP%\we_security_audit_20261217\defender_sample`，未执行任何样本）**：

| 样本 | 调用 | 结果 |
| --- | --- | --- |
| 良性文本样本 `safe.txt` | `MpCmdRun.exe -Scan -ScanType 3 -File <sample_dir> -DisableRemediation -CpuThrottling` | 耗时 37 ms；退出码 0；输出 `found no threats`；确认可对目录执行本地特征自定义扫描 |
| EICAR 测试文本 `eicar_test.txt`（68 字节，仅写入磁盘，未执行） | 同上 | 耗时 49 ms；退出码 2；输出检出 1 个威胁：`Virus:DOS/EICAR_Test_File`，资源为该文本；扫描后文件仍在（未被隔离/删除），`Get-MpThreatDetection` 计数扫描前后均为 114，威胁记录仍为 1 条；随后删除临时样本目录 |

- 本次 EICAR 测试**未触发隔离**，`-DisableRemediation` 下控制台报告检出且不执行清除；写入后 800 ms 内实时保护也未移除该临时文件。
- 扫描前已存在 114 条威胁检测历史，`Get-MpThreat` 当前仅 1 条 `HackTool:Linux/RedTeamToolkit!AMTB`（资源数 1，IsActive=False）；该记录在本次测试前已存在，本次未查看其路径，也不将其计入 431960 的审计结论。报告不复述任何历史路径。
- `MpCmdRun.exe -CheckExclusion -path <target>` 两次尝试均返回 `0x80070005 拒绝访问`（非管理员权限不足）；排除项 1 个路径/1 个进程/1 个扩展名存在，但无法通过该命令确认目标目录是否落在排除项内。实际自定义扫描仍可执行。
- 结论：**Defender 可用，MpCmdRun 可用，支持离线命令行按目录自定义扫描**（使用本机已安装签名，无需先联网更新）。按要求未用 Defender 扫描整个壁纸库；命令行适合作为产品里的可选二阶段扫描，而非每次导入时阻塞全库的主扫描器。

## 六、内置扫描器规则建议

建议采用「**确定性静态扫描（每次导入必跑）+ 可选 Defender 自定义扫描（用户同意或静态评分触发）+ 沙箱预览**」。静态扫描只在暂存副本上读文件；不运行壁纸脚本、不自动打开外链、不上传样本。规则表中的「阻止 / 警告 / 提示」分别对应 P0 / P1 / P2；同一规则可按证据位置降级或升级，下表为默认值。

| 规则 | 默认级别 | 匹配与判定 | 处置 / 说明 |
| --- | --- | --- | --- |
| R01 类型白名单与可执行扩展 | 阻止 | 任何位置出现 `exe/dll/scr/bat/cmd/ps1/psm1/psd1/vbs/vbe/jse/wsf/wsh/hta/lnk/jar/msi/msp/mst/com/pif/cpl/reg/scf/inf/chm/msc/url/iso/img/vhd/docm/xlsm/pptm` 等；或扩展名与 `project.json.type` 不匹配（如 Video 带 `.js`、Scene 带松散 `.html`） | 移入隔离区，不注册为壁纸；给出触发路径 |
| R02 魔数伪装与嵌入载荷 | 阻止 | 扩展名与文件头不符；任意偏移出现通过 `e_lfanew → PE\0\0` 校验的 PE，或有效 ELF/Mach-O/LNK/OLE/非预期归档；Base64 解码得到 PE/ELF/OLE 等可执行或宏容器，或归档内出现可执行文件 | 阻止；压缩媒体中裸 `MZ` 字节对需做 PE 头校验以避免误报；图片/Preview 检查尾部附加数据 |
| R03 命令、下载器与 LOLBins | 阻止（运行代码中）/ 警告（仅注释/元数据） | `powershell/pwsh` 配合 `-enc/-EncodedCommand/-w hidden/-ExecutionPolicy Bypass`，`cmd.exe`，`WScript.Shell/CreateObject`，`Shell.Application`，`DownloadString/File`，`WebClient`，`FromBase64String`，`Invoke-Expression/IEX`，`mshta/regsvr32/rundll32/certutil/bitsadmin/schtasks/wmic/reg add` 等 | 运行期脚本/包内脚本/可执行内容中命中即阻止；`project.json` 元数据或注释中的普通词降权为提示；组合出现（下载 + 执行 + 隐藏）直接阻止 |
| R04 混淆与动态执行 | 警告（默认）；升级为阻止（外部输入进 `eval/Function` 或解码出可执行内容） | `eval(`、`new Function`、`atob(`、`unescape(`、`document.write`、长 `\xNN`/`\uNNNN`、连续 `fromCharCode`、异常长 Base64、压缩壳（P.A.C.K.E.R. 等）；对未解释的混淆失败/不支持解码时保持未知而非放行 | 记录文件与命中类型；已知第三方库按文件 SHA-256 指纹放行并标注；对无法静态还原且主动联网的脚本要求人工复核或沙箱试跑 |
| R05 外联与 URL 信誉 | 阻止（远程脚本/可执行下载）；警告（其他主动外联）；提示（纯元数据） | 在原始文本、Base64 解码结果、字符串表/解包结果中提取域名；检查 `<script src>`、`ajax(dataType: script)`、`fetch/XHR/WebSocket/sendBeacon`、动态 `Image`；标记明文 HTTP、IP 直连、短链、动态 DNS、隧道、粘贴站、文件分享、Discord/Telegram Webhook、`.exe/.dll/.ps1/.vbs/.js/.zip/.rar/.7z` 路径 | 默认仅允许本地相对路径；外联默认警告并要求用户确认；远程脚本、远程可执行、Webhook 可阻止；`project.json` 元数据 URL 不计入运行期风险，但 UI 展示链接前需确认。必须做静态解包/解码，否则会漏掉 1828698678 与 884307090 的隐藏端点 |
| R06 路径与文件访问 | 阻止（越界/敏感）；警告（可疑但未越界） | 解析 `../` 后是否越过项目根；拒绝编码穿越、深层穿越、UNC/盘符绝对路径、`System32/AppData/Startup/Run`、`%APPDATA%`；对 `file://` 与用户属性路径做来源校验 | `url(../imgs/...)` 这类根内引用允许；Scene 包条目名不得含 `..`、绝对路径或隐藏段；`file://` 仅允许由 Wallpaper Engine 受信属性注入的值 |
| R07 隐藏、残留与打包卫生 | 提示/警告 | 点目录/点文件（`.idea/.git/.vscode` 等）、`.old/.test/.bak`、`.iml`、未被引用的脚本、零字节媒体、存档残留 | 扫描不得跳过隐藏文件；默认提示包体不干净，可在导入前剥离或标记开发者残留；恶意指标仍按 R01–R06 判定 |
| R08 Scene 包解析与 SceneScript | 阻止（结构异常）；提示（`localStorage`）；其余按 R03–R06 | 解析 `PKGV` 头与 TOC；校验条目偏移连续、总长不越界、条目数与解压/读取大小上限、条目名安全；提取 `.json/.vert/.frag` 及 `scene.json` 的 `script` 字段；SceneScript 只允许 WEColor/WEMath 等引擎模块 | 对 SceneScript 单独建规则：禁止 `eval/Function/require/import()`、网络、文件、进程 API；`localStorage` 作为引擎能力记录；未知/无法解析的包应警告而不是当安全包放行 |
| R09 Web 沙箱与 DOM 注入 | 警告（默认）；阻止（远程脚本） | 外部 `<script src>`、`ajax({dataType: script})`、动态 `createElement('script')` 的非字面量地址；远程数据进 `innerHTML/outerHTML/document.write/iframe.srcdoc`；旧版 jQuery 等前端库；`index.html` 注释与实际行为不一致 | Web 壁纸放独立 WebView：禁用 Node/文件系统直通、默认断网或域名白名单、强制 CSP、禁弹窗；对 `innerHTML` 赋远程值降级为警告并要求沙箱；远程脚本直接阻止 |
| R10 第三方库清点 | 提示 | 按指纹识别 jQuery、backstretch、particles、leoweather、Spine、gifuct-js 等及其版本；记录许可证与已知过时版本 | 显示第三方组件清单；对已知 CVE 的旧版本加权警告但不单独判恶意；已知安全库哈希加入白名单以减少噪声 |
| R11 Defender 二阶段自定义扫描 | 警告（检出时） | 仅在暂存副本上运行 `MpCmdRun.exe -Scan -ScanType 3 -File <staging> -CpuThrottling`；解析退出码 0/2 与威胁名；记录 `AntivirusSignatureVersion`、平台版本、耗时、是否超时；按需加 `-DisableRemediation` 做只读审计 | 设 30–120 秒超时、低 CPU 优先级、可取消；用户同意后运行，不阻塞导入主流程；Defender 不可用/被禁用/排除项命中/超时需明示「未验证」并转为警告；每次只扫新项目，不做全库同步扫描 |

**判定聚合**：任一 P0 命中 → **阻止**；无 P0 但有任一 P1 → **警告**（展示原因、允许用户确认后在沙箱中打开）；仅 P2/无命中 → **可安全播放**。解析失败、Defender 不可用或扫描超时属于「未完成验证」，不得显示绿色安全标记；未知类型按 Web 级别审查。

**对本库的预期落点**：R01、R02、R03、R06 无命中；R04、R05、R09 命中 1828698678 与 884307090，均判警告；R07 命中 884307090（`.idea`、备份、零字节）作为提示；R08 的 117 个包结构正常；51 个含 SceneScript 的项目中有 4 个使用 `localStorage`，仅作提示记录；R10 对 3818149086 与 884307090 给出第三方库清单但不单独拦截。

## 七、局限与建议

- 本次是只读静态审计：未执行任何壁纸脚本，未进行动态沙箱行为观测、未解码视频流，也未联网访问报告中的任何 URL；混淆代码只完成关键字符串表/压缩壳的静态还原，不能等同于完整语义证明。
- Defender 未扫描整个壁纸库（按要求）；`-CheckExclusion` 因非管理员权限失败，无法确认目标是否在排除项内；已有 114 条历史检测与 1 条 `HackTool:Linux/RedTeamToolkit!AMTB` 威胁记录为扫描前状态（未核对来源）。产品内若依赖 Defender，需检测权限、服务状态、签名时效和排除项。
- 建议对 884307090 与 1828698678 在隔离虚拟机/受限 WebView 中做动态复核，默认在普通桌面不以可访问本地文件的权限运行；对 3818149086 保留 Web 沙箱即可。
- 创意工坊项目可能自动更新；产品应记录项目目录内容哈希并在更新后重新扫描，避免一次审计结果长期复用。完成一次真正的 Defender 全库扫描可在用户空闲时以低优先级、分批执行，或先依赖本报告的静态规则筛选。

## 附录 A：项目级 ID/类型清单

**阻止（0）**：无

**警告（2）**：884307090（Web）、1828698678（Web）

**可安全播放（175）**

- Video（56）：821372791、827148653、1300631644、1379471429、1477067414、1518327913、1769463954、1917321587、1988879678、2030884787、2030915417、2093825527、2118331982、2131095242、2203221773、2295359111、2319997662、2358176341、2432474280、2443577745、2458768577、2475753183、2531776421、2546972216、2568376921、2576393729、2632001583、2639991248、2760537394、2764073490、2784373873、2801695459、2811910042、2862067264、2863536219、2865839502、2870785930、2889707862、2890078115、2891310910、2897859586、2917302436、2963542594、2964057364、2965220991、3002317425、3008098324、3045773500、3088570418、3109356538、3195247761、3200580081、3314492008、3323190978、3386670851、3387212297
- Scene（117）：833227004、1155728109、1227635514、1355236618、1402489901、1700185292、1710116486、1866415846、1877396207、1921212781、1959836574、1988248736、1994794519、1998959940、2004228732、2049212795、2055397595、2087145135、2131872317、2137074114、2157472615、2157756009、2169968659、2258972713、2275426628、2290849697、2342510808、2347484937、2420486886、2468489223、2581587068、2591979335、2592250956、2638328545、2704773569、2732970377、2757590678、2791094400、2812806555、2812808677、2817312257、2817789474、2819375228、2825708331、2837223712、2846251564、2853809582、2872073902、2891007057、2898604087、2902406982、2933705772、2939983770、2940340277、2944706695、2951644984、2956934723、2964778792、2964904707、2965875017、2965962234、2977714774、2995369775、3009222503、3013647681、3017315608、3018519288、3021850803、3022848405、3027070417、3028473503、3029439711、3040018752、3041141065、3045712259、3052140110、3064634330、3073496639、3085055590、3094852179、3094882615、3112078378、3115845558、3116066389、3134783381、3171024295、3192138404、3235984631、3259805340、3260236763、3279667428、3283902029、3287654481、3304382950、3306613828、3307611443、3324181838、3339082757、3346715292、3351163962、3364579588、3369640131、3385676097、3388158617、3400169513、3409595232、3411438230、3413921910、3418185490、3432180437、3437487219、3451125409、3464637529、3469390911、3510531097、3524684577、3846170330
- Web（1）：3818149086
- Preset（1）：3309112190（依赖 2902406982，已在库）
