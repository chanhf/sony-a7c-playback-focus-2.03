# A7C 回放焦点显示模块 · 交付总览（DELIVERY）

> 项目：ILCE-7C（A7C，FW 2.03）相册回放单张全览显示对焦框（绿色 18×12，竖持自动旋转）
> 形态：**SMOD v2 模块** `回放焦点显示.mod`（SD 卡 `mods/` 加载，AUTO_ON 默认开启）
> 状态：RAM 注入版 v14 已真机验收；模块版已修第一版崩溃（B29–B33，见 §7），**待 SD 真机验收（第二十轮重建版）**
> 归档日期：2026-12-19（2026-12-20 第二十轮修复重建：禁 NEON + 修钩子汇编）

---

## 0. 一页速览

| 项 | 结论 |
|---|---|
| 目标机身 | ILCE-7C（A7C），FW 2.03 / `39119_08.2026013101` |
| 交付件 | `build/回放焦点显示.mod` — 9548 B，sha256 `e99d6810480f69f3792b85cd6720003f3fd99dcf62c24638991be14c7be67733` |
| 容器 | SMOD v2，name=`回放焦点显示`，flags=`0xC`(RELOC\|AUTO_ON)，code 9088 B，bss 6224 B |
| 钩子 | 2 个：`libInfraFsys.so+0x19088`（Fsys_Read 入口，12 B）、`libObj.so+0x6184B4`（postMousePress 尾 bl，8 B） |
| 重定位 | RLC1：4 库 / 43 条（= `g_tbl[43]` 全部表项） |
| 数据来源 | EXIF MakerNote `0x2027`(refW,refH,cx,cy) + `0x2037`(fw,fh)；JPG / ARW 通吃 |
| 页面判定 | `getCurrentViewPbBase()==0x10`（单张全览）才显示；相册索引不显示 |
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
├─ tools/                   build_pbfocus_mod.py / verify_mod.py / host_probe_test.c / align_probe_test.py
├─ offsets/maps_live35.txt  构建会话 maps 快照
├─ fw/                      SHA256.txt + README-固件来源.md（.so 不入库）
├─ docs/踩坑摘录.md         坑点摘录
└─ build/                   回放焦点显示.mod（★交付件） + pb_focus_mod.report.md
```

`fw/` 里 4 个 .so 不入库（21 MB+13.6 MB 太大），SHA-256 与取得方式见 `fw/SHA256.txt` / `fw/README-固件来源.md`。

---

## 2. 验收记录（离线，全部通过）

| 检查 | 结果 |
|---|---|
| zig 构建 | `zig cc`（arm-linux-gnueabihf / cortex_a5 / `-mfpu=vfpv3-d16` / **`-Xclang -target-feature -Xclang -neon`** / Thumb-2 / `-fPIC` / `-fvisibility=hidden`）通过，无 `.got/.plt` |
| ISA 审计 | `neon_audit` 通过：`.ARM.attributes` 无 `0c 02`(Advanced_SIMD_arch)；沿控制流可达 483 条指令无 NEON / q 寄存器 / d16–d31（真机 Cortex-A5 无 NEON，见 §7） |
| ELF 形状 | `.text` 0x0..0x2122（8482 B）+ `.rodata` 0x2122..0x22D4（434 B）+ `.data` 0x22D4..0x2380（172 B）+ `.bss` 0x2380..0x3BD0（6224 B）；payload 9088 B = `__bss_start` |
| g_tbl 校验 | 43 项初值与源码逐一相等（build 脚本断言） |
| mt2mod 严格模式 | 全部 `[OK]`：地址台账无冲突、FNV 一致、on 入口非裸 `bx lr`、hook 落声明区间、替换块外 2985 条指令原样、ldr.w 全命中池槽、数据区 43/43 登记、整段可干净反汇编（代码 0x1DEE + 数据区 0x592 / 0x2380）、重定位仿真 43/43 ✓ |
| 重定位仿真 | 43 条逐条回算 == 原运行时地址（恒等改写）；hook0/hook1 回算 == 0x4B10088 / 0x6A4A4B4 ✓ |
| verify_mod.py | 头/flags/模板/原厂字节/RLC1 hash/43 条指回声明库/on-off 带 Thumb 位 全 `[OK]`；hook 入口反汇编核对 `addw lr→fx_post(0x20c0)`、`addw ip→fx_tramp(0x20a0)`、`addw lr→fx_hook1_ret(0x2104)` 目标精确，且 hook1 恢复 r0–r4 后才跳原厂 0x6183a4 |
| mt2mod 回归 | selftest 通过，基线一致（2172 B，sha256 `0c13cfe5…`） |
| C 解析器对齐 | 主机版 `probe_after_read` vs Python 参考：80 抽样（ARW 40 + JPG 40）= 78 双方一致 / 0 不同 / 2 双方都不解析（非目标照片） |
| 地址台账 | `modkit/used_addrs.json` 已登记「回放焦点显示」：libInfraFsys.so+0x19088(12)、libObj.so+0x6184B4(8)，与现有 7 模块无冲突 |

---

## 3. 上机步骤（待做）

1. 确认机身已装 2.03 适配器底座（SD 卡有 `mods/` 目录加载能力）。
2. 把 `build/回放焦点显示.mod` 拷到 SD 卡 `mods/` 下；开机进菜单 → Mods，应看到「回放焦点显示」并已默认开启（AUTO_ON）。
3. 触屏一次（attach 靠 postMousePress 触发；同显/RAM 版经验：不触屏不生效）。
4. 进相册 → 单张全览（有 JPG 或 ARW 均可）→ 应出现绿色对焦框（18×12 在焦点位置）；
   切到相册索引页 → 框消失；转竖持（顺/逆 90°）→ 框变 12×18 并跟着画面位置走。
5. 验证日志可选：模块日志写 `/setting/zvc/fx.log`（`MOD ON` / `ATT sys` / `cv ok` / `SHOW sig` …）。
6. 回滚：删掉 SD 的该 `.mod` 重启即可（或菜单 Mods 里关掉）。

---

## 4. 模块结构速查（排障用）

- `g_tbl[43]`（`.data` @ code+0x22D4）表项顺序见 `src/pb_tbl.h`：
  libObj 函数 0..27、libObj 数据 28..31、hook1 orig/epi 32..33、vu2 34..36/39..40、libObj gfx 37..38、
  `T_FSREAD12` 41、`T_DL_ROLL` 42。
- `g_scr`（bss，状态区，偏移同 RAM 版 probe36）：`0x18` sigcnt、`0x1c` okcnt、`0x20..0x34` REFW/REFH/CX/CY/FW/FH、
  `0x280` 历史槽 8×64 B（槽[1]=ok 槽[2]=stage(6=成功) 槽[3..9]=refw,refh,cx,cy,ori,fw,fh）。
- `fx_tick`（`g_vt[34]`）：`pbopen` → `pvb!=0x10` 隐藏 → 读 roll 判 rot → 读 sig/槽 → `map_focus` → 清画布 → `draw_box` → commit。
- hook0 栈帧：ENTRY push {r0-r7,lr}（9 寄存器 36 B，r0@sp_E+0 … lr@sp_E+0x20）；TRAMP 的 `push.w {r4-r11,lr}`
  兼任原厂序言第 1 条指令（`bl fx_ptr` 前 `mov r4,r2` 护住 len，返回后 `mov r2,r4`、`movw/movt r1=0x40edc`）；
  `fx_post` 里 `push {r4-r7,lr}`（20 B，sp_2=sp_E−0x14）后 `[sp,#0x18]=r1(buf)`、`[sp,#0x1c]=r2(len)`；
  尾段 `pop {r4-r7,lr}` 后 sp=sp_E，读 `[sp,#4..#0x20]`（r1..r7,lr），再 `add sp,#0x24`、`bx lr`（r0=Fsys_Read 返回值）。
- hook1：`fx_hook1_entry` push {r0-r3,r4,lr} → bl fx_attach → `movs r0,#T_HOOK1_ORIG; bl fx_ptr; mov r12,r0` →
  `pop {r0-r3,r4,lr}`（原厂 0x6183a4 要 r0–r3 原样进入）→ `adr.w lr=fx_hook1_ret|1` → `bx r12` 跳 `g_tbl[T_HOOK1_ORIG]`(0x6183A5)；
  ret 补 `add.w r7,r7,#0x14` → 跳 `g_tbl[T_HOOK1_EPI]`(0x6184BD)。

---

## 5. 构建复现

```powershell
# 前置：zig、python venv(pyelftools+capstone)、D:\fw203\modkit\mt2mod.py（含 --data 分段反汇编增强）
$env:LIB_ROOT = "D:\fw203\playback_focus\a7c-playback-focus\fw"
& <venv>\Scripts\python.exe tools\build_pbfocus_mod.py    # 编译 + 自检 + mt2mod 出包（会写 used_addrs.json）
& <venv>\Scripts\python.exe tools\verify_mod.py build\回放焦点显示.mod
```

构建脚本会断言：`__bss_start == len(payload)`、payload%8==0、无 `.got/.plt`、`.data` 尾接 `__bss_start`、
g_tbl 43 项与源码一致、ISA 审计（无 Advanced_SIMD 属性 / 控制流可达指令无 NEON）；随后调 mt2mod 严格模式（失败即不落盘）。

---

## 6. 关键数字

| 项 | 值 |
|---|---|
| 构建会话基址（maps_live35） | libObj 0x06432000 / viewUnified2 0x16C54000 / libInfraFsys 0x04AF7000 / libdig_level text 0x0E434000（roll 0x0E4423C8） |
| hook0 | rt 0x04B10088 = libInfraFsys+0x19088，原厂 `2de9f04f0e467f4985b00546`，入口 code+0x208c |
| hook1 | rt 0x06A4A4B4 = libObj+0x6184B4，原厂 `fff776ff07f11407`，入口 code+0x20e8 |
| on / off | fx_mod_on code+0x0 / fx_mod_off code+0x44（头里存 \|1：0x1 / 0x45） |
| 关键符号（本次构建） | fx_hook0_entry 0x208c、fx_tramp 0x20a0、fx_post 0x20c0、fx_hook1_entry 0x20e8、fx_hook1_ret 0x2104、fx_sys3 0x2110、fx_attach 0x1c80、fx_tick 0x5a4、fx_ptr 0x94、probe_after_read 0x154、g_tbl 0x22d4 |
| 常量池槽 | 205 个 / 16 段（clang `-fPIC` 字面量），已作为 `--data` 不透明区喂 mt2mod |
| 产物 | 9548 B = 68 头 + 2×40 hook + 9088 code + RLC1(8+4×32+43×4+4) |

---

## 7. 第二十轮修复记录（2026-12-20，第一版 .mod 一点触摸就崩）

- 现场：相机 `/setting/zvc/fx.log` 两次都是 `MOD ON` → `ATT sys 0x…` 后即断，从未出现过 `m` → 崩在 `fx_attach` 的 `log_hex_n("ATT sys")` 之后、`log_raw("m")` 之前。
- **B29 NEON（真凶）**：该区间旧产物只有 `g_ticker` 内联 memset 的 32 条 `vst1.8 {d16,d17}`+`vst1.64`；真机 `/proc/cpuinfo`（ARM-CXD900X0 / Cortex-A5 0xc05）Features 只有 `vfpv3d16/vfpv4`、**没有 neon** → 非法指令崩。旧 ELF `.ARM.attributes` 标了 `0c 02`（Advanced_SIMD_arch=2），全代码 70+ 条 NEON。zig cc 的 `-mcpu=cortex_a5 -mfloat-abi=hard -mfpu=vfpv3-d16` 不生效，必须加 **`-Xclang -target-feature -Xclang -neon`**（同源文件实测 74 条 v* → 0 条）。构建脚本新增 `neon_audit`（属性 + 控制流可达性扫描）防回归。
- **B30** `fx_hook1_entry` 旧版丢保存值并踩 r0–r3 → 原厂 0x6183a4 收到垃圾实参；改为先取目标到 r12、`pop {r0-r3,r4,lr}` 后再 `bx r12`。
- **B31** `fx_post` 取 buf/len 的栈偏移应为 `[sp,#0x18]/[sp,#0x1c]`（旧写 0x38/0x3c 是 caller 栈区）。
- **B32** `fx_post` 尾段旧版多一次 `add sp,#0x24` 且恢复序颠倒；改为 pop 后直接读 `[sp,#4..#0x20]`、`add sp,#0x24`、`bx lr`。
- **B33** `fx_tramp` 在 `bl fx_ptr` 前用 `mov r4,r2` 护住 len（原厂 +12 起还要 `mov sl,r2`），`movw/movt r1=0x40edc` 不留字面量池。
- 旧坏包备份：`build/回放焦点显示.mod.bad_neon.bak`（sha256 `4324b89c…`）。