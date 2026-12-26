/* pb_focus_mod.c — A7C FW2.03「回放焦点显示」SMOD v2 模块（位置无关 PIC 版）
 *
 * 由 RAM 注入版 v14（fx_focus.c + probe36）整合而来，改成可重定位的独立模块：
 *   - 不含任何编译期绝对地址常量：所有库地址都放在 g_tbl[] 指针表里
 *     （初值 = 构建会话 maps 的运行时地址；mt2mod --data 把它们登记为 B 类
 *      RLC1 重定位，core 加载时按本次开机实际基址重算）。
 *   - 代码用 zig cc -fPIC 编译（Thumb-2），自身数据一律 PC 相对寻址，
 *     状态在模块自己的 bss（core 在 code 之后分配并清零）。
 *   - 三个 hook（见 pb_hooks.S）：
 *       hook0  libInfraFsys.so +0x19090  Fsys_Read 入口 +8（8B；第50轮从入口 0x19088 挪来，
 *              避开 LookPicker 对入口前 8 字节的指纹校验）→ fx_post() 解析 EXIF
 *                (Sony MakerNote 0x2027 → refW,refH,cx,cy；0x2037 → fw,fh)
 *       hook2  libInfraFsys.so +0x1e584  Fsys_Open 入口 +8（8B；同上）→ fx_open_hit(path)
 *       hook1  libObj.so +0x6184B4  postMousePress 尾部 bl（8B）
 *              → fx_attach()（建 ticker 心跳层，和 RAM 版同一入口）
 *
 * 绘制：按上游 ZVE10-Plugin 路线（ux::wgtsys 层 + GEN_CacheInsImg 640x480
 *       RGBA4444 软画布，GRM_bitmapWriteLockBits 直写 bits → sprite_set_img /
 *       sprite_invalidate 提交），只在回放单张全览（pvb==0x10）画 18×12 绿框
 *       （竖持按 libdig_level roll 角切换：框 12×18，位置重定标居中）。
 */
#include <stdint.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t  s32;
#ifdef PB_HOST
typedef u32        uptr;   /* 主机离线测试（64 位）也按设备 32 位口径跑 */
#else
typedef uintptr_t  uptr;
#endif

/* 构建会话（maps_live35.txt）的库基址；build_pbfocus_mod.py 用 -D 传入 */
#ifndef PB_LIBOBJ
#define PB_LIBOBJ 0x06432000u
#endif
#ifndef PB_VU2
#define PB_VU2    0x16c54000u
#endif
#ifndef PB_FSYS
#define PB_FSYS   0x04af7000u
#endif
#ifndef PB_DLROLL
#define PB_DLROLL 0x0e4423c8u
#endif
/* 第48轮：PB_VU6（viewUnified6.so）已删 —— 那只诊断钩子早摘了，RLC1 不再声明按需加载的 viewUnified6.so */

/* ---------- 指针表（运行时地址初值；mt2mod 转成 link 值 + RLC1） ---------- */
#include "pb_tbl.h"

/* volatile：阻止编译器把表面常量折叠回 movw/movt 立即数（那样就丢了重定位） */
static volatile u32 g_tbl[T_N] = {
    [T_WIDGET_CTOR]     = PB_LIBOBJ + 0x06138a1u,
    [T_SET_LAYER]       = PB_LIBOBJ + 0x0613801u,
    [T_SET_POS]         = PB_LIBOBJ + 0x0613751u,
    [T_LAYER_ACTIVE]    = PB_LIBOBJ + 0x0615423u,
    [T_LAYER_CLEAR]     = PB_LIBOBJ + 0x061544du,
    [T_SET_ANIMATE]     = PB_LIBOBJ + 0x062cc49u,
    [T_MOVE_LAST]       = PB_LIBOBJ + 0x0627629u,
    [T_WIDGET_MOVE_LAST]= PB_LIBOBJ + 0x0613b4fu,
    [T_GENID]           = PB_LIBOBJ + 0x063cbfdu,
    [T_CREATE_LAYER]    = PB_LIBOBJ + 0x061723du,
    [T_SYSINST]         = PB_LIBOBJ + 0x0617025u,
    [T_ONANIMATE]       = PB_LIBOBJ + 0x062c8ebu,
    [T_W_SET_SIZE]      = PB_LIBOBJ + 0x0613d1du,
    [T_SET_PASSIVE]     = PB_LIBOBJ + 0x0613effu,
    [T_CI_CTOR]         = PB_LIBOBJ + 0x0152601u,
    [T_CI_SET_SIZE]     = PB_LIBOBJ + 0x0152151u,
    [T_CIP_CTOR]        = PB_LIBOBJ + 0x085df3bu,
    [T_CIP_ARENA]       = PB_LIBOBJ + 0x085df9du,
    [T_RM_CREATEIMG]    = PB_LIBOBJ + 0x061086du,
    [T_IMG_GETDATA]     = PB_LIBOBJ + 0x085a785u,
    [T_IMG_GETRESID]    = PB_LIBOBJ + 0x085a95bu,
    [T_GET_ARENA]       = PB_LIBOBJ + 0x014cf2fu,
    [T_GFX_GETINT]      = PB_LIBOBJ + 0x064118du,
    [T_GRM_LOCK]        = PB_LIBOBJ + 0x0684ea5u,
    [T_GRM_UNLOCK]      = PB_LIBOBJ + 0x0684eb5u,
    [T_GRM_ROWPY]       = PB_LIBOBJ + 0x0684fcfu,
    [T_SPRITE_SETIMG]   = PB_LIBOBJ + 0x0624e15u,
    [T_SPRITE_INV]      = PB_LIBOBJ + 0x0624ef5u,
    [T_L_ORIENT_EVENT]  = PB_LIBOBJ + 0x145461cu,
    [T_L_LOE]           = PB_LIBOBJ + 0x14546a8u,
    [T_L_CHG_ORI]       = PB_LIBOBJ + 0x1454548u,
    [T_L_INH_ORI]       = PB_LIBOBJ + 0x14546c8u,
    [T_HOOK1_ORIG]      = PB_LIBOBJ + 0x06183a4u + 1u,  /* bl 目标（Thumb 位） */
    [T_HOOK1_EPI]       = PB_LIBOBJ + 0x06184bcu + 1u,  /* hook 区后的原厂续点 */
    [T_PBOPEN]          = PB_VU2 + 0x04a1bffu,
    [T_GET_PVB]         = PB_VU2 + 0x04a479du,
    [T_GET_PVM]         = PB_VU2 + 0x0480989u,
    [T_GFX_FBW]         = PB_LIBOBJ + 0x06122f5u,
    [T_GFX_FBH]         = PB_LIBOBJ + 0x0612301u,
    [T_PANEL_ROT]       = PB_VU2 + 0x055dbcd,
    [T_VIEW_PAT]        = PB_VU2 + 0x055d985u,
    [T_FSREAD12]        = PB_FSYS + 0x19098u + 1u,      /* Fsys_Read + 0x10（第50轮：hook0 挪到入口+8，续点=0x19098 add r1,pc） */
    [T_DL_ROLL]         = PB_DLROLL,
    [T_FSOPEN12]        = PB_FSYS + 0x1e58cu + 1u,      /* Fsys_Open + 0x10（第50轮：hook2 挪到入口+8，续点=0x1e58c add r1,pc） */
    [T_GET_MENU]        = PB_VU2 + 0x04a4025u,           /* getMenuExistenceStatus：读状态字 bit1（菜单/弹窗打开时=1） */
    [T_GET_CAUTION]     = PB_VU2 + 0x04a4ae5u,           /* getCautionModeStatus：读状态字 bit14（caution/消息确认对话框打开=1） */
    [T_LKM_NUM]         = PB_LIBOBJ + 0x149261u,         /* LkmLayerinfoIF::GetLogicalLayerNum（Thumb 位自带） */
    [T_LKM_VIS]         = PB_LIBOBJ + 0x14927du,         /* LkmLayerinfoIF::IsVisibleLayer(int) */
    [T_VM]              = PB_LIBOBJ + 0x148d34cu,        /* pViewManager 全局指针（第44轮：ViewManager 图层栈门控） */
    [T_VSPB]            = PB_VU2 + 0x0b115a8u,           /* ViewSinglePb vtable：和 view 对象 +0 的 vptr 比较 */
    /* 第51轮：缓存命中时相机只 Fsys_Open 不 Fsys_Read → g_media 没记录 → 模块自己补读文件头一次
       （照上游 ZVE10-Plugin zvp_hal_read_sd_head：Fsys_Open(path,&fh,0) → Fsys_Read ≤16384B → Fsys_Close） */
    [T_FSYS_OPEN]       = PB_FSYS + 0x1e57cu + 1u,      /* Fsys_Open 入口（Thumb 位；会再进本模块 hook2 → fx_open_hit） */
    [T_FSYS_READ]       = PB_FSYS + 0x19088u + 1u,      /* Fsys_Read 入口（Thumb 位；会再进本模块 hook0 → probe_after_read 解析记账） */
    [T_FSYS_CLOSE]      = PB_FSYS + 0x18fc0u + 1u,      /* Fsys_Close 入口（Thumb 位） */
};

/* 第47轮：删除第40–42轮的三只诊断钩子（hook3 ViewCautionToInstance / hook4 WidgetSystem::createLayer /
   hook5 ViewExecuteConfirmDlgToInstance）及其计数器 —— 三个候选门控真机都已证伪（VCAUT 恒 0、ECD 恒 0、
   CL 只在进回放翻一次），上游 ZVE10-Plugin 也没有这类视图工厂钩子（它只读 ViewManager 图层栈）。
   hook3 的汇编入口还留着一处 r0 未恢复的 bug（续点要 r0=0x18c，实际成了续点地址 → op_new 巨值必崩），
   留着纯属隐患；页面门控由第44/45轮的 ViewManager 层栈门控（vm_gate_single_pb）全权负责。 */

/* 汇编钩子入口（pb_hooks.S）通过它取表项（PC 相对调用，不经过 GOT） */
__attribute__((visibility("hidden"), noinline))
u32 fx_ptr(u32 i)
{
    return g_tbl[i];
}

/* ---------- 类型（与 RAM 版一致；float 实参按 AAPCS softfp，见 B25） ---------- */
typedef int (*fn_osal_valloc)(u32 id, u32 *out, u32 sz, u32 fl);
typedef int (*fn_ret_int)(void);
typedef int (*fn_ret_int1)(int);
typedef void (*fn_void)(void *);
typedef void (*fn_bool)(void *, int);
typedef void (*fn_ctor)(void *);
typedef void (*fn_set_layer)(void *, const u32 *);
typedef void (*fn_set_pos)(void *, const float *);
#if defined(__arm__)
#define PB_PCS __attribute__((pcs("aapcs")))
#else
#define PB_PCS                      /* 主机离线测试（x86）不上 pcs 属性 */
#endif
typedef void (*fn_set_size)(void *, float, float) PB_PCS;
typedef u32  (*fn_gen_id)(const char *);
typedef void *(*fn_create_layer)(void *, const u32 *);
typedef void *(*fn_sysinst)(void);
typedef int  (*fn_pbopen)(void);
typedef void (*fn_cip_ctor)(void *, u32, u32, int);
typedef void (*fn_cip_arena)(void *, u32);
typedef int  (*fn_rm_createimg)(const void *, void *);
typedef void *(*fn_img_getdata)(void *);
typedef u32  (*fn_img_getresid)(void *);
typedef u32  (*fn_get_arena)(void *);
typedef void *(*fn_gfx_getint)(void *);
typedef int  (*fn_grm_lock)(void *, int, void **);
typedef int  (*fn_grm_unlock)(void *);
typedef int  (*fn_grm_rowpy)(void *, u16 *);
typedef void (*fn_sprite_setimg)(void *, u32, u32);

#define FNC(i)    ((void *)(uptr)(g_tbl[(i)]))

#ifndef FORCE_SHOW
#define FORCE_SHOW 0
#endif

#define COL_FRAME 0x0F0Fu
#define COL_DOT   0x0B0Fu

#define CW_W 640
#define CW_H 480

/* ---------- 内联 ARM syscalls（svc 本体在 pb_hooks.S 的 fx_sys3：Thumb 下 C 不能写 r7） ---------- */
__attribute__((visibility("hidden")))
extern long fx_sys3(u32 nr, u32 a1, u32 a2, u32 a3);
static long sys3(long nr, u32 a1, u32 a2, u32 a3)
{
    return fx_sys3((u32)nr, a1, a2, a3);
}
static int gettid_self(void) { return (int)sys3(224, 0, 0, 0); }

void *pb_memcpy(void *d, const void *s, unsigned n)
{
    u8 *a = (u8 *)d; const u8 *b = (const u8 *)s;
    while (n--) *a++ = *b++;
    return d;
}
void *pb_memset(void *d, int c, unsigned n)
{
    u8 *a = (u8 *)d;
    while (n--) *a++ = (u8)c;
    return d;
}

u32 __aeabi_uidiv(u32 n, u32 d)
{
    if (d == 0) return 0;
    if (d > n) return 0;
    u32 q = 0, r = 0;
    for (int i = 31; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1u);
        if (r >= d) { r -= d; q |= (1u << i); }
    }
    return q;
}
s32 __aeabi_idiv(s32 n, s32 d)
{
    if (d == 0) return 0;
    u32 un = n < 0 ? (u32)(-n) : (u32)n;
    u32 ud = d < 0 ? (u32)(-d) : (u32)d;
    u32 q = __aeabi_uidiv(un, ud);
    return ((n ^ d) < 0) ? -(s32)q : (s32)q;
}

/* ---------- logging（/setting/zvc/fx.log，模块版保留：排查用） ----------
   g_log_on：只有当 /setting/zvc/fx_dbg 这个标记文件存在时才写日志（fx_attach/fx_mod_on 时检查一次）。
   默认关闭 → 量产/正常使用零日志零 fsync，不拖慢取景、翻页和横竖重画。 */
#define LOG_PATH "/setting/zvc/fx.log"
#define LOG_FLAG "/setting/zvc/fx_dbg"
static u32 g_loglines, g_log_on;
static void log_probe_flag(void)
{
    long fd = sys3(5, (u32)(uptr)LOG_FLAG, 0, 0);   /* O_RDONLY 探测 */
    if (fd >= 0) { g_log_on = 1; sys3(6, (u32)fd, 0, 0); }
}
static void log_raw(const char *s)
{
    if (!g_log_on) return;
    u32 n = 0; while (s[n]) n++;
    long fd = sys3(5, (u32)(uptr)LOG_PATH, 0x441u, 0644u);
    if (fd >= 0) {
        sys3(4, (u32)fd, (u32)(uptr)s, n);
        sys3(118, (u32)fd, 0, 0);   /* fsync：崩后日志数据块不丢（之前只长了 size，内容是 0） */
        sys3(6, (u32)fd, 0, 0);
    }
}
static void log_tag_n(const char *tag, u32 v)
{
    if (!g_log_on) return;
    if (g_loglines >= 4000) return;
    g_loglines++;
    char b[48]; int i = 0;
    while (tag[i] && i < 30) { b[i] = tag[i]; i++; }
    char t[12]; int k = 0;
    if (v == 0) t[k++] = '0';
    while (v && k < 11) { u32 q = __aeabi_uidiv(v, 10); t[k++] = (char)('0' + (v - q * 10)); v = q; }
    while (k > 0) b[i++] = t[--k];
    b[i++] = '\n';
    b[i] = 0;
    log_raw(b);
}
static void log_num_free(const char *tag, u32 v)
{
    if (!g_log_on) return;
    char b[48]; int i = 0;
    while (tag[i] && i < 30) { b[i] = tag[i]; i++; }
    char t[12]; int k = 0;
    if (v == 0) t[k++] = '0';
    while (v && k < 11) { u32 q = __aeabi_uidiv(v, 10); t[k++] = (char)('0' + (v - q * 10)); v = q; }
    while (k > 0) b[i++] = t[--k];
    b[i++] = '\n';
    b[i] = 0;
    log_raw(b);
}
static void log_hex_n(const char *tag, u32 v)
{
    if (!g_log_on) return;
    if (g_loglines >= 4000) return;
    g_loglines++;
    char b[40]; int i = 0;
    while (tag[i] && i < 24) { b[i] = tag[i]; i++; }
    b[i++] = '0'; b[i++] = 'x';
    for (int s = 28; s >= 0; s -= 4) {
        u32 d = (v >> s) & 0xf;
        b[i++] = (char)(d < 10 ? '0' + d : 'a' + (d - 10));
    }
    b[i++] = '\n'; b[i] = 0;
    log_raw(b);
}

/* ---------- 共享状态区 g_scr（原 probe36 的 SCR，偏移语义原样保留） ---------- */
#define S_CNT 0x00
#define S_LEN 0x04
#define S_HND 0x08
#define S_TYPE 0x0c
#define S_W0 0x10
#define S_W1 0x14
#define S_SIGCNT 0x18
#define S_OKCNT 0x1c
#define S_REFW 0x20
#define S_REFH 0x24
#define S_CX 0x28
#define S_CY 0x2c
#define S_FW 0x30
#define S_FH 0x34
#define S_ORIENT 0x38
#define S_TIFFOFF 0x3c
#define S_MNOFF 0x40
#define S_IFD0 0x44
#define S_EXIF 0x48
#define S_N0 0x4c
#define RING_OFF 0x80
#define V_IFD0 0x200
#define V_N    0x204
#define V_ORIENT 0x208
#define V_EXIF 0x20c
#define V_MN   0x210
#define V_REFW 0x214
#define V_REFH 0x218
#define V_CX   0x21c
#define V_CY   0x220
#define V_FW   0x224
#define V_FH   0x228
#define V_SLOT 0x22c
#define HIST_OFF 0x280
#define RVAL_OFF 0x480

static volatile u8 g_scr[0x1000] __attribute__((aligned(8)));

static u32 scr_get(u32 off) { return *(volatile u32 *)(g_scr + off); }
static void scr_set(u32 off, u32 v) { *(volatile u32 *)(g_scr + off) = v; }
/* 真机读文件缓冲必须逐字节（volatile u8）：不能让 clang 合并成 32 位 ldr.w——
   EXIF 条目值字段在 TIFF 里是任意偏移（IFD0 条目 e+8 落在 buf+30 这种 2 mod 4 地址），
   合并出来的非对齐 ldr.w 在真机（对齐模型/非对齐支持未知的嵌入式内核）上会直接崩；
   旧版正是死在 T2n 之后 IFD0 循环里 0x8769 分支的唯一一条非对齐 ldr.w 上。 */
static u32 scr_rd16(const u8 *p)
{
    volatile const u8 *q = p;
    return (u32)q[0] | ((u32)q[1] << 8);
}
static u32 scr_rd32(const u8 *p)
{
    volatile const u8 *q = p;
    return (u32)q[0] | ((u32)q[1] << 8) | ((u32)q[2] << 16) | ((u32)q[3] << 24);
}

/* ---------- fx 状态（probe 不 attach：挂载只走 on()（core UI 线程）或 hook1 兜底） ---------- */
static volatile u32 g_attached, g_running, g_cv_done, g_stop, g_force;
static volatile u32 g_ticks, g_tid, g_tlayer;
void fx_attach(void);

/* ---------- 第34轮：按 Fsys_Open 路径识别「屏幕当前显示的格式」（照上游 ZVE10-Plugin 的路径后缀分类） ----------
   g_cur_kind: 0=未知(未见 open，回退旧逻辑) 1=JPG 2=RAW(ARW) 3=其它(视频等，隐藏)
   g_name[k]: 该格式最近一次 Fsys_Open 的文件名 stem 哈希（判断缓存记录是不是同一张照片）
   g_sig_hash[slot]: probe 提交某信号时对应的 stem 哈希（写入在 slot[15]=sig 之前） */
static volatile u32 g_cur_kind, g_open_gen;
static volatile u32 g_name[3];
static volatile u32 g_sig_hash[8];
/* 第35轮：8 槽环会被后续解析挤掉（切回的旧缓存照片不再重读盘 → 找不到槽 → 框消失）。
   改成模块自带的照片记录表：按「格式 + 文件名 stem 哈希」索引，probe 提交时写入、不随环淘汰。
   e[0]=tag(hash，最后写) e[1]=kind e[2..8]=refw,refh,cx,cy,ori,fw,fh e[9]=ok(1 有焦点 / 2 无焦点)
   第53轮：32 桶太小（R+J 双格式把表填满，真机 RAM 实测 bucket15 里 de401e5e k1 与 e03de2ed k2 已经互撞）
   → 128 桶 × 16 word（+6KB bss）；桶冲突只会让 tick 补读一次（自愈），不会盖掉别的记录。 */
#define FX_MEDIA_BUCKETS 128u
static volatile u32 g_media[128 * 16];
/* 第53轮：probe 不是线程安全的——相机 UI 线程读预览 JPG（131072 缓冲）和 tick 线程自读文件头（g_rbuf）
   会同时进 Fsys_Read 的 hook0 → 两个线程共用 g_scr 的 S_xx / V_xx / HIST 槽，互相把 V_EXIF/S_N0 清掉
   → 其中一个线程解析到一半 PFAIL 成 PF 2 → 提交 ok=2「无焦点」记录把正常记录顶掉 → tick 显示 NOF k 隐藏
   （真机 fx.log dh511 实证：DSC00951/00955/00959 都是 POK(自读 ARW) 与 PF 2(相机预览读) 并发）。
   修法：probe 入口 try-lock（ldrex/strex），抢不到就整段跳过（不解析不提交，camera 预览读跳过无副作用），
   tick 自读发现记录没写进去且期间发生过跳过 → 下一 tick 重读重试（最多 3 次/次 tick，连续跳过则保持重试）。 */
static volatile u32 g_probe_busy, g_probe_skip;

/* 第51轮：重启后相机对「缓存命中」的照片只调 Fsys_Open 不调 Fsys_Read → 模块的 g_media（重启即清）没记录
   → fx_tick 查不到记录只能 HIDE k（旧版一直无框，直到按 fn 放大触发读盘才补上记录）。
   照上游 ZVE10-Plugin zvp_hal_read_sd_head() 的做法：fx_open_hit 存下 DCIM 照片的完整路径；
   tick 通过全部页面门控后若 kind=1/2 查无记录，就用 libInfraFsys 的 Fsys_Open/Fsys_Read/Fsys_Close
   自己读文件头 0x4000 字节（Fsys_Read 会再进本模块 hook0 → probe_after_read，按正常流程解析并写 g_media）。
   读不到就保持 HIDE（不显示遗留框）。同一张照片（同 hash）只补读一次，避免失败时每帧重试。 */
#define FX_PATH_MAX 104
static char g_path[3][FX_PATH_MAX];
static volatile u32 g_path_ok[3];
static volatile u32 g_rd_try[3];       /* 已尝试补读过的照片 hash（命中记录后清 0） */
static volatile u32 g_rd_try_gen[3];   /* 第52轮：上次补读完成时的 g_open_gen（之后相机再 Fsys_Open 本照片才允许重试一次） */
static u8 g_rbuf[0x4000] __attribute__((aligned(8)));

/* 第52轮：RAW+JPEG 同录（R+J）丢框。
   同一条号 DSCxxxxx.JPG / DSCxxxxx.ARW 的 stem 哈希 h 相同，而记录表桶原来只按 h&31 索引、桶里只存一条
   （me[1]=kind）→ 两种格式的同名照片落在同一桶互相覆盖：相机读了另一格式的 probe（或 POK/PF）
   就把当前格式的记录顶掉 → tick 查 me[1]!=ck 当「无记录」→ 触发自读；若补读后又被另一格式顶掉，
   g_rd_try[ck]==h 挡住重试 → 一直 HIDE k；切到别的照片（换 hash）才恢复。
   修法：桶索引把 kind 混进去，两种格式各占一桶，互不覆盖（记录里仍存 tag=h 与 kind 双校验）。 */
static volatile u32 *fx_media_rec(u32 h, u32 kind)
{
    u32 idx = (h ^ (kind * 0x9e3779b1u)) & (FX_MEDIA_BUCKETS - 1u);
    return (volatile u32 *)(g_media + (idx << 4));
}

/* 偏移合法性：off+need 不越界（避开指针加法溢出） */
static int off_ok(const u8 *base, const u8 *end, u32 off, u32 need)
{
    u32 avail;
    if (base > end) return 0;
    avail = (u32)(end - base);
    return off <= avail && need <= avail - off;
}

/* ---------- C 版 probe（照 probe36 汇编逐条等价：只认小端 II；失败保留 stage） ---------- */
/* 第53轮：真正的解析体（只在持锁时被调用；内部用 g_scr 的共享暂存 S_xx / V_xx / HIST 槽，必须串行） */
__attribute__((visibility("hidden"), noinline))
static void probe_parse(const u8 *buf, u32 len, u32 fd)
{
    if (scr_get(S_CNT) == 0u) log_raw("R1\n");   /* 诊断：hook0 第一次进 probe */
    scr_set(S_CNT, scr_get(S_CNT) + 1);
    {
        u32 r1 = (scr_get(S_CNT) - 1u) & 15u;
        volatile u32 *ring = (volatile u32 *)(g_scr + RING_OFF + (r1 << 4));
        ring[0] = len;
        ring[1] = 0;
        ring[2] = scr_rd32(buf);
        ring[3] = scr_rd32(buf + 4);
    }
    u32 win = len > 0x4000u ? 0x4000u : len;
    const u8 *end = buf + win;
    if (len < 8) return;

    u32 type;
    if (buf[0] == 0xff && buf[1] == 0xd8) type = 1;
    else if (buf[0] == 'I' && buf[1] == 'I' && buf[2] == 0x2a && buf[3] == 0) type = 2;
    else if (buf[0] == 'M' && buf[1] == 'M' && buf[2] == 0 && buf[3] == 0x2a) type = 3;
    else {
        /* 诊断（第30轮）：非照片头的 Fsys_Read 以前静默丢弃，切格式后如果走了别的读取路径就看不见。
           大块未识别读先记下来：len / fd / 头 8 字节。 */
        if (len >= 1024u) {
            log_num_free("RX ", len);
            log_num_free("  fd ", fd);
            log_hex_n("  w0 ", scr_rd32(buf));
            log_hex_n("  w1 ", scr_rd32(buf + 4));
        }
        return;
    }

    u32 sig = scr_get(S_SIGCNT) + 1u;   /* 候选信号号：解析确认后才提交（辅助预览缓冲不提交，不占号） */
    log_num_free("PR ", sig);
    log_num_free("PFD ", fd);
    log_hex_n("PBUF ", (u32)(uptr)buf);
    log_num_free("PLEN ", len);
    volatile u32 *slot = (volatile u32 *)(g_scr + HIST_OFF + (((sig - 1u) & 7u) << 6));
    for (int k = 0; k < 16; k++) slot[k] = 0;
    slot[0] = type;
    slot[14] = scr_rd32(buf);
    scr_set(S_LEN, len);
    scr_set(S_HND, 0);
    scr_set(S_TYPE, type);
    scr_set(S_W0, scr_rd32(buf));
    scr_set(S_W1, scr_rd32(buf + 4));
    {
        u32 rv = (sig - 1u) & 7u;
        *(volatile u32 *)(g_scr + RVAL_OFF + (rv << 2)) = 0;
    }
    scr_set(S_REFW, 0); scr_set(S_REFH, 0); scr_set(S_CX, 0); scr_set(S_CY, 0);
    scr_set(S_FW, 0); scr_set(S_FH, 0);
    scr_set(S_TIFFOFF, 0); scr_set(S_MNOFF, 0); scr_set(S_IFD0, 0);
    scr_set(S_EXIF, 0); scr_set(S_N0, 0);
    scr_set(S_ORIENT, 1);
    scr_set(V_EXIF, 0); scr_set(V_MN, 0); scr_set(V_REFW, 0); scr_set(V_REFH, 0);
    scr_set(V_CX, 0); scr_set(V_CY, 0); scr_set(V_FW, 0); scr_set(V_FH, 0);
    scr_set(V_ORIENT, 1);

#define PFAIL() goto pfail

    /* ---- TIFF base ---- */
    const u8 *tiff = 0;
    if (type == 1u) {
        const u8 *p = buf + 2;
        int guard = 0;
        for (;;) {
            if (++guard > 64) PFAIL();
            if (p + 4 > end) PFAIL();
            if (p[0] != 0xff) PFAIL();
            u8 m = p[1];
            if (m == 0xda) PFAIL();
            if (m == 0xd8 || m == 0x01 || (m >= 0xd0 && m <= 0xd7)) { p += 2; continue; }
            u32 seg = ((u32)p[2] << 8) | p[3];
            if (seg <= 2) PFAIL();
            if (m == 0xe1 && seg >= 8 && p + 10 <= end &&
                p[4] == 0x45 && p[5] == 0x78 && p[6] == 0x69 && p[7] == 0x66 &&
                p[8] == 0 && p[9] == 0) {
                tiff = p + 10;
                break;
            }
            p = p + 2 + seg;
        }
    } else {
        tiff = buf;
    }
    if (tiff + 8 > end) PFAIL();
    if (!(tiff[0] == 'I' && tiff[1] == 'I' && tiff[2] == 0x2a && tiff[3] == 0)) PFAIL();
    scr_set(S_TIFFOFF, (u32)(tiff - buf));
    slot[2] = 1;
    log_num_free("T1 ", (u32)(tiff - buf));

    /* ---- IFD0：0x0112 Orientation / 0x8769 ExifIFD ---- */
    {
        u32 ifd0 = scr_rd32(tiff + 4);
        scr_set(S_IFD0, ifd0);
        log_hex_n("T2i ", ifd0);
        if (!off_ok(tiff, end, ifd0, 2)) PFAIL();
        const u8 *p0 = tiff + ifd0;
        scr_set(V_IFD0, (u32)(uptr)p0);
        u32 n0 = scr_rd16(p0);
        log_num_free("T2n ", n0);
        if (n0 == 0 || n0 > 256) PFAIL();
        scr_set(V_N, n0); scr_set(S_N0, n0);
        const u8 *e = p0 + 2;
        while (n0) {
            if (e + 12 > end) PFAIL();
            u32 tag = scr_rd16(e);
            if (tag == 0x0112) {
                u32 o = scr_rd16(e + 8);
                scr_set(V_ORIENT, o); scr_set(S_ORIENT, o);
            } else if (tag == 0x8769) {
                u32 ex = scr_rd32(e + 8);
                scr_set(V_EXIF, ex); scr_set(S_EXIF, ex);
            }
            e += 12; n0--;
        }
        log_num_free("T2 ", ifd0);
    }
    {
        u32 exif = scr_get(V_EXIF);
        if (!exif) PFAIL();
        slot[2] = 2;
        if (!off_ok(tiff, end, exif, 2)) PFAIL();
        const u8 *pe = tiff + exif;
        u32 n1 = scr_rd16(pe);
        if (n1 == 0 || n1 > 256) PFAIL();
        scr_set(V_N, n1);
        const u8 *e = pe + 2;
        for (;;) {
            if (!n1) PFAIL();
            if (e + 12 > end) PFAIL();
            u32 tag = scr_rd16(e);
            if (tag == 0x927c) {
                u32 mn = scr_rd32(e + 8);
                if (!mn) PFAIL();
                scr_set(V_MN, mn); scr_set(S_MNOFF, mn);
                slot[2] = 3;
                break;
            }
            e += 12; n1--;
        }
        log_num_free("T3 ", exif);
    }

    /* ---- MakerNote：可选 "SONY" 前缀 +12；找 0x2027 / 0x2037 ---- */
    {
        u32 mo = scr_get(V_MN);
        if (!off_ok(tiff, end, mo, 2)) PFAIL();
        const u8 *pm = tiff + mo;
        if (pm + 4 <= end && pm[0] == 'S' && pm[1] == 'O' && pm[2] == 'N' && pm[3] == 'Y') pm += 12;
        if (pm + 2 > end) PFAIL();
        u32 n2 = scr_rd16(pm);
        if (n2 == 0 || n2 > 512) PFAIL();
        scr_set(V_N, n2);
        slot[2] = 4;
        const u8 *e = pm + 2;
        while (n2) {
            if (e + 12 > end) PFAIL();
            u32 tag = scr_rd16(e);
            if (tag == 0x2027) {
                u32 vo = scr_rd32(e + 8);
                if (!off_ok(tiff, end, vo, 8)) PFAIL();
                const u8 *v = tiff + vo;
                scr_set(V_REFW, scr_rd16(v));
                scr_set(V_REFH, scr_rd16(v + 2));
                scr_set(V_CX, scr_rd16(v + 4));
                scr_set(V_CY, scr_rd16(v + 6));
            } else if (tag == 0x2037) {
                u32 vo = scr_rd32(e + 8);
                if (!off_ok(tiff, end, vo, 6)) PFAIL();
                const u8 *v = tiff + vo;
                scr_set(V_FW, scr_rd16(v));
                scr_set(V_FH, scr_rd16(v + 2));
            }
            e += 12; n2--;
        }
        log_num_free("T4 ", mo);
    }
    slot[2] = 5;
    {
        u32 rw = scr_get(V_REFW), rh = scr_get(V_REFH);
        u32 cx = scr_get(V_CX), cy = scr_get(V_CY);
        if (!rw || !rh || cx > rw || cy > rh) PFAIL();
        scr_set(S_OKCNT, scr_get(S_OKCNT) + 1);
        scr_set(S_REFW, rw); scr_set(S_REFH, rh);
        scr_set(S_CX, cx); scr_set(S_CY, cy);
        scr_set(S_FW, scr_get(V_FW)); scr_set(S_FH, scr_get(V_FH));
        scr_set(S_ORIENT, scr_get(V_ORIENT));
        /* 字段全部填完再提交：先 slot[15]=sig 再 ok=1 最后 SIGCNT=sig（tick 只认已提交的槽） */
        slot[2] = 6;
        slot[3] = rw; slot[4] = rh; slot[5] = cx; slot[6] = cy;
        slot[7] = scr_get(S_ORIENT); slot[8] = scr_get(S_FW); slot[9] = scr_get(S_FH);
        slot[10] = scr_get(S_TIFFOFF); slot[11] = scr_get(S_MNOFF);
        slot[12] = scr_get(S_IFD0); slot[13] = scr_get(S_EXIF);
        g_sig_hash[(sig - 1u) & 7u] = g_name[type == 1u ? 1u : 2u];
        {
            u32 mk = (type == 1u) ? 1u : 2u;
            u32 mh = g_name[mk];
            volatile u32 *me = fx_media_rec(mh, mk);   /* 第52轮：按 (hash,kind) 分桶，R+J 两种格式互不覆盖 */
            me[2] = rw; me[3] = rh; me[4] = cx; me[5] = cy;
            me[6] = scr_get(S_ORIENT); me[7] = scr_get(S_FW); me[8] = scr_get(S_FH);
            me[1] = mk; me[9] = 1u;
            me[0] = mh;
        }
        slot[1] = 1;
        slot[15] = sig;
        scr_set(S_SIGCNT, sig);
        log_tag_n("POK ", sig);
        log_num_free("tkp ", g_ticks);
        return;
    }
pfail:
    if (slot[2] <= 4u && scr_get(S_N0) <= 6u) {
        /* 没有 MakerNote 的小 EXIF（IFD0 仅 4 项）＝ 相机的缩放预览等辅助缓冲，不是一张照片的焦点来源：
           不提交信号（不占号、槽留空），tick 完全看不到它，不会拿它顶掉真正的照片数据。 */
        slot[15] = 0;
        log_tag_n("AUX ", slot[2]);
        return;
    }
    /* 像照片但读不到焦点（MakerNote 在却无 0x2027 / 有完整 EXIF 无 MakerNote）→ 提交成「无焦点」信号，界面隐藏 */
    g_sig_hash[(sig - 1u) & 7u] = g_name[type == 1u ? 1u : 2u];
    {
        u32 mk = (type == 1u) ? 1u : 2u;
        u32 mh = g_name[mk];
        volatile u32 *me = fx_media_rec(mh, mk);   /* 第52轮：按 (hash,kind) 分桶 */
        me[1] = mk; me[9] = 2u; me[0] = mh;
    }
    slot[1] = 2;
    slot[15] = sig;
    scr_set(S_SIGCNT, sig);
    log_tag_n("PF ", slot[2]);
    slot[10] = scr_get(S_TIFFOFF);
    slot[11] = scr_get(S_MNOFF);
    slot[12] = scr_get(S_IFD0);
    slot[13] = scr_get(S_EXIF);
    return;
#undef PFAIL
}

/* 第53轮：串行入口（asm fx_post 调的就是这个名字）。try-lock 用 ldrex/strex 原子交换；
   抢不到（另一线程正在 probe）→ 整段跳过：只动计数器 + 一行日志（PSK），不碰 g_scr、不写记录。
   相机预览缓冲的读被跳过无副作用（记录由 tick 自读或下一次读补齐）；
   tick 自读的 probe 被跳过 → fx_self_read 看 g_probe_skip 有没有涨 → 重读重试。 */
__attribute__((visibility("hidden"), noinline))
void probe_after_read(const u8 *buf, u32 len, u32 fd)
{
    if (!buf) return;
    if (__atomic_exchange_n(&g_probe_busy, 1u, __ATOMIC_ACQUIRE) != 0u) {
        g_probe_skip = g_probe_skip + 1u;
        if (g_log_on && len >= 8u &&
            ((buf[0] == 0xffu && buf[1] == 0xd8u) || (buf[0] == 'I' && buf[1] == 'I')))
            log_tag_n("PSK ", len);   /* 像照片头的读被跳过才记一行，免刷屏 */
        return;
    }
    probe_parse(buf, len, fd);
    __atomic_store_n(&g_probe_busy, 0u, __ATOMIC_RELEASE);
}

/* ---------- fx 状态 ---------- */
static u8  g_ticker[0x200] __attribute__((aligned(8)));
static u32 g_vt[42] __attribute__((aligned(8)));
static uptr *g_orig_vt;   /* 第54轮：ctor 后原厂 widget 类表指针（off() 时把 ticker 的 vptr 还原回它） */
static u8  g_cw[0x400] __attribute__((aligned(8)));
static volatile u32 g_layer, g_cl_id, g_tl_id;
static volatile u32 g_shown, g_last_sig, g_pb_state, g_err;
static volatile u32 g_cv_try, g_cv_ok, g_vis;
static volatile u32 g_dbg[32];
static volatile u32 g_dbg2[16];
static volatile u32 g_dbg3[16];
static u32 g_ore_t, g_ore_cnt;
static u32 g_v9_init, g_fbw, g_fbh, g_prt, g_vp, g_loe, g_chg, g_inh;
static u32 g_pv_init, g_pv_b, g_pv_m;
static u32 g_rot, g_rot_drawn, g_tr_vsig, g_tr_vsl, g_menu, g_caut, g_vm_gate;
static u32 g_lkm_last;   /* 第41轮 LKM 位图日志去重 */
static void *g_sys;
static u32 g_gfx, g_bmp, g_rid, g_pitch, g_rowpx;
static u8 *g_bits;

static volatile u32 *scr32(void) { return (volatile u32 *)g_scr; }

/* 层/画布名带一个每次都不一样的后缀：同一进程里重新 attach 时旧层还活着，同名 createLayer 会直接崩
   （B21/B26）。第54轮：原来后缀取 scr_get(S_CNT)+1（bss 里），但 mlv2 core 关→开走的 load_code
   会把整个 bss 清零 → S_CNT 归 0 → 后缀又变回 1，和本 boot 第一次 attach 建的层重名 → 开关模块必崩
   （dh511 日志 387012 停在 i 无 tl、整机重启的根因）。改成用 gettimeofday 微秒 + 栈地址 + 序号混出
   一个不依赖 bss 的值：重新 attach 时时间肯定变了，名字必然不同。 */
static char g_nm[32];
static u32 g_name_seq;
static u32 fx_uniq_id(void)
{
    volatile u32 tv[2];
    tv[0] = 0; tv[1] = 0;
    sys3(78, (u32)(uptr)tv, 0, 0);   /* gettimeofday(&tv, NULL) */
    u32 s = tv[1] ^ (tv[0] << 16);
    s ^= ((u32)(uptr)&tv) << 4;
    g_name_seq++;
    s ^= g_name_seq * 0x9e3779b1u;
    if (!s) s = 1;
    return s;
}
static const char *mk_name(const char *pre, u32 v)
{
    int i = 0;
    while (pre[i] && i < 20) { g_nm[i] = pre[i]; i++; }
    g_nm[i++] = '_';
    char t[12]; int k = 0;
    if (!v) t[k++] = '0';
    while (v && k < 11) { u32 q = v / 10u; t[k++] = (char)('0' + (v - q * 10u)); v = q; }
    while (k > 0) g_nm[i++] = t[--k];
    g_nm[i] = 0;
    return g_nm;
}

/* ---------- 映射（与 RAM 版 map_focus 相同） ---------- */
static int map_focus(u32 refw, u32 refh, u32 cx, u32 cy, u32 ori, u32 fw, u32 fh, int rot,
                     int *ox, int *oy, int *ow, int *oh)
{
    const u32 SW = 640, SH = 480;
    if (!refw || !refh) return 0;
    if (ori < 1 || ori > 8) ori = 1;
    int swap = (ori >= 5);
    u32 imgw = refw, imgh = refh;
    u32 dwi = swap ? imgh : imgw;
    u32 dhi = swap ? imgw : imgh;
    if (!dwi || !dhi) return 0;
    u32 dw = SW;
    u32 dh = (SW * dhi) / dwi;
    if (dh > SH) { dh = SH; dw = (SH * dwi) / dhi; }
    if (!dw || !dh) return 0;
    int dx = (int)((SW - dw) / 2);
    int dy = (int)((SH - dh) / 2);
    u32 nx = (cx * 100000u) / refw;
    u32 ny = (cy * 100000u) / refh;
    if (nx > 100000u) nx = 100000u;
    if (ny > 100000u) ny = 100000u;
    u32 tx = nx, ty = ny;
    switch (ori) {
    case 2: tx = 100000u - nx; break;
    case 3: tx = 100000u - nx; ty = 100000u - ny; break;
    case 4: ty = 100000u - ny; break;
    case 5: tx = ny; ty = nx; break;
    case 6: tx = 100000u - ny; ty = nx; break;
    case 7: tx = 100000u - ny; ty = 100000u - nx; break;
    case 8: tx = ny; ty = 100000u - nx; break;
    default: break;
    }
    int px = dx + (int)((tx * dw) / 100000u);
    int py = dy + (int)((ty * dh) / 100000u);
    int bw = 18, bh = 12;
    if (swap) { bw = 12; bh = 18; }
    if (fw > 0 && fh > 0) {
        if (swap) { bw = (int)((fh * dw) / refh); bh = (int)((fw * dh) / refw); }
        else      { bw = (int)((fw * dw) / refw); bh = (int)((fh * dh) / refh); }
    }
    if (bw < 12) bw = 12;
    if (bh < 12) bh = 12;
    if ((u32)bw > dw) bw = (int)dw;
    if ((u32)bh > dh) bh = (int)dh;
    int x = px - bw / 2;
    int y = py - bh / 2;
    if (x < dx) x = dx;
    if (y < dy) y = dy;
    if (x + bw > dx + (int)dw) x = dx + (int)dw - bw;
    if (y + bh > dy + (int)dh) y = dy + (int)dh - bh;
    if (rot) {
        int W2, H2, k1, k2, k, dw2, dh2, dx2, dy2, bx, by, ncx, ncy, nbw, nbh;
        W2 = (int)dh; H2 = (int)dw;
        k1 = (int)((640u * 1000u) / (u32)W2);
        k2 = (int)((480u * 1000u) / (u32)H2);
        k = (k1 < k2) ? k1 : k2;
        dw2 = (W2 * k) / 1000;
        dh2 = (H2 * k) / 1000;
        dx2 = (int)((640u - (u32)dw2) / 2u);
        dy2 = (int)((480u - (u32)dh2) / 2u);
        bx = px - (int)(SW / 2u);
        by = py - (int)(SH / 2u);
        if (rot == 1) { ncx = (int)(SW / 2u) + (k * by) / 1000; ncy = (int)(SH / 2u) - (k * bx) / 1000; }
        else          { ncx = (int)(SW / 2u) - (k * by) / 1000; ncy = (int)(SH / 2u) + (k * bx) / 1000; }
        nbw = bh;
        nbh = bw;
        if (nbw < 12) nbw = 12;
        if (nbh < 12) nbh = 12;
        if (nbw > dw2) nbw = dw2;
        if (nbh > dh2) nbh = dh2;
        x = ncx - nbw / 2;
        y = ncy - nbh / 2;
        if (x < dx2) x = dx2;
        if (y < dy2) y = dy2;
        if (x + nbw > dx2 + dw2) x = dx2 + dw2 - nbw;
        if (y + nbh > dy2 + dh2) y = dy2 + dh2 - nbh;
        bw = nbw; bh = nbh;
    }
    *ox = x; *oy = y; *ow = bw; *oh = bh;
    return 1;
}

/* ---------- 画布 ---------- */
static int canvas_clear(void)
{
    if (!g_bmp || !g_pitch) return -1;
    void *bits = 0;
    int rc = ((fn_grm_lock)(uptr)g_tbl[T_GRM_LOCK])((void *)(uptr)g_bmp, -1, &bits);
    if (rc != 0 || !bits) {
        log_tag_n("ERR lk ", (u32)rc);
        return -2;
    }
    g_bits = (u8 *)bits;
    g_dbg[23] = (u32)(uptr)bits;
    pb_memset(bits, 0, g_pitch * CW_H);
    ((fn_grm_unlock)(uptr)g_tbl[T_GRM_UNLOCK])((void *)(uptr)g_bmp);
    return 0;
}

static void put_px(int x, int y, u16 c)
{
    u16 *p = (u16 *)(g_bits + (u32)y * g_pitch) + x;
    *(volatile u16 *)p = c;
}

static void span_fill(int x, int y, int w, u16 c)
{
    if (w <= 0) return;
    u16 *dst = (u16 *)(g_bits + (u32)y * g_pitch) + x;
    int col = 0;
    if ((((uptr)(dst + col)) & 3u) != 0u) {
        *(volatile u16 *)(dst + col) = c;
        col++;
    }
    volatile u32 *d32 = (volatile u32 *)(dst + col);
    int pairs = (w - col) >> 1;
    u32 c2 = (u32)c | ((u32)c << 16);
    for (int i = 0; i < pairs; i++) d32[i] = c2;
    col += pairs * 2;
    if (col < w) *(volatile u16 *)(dst + col) = c;
}

static void draw_box(int x, int y, int bw, int bh)
{
    const int T = 2;
    for (int r = 0; r < T; r++) {
        span_fill(x, y + r, bw, COL_FRAME);
        span_fill(x, y + bh - 1 - r, bw, COL_FRAME);
    }
    for (int r = T; r < bh - T; r++) {
        put_px(x, y + r, COL_FRAME);
        put_px(x + 1, y + r, COL_FRAME);
        put_px(x + bw - 2, y + r, COL_FRAME);
        put_px(x + bw - 1, y + r, COL_FRAME);
    }
}

static void fill_rect(int x, int y, int w, int h, u16 c)
{
    (void)x; (void)y; (void)w; (void)h; (void)c;   /* 标定块已退场（用户确认标定验证无用） */
}

static void overlay_show(void)
{
    ((fn_set_size)(uptr)g_tbl[T_CI_SET_SIZE])(g_cw, (float)CW_W, (float)CW_H);
    ((fn_bool)(uptr)g_tbl[T_LAYER_ACTIVE])((void *)(uptr)g_layer, 1);
    ((fn_void)(uptr)g_tbl[T_MOVE_LAST])((void *)(uptr)g_layer);
    ((fn_void)(uptr)g_tbl[T_WIDGET_MOVE_LAST])(g_cw);
    ((fn_void)(uptr)g_tbl[T_SPRITE_INV])(g_cw + 0x164);
}
static void overlay_hide(void)
{
    ((fn_set_size)(uptr)g_tbl[T_CI_SET_SIZE])(g_cw, 0.0f, 0.0f);
    ((fn_bool)(uptr)g_tbl[T_LAYER_ACTIVE])((void *)(uptr)g_layer, 0);
    ((fn_void)(uptr)g_tbl[T_SPRITE_INV])(g_cw + 0x164);
}

static void canvas_commit(void)
{
    u8 *sprite = g_cw + 0x164;
    ((fn_sprite_setimg)(uptr)g_tbl[T_SPRITE_SETIMG])(sprite, g_rid, 0x80u);
    ((fn_void)(uptr)g_tbl[T_SPRITE_INV])(sprite);
}

static int canvas_create(void)
{
    pb_memset(g_cw, 0, 0x400);
    ((fn_ctor)(uptr)g_tbl[T_CI_CTOR])(g_cw);
    log_raw("cv0\n");
    if (!g_sys) return -1;
    ((fn_bool)(uptr)g_tbl[T_SET_PASSIVE])(g_cw, 1);
    g_cl_id = ((fn_gen_id)(uptr)g_tbl[T_GENID])(mk_name("FX_PB_FOCUS_C15", fx_uniq_id()));
    void *ly = ((fn_create_layer)(uptr)g_tbl[T_CREATE_LAYER])(g_sys, (const u32 *)&g_cl_id);
    if (!ly) { log_raw("ERR cvlayer\n"); return -2; }
    g_layer = (u32)(uptr)ly;
    ((fn_bool)(uptr)g_tbl[T_LAYER_CLEAR])(ly, 0);
    ((fn_bool)(uptr)g_tbl[T_LAYER_ACTIVE])(ly, 0);
    log_hex_n("cvl ", g_layer);
    ((fn_set_layer)(uptr)g_tbl[T_SET_LAYER])(g_cw, (const u32 *)&g_cl_id);
    float xy[2];
    xy[0] = 0.0f; xy[1] = 0.0f;
    ((fn_set_pos)(uptr)g_tbl[T_SET_POS])(g_cw, xy);
    ((fn_set_size)(uptr)g_tbl[T_W_SET_SIZE])(g_cw, (float)CW_W, (float)CW_H);
    ((fn_set_size)(uptr)g_tbl[T_CI_SET_SIZE])(g_cw, (float)CW_W, (float)CW_H);
    log_raw("cv1\n");

    g_cw[0x20c] = 1;
    u32 param[16];
    pb_memset(param, 0, sizeof(param));
    ((fn_cip_ctor)(uptr)g_tbl[T_CIP_CTOR])(param, (u32)CW_W, (u32)CW_H, 7);
    u32 arena = ((fn_get_arena)(uptr)g_tbl[T_GET_ARENA])(g_cw);
    ((fn_cip_arena)(uptr)g_tbl[T_CIP_ARENA])(param, arena);
    log_tag_n("cva ", arena);

    void *img_data = g_cw + 0x15c;
    int created = ((fn_rm_createimg)(uptr)g_tbl[T_RM_CREATEIMG])(param, img_data);
    log_tag_n("cvi ", (u32)created);
    if (!created) {
        pb_memset(param, 0, sizeof(param));
        ((fn_cip_ctor)(uptr)g_tbl[T_CIP_CTOR])(param, (u32)CW_W, (u32)CW_H, 7);
        created = ((fn_rm_createimg)(uptr)g_tbl[T_RM_CREATEIMG])(param, img_data);
        log_tag_n("cvi2 ", (u32)created);
        if (!created) { log_raw("ERR cvimg\n"); return -3; }
    }
    g_gfx = (u32)(uptr)((fn_img_getdata)(uptr)g_tbl[T_IMG_GETDATA])(img_data);
    g_bmp = g_gfx ? (u32)(uptr)((fn_gfx_getint)(uptr)g_tbl[T_GFX_GETINT])((void *)(uptr)g_gfx) : 0;
    if (!g_gfx || !g_bmp) { log_raw("ERR cvbmp\n"); return -4; }
    g_rid = ((fn_img_getresid)(uptr)g_tbl[T_IMG_GETRESID])(img_data);
    u8 *sprite = g_cw + 0x164;
    ((fn_sprite_setimg)(uptr)g_tbl[T_SPRITE_SETIMG])(sprite, g_rid, 0x80u);
    g_cw[0x20e] = 1;
    g_cw[0x20d] = 1;

    u16 rp = 0;
    if (((fn_grm_rowpy)(uptr)g_tbl[T_GRM_ROWPY])((void *)(uptr)g_bmp, &rp) == 0 && rp > 0) g_rowpx = rp;
    else g_rowpx = CW_W;
    g_pitch = g_rowpx * 2u;

    log_hex_n("cvbmp ", g_bmp);
    log_hex_n("cvrid ", g_rid);
    log_tag_n("cvrow ", g_rowpx);

    if (canvas_clear() != 0) { log_raw("ERR cvclr\n"); return -5; }

    ((fn_set_size)(uptr)g_tbl[T_CI_SET_SIZE])(g_cw, 0.0f, 0.0f);
    ((fn_bool)(uptr)g_tbl[T_SET_ANIMATE])(g_cw, 0);
    ((fn_void)(uptr)g_tbl[T_SPRITE_INV])(sprite);
    g_cv_ok = 1;
    log_raw("cv ok\n");
    return 0;
}

/* 用一组焦点数据在当前 g_rot 下画框；成功返回 1 */
static int draw_focus(u32 tag_sig, u32 refw, u32 refh, u32 cx, u32 cy, u32 ori, u32 fw, u32 fh)
{
    int x, y, bw, bh;
    if (!map_focus(refw, refh, cx, cy, ori, fw, fh, (int)g_rot, &x, &y, &bw, &bh)) {
        log_tag_n("D1 mapfail ", tag_sig);
        return 0;
    }
    if (!g_shown) {
        overlay_show();
        g_shown = 1;
        g_vis = 1;
    }
    if (canvas_clear() == 0) {
        draw_box(x, y, bw, bh);
        canvas_commit();
    }
    g_rot_drawn = g_rot;
    g_dbg[3] = 1;
    g_dbg[5] = (u32)x; g_dbg[6] = (u32)y; g_dbg[7] = (u32)bw; g_dbg[8] = (u32)bh;
    g_dbg[9] = cx; g_dbg[10] = cy; g_dbg[11] = refw; g_dbg[12] = refh; g_dbg[13] = ori;
    g_dbg[19] = g_cv_ok; g_dbg[20] = g_rid; g_dbg[21] = g_pitch; g_dbg[22] = g_rowpx;
    log_tag_n("SHOW sig ", tag_sig);
    log_num_free("tks ", g_ticks);
    log_tag_n("  x ", (u32)x);
    log_tag_n("  y ", (u32)y);
    log_tag_n("  w ", (u32)bw);
    log_tag_n("  h ", (u32)bh);
    return 1;
}

/* ---------- hook2：libInfraFsys Fsys_Open 入口（路径分类，照上游 ZVE10-Plugin fopen 后缀分类） ----------
   切格式时相机不调 Fsys_Read（缓存命中）但一定调 Fsys_Open 并带路径 A:\DCIM\...\DSCxxxxx.JPG/.ARW：
   只观测记次数（g_dbg[29]）+ 前 120 次路径（OP <n> <path>），分类结果写 g_cur_kind/g_name（见上）。 */
static volatile u32 g_open_cnt;
static char fx_lc(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
static int fx_ext_is(const char *e, const char *s)
{
    int i = 0;
    while (s[i]) { if (fx_lc(e[i]) != s[i]) return 0; i++; }
    return e[i] == 0;
}
/* A:\DCIM\<dir>\DSCxxxxx.JPG/.ARW → 1=JPG 2=RAW 3=其它(隐藏)；非 DCIM 或 THMBNL 缩略图 → 0 忽略。hash_out=文件名 stem 哈希(FNV-1a, 小写) */
static u32 fx_classify_open(const char *p, u32 *hash_out)
{
    int n = 0, last_dot = -1, last_sep = -1, has_dcim = 0, has_thm = 0;
    if (!p) return 0;
    while (p[n] && n < 240) n++;
    for (int i = 0; i < n; i++) {
        char c = fx_lc(p[i]);
        if (c == '\\' || c == '/') last_sep = i;
        else if (c == '.' && i > last_sep) last_dot = i;
    }
    for (int i = 0; i + 4 <= n; i++)
        if (fx_lc(p[i]) == 'd' && fx_lc(p[i + 1]) == 'c' && fx_lc(p[i + 2]) == 'i' && fx_lc(p[i + 3]) == 'm') has_dcim = 1;
    for (int i = 0; i + 6 <= n; i++)
        if (fx_lc(p[i]) == 't' && fx_lc(p[i + 1]) == 'h' && fx_lc(p[i + 2]) == 'm' && fx_lc(p[i + 3]) == 'b' &&
            fx_lc(p[i + 4]) == 'n' && fx_lc(p[i + 5]) == 'l') has_thm = 1;
    if (!has_dcim || has_thm) return 0;
    if (last_dot <= last_sep || last_dot < 0) return 3;
    {
        u32 h = 2166136261u;
        for (int i = last_sep + 1; i < last_dot; i++) { h ^= (u32)(u8)fx_lc(p[i]); h *= 16777619u; }
        if (hash_out) *hash_out = h;
    }
    {
        const char *e = p + last_dot + 1;
        if (fx_ext_is(e, "jpg") || fx_ext_is(e, "jpeg") || fx_ext_is(e, "jpe")) return 1;
        if (fx_ext_is(e, "arw")) return 2;
        return 3;
    }
}
__attribute__((visibility("hidden"), noinline))
void fx_open_hit(const char *path)
{
    g_open_cnt++;
    g_dbg[29] = g_open_cnt;
    if (!g_log_on && g_open_cnt <= 4u) log_probe_flag();
    if (g_log_on && g_open_cnt <= 120u) {
        char b[104]; int i = 0;
        b[i++] = 'O'; b[i++] = 'P'; b[i++] = ' ';
        char t[12]; int k = 0; u32 v = g_open_cnt;
        while (v && k < 11) { u32 q = __aeabi_uidiv(v, 10); t[k++] = (char)('0' + (v - q * 10)); v = q; }
        while (k > 0) b[i++] = t[--k];
        b[i++] = ' ';
        if (path) {
            int n = 0;
            while (path[n] && n < 60 && i < 98) { b[i++] = path[n++]; }
        }
        b[i++] = '\n'; b[i] = 0;
        log_raw(b);
    }
    {
        u32 hh = 0;
        u32 kd = fx_classify_open(path, &hh);
        if (kd) {
            if (kd == 1u || kd == 2u) {
                g_name[kd] = hh;
                /* 第51轮：存下完整路径，供「缓存命中无记录」时模块自读文件头（fx_self_read）用 */
                int i = 0;
                if (path) while (path[i] && i < FX_PATH_MAX - 1) { g_path[kd][i] = path[i]; i++; }
                g_path[kd][i] = 0;
                g_path_ok[kd] = (i > 0) ? 1u : 0u;
            }
            g_cur_kind = kd;
            g_open_gen++;
            g_dbg[30] = kd;
            g_dbg[31] = g_open_gen;
            if (g_log_on && g_open_gen <= 200u) { log_tag_n("KIND ", kd); log_hex_n("  hash ", hh); }
        }
    }
}

/* ---------- 第51轮：缓存命中无记录时模块自读文件头（照上游 ZVE10-Plugin src/hal/hal_fsys.c zvp_hal_read_sd_head） ----------
   上游做法（原文）：s_fsys_open(path,&fh,0) → 循环 s_fsys_read(fh, buf+total, want≤16384) → s_fsys_close(fh)；
   只在单张全览预览态调用（上游注释：严禁在删除弹窗/批量删除/菜单/网格视图期间调 read_sd_head）。
   A7C 这边同样只在 fx_tick 通过全部页面门控（pb=1、pvb==0x10、menu=0、ViewManager 顶层=ViewSinglePb、caution=0）
   且 g_media 查无当前照片记录时调用；读 0x4000 字节（= probe 的解析窗口上限），长度够 EXIF（真机实测 T4 982(JPG)/5218(ARW)）。
   Fsys_Read 进入的是原厂入口 0x19088：hook0（+8）照常进 fx_post → probe_after_read(g_rbuf, len, fh) 解析并写 g_media；
   Fsys_Open 进入原厂入口 0x1e57c：hook2（+8）照常 fx_open_hit(path)（同路径同 hash，只 g_open_gen++）。
   读不到/打开失败 → 什么都不提交，tick 继续 HIDE（不显示遗留框）。 */
typedef int (*fn_fsys_open_t)(const char *, int *, int);
typedef int (*fn_fsys_read_t)(int, void *, u32);
typedef int (*fn_fsys_close_t)(int);

/* 第53轮返回值：0 = 本次不再重试（记录已写 ok=1/2，或文件读/解析真实失败）；
   1 = probe 被另一线程占用而整段跳过（记录没写进去）→ 调用方清掉 g_rd_try，下一 tick 自动重试。 */
__attribute__((visibility("hidden"), noinline))
static int fx_self_read(u32 ck, u32 h)
{
    int attempt;
    if (ck > 2u || !g_path_ok[ck] || g_path[ck][0] == 0) return 0;
    for (attempt = 0; attempt < 3; attempt++) {
        int fh = -1;
        int rc;
        u32 total = 0;
        u32 skip0 = g_probe_skip;
        rc = ((fn_fsys_open_t)(uptr)g_tbl[T_FSYS_OPEN])(g_path[ck], &fh, 0);
        g_dbg2[14] = (u32)rc;
        if (rc != 0 || fh < 0) {
            log_tag_n("SRF ", (u32)rc);
            return 0;
        }
        while (total < 0x4000u) {
            u32 want = 0x4000u - total;
            int rd;
            if (want > 16384u) want = 16384u;
            rd = ((fn_fsys_read_t)(uptr)g_tbl[T_FSYS_READ])(fh, (void *)(uptr)(g_rbuf + total), want);
            if (rd <= 0) break;
            total += (u32)rd;
        }
        ((fn_fsys_close_t)(uptr)g_tbl[T_FSYS_CLOSE])(fh);
        g_dbg2[14] = total;
        log_num_free("SRD ", total);
        {
            volatile u32 *me = fx_media_rec(h, ck);
            if (me[0] == h && me[1] == ck) {     /* hook0 probe 把记录写进去了（ok=1 或 2） */
                log_hex_n("  sh ", h);
                return 0;
            }
        }
        if (g_probe_skip == skip0) {             /* probe 真跑了却没产出记录（解析失败等）→ 不再重试 */
            log_hex_n("  sh ", h);
            return 0;
        }
        /* 否则：probe 抢锁失败被整段跳过（另一线程正在解析）→ 重读一次 */
    }
    return 1;
}

/* 第44轮：按上游 ZVE10-Plugin 的思路读 ViewManager 图层栈（zvp_menu_touch_is_single_pb_preview）：
   从最顶层往下扫，最顶上那个「有 cur_idx」的层决定当前视图；只有当前视图是 ViewSinglePb
   （单张回放全览）才允许画框 —— 删除确认 / 发送到手机对话框会压在更高的层上 → 隐藏。
   A7C 现场（2026-12-21，vu2 基址 0x16a43000 的 boot）：
     vm=*(u32*)(libObj+0x148d34c)；cnt=*(u32*)vm(=42)；layer_mgr=*(u32*)(vm+0x14)（+0=层数=4）；
     entries=*(u32*)(vm+0x20)（每项 16B：{w, viewObj, id, e4}）；layers=*(u32*)(vm+0x68)（4 个节点指针）；
     layer 节点 +0=cur_idx（0xffffffff=空）；view 对象 +0=vptr（+4=state）。
     全览：layer[1].cur=14 → entries[14].viewObj.vptr == vu2+0xb115a8 (ViewSinglePb)
     删除确认框：layer[1].cur=-1、layer[2].cur=32 → slot32 的视图 vptr=viewUnified5 vtable（非 ViewSinglePb） */
static u32 vm_gate_single_pb(void)
{
    u32 vm = *(volatile u32 *)((uptr)g_tbl[T_VM]);
    if (!vm) return 0u;
    u32 cnt = *(volatile u32 *)((uptr)vm);
    if (cnt == 0u || cnt > 128u) return 0u;
    u32 lm = *(volatile u32 *)((uptr)(vm + 0x14u));
    if (!lm) return 0u;
    u32 nl = *(volatile u32 *)((uptr)lm);
    if (nl == 0u || nl > 16u) return 0u;
    u32 la = *(volatile u32 *)((uptr)(vm + 0x68u));
    u32 ent = *(volatile u32 *)((uptr)(vm + 0x20u));
    if (!la || !ent) return 0u;
    for (s32 i = (s32)nl - 1; i >= 0; i--) {
        u32 node = *(volatile u32 *)((uptr)(la + (u32)i * 4u));
        if (!node) continue;
        u32 cur = *(volatile u32 *)((uptr)node);
        if (cur >= cnt) continue;
        u32 ev = *(volatile u32 *)((uptr)(ent + cur * 16u + 4u));
        if (!ev) continue;
        u32 vp = *(volatile u32 *)((uptr)ev);
        return (vp == (u32)(uptr)g_tbl[T_VSPB]) ? 1u : 0u;
    }
    /* 第49轮：层栈全空（4 层 cur 全是 0xffffffff）→ 返回 2（"空栈兜底"）。
       现场（dh501/dh502）：PB 0→PB 1 重进回放后 ViewManager 四层 cur 全 -1，但屏上单张照片照常显示、
       pvb 仍是 0x10（调用方已判）；此时门控旧逻辑给 0 → 一直无框，直到按 fn 放大/取消放大重建层栈
       （layer[1] cur 恢复 0xe → ViewSinglePb）框才回来。上游 pbf_refresh_preview_visible 对
       "从未识别到 preview" 也是 fail-open 兜底；这里同理：没有任何活跃层 → 认为单张全览可见。
       返回 2 而不是 1，便于联机 RAM 读 g_dbg[26]/日志 "VMG 2" 区分兜底路径与正常 VSPB 路径。 */
    return 2u;
}

/* ---------- ticker onAnimate ---------- */
__attribute__((visibility("hidden")))
void fx_tick(void *self)
{
    if (!g_running) return;
    if (self != (void *)g_ticker) {
        g_running = 0;
        g_err = 0x51;
        log_raw("ERR self\n");
        return;
    }
    if (!g_tid) { g_tid = (u32)gettid_self(); log_num_free("TID ", g_tid); }  /* 自动 attach 可能不在 UI 线程：tick 线程改为首次 tick 现绑 */
    g_ticks++;
    g_dbg[1] = g_ticks;
    if (g_stop) {
        if (g_cv_ok && g_shown) { overlay_hide(); g_shown = 0; }
        return;
    }
    if (!g_cv_done) {
        if (g_cv_try >= 3) { g_cv_done = 2; return; }
        g_cv_try++;
        int rc = canvas_create();
        if (rc) {
            g_err = 0x52;
            log_tag_n("ERR cv rc ", (u32)(-rc));
            return;
        }
        g_cv_done = 1;
        return;
    }
    if (g_cv_done == 2 || !g_cv_ok) return;

    int pb = ((fn_pbopen)(uptr)g_tbl[T_PBOPEN])();
    if ((u32)pb != g_pb_state) {
        g_pb_state = (u32)pb;
        log_tag_n("PB ", (u32)pb);
    }
    g_dbg[2] = (u32)pb;

    {
        u32 pvb = (u32)((fn_ret_int)(uptr)g_tbl[T_GET_PVB])();
        g_dbg[24] = pvb;
        if (pvb != 0x10u && !FORCE_SHOW && !g_force) {
            if (g_shown) { overlay_hide(); g_shown = 0; log_raw("HIDE pv\n"); }
            g_vis = 0;
            g_last_sig = 0;
            g_dbg[3] = 0;
            return;
        }
    }
    {
        /* 第37轮：回放里按 MENU 打开菜单时 PbBase 仍是 0x10 → 得看状态字 bit1（getMenuExistenceStatus）。
           菜单/弹窗挂着时隐藏绿框，关掉后自然重画。 */
        u32 mn = (u32)((fn_ret_int)(uptr)g_tbl[T_GET_MENU])();
        g_dbg[15] = mn;
        if (mn != g_menu) { g_menu = mn; log_num_free("MNUE ", mn); }
        if (mn && !FORCE_SHOW && !g_force) {
            if (g_shown) { overlay_hide(); g_shown = 0; log_raw("HIDE menu\n"); }
            g_last_sig = 0;
            g_dbg[3] = 0;
            return;
        }
    }
    {
        /* 第44轮：ViewManager 图层栈门控（上游路线）：最顶活跃层的当前视图必须是 ViewSinglePb。
           删除确认 / 发送到手机等对话框压在更高的 layer 上 → 顶层不是 ViewSinglePb → 隐藏绿框。
           第49轮：vg==2 = 层栈全空兜底（PB 1 重进回放后层 cur 全 -1 的现场）→ 放行；只有 0 才隐藏。 */
        u32 vg = vm_gate_single_pb();
        g_dbg[26] = vg;
        if (vg != g_vm_gate) { g_vm_gate = vg; log_num_free("VMG ", vg); }
        if (!vg && !FORCE_SHOW && !g_force) {
            if (g_shown) { overlay_hide(); g_shown = 0; log_raw("HIDE vm\n"); }
            g_last_sig = 0;
            g_dbg[3] = 0;
            return;
        }
    }
    {
        /* 第38轮：删除确认等 caution/消息对话框打开时 PbBase 仍是 0x10、menu bit1 仍 0
           → 看 getCautionModeStatus（同一状态字 bit14）。对话框挂着时隐藏，关掉后自然重画。 */
        u32 ct = (u32)((fn_ret_int)(uptr)g_tbl[T_GET_CAUTION])();
        g_dbg[14] = ct;
        if (ct != g_caut) { g_caut = ct; log_num_free("CAUT ", ct); }
        if (ct && !FORCE_SHOW && !g_force) {
            if (g_shown) { overlay_hide(); g_shown = 0; log_raw("HIDE caut\n"); }
            g_last_sig = 0;
            g_dbg[3] = 0;
            return;
        }
    }
    {
        /* 第41轮诊断：LkmLayerinfoIF 逻辑层可见位图（只在变化时写 LKM N / LKM B） */
        u32 n = (u32)((fn_ret_int)(uptr)g_tbl[T_LKM_NUM])();
        if (n > 32u) n = 32u;
        u32 bm = 0;
        for (u32 i = 0; i < n; i++)
            if (((fn_ret_int1)(uptr)g_tbl[T_LKM_VIS])((int)i) & 1u) bm |= (1u << i);
        u32 sig = (n << 24) | bm;
        g_dbg2[15] = bm;
        if (sig != g_lkm_last) {
            g_lkm_last = sig;
            log_num_free("LKM N ", n);
            log_hex_n("LKM B ", bm);
        }
    }

    {
        u32 oe = *(volatile u32 *)((uptr)g_tbl[T_L_ORIENT_EVENT]);
        g_dbg2[0] = oe;
        if (oe != g_ore_t) {
            g_ore_t = oe; g_ore_cnt++;
            g_dbg2[1] = g_ore_cnt;
            log_num_free("ORE ", oe);
        }
    }
    if ((g_ticks & 31u) == 0u) {
        u32 fbw = (u32)((fn_ret_int)(uptr)g_tbl[T_GFX_FBW])();
        u32 fbh = (u32)((fn_ret_int)(uptr)g_tbl[T_GFX_FBH])();
        u32 prt = (u32)((fn_ret_int)(uptr)g_tbl[T_PANEL_ROT])();
        u32 vp  = (u32)((fn_ret_int)(uptr)g_tbl[T_VIEW_PAT])();
        volatile u32 *loe = (volatile u32 *)((uptr)g_tbl[T_L_LOE]);
        u32 lh = 0;
        for (int k = 0; k < 6; k++) lh = lh * 131u + loe[k];
        u32 chg = (*(volatile u8 *)((uptr)g_tbl[T_L_CHG_ORI]));
        u32 inh = (*(volatile u8 *)((uptr)g_tbl[T_L_INH_ORI]));
        g_dbg2[2] = fbw; g_dbg2[3] = fbh; g_dbg2[4] = prt; g_dbg2[5] = vp;
        g_dbg2[6] = lh; g_dbg2[7] = loe[0]; g_dbg2[8] = loe[1]; g_dbg2[9] = loe[2];
        g_dbg2[10] = chg; g_dbg2[11] = inh;
        if (!g_v9_init || fbw != g_fbw || fbh != g_fbh || prt != g_prt || vp != g_vp ||
            lh != g_loe || chg != g_chg || inh != g_inh) {
            g_v9_init = 1; g_fbw = fbw; g_fbh = fbh; g_prt = prt; g_vp = vp;
            g_loe = lh; g_chg = chg; g_inh = inh;
            log_num_free("FBW ", fbw);
            log_num_free("FBH ", fbh);
            log_num_free("PRT ", prt);
            log_num_free("VP ", vp);
            log_num_free("LOE ", lh);
            log_num_free("CHG ", chg);
            log_num_free("INH ", inh);
        }
        u32 pvb = (u32)((fn_ret_int)(uptr)g_tbl[T_GET_PVB])();
        u32 pvm = (u32)((fn_ret_int)(uptr)g_tbl[T_GET_PVM])();
        g_dbg[24] = pvb; g_dbg[25] = pvm;
        if (!g_pv_init || pvb != g_pv_b || pvm != g_pv_m) {
            g_pv_init = 1; g_pv_b = pvb; g_pv_m = pvm;
            log_num_free("PVB ", pvb);
            log_num_free("PVM ", pvm);
        }
    }

    /* 横竖屏：libdig_level .bss 的 roll 角（double） */
    {
        u32 roll_addr = (u32)(uptr)g_tbl[T_DL_ROLL];
        u32 rlo = *(volatile u32 *)(roll_addr);
        u32 rhi = *(volatile u32 *)(roll_addr + 4u);
        u32 rot = 0;
        u32 mag = rhi & 0x7fffffffu;
        if (mag <= 0x40668000u) {
            if (rhi >= 0x80000000u) { if (mag >= 0x40468000u) rot = 2; }
            else if (rhi >= 0x40468000u) { rot = 1; }
        }
        g_dbg3[0] = rhi; g_dbg3[1] = rlo; g_dbg3[2] = rot;
        if (rot != g_rot) { g_rot = rot; log_num_free("ROT ", rot); }
    }

    {
        void *cur = ((fn_sysinst)(uptr)g_tbl[T_SYSINST])();
        g_dbg[16] = (u32)(uptr)cur;
        if (cur != g_sys) {
            if (g_dbg[17] == 0) {
                log_hex_n("SYSDIFF ", (u32)(uptr)cur);
                log_hex_n("SYSSAV ", (u32)(uptr)g_sys);
            }
            g_dbg[17]++;
        }
    }
    /* 主机命令邮箱（g_scr+0x800，调试用；模块态无常驻主机，仅保留语义） */
    {
        volatile u32 *cmdp = (volatile u32 *)(g_scr + 0x800u);
        u32 cmd = *cmdp;
        if (cmd) {
            *cmdp = 0;
            g_dbg[18] = cmd;
            log_tag_n("CMD ", cmd);
            if (g_cv_ok) {
                switch (cmd) {
                case 5: overlay_hide(); g_shown = 0; break;
                case 6: overlay_show(); g_shown = 1; break;
                case 9: g_force = !g_force; log_tag_n("FORCE ", g_force); break;
                default: break;
                }
            }
        }
    }

    if (!pb && !FORCE_SHOW && !g_force) {
        if (g_shown) { overlay_hide(); g_shown = 0; log_raw("HIDE\n"); }
        g_vis = 0;
        g_last_sig = 0;
        g_dbg[3] = 0;
        return;
    }

    volatile u32 *sc = scr32();
    u32 sig = sc[6];  /* g_scr+0x18 sigcnt */
    {
        /* 第34/35轮：已知屏幕当前格式（Fsys_Open 路径分类）→ 用模块自带记录表 g_media 按「格式+文件名 stem」
           直接取该照片的焦点记录画框；没有记录就隐藏等读盘（不拿别的格式/别的照片的遗留框顶替）。
           不再依赖 8 槽环（环会被后续解析挤掉导致旧缓存照片切回来时框消失）。 */
        u32 ck = g_cur_kind;
        if (ck != 0u && !FORCE_SHOW && !g_force) {
            if (ck == 3u) {
                g_dbg2[12] = 0;
                if (g_shown) { overlay_hide(); g_shown = 0; log_raw("HIDE other\n"); g_dbg[3] = 0; }
                g_last_sig = 0;
                return;
            }
            u32 h = g_name[ck];
            volatile u32 *me = fx_media_rec(h, ck);   /* 第52轮：按 (hash,kind) 分桶，R+J 时另一格式的 probe 不再顶掉本格式记录 */
            if (me[0] == h && me[1] == ck) {
                g_rd_try[ck] = 0;   /* 第51轮：记录命中 → 清掉「已尝试补读」标记（以后若被撞掉可再补读一次） */
                g_rd_try_gen[ck] = 0;
                g_dbg2[12] = me[9];
                if (me[9] != 1u) {
                    if (g_shown) { overlay_hide(); g_shown = 0; log_raw("NOF k\n"); g_dbg[3] = 0; }
                    g_last_sig = 0;
                    return;
                }
                u32 tok = (h ^ (ck << 28)) | 1u;
                g_dbg[4] = tok;
                if (tok != g_tr_vsig) { g_tr_vsig = tok; log_hex_n("VSIG ", tok); }
                if (tok == g_last_sig && g_shown && g_rot == g_rot_drawn) return;
                if (!draw_focus(tok, me[2], me[3], me[4], me[5], me[6], me[7], me[8])) {
                    g_last_sig = tok;
                    if (g_shown) { overlay_hide(); g_shown = 0; }
                    return;
                }
                g_last_sig = tok;
                return;
            }
            g_dbg2[12] = 0;
            /* 第51轮：查无记录（重启后相机对缓存命中的照片只 Fsys_Open 不 Fsys_Read）→ 模块按保存的路径
               自读文件头一次（fx_self_read → Fsys_Open/Read/Close → hook0 probe 写 g_media）；
               下一 tick 若记录已在就正常画框，读不到就继续按旧逻辑 HIDE k（不显示遗留框）。
               第52轮：同一 hash 的上次补读若已被清掉 g_rd_try，或相机之后又对这张照片发过 Fsys_Open
               （g_open_gen 变了，例如切走再切回来）→ 允许再试一次；否则同一照片只试一次不空转。 */
            if ((ck == 1u || ck == 2u) && g_path_ok[ck] &&
                (g_rd_try[ck] != h || g_rd_try_gen[ck] != g_open_gen)) {
                g_rd_try[ck] = h;
                g_dbg2[13] = g_dbg2[13] + 1u;
                if (g_shown) { overlay_hide(); g_shown = 0; log_raw("HIDE k\n"); }
                log_tag_n("SRD0 ", ck);
                if (fx_self_read(ck, h) == 0) {
                    g_rd_try_gen[ck] = g_open_gen;   /* 含自调 Fsys_Open 引起的那次 gen++ 之后的值 */
                } else {
                    g_rd_try[ck] = 0;                /* 第53轮：probe 被占跳过 → 清标记让下一 tick 自动重试 */
                    g_rd_try_gen[ck] = 0;
                }
                g_last_sig = 0; g_dbg[3] = 0;
                return;
            }
            if (g_shown) { overlay_hide(); g_shown = 0; log_raw("HIDE k\n"); }
            g_last_sig = 0; g_dbg[3] = 0;
            return;
        }
    }
    g_dbg[4] = sig;
    if (sig != g_tr_vsig) { g_tr_vsig = sig; log_tag_n("VSIG ", sig); }
    if (!sig) return;
    u32 idx = (sig - 1u) & 7u;
    volatile u32 *sl = (volatile u32 *)(g_scr + HIST_OFF + idx * 64u);
    if (sl[15] != sig) {
        if (g_tr_vsl != sig) { g_tr_vsl = sig; log_tag_n("VSLM ", sig); }
        return;
    }
    u32 ok = sl[1], stage = sl[2];
    if (ok == 0u) return;   /* 防御：已提交的槽 ok 不会是 0（probe 先写槽最后才提交 SIGCNT） */
    if (ok != 1u || stage != 6u) {
        /* 最新一次照片读取解析完但没有焦点（ok==2）：直接隐藏，不留任何旧框。
           （无 MakerNote 的缩放预览等辅助缓冲在 probe 里就被挡掉了，不会占信号号，也不会走到这里） */
        if (g_last_sig != sig) {
            g_last_sig = sig;
            if (g_shown) { overlay_hide(); g_shown = 0; }
            log_tag_n("NOFOCUS sig ", sig);
        }
        g_dbg[3] = 0;
        return;
    }
    if (sig == g_last_sig && g_shown && g_rot == g_rot_drawn) return;

    if (!draw_focus(sig, sl[3], sl[4], sl[5], sl[6], sl[7], sl[8], sl[9])) {
        g_last_sig = sig;
        if (g_shown) { overlay_hide(); g_shown = 0; }
        return;
    }
    g_last_sig = sig;
}

/* ---------- 引导入口（hook1 的汇编入口 fx_hook1_entry 调过来） ---------- */
__attribute__((visibility("hidden")))
void fx_attach(void)
{
    /* 第54轮：改成原子抢占（之前先查后写）——dh511 日志里同一次「关了再开」出现过两条 ATT 交错
       （sys 0xcfde0 与 0xf6c30），两个线程同时 attach 会在同名层/同一 ticker 上撞崩。 */
    if (__atomic_exchange_n(&g_attached, 1u, __ATOMIC_ACQ_REL) != 0u) return;
    log_probe_flag();          /* /setting/zvc/fx_dbg 存在才开日志；默认静默（零 fsync 拖累） */
    void *sys = ((fn_sysinst)(uptr)g_tbl[T_SYSINST])();
    g_sys = sys;
    log_hex_n("ATT sys ", (u32)(uptr)sys);
    if (!sys || (uptr)sys < 0x10000u) { g_err = 1; log_raw("ERR sys\n"); g_attached = 0; return; }

    pb_memset(g_ticker, 0, 0x200);
    log_raw("m\n");
    ((fn_ctor)(uptr)g_tbl[T_WIDGET_CTOR])(g_ticker);
    log_raw("c\n");
    uptr *orig = *(uptr **)g_ticker;
    uptr expect = (uptr)(uptr)g_tbl[T_ONANIMATE];
    log_hex_n("orig32 ", orig ? (u32)orig[32] : 0u);
    log_hex_n("expect ", (u32)expect);
    if (!orig || orig[32] != expect) {
        g_err = 2;
        log_raw("ERR vt\n");
        g_attached = 0;
        return;
    }
    for (int i = 0; i < 42; i++) g_vt[i] = (u32)orig[i - 2];
    g_vt[34] = (u32)(uptr)&fx_tick;
    g_orig_vt = orig;
    *(uptr **)g_ticker = &g_vt[2];
    log_raw("v\n");

    g_tl_id = ((fn_gen_id)(uptr)g_tbl[T_GENID])(mk_name("FX_PB_FOCUS_T15", fx_uniq_id()));
    log_raw("i\n");
    void *tl = ((fn_create_layer)(uptr)g_tbl[T_CREATE_LAYER])(sys, (const u32 *)&g_tl_id);
    log_hex_n("tl ", (u32)(uptr)tl);
    if (!tl) { g_err = 3; log_raw("ERR tlayer\n"); g_attached = 0; return; }
    g_tlayer = (u32)(uptr)tl;
    ((fn_bool)(uptr)g_tbl[T_LAYER_CLEAR])(tl, 0);
    log_raw("lc\n");
    ((fn_set_layer)(uptr)g_tbl[T_SET_LAYER])(g_ticker, (const u32 *)&g_tl_id);
    log_raw("sl\n");
    ((fn_bool)(uptr)g_tbl[T_LAYER_ACTIVE])(tl, 1);
    log_raw("la\n");
    g_running = 1;
    ((fn_bool)(uptr)g_tbl[T_SET_ANIMATE])(g_ticker, 1);
    log_raw("ATTACH ok\n");
}

/* ---------- 模块生命周期（build 脚本用 --on/--off 指向这两个符号，加 used 防 --gc-sections 删掉） ----------
   第54轮：mlv2 core 的「菜单里关了再开」= toggle off 调 fx_mod_off → hooks_revert；再开 load_code
   把 bss 全清零（g_attached/g_vt/g_ticker/g_shown… 归 0）后写回 hooks 再调 fx_mod_on。
   所以 off() 必须先把挂在 wdgsys 上的东西全部摘干净（否则 bss 清零后 animate 还按 vtable 调到清零的
   g_vt → 空指针跳转整机重启），on()/attach 必须用不依赖 bss 的新层名（见 fx_uniq_id）。 */
__attribute__((used, visibility("hidden")))
u32 fx_mod_on(u32 arg)
{
    (void)arg;
    log_probe_flag();   /* 先检查日志开关：重载后 g_log_on=0，以前 "MOD ON" 行永远写不出来 */
    log_raw("MOD ON\n");
    /* 照其他模块的触发模式：core 在 UI 线程里调 on()，on 里直接做完挂载（不等触摸、不等 probe） */
    fx_attach();
    return 3;   /* core 验收：返回值低两位至少一位为 1 */
}
__attribute__((used, visibility("hidden")))
u32 fx_mod_off(u32 arg)
{
    (void)arg;
    log_probe_flag();
    g_stop = 1;
    if (g_attached) {
        if (g_cv_ok && g_shown) { overlay_hide(); g_shown = 0; }
        if (g_layer)  ((fn_bool)(uptr)g_tbl[T_LAYER_ACTIVE])((void *)(uptr)g_layer, 0);
        if (g_tlayer) ((fn_bool)(uptr)g_tbl[T_LAYER_ACTIVE])((void *)(uptr)g_tlayer, 0);
        /* 把 ticker 从 wdgsys 的 animate 列表摘掉（core 重载会把 bss/g_ticker/g_vt 清零），
           并把 vptr 还原成原厂类表双保险 */
        ((fn_bool)(uptr)g_tbl[T_SET_ANIMATE])(g_ticker, 0);
        if (g_orig_vt) *(uptr **)g_ticker = g_orig_vt;
        g_running = 0;
    }
    log_raw("MOD OFF\n");
    return 0;
}