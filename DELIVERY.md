# A7C 回放焦点显示模块 · 交付总览（DELIVERY）

> 项目：ILCE-7C（A7C，FW 2.03）相册回放单张全览显示对焦框（绿色 18×12，竖持自动旋转 12×18）
> 形态：**SMOD v2 模块** `回放焦点显示.mod`（SD 卡 `mods/` 加载，AUTO_ON 默认开启，不靠触摸触发）
> 状态：**已真机验收**（2026-12-20 首版：JPG/ARW、切格式/翻旧照片、横竖持、菜单/索引页隐藏；2026-12-21 修订版：ViewManager 层栈门控——删除确认/发送到手机/按 fn 放大自动隐藏，摘除三只诊断钩子后放大进出与回取景对焦不崩；同日第 48 轮清理死表项去 viewUnified6；第 49 轮加层栈全空兜底 VMG 2；**第 50 轮把 hook0/hook2 挪到入口 +8 保留原厂入口前 8 字节，与 LookPicker v2.3.1 共存（修 D0000004）**；**第 51 轮加「缓存命中缺记录自读」：g_media 重启清空且缓存命中只 Open 不 Read → tick 查无记录时用保存的 DCIM 路径自调 Fsys_Open→Fsys_Read≤16KB→Fsys_Close 补读一次并入表**，RAM 注入真机验收「可以了」；第 52/53 轮修 R+J 同录丢框：g_media 128 桶按 (hash,kind) 分桶 + probe 入口 ldrex/strex try-lock 串行化 + 自读被占重试，dh512 RAM 注入验收「可以了」；**第 54 轮修「菜单里关了再开模块 → 崩溃重启」**：off() 隐藏叠层/停两层层/把 ticker 从 wdgsys animate 摘掉并还原 vptr 原厂、fx_attach 改原子抢占、层名后缀改 gettimeofday 微秒不依赖会被 core.load_code 清零的 bss 计数（修 B26 同名 createLayer 崩）；离线 verify+emu 通过，待 SD 开关复验）
> 归档日期：2026-12-23

---

## 0. 一页速览

| 项 | 结论 |
|---|---|
| 目标机身 | ILCE-7C（A7C），FW 2.03 / `39119_08.2026013101`（Cortex-A5，无 NEON） |
| 交付件 | `build/回放焦点显示.mod` — 15588 B，sha256 `d377f31f6835be4865fc713fe13c7bce09f02b5f1c5c71b3c2ff87c6c7d0c751` |
| 容器 | SMOD v2，name=`回放焦点显示`，flags=`0xC`(RELOC\|AUTO_ON)，code 15048 B，bss 31296 B |
| 钩子 | 3 个：`libInfraFsys.so+0x19090`（Fsys_Read 入口 +8，8 B）、`libObj.so+0x6184B4`（postMousePress 尾 bl，8 B）、`libInfraFsys.so+0x1E584`（Fsys_Open 入口 +8，8 B）——三处均 8 B 跳板；Fsys_Read/Fsys_Open 入口前 8 字节保持原厂（与 LookPicker v2.3.1 共存） |
| 重定位 | RLC1：4 库 / 53 条（= `g_tbl[53]` 全部表项；第 48 轮起去掉 viewUnified6 依赖） |
| 数据来源 | EXIF MakerNote `0x2027`(refW,refH,cx,cy) + `0x2037`(fw,fh)；JPG / ARW 通吃 |
| 页面判定 | `getCurrentViewPbBase()==0x10`（单张全览）且 `getMenuExistenceStatus()`（bit1）==0 且 **ViewManager 顶层活跃视图 vptr == `ViewSinglePb`（vu2+0xb115a8）** 才显示**（四层全空时兜底放行，返回值 2）**；索引页/菜单页/删除确认/发送到手机/按 fn 放大（ViewZoomPb）不显示 |
| 格式判定 | `Fsys_Open` 路径分类：DCIM 非 THMBNL，`.jpg/.jpeg/.jpe`→JPG，`.arw`→RAW，其它→隐藏；按「格式+文件名哈希」查 `g_media` 记录表；查无记录且页面门控通过时，用保存的完整 DCIM 路径自读 0x4000 文件头补表（每张只试一次） |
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
| ELF 形状 | `.text` + `.rodata` + `.data`(g_tbl 212 B) + `.bss` 31296 B；payload 15048 B = `__bss_start`（精确分段见 `build/pb_focus_mod.report.md`） |
| g_tbl 校验 | 53 项初值与源码逐一相等（build 脚本断言） |
| mt2mod 严格模式 | 全部 `[OK]`：地址台账无冲突、FNV 一致、on 入口非裸 `bx lr`、hook 落声明区间、替换块外指令原样、ldr.w 全命中池槽、数据区 53/53 登记、整段可干净反汇编、重定位仿真 53/53 ✓ |
| 重定位仿真 | 53 条逐条回算 == 原运行时地址（恒等改写）；hook0/hook1/hook2 回算 == 0x4B10090 / 0x6A4A4B4 / 0x4B15584 ✓ |
| verify_mod.py | 头/flags/模板/原厂字节/RLC1 hash/53 条指回声明库/on-off 带 Thumb 位 全 `[OK]`；三个 hook 入口反汇编核对跳转目标精确（hook0 入口 `sub sp,#4` 垫 + 影子帧） |
| emu_smoke_test.py | Unicorn 冒烟全部 OK（含 ViewManager 层栈 1 → SHOW x314 y234 12×12；**3b 空栈用例 layer cur=0xffffffff → VMG 2 → SHOW sig 2**；第 50 轮 hook0 新链路：影子帧 → 续点桩 pop → fx_post → probe 解析 sample JPG（sigcnt=2/okcnt=2）→ 原厂 O 帧恢复 r4-r11 与 sp；**第 51 轮新增 5b 自读补表用例：g_media 无记录 → fx_self_read 调 Fsys_Open/Fsys_Read/Fsys_Close（open path 指向 g_path[1]、read len 0x4000、g_rbuf 填充）→ hook0 解析入表 → 下一 tick SHOW，且后续 tick 不再重复补读；5c：Fsys_Open 返回 -5 时只试一次、不读不关、保持无框**；T 表/N 从 `src/pb_tbl.h` 现读） |
| 地址台账 | `modkit/used_addrs.json` 已登记「回放焦点显示」：libInfraFsys.so+0x19090(8)、libObj.so+0x6184B4(8)、libInfraFsys.so+0x1E584(8)，与其它模块（含 LookPicker libObj 钩子）无冲突 |
| 真机 | RAM 注入多轮定位（dh462~dh477、dh494 加 ViewManager 门控验收、dh495/dh497 摘钩复验、dh503 空栈兜底复验、dh504 第 50 轮新钩点复验「可以了」；**dh505 第 51 轮自读补表复验「可以了」**：冷启后首次进回放看缓存命中的 JPG/ARW 不放大即出框，切格式/翻页/菜单/删除/发送/索引/fn 放大均正常）→ SD 模块真机验收（14732 版待卡上复验）：JPG/ARW 绿框在焦点、18×12（竖持 12×18）、切格式/翻旧照片不串位、框不消失、菜单/索引页/删除确认/发送到手机/按 fn 放大不露框，退出放大回来框仍在，回取景再进回放（PB 0→PB 1）后绿框直接照常显示，回取景对焦不崩 |

---

## 3. 上机步骤

1. 确认机身已装 2.03 适配器底座（SD 卡有 `mods/` 目录加载能力）。
2. 把 `build/回放焦点显示.mod` 拷到 SD 卡 `mods/` 下；开机进菜单 → Mods，应看到「回放焦点显示」并已默认开启（AUTO_ON）。
3. 进相册 → 单张全览（JPG 或 ARW 均可）→ 应出现绿色对焦框（18×12 在焦点位置）；
   切 ARW↔JPG、翻到已缓存照片 → 框位置随照片更新；转竖持 → 框变 12×18 并跟着画面位置走；
   进相册索引页、打开菜单、删除确认框 / 发送到手机框、按 fn 放大 → 框消失；退出放大/退回全览 → 框回来。不需要额外触屏 attach。
4. 验证日志可选：模块日志写 `/setting/zvc/fx.log`（需 `/setting/zvc/fx_dbg` 存在才开；含 `MOD ON` / `OP <kind> <名>` / `POK` / `SHOW` / `HIDE k|menu|other` / `MNUE <v>`；第 51 轮补读标记 `SRD0 <kind>` / `SRD <字节>` / `  sh <hash>` / `SRF <rc>`）。
5. 回滚：删掉 SD 的该 `.mod` 重启即可（或菜单 Mods 里关掉）。

---

## 4. 模块结构速查（排障用）

- `g_tbl[53]`（`.data` @ code+0x3698）表项顺序见 `src/pb_tbl.h`：
  libObj 函数 0..27、libObj 数据 28..31、hook1 orig/epi 32..33、vu2 34..36/39..40、libObj gfx 37..38、
  `T_FSREAD12` 41、`T_DL_ROLL` 42、`T_FSOPEN12` 43、`T_GET_MENU` 44、`T_GET_CAUTION` 45、`T_LKM_NUM` 46、`T_LKM_VIS` 47、
  `T_VM` 48（`*(libObj+0x148d34c)` pViewManager）、`T_VSPB` 49（`ViewSinglePb` vtable `vu2+0xb115a8`）、
  `T_FSYS_OPEN` 50（`libInfraFsys+0x1e57c`）、`T_FSYS_READ` 51（`+0x19088`）、`T_FSYS_CLOSE` 52（`+0x18fc0`）（`T_N=53`）。
  第 48 轮删掉了 4 个诊断遗留死表项（旧 T_VCONT/T_CLCONT/T_ECD/T_ECDCONT），T_GET_CAUTION/T_LKM_* 仍被 tick 调用、保留；
  第 51 轮新增 3 个 Fsys 表项（都带 Thumb 位，供 `fx_self_read` 用）。
- `g_scr`（bss，状态区）：沿用 8 槽环（槽[1]=ok 槽[2]=stage(6=成功) 槽[3..9]=refw,refh,cx,cy,ori,fw,fh）。
- `g_media[32*16]`（bss 记录表，按 `hash&31` 分桶）：`e[0]`=tag(文件名 stem FNV-1a，最后写)、`e[1]`=kind(1 JPG/2 RAW)、
  `e[2..8]`=refw,refh,cx,cy,ori,fw,fh、`e[9]`=ok(1 有焦点/2 无焦点)。
- `fx_classify_open(path)`：仅 `A:\DCIM\...` 且不含 `THMBNL` 才算；`.jpg/.jpeg/.jpe`→1，`.arw`→2，其它 DCIM→3（隐藏）；
  非 DCIM（如 `A:\PRIVATE\M4ROOT\STATUS.BIN`）忽略。`fx_open_hit` 写 `g_name[kd]`、`g_path[kd]`（完整 DCIM 路径，最长 103 字符，逐字节拷贝）、
  `g_path_ok[kd]=1`、`g_cur_kind=kd`。
- `fx_self_read(ck, h)`（第 51 轮，照上游 `zvp_hal_read_sd_head`）：`g_path_ok[ck] && g_path[ck][0]` 才调
  `Fsys_Open(g_path[ck], &fh, 0)`（返回非 0 或 fh<0 → 写 `SRF <rc>` 并返回，不读不关）→ 循环 `Fsys_Read(fh, g_rbuf+total, ≤0x4000)`
  （g_rbuf 为 bss 0x4000 对齐 8；累计总长写 `g_dbg2[14]`）→ `Fsys_Close(fh)`。被调 Fsys_Open/Fsys_Read 会再进本模块 hook2/hook0
  照常走 `fx_open_hit` 与 `probe_after_read` 写 `g_media`。
- probe 提交（POK 与 PF 两处，在写 slot[15]=sig 之前）把 `g_name[type==1?1:2]` 戳进
  `g_sig_hash[(sig-1)&7]` 和 `g_media` 对应桶。
- `fx_tick`：`pbopen` → `pvb!=0x10` 隐藏(HIDE pvb) → `getMenuExistenceStatus()!=0` 隐藏(HIDE menu) →
  **ViewManager 层栈门控**：`vm = *(T_VM)`，自顶向下找第一个 `cur<cnt` 的 layer → `entries[cur].viewObj->vptr`，
  `!= T_VSPB`（`ViewSinglePb`）则隐藏(HIDE vm；放大 `ViewZoomPb`/删除确认/发送到手机均落此支)；**四层全空 → 返回 2 = 空栈兜底放行**
  （第 49 轮：PB 0→PB 1 重进回放后层 cur 全 0xffffffff 但照片照常显示的现场；`vg==0` 才隐藏）→ 读 roll 判 rot →
  `g_cur_kind` 为 1/2 时查 `g_media[(hash&31)*16]`（ok=1 画框、ok=2 隐藏 NOF、无记录隐藏等读盘；kind=3 隐藏 other；
  第 51 轮：无记录且 `g_path_ok[ck]`、`g_rd_try[ck]!=hash` → 置 `g_rd_try[ck]=hash`、`g_dbg2[13]++`，已显示先隐藏、写 `SRD0 <ck>`、
  调 `fx_self_read(ck,hash)` 后直接 return）→ 记录命中清 `g_rd_try[ck]=0` →
  `g_cur_kind==0` 回退旧「最新已提交槽」逻辑 → `map_focus` → 清画布 → `draw_box` → commit。
- hook0（第 50 轮：`Fsys_Read` 入口 +8 打 8B 跳板，入口前 8 字节保持原厂）：
  进 `fx_hook0_entry` 时原厂已做 `push.w {r4-r11,lr}`（O 帧在 S..S+0x23）与 `mov r6,r1`/`ldr r1` →
  `mov r4,r6; mov r5,r2; mov r6,r0` 摆好载荷 → `sub sp,#4` + `push.w {r4-r11,lr}` 压 40B 影子帧 F（buf/len/fd + `fx_post|1`，P=S-40，P-0x14 8 字节对齐）→
  复刻 `sub sp,#0x14; mov r6,r4; mov r5,r0; mov sl,r2` → `fx_ptr(T_FSREAD12)` 取续点 0x19098 → 恢复 `r1=0x40edc`、`r0=2` → `bx r12`；
  原厂用 r7 帧指针收尾（`add r7,#0xc; mov sp,r7; pop.w {r4-r11,pc}`）→ 弹影子帧进 `fx_post`（sp=S-4，r0=返回值，r4=buf r5=len r6=fd）→
  `probe_after_read(buf,len,fd)` → `add sp,#4` 回到 S，再 `pop.w {r4-r11,pc}` 从 O 帧恢复调用者返回。全程可重入（buf/len 在栈上，无全局槽）。
- hook1：`fx_hook1_entry` push {r0-r3,r4,lr} → bl fx_attach → `movs r0,#T_HOOK1_ORIG; bl fx_ptr; mov r12,r0` →
  `pop {r0-r3,r4,lr}` → `adr.w lr=fx_hook1_ret|1` → `bx r12` 跳 `libObj+0x6183A5`；ret 补 `add.w r7,r7,#0x14` → 跳 `libObj+0x6184BD`。
- hook2（第 50 轮：`Fsys_Open` 入口 +8 打 8B 跳板，入口前 8 字节保持原厂）：
  `fx_hook2_entry`（r0 仍是原厂 path）`push.w {r0,r1,r2,r3,r12}`（20B，S-20 ≡ 0 mod 8）→ `fx_open_hit(path)` → pop →
  复刻 `sub sp,#0x14; mov r4,r0; mov r8,r2` → `fx_ptr(T_FSOPEN12)` 取续点 0x1e58c → 恢复 `r1=0x3d3c4`、`r0=1` → `bx r12`。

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

## 6. 关键数字（15588 B 版）

| 项 | 值 |
|---|---|
| 构建会话基址（maps_live35） | libObj 0x06432000 / viewUnified2 0x16C54000 / libInfraFsys 0x04AF7000 / libdig_level text 0x0E434000（roll 0x0E4423C8） |
| hook0 | rt 0x04B10090 = libInfraFsys+0x19090（Fsys_Read 入口 +8），8 B，入口 code+0x36A4（`fx_hook0_entry` 0x36A4） |
| hook1 | rt 0x06A4A4B4 = libObj+0x6184B4（postMousePress 尾 bl），8 B，入口 code+0x36EE（`fx_hook1_entry` 0x36EE） |
| hook2 | rt 0x04B15584 = libInfraFsys+0x1E584（Fsys_Open 入口 +8），8 B，入口 code+0x3716（`fx_hook2_entry` 0x3716） |
| on / off | fx_mod_on code+0x0 / fx_mod_off code+0x88（头里存 \|1：0x1 / 0x89） |
| 关键符号 | fx_tick 0x12E4、fx_self_read 0x2E8C、fx_attach 0x30B4、g_tbl 0x39F4（53 项，`.data`）、g_path 0x3B64、g_media 0x54DC（128 桶）、g_rbuf 0x74E0、g_ticker 0x3CB8、g_vt 0x4FE0、g_orig_vt 0x5088、__bss_start 0x3AC8、__bss_end 0xB508（详见 `build/pb_focus_mod.report.md` / 第 52–54 轮台账） |
| 常量池槽 | 见 `build/pb_focus_mod.report.md`（控制流遍历求得，已作为 `--data` 不透明区喂 mt2mod） |
| 产物 | 15588 B = 68 头 + 3×40 hook + 15048 code + RLC1(8+4×32+53×4+4) |

---

## 7. 踩坑与修复记录（摘要，详台账见 docs/踩坑摘录.md）

- **B29 NEON**：真机 Cortex-A5 无 NEON，zig cc 必须加 `-Xclang -target-feature -Xclang -neon`，并加 ISA 审计防回归。
- **B30–B33 钩子汇编**：hook1 r0–r3 保存序、`fx_post` 栈偏移、`fx_tramp` 护 len。
- **B34 非对齐 `ldr.w`**：clang 合并 `volatile u8` 读 → 真机对齐陷阱崩；读外部缓冲一律 `volatile const u8 *` 逐字节拼。
- **B35 框消失**：8 槽环被后续解析挤掉 → 改模块自带 `g_media` 记录表，不随环淘汰。
- **B36 切格式错位**：缓存命中不调 `Fsys_Read` → 加 `Fsys_Open` 路径分类 hook，按「格式+文件名」选记录；不拿遗留位置顶替（读不到就不显示）。
- **B37 构建脚本假常量池槽**：线性反汇编扫进函数末尾字面量池 → 改控制流遍历；emu 的 T 表改从 `src/pb_tbl.h` 现读。
- 菜单页露框：`getCurrentViewPbBase()`/`isPlaybackOpen()` 在菜单叠在回放上时不变 → 增加 `getMenuExistenceStatus()` bit1 门控。
- 删除确认/发送到手机/按 fn 放大露框（B38）：上述状态字在这些页面都不变 → 照上游 ZVE10-Plugin `get_topmost_pb_view_ex()`
  改读 ViewManager 层栈（`*(libObj+0x148d34c)`，自上而下第一个 `cur<cnt` 的 layer → view vptr），
  顶层不是 `ViewSinglePb`（`vu2+0xb115a8`）就隐藏；`ViewZoomPb`（`vu2+0xb82958`）因此天然不显示。
- 退出放大/回取景对焦崩（B39，第 46~47 轮）：临时加的 `ViewCautionToInstance` 诊断钩子 `fx_hook3_entry` 在续点后
  漏恢复 `r0=0x18c`（寄存器成了 T_VCONT 地址）→ 崩。三只诊断钩子（hook3/4/5）全部摘除、只留 hook0/1/2 后 RAM 注入复验通过
  （放大进出 3 次、横竖切换、回取景均正常）。教训：诊断钩子也要逐条核对被替换指令的寄存器语义，查完即删。
- **菜单 ERR（第 48 轮）**：`viewUnified6.so` 是按需 dlopen 的库，mlv2 core 扫 mods 时若它还没映射，RLC1 声明 5 库版会导致
  `reloc_apply` 返回 -2 → mod invalid → 菜单显示 ERR。删掉 4 个诊断遗留死表项（去掉 viewUnified6 依赖）→ RLC1 只声明 4 个常驻库，
  14312→14248 B。**教训：RLC1 只声明一定已映射的常驻库，别留死表项。**
- **PB 0→PB 1 重进回放后一直无框（第 49 轮）**：现场读 ViewManager 四层 `cur` 全是 `0xffffffff`（层栈未重建），
  而 `pvb` 仍 0x10、屏上单张照片照常显示 → `vm_gate_single_pb()` 返回 0 → 恒隐藏；按 fn 放大/取消放大重建层栈
  （layer[1] cur 恢复 0xe）才回来。修法：扫不到任何活跃层 → 返回 2（空栈兜底放行，日志 `VMG 2`）；顶层活跃层
  不是 ViewSinglePb 仍返回 0（放大/删除确认/发送到手机门控不变）。照上游 `pbf_refresh_preview_visible()` 的 fail-open 思路。
- **与 LookPicker 冲突 `D0000004`（第 50 轮）**：LookPicker v2.3.1 扫描 ZVC 包前校验 `/usr/lib/libInfraFsys.so`
  （大小 0x689CC、首 4KB FNV-1a `0xAACA868E`）+ **8 个函数入口前 8 字节签名**（逐字节，校验函数 0xF00；
  8 个入口：0x18a0c / 0x18fc0 / 0x19088 Fsys_Read / 0x192a4 / 0x19e88 / 0x1a074 / 0x1a1dc / 0x1e57c Fsys_Open）。
  我们原先在 Fsys_Read/Fsys_Open 入口打 12 B 跳板（`dff800f0`+地址）→ 入口前 8 字节被改 → 返回 -4 → 日志 `sd_scan d0000004`。
  修法：hook0/hook2 挪到**入口 +8**（0x19090 / 0x1e584，8 B 跳板），入口 `push.w/mov/ldr` 保持原厂；
  Fsys_Read 的读后解析改「影子帧」（入口下方压 40 B 载荷，靠原厂 r7 帧指针收尾的 `pop.w {r4-r11,pc}` 弹进 `fx_post`）。
  两个 +8 点后面紧跟原厂 `add r1,pc`（0x19098 / 0x1e58c），回跳前必须恢复 r1 字面量（0x40edc / 0x3d3c4）与 r0（2 / 1）；
  原厂入口已设好的 r6=buf / r5=fd / sl=len 也要在复刻里回填（verifier：emu_smoke_test 曾抓到 r6 被载荷 fd 覆盖的 bug）。
- **冷启后缓存命中照片不出框（第 51 轮）**：`g_media` 记录表在 bss，重启清零；相机对缓存命中的照片只调 `Fsys_Open` 不调
  `Fsys_Read` → 查表无记录 → `HIDE k`，要按 fn 放大触发读盘才补上。修法照上游 `hal_fsys.c` 的 `zvp_hal_read_sd_head`
  （open→循环 read≤16384→close）：`fx_self_read()` 用 `fx_open_hit` 保存的完整 DCIM 路径自读 0x4000 文件头（与 probe 解析窗口一致），
  数据经本模块 hook0 `probe_after_read` 照常入表，下一 tick 出框。只在页面门控全通过（单张全览、无菜单、无对话框、顶层=ViewSinglePb）时触发；
  每张照片只试一次（`g_rd_try[kind]` 防重试），`Fsys_Open` 失败只记 `SRF` 不读不关；读不到继续隐藏、不拿遗留框顶替。
  实现细节：`g_tbl` 增 `T_FSYS_OPEN/T_FSYS_READ/T_FSYS_CLOSE`（PB_FSYS+0x1e57d/0x19089/0x18fc1）；`g_path[kind]` 逐字节拷贝（防非对齐 word 读）；
  `g_rbuf` 0x4000 对齐 8。dh505 RAM 注入验证：冷启后首次进回放 JPG/ARW 不放大即出框，用户「可以了」。
