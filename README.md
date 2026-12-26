# sony-a7c-playback-focus-2.03

Sony **ILCE-7C（α7C）FW 2.03**：相册回放「单张全览」时，按 EXIF 里的对焦点位置画一个**绿色对焦框**
（18×12，竖持自动切 12×18 并与原厂旋转后的画面重新对齐）。
交付形态是 **SMOD v2 模块 `回放焦点显示.mod`**（SD 卡 `mods/` 加载，菜单名「回放焦点显示」，
`flags=0xC` = RELOC | AUTO_ON 默认开启）。**不刷固件、不改 flash，断电即恢复原厂。**

- 机身：ILCE-7C，FW `2.03`，build `39119_08.2026013101`
- 目标进程：`im.elf`，宿主库 `libInfraFsys.so` / `libObj.so` / `viewUnified2.so` / `libdig_level.so`
  （RLC1 只声明这 4 个常驻库；`viewUnified6.so` 是按需 dlopen 的库，第 48 轮起不再引用——它未映射时会让加载器判 invalid 报 ERR）
- **适用环境（Mods 加载器/适配层）**：[yyffqq261020-yu/sony-a7c-fw203-adapter](https://github.com/yyffqq261020-yu/sony-a7c-fw203-adapter)
  及 [waisiwei17/sony-a7c-open-plugin](https://github.com/waisiwei17/sony-a7c-open-plugin) 的 mlv2 core
  —— 本 `.mod` 的 SMOD v2 容器、RLC1 重定位、`AUTO_ON` 语义均按该环境编写。
- 产物：`build/回放焦点显示.mod`（15588 B，sha256 `d377f31f6835be4865fc713fe13c7bce09f02b5f1c5c71b3c2ff87c6c7d0c751`，code 15048 B，bss 31296 B，3 hooks，RLC1 53 条 / 4 库）
- 状态：**已真机验收**（RAM 注入多轮定位 + SD 模块形态 2026-12-20 验收；2026-12-21 加入 ViewManager 层栈门控并摘除三只诊断钩子后再次真机验收；同日第 48 轮清理死表项去 viewUnified6（14312→14248 B）；第 49 轮加「层栈全空兜底」VMG 2；**第 50 轮把 hook0/hook2 从函数入口挪到入口 +8，保留原厂入口前 8 字节，与 LookPicker v2.3.1 共存（修 D0000004）**；**第 51 轮加「缓存命中缺记录自读」：模型记录表 g_media 重启即清，缓存命中时相机只 Fsys_Open 不 Fsys_Read → tick 查无记录时按保存的 DCIM 路径自调 Fsys_Open→Fsys_Read≤16KB→Fsys_Close 补读一次并照常入表**，RAM 注入真机验收「可以了」；第 52/53 轮修 R+J 同录丢框：按 (文件名,格式) 分桶 g_media 128 桶 + probe 入口 ldrex/strex 串行化 + 自读被占重试；**第 54 轮修「菜单里关了再开模块 → 崩溃重启」**：关闭时 hide 叠层/停两层层、把 ticker 从 wdgsys animate 摘掉并把 vptr 还原原厂、attach 改原子抢占，层/画布名后缀改用 gettimeofday 微秒（不再依赖会被 core.load_code 清零的 bss 计数，避免同名 createLayer 崩 B26）；本版已离线 verify+emu 通过，SD 开关复验待用户上机）：JPG/ARW 对焦点绿框、切格式/翻旧照片不串位、横竖持自动切换、菜单/索引页/删除确认/发送到手机隐藏、按 fn 放大（ViewZoomPb）自动隐藏且退出放大后绿框回来、回取景再进回放（PB 0→PB 1）后绿框直接照常显示（不再依赖放大校准）、冷启后缓存命中的照片首次进回放即出框、回取景对焦不崩、与 LookPicker 同开不冲突。

> 本仓库只包含我们自己的源码、脚本、文档与生成物，不含任何 Sony 固件或二进制。
> 构建/验证需要的固件文件（`libObj.so` / `viewUnified2.so` / `libdig_level.so` / `libInfraFsys.so`）
> 请自行从自己的机身固件解包到 `fw/`（SHA-256 见 `fw/SHA256.txt`）。

---

## 一、上下游关系（Upstream / Downstream）

### 上游链条

```
ZVE10-Plugin（相册对焦点显示思路：MakerNote 0x2027 对焦点 → ux::wgtsys 层 + GEN_CacheInsImg 软画布）
  └── 本仓库（A7C 2.03 移植，先 RAM 注入验证，再打包为 SMOD v2 模块）
容器 / 工具层：
   ├── waisiwei17/sony-a7c-open-plugin          ← mlv2 core / SMOD v2 容器 / RLC1 重定位 / AUTO_ON
   ├── yyffqq261020-yu/sony-a7c-fw203-adapter   ← 适配层 + smod.py 读取校验器
   ├── chanhf/sony-a7c-dualhud-2.03             ← 同显仓库：SMOD 模块格式/构建/地址台账 mt2mod 的出处
   └── AlphaPrism-dev/prism-research            ← 方法论（换方向先复核上游、基址现读 /proc/pid/maps）
```

| 角色 | 仓库 | 我们拿了什么 |
|---|---|---|
| 上游（功能直接参考） | [nolan2628/ZVE10-Plugin](https://github.com/nolan2628/ZVE10-Plugin) | 回放对焦框的总体思路：解析 EXIF MakerNote 对焦点 → 建 `ux::wgtsys` 层 → `GEN_CacheInsImg` 640×480 RGBA4444 软画布直写 → sprite 提交；但上游只做了 JPG（本仓库 JPG / ARW 都支持：同一套解析器吃 JPEG APP1 与裸 TIFF） |
| 上游（模块容器） | [waisiwei17/sony-a7c-open-plugin](https://github.com/waisiwei17/sony-a7c-open-plugin) | SMOD v2 头/钩子记录/RLC1 重定位/flags 语义（`core.c`） |
| 上游（适配层） | [yyffqq261020-yu/sony-a7c-fw203-adapter](https://github.com/yyffqq261020-yu/sony-a7c-fw203-adapter) | `smod.py` 校验器、SD `mods/` 安装方式 |
| 同代参考 | [chanhf/sony-a7c-dualhud-2.03](https://github.com/chanhf/sony-a7c-dualhud-2.03) | SMOD 模块工程范式：`mt2mod.py`（含地址台账 `used_addrs.json`）、README/DELIVERY 格式、fw 不入库约定 |
| 方法论 | [AlphaPrism-dev/prism-research](https://github.com/AlphaPrism-dev/prism-research) | 换方向先查上游；所有库地址现读 maps（每次开机 ASLR 不同） |

### 下游登记

目前没有已知的下游项目。基于本仓库做了别的机型/固件移植，欢迎开 issue 登记。

---

## 二、已实现

| # | 功能 | 状态 |
|---|---|---|
| 1 | 回放**单张全览**显示对焦框（绿框 18×12，无中心点） | ✅（RAM v14 真机验收） |
| 2 | 只解析 Sony MakerNote `0x2027`（refW,refH,focusX,focusY）→ 映射到 640×480 显示坐标 | ✅ |
| 3 | 相册索引/预览页（pvb≠0x10）不显示；菜单/弹窗打开（状态字 bit1，`getMenuExistenceStatus`）也隐藏 | ✅ |
| 4 | 横竖持自动切换：读 `libdig_level` 的 roll（double，`|roll|>45°`）→ 框 12×18 并按原厂画面旋转重定标居中 | ✅ |
| 5 | JPG + ARW 都支持（JPEG APP1 Exif 与裸 TIFF 同一解析器；C 版离线对齐 500/500） | ✅ |
| 6 | 切格式（RAW↔JPG，缓存命中不重读盘）不串位：`Fsys_Open` 路径分类 + 按「格式+文件名」记录表选焦点 | ✅ 真机验收 |
| 7 | 打包成 **SMOD v2 模块** `回放焦点显示.mod`（PIC、53 条 RLC1 重定位 / 4 库、AUTO_ON、3 钩） | ✅ 真机验收 |
| 8 | 页面门控＝ViewManager 层栈（照上游 ZVE10-Plugin）：顶层活跃视图必须是 `ViewSinglePb`（vtable `vu2+0xb115a8`）才显示 → 删除确认框 / 发送到手机框 / **按 fn 放大（ViewZoomPb）** 自动无框，退回全览自动回来 | ✅ 真机验收 |
| 9 | **层栈全空兜底**：`PB 0→PB 1` 重进回放后 ViewManager 四层 `cur` 全是 `0xffffffff`（照片正常显示但层栈未重建）→ 门控返回 2 放行，绿框直接出现（不必再放大一次校准）；顶层活跃层不是 ViewSinglePb 仍隐藏 | ✅ 真机 RAM 注入验收 |
| 10 | **缓存命中缺记录自读**（第 51 轮）：重启后 `g_media` 清零，相机对缓存命中的照片只调 `Fsys_Open` 不调 `Fsys_Read` → `fx_tick` 查无记录时按 `fx_open_hit` 保存的 DCIM 路径自调 `Fsys_Open(…,0)`→`Fsys_Read(≤16384)`→`Fsys_Close` 补读一次，数据经本模块 hook0 照常解析入表（同照片只试一次，读不到继续隐藏） | ✅ 真机 RAM 注入验收 |

---

## 三、机制

### 四个数据源（全部运行时现读，不写死）

1. **对焦点**：`Fsys_Read` 读出的文件头里 EXIF → IFD0 → ExifIFD → MakerNote（`0x927c`）→
   - `0x2027`：`refW, refH, focusX, focusY`（4×u16）
   - `0x2037`：`fw, fh`（对焦框尺寸，2×u16）
2. **页面状态**：`viewUnified2.so+0x4a479d` `getCurrentViewPbBase()` == `0x10` 才显示（单张全览）；
   `viewUnified2.so+0x4a4025` `getMenuExistenceStatus()`（同一状态字 bit1）== 0 才显示（菜单/弹窗打开时隐藏）。
3. **当前显示的格式/文件**：`libInfraFsys.so+0x1e57c` `Fsys_Open` 入口的路径参数 `A:\DCIM\...\DSCxxxxx.JPG/.ARW`
   （照上游 ZVE10-Plugin 的 fopen 后缀分类）。切格式命中缓存时相机不调 `Fsys_Read` 但一定调 `Fsys_Open`。
4. **横竖持**：`libdig_level.so` rw `+0x3c8` 的 double roll。
5. **当前视图（页面门控）**：`pViewManager = *(u32*)(libObj+0x148d34c)`；从最顶层往下扫，找第一个有 `cur_idx < cnt` 的 layer →
   `entries[cur_idx].viewObj` → `vptr`；只有 `vptr == viewUnified2+0xb115a8`（`ViewSinglePb`）才显示。
   删除确认 / 发送到手机对话框压在更高层上、按 fn 放大是 `ViewZoomPb`（vtable `vu2+0xb82958`）→ 都不显示。
   判据照上游 ZVE10-Plugin `zvp_menu_touch_is_single_pb_preview()`（读 ViewManager 图层栈）。
   **空栈兜底（第 49 轮）**：扫完四层都没有 `cur < cnt` 的活跃层 → 返回 2（放行）。现场复现：`PB 0 → PB 1`
   重进回放后四层 `cur` 全 `0xffffffff`、`pvb` 仍 `0x10`、屏上照片照常显示，旧逻辑给 0 → 一直无框，
   直到按 fn 放大/取消放大重建层栈（layer[1] cur 恢复 0xe）才回来。上游 `pbf_refresh_preview_visible()`
   对「从未识别到 preview」同样 fail-open。返回 2 而非 1 → 日志 `VMG 2`、`g_dbg[26]=2` 可区分兜底/正常路径。

### 三个钩子（模块版）

| 钩子 | 位置 | 打掉 | 作用 |
|---|---|---|---|
| hook0 | `libInfraFsys.so+0x19090`（`Fsys_Read` 入口 +8，第 50 轮挪来） | 8 B（`sub sp,#0x14; mov r5,r0; movs r0,#2; mov sl,r2`） | 入口前 8 字节（`push.w {r4-r11,lr}; mov r6,r1; ldr r1,[pc,#0x1fc]`）保持原厂不动（LookPicker 校验比对入口前 8 字节）。`fx_hook0_entry` 在 S 下方压 40 B 影子帧（`buf/len/fd` + `fx_post`），复刻 4 条被替换指令 → 回跳 `Fsys_Read+0x10`（`add r1,pc`，跳前恢复 `r1=0x40edc`）；原厂 r7 帧指针收尾 `pop.w {r4-r11,pc}` 正好弹出影子帧 → `fx_post` 调 `probe_after_read(buf,len,fd)` 写 `g_scr` 槽 + `g_media` 记录表，再用原厂入口 O 帧恢复调用者 r4-r11/lr 返回，返回值原样保留 |
| hook1 | `libObj.so+0x6184B4`（`postMousePress` 尾部 `bl 0x6183A4`） | 8 B（连同下一条 `add.w r7,r7,#0x14`） | `fx_hook1_entry` → `fx_attach()` 建 ticker 心跳层（兜底；AUTO_ON 时 core 在 UI 线程调 `on()` 已 attach）→ 跳原厂 bl 目标；`fx_hook1_ret` 补回 `add.w r7,r7,#0x14` 再跳 `libObj+0x6184BC` |
| hook2 | `libInfraFsys.so+0x1e584`（`Fsys_Open` 入口 +8，第 50 轮挪来） | 8 B（`sub sp,#0x14; mov r4,r0; movs r0,#1; mov r8,r2`） | 入口前 8 字节（`push.w {r4-r8,sb,lr}; mov r5,r1; ldr r1,[pc,#0xe4]`）保持原厂不动。`fx_hook2_entry`（此时 r0 仍是原厂 path）→ `fx_open_hit(path)` 路径分类（DCIM 且非 THMBNL：`.jpg/.jpeg/.jpe`→JPG、`.arw`→RAW、其它→隐藏；非 DCIM 忽略）→ 复刻 4 条 → 回跳 `Fsys_Open+0x10`（跳前恢复 `r1=0x3d3c4`、`r0=1`） |

### 切格式/翻页怎么选焦点（记录表）

- `fx_open_hit` 记下 `g_cur_kind`（1=JPG 2=RAW 3=其它）和 `g_name[kind]`＝文件名 stem 的小写 FNV-1a 哈希。
- probe 解析提交（POK / PF 无焦点）时写入 `g_media[32×16]` 记录表（按 `hash&31` 分桶，tag 最后写）：
  `refw,refh,cx,cy,ori,fw,fh,ok`。表不随 8 槽环轮转被挤掉（框消失事故的根因，见下）。
- tick：`g_cur_kind` 为 JPG/RAW 时直接查表（格式+文件名匹配）命中就画、无焦点记录就隐藏、没记录就隐藏等读盘
  （不拿别的格式/别的照片的遗留框顶替）；`g_cur_kind==0`（还没见过 open）回退老的「最新已提交槽」逻辑。
- **缓存命中补读（第 51 轮）**：`g_media` 在模块 bss，开机清零。冷启后第一次看缓存命中的照片，相机只调
  `Fsys_Open`（记下 `g_path[kind]` 与 `g_name[kind]`）而不调 `Fsys_Read` → 查表无记录。`fx_tick` 在
  页面门控全部通过后，若 `g_cur_kind` 为 JPG/RAW、有保存路径且该照片尚未尝试过（`g_rd_try[kind]!=hash`），
  置标记并调 `fx_self_read()`：照上游 ZVE10-Plugin `zvp_hal_read_sd_head` 的形态
  `Fsys_Open(path,&fh,0)` → 循环 `Fsys_Read(fh,g_rbuf+total,≤0x4000)` → `Fsys_Close(fh)`，最多读 0x4000
  （与 probe 解析窗口一致；文件头 16KB 已含 EXIF）；读到的数据照常经过本模块 hook0 的 `probe_after_read`
  入表，下个 tick 直接出框。同一张照片只试一次；`Fsys_Open` 失败（返回非 0）只写日志 `SRF` 不读不关；
  `g_media` 命中后清 `g_rd_try`。日志（需 `/setting/zvc/fx_dbg`）：`SRD0 <kind>`、`SRD <total>`、`  sh <hash>`、`SRF <rc>`；
  `g_dbg2[13]`=补读次数、`g_dbg2[14]`=最近 rc 或读出总字节。

### 绘制

`ux::wgtsys` 层 + `GEN_CacheInsImg` 640×480 RGBA4444 软画布：
`GRM_bitmapWriteLockBits` 直写 bits → 画 2px 绿框（`0x0F0F`）→ `sprite_set_img / sprite_invalidate` 提交。
每 ticker 仅在 sig/rot 变化时重画；`pvb!=0x10` 或未 attach 时 `overlay_hide`。

### 模块化关键：指针表 + RLC1（位置无关）

RAM 版 payload 是 ARM 态 `-fno-pic`（内部全是构建会话的绝对地址），换次开机必错位。模块版改为：

- **Thumb-2 + `-fPIC`**，编译用 zig cc（`-Xclang -target-feature -Xclang +thumb-mode -Xclang -target-feature -Xclang -neon`）；
- 所有库地址集中在 `g_tbl[53]`（`.data`，`volatile` 防折叠成 `movw/movt` 立即数），
  初值 = 构建会话（`offsets/maps_live35.txt`）运行时地址；
  `mt2mod.py --data` 把这块当 B 类数据指针处理：就地改写 + 登记 **RLC1**（53 条，4 个库：libObj / viewUnified2 / libInfraFsys / libdig_level）。
  core 加载时按本次开机实际基址重算（`bias = 实际基址 − ref_lo`）。
- 代码侧所有库调用/读数据都经 `g_tbl[i]`（汇编入口 `fx_hook0_entry/fx_hook1_entry` 也是 PC 相对 `adr` + 经 `fx_ptr(i)` 取表项）；
- 自身状态（`g_scr`、`g_ticker`、`g_vt`、`g_cw`、各种 counter）在模块 **bss**（core 分配并清零）。
- `on()` = `fx_mod_on`：打一条 `MOD ON` 日志，返回 3（core 验收要求低两位有 1）。
- `off()` = `fx_mod_off`：置 `g_stop=1` → tick 里隐藏浮层。

`.mod` 头：name=`回放焦点显示`，flags=`0xC`，fixup=`4`，跳板模板 `dff800f0`（`ldr.w pc,[pc,#4]`），
三处 hook 目标均 4 对齐。

---

## 四、踩过的坑（模块化这一轮）

- **Thumb 模式下 C 不能写 `r7`**（clang 把 r7 视为保留寄存器）→ svc 助手改放汇编 `fx_sys3`。
- **zig cc 默认带 `--gc-sections`**：没被引用的 `fx_mod_on/off`（只被 build 脚本按符号值引用）会被删 →
  linker 脚本 `KEEP(*(.text.fx_mod_on .text.fx_mod_off))`（并去掉 `--gc-sections` 选项也没用，zig 仍默认传）。
- **clang `-fPIC` 的常量池在 `.text` 里**（`ldr/vldr [pc,#imm]` 的字面量，如 double 180.0 / 除法魔数）：
  整段线性反汇编会中途停下。构建脚本按函数符号扫 PC 相对加载 → 把全部池槽作为
  `--data` 不透明数据区喂给 mt2mod；**mt2mod 为此增强**：`--data` 区间在反汇编/边界/覆盖检查里分段跳过
  （`seg_split/disasm_map/scan_*` 支持 `data_ranges`），selftest 基线（2172 B / `0c13cfe5…`）不变。
- **真机无 NEON，但 zig cc 的 `-mcpu=cortex_a5 -mfpu=vfpv3-d16` 挡不住 NEON（2026-12-20，B29）**：
  第一版模块一触屏就崩——`/proc/cpuinfo` 是 ARM-CXD900X0 / Cortex-A5（0xc05），Features 只有
  `vfpv3d16/vfpv4`、**没有 neon**，而 zig cc 仍按 +neon 编（ELF `.ARM.attributes` 标 `Advanced_SIMD_arch=2`，
  `memset` 内联成 `vst1.8 {d16,d17}`/`vst1.64`）。必须显式 `-Xclang -target-feature -Xclang -neon`
  （同源文件 74 条 v* → 0 条）；`tools/build_pbfocus_mod.py` 已内置 `neon_audit`（断言属性无 `0c 02` +
  沿控制流可达性扫 NEON，线性扫会被内联字面量池误报）。
- **手写钩子汇编纪律（2026-12-20，B30–B33）**：hook1 入口要把 r0–r3 原样交给原厂 `0x6183a4`
  （先 `bl fx_attach`/`fx_ptr` 到 r12，再 `pop {r0-r3,r4,lr}`）；`fx_post` 的 buf/len 在 `[sp,#0x18]/[sp,#0x1c]`
  （push 20 B 后），尾段只 `add sp,#0x24` 一次；`fx_tramp` 调 `fx_ptr` 前要护住 r2(len)（`mov r4,r2`），
  `movw/movt r1=0x40edc` 不留字面量池。
- **`-fPIC` 不能出现 `.got/.plt`**（构建脚本断言）：静态数据 `static`、导出函数 `hidden + noinline`；
  取函数地址（`g_vt[34]=&fx_tick`）由链接期常量解析，无动态重定位。
- **`g_tbl` 必须 `volatile`**：否则 clang 会把表项常量折叠回 `movw/movt` 立即数，重定位就丢了。
- **bss 起点必须 == payload 长度**：链接脚本 `.data` 末尾 `ALIGN(8)`、`__bss_start` 紧贴；不用 `--on-stub` 追加字节。
- **`maps` 快照里 ref_lo 用实测为基址（0x6432000 等）**：与同显不同（同显用 ELF link 基址），
  两种口径都成立——core 按库名找运行时基址算 bias，只要 RLC1 声明区间与表内值同口径即可。
  本次 B 类改写是"恒等改写"（link 值 == 原值），`--dry` 可复核 45/45 全部回算 ✓。
- **切格式错位的真凶（B36 序列，2026-12-20）**：切 RAW↔JPG 命中缓存时相机**不调 `Fsys_Read`**（只调 `Fsys_Open`
  带路径），旧逻辑继续用「最新解析槽」画框 → 屏幕是 JPG 却画着 ARW 的对焦点。试探过 `ACT_RecordFormatPlay::WidgetUpdateSync`
  （只在参数栏刷新时调，否）、viewUnified2/libObj/libInfraMediaCommon 数据区 diff（无格式字，否）。
  照上游 ZVE10-Plugin 的 fopen 后缀分类，加 hook `Fsys_Open` 入口做路径分类 → 按「格式 + 文件名 stem 哈希」选记录。
- **框莫名消失（第三十五轮）**：8 槽环（sig mod 8）会被后续解析挤掉，切回相机缓存的旧照片时不重读盘 → 找不到槽 →
  误判「没读到」隐藏。改为模块自带 32 桶记录表 `g_media`（probe 提交时写，不随环淘汰）。
- **非对齐 `ldr.w`（B34）**：clang 会把 4 个 `volatile u8` 读合并成 32 位 `ldr.w`，EXIF 缓冲是任意偏移 →
  真机对齐陷阱崩（emu 不挑对齐查不出）。读外部缓冲一律 `volatile const u8 *q` 逐字节拼。
- **菜单页也露绿框（第三十七轮）**：回放里按 MENU 时 `getCurrentViewPbBase()` 仍 0x10、`isPlaybackOpen()` 仍 1；
  加 `getMenuExistenceStatus()`（同一状态字 bit1）门控。
- **对话框/放大页仍有框（第四十四~四十六轮）**：状态字在删除确认框/发送到手机框/按 fn 放大时都不变。
  照上游 ZVE10-Plugin 的 `get_topmost_pb_view_ex()` 读 ViewManager 层栈：顶层 view 的 vptr 不是 `ViewSinglePb`
  就隐藏（`ViewZoomPb` 放大页天然被排除）。
- **诊断钩子引发崩溃（第四十六~四十七轮，已摘除）**：为查「退出放大崩 / 回取景对焦崩」临时加的三只诊断钩子
  （`ViewCautionToInstance` / `createLayer` / `ViewExecuteConfirmDlgToInstance`）中，`fx_hook3_entry` 续点后
  `blx op_new` 前漏恢复 `r0=0x18c`（寄存器里成了 T_VCONT 地址）→ 退出放大时崩。三只诊断钩子全删（只留 hook0/1/2）
  后回放放大进出 3 次、横竖切换、回取景对焦均不再崩。教训：**调试钩子也必须逐条核对被替换指令的寄存器语义，
  查完即删，不留常驻**；RAM 注入验证同 boot 不重复 attach（第 47 轮 pid 巧合 162 曾让 `same_boot` 误判）。
- **重进回放后一直无框（第 49 轮）**：`PB 0 → PB 1` 后 ViewManager 四层 `cur` 全 `0xffffffff`（照片照常显示、
  `pvb` 仍 0x10）→ 层栈门控恒 0 → 隐藏；按 fn 放大/取消放大重建层栈后才恢复。修法：`vm_gate_single_pb()`
  扫不到任何活跃层时返回 2（空栈兜底放行），顶层活跃层非 ViewSinglePb 仍返回 0。
- **构建脚本假常量池槽（B37）**：`const_pool_slots()` 若按函数体线性反汇编，扫进函数末尾字面量池后会错位译出假的
  `ldr [pc]` → 假 `--data` 槽可能落在真 32 位指令中间 → mt2mod 报「整段 code 可干净反汇编」失败。
  已改为控制流遍历（同 `neon_audit`），不再踩池。
- **与 LookPicker 冲突 `D0000004`（第 50 轮）**：LookPicker v2.3.1 扫描 `/mnt/mmca1/ZVC` 前会校验
  `libInfraFsys.so`（大小 0x689CC、首 4KB FNV-1a `0xAACA868E`）并比对 **8 个函数入口的前 8 字节**签名
  （0x18a0c / 0x18fc0 / 0x19088 Fsys_Read / 0x192a4 / 0x19e88 / 0x1a074 / 0x1a1dc / 0x1e57c Fsys_Open），
  8 字节逐字节比较（校验函数 0xF00，`ldrb` ×8）。我们此前在 Fsys_Read/Fsys_Open **入口**打 12 B 跳板
  （`dff800f0`+地址）破坏了入口字节 → 返回 -4 → 日志 `sd_scan d0000004`。修法：hook0/hook2 挪到
  **入口 +8**（`0x19090` / `0x1e584`，8 B 跳板，入口 `push.w/mov/ldr` 保持原厂），Fsys_Read 的读后解析改用
  「影子帧」：入口下方压 40 B（`buf/len/fd` + `fx_post|1`），原厂 `r7` 帧指针收尾的 `pop.w {r4-r11,pc}`
  正好弹影子帧进 `fx_post`，再用原厂入口 O 帧恢复调用者返回。注意两处 +8 区间里仍保留原厂 `add r1,pc`
  （`0x19098` / `0x1e58c`），回跳前必须恢复对应字面量（`0x40edc` / `0x3d3c4`）与 `r0`（2 / 1），
  `r6=buf`、`r5=fd`、`sl=len` 也要回填。
- **冷启后缓存命中照片不出框（第 51 轮）**：`g_media` 记录表在 bss，重启清零；相机对缓存命中的照片只调
  `Fsys_Open` 不调 `Fsys_Read` → 查表无记录 → `HIDE k`，要按 fn 放大触发读盘才补上。修法照上游
  `hal_fsys.c` 的 `zvp_hal_read_sd_head`（open→循环 read≤16KB→close）：`fx_self_read()` 用保存的 DCIM 路径
  自读 0x4000 文件头，数据经本模块 hook0 `probe_after_read` 照常入表；只在页面门控全通过（单张全览、
  无菜单、无对话框、顶层=ViewSinglePb）时触发，每张照片只试一次，失败只记日志不显示遗留框。
  实现细节：`g_tbl` 增 `T_FSYS_OPEN/T_FSYS_READ/T_FSYS_CLOSE`（PB_FSYS+0x1e57d/0x19089/0x18fc1，Thumb 位）；
  `g_path[kind]` 用逐字节拷贝（`ldrb/strb`，防非对齐 word 读）；`g_rbuf` 0x4000 对齐 8。

（RAM 注入阶段的完整台账在会话项目 `A7C_PB_FOCUS_BUGS.md` 第一至十八轮；摘录见 `docs/踩坑摘录.md`。）

---

## 五、目录

```
a7c-playback-focus/
├─ README.md                    ← 本文件
├─ DELIVERY.md                  交付总览：产物/校验/上机步骤/回滚
├─ src/
│  ├─ pb_focus_mod.c            模块主体：C 版 probe 解析器 + fx_tick 画框 + fx_attach/on/off（PIC）
│  ├─ pb_hooks.S                三个钩子入口（Read/Open/postMousePress）+ fx_sys3（svc 助手，Thumb 下替代内联 r7）
│  ├─ pb_tbl.h                  g_tbl 下标表（C/汇编共用）
│  └─ pb_focus.ld               平铺链接脚本（链接基址 0；.data 尾对齐；bss 紧跟）
├─ tools/
│  ├─ build_pbfocus_mod.py      一键构建：zig cc 编译→objcopy→常数池槽检测→mt2mod 出包（写地址台账）
│  ├─ verify_mod.py             离线复核 .mod：头/钩子/hook 模板/RLC1/入口反汇编抽查
│  ├─ host_probe_test.c         C 版 probe 的主机（x86）测试桩
│  └─ align_probe_test.py       对齐测试驱动：C probe vs Python 参考解析器（抽样 D:\chf 的 ARW/JPG）
├─ offsets/maps_live35.txt      构建会话的 /proc/<pid>/maps 快照（RLC1 ref_lo 口径依据）
├─ fw/                          固件目录（.so 不入库；SHA256.txt + README-固件来源.md）
├─ docs/踩坑摘录.md             RAM 阶段 + 模块化阶段坑点摘录
└─ build/
   ├─ 回放焦点显示.mod           ★ 交付件（SMOD v2 模块）
   └─ pb_focus_mod.report.md    mt2mod 生成的移植报告
```

---

## 六、构建与验证

```powershell
# 依赖：zig（含 zig cc / objcopy）、python venv（pyelftools + capstone）、modkit/mt2mod.py
$env:LIB_ROOT = "D:\fw203\playback_focus\a7c-playback-focus\fw"   # 4 个 .so 解包到这里
& <venv>\Scripts\python.exe tools\build_pbfocus_mod.py            # → build\回放焦点显示.mod
& <venv>\Scripts\python.exe tools\verify_mod.py build\回放焦点显示.mod

# 解析器离线对齐（可选，需相册样本目录）
zig cc -O1 -w -o build\host_probe_test.exe tools\host_probe_test.c
& <venv>\Scripts\python.exe tools\align_probe_test.py --samples 250
```

构建脚本默认路径可用环境变量 `ZIG` / `MT2MOD` / `LIB_ROOT` / `ADDR_BOOK` 覆盖。
出包前 mt2mod 严格模式全部检查必须通过（脚本内部断言 + mt2mod `[OK]` 列表）。

## 七、已知限制

- 仅针对 FW 2.03 build `39119_08.2026013101`；其它固件需重新核对 RVA（`g_tbl` 的 53 项 + 三个 hook）。
- 依赖 mlv2 core 的 SMOD v2 支持（含 `AUTO_ON`、`RLC1`、bss）。
- 已真机验收（SD 模块形态）；若其它机身异常，回滚方式见 `DELIVERY.md`（删掉 SD 上的 `.mod` 重启即可）。