#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""build_pbfocus_mod.py — 构建「回放焦点显示」SMOD v2 模块（A7C FW2.03）

流程：
  1) zig cc 交叉编译 src/pb_focus_mod.c + src/pb_hooks.S（Thumb-2, -fPIC, 链接基址 0）
  2) zig objcopy -O binary 取平铺 payload
  3) pyelftools 读符号/段表：g_tbl 数据区等 → --data 区间；bss = __bss_end - __bss_start
  4) 自检（无 .got/.plt、payload 长度 = __bss_start、g_tbl 初值校验 …）
  5) 调 mt2mod.py 出包（hook0=libInfraFsys Fsys_Read 入口 12B；hook1=libObj +0x6184B4 8B；hook2=libInfraFsys Fsys_Open 入口 12B）
     默认写地址台账 modkit/used_addrs.json（避免与常驻模块撞注入点）。

用法：
  <venv python> tools/build_pbfocus_mod.py            # 完整构建
  环境变量：ZIG / MT2MOD / LIB_ROOT / ADDR_BOOK 可覆盖默认路径
"""
from __future__ import annotations

import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src"
BUILD = ROOT / "build"
OFFSETS = ROOT / "offsets"

ZIG = os.environ.get("ZIG") or r"D:\fw203\zv-e10-toolkit\zv-e10-toolkit-main\linux\.venv\Lib\site-packages\ziglang\zig.exe"
MT2MOD = os.environ.get("MT2MOD") or r"D:\fw203\modkit\mt2mod.py"
LIB_ROOT = os.environ.get("LIB_ROOT") or r"D:\fw203\a7c-fw\unpacked\firmware.tar_unpacked\0700_part_image\dev\nflasha15_unpacked\lib"
ADDR_BOOK = os.environ.get("ADDR_BOOK") or r"D:\fw203\modkit\used_addrs.json"
MAPS = OFFSETS / "maps_live35.txt"

# ---- 构建会话（maps_live35.txt）基址：与 pb_focus_mod.c 的 -D 默认一致 ----
BASE_LIBOBJ = 0x06432000
BASE_VU2 = 0x16c54000
BASE_FSYS = 0x04af7000
DLROLL = 0x0e4423c8
# 第48轮：viewUnified6.so 不再进 RLC1（按需 dlopen，扫描时可能未映射 → reloc_nolib → ERR）

# 第50轮：hook0/hook2 从函数入口挪到入口+8（8B），保留原厂入口前 8 字节
# （LookPicker v2.3.1 指纹校验比对 8 个 libInfraFsys 函数入口前 8 字节，入口打补丁会 D0000004）
HOOK0_RT = BASE_FSYS + 0x19090     # libInfraFsys Fsys_Read+8（原厂 sub sp,#0x14 起 8B）
HOOK0_SZ = 8
HOOK1_RT = BASE_LIBOBJ + 0x6184b4  # libObj postMousePress 尾部 bl
HOOK1_SZ = 8
HOOK2_RT = BASE_FSYS + 0x1e584     # libInfraFsys Fsys_Open+8（原厂 sub sp,#0x14 起 8B）
HOOK2_SZ = 8
# 第47轮：第40–42轮的三只诊断钩子（ViewCautionToInstance / createLayer / ViewExecuteConfirmDlgToInstance）
# 真机全证伪且上游无此路线 → 已从源码摘除，只保留 hook0/1/2。

MOD_NAME = "回放焦点显示"
MOD_FILE = "回放焦点显示.mod"
FLAGS = 0xC          # RELOC | AUTO_ON
FIXUP = 4
JUMP_TPL = "dff800f0"  # 默认继承值；两处 hook 目标均 4 对齐
CFLAGS = [
    "-target", "arm-linux-gnueabihf", "-mcpu=cortex_a5",
    "-mfloat-abi=hard", "-mfpu=vfpv3-d16",
    # ⚠ 本轮真机教训：zig cc 下光靠 -mcpu=cortex_a5 / -mfpu=vfpv3-d16 挡不住 NEON
    #   （clang 仍按 +neon 编，ELF .ARM.attributes 还标 Advanced_SIMD_arch=2），
    #   而 A7C 的 Cortex-A5 / ARM-CXD900X0 没有 NEON（/proc/cpuinfo Features 无 neon）
    #   → 执行到第一条 NEON（memset 的 vst1.8）指令非法崩溃。必须显式 -neon。
    "-Xclang", "-target-feature", "-Xclang", "-neon",
    "-Xclang", "-target-feature", "-Xclang", "+thumb-mode",
    "-O2", "-fPIC", "-fvisibility=hidden",
    "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
    "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
    "-ffunction-sections", "-fdata-sections",
    "-nostdlib",
    "-Wl,-T," + str(SRC / "pb_focus.ld"),
    "-Wl,--build-id=none",
    "-Wl,-e,fx_hook0_entry",
    f"-DPB_LIBOBJ={BASE_LIBOBJ:#x}u", f"-DPB_VU2={BASE_VU2:#x}u",
    f"-DPB_FSYS={BASE_FSYS:#x}u", f"-DPB_DLROLL={DLROLL:#x}u",
    "-I", str(SRC),
]


def run(cmd, **kw):
    print("$", " ".join(str(c) for c in cmd))
    return subprocess.run(cmd, check=True, text=True, **kw)


def elf_scan(path: Path):
    with open(path, "rb") as f:
        e = ELFFile(f)
        syms, secs, funcs = {}, {}, []
        for sec in e.iter_sections():
            secs[sec.name] = (sec["sh_addr"], sec["sh_size"], sec["sh_type"])
            if sec.name == ".symtab":
                for s in sec.iter_symbols():
                    if s.name:
                        syms[s.name] = s["st_value"]
                    if (s["st_info"]["type"] == "STT_FUNC" and s["st_size"] > 0
                            and s["st_value"]):
                        funcs.append((s["st_value"] & ~1, s["st_size"]))
    return syms, secs, funcs


def const_pool_slots(payload: bytes, funcs):
    """clang 把 -fPIC 用的常量池（ldr/vldr [pc,#imm] 的字面量）放在函数末尾的
    .text 内 —— 这些 4 字节不是指令。沿控制流遍历每个函数里的 PC 相对加载，返回这些池槽
    的 [(lo, hi)]（合并相邻），交给 mt2mod 作 --data 不透明数据区。
    第35轮踩坑：旧版按函数体线性扫，扫进池数据后错位译出假的 [pc 加载 → 假槽
    （0x498 落在 0x496 的 32 位指令 ldrh r3,[r1,#2]! 中间）→ 把真指令劈成两半 → mt2mod
    「整段 code 可干净反汇编」失败。改成控制流遍历后不再踩池。"""
    import re as _re
    from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB
    md = Cs(CS_ARCH_ARM, CS_MODE_THUMB)
    bcc_re = _re.compile(r"^b(eq|ne|cs|hs|cc|lo|mi|pl|vs|vc|hi|ls|ge|lt|gt|le)(\.w)?$")

    def tgt_of(op):
        try:
            return int(op.rsplit("#", 1)[-1].strip(), 0)
        except ValueError:
            return None

    slots = set()
    seen = set()
    for s0, sz0 in funcs:
        if s0 >= len(payload):
            continue
        limit = min(s0 + sz0, len(payload))
        stack = [s0]
        while stack:
            pc = stack.pop()
            while s0 <= pc < limit and pc not in seen and (pc & 1) == 0:
                seen.add(pc)
                ins = next(md.disasm(payload[pc:pc + 4], pc), None)
                if ins is None:
                    break
                if "[pc" in ins.op_str and (ins.mnemonic.startswith("ldr") or ins.mnemonic.startswith("vldr")):
                    try:
                        imm = int(ins.op_str.split("#")[-1].rstrip("]").strip(), 0)
                    except ValueError:
                        imm = None
                    if imm is not None:
                        t = ((ins.address + 4) & ~3) + imm
                        if 0 <= t <= len(payload) - 4:
                            slots.add(t)
                mn, op, sz = ins.mnemonic, ins.op_str, ins.size
                regs = [x.strip() for x in op.replace("{", "").replace("}", "").split(",")]
                if mn.startswith(("bx", "tb")):
                    break
                # 第52轮：-fPIC 的 `ldr rX,[pc,#imm]; add rX,pc` 不是控制流转移，别在这里停
                # （停了后面整段函数的字面量池都扫不到 → 池字节被当代码喂 mt2mod → 「整段 code 可干净反汇编」失败）
                if "pc" in regs and not (mn.startswith("add") or mn.startswith("adr")):
                    break
                if mn.startswith("bl") and not mn.startswith("blx") and "#" in op:
                    t = tgt_of(op)
                    if t is not None and s0 <= t < limit:
                        stack.append(t)
                    pc += sz
                    continue
                if mn.startswith("cb") and "#" in op:
                    t = tgt_of(op)
                    if t is not None and s0 <= t < limit:
                        stack.append(t)
                    pc += sz
                    continue
                if mn in ("b", "b.w", "bal"):
                    t = tgt_of(op)
                    if t is None:
                        break
                    pc = t
                    continue
                if bcc_re.match(mn):
                    t = tgt_of(op)
                    if t is not None and s0 <= t < limit:
                        stack.append(t)
                    pc += sz
                    continue
                pc += sz
    merged = []
    for t in sorted(slots):
        if merged and merged[-1][1] == t:
            merged[-1] = (merged[-1][0], t + 4)
        else:
            merged.append((t, t + 4))
    return merged


def neon_audit(elf_path: Path, payload: bytes, funcs):
    """真机无 NEON（Cortex-A5 / ARM-CXD900X0，/proc/cpuinfo 无 neon）：
    1) .ARM.attributes 不得带 Advanced_SIMD_arch(0x0c)
    2) 所有函数体内不得出现 NEON 指令 / q 寄存器 / d16-d31（VFPv3-D16 只有 d0-d15）"""
    import re as _re
    from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB
    with open(elf_path, "rb") as f:
        e = ELFFile(f)
        attr = e.get_section_by_name(".ARM.attributes")
        adata = attr.data() if attr is not None else b""
    assert b"\x0c\x02" not in adata, "ELF .ARM.attributes 仍标 Advanced_SIMD_arch=2 —— NEON 没关掉"
    md = Cs(CS_ARCH_ARM, CS_MODE_THUMB)
    neon_base = {"vld1", "vld2", "vld3", "vld4", "vst1", "vst2", "vst3", "vst4",
                 "vdup", "vext", "vzip", "vuzp", "vtrn", "vshl", "vshr", "vsli", "vsri",
                 "vand", "vorr", "veor", "vbic", "vbsl", "vmvn", "vswp", "vcombine",
                 "vmovl", "vmovn", "vaddl", "vaddw", "vmull", "vmlal", "vmlsl",
                 "vpadd", "vpmax", "vpmin", "vrev16", "vrev32", "vrev64", "vcnt"}
    qre = _re.compile(r"\bq(?:[0-9]|1[0-5])\b")
    dre = _re.compile(r"\bd(?:1[6-9]|2[0-9]|3[01])\b")
    bcc_re = _re.compile(r"^b(eq|ne|cs|hs|cc|lo|mi|pl|vs|vc|hi|ls|ge|lt|gt|le)(\.w)?$")

    def tgt_of(op):
        try:
            return int(op.rsplit("#", 1)[-1].strip(), 0)
        except ValueError:
            return None

    # 只顺着控制流走：clang -fPIC 把字面量池夹在函数体内（st_size 范围内），
    # 线性扫描会把池里的数据误译成 NEON —— 那不是指令。沿可达路径走就不会踩到池。
    seen, bad, n_ins = set(), [], 0
    for s0, sz0 in funcs:
        if s0 >= len(payload):
            continue
        limit = min(s0 + sz0, len(payload))
        stack = [s0]
        while stack:
            pc = stack.pop()
            while s0 <= pc < limit and pc not in seen and (pc & 1) == 0:
                seen.add(pc)
                ins = next(md.disasm(payload[pc:pc + 4], pc), None)
                if ins is None:
                    break
                n_ins += 1
                base = ins.mnemonic.split(".")[0]
                if base in neon_base or qre.search(ins.op_str) or dre.search(ins.op_str):
                    bad.append(f"{ins.address:04x} {ins.mnemonic} {ins.op_str}")
                mn, op, sz = ins.mnemonic, ins.op_str, ins.size
                regs = [x.strip() for x in op.replace("{", "").replace("}", "").split(",")]
                if mn.startswith(("bx", "tbb", "tbh")):
                    break
                # 第52轮：同上，`add rX,pc` 是 -fPIC 取地址（数据操作），不是控制流终止；只有写 pc 才算（ldr pc/mov pc/pop pc）
                if "pc" in regs and not (mn.startswith("add") or mn.startswith("adr")):
                    break
                if mn.startswith("bx") or mn.startswith("tb"):
                    break
                if mn.startswith("bl") and not mn.startswith("blx") and "#" in op:
                    t = tgt_of(op)
                    if t is not None and s0 <= t < limit:
                        stack.append(t)      # 直接 bl：callee 也走一遍
                    pc += sz                 # 返回后继续
                    continue
                if mn.startswith("cb") and "#" in op:       # cbz/cbnz：条件跳 + 落空
                    t = tgt_of(op)
                    if t is not None and s0 <= t < limit:
                        stack.append(t)
                    pc += sz
                    continue
                if mn in ("b", "b.w", "bal"):               # 无条件跳
                    t = tgt_of(op)
                    if t is None:
                        break
                    pc = t
                    continue
                if bcc_re.match(mn):                        # 条件 b：跳 + 落空
                    t = tgt_of(op)
                    if t is not None and s0 <= t < limit:
                        stack.append(t)
                    pc += sz
                    continue
                pc += sz
    assert not bad, f"发现 NEON 指令/寄存器（真机会非法指令崩溃）: {bad[:8]}"
    print(f"[elf] NEON 审计 OK：无 Advanced_SIMD 属性；沿控制流走 {n_ins} 条指令，"
          f"无 NEON 指令 / q 寄存器 / d16-d31")


def main() -> int:
    BUILD.mkdir(exist_ok=True)
    elf = BUILD / "pb_focus_mod.elf"
    binp = BUILD / "pb_focus_mod.bin"
    mod = BUILD / MOD_FILE
    rep = BUILD / "pb_focus_mod.report.md"

    # ---- 1. 编译 ----
    run([ZIG, "cc", *CFLAGS,
         str(SRC / "pb_focus_mod.c"), str(SRC / "pb_hooks.S"),
         "-o", str(elf)])
    run([ZIG, "objcopy", "-O", "binary", str(elf), str(binp)])

    # ---- 2. ELF 信息 ----
    syms, secs, funcs = elf_scan(elf)
    payload = binp.read_bytes()
    print(f"\n[elf] sections:")
    for nm in (".text", ".rodata", ".data", ".bss"):
        if nm in secs:
            a, sz, ty = secs[nm]
            print(f"   {nm:<8} 0x{a:05X}..0x{a + sz:05X}  ({sz} B)")
    print(f"[elf] payload {len(payload)} B")
    neon_audit(elf, payload, funcs)

    def need(name):
        if name not in syms:
            sys.exit(f"[停止] ELF 缺符号 {name}")
        return syms[name]

    bss_start = need("__bss_start")
    bss_end = need("__bss_end")
    assert bss_start == len(payload), \
        f"__bss_start 0x{bss_start:X} != payload 长度 0x{len(payload):X}（bss 起点必须贴 payload 末尾）"
    assert len(payload) % 8 == 0, "payload 长度应为 8 的倍数"
    bss = bss_end - bss_start
    assert bss % 4 == 0 and bss > 0
    assert ".got" not in secs and ".plt" not in secs, "出现 .got/.plt —— -fPIC 生成了 GOT，需排查"
    assert secs.get(".data", (0, 0, ""))[0] + secs[".data"][1] == bss_start, ".data 末尾未对齐到 __bss_start"

    # ---- 3. g_tbl 校验 ----
    g_tbl = need("g_tbl")
    n_expect = 53   # 第51轮：+T_FSYS_OPEN/T_FSYS_READ/T_FSYS_CLOSE（缓存命中无记录时模块自读文件头）
    vals = list(struct.unpack_from(f"<{n_expect}I", payload, g_tbl))
    # 期望表：从源码初始值里抽取（PB_LIBOBJ+0x.. / PB_VU2+0x.. / PB_FSYS+0x..+1 / PB_DLROLL）
    src = (SRC / "pb_focus_mod.c").read_text(encoding="utf-8")
    tab = src[src.index("static volatile u32 g_tbl"):src.index("/* 汇编钩子入口")]
    base_map = {"PB_LIBOBJ": BASE_LIBOBJ, "PB_VU2": BASE_VU2, "PB_FSYS": BASE_FSYS, "PB_DLROLL": DLROLL}
    exp = {}
    for m in re.finditer(r"\[(T_\w+)\]\s*=\s*([A-Z0-9_]+)\s*(?:\+\s*(0x[0-9a-fA-F]+)u?)?(\s*\+\s*1u)?", tab):
        name, b, off, plus1 = m.group(1), m.group(2), m.group(3), m.group(4)
        exp[name] = base_map[b] + (int(off, 16) if off else 0) + (1 if plus1 else 0)
    assert len(exp) == n_expect, f"表项解析 {len(exp)} != {n_expect}"
    # 按 pb_tbl.h 顺序对齐
    hdr = (SRC / "pb_tbl.h").read_text(encoding="utf-8")
    order = re.findall(r"#define\s+(T_\w+)\s+\d+", hdr)
    order = [x for x in order if x != "T_N"]
    assert len(order) == n_expect, f"pb_tbl.h 表项 {len(order)} != {n_expect}"
    bad = [(i, order[i], vals[i], exp[order[i]]) for i in range(n_expect) if order[i] not in exp or vals[i] != exp[order[i]]]
    assert not bad, f"g_tbl 初值与源码不符: {bad[:5]}"
    print(f"[elf] g_tbl @0x{g_tbl:X}  {n_expect} 项校验 OK")

    hooks = {"fx_hook0_entry": need("fx_hook0_entry") & ~1,
             "fx_hook1_entry": need("fx_hook1_entry") & ~1,
             "fx_hook2_entry": need("fx_hook2_entry") & ~1,
             "fx_mod_on": need("fx_mod_on") & ~1,
             "fx_mod_off": need("fx_mod_off") & ~1,
             "fx_tick": need("fx_tick") & ~1}
    print("[elf] 入口符号:", {k: hex(v) for k, v in hooks.items()})

    # ---- 4. mt2mod ----
    ro = secs.get(".rodata", (0, 0, ""))[:2]
    da = (g_tbl, n_expect * 4)   # 只把 g_tbl 声明为不透明数据区（.rodata/字节表仍按代码走也可）
    cmd = [sys.executable, str(MT2MOD),
           "--payload", str(binp), "--maps", str(MAPS), "--lib-root", LIB_ROOT,
           "--hook", f"{HOOK0_RT:#x}:{HOOK0_SZ}:{hooks['fx_hook0_entry']:#x}",
           "--hook", f"{HOOK1_RT:#x}:{HOOK1_SZ}:{hooks['fx_hook1_entry']:#x}",
           "--hook", f"{HOOK2_RT:#x}:{HOOK2_SZ}:{hooks['fx_hook2_entry']:#x}",
           "--on", f"{hooks['fx_mod_on']:#x}",
           "--off", f"{hooks['fx_mod_off']:#x}",
           "--name", MOD_NAME, "--flags", f"{FLAGS:#x}", "--bss", f"{bss:#x}",
           "--fixup", str(FIXUP), "--jump-template", JUMP_TPL,
           "--data", f"{da[0]:#x}:{da[1]:#x}",
           "--addr-book", ADDR_BOOK,
           "--out", str(mod), "--report", str(rep)]
    if ro[1]:
        cmd += ["--data", f"{ro[0]:#x}:{ro[1]:#x}"]
    # .rodata 末尾到 .data(g_tbl) 之间的对齐填充字节也算不透明数据区（否则严格模式判为脏代码）
    ro_end = ro[0] + ro[1] if ro[1] else 0
    if ro_end and ro_end < da[0]:
        cmd += ["--data", f"{ro_end:#x}:{da[0] - ro_end:#x}"]
    pools = const_pool_slots(payload, funcs)
    print(f"[elf] clang 常量池槽 {sum(b - a for a, b in pools) // 4} 个 / {len(pools)} 段（--data 不透明区）")
    for a, b in pools:
        cmd += ["--data", f"{a:#x}:{b - a:#x}"]
    run(cmd)
    print(f"\n[完成] {mod}  ({mod.stat().st_size} B)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
