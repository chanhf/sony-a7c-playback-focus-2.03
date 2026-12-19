#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""align_probe_test.py — C 版 probe_after_read 与 Python 参考解析器对齐测试

  1) 从相册目录抽 ARW/JPG 样本（默认 D:\\chf，各取 N 个，按路径排序等距抽样）
  2) 每个文件取头部 min(size, 0x4000)（与设备上 probe 窗口一致）
  3) 主机版 host_probe_test.exe 的 g_scr 结果 vs unified_parse_test.py 参考解析
  4) 逐字段比 refw/refh/cx/cy/fw/fh/orientation，输出汇总

参考解析器路径可用环境变量 REF_PARSER 覆盖。
"""
from __future__ import annotations

import argparse
import importlib.util
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EXE = ROOT / "build" / "host_probe_test.exe"
REF_PARSER = os.environ.get("REF_PARSER") or r"C:\Users\ccchf\Doubao\chats\2026-12-18\new-chat\work\unified_parse_test.py"


def load_ref():
    spec = importlib.util.spec_from_file_location("unified_parse_test", REF_PARSER)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def sample_files(root: Path, n_each: int):
    out = {"ARW": [], "JPG": []}
    if not root.is_dir():
        return out
    allf = [p for p in root.rglob("*") if p.is_file() and p.suffix.lstrip(".").upper() in ("ARW", "JPG", "JPEG")]
    allf.sort()
    for ext in ("ARW", "JPG"):
        cand = [p for p in allf if p.suffix.lstrip(".").upper() == ext or (ext == "JPG" and p.suffix.lstrip(".").upper() == "JPEG")]
        if not cand:
            continue
        step = max(1, len(cand) // n_each)
        out[ext] = cand[::step][:n_each]
    return out


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=r"D:\chf")
    ap.add_argument("--samples", type=int, default=40)
    a = ap.parse_args()

    ref = load_ref()
    groups = sample_files(Path(a.root), a.samples)
    files = groups["ARW"] + groups["JPG"]
    if not files:
        sys.exit("没有找到样本文件")
    print(f"样本：ARW {len(groups['ARW'])} + JPG {len(groups['JPG'])} = {len(files)}")

    # C 主机测试
    res = subprocess.run([str(EXE), *[str(p) for p in files]], capture_output=True, text=True,
                         encoding="utf-8", errors="replace")
    if res.returncode != 0:
        print(res.stderr[-2000:])
        sys.exit(f"host_probe_test 退出码 {res.returncode}")
    c_out = {}
    for line in res.stdout.splitlines():
        parts = line.split("|")
        path = parts[0]
        kv = dict(x.split("=", 1) for x in parts[1:])
        c_out[path] = {k: int(v) for k, v in kv.items()}

    stats = {"both_ok_match": 0, "both_ok_diff": 0, "c_ok_ref_fail": 0,
             "c_fail_ref_ok": 0, "both_fail": 0}
    diffs, c_fail_ref_ok = [], []
    for p in files:
        c = c_out.get(str(p))
        if c is None:
            stats["c_fail_ref_ok"] += 1
            continue
        hdr = p.open("rb").read(262144)   # 参考解析器按整文件口径读（同 unified_parse_test.main）；C 版自身只吃头部 0x4000
        out = {"ref_w": 0, "ref_h": 0, "cx": 0, "cy": 0, "fw": 0, "fh": 0,
               "img_w": 0, "img_h": 0, "orientation": 1, "valid": False}
        try:
            rc, kind = ref.parse_file_unified(hdr, out)
        except Exception as ex:  # 参考解析器对坏文件可能抛异常，按失败计
            rc, kind = -99, "?"
        c_ok = c.get("ok", 0) > 0 and c.get("slot", 0) > 0 and c.get("stage", 0) == 6
        r_ok = rc == 0 and out.get("valid")
        if c_ok and r_ok:
            same = (c["refw"] == out["ref_w"] and c["refh"] == out["ref_h"] and
                    c["cx"] == out["cx"] and c["cy"] == out["cy"] and
                    c["fw"] == out["fw"] and c["fh"] == out["fh"] and
                    c["ori"] == out["orientation"])
            if same:
                stats["both_ok_match"] += 1
            else:
                stats["both_ok_diff"] += 1
                diffs.append((p.name, c, out))
        elif c_ok and not r_ok:
            stats["c_ok_ref_fail"] += 1
        elif not c_ok and r_ok:
            stats["c_fail_ref_ok"] += 1
            c_fail_ref_ok.append((p.name, c.get("stage"), c.get("sig"), out))
        else:
            stats["both_fail"] += 1

    print("统计:", stats)
    if diffs:
        print("--- 数值不一致:")
        for nm, c, out in diffs[:20]:
            print(f"  {nm}: C={c}  REF={out}")
    if c_fail_ref_ok:
        print(f"--- C 失败但参考成功（{len(c_fail_ref_ok)} 个，仅列前 15）:")
        for nm, st, sig, out in c_fail_ref_ok[:15]:
            print(f"  {nm}: stage={st} sig={sig} REF ref_w={out['ref_w']} cx={out['cx']} cy={out['cy']} "
                  f"fw={out['fw']} ori={out['orientation']}")
    # 成功的字段抽样
    shown = sum(1 for p in files if c_out[str(p)]["ok"])
    print(f"C 解析成功 {shown}/{len(files)}")
    return 0 if stats["both_ok_diff"] == 0 and stats["c_fail_ref_ok"] == 0 else 1


if __name__ == "__main__":
    sys.exit(main())