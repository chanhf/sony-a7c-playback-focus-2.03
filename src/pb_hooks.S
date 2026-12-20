/* pb_hooks.S — 回放焦点显示模块的两个钩子入口（Thumb-2，位置无关）
 *
 * hook0  libInfraFsys.so +0x19088  Fsys_Read 入口（patch 12 B）
 *   12 字节原厂序言（probe36 定稿）：
 *     push.w {r4-r11,lr} / mov r6,r1 / ldr r1,[pc,#0x1fc](=0x40edc) /
 *     sub sp,#0x14 / mov r5,r0
 *   入口（fx_hook0_entry）复刻 probe36 的 ENTRY/TRAMP/POST 三明治：
 *     ENTRY  push {r0-r7,lr}，lr=fx_post|1，跳 fx_tramp
 *     TRAMP  自己那条 push.w 即原厂第 1 条指令；再放 mov r6,r1 / mov r5,r0 /
 *            sub sp,#0x14，然后经指针表跳原厂 Fsys_Read+12
 *     返回    原厂 epilogue pop 回 lr=fx_post|1 → fx_post（sp=TRAMP 帧底）：
 *            调用 C 版 probe_after_read(r1=buf, r2=len)，再按原厂约定恢复
 *            r1-r7/lr 与 sp 返回调用者（r0 返回值原样保留）。
 *
 * hook1  libObj.so +0x6184B4  postMousePress 尾部 bl #0x6183a4（patch 8 B，
 *        顺带盖掉下一条 add.w r7,r7,#0x14）
 *     fx_hook1_entry: 调 C 版 fx_attach（= RAM 版 stub 同款），然后
 *       lr = fx_hook1_ret|1，跳原厂 bl 目标 libObj+0x6183a4；
 *     fx_hook1_ret: 补回被盖掉的 add.w r7,r7,#0x14，跳原厂 libObj+0x6184BC
 *       （mov sp,r7; pop.w {...,pc} 收尾）。
 */
    .syntax unified
    .thumb
    #include "pb_tbl.h"
    .text

/* ================= hook0：Fsys_Read ================= */
    .global fx_hook0_entry
    .thumb_func
    .type fx_hook0_entry, %function
fx_hook0_entry:
    push    {r0, r1, r2, r3, r4, r5, r6, r7, lr}
    adr.w   lr, fx_post
    adds    lr, lr, #1
    adr.w   r12, fx_tramp
    adds    r12, r12, #1
    bx      r12
    .size fx_hook0_entry, .-fx_hook0_entry

    .thumb_func
    .type fx_tramp, %function
fx_tramp:
    /* 这一条 push 既是 TRAMP 自己的保存，也是原厂序言第 1 条 push.w {r4-r11,lr} */
    push.w  {r4, r5, r6, r7, r8, sb, sl, fp, lr}
    mov     r6, r1
    mov     r5, r0
    sub     sp, #0x14
    mov     r4, r2               /* 原厂 +12 起还要用 r2(len)：r4 已被上面 push 保存，借来护住 */
    movs    r0, #T_FSREAD12
    bl      fx_ptr               /* 可能踩 r0-r3/r12；r0=原厂 Fsys_Read+12 地址 */
    mov     r12, r0
    mov     r2, r4
    movw    r1, #0x0edc          /* 原厂 0x1908e 的 ldr r1,[pc,#0x1fc] 取到的字面量 */
    movt    r1, #0x0004
    bx      r12
    .size fx_tramp, .-fx_tramp

fx_post:
    /* 进这里时 sp=sp_E（ENTRY 帧底：r0@0 r1@4 r2@8 r3@12 r4@16 r5@20 r6@24 r7@28 lr@32），
     * r0=Fsys_Read 返回值。再 push 20 B -> sp_2=sp_E-0x14：
     *   ENTRY 帧 r1(buf) = [sp,#0x18]，r2(len) = [sp,#0x1c]                        */
    push    {r4, r5, r6, r7, lr}
    mov     r4, r0
    ldr     r0, [sp, #0x18]      /* ENTRY 帧 r1 = buf */
    ldr     r1, [sp, #0x1c]      /* ENTRY 帧 r2 = len */
    ldr     r2, [sp, #0x14]      /* ENTRY 帧 r0 = fd（第30轮诊断日志用） */
    bl      probe_after_read
    mov     r0, r4               /* r0 = Fsys_Read 返回值原样带回 */
    pop     {r4, r5, r6, r7, lr} /* sp 回到 sp_E */
    ldr     r1, [sp, #4]
    ldr     r2, [sp, #8]
    ldr     r3, [sp, #0xc]
    ldr     r4, [sp, #0x10]
    ldr     r5, [sp, #0x14]
    ldr     r6, [sp, #0x18]
    ldr     r7, [sp, #0x1c]
    ldr     lr, [sp, #0x20]
    add     sp, sp, #0x24        /* sp_E -> 调用者 sp */
    bx      lr
    .size fx_post, .-fx_post

/* ================= hook1：libObj postMousePress 尾部 bl ================= */
    .global fx_hook1_entry
    .thumb_func
    .type fx_hook1_entry, %function
fx_hook1_entry:
    /* 进这里时原厂刚做过 mov r0,r6，r0-r3 都是 0x6183a4 要用的实参，必须原样交给它；
     * 中间要 bl 两个 C 函数（fx_attach / fx_ptr），故先整组保存、事后整组恢复。 */
    push    {r0, r1, r2, r3, r4, lr}
    bl      fx_attach
    movs    r0, #T_HOOK1_ORIG
    bl      fx_ptr               /* r0 = 原厂 bl 目标 libObj+0x6183a4|1 */
    mov     r12, r0
    pop     {r0, r1, r2, r3, r4, lr}
    adr.w   lr, fx_hook1_ret
    adds    lr, lr, #1
    bx      r12
    .size fx_hook1_entry, .-fx_hook1_entry

    .thumb_func
    .type fx_hook1_ret, %function
fx_hook1_ret:
    add.w   r7, r7, #0x14        /* 补回被 8B patch 盖掉的原厂指令 @0x6184B8 */
    movs    r0, #T_HOOK1_EPI
    bl      fx_ptr
    bx      r0
    .size fx_hook1_ret, .-fx_hook1_ret

/* ================= hook2：libInfraFsys +0x1e57c Fsys_Open 入口（12B 补丁） =================
 * 第33轮诊断：切格式时 Fsys_Open 是否被调（上游 ZVE10-Plugin 就是靠 fopen 路径后缀判 RAW→清框）。
 * 原厂 12 字节（0x1e57c）：2de9f043 push.w {r4,r5,r6,r7,r8,sb,lr} / 0d46 mov r5,r1 /
 *     3949 ldr r1,[pc,#0xe4](=0x3d3c4) / 85b0 sub sp,#0x14 / 0446 mov r4,r0
 * 续点 0x1e588（movs r0,#1），g_tbl[T_FSOPEN12] = PB_FSYS+0x1e588+1。
 * 入口先 push 24B 调 fx_open_hit(path)（只记次数+路径），再跳 fx_tramp2 复刻序言进原厂 +12。 */
    .global fx_hook2_entry
    .thumb_func
    .type fx_hook2_entry, %function
fx_hook2_entry:
    push    {r0, r1, r2, r3, r4, lr}
    ldr     r0, [sp]              /* 原 r0 = path */
    bl      fx_open_hit
    pop     {r0, r1, r2, r3, r4, lr}
    adr.w   r12, fx_tramp2
    adds    r12, r12, #1
    bx      r12
    .size fx_hook2_entry, .-fx_hook2_entry

    .thumb_func
    .type fx_tramp2, %function
fx_tramp2:
    push.w  {r4, r5, r6, r7, r8, sb, lr}   /* 原厂 0x1e57c */
    mov     r5, r1                          /* 原厂 0x1e580 */
    mov     r4, r0                          /* 原厂 0x1e586 */
    mov     r8, r2                          /* 原厂 0x1e58a（提前；fx_ptr 会踩 r2） */
    sub     sp, #0x14                       /* 原厂 0x1e584 */
    movs    r0, #T_FSOPEN12
    bl      fx_ptr
    mov     r12, r0
    movw    r1, #0xd3c4                     /* 原厂 0x1e582 的 ldr r1,[pc,#0xe4] 字面量 */
    movt    r1, #0x0003
    bx      r12
    .size fx_tramp2, .-fx_tramp2

/* ================= 内联 syscall 助手（C 侧 Thumb 模式禁写 r7，放汇编里做） ================= */
    .global fx_sys3
    .thumb_func
    .type fx_sys3, %function
fx_sys3:
    /* long fx_sys3(u32 nr, u32 a1, u32 a2, u32 a3)  (AAPCS: r0..r3) */
    push    {r4, lr}
    mov     r4, r7
    mov     r7, r0
    mov     r0, r1
    mov     r1, r2
    mov     r2, r3
    svc     #0
    mov     r7, r4
    pop     {r4, pc}
    .size fx_sys3, .-fx_sys3
