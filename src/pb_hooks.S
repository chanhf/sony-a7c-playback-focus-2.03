/* pb_hooks.S — 回放焦点显示模块的三个钩子入口（Thumb-2，位置无关）
 *
 * 第50轮（修 LookPicker 冲突 D0000004）：LookPicker v2.3.1 的指纹校验函数只比对
 * libInfraFsys 8 个函数「入口前 8 字节」（见台账第50轮），我们在 Fsys_Read / Fsys_Open
 * 入口处打 12B 跳板破坏签名 → 它返回 -4。改法：入口前 8 字节（push + mov + ldr）原厂不动，
 * 跳板挪到 +8：
 *
 * hook0  libInfraFsys.so +0x19090  Fsys_Read 入口 +8（patch 8 B = ldr.w pc,[pc]+addr）
 *   0x19088: 2de9f04f  push.w {r4-r11,lr}    ← 原厂原生执行（O 帧：r4@0..lr@0x20）
 *   0x1908c: 0e46      mov r6,r1             ← 原生执行（r6=buf）
 *   0x1908e: 7f49      ldr r1,[pc,#0x1fc]    ← 原生执行（r1=0x40edc 字面量）
 *   ---- 跳板覆盖 0x19090..0x19097（原厂 4 条，由 tramp 复刻）----
 *   0x19090: 85b0      sub sp,#0x14
 *   0x19092: 0546      mov r5,r0
 *   0x19094: 0220      movs r0,#2
 *   0x19096: 9246      mov sl,r2
 *   ---- 续点 0x19098: 7944 add r1,pc（跳回前须恢复 r1=0x40edc）----
 *
 *   影子帧 F（在 S 下方再压 40 B：4B 垫 + 9 字载荷）：
 *     [P+0]=buf [P+4]=len [P+8]=fd … [P+0x20]=fx_post|1   (P=S-40，P-0x14 仍 8 对齐)
 *   原厂把 r7 当帧指针（0x1909c: add r7,sp,#8），收尾 `add r7,#0xc; mov sp,r7;
 *   pop.w {r4-r11,pc}` 弹出的就是 F：r4..r11=载荷、pc=fx_post|1，sp 回到 S-4。
 *   fx_post（sp=S-4，r0=返回值，r4=buf r5=len r6=fd）调 probe_after_read(buf,len,fd)，
 *   然后撤 4B 垫回到 sp=S，用原厂 O 帧把调用者 r4-r11/lr 原样恢复返回。
 *
 * hook1  libObj.so +0x6184B4  postMousePress 尾部 bl #0x6183a4（patch 8 B，
 *        顺带盖掉下一条 add.w r7,r7,#0x14）—— 第50轮不变
 *
 * hook2  libInfraFsys.so +0x1e584  Fsys_Open 入口 +8（patch 8 B）
 *   0x1e57c: 2de9f043  push.w {r4-r8,sb,lr}  ← 原生执行（O 帧：r4@0..lr@0x18）
 *   0x1e580: 0d46      mov r5,r1             ← 原生执行
 *   0x1e582: 3949      ldr r1,[pc,#0xe4]     ← 原生执行（r1=0x3d3c4 字面量）
 *   ---- 跳板覆盖 0x1e584..0x1e58b（原厂 4 条）----
 *   0x1e584: 85b0      sub sp,#0x14
 *   0x1e586: 0446      mov r4,r0
 *   0x1e588: 0120      movs r0,#1
 *   0x1e58a: 9046      mov r8,r2
 *   ---- 续点 0x1e58c: 7944 add r1,pc（跳回前须恢复 r1=0x3d3c4）----
 *   进 hook2 时 r0 还是原厂 path 指针：push {r0,r1,r2,r3,r12}（20B，S-20≡0 mod8）
 *   → fx_open_hit(path) → pop 恢复 → 复刻 4 条 → fx_ptr 取续点 → 恢复 r1/r0 → bx。
 */
    .syntax unified
    .thumb
    #include "pb_tbl.h"
    .text

/* ================= hook0：Fsys_Read（入口 +8，8B 跳板） ================= */
    .global fx_hook0_entry
    .thumb_func
    .type fx_hook0_entry, %function
fx_hook0_entry:
    /* 进这里：sp=S（O 帧 [S..S+0x23]），r6=buf, r2=len, r0=fd, r1=0x40edc */
    mov     r4, r6               /* 载荷字0 = buf */
    mov     r5, r2               /* 载荷字1 = len */
    mov     r6, r0               /* 载荷字2 = fd  */
    adr.w   lr, fx_post
    adds    lr, lr, #1
    sub     sp, #4               /* 4B 垫：P=S-40（P-0x14 对齐 8） */
    push.w  {r4, r5, r6, r7, r8, sb, sl, fp, lr}   /* 影子帧 F @P，pc 槽=fx_post|1 */
    sub     sp, #0x14            /* 复刻 0x19090 */
    mov     r6, r4               /* 回填 r6=buf（原厂 0x1908c 的结果；r4=buf 是 C 保留寄存器） */
    mov     r5, r0               /* 复刻 0x19092: r5=fd */
    mov     sl, r2               /* 复刻 0x19096: sl=len */
    movs    r0, #T_FSREAD12
    bl      fx_ptr
    mov     r12, r0
    movw    r1, #0x0edc          /* 复刻 0x1908e 字面量（0x19098 add r1,pc 用） */
    movt    r1, #0x0004
    movs    r0, #2               /* 复刻 0x19094 */
    bx      r12
    .size fx_hook0_entry, .-fx_hook0_entry

fx_post:
    /* 进这里：sp=S-4（4B 垫顶），r0=FSYS_Read 返回值，r4=buf r5=len r6=fd */
    mov     r7, r0
    mov     r0, r4
    mov     r1, r5
    mov     r2, r6
    push    {r7, lr}             /* 8B：S-4→S-12 仍 8 字节对齐 */
    bl      probe_after_read
    pop     {r7, lr}
    mov     r0, r7               /* 返回值原样带回 */
    add     sp, sp, #4           /* 撤垫：sp=S，O 帧在 [sp..sp+0x23] */
    pop.w   {r4, r5, r6, r7, r8, r9, r10, r11, pc}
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

/* ================= hook2：libInfraFsys +0x1e584 Fsys_Open 入口 +8（8B 跳板） ================= */
    .global fx_hook2_entry
    .thumb_func
    .type fx_hook2_entry, %function
fx_hook2_entry:
    /* 进这里：sp=S（O 帧 28B），r0=path，r1=0x3d3c4，r2=mode，r5=arg1 */
    push.w  {r0, r1, r2, r3, r12}   /* 20B：S-20 ≡ 0 mod 8 */
    ldr     r0, [sp]                /* 原 r0 = path */
    bl      fx_open_hit
    pop.w   {r0, r1, r2, r3, r12}
    sub     sp, #0x14               /* 复刻 0x1e584 */
    mov     r4, r0                  /* 复刻 0x1e586 */
    mov     r8, r2                  /* 复刻 0x1e58a */
    movs    r0, #T_FSOPEN12
    bl      fx_ptr
    mov     r12, r0
    movw    r1, #0xd3c4             /* 复刻 0x1e582 字面量（0x1e58c add r1,pc 用） */
    movt    r1, #0x0003
    movs    r0, #1                  /* 复刻 0x1e588 */
    bx      r12
    .size fx_hook2_entry, .-fx_hook2_entry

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