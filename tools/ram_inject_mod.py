# -*- coding: utf-8 -*-
"""ram_inject_mod.py — 把 SMOD v2「回放焦点显示」payload 直接 RAM 注入当前开机（绕开 SD 模块加载器）。
用当前 boot 的库基址重定向 g_tbl（与 core 的 RLC1 等价：new = cur_base + (v - ref_lo)），
写到 rwxp 线程栈底零页（payload + bss），再按 core 同款模板装 hook（3 个，与 build_pbfocus_mod.py 一致）：
  hook0 libInfraFsys+0x19090 (8B)   Fsys_Read 入口+8（第50轮，保留入口前 8 字节）
  hook1 libObj+0x6184B4      (8B)   postMousePress 尾部 bl → fx_attach
  hook2 libInfraFsys+0x1E584 (8B)   Fsys_Open 入口+8（路径分类；第50轮）
（第47轮起摘除第40–42轮的 hook3/4/5 诊断钩子——真机证伪、上游无此路线。）
所有偏移/大小都从 ELF 符号现取（重编译后不必手改）。rwxp 列表当场现取。
注意（B36）：每测一版必须冷启后重新注入；同 boot 绝不做第二次 attach。
若 hook 点不是原厂字节（例如 SD 上的 .mod 还开着 / 旧 probe 残留）→ 停，先让用户关 mod 重启。
"""
import sys, os, json, struct, hashlib, subprocess, time, re
sys.path.insert(0, r'D:\fw203\touch_probe')
import cam
from elftools.elf.elffile import ELFFile

SRC = r'D:\fw203\playback_focus\a7c-playback-focus'
BIN = os.path.join(SRC, 'build', 'pb_focus_mod.bin')
ELF = os.path.join(SRC, 'build', 'pb_focus_mod.elf')
STATE = os.path.join(SRC, 'tools', 'ram_inject_state.json')
CLI = r'D:\fw203\zv-e10-toolkit\zv-e10-toolkit-main\linux\host\zve10_terminal_client.py'
CLIPY = r'D:\fw203\zv-e10-toolkit\zv-e10-toolkit-main\linux\.venv\Scripts\python.exe'
SESS = cam.SESSION
print('session', SESS)

# maps_live35 的参考基址/范围（模板值；g_tbl 初值按这些算）
REF = {'libObj.so': 0x06432000, 'viewUnified2.so': 0x16C54000,
       'libInfraFsys.so': 0x04AF7000, 'libdig_level.so': 0x0E434000,
       'viewUnified6.so': 0x13D53000}
SPAN = {'libObj.so': (0x06432000, 0x078C6000), 'viewUnified2.so': (0x16C54000, 0x179F4000),
        'libInfraFsys.so': (0x04AF7000, 0x04BC8000), 'libdig_level.so': (0x0E434000, 0x0E443000),
        'viewUnified6.so': (0x13D53000, 0x13DEB000)}

# (符号, 库, RVA, 覆盖字节数, 原厂字节)
# 第47轮：第40–42轮的三只诊断钩子（hook3 ViewCautionToInstance / hook4 createLayer / hook5 ViewExecuteConfirmDlgToInstance）
# 真机全证伪且上游无此路线 → 已摘除（hook3 还带 r0 未恢复 bug），只保留 hook0/1/2。
HOOKS = [
    # 第50轮：hook0/hook2 挪到入口+8（8B），保留入口前 8 字节原厂不动 → LookPicker 指纹校验可通过
    ('fx_hook0_entry', 'libInfraFsys.so', 0x19090,  8, '85b0054602209246'),
    ('fx_hook1_entry', 'libObj.so',       0x6184b4,  8, 'fff776ff07f11407'),
    ('fx_hook2_entry', 'libInfraFsys.so', 0x1e584,  8, '85b0044601209046'),
]


def sh(cmd, tag, timeout=30):
    r = cam.send(cmd, tag, timeout=timeout)
    return r.get('output', '') or '', r


def dump(addr, n, tag, pid):
    out, _ = sh('busybox dd if=/proc/%d/mem bs=1 skip=%d count=%d 2>/dev/null|busybox xxd -p' % (pid, addr, n), tag)
    h = re.sub(r'[^0-9a-fA-F]', '', out)
    return bytes.fromhex(h) if h else b''


# ---- 0. ELF 符号 ----
syms = {}
with open(ELF, 'rb') as f:
    e = ELFFile(f)
    for s in e.get_section_by_name('.symtab').iter_symbols():
        if s.name:
            syms[s.name] = s['st_value']
raw = open(BIN, 'rb').read()
G_TBL = syms['g_tbl']
_m = re.search(r'#define\s+T_N\s+(\d+)', open(os.path.join(SRC, 'src', 'pb_tbl.h'), encoding='utf-8').read())
G_N = int(_m.group(1))
BSS_END = syms['__bss_end']
assert BSS_END == len(raw) + (syms['__bss_end'] - syms['__bss_start'])
PAGES = (BSS_END + 0xFFF) // 0x1000
print('payload', len(raw), 'md5', hashlib.md5(raw).hexdigest(), 'G_N', G_N,
      'bss_end', hex(BSS_END), 'pages', PAGES)

# ---- 1. 现场读取 ----
pid = int(''.join(c for c in sh('busybox pidof im.elf', 'ri_pid')[0] if c.isdigit()))
print('pid', pid)
cur = {}
for i, nm in enumerate(REF):
    out, _ = sh('busybox grep %s /proc/%d/maps' % (nm, pid), 'ri_map%d' % i)
    for l in out.splitlines():
        p = l.split()
        if len(p) >= 6 and p[1].startswith('r-xp') and p[2] == '00000000':
            cur[nm] = int(p[0].split('-')[0], 16)
assert set(cur) == set(REF), cur
print('bases', {k: hex(v) for k, v in cur.items()})

# ---- 2. payload + g_tbl 重定向 ----
buf = bytearray(raw)
for i in range(G_N):
    v = struct.unpack_from('<I', raw, G_TBL + i * 4)[0]
    hit = None
    for nm, (lo, hi) in SPAN.items():
        if lo <= v < hi:
            hit = nm; break
    assert hit, 'g_tbl[%d]=%08x 不属于任何库' % (i, v)
    nv = (v - REF[hit] + cur[hit]) & 0xffffffff
    struct.pack_into('<I', buf, G_TBL + i * 4, nv)
print('g_tbl relocated %d/%d' % (G_N, G_N))

# ---- 3. 现场读 rwxp 线程栈，找连续 PAGES 个零页 ----
out, _ = sh('busybox grep rwxp /proc/%d/maps' % pid, 'ri_rwxp', 40)
open(r'D:\fw203\logs\maps_rwxp_now.txt', 'w').write(out)
cands = []
for l in out.splitlines():
    p = l.split()
    if len(p) >= 2 and p[1] == 'rwxp' and 'stack' not in l:
        lo, hi = [int(x, 16) for x in p[0].split('-')]
        if hi - lo >= 0x1F0000:
            cands.append((lo, hi))
print('rwxp big regions:', [(hex(a), hex(b)) for a, b in cands])
BASE = None
for lo, hi in cands:
    for off in range(0x1000, 0x40000, 0x1000):
        a = lo + off
        if a + (PAGES + 1) * 0x1000 > hi: break
        ok = True
        for i in range(PAGES):
            z = dump(a + i * 0x1000, 0x1000, 'rz%d' % i, pid)
            if len(z) != 0x1000 or any(z):
                ok = False; break
        if ok:
            BASE = a; break
    if BASE: break
assert BASE, 'no zero rwx region'
print('BASE', hex(BASE))

# ---- 4. 上传 + 写入 + 回读 ----
blob = bytes(buf) + b'\0' * (PAGES * 0x1000 - len(raw))
tmp = os.path.join(SRC, 'build', '_ram_inject_%x.bin' % BASE)
open(tmp, 'wb').write(blob)
r = subprocess.run([CLIPY, CLI, '--session-dir', SESS, '--upload-file', tmp,
                    '--upload-dest', '/setting/zvc/ram_pb.bin', '--timeout', '40'],
                   capture_output=True, text=True)
print('upload rc', r.returncode, (r.stdout or '').replace('\n', ' ')[:160])
assert r.returncode == 0
out, _ = sh('busybox dd if=/setting/zvc/ram_pb.bin of=/proc/%d/mem bs=1 seek=%d count=%d 2>/dev/null;echo dd=$?' % (pid, BASE, len(blob)), 'ri_dd', 60)
print('dd:', out.strip())
assert 'dd=0' in out
for off in range(0, len(blob), 0x1000):
    got = dump(BASE + off, 0x1000, 'rv%x' % off, pid)
    assert got == blob[off:off + 0x1000], 'verify mismatch @+%x' % off
print('payload+zero bss written & verified @', hex(BASE))

# ---- 5. 复核钩子点原厂字节（fail-closed） ----
try:
    prev = json.load(open(STATE))
except Exception:
    prev = {}
same_boot = prev.get('pid') == pid
prevpats = prev.get('pats') or {}
pats, hooks_va = {}, {}
for sym, lib, rva, sz, orig_hex in HOOKS:
    va = cur[lib] + rva
    hooks_va[sym] = va
    cur_b = dump(va, sz, 'rc_' + sym, pid)
    prevp = prevpats.get(sym)
    ok = (cur_b.hex() == orig_hex) or (same_boot and prevp and cur_b.hex() == prevp)
    print('  %s @%08x now %s expect %s %s' % (sym, va, cur_b.hex(), orig_hex, 'OK' if ok else 'MISMATCH'))
    if not ok:
        print('hook 点不是原厂字节、也不是本 boot 上一次注入的我们自己的跳板 → 停止（先关掉 SD 上的 .mod 并冷启）')
        raise SystemExit(2)

def wr(addr, bs, tag):
    i = 0
    while i < len(bs):
        ch = bs[i:i + 12]
        esc = ''.join('\\%03o' % c for c in ch)
        out, _ = sh("printf '%s'|busybox dd of=/proc/%d/mem bs=1 seek=%d count=%d 2>/dev/null;echo w$?" % (esc, pid, addr + i, len(ch)), tag + '_%d' % i)
        assert 'w0' in out, out
        i += len(ch)

for sym, lib, rva, sz, orig_hex in HOOKS:
    ent = (syms[sym] & ~1)
    p = (BASE + ent) | 1
    pat = bytes.fromhex('dff800f0') + struct.pack('<I', p) + (b'\0\0\0\0' if sz == 12 else b'')
    assert len(pat) == sz
    pats[sym] = pat.hex()
    print(' pat', sym, hooks_va[sym], pat.hex())
    wr(hooks_va[sym], pat, 'rw_' + sym)

# 写后回读（所有 hook 点都必须是我们的跳板）
for sym, lib, rva, sz, orig_hex in HOOKS:
    got = dump(hooks_va[sym], sz, 'v_' + sym, pid)
    assert got.hex() == pats[sym], 'hook 回读不符 %s: %s' % (sym, got.hex())
print('all %d hooks written & verified' % len(HOOKS))
time.sleep(1.5)
p_alive = sh('busybox pidof im.elf', 'alive')[0].strip()
print('alive pid:', p_alive)
json.dump({'pid': pid, 'base': BASE, 'bases': {k: hex(v) for k, v in cur.items()},
           'hooks': {k: hex(v) for k, v in hooks_va.items()}, 'pats': pats,
           'payload_len': len(raw), 'md5': hashlib.md5(raw).hexdigest()},
          open(STATE, 'w'), indent=1)
print('DONE. 请用户：进相册单张全览（有对焦信息的 JPG/ARW）→ 看框 → 按删除键开确认框应无框 → 取消回来框应回来 → 再试「发送到手机」确认框。')