# A7C 回放焦点显示模块 · 交付总览（DELIVERY）

> 项目：ILCE-7C（A7C，FW 2.03）相册回放单张全览显示对焦框（绿色 18×12，竖持自动旋转 12×18）
> 形态：**SMOD v2 模块** `回放焦点显示.mod`（SD 卡 `mods/` 加载，AUTO_ON 默认开启，不靠触摸触发）
> 状态：**已真机验收**（2026-12-20，JPG/ARW、切格式/翻旧照片、横竖持、菜单/索引页隐藏全部通过）
> 归档日期：2026-12-20

---

## 0. 一页速览

| 项 | 结论 |
|---|---|
| 目标机身 | ILCE-7C（A7C），FW 2.03 / `39119_08.2026013101`（Cortex-A5，无 NEON） |
| 交付件 | `build/回放焦点显示.mod` — 13740 B，sha256 `f527795e362de7dc73b9c6e84dc6b113381cb24631142cdf7ce7949507daa113` |
| 容器 | SMOD v2，name=`回放焦点显示`，flags=`0xC`(RELOC\|AUTO_ON)，code 13232 B，bss 8384 B |
| 钩子 | 3 个：`libInfraFsys.so+0x19088`（Fsys_Read 入口，12 B）、`libObj.so+0x6184B4`（postMousePress 尾 bl，8 B）、`libInfraFsys.so+0x1E57C`（Fsys_Open 入口，12 B） |
| 重定位 | RLC1：4 库 / 45 条（= `g_tbl[45]` 全部表项） |
| 数据来源 | EXIF MakerNote `0x2027`(refW,refH,cx,cy) + `0x2037`(fw,fh)；JPG / ARW 通吃 |
| 页面判定 | `getCurrentViewPbBase()==0x10`（单张全览）且 `getMenuExistenceStatus()`（bit1）==0 才显示；索引页/菜单页不显示 |
| 格式判定 | `Fsys_Open` 路径分类：DCIM 非 THMBNL，`.jpg/.jpeg/.jpe`→JPG，`.arw`→RAW，其它→隐藏；按「格式+文件名哈希」查 `g_media` 记录表 |
| 横竖持 | `libdig_level` rw +0x3c8 double roll，\|roll\|>45° → rot=1/2，框 12×18 旋转重定标 |
| 依赖 | mlv2 core（sony-a7c-open-plugin）+ FW 2.03 适配层（sony-a7c-fw203-adapter） |
| 回滚 | SD 卡删掉 `mods/回放焦点显示.mod` 后重启（或关机拔卡）即可；不写任何系统分区 |

---

## 1. 包内结构

```
a7c-playback-focus/
├─ README.md                项目说明（上下游/机制/坑/构建/限制）
├─ DELIVERY.md              ← 本文件
├─ src/                     pb_focus_mod.c / pb_hooks.S / pb_tbl.h / pb_focus.ld
├─ tools/                   build_pbfocus_mod.py / verify_mod.py / emu_smoke_test.py / host_probe_test.c / align_probe_test.py
├─ offsets/maps_live35.txt  构建会话 maps 快照
├─ fw/                      SHA256.txt + README-固件来源.md（.so 不入库）
├─ docs/踩坑摘录.md         坑点摘录
└─ build/                   回放焦点显示.mod（★交付件） + pb_focus_mod.report.md
```

`fw/` 里 4 个 .so 不入库（21 MB+13.6 MB 太大），SHA-256 与取得方式见 `fw/SHA256.txt` / `fw/README-固件来源.md`。

---

## 2. 验收记录（离线 + 真机）

| 检查 | 结果 |
|---|---|
| zig 构建 | `zig cc`（arm-linux-gnueabihf / cortex_a5 / `-mfpu=vfpv3-d16` / **`-Xclang -target-feature -Xclang -neon`** / Thumb-2 / `-fPIC` / `-fvisibility=hidden`）通过，无 `.got/.plt` |
| ISA 审计 | `neon_audit` 通过：`.ARM.attributes` 无 `0c 02`(Advanced_SIMD_arch)；沿控制流可达指令无 NEON / q 寄存器 / d16–d31（真机 Cortex-A5 无 NEON，见 §7） |
| ELF 形状 | `.text` 0x0..0x309C（12444 B）+ `.rodata` 0x309C..0x32FB（607 B）+ `.data` 0x32FC..0x33B0（180 B）+ `.bss` 0x33B0..0x5470（8384 B）；payload 13232 B = `__bss_start` |
| g_tbl 校验 | 45 项初值与源码逐一相等（build 脚本断言） |
| mt2mod 严格模式 | 全部 `[OK]`：地址台账无冲突、FNV 一致、on 入口非裸 `bx lr`、hook 落声明区间、替换块外指令原样、ldr.w 全命中池槽、数据区 45/45 登记、整段可干净反汇编、重定位仿真 45/45 ✓ |
| 重定位仿真 | 45 条逐条回算 == 原运行时地址（恒等改写）；hook0/hook1/hook2 回算 == 0x4B10088 / 0x6A4A4B4 / 0x4B1557C ✓ |
| verify_mod.py | 头/flags/模板/原厂字节/RLC1 hash/45 条指回声明库/on-off 带 Thumb 位 全 `[OK]`；三个 hook 入口反汇编核对跳转目标精确 |
| emu_smoke_test.py | Unicorn 冒烟全部 OK（T 表/N 从 `src/pb_tbl.h` 现读） |
| 地址台账 | `modkit/used_addrs.json` 已登记「回放焦点显示」：libInfraFsys.so+0x19088(12)、libObj.so+0x6184B4(8)、libInfraFsys.so+0x1E57C(12)，与其它模块无冲突 |
| 真机 | RAM 注入多轮定位（dh462~dh477）→ SD 模块真机验收：JPG/ARW 绿框在焦点、18×12（竖持 12×18）、切格式/翻旧照片不串位、框不消失、菜单/索引页不露框 |

---

## 3. 上机步骤

1. 确认机身已装 2.03 适配器底座（SD 卡有 `mods/` 目录加载能力）。
2. 把 `build/回放焦点显示.mod` 拷到 SD 卡 `mods/` 下；开机进菜单 → Mods，应看到「回放焦点显示」并已默认开启（AUTO_ON）。
3. 进相册 → 单张全览（JPG 或 ARW 均可）→ 应出现绿色对焦框（18×12 在焦点位置）；
   切 ARW↔JPG、翻到已缓存照片 → 框位置随照片更新；转竖持 → 框变 12×18 并跟着画面位置走；
   进相册索引页、打开菜单 → 框消失。不需要额外触屏 attach。
4. 验证日志可选：模块日志写 `/setting/zvc/fx.log`（需 `/setting/zvc/fx_dbg` 存在才开；含 `MOD ON` / `OP <kind> <名>` / `POK` / `SHOW` / `HIDE k|menu|other` / `MNUE <v>`）。
5. 回滚：删掉 SD 的该 `.mod` 重启即可（或菜单 Mods 里关掉）。

---

## 4. 模块结构速查（排障用）

- `g_tbl[45]`（`.data` @ code+0x32FC）表项顺序见 `src/pb_tbl.h`：
  libObj 函数 0..27、libObj 数据 28..31、hook1 orig/epi 32..33、vu2 34..36/39..40、libObj gfx 37..38、
  `T_FSREAD12` 41、`T_DL_ROLL` 42、`T_FSOPEN12` 43、`T_GET_MENU` 44（`T_N=45`）。
- `g_scr`（bss，状态区）：沿用 8 槽环（槽[1]=ok 槽[2]=stage(6=成功) 槽[3..9]=refw,refh,cx,cy,ori,fw,fh）。
- `g_media[32*16]`（bss 记录表，按 `hash&31` 分桶）：`e[0]`=tag(文件名 stem FNV-1a，最后写)、`e[1]`=kind(1 JPG/2 RAW)、
  `e[2..8]`=refw,refh,cx,cy,ori,fw,fh、`e[9]`=ok(1 有焦点/2 无焦点)。
- `fx_classify_open(path)`：仅 `A:\DCIM\...` 且不含 `THMBNL` 才算；`.jpg/.jpeg/.jpe`→1，`.arw`→2，其它 DCIM→3（隐藏）；
  非 DCIM（如 `A:\PRIVATE\M4ROOT\STATUS.BIN`）忽略。`fx_open_hit` 写 `g_name[kd]`、`g_cur_kind=kd`。
- probe 提交（POK 与 PF 两处，在写 slot[15]=sig 之前）把 `g_name[type==1?1:2]` 戳进
  `g_sig_hash[(sig-1)&7]` 和 `g_media` 对应桶。
- `fx_tick`：`pbopen` → `pvb!=0x10` 隐藏(HIDE pvb) → `getMenuExistenceStatus()!=0` 隐藏(HIDE menu) → 读 roll 判 rot →
  `g_cur_kind` 为 1/2 时查 `g_media[(hash&31)*16]`（ok=1 画框、ok=2 隐藏 NOF、无记录隐藏等读盘；kind=3 隐藏 other）→
  `g_cur_kind==0` 回退旧「最新已提交槽」逻辑 → `map_focus` → 清画布 → `draw_box` → commit。
- hook0 栈帧：ENTRY push {r0-r7,lr}；`fx_tramp` 的 `push.w {r4-r11,lr}` 兼任原厂序言第 1 条指令（`mov r4,r2` 护住 len）；
  `fx_post` 里 `[sp,#0x18]=r1(buf)`、`[sp,#0x1c]=r2(len)`；尾段 `pop {r4-r7,lr}` 后读 `[sp,#4..#0x20]`、`add sp,#0x24`、`bx lr`（r0=Fsys_Read 返回值）。
- hook1：`fx_hook1_entry` push {r0-r3,r4,lr} → bl fx_attach → `movs r0,#T_HOOK1_ORIG; bl fx_ptr; mov r12,r0` →
  `pop {r0-r3,r4,lr}` → `adr.w lr=fx_hook1_ret|1` → `bx r12` 跳 `libObj+0x6183A5`；ret 补 `add.w r7,r7,#0x14` → 跳 `libObj+0x6184BD`。
- hook2：`fx_hook2_entry` → `fx_open_hit(r1=path)` → `fx_tramp2` 复原
  `push.w {r4-r8,sb,lr}; mov r5,r1; mov r4,r0; mov r8,r2; sub sp,#0x14` + `movw/movt r1=0x3d3c4` → 回跳 `Fsys_Open+0x1e588`。

---

## 5. 构建复现

```powershell
# 前置：zig、python venv(pyelftools+capstone)、D:\fw203\modkit\mt2mod.py
$env:LIB_ROOT = "D:\fw203\playback_focus\a7c-playback-focus\fw"
& <venv>\Scripts\python.exe tools\build_pbfocus_mod.py    # 编译 + 自检 + mt2mod 出包（会写 used_addrs.json）
& <venv>\Scripts\python.exe tools\verify_mod.py build\回放焦点显示.mod
& <venv>\Scripts\python.exe tools\emu_smoke_test.py       # Unicorn 冒烟（需 capstone+unicorn）
```

构建脚本会断言：`__bss_start == len(payload)`、payload%8==0、无 `.got/.plt`、`.data` 尾接 `__bss_start`、
`g_tbl` 45 项与源码一致、ISA 审计（无 Advanced_SIMD 属性 / 控制流可达指令无 NEON）；常量池槽用控制流遍历求出；
随后调 mt2mod 严格模式（失败即不落盘）。

---

## 6. 关键数字（13740 B 版）

| 项 | 值 |
|---|---|
| 构建会话基址（maps_live35） | libObj 0x06432000 / viewUnified2 0x16C54000 / libInfraFsys 0x04AF7000 / libdig_level text 0x0E434000（roll 0x0E4423C8） |
| hook0 | rt 0x04B10088 = libInfraFsys+0x19088（Fsys_Read），12 B，入口 code+0x2FD0 |
| hook1 | rt 0x06A4A4B4 = libObj+0x6184B4（postMousePress 尾 bl），8 B，入口 code+0x302E |
| hook2 | rt 0x04B1557C = libInfraFsys+0x1E57C（Fsys_Open），12 B，入口 code+0x3056 |
| on / off | fx_mod_on code+0x0 / fx_mod_off code+0x60（头里存 \|1：0x1 / 0x61） |
| 关键符号 | fx_tick 0x126C、g_tbl 0x32FC（45 项） |
| 常量池槽 | 17 个 / 14 段（控制流遍历求得，已作为 `--data` 不透明区喂 mt2mod） |
| 产物 | 13740 B = 68 头 + 3×40 hook + 13232 code + RLC1(8+4×32+45×4+4) |

---

## 7. 踩坑与修复记录（摘要，详台账见 docs/踩坑摘录.md）

- **B29 NEON**：真机 Cortex-A5 无 NEON，zig cc 必须加 `-Xclang -target-feature -Xclang -neon`，并加 ISA 审计防回归。
- **B30–B33 钩子汇编**：hook1 r0–r3 保存序、`fx_post` 栈偏移、`fx_tramp` 护 len。
- **B34 非对齐 `ldr.w`**：clang 合并 `volatile u8` 读 → 真机对齐陷阱崩；读外部缓冲一律 `volatile const u8 *` 逐字节拼。
- **B35 框消失**：8 槽环被后续解析挤掉 → 改模块自带 `g_media` 记录表，不随环淘汰。
- **B36 切格式错位**：缓存命中不调 `Fsys_Read` → 加 `Fsys_Open` 路径分类 hook，按「格式+文件名」选记录；不拿遗留位置顶替（读不到就不显示）。
- **B37 构建脚本假常量池槽**：线性反汇编扫进函数末尾字面量池 → 改控制流遍历；emu 的 T 表改从 `src/pb_tbl.h` 现读。
- 菜单页露框：`getCurrentViewPbBase()`/`isPlaybackOpen()` 在菜单叠在回放上时不变 → 增加 `getMenuExistenceStatus()` bit1 门控。