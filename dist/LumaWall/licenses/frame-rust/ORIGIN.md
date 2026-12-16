# frame-rust 播放内核来源与许可

本应用不自带 Wallpaper Engine 的渲染器。场景、网页、GIF、图片与视频的桌面呈现由 [frame-rust](https://github.com/aliumutidiz/frame-rust) v2.1.1 的隐藏工作进程 `frame-tools.exe` 完成，LumaWall 只负责单窗口管理、导入、安全检测、排版与轮播计时。

| 文件 | SHA-256 |
| --- | --- |
| frame-rust-v2.1.1-win64-portable.zip | `db5d144b9b88aaa6efd5248cba1b044b2d4dd85e9ae2294d17c94d950fba4b4d` |
| bin/frame-tools.exe（18,495,488 B） | `f612c47e397ba4fa5b17da804625b8d2afca59827fecaa53c21fd980b5373516` |
| bin/libmpv-2.dll（102,971,904 B） | `f15d51a656379cf2a4dd6f2a35ef09725856c117f8ef8ffdc23c8c658f10f977` |

- 上游 tag：`v2.1.1`，commit `ddd0806ec33dfe6734740dc4bb8fff920ed1b7a6`。
- 下载来源：GitHub Release `https://github.com/aliumutidiz/frame-rust/releases/tag/v2.1.1`。
- 完整性：压缩包哈希与 Release 的官方 `SHA256SUMS.txt` 一致；三个 PE 均未做 Authenticode 签名，因此哈希锁定比签名更关键。
- 许可：frame-rust 为 MIT OR Apache-2.0（见同目录 `LICENSE-MIT`、`LICENSE-APACHE`）；随包 `libmpv-2.dll` 为 LGPL-2.1-or-later，Symphonia 为 MPL-2.0，全文见 `LICENSE-LGPL-2.1.txt`、`LICENSE-MPL-2.0.txt`，其余见 `THIRD_PARTY_NOTICES.txt`。
- `libmpv-2.dll` 由 frame-rust 在运行期动态加载；你可以替换 `engine/libmpv-2.dll` 为兼容的 LGPL 构建，或删除它（场景、GIF、图片仍可播放，视频会启动失败）。上游 mpv 构建来源：<https://github.com/zhongfly/mpv-winbuild>。
- `frame-rust.exe`（它的管理器界面）没有随本项目分发；本项目只使用 `frame-tools.exe` 和 `libmpv-2.dll`。
- 已知边界：frame-rust 是第三方清洁室实现，复杂场景效果可能与 Wallpaper Engine 不完全一致；实测中有场景报告跳过部分图层/特效。上游 README 也提示多通道效果、3D 光照/阴影/SSAO、自定义 GLSL 和旧版 Live2D 的兼容性限制。
- 安全边界：SceneScript 在 worker 进程内由 QuickJS 运行，有 32 MiB 堆 / 50 ms 单次调用限制但没有文件/网络/命令 API；Web 壁纸运行在 WebView2 中，可访问外网，因此 LumaWall 把全部网页壁纸标为“需要留意”，应用类 `.exe` 壁纸一律阻止。
- 详细验证见 `docs/research-renderer.md`；原始 LGPL/MPL 要求以许可证正文为准。
