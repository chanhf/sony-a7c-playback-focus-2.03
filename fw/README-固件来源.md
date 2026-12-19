# 固件来源（fw/）

本仓库**不打包** Sony 固件二进制。构建/复现需要以下 4 个 .so，请从自己的 A7C **FW 2.03**
（build `39119_08.2026013101`）固件解包中自行取得并放到 `fw/`：

| 文件 | 用途 | 大小 | SHA-256 |
|---|---|---|---|
| `libObj.so` | hook1 目标 / wgtsys 绘制 API / 方向事件数据 | 21,285,392 B | `a05b335ef505cc830d1f7fbead792eca4e77dbdb4e642d2225bd9983201ddfa8` |
| `viewUnified2.so` | 页面状态 getCurrentViewPbBase/getViewModel 等 | 13,605,332 B | `236532d4434ceaf5b575aca284fbdca99c8bb4cf2eea638c3f2064feb3182d77` |
| `libInfraFsys.so` | hook0 目标（Fsys_Read 入口，文件系统读） | 428,492 B | `90c6a1bf97c292634b00acb5b4c612e5120ed5996a281b683cec89010ace437b` |
| `libdig_level.so` | 水平仪服务（roll double 位于 rw+0x3c8） | 26,732 B | `20e0bc1a07cdcfc5ec37da5214b725568e21fab0001287e13119d9b4cfe796cd` |

- `libInfraFsys.so` 必须是 **0700_part_image**（正式固件）那份（428,492 B）；`0400_updater` 里的同名库是旧版、hook 字节不匹配。
- 解包路径示例：`firmware.tar_unpacked/0700_part_image/dev/nflasha15_unpacked/lib/`。
- `mt2mod.py --lib-root fw` 会从 `libInfraFsys.so` / `libObj.so` 取 hook 处 12 B / 8 B 原厂字节做校验，缺失会报错。