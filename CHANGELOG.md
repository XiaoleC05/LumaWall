# 更新记录

## 1.1.1 — 2026-12-18

- `fix(wallpaper-switch)` #9：壁纸切换改为热切换。新 worker 用独立命名的 `--ready-event` 隐藏启动，首帧就绪并接管后才异步退役旧 worker；不再在 UI 线程同步 `waitForFinished`，也不让旧 worker 的 Drop 刷新桌面。每个 worker 独立 Job Object；视频/网页/图片在 ready 事件后保留 350 ms settle。新候选启动失败、提前退出或 60 秒未就绪时，旧壁纸、旧 PID 与 `activeKey` 保持不变；无替代 worker 的停止/退出仍保留优雅停止与 1.5 秒超时回退。
- 工程：新增 `buildWorkerArguments`（`lumawall_core`）与 `--auto-next-delay <ms>` 自动化参数；新增 9 项启动参数单测，共 135 项断言。
- 回归：135 项单测全部通过；真实桌面探针在 Scene→Scene、Scene→Video、Scene→Web、Video→Scene 和 60 秒自动轮播切换中可见壁纸窗口从未归零（0 次空窗、0 次 UI 超时，切换阶段 UI 最大往返 17.5 ms）；候选路径无效时旧壁纸与 `activeKey` 保持不变；自动退出/暂停/退出后无 `LumaWall` 或 `frame-tools` 残留。重新打包 `dist/LumaWall-1.1.1-win64.zip`。
- 文档：更新 README、`docs/verification.md` 的 1.1.1 热切换回归；自动化参数新增 `--auto-next-delay`。

## 1.1.0 — 2026-12-17

- `feat(tray-autostart)` #6：新增开机自启动（HKCU Run 的 `LumaWall` 值，`--autostart` 静默进入托盘并恢复壁纸）、系统托盘菜单（打开 / 退出）、关闭窗口留在托盘继续播放、按数据目录单实例唤醒已有窗口；控制面板新增「开机自启动」「关闭窗口后留在托盘」开关。
- `perf(tray-memory)` #7：主界面延迟到首次打开时才构建；关闭到托盘时销毁整个 UI 树、清空 QPixmapCache 并停止隐藏态的内存轮询/倒计时刷新，随后交还物理工作集；重新打开按需重建并恢复搜索/筛选/选中状态。
- 内存（同机 PrivateWS / PrivateBytes）：`--autostart` 空闲托盘 28.2/32.2 MB → 0.34/6.66 MB；关闭到托盘（关闭前可见 34.4 MB）→ 2.77/37.44 MB（提交由堆保留、页面已换出）；隐藏态活动场景 UI 0.58 MB、worker 保持运行；可见空闲窗口内存持平。
- 回归：126 项单测全部通过；自启动开关写入/移除注册表、`closeToTray=false` 退出、关闭到托盘后唤醒约 0.22 秒、隐藏态自动轮播与活动 worker 连续播放、`--auto-quit` 清理均通过；重新打包 `dist/LumaWall-1.1.0-win64.zip`。
- 文档：更新 README、`docs/performance.md`、`docs/verification.md`；开发参数新增 `--auto-toggle`、`--auto-quit`、`--auto-tray-cycle`、`--autostart`。

## 1.0.1 — 2026-12-17

- `perf(ui-memory)`：缩略图/预览改为按实际绘制像素缓存（QPixmapCache 上限 6 MB），卡片与预览只保存绘制字段，图标按尺寸/颜色缓存。
- `perf(ui-performance)`：搜索与筛选复用常驻卡片池；状态 pill、当前壁纸文本、按钮文本/图标/样式仅在值变化时更新；新增 `--bench-ui` 与 `--auto-search` 开发参数。
- `perf(memory-monitor)`：内存读数合并为单次系统进程快照，去掉每次 2 秒周期的重复全量快照与临时缓冲分配。
- `perf(steam-import)`：Steam 一键导入读取 Wallpaper Engine `workshopcache.json`，只导入当前账号「已安装」的工坊壁纸；缓存缺失或损坏时回退全量导入并提示。
- 文档：新增 `docs/performance.md`（方法、A/B 数据、限制、复现），更新 README、验收记录与 118 项单测；重新打包 `dist/LumaWall-1.0.1-win64.zip` 与 SHA-256。
