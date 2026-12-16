# 更新记录

## 1.0.1 — 2026-12-17

- `perf(ui-memory)`：缩略图/预览改为按实际绘制像素缓存（QPixmapCache 上限 6 MB），卡片与预览只保存绘制字段，图标按尺寸/颜色缓存。
- `perf(ui-performance)`：搜索与筛选复用常驻卡片池；状态 pill、当前壁纸文本、按钮文本/图标/样式仅在值变化时更新；新增 `--bench-ui` 与 `--auto-search` 开发参数。
- `perf(memory-monitor)`：内存读数合并为单次系统进程快照，去掉每次 2 秒周期的重复全量快照与临时缓冲分配。
- `perf(steam-import)`：Steam 一键导入读取 Wallpaper Engine `workshopcache.json`，只导入当前账号「已安装」的工坊壁纸；缓存缺失或损坏时回退全量导入并提示。
- 文档：新增 `docs/performance.md`（方法、A/B 数据、限制、复现），更新 README、验收记录与 118 项单测；重新打包 `dist/LumaWall-1.0.1-win64.zip` 与 SHA-256。