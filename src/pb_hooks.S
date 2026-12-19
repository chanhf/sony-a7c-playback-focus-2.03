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
    movs    r0, #T_FSREAD12
    bl      fx_ptr
    mov     r12, r0
    ldr     r1, =0x40edc
    bx      r12
    .size fx_tramp, .-fx_tramp

    .thumb_func
    .type fx_post, %function
fx_post:
    /* 进这里时 sp=sp_T（TRAMP 帧已被原厂 epilogue 弹掉），r0=Fsys_Read 返回值 */
    push    {r4, r5, r6, r7, lr}
    mov     r4, r0
    ldr     r0, [sp, #0x38]      /* ENTRY 帧 r1 = buf */
    ldr     r1, [sp, #0x3c]      /* ENTRY 帧 r2 = len */
    bl      probe_after_read
    mov     r0, r4
    pop     {r4, r5, r6, r7, lr}
    add     sp, sp, #0x24        /* -> ENTRY 帧底 */
    ldr     r1, [sp, #4]
    ldr     r2, [sp, #8]
    ldr     r3, [sp, #0xc]
    ldr     r4, [sp, #0x10]
    ldr     r5, [sp, #0x14]
    ldr     r6, [sp, #0x18]
    ldr     r7, [sp, #0x1c]
    ldr     lr, [sp, #0x20]
    add     sp, sp, #0x24
    bx      lr
    .size fx_post, .-fx_post

/* ================= hook1：libObj postMousePress 尾部 bl ================= */
    .global fx_hook1_entry
    .thumb_func
    .type fx_hook1_entry, %function
fx_hook1_entry:
    push    {r0, r1, r2, r3, r4, lr}
    bl      fx_attach
    add     sp, sp, #24
    movs    r0, #T_HOOK1_ORIG
    bl      fx_ptr
    mov     r12, r0
    adr.w   r0, fx_hook1_ret
    adds    r0, r0, #1
    mov     lr, r0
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