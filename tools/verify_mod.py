#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""verify_mod.py — 离线复核 回放焦点显示.mod（不联机、不写入任何设备）

检查项：
  1) SMOD v2 头字段：magic/version/flags(=0xC RELOC|AUTO_ON)/name/code_size/bss/on/off
  2) FNV-1a(code) 与头一致；code_size%4==0；code+bss ≤ 1 MB
  3) hook 记录：target/size/fixup(=4)/原厂字节/跳板模板（模板 fixup 处的入口码偏移）
  4) RLC1：声明库 / 43 条重定位（= g_tbl 全区）与 code 里的值一致
  5) 两组钩子入口的反汇编抽查（进入 trampoline 的指令序列）
用法：<venv python> tools/verify_mod.py build/回放焦点显示.mod
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB

SMOD_MAGIC = 0x444F4D53
RLC_MAGIC = 0x31434C52
SMOD_LIBS = 4


def fnv1a32(b: bytes) -> int:
    v = 0x811C9DC5
    for x in b:
        v ^= x
        v = (v * 0x01000193) & 0xFFFFFFFF
    return v


def main(path: str) -> int:
    blob = Path(path).read_bytes()
    magic, ver, flags, name, code_size, fnv, bss, on_off, off_off, nhook = \
        struct.unpack_from("<III32s6I", blob, 0)
    name_s = name.rstrip(b"\0").decode("utf-8", "replace")
    print(f"file   {path}  {len(blob)} B")
    print(f"hdr    magic={magic:#x} ver={ver} flags={flags:#x} name={name_s!r}")
    print(f"       code={code_size} bss={bss} hooks={nhook} on={on_off:#x} off={off_off:#x}")
    ok = True

    def chk(c, m):
        nonlocal ok
        print(("  [OK]   " if c else "  [FAIL] ") + m)
        ok &= bool(c)

    chk(magic == SMOD_MAGIC and ver == 2, "SMOD v2 头")
    chk(flags == 0xC, f"flags=0xC(RELOC|AUTO_ON) 实际 {flags:#x}")
    chk(code_size % 4 == 0 and code_size + bss <= 1024 * 1024, "尺寸约束")
    hooks = []
    for i in range(nhook):
        tgt, size, fixup, _pad, orig, tmpl = struct.unpack_from("<IBB2s16s16s", blob, 68 + i * 40)
        hooks.append((tgt, size, fixup, orig, tmpl))
        entry = struct.unpack_from("<I", tmpl, fixup)[0] if fixup != 0xFF else 0
        print(f"hook{i}  target={tgt:#010x} size={size} fixup={fixup} orig={orig[:size].hex()} "
              f"tmpl={tmpl[:12].hex()} entry_off={entry & ~1:#x}")
        chk(fixup == 4 and entry & 1 and entry < code_size, f"hook{i} 模板/入口合法")
    code = blob[68 + nhook * 40: 68 + nhook * 40 + code_size]
    chk(fnv1a32(code) == fnv, "FNV-1a(code) 一致")

    # RLC1
    p = 68 + nhook * 40 + code_size
    m2, nl, nr = struct.unpack_from("<IHH", blob, p)
    chk(m2 == RLC_MAGIC, f"RLC1 magic (nlib={nl}, nrel={nr})")
    libs = []
    q = p + 8
    for i in range(nl):
        lo, hi, nm = struct.unpack_from("<II24s", blob, q)
        libs.append((lo, hi, nm.rstrip(b"\0").decode()))
        print(f"lib{i}   {libs[-1][2]:<18} ref {lo:#010x}..{hi:#010x}")
        q += 32
    rel = struct.unpack_from(f"<{nr}I", blob, q)
    q += 4 * nr
    rlc_hash = struct.unpack_from("<I", blob, q)[0]
    chk(rlc_hash == fnv1a32(blob[p:q]), "RLC1 校验 hash")
    # 每条 reloc：code+off 处 4 字节应落在声明库区间
    good = 0
    for e in rel:
        lib, off = e >> 24, e & 0xFFFFFF
        lo, hi, _ = libs[lib]
        v = struct.unpack_from("<I", code, off)[0]
        good += (lo <= v < hi)
    chk(good == nr, f"重定位项 {nr} 条全部指回声明库（{good}/{nr}）")
    chk(on_off & 1 and off_off & 1, "on/off 偏移带 Thumb 位")

    # 反汇编抽查：hook 入口
    md = Cs(CS_ARCH_ARM, CS_MODE_THUMB)
    for i, (tgt, size, fixup, orig, tmpl) in enumerate(hooks):
        ent = struct.unpack_from("<I", tmpl, fixup)[0] & ~1
        print(f"\n--- hook{i} 入口 code+{ent:#x} ---")
        for k, ins in enumerate(md.disasm(code[ent:ent + 64], ent)):
            print(f"  {ins.address:04x}  {ins.bytes.hex():<8} {ins.mnemonic} {ins.op_str}")
            if k > 14:
                break
    return 0 if ok else 4


if __name__ == "__main__":
    sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else "build/回放焦点显示.mod"))