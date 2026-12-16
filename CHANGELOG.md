# 更新记录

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
