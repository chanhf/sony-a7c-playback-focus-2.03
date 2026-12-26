#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""emu_smoke_test.py — 在 Unicorn 里用桩函数跑通「回放焦点显示」模块全路径（离机回归）

覆盖：
  hook1 入口（fx_hook1_entry → fx_attach → 原厂 bl 目标桩 → fx_hook1_ret → EPI 桩）
  fx_tick #1（canvas_create：cv0..cv ok）
  fx_tick #2（PB/ROT → map_focus → overlay_show → canvas_clear → draw_box → canvas_commit → SHOW 日志）
  hook0 入口（第50轮：fx_hook0_entry【Fsys_Read+8】→ 影子帧 → 续点 0x19098 桩 → 收尾 pop 到 fx_post → probe_after_read → 用原厂 O 帧恢复返回）
  fx_tick #3（新 sig 再次 SHOW）

任何未预期内存访问 / 未定义指令 / 寄存器-栈不还原都会以断言失败暴露。
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

from unicorn import (Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE, UC_HOOK_INTR,
                     UC_PROT_ALL, UcError)
from unicorn.arm_const import *

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT / "build" / "pb_focus_mod.bin"
ELF = ROOT / "build" / "pb_focus_mod.elf"

def _load_syms():
    from elftools.elf.elffile import ELFFile
    out = {}
    with open(ELF, "rb") as f:
        e = ELFFile(f)
        for sec in e.iter_sections():
            if sec.name == ".symtab":
                for sym in sec.iter_symbols():
                    if sym.name and sym["st_value"]:
                        out[sym.name] = sym["st_value"]
    return out
SYMS = _load_syms()
S = lambda n: SYMS[n] & ~1
A = lambda n: CODE + SYMS[n]   # 数据符号用原值（S 会把奇数地址 bit0 清掉）
SAMPLE = Path(r"D:\chf")

CODE = 0x00100000
STUB = 0x00201000          # 桩区（0x200000..0x204000 映射，给 vtable 回读留足低地址）
EXIT = 0x00200F00          # 哨兵（even；写 PC 时 |1）
DAT = 0x00300000
HEAP = 0x00400000
FB = 0x00500000
BUF = 0x00600000
STK = 0x00700000

# 表下标/项数从 pb_tbl.h 现读（改表后不用再手改这里）
import re as _re
T: dict[str, int] = {}
for _m in _re.finditer(r"#define\s+T_(\w+)\s+(\d+)", (ROOT / "src" / "pb_tbl.h").read_text(encoding="utf-8")):
    if _m.group(1) != "N":
        T[_m.group(1)] = int(_m.group(2))
N = len(T)
DATA_IDX = {T["L_ORIENT_EVENT"]: DAT + 0x00, T["L_LOE"]: DAT + 0x100, T["L_CHG_ORI"]: DAT + 0x200,
            T["L_INH_ORI"]: DAT + 0x240, T["DL_ROLL"]: DAT + 0x300}

# ELF 符号（来自 pb_focus_mod.elf .symtab）
SYM = dict(g_tbl=0x22d4, g_scr=0x2380, g_running=0x3380, g_ticker=0x3388, g_tid=0x3588,
           g_ticks=0x3590, g_dbg=0x3594, g_cv_ok=0x3618, g_shown=0x361c, g_cw=0x37b8,
           g_layer=0x3bb8, g_cv_done=0x3620, g_vt=0x3708, g_attached=0x3704, g_rot=0x36ec,
           g_bits=0x3bcc, g_pitch=0x3700, g_rowpx=0x3700 + 0x00)
# 注意：g_rowpx 与 g_pitch 各自符号值
SYM["g_rowpx"] = 0x3700 - 0x10 + 0x10  # placeholder, fixed below by reading symtab if needed

def sym(name: str, addr: int | None = None):
    return CODE + addr


class Emu:
    def __init__(self, payload: bytes):
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        # 第53轮：payload+bss 涨到 ~45KB（g_media 128 桶 +6KB），CODE 映射从 0xA000 放到 0x100000
        for a, sz in [(CODE, 0x100000), (0x200000, 0x4000), (DAT, 0x1000), (HEAP, 0x20000),
                      (FB, 0x100000), (BUF, 0x10000), (STK, 0x20000)]:
            self.uc.mem_map(a, sz, UC_PROT_ALL)
        self.uc.mem_write(CODE, payload)
        self.logs: list[str] = []
        self.hits: list[str] = []
        self.stubcalls: list[int] = []
        self.genid = 0x1000
        self.ids = []
        self.names: list[str] = []      # 第54轮：GENID 收到的层/画布名
        self.anim_calls: list = []      # 第54轮：SET_ANIMATE 调用记录（widget, flag）
        self.tv_us = 997                 # 第54轮：gettimeofday 桩的递增微秒基准
        self.stub_map = {}
        # 第51轮：T_FSYS_OPEN/READ/CLOSE 桩状态（模块自读文件头）
        self.sr_sample = b""
        self.sr_calls: list = []
        self.sr_open_rc = 0
        # 第53轮：模拟「另一线程正在 probe 里 → 本次 Fsys_Read 的 hook0 probe 抢锁失败被跳过」：
        #   0=正常；>0=接下来 N 次 read 被跳过；-1=每次 read 都被跳过（只涨 g_probe_skip，不写记录）
        self.sr_skip_mode = 0
        for i in range(N):
            if i in DATA_IDX:
                continue
            a = STUB + i * 8
            self.stub_map[a] = i
            self.uc.mem_write(a, b"\x70\x47")  # bx lr
        # ONANIMATE 槽位写真实函数指针值（供 widget ctor 桩算 vtable 基址对齐）
        _a = STUB + T["ONANIMATE"] * 8
        _v = _a + 1   # 与原厂一致：vtable 指针为奇数（Thumb 位），orig[32] 是奇地址非对齐 LDR
        self.uc.mem_write(_a, struct.pack("<I", (_v << 8) & 0xffffffff))
        # g_tbl 重定位
        # 第44轮：假 ViewManager 图层栈（DAT+0x380 起）——cnt=1；layer_mgr→nl=1；layers[0]→node(cur=0)；
        # entries[0].viewObj.vptr == T_VSPB( DAT+0x560 ) → 顶层视图就是 ViewSinglePb → 门控放行。
        #   T_VM  → DAT+0x580（该地址存 vm 指针）
        #   T_VSPB→ DAT+0x560（假 vtable 地址）
        VMREL = {T["VM"]: DAT + 0x580, T["VSPB"]: DAT + 0x560}
        for _off, _val in ((0x380, 1), (0x380 + 0x14, DAT + 0x3C0), (0x380 + 0x20, DAT + 0x400),
                           (0x380 + 0x68, DAT + 0x500), (0x3C0, 1), (0x500, DAT + 0x520),
                           (0x520, 0), (0x400 + 4, DAT + 0x540), (0x540, DAT + 0x560), (0x580, DAT + 0x380)):
            self.uc.mem_write(DAT + _off, struct.pack("<I", _val))
        tbl = b"".join(struct.pack("<I", DATA_IDX[i] if i in DATA_IDX else (VMREL[i] if i in VMREL else STUB + i * 8 + 1)) for i in range(N))
        self.uc.mem_write(CODE + S("g_tbl"), tbl)
        # 数据
        self.uc.mem_write(DAT + 0x00, struct.pack("<I", 1))
        self.uc.mem_write(DAT + 0x300, struct.pack("<d", 60.0))  # roll=60° → ROT 1
        self.uc.hook_add(UC_HOOK_CODE, self.on_code)
        self.uc.hook_add(UC_HOOK_INTR, self.on_intr)
        self.stop_reason = None

    # ---------- 桩调度 ----------
    def on_code(self, uc, address, size, _):
        if address == EXIT:
            self.stop_reason = "exit"
            uc.emu_stop()
            return
        idx = self.stub_map.get(address)
        if idx is None:
            return
        self.stubcalls.append(idx)
        lr = uc.reg_read(UC_ARM_REG_LR)
        ret = lr & ~1
        r0 = uc.reg_read(UC_ARM_REG_R0); r1 = uc.reg_read(UC_ARM_REG_R1)
        r2 = uc.reg_read(UC_ARM_REG_R2); r7 = uc.reg_read(UC_ARM_REG_R7)
        sp = uc.reg_read(UC_ARM_REG_SP)
        n = (lambda v: uc.reg_write(UC_ARM_REG_R0, v & 0xffffffff))
        if idx == T["WIDGET_CTOR"]:
            onanim = STUB + T["ONANIMATE"] * 8 + 1
            uc.mem_write(r0, struct.pack("<I", onanim - 0x80))
        elif idx == T["SET_ANIMATE"]:
            self.anim_calls.append((r0, r1)); n(1)
        elif idx in (T["LAYER_ACTIVE"], T["LAYER_CLEAR"], T["SET_PASSIVE"],
                     T["RM_CREATEIMG"], T["SPRITE_INV"], T["MOVE_LAST"], T["WIDGET_MOVE_LAST"],
                     T["SPRITE_SETIMG"], T["SET_LAYER"], T["SET_POS"], T["SET_SIZE"] if False else T["W_SET_SIZE"],
                     T["CI_SET_SIZE"], T["CI_CTOR"], T["CIP_CTOR"], T["CIP_ARENA"],
                     T["GRM_UNLOCK"]):
            n(1)
        elif idx == T["GENID"]:
            # 第54轮：把 genID 收到的层名记下来（校验关→开重新 attach 后层名不重复，B26）
            try:
                nm = bytes(uc.mem_read(r0, 32)).split(b"\0")[0].decode("ascii", "replace")
            except UcError:
                nm = "<?>"
            self.names.append(nm)
            self.genid += 1; n(self.genid)
        elif idx == T["CREATE_LAYER"]:
            n(HEAP + 0x1000)
        elif idx == T["SYSINST"]:
            n(HEAP + 0x0)
        elif idx == T["IMG_GETDATA"]:
            n(HEAP + 0x3000)
        elif idx == T["IMG_GETRESID"]:
            n(0x01000cf0)
        elif idx == T["GET_ARENA"]:
            n(0x80)
        elif idx == T["GFX_GETINT"]:
            n(HEAP + 0x4000)
        elif idx == T["GRM_LOCK"]:
            uc.mem_write(r2, struct.pack("<I", FB)); n(0)
        elif idx == T["GRM_ROWPY"]:
            uc.mem_write(r1, struct.pack("<H", 640)); n(0)
        elif idx == T["PBOPEN"]:
            n(1)
        elif idx == T["GET_PVB"]:
            n(0x10)
        elif idx == T["GET_PVM"]:
            n(3)
        elif idx == T["GFX_FBW"]:
            n(640)
        elif idx == T["GFX_FBH"]:
            n(480)
        elif idx in (T["PANEL_ROT"], T["VIEW_PAT"]):
            n(0)
        elif idx == T["HOOK1_ORIG"]:
            self.hits.append("hook1_orig r0=%x r1=%x r2=%x r3=%x r4=%x r7=%x sp=%x lr=%x" %
                             (r0, r1, r2, uc.reg_read(UC_ARM_REG_R3), uc.reg_read(UC_ARM_REG_R4),
                              r7, sp, lr))
            n(r0)
        elif idx == T["HOOK1_EPI"]:
            self.hits.append("hook1_epi r7=%x sp=%x" % (r7, sp))
            uc.reg_write(UC_ARM_REG_PC, EXIT | 1)
            return
        elif idx == T["FSREAD12"]:
            # 第50轮新续点（Fsys_Read+0x10 = 0x19098）：桩模拟余下函数体 + 原厂收尾
            #   add r7,#0xc; mov sp,r7; pop.w {r4-r11,pc} —— 帧 F 在 sp+0x14（r7 帧指针口径）
            self.hits.append("fsread_resume r0=%x r1=%x r5=%x r6=%x sl=%x r2=%x sp=%x lr=%x" %
                             (r0, r1, uc.reg_read(UC_ARM_REG_R5), uc.reg_read(UC_ARM_REG_R6),
                              uc.reg_read(UC_ARM_REG_R10), r2, sp, lr))
            p = sp + 0x14
            regs = struct.unpack("<9I", bytes(uc.mem_read(p, 36)))
            for reg, v in zip([UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7,
                               UC_ARM_REG_R8, UC_ARM_REG_R9, UC_ARM_REG_R10, UC_ARM_REG_R11,
                               UC_ARM_REG_LR], regs):
                uc.reg_write(reg, v)
            uc.reg_write(UC_ARM_REG_SP, p + 36)
            n(0x77)  # Fsys_Read 返回值
            uc.reg_write(UC_ARM_REG_PC, regs[8] | 1)
            return
        elif idx == T["FSYS_OPEN"]:
            # 第51轮：int Fsys_Open(const char *path, int *out_h, int mode)
            self.sr_calls.append(("open", r0, r1, r2))
            if self.sr_open_rc == 0:
                uc.mem_write(r1, struct.pack("<I", 0x321))
            n(self.sr_open_rc)
        elif idx == T["FSYS_READ"]:
            # 第51轮：int Fsys_Read(int h, void *buf, u32 len)
            self.sr_calls.append(("read", r0, r1, r2))
            k = min(r2, len(self.sr_sample))
            if k:
                uc.mem_write(r1, self.sr_sample[:k])
            if self.sr_skip_mode != 0:
                if self.sr_skip_mode > 0:
                    self.sr_skip_mode -= 1
                bs = self.rd(A("g_probe_skip"))
                self.wr(A("g_probe_skip"), bs + 1)   # 模拟 hook0 probe 抢锁失败被整段跳过
            n(k)
        elif idx == T["FSYS_CLOSE"]:
            self.sr_calls.append(("close", r0))
            n(0)
        else:
            n(0)
        uc.reg_write(UC_ARM_REG_PC, ret | 1)

    def on_intr(self, uc, intno, _):
        r7 = uc.reg_read(UC_ARM_REG_R7)
        r0 = uc.reg_read(UC_ARM_REG_R0); r1 = uc.reg_read(UC_ARM_REG_R1); r2 = uc.reg_read(UC_ARM_REG_R2)
        if r7 == 4:   # write
            try:
                s = bytes(uc.mem_read(r1, min(r2, 200))).decode("utf-8", "replace")
            except UcError:
                s = "<?>"
            self.logs.append(s)
            uc.reg_write(UC_ARM_REG_R0, r2)
        elif r7 == 5:  # open
            uc.reg_write(UC_ARM_REG_R0, 9)
        elif r7 == 6:  # close
            uc.reg_write(UC_ARM_REG_R0, 0)
        elif r7 == 224:  # gettid
            uc.reg_write(UC_ARM_REG_R0, 4242)
        elif r7 == 78:  # gettimeofday(tv, NULL)：第54轮层名后缀时钟（fx_sys3 把 a1 放进 r0）
            self.tv_us += 12345
            if r0:
                uc.mem_write(r0, struct.pack("<II", 1766000000 + self.tv_us // 1000000,
                                             self.tv_us % 1000000))
            uc.reg_write(UC_ARM_REG_R0, 0)
        else:
            uc.reg_write(UC_ARM_REG_R0, 0)

    # ---------- 驱动 ----------
    def call(self, addr, regs=None, sp=None):
        u = self.uc
        if regs:
            for k, v in regs.items():
                u.reg_write(k, v & 0xffffffff)
        if sp is not None:
            u.reg_write(UC_ARM_REG_SP, sp)
        u.reg_write(UC_ARM_REG_LR, EXIT | 1)
        self.stop_reason = None
        try:
            u.emu_start(addr | 1, 0, count=4_000_000)
        except UcError as e:
            print("!! Unicorn error:", e, "pc=%x sp=%x lr=%x" % (
                u.reg_read(UC_ARM_REG_PC), u.reg_read(UC_ARM_REG_SP), u.reg_read(UC_ARM_REG_LR)))
            raise
        assert self.stop_reason == "exit", "did not reach EXIT, pc=%x" % u.reg_read(UC_ARM_REG_PC)

    def rd(self, addr):
        return struct.unpack("<I", bytes(self.uc.mem_read(addr, 4)))[0]

    def wr(self, addr, v):
        self.uc.mem_write(addr, struct.pack("<I", v & 0xffffffff))


def rec_rd(e, h, k):
    """第53轮：g_media 128 桶时的 (hash,kind) 记录 tag 读取"""
    return e.rd(A("g_media") + (((h ^ (k * 0x9e3779b1)) & 127) << 6))


def main():
    payload = BIN.read_bytes()
    print("payload %d B" % len(payload))
    emu = Emu(payload)
    E = emu

    # ---- 1) hook1 全链路 ----
    sp0 = STK + 0x18000
    emu.call(CODE + S("fx_hook1_entry"), {UC_ARM_REG_R0: 0x1111, UC_ARM_REG_R1: 0x2222, UC_ARM_REG_R2: 0x3333,
                             UC_ARM_REG_R3: 0x4444, UC_ARM_REG_R4: 0x5555, UC_ARM_REG_R7: 0x7f0}, sp=sp0)
    print("hook1 hits:", emu.hits)
    print("LOG1:", "".join(emu.logs)); emu.logs.clear()
    print("dbg sys=%x g_err=%x tc=%x" % (emu.rd(CODE+S("g_sys")), emu.rd(CODE+S("g_err")), emu.rd(CODE+S("g_ticker"))))
    print("stubcalls:", emu.stubcalls[:20]); print("ticker[0]=%x" % emu.rd(CODE+S("g_ticker")))
    assert emu.rd(CODE + S("g_attached")) == 1, "g_attached"
    assert emu.rd(CODE + S("g_running")) == 1, "g_running"
    print("after hook1, sp=%x (expect %x)" % (E.uc.reg_read(UC_ARM_REG_SP), sp0))
    print("LOG1:", "".join(emu.logs)); emu.logs.clear()

    # ---- 2) tick #1 → canvas_create ----
    t_sp = STK + 0x10000
    emu.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=t_sp)
    assert E.rd(CODE + S("g_cv_done")) == 1 and E.rd(CODE + S("g_cv_ok")) == 1, "cv_done/cv_ok"
    print("LOG2:", repr("".join(emu.logs))); emu.logs.clear()

    # ---- 3) 伪造一次 probe 结果 → tick #2 → SHOW ----
    scr = CODE + S("g_scr")
    sig = 1
    E.wr(scr + 0x18, sig); E.wr(scr + 0x1c, 1)
    base = scr + 0x280 + 0 * 64
    for i, v in enumerate([1, 1, 6, 4000, 3000, 2000, 1500, 40, 30, 1, 0, 0, 0, 0, 0, sig]):
        E.wr(base + i * 4, v)
    emu.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=t_sp)
    out = "".join(emu.logs); emu.logs.clear()
    print("LOG3:", repr(out))
    print("dbg[3]=%d x=%d y=%d w=%d h=%d" % (E.rd(CODE + S("g_dbg") + 12), E.rd(CODE + S("g_dbg") + 20),
          E.rd(CODE + S("g_dbg") + 24), E.rd(CODE + S("g_dbg") + 28), E.rd(CODE + S("g_dbg") + 32)))
    assert "SHOW sig " in out, "SHOW not reached"

    # ---- 3b) 第49轮：层栈全空（layer cur=0xffffffff）→ 门控兜底返回 2 → 仍应放行 SHOW ----
    # 假 ViewManager 的 layer 节点在 DAT+0x520（cur 字段在 +0）
    E.wr(DAT + 0x520, 0xffffffff)
    sig2 = 2
    E.wr(scr + 0x18, sig2); E.wr(scr + 0x1c, 2)
    base2 = scr + 0x280 + 1 * 64
    for i, v in enumerate([1, 1, 6, 4100, 3000, 2000, 1500, 40, 30, 1, 0, 0, 0, 0, 0, sig2]):
        E.wr(base2 + i * 4, v)
    emu.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=t_sp)
    out = "".join(emu.logs); emu.logs.clear()
    print("LOG3b:", repr(out))
    print("dbg[26] gate=%d (expect 2)" % E.rd(CODE + S("g_dbg") + 26 * 4))
    assert E.rd(CODE + S("g_dbg") + 26 * 4) == 2, "empty-stack fallback gate should be 2"
    assert "SHOW sig " in out, "empty-stack fallback should still SHOW"
    E.wr(DAT + 0x520, 0)
    E.wr(scr + 0x18, sig); E.wr(scr + 0x1c, 1)
    # 检查帧缓冲写入了框像素（非零）
    fb = bytes(E.uc.mem_read(FB, 640 * 480 * 2))
    nz = sum(1 for b in fb if b)
    print("framebuffer nonzero bytes:", nz)
    assert nz > 0

    # ---- 4) hook0 全链路 ----
    sample = None
    if SAMPLE.is_dir():
        for p in sorted(SAMPLE.rglob("*")):
            if p.is_file() and p.suffix.lower() in (".jpg", ".jpeg"):
                sample = p; break
    if sample is None:
        print("WARN: no sample jpg; skip hook0"); return
    data = sample.read_bytes()[:0x4000]
    E.uc.mem_write(BUF, data)
    # 第50轮：进 fx_hook0_entry 时原厂已做 push.w {r4-r11,lr}（O 帧在 S..S+0x23）
    #   并 mov r6,r1（buf）、ldr r1,[pc]（=0x40edc）→ 这里按该现场摆好 O 帧与寄存器。
    sp_h0 = STK + 0x8004         # S：真机口径 E(0 mod 8) - 36 → S ≡ 4 mod 8（用来验证 C 调用对齐）
    O = [0x4141, 0x5151, 0x6161, 0x7171, 0x8181, 0x9191, 0xa1a1, 0xb1b1, EXIT | 1]
    E.uc.mem_write(sp_h0, struct.pack("<9I", *O))
    regs = {UC_ARM_REG_R0: 0x11, UC_ARM_REG_R1: 0x40edc, UC_ARM_REG_R2: len(data),
            UC_ARM_REG_R3: 0x3333, UC_ARM_REG_R4: 0x4141, UC_ARM_REG_R5: 0x5151,
            UC_ARM_REG_R6: BUF, UC_ARM_REG_R7: 0x7171, UC_ARM_REG_R8: 0x8181,
            UC_ARM_REG_R9: 0x9191, UC_ARM_REG_R10: 0xa1a1, UC_ARM_REG_R11: 0xb1b1}
    emu.call(CODE + S("fx_hook0_entry"), regs, sp=sp_h0)
    print("hook0 hits:", emu.hits)
    got = {k: E.uc.reg_read(r) for k, r in [("r4", UC_ARM_REG_R4), ("r5", UC_ARM_REG_R5), ("r6", UC_ARM_REG_R6),
                                             ("r7", UC_ARM_REG_R7), ("r8", UC_ARM_REG_R8), ("r9", UC_ARM_REG_R9),
                                             ("r10", UC_ARM_REG_R10), ("r11", UC_ARM_REG_R11)]}
    print("after hook0: r0=%x sp=%x (expect %x) r4..r11=%s" % (E.uc.reg_read(UC_ARM_REG_R0),
          E.uc.reg_read(UC_ARM_REG_SP), sp_h0 + 0x24, {k: hex(v) for k, v in got.items()}))
    assert E.uc.reg_read(UC_ARM_REG_R0) == 0x77 and E.uc.reg_read(UC_ARM_REG_SP) == sp_h0 + 0x24
    assert got == {"r4": 0x4141, "r5": 0x5151, "r6": 0x6161, "r7": 0x7171,
                   "r8": 0x8181, "r9": 0x9191, "r10": 0xa1a1, "r11": 0xb1b1}, "caller regs clobbered"
    print("sample:", sample.name, "sigcnt=", E.rd(scr + 0x18), "okcnt=", E.rd(scr + 0x1c))

    # ---- 5) tick #3 → 第二次 SHOW ----
    emu.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=t_sp)
    out = "".join(emu.logs); emu.logs.clear()
    print("LOG5:", repr(out[:600]))

    # ---- 5b) 第51轮：缓存命中无记录 → 模块自读文件头（Fsys_Open/Read/Close）→ 记录写入 → SHOW ----
    e3 = Emu(payload)
    e3.call(CODE + S("fx_hook1_entry"), {UC_ARM_REG_R0: 1, UC_ARM_REG_R1: 2, UC_ARM_REG_R2: 3,
             UC_ARM_REG_R3: 4, UC_ARM_REG_R4: 5, UC_ARM_REG_R7: 6}, sp=STK + 0x18000)
    e3.sr_sample = data            # Fsys_Read 返回的文件头字节（与真机 Fsys_Read 钩子看到的同一份）
    e3.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=STK + 0x10000)  # 建画布
    hh = 0x51c0ffee
    e3.wr(A("g_cur_kind"), 1)                      # 当前屏幕 = JPG
    e3.wr(A("g_name") + 4, hh)                     # g_name[1] = 该照片 stem 哈希
    e3.wr(A("g_path_ok") + 4, 1)
    pth = b"A:\\DCIM\\10030401\\DSC09047.JPG\x00"
    e3.uc.mem_write(A("g_path") + 104, pth)
    e3.logs.clear()
    e3.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=STK + 0x10000)
    out = "".join(e3.logs); e3.logs.clear()
    print("LOG5b-1:", repr(out), "sr_calls:", e3.sr_calls)
    assert [c[0] for c in e3.sr_calls] == ["open", "read", "close"], "self-read must call Fsys_Open/Read/Close"
    assert e3.sr_calls[0][1] == A("g_path") + 104, "open path must be saved g_path[1]"
    assert e3.sr_calls[1][1] == 0x321 and e3.sr_calls[1][3] == 0x4000, "read handle=0x321 len=0x4000"
    assert bytes(e3.uc.mem_read(A("g_rbuf"), 4)) == data[:4], "g_rbuf filled by Fsys_Read"
    # 真机上 Fsys_Read 入口会进本模块 hook0 → probe_after_read(g_rbuf, len, fh)；emu 里直接驱动同一段
    sp_h = STK + 0x8004
    O3 = [0x4141, 0x5151, 0x6161, 0x7171, 0x8181, 0x9191, 0xa1a1, 0xb1b1, EXIT | 1]
    e3.uc.mem_write(sp_h, struct.pack("<9I", *O3))
    e3.call(CODE + S("fx_hook0_entry"), {UC_ARM_REG_R0: 0x321, UC_ARM_REG_R1: 0x40edc, UC_ARM_REG_R2: len(data),
             UC_ARM_REG_R6: A("g_rbuf"), UC_ARM_REG_R7: 0x7171}, sp=sp_h)
    e3.logs.clear()
    e3.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=STK + 0x10000)
    out = "".join(e3.logs); e3.logs.clear()
    print("LOG5b-2:", repr(out[:400]))
    tok = (hh ^ (1 << 28)) | 1
    assert "SHOW" in out and e3.rd(A("g_dbg") + 16) == tok, "record hit after self-read should SHOW"
    e3.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=STK + 0x10000)
    assert len(e3.sr_calls) == 3, "no repeated self-read after record hit"

    # ---- 5c) 补读失败（Fsys_Open 报错）：不提交、保持无框、同一张照片不反复重试 ----
    e4 = Emu(payload)
    e4.sr_open_rc = -5
    e4.call(CODE + S("fx_hook1_entry"), {UC_ARM_REG_R0: 1, UC_ARM_REG_R1: 2, UC_ARM_REG_R2: 3,
             UC_ARM_REG_R3: 4, UC_ARM_REG_R4: 5, UC_ARM_REG_R7: 6}, sp=STK + 0x18000)
    e4.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=STK + 0x10000)
    e4.wr(A("g_cur_kind"), 1); e4.wr(A("g_name") + 4, hh)
    e4.wr(A("g_path_ok") + 4, 1)
    e4.uc.mem_write(A("g_path") + 104, pth)
    e4.logs.clear()
    e4.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=STK + 0x10000)
    e4.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=STK + 0x10000)
    out = "".join(e4.logs)
    print("LOG5c:", repr(out[:300]), e4.sr_calls)
    assert [c[0] for c in e4.sr_calls] == ["open"], "failed open: only one attempt, no read/close"
    assert out.count("SRD0 1") == 1 and e4.rd(A("g_shown")) == 0

    # ---- 5d) 第52轮：RAW+JPG 同录（同 stem 哈希 h）两种格式记录互不覆盖 ----
    arw_sample = None
    if SAMPLE.is_dir():
        for p in sorted(SAMPLE.rglob("*")):
            if p.is_file() and p.suffix.lower() == ".arw":
                arw_sample = p; break
    if arw_sample is not None:
        arw = arw_sample.read_bytes()[:0x4000]
        e5 = Emu(payload)
        e5.call(CODE + S("fx_hook1_entry"), {UC_ARM_REG_R0: 1, UC_ARM_REG_R1: 2, UC_ARM_REG_R2: 3,
                 UC_ARM_REG_R3: 4, UC_ARM_REG_R4: 5, UC_ARM_REG_R7: 6}, sp=STK + 0x18000)
        e5.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=STK + 0x10000)
        sp_h5 = STK + 0x8004
        O5 = [0x4141, 0x5151, 0x6161, 0x7171, 0x8181, 0x9191, 0xa1a1, 0xb1b1, EXIT | 1]
        e5.wr(A("g_name") + 4, hh)   # g_name[1] = JPG stem hash
        e5.wr(A("g_name") + 8, hh)   # g_name[2] = ARW 同 stem → 同 hash
        e5.uc.mem_write(BUF, data)
        e5.uc.mem_write(sp_h5, struct.pack("<9I", *O5))
        e5.call(CODE + S("fx_hook0_entry"), {UC_ARM_REG_R0: 0x11, UC_ARM_REG_R1: 0x40edc, UC_ARM_REG_R2: len(data),
                 UC_ARM_REG_R6: BUF, UC_ARM_REG_R7: 0x7171}, sp=sp_h5)
        e5.uc.mem_write(BUF, arw)
        e5.uc.mem_write(sp_h5, struct.pack("<9I", *O5))
        e5.call(CODE + S("fx_hook0_entry"), {UC_ARM_REG_R0: 0x12, UC_ARM_REG_R1: 0x40edc, UC_ARM_REG_R2: len(arw),
                 UC_ARM_REG_R6: BUF, UC_ARM_REG_R7: 0x7171}, sp=sp_h5)
        rec = lambda k: e5.rd(A("g_media") + (((hh ^ (k * 0x9e3779b1)) & 127) << 6))
        assert rec(1) == hh and rec(2) == hh, "R+J records must coexist in separate buckets"
        e5.wr(A("g_cur_kind"), 1)
        e5.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=STK + 0x10000)
        assert e5.rd(A("g_dbg") + 16) == ((hh ^ (1 << 28)) | 1), "JPG record must survive ARW probe"
        e5.wr(A("g_cur_kind"), 2)
        e5.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=STK + 0x10000)
        assert e5.rd(A("g_dbg") + 16) == ((hh ^ (2 << 28)) | 1), "ARW record must be found"
        print("LOG5d: R+J same-stem both kinds coexist OK (arw sample:", arw_sample.name, ")")

        # ---- 5e) 第53轮：probe try-lock —— 另一线程占用时整段跳过（不写记录/不碰槽），释放后再来正常 POK ----
        e6 = Emu(payload)
        e6.call(CODE + S("fx_hook1_entry"), {UC_ARM_REG_R0: 1, UC_ARM_REG_R1: 2, UC_ARM_REG_R2: 3,
                 UC_ARM_REG_R3: 4, UC_ARM_REG_R4: 5, UC_ARM_REG_R7: 6}, sp=STK + 0x18000)
        e6.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=STK + 0x10000)
        e6.wr(A("g_name") + 4, hh)
        e6.wr(A("g_probe_busy"), 1)          # 模拟另一线程正在 probe_parse 里
        e6.uc.mem_write(BUF, data)
        e6.uc.mem_write(sp_h5, struct.pack("<9I", *O5))
        e6.logs.clear()
        e6.call(CODE + S("fx_hook0_entry"), {UC_ARM_REG_R0: 0x21, UC_ARM_REG_R1: 0x40edc, UC_ARM_REG_R2: len(data),
                 UC_ARM_REG_R6: BUF, UC_ARM_REG_R7: 0x7171}, sp=sp_h5)
        out = "".join(e6.logs); e6.logs.clear()
        print("LOG5e-1:", repr(out))
        assert "POK" not in out and "PR " not in out, "contended probe must skip whole parse"
        assert e6.rd(A("g_probe_skip")) == 1, "skip counter"
        assert rec_rd(e6, hh, 1) != hh, "contended probe must not write media record"
        assert e6.rd(A("g_scr") + 0x18) == 0, "contended probe must not touch sigcnt"
        e6.wr(A("g_probe_busy"), 0)
        e6.call(CODE + S("fx_hook0_entry"), {UC_ARM_REG_R0: 0x22, UC_ARM_REG_R1: 0x40edc, UC_ARM_REG_R2: len(data),
                 UC_ARM_REG_R6: BUF, UC_ARM_REG_R7: 0x7171}, sp=sp_h5)
        out = "".join(e6.logs); e6.logs.clear()
        print("LOG5e-2:", repr(out))
        assert "POK" in out and rec_rd(e6, hh, 1) == hh, "after release probe works & writes record"
        assert e6.rd(A("g_probe_busy")) == 0, "lock must be released"
        print("LOG5e: probe try-lock skip/after-release OK")

        # ---- 5f) 第53轮：自读时 probe 被占跳过 → 当次重读重试；连续被占 → 返回 1 清 g_rd_try 让下一 tick 再试 ----
        e7 = Emu(payload)
        e7.call(CODE + S("fx_hook1_entry"), {UC_ARM_REG_R0: 1, UC_ARM_REG_R1: 2, UC_ARM_REG_R2: 3,
                 UC_ARM_REG_R3: 4, UC_ARM_REG_R4: 5, UC_ARM_REG_R7: 6}, sp=STK + 0x18000)
        e7.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=STK + 0x10000)
        e7.sr_sample = data
        e7.wr(A("g_cur_kind"), 1); e7.wr(A("g_name") + 4, hh)
        e7.wr(A("g_path_ok") + 4, 1)
        e7.uc.mem_write(A("g_path") + 104, pth)
        e7.sr_skip_mode = 1        # 第 1 次 read 的 probe 被跳过 → 应重读第 2 次
        e7.logs.clear()
        e7.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=STK + 0x10000)
        reads1 = [c for c in e7.sr_calls if c[0] == "read"]
        print("LOG5f-1:", repr("".join(e7.logs)[:200]), "reads:", len(reads1))
        assert len(reads1) == 2, "skipped probe should trigger one more read attempt in same self-read"
        assert e7.rd(A("g_rd_try") + 4) == hh, "2nd attempt was not skipped -> genuine fail, keep try-hash"
        e7.sr_calls.clear(); e7.sr_skip_mode = -1   # 每次都跳过：3 次尝试后放弃并返回 1 → 清 g_rd_try
        e7.wr(A("g_open_gen"), e7.rd(A("g_open_gen")) + 1)   # 模拟真机里自读的 Fsys_Open 让 gen++（允许再试）
        e7.logs.clear()
        e7.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=STK + 0x10000)
        reads2 = [c for c in e7.sr_calls if c[0] == "read"]
        print("LOG5f-2 reads:", len(reads2), "g_rd_try:", hex(e7.rd(A("g_rd_try") + 4)))
        assert len(reads2) == 3, "bounded 3 attempts"
        assert e7.rd(A("g_rd_try") + 4) == 0 and e7.rd(A("g_rd_try_gen") + 4) == 0, \
            "all-contended self-read must clear try markers for next-tick retry"
        e7.sr_calls.clear(); e7.sr_skip_mode = 0
        e7.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=STK + 0x10000)
        assert len([c for c in e7.sr_calls if c[0] == "read"]) >= 1, "next tick retries self-read"
        print("LOG5f: self-read contended retry contract OK")
    else:
        print("WARN: no sample arw; skip 5d")

    # ---- 6) 同其他模块：core 调 on() 即完成挂载（不过触摸/不靠 probe） ----
    e2 = Emu(payload)
    e2.call(CODE + S("fx_mod_on"), {UC_ARM_REG_R0: 1}, sp=sp0)
    l6 = "".join(e2.logs)
    print("LOG6:", repr(l6[:400]))
    assert e2.rd(CODE + S("g_attached")) == 1 and e2.rd(CODE + S("g_running")) == 1, "mod_on attach"
    assert "ATTACH ok" in l6, "mod_on should attach"

    # ---- 7) 第54轮：菜单里关了再开（core: off() → hooks_revert → load_code 清零 bss → on()）不崩、不重名 ----
    from elftools.elf.elffile import ELFFile
    bss = None
    with open(ELF, "rb") as _f:
        _e = ELFFile(_f)
        for _s in _e.iter_sections():
            if _s.name == ".bss":
                bss = (_s["sh_addr"], _s["sh_size"]); break
    assert bss, "no .bss"
    e3 = Emu(payload)
    e3.call(CODE + S("fx_mod_on"), {UC_ARM_REG_R0: 1}, sp=sp0)
    assert "ATTACH ok" in "".join(e3.logs) and "MOD ON" in "".join(e3.logs), "mod_on logs MOD ON + attaches"
    e3.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=STK + 0x10000)   # canvas_create → C 层名
    names1 = list(e3.names)
    e3.anim_calls.clear(); e3.logs.clear()
    e3.call(CODE + S("fx_mod_off"), {UC_ARM_REG_R0: 0}, sp=sp0)
    l7 = "".join(e3.logs); print("LOG7 off:", repr(l7[:160]), "anim:", e3.anim_calls, "names:", names1)
    assert "MOD OFF" in l7, "mod_off log (log_probe_flag first)"
    assert e3.rd(A("g_running")) == 0 and e3.rd(A("g_stop")) == 1
    # off 必须把 ticker 从 wdgsys animate 摘掉，并把 vptr 还原回原厂类表
    assert any(a == CODE + S("g_ticker") and f == 0 for a, f in e3.anim_calls), "ticker removed from animate"
    assert e3.rd(A("g_ticker")) == e3.rd(A("g_orig_vt")), "ticker vptr restored"
    # 模拟 core.load_code：清零整个 bss（g_attached/g_vt/g_ticker/g_scr… 全归 0）
    e3.uc.mem_write(CODE + bss[0], b"\0" * bss[1])
    assert e3.rd(A("g_attached")) == 0 and e3.rd(A("g_running")) == 0
    e3.logs.clear()
    e3.call(CODE + S("fx_mod_on"), {UC_ARM_REG_R0: 1}, sp=sp0)      # 再开
    l7b = "".join(e3.logs); print("LOG7 on2:", repr(l7b[:240]))
    assert "MOD ON" in l7b and "ATTACH ok" in l7b, "re-enable after bss zero attaches"
    e3.call(CODE + S("fx_tick"), {UC_ARM_REG_R0: CODE + S("g_ticker")}, sp=STK + 0x10000)
    names2 = e3.names[len(names1):]
    print("names2:", names2)
    assert len(names2) >= 2 and not (set(names1) & set(names2)), "re-attach layer names must not collide (B26)"
    print("ALL OK")


if __name__ == "__main__":
    main()