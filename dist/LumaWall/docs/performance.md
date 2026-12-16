# LumaWall 内存与性能复测

本文件记录 1.0.1 相对 1.0.0（提交 `fabc9d0`）的交互/内存 A/B 实测，以及 1.1.0 托盘常驻与开机自启动的内存复测；两组数据均来自同一台测试机。

## 环境与数据

- 系统：Windows 11 x64（Build 26300），单显示器 1920×1080，NVIDIA GeForce RTX 4070 SUPER，32 GB 内存。
- 构建：Qt 6.11.0（MinGW 13.1.0）、CMake 3.30.5、Ninja，Release；两版使用同一套 `-Wall -Wextra` 编译选项。
- 基线二进制：由 `fabc9d0` 源码构建，仅叠加与 1.0.1 相同的 `--bench-ui` 计时驱动；1.0.1 为四组优化提交之后的 `build/LumaWall.exe`（发布前仅再改版本号与文档，二进制逻辑不变）。
- 数据集：`ui35` 为清理后的 35 项已安装壁纸库副本；`ui177` 为清理前 177 项库备份；`ui35-active` 在 `ui35` 基础上设 `activeKey=steam:2964778792`、`playbackEnabled=true`。所有计时都使用独立 `--data-dir`，不读写正式用户数据；除活动播放用例外均关闭播放与轮播。

## 方法

- 内存：`PrivateWS` 取自 `NtQuerySystemInformation(SystemProcessInformation)` 的 `WorkingSetPrivateSize`（任务管理器「专用工作集」口径，单位 MB）；`PrivateMB` 为同结构 `PrivatePageCount`；另记 `WorkingSetSize` 与句柄数便于判断状态。
- 窗口状态：Qt 窗口获得焦点时会加载输入法相关模块，进程约多 100 个句柄和约 5 MB 专用工作集（实测 786–798 句柄为未聚焦态，902–912 句柄为聚焦态）。两版对比在相同状态下进行，主表为聚焦态 4 轮均值；也记录了未聚焦态的复测值。
- 启动后在约 1.6–4.6 秒间稳态采样，每轮 5 秒；不调用 `EmptyWorkingSet` 等裁剪手段。
- 交互耗时：`LumaWall.exe --data-dir <dir> --bench-ui <out.json>` 通过 `QMetaObject::invokeMethod` 驱动真实槽函数。`search_slot` 为 20 次查询（含清空搜索）的 `onSearchChanged` 纯槽耗时，`search_avg` 含随后 3 次事件循环处理与绘制；`filter_slot` 为 6 个筛选切换的 `onFilterChanged` 纯槽耗时；`select_avg` 为 8 张卡片点击；`memory_tick_avg` 为连续 10 次 `onMemoryTick` 平均值。3 轮基线/优化交替运行。
- 活动播放 CPU：`ui35-active` 开启自动轮播（30 分钟，只为触发每秒倒计时），两版各跑 3 轮，每轮在 worker 启动后约 3 秒采样 UI 进程 CPU 时间，8 秒后再取一次；worker 进程 CPU 不计入该数值。
- Steam 导入：各用全新临时数据目录运行 `LumaWall.exe --data-dir <dir> --auto-import --exit-after 6000`，从进程启动计时到首次写出非空 `library.json`；两版各 2 轮交替，并核对导入 ID 集合与 `workshopcache.json` 是否一致。

## 内存结果

**界面专用工作集（未播放）**

| 数据 | 状态 | 1.0.0 | 1.0.1 | 变化 |
| --- | --- | ---: | ---: | ---: |
| 35 项 | 聚焦，4 轮均值 | 43.82 MB | 40.48 MB | −3.34 MB（−7.6%） |
| 35 项 | 聚焦，最终回归 A/B（2 轮） | 43.80 MB | 40.69 MB | −3.11 MB（−7.1%） |
| 35 项 | 未聚焦，2 轮均值 | 38.84 MB | 35.66 MB | −3.18 MB（−8.2%） |
| 177 项 | 聚焦，4 轮均值 | 46.38 MB | 43.70 MB | −2.68 MB（−5.8%） |
| 177 项 | 未聚焦，3 轮均值 | 41.56 MB | 38.71 MB | −2.85 MB（−6.9%） |

同组 35 项聚焦 4 轮实测：`PrivateMB` 49.30→46.38 MB（−5.9%），`WorkingSetSize` 约 109.7→106.3 MB；177 项聚焦 4 轮：`PrivateMB` 51.75→49.10 MB（−5.1%）。

**活动场景（含渲染进程树）**

| 版本 | 界面 | 桌面渲染（worker 树） | 合计 |
| --- | ---: | ---: | ---: |
| 1.0.0 | 40 MB | 35 MB | 75 MB |
| 1.0.1 | 37 MB | 35 MB | 72 MB |

数值为界面右下角「实时内存 · 专用工作集」显示值（整数 MB），场景 `steam:2964778792`，各截图一次；两版渲染 worker 专用工作集均为 35 MB，说明界面侧下降约 3 MB，渲染内核未改变。

## 交互与效率结果

| 指标（3 轮均值） | 1.0.0 | 1.0.1 | 变化 |
| --- | ---: | ---: | ---: |
| 35 项：搜索槽 `search_slot` | 1.71 ms | 0.92 ms | −46% |
| 35 项：搜索含重绘 `search_avg` | 7.37 ms | 6.61 ms | −10% |
| 35 项：筛选槽 `filter_slot` | 1.61 ms | 0.79 ms | −51% |
| 35 项：筛选含重绘 `filter_avg` | 8.52 ms | 7.59 ms | −11% |
| 35 项：卡片选择 `select_avg` | 10.10 ms | 7.71 ms | −24% |
| 177 项：搜索槽 `search_slot` | 4.92 ms | 2.63 ms | −47% |
| 177 项：搜索含重绘 `search_avg` | 13.98 ms | 11.16 ms | −20% |
| 177 项：筛选槽 `filter_slot` | 4.58 ms | 1.18 ms | −74% |
| 177 项：筛选含重绘 `filter_avg` | 12.40 ms | 8.36 ms | −33% |
| 177 项：卡片选择 `select_avg` | 8.13 ms | 6.84 ms | −16% |

对应改动：搜索/筛选复用常驻 `WallpaperCard` 池，只重排可见集合并重置滚动条；状态 pill、当前壁纸文本与按钮签名只在值变化时写回 Qt 控件。单次查询仍要支付 Qt 布局和局部重绘成本，因此纯槽耗时降幅大于含重绘均值。

**内存采样与界面 CPU（活动 worker）**

| 指标 | 1.0.0 | 1.0.1 | 说明 |
| --- | ---: | ---: | --- |
| `onMemoryTick` 连续 10 次均值（2 轮） | 23.01 / 11.61 ms | 7.17 / 7.20 ms | 旧版每次读数做 3 次全系统快照；1.0.1 只做 1 次并复用同一结果 |
| 倒计时期间 UI CPU / 8 秒（3 轮均值） | 0.099 s（0.14/0.11/0.05） | 0.052 s（0.05/0.06/0.05） | 仅 UI 进程；同时有活动场景 worker |
| 同轮 UI 专用工作集观察值 | 38.0–39.2 MB | 35.6–36.5 MB | 首轮 40.75 MB 属系统波动 |

未激活 worker 时旧版本来就只采样自身进程一次（约 4 ms），所以该收益只在有壁纸播放时出现；活动播放是常规使用状态。

**Steam 一键导入（真实 35 项已安装集合）**

| 版本 | 写出 35/177 项库耗时 | 导入项目数 | 进程 CPU |
| --- | ---: | ---: | ---: |
| 1.0.0 | 2261 / 3168 ms | 177 | 1.75 / 1.88 s |
| 1.0.1 | 1397 / 1428 ms | 35 | 0.98 / 0.98 s |

耗时含应用启动与 500 ms 自动化延迟；1.0.1 产物 ID 集合与 `workshopcache.json` 的 35 个已安装项完全一致（`Compare-Object` 无差异）。旧版导入 177 项中包含 142 个其他账号/未安装目录。

## 功能回归

- `build/lumawall_tests.exe`：`ALL TESTS PASSED checks=118 failures=0`（新增已安装缓存解析、数字/字符串/路径 ID、过滤计数、损坏缓存回退断言）。
- 重新导入现有 35 项库：`library.json` 与 `security-report.json` 均保持 35 项，不再带回 142 项。
- 实际应用 `steam:2757590678`：出现 `frame-tools` worker，界面显示「正在桌面播放」与「界面 + 桌面渲染」内存；退出后无残留 worker。
- `--auto-pause`：`playbackEnabled=false`、worker 退出并清理，库保持 35 项。
- 截图核对默认库、搜索 `4K`（显示 6 / 35）、无结果（显示 0 / 35 与空态）、177 项搜索 `天气`（2 / 177）及活动播放状态，缩略图、徽标、详情、选中态一致。

## 复现

```powershell
# 交互基准：独立数据目录应为清理后的库副本，且 settings.json 关闭播放与轮播
build\LumaWall.exe --data-dir <独立数据目录> --bench-ui <输出.json>

# 筛选态截图
build\LumaWall.exe --data-dir <独立数据目录> --auto-search 4K --capture <输出.png> --capture-delay 1200

# 导入实测（1.0.1 应得到 35 项）
build\LumaWall.exe --data-dir <全新临时目录> --auto-import --exit-after 6000
```

1.0.0 基线由 `git worktree add <dir> fabc9d0` 后叠加相同的 `--bench-ui` 驱动并编译得到；两次运行使用同一 Qt 运行时路径。原始每轮 JSON 与截图保存在测试机临时目录，不随发布包分发。

## 1.1.0 托盘常驻、自启动与按需 UI 复测

环境与上节相同。对照为 1.1.0 第一阶段提交 `37fe9b0`：已支持托盘/自启动/单实例，但界面仍在构造时预构建、关闭窗口只 `hide()`；优化后为 `e76b45a`（发布前仅再改版本号、文档与打包）。数据目录使用 `ui35` 副本，设 `activeKey=""`、`playbackEnabled=false`、`autoRotate=false`、`closeToTray=true`；活动场景用例设 `activeKey=steam:2964778792`、`playbackEnabled=true`、`autoRotate=false`。每个场景等待窗口/worker 稳定后采样，指标仍为同一系统快照的 PrivateWS / PrivateBytes（MB）。

| 场景 | 对照：预构建 UI 仅隐藏（`37fe9b0`） | 1.1.0（`e76b45a`） | 变化 |
| --- | ---: | ---: | ---: |
| `--autostart` 空闲托盘（窗口从未显示） | 28.20 / 32.19 | 0.34 / 6.66 | PrivateWS −98.8% |
| `--autostart` 活动场景（仅 UI 进程） | 28.23 / 32.36 | 0.58 / 6.15 | PrivateWS −97.9% |
| 关闭窗口到托盘（关闭前可见 34.39 / 38.68） | 36.92 / 41.27 | 2.77 / 37.44 | PrivateWS −92.5% |
| 可见空闲窗口 | 35.67 / 40.34 | 35.82 / 40.43 | 基本持平（+0.15 MB） |

说明：

- 1.1.0 在界面从未显示时不调用 `buildUi`；关闭到托盘时销毁整个 `centralWidget`、卡片池与按钮组，清空 `QPixmapCache`，重置全部 UI 指针并停止内存/提示计时器，随后调用 `SetProcessWorkingSetSize(-1, -1)` 把不再使用的物理页交还系统。可见窗口新增两个开关后内存与对照持平。
- 关闭到托盘后的 PrivateBytes 仍约 37 MB：这些是 Windows 堆保留的空闲私有提交（已被换出，不属于活动工作集），重新打开窗口时由新界面按需复用。唤醒后立即用 `window.grab()` 截图时界面读数为 13 MB，继续操作/重绘会按需回涨；`--auto-tray-cycle` 截图确认搜索 `4K` 保持 6/35。
- 活动场景隐藏态 UI 0.6 MB，worker 进程树实测 34.5–38.2 MB（随场景加载与系统裁剪波动）；关闭到托盘后 worker PID（实测 18548）保持不变并继续播放，`--auto-quit` 退出码 0 且 worker 清理干净。
- 隐藏态开启倒计时时 UI CPU 8 秒增量低于 15.6 ms 计时精度（记为 0.00 s）；此前可见倒计时口径为 0.052 s/8 s。可见界面 `--bench-ui` 单轮 sanity（ui35）：`search_slot` 0.80 ms、`filter_slot` 0.78 ms，与 1.0.1 结果一致。
- 托盘关闭后重新打开窗口，原先选中的壁纸、搜索词、筛选与卡片状态恢复；`--auto-tray-cycle` 抓取的重建后截图与关闭前界面一致（仅内存读数变化）。

本轮回归：`build/lumawall_tests.exe` 通过 126 项断言（新增自启动命令/注册表临时值与 `closeToTray` 往返）；UI 开关写入 HKCU Run 的命令为 `"<build exe>" --autostart` 并能关闭移除；`closeToTray=false` 时关闭窗口正常退出；`--autostart` 二次启动约 78–1116 ms 内退出且不唤醒隐藏窗口；关闭到托盘后再次启动在约 222 ms 唤醒已有实例；隐藏态 1 分钟自动轮播在 60785 ms 切换（`steam:2964778792` → `steam:3464637529`），产生 2 个 worker 并在退出后清理。

复现托盘相关场景：

```powershell
# 静默托盘启动（独立数据目录；--exit-after 只用于测试自动退出）
build\LumaWall.exe --data-dir <独立数据目录> --autostart --exit-after 9000

# 关闭到托盘 → 唤醒 → 重建界面并抓图（搜索态可选）
build\LumaWall.exe --data-dir <独立数据目录> --auto-tray-cycle --auto-search 4K --capture <输出.png> --capture-delay 900

# 通过真实 UI 开关路径切换自启动（会写/删 HKCU Run 的 LumaWall 值，验证后可用同命令切回）
build\LumaWall.exe --data-dir <独立数据目录> --auto-toggle autoStartToggle --exit-after 3500
```

## 限制

- 单机、单显示器、少数轮次（内存 2–4 轮、交互 3 轮、CPU 3 轮、导入 2 轮）；工作集受 Windows 内存裁剪、输入法加载与后台应用影响，绝对数值不宜直接跨机器比较。
- 纯槽耗时与含重绘耗时是两种口径，均已列出；实际体验还取决于 GPU 驱动与桌面合成。
- 未改第三方 `frame-tools.exe`/`libmpv-2.dll`，因此视频、图片/GIF、网页壁纸的渲染内存与首版一致，本次没有逐类重测。
- `workshopcache.json` 由 Wallpaper Engine 在启动时刷新；如刚订阅后未打开过 Wallpaper Engine，导入会按缓存中的旧集合处理，重新打开 Wallpaper Engine 后再导入即可更新。
- 托盘态内存依赖 Windows 工作集裁剪；PrivateBytes（提交）不会因 `SetProcessWorkingSetSize` 降低，只是空闲页被换出。聚焦窗口的输入法模块加载、后台显卡驱动与内存压缩都会影响绝对值。
- 1.1.0 未逐项重测视频、图片/GIF、网页等渲染内核内存；关闭到托盘/无 UI 时界面侧节省与场景无关。
