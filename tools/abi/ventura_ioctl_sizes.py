#!/usr/bin/env python3
"""Measure what Ventura's IO80211Family hands the driver for each station or AWDL ioctl.

Usage: python3 -I tools/abi/ventura_ioctl_sizes.py <IO80211Family> <kernel> [out.json]
       (both from 22H730's installer kernel collection, e.g. `ipsw kernel extract BootKernelExtensions.kc
       com.apple.iokit.IO80211Family` and `... com.apple.kernel`; the kernel names the bzero, memset and
       IOMalloc calls; default out: tools/abi/ioctl-sizes-22H730.json)

Ventura's IO80211Family has two static handlers per ioctl: one in gGetHandlerTable / gSetHandlerTable for the user
client (airportd), whose data is the request's own buffer of req_len bytes, and one in the *Legacy tables for the
BSD ioctl, which copies into a buffer of its own. Each passes its buffer to IO80211Controller::apple80211SkywalkRequest (station) or apple80211VirtualRequestIoctl
(AWDL and other virtual interfaces) as `data`. The driver's handler for that ioctl may touch only that buffer,
so tools/gen_ventura_ioctl.py needs its size. For every forwarding call this reads, from the handler's own code:
  zeroed      the stack buffer's zero-initialised extent (the structure Ventura declares)
  kalloc      the size in the handler's kalloc_type_view, or an immediate kalloc_data size
  copy        the copyin (set) or copyout (get) length into that buffer, when nothing else says
  reqlen      data is the request's own buffer (apple80211req::req_data), after the handler required req_len to
              be this size
  userptr     data is the request's own buffer with only a non-zero length check (as on Sonoma); the size then
              comes from the other path's buffer for the same ioctl
  reqfield    data points into the apple80211req itself (4 bytes)
  none        data is NULL
  frame       a stack buffer with no zeroing: the room between it and the saved registers (an upper bound)
  unknown     none of the above; the generator refuses to route these until the size is settled by hand
Nothing Apple-owned is copied: the output holds ioctl numbers, handler names and sizes only."""
import json, re, struct, subprocess, sys
from pathlib import Path

GET, SET = 0xc03069c9, 0x803069c8

def segments(raw):
    p, segs = 32, []
    for _ in range(struct.unpack_from('<I', raw, 16)[0]):
        cmd, size = struct.unpack_from('<II', raw, p)
        if cmd == 0x19:
            va, vs, fo, fs = struct.unpack_from('<QQQQ', raw, p + 24)
            segs.append((va, fo, fs))
        p += size
    return segs

def main():
    binary, kernel = Path(sys.argv[1]), Path(sys.argv[2])
    out = Path(sys.argv[3]) if len(sys.argv) > 3 else Path(__file__).with_name('ioctl-sizes-22H730.json')
    raw = binary.read_bytes(); segs = segments(raw)
    def off(v):
        for va, fo, fs in segs:
            if va <= v < va + fs: return fo + v - va
    def ptr(v): return v if v >> 40 == 0xffffff else (0xffffff8000100000 + (v & 0x3fffffff) if v else 0)
    names = {}
    for l in subprocess.run(['nm', str(binary)], capture_output=True, text=True, check=True).stdout.splitlines():
        m = re.match(r'([0-9a-f]{16}) \w (\S+)', l)
        if m: names.setdefault(m.group(2), int(m.group(1), 16))
    byaddr = {}
    for n, a in names.items(): byaddr.setdefault(a, n)
    kernel_names = {}
    for l in subprocess.run(['nm', str(kernel)], capture_output=True, text=True, check=True).stdout.splitlines():
        m = re.match(r'([0-9a-f]{16}) \w (_\w+)$', l)
        if m: kernel_names.setdefault(m.group(1), set()).add(m.group(2))
    def callee(l):
        m = re.match(r'callq\s+0x([0-9a-f]+)$', l)
        return kernel_names.get(m.group(1).rjust(16, '0'), set()) if m else set()
    dis = subprocess.run(['xcrun', 'llvm-objdump', '--macho', '-d', '--no-show-raw-insn', '--print-imm-hex', str(binary)],
                         capture_output=True, text=True, check=True).stdout
    # Keyed by address: some local functions share a name (two getWoWParameters, for one).
    body, cur, label = {}, None, None
    for l in dis.splitlines():
        m = re.match(r'^(__\S+):$', l)
        if m: label = m.group(1); cur = None; continue
        m = re.match(r'^([0-9a-f]{16}):\t(.*)$', l)
        if not m: continue
        if cur is None and label:
            cur = int(m.group(1), 16); body[cur] = (label, []); label = None
        if cur is not None: body[cur][1].append(m.group(2).split(' ## ')[0].strip())
    def view_size(sym):
        a = names.get(sym); o = off(a) if a else None
        return struct.unpack_from('<I', raw, o + 44)[0] if o is not None else None   # kalloc_type_view.kt_size

    def analyse(lines):
        regs, size_of, leas, cover, calls = {}, {}, {}, {}, []
        zero = set(); last_view = None; last_imm_edi = None; heap = None; pushes = [0]; req_len = [None]; spills = {}; len_regs = set()
        copies = []   # (kind, buffer reg/offset, length)
        width = {'q': 8, 'l': 4, 'w': 2, 'b': 1}
        for i, l in enumerate(lines):
            k = callee(l)
            m = re.match(r'xor[lq]\s+%(\w+), %(\w+)$', l)
            if m and m.group(1) == m.group(2):
                r = m.group(1); zero |= {r, 'r' + r[1:], 'e' + r[1:], r + 'd'}
            m = re.match(r'(?:xorps|pxor)\s+%(xmm\d+), %(xmm\d+)$', l)
            if m and m.group(1) == m.group(2): zero.add(m.group(1))
            m = re.match(r'mov([qlwb])\s+(?:%(\w+)|\$0x0), -0x([0-9a-f]+)\(%rbp\)$', l)
            if m and (m.group(2) is None or m.group(2) in zero):
                o = int(m.group(3), 16); cover[o] = max(cover.get(o, 0), width[m.group(1)])
            m = re.match(r'mov[au]p[sd]\s+%(xmm\d+), -0x([0-9a-f]+)\(%rbp\)$', l)
            if m and m.group(1) in zero: o = int(m.group(2), 16); cover[o] = max(cover.get(o, 0), 16)
            m = re.match(r'leaq\s+-0x([0-9a-f]+)\(%rbp\), %(\w+)$', l)
            if m: leas[m.group(2)] = ('stack', int(m.group(1), 16))
            m = re.match(r'leaq\s+(__ZZL\S*kalloc_type_view_\d+)\(%rip\), %rdi$', l)
            if m: last_view = view_size(m.group(1))
            m = re.match(r'movl\s+\$0x([0-9a-f]+), %(\w+)$', l)
            if m:
                regs[m.group(2)] = int(m.group(1), 16)
                if m.group(2) == 'edi': last_imm_edi = int(m.group(1), 16)
            if '_IOMallocTypeImpl' in k: heap = last_view
            elif k & {'_IOMallocZeroData', '_IOMallocData', '_IOMalloc', '_IOMallocZero'}: heap = last_imm_edi
            elif l.startswith('callq'): heap = None
            m = re.match(r'movq\s+%rax, %(\w+)$', l)
            if m and heap:
                leas[m.group(1)] = ('heap', heap)
            if heap: leas['rax'] = ('heap', heap)
            m = re.match(r'movq\s+%(\w+), (-0x[0-9a-f]+)\(%rbp\)$', l)   # spill of a tracked pointer
            if m and m.group(1) in leas: spills[m.group(2)] = leas[m.group(1)]
            m = re.match(r'movq\s+(-0x[0-9a-f]+)\(%rbp\), %(\w+)$', l)
            if m and m.group(1) in spills: leas[m.group(2)] = spills[m.group(1)]
            m = re.match(r'movq\s+%(\w+), %r8$', l)
            if m: leas['r8'] = leas.get(m.group(1), ('reg', m.group(1)))
            m = re.match(r'cmpl\s+\$0x([0-9a-f]+), 0x18\(%r\w+\)$', l)
            if m and int(m.group(1), 16): req_len[0] = int(m.group(1), 16)
            m = re.match(r'movl\s+0x18\(%rcx\), %(\w+)$', l)   # req_len into a register, compared below
            if m: len_regs.add(m.group(1))
            m = re.match(r'cmpl\s+\$0x([0-9a-f]+), %(\w+)$', l)
            if m and m.group(2) in len_regs and int(m.group(1), 16): req_len[0] = int(m.group(1), 16)
            m = re.match(r'movq\s+0x20\(%rcx\), %(\w+)$', l)
            if m: leas[m.group(1)] = ('userptr', None)
            if re.match(r'addq\s+\$0x14, %r8$', l): leas['r8'] = ('reqfield', 4)
            if re.match(r'xorl\s+%r8d, %r8d$', l): leas['r8'] = ('none', 0)
            if re.match(r'pushq\s+%r(bx|1[2-5])$', l): pushes[0] += 1
            is_bzero, is_memset = '_bzero' in k or '_bzero' in l, '_memset' in k or '_memset' in l
            if (is_bzero or is_memset) and 'rdi' in leas and leas['rdi'][0] == 'stack':
                n = regs.get('esi') if is_bzero else regs.get('edx')
                if n and n < 0x10000: cover[leas['rdi'][1]] = max(cover.get(leas['rdi'][1], 0), n)
            if 'copyIn' in l or 'copyOut' in l:
                n = regs.get('ecx') or regs.get('edx')
                tgt = leas.get('rdx' if 'copyIn' in l else 'rsi')
                copies.append(('in' if 'copyIn' in l else 'out', tgt, n))
            fwd = (l.startswith('callq\t*0xcb0(') or 'apple80211VirtualRequestIoctl' in l or
                   (l.startswith('jmpq\t*%rax') and i and lines[i - 1 - (lines[i - 1].startswith('popq'))].startswith('movq\t%r9, %rcx')
                    and any(x.startswith('movq\t0xcb0(%rax), %rax') for x in lines[max(0, i - 6):i])))
            if fwd:
                src = leas.get('r8')
                if src == ('userptr', None) and req_len[0]: src = ('reqlen', req_len[0])
                calls.append((regs.get('esi'), regs.get('edx'), src, dict(cover), list(copies), pushes[0]))
        return calls, copies

    R64 = {'eax': 'rax', 'ebx': 'rbx', 'ecx': 'rcx', 'edx': 'rdx', 'esi': 'rsi', 'edi': 'rdi'}
    R64.update({f'r{n}d': f'r{n}' for n in range(8, 16)})
    def imm(t): return -int(t[1:], 16) if t.startswith('-') else int(t, 16)

    def analyse_internal(lines):
        """IO80211PeerManager::ioctl_internal(ioctl_internal_req *) call sites. The request is
        {u32 request, u32 ioctl, void *data, u32 length}, built on the stack; length is often left unset, so the
        buffer's size is read the way the handler tables' are: how much of it the caller zeroes."""
        regs, stack, cover, sites, zero = {}, {}, {}, [], set()
        width = {'q': 8, 'l': 4, 'w': 2, 'b': 1}
        for l in lines:
            k = callee(l)
            m = re.match(r'(?:xorps|pxor)\s+%(xmm\d+), %(xmm\d+)$', l)
            if m and m.group(1) == m.group(2): zero.add(m.group(1)); continue
            m = re.match(r'mov(?:abs)?q\s+\$(-?0x[0-9a-f]+), %(\w+)$', l)
            if m: regs[m.group(2)] = ('const', imm(m.group(1)) & (2 ** 64 - 1)); continue
            m = re.match(r'movl\s+\$(0x[0-9a-f]+), %(\w+)$', l)
            if m: regs[R64.get(m.group(2), m.group(2))] = ('const', int(m.group(1), 16)); continue
            m = re.match(r'xorl\s+%(\w+), %(\w+)$', l)
            if m and m.group(1) == m.group(2): regs[R64.get(m.group(1), m.group(1))] = ('const', 0); continue
            m = re.match(r'leaq\s+(-0x[0-9a-f]+)\(%rbp\), %(\w+)$', l)
            if m: regs[m.group(2)] = ('stack', -imm(m.group(1))); continue
            m = re.match(r'leaq\s+(-?0x[0-9a-f]+)\(%(\w+)\), %(\w+)$', l)
            if m and regs.get(m.group(2), ('',))[0] == 'stack':
                regs[m.group(3)] = ('stack', regs[m.group(2)][1] - imm(m.group(1))); continue
            m = re.match(r'mov[lq]\s+%(\w+), %(\w+)$', l)
            if m and not m.group(1).startswith('xmm'):
                regs[R64.get(m.group(2), m.group(2))] = regs.get(R64.get(m.group(1), m.group(1)), ('unk',)); continue
            m = re.match(r'(mov[qlwb]|mov[au]p[sd])\s+(\$-?0x[0-9a-f]+|%\w+), (-?0x[0-9a-f]+)?\(%(\w+)\)$', l)
            if m:
                base, disp = m.group(4), imm(m.group(3)) if m.group(3) else 0
                off_ = -disp if base == 'rbp' else (regs[base][1] - disp if regs.get(base, ('',))[0] == 'stack' else None)
                if off_ is None: continue
                src = m.group(2)
                if src.startswith('$'): v = ('const', imm(src[1:]) & (2 ** 64 - 1))
                elif src[1:].startswith('xmm'): v = ('const', 0) if src[1:] in zero else ('unk',)
                else: v = regs.get(R64.get(src[1:], src[1:]), ('unk',))
                w = 16 if m.group(1).startswith('movap') or m.group(1).startswith('movup') else width[m.group(1)[3]]
                stack[(off_, w)] = v
                if v == ('const', 0): cover[off_] = max(cover.get(off_, 0), w)
                continue
            if ('_bzero' in k or '_memset' in k) and regs.get('rdi', ('',))[0] == 'stack':
                n = regs.get('rsi' if '_bzero' in k else 'rdx', ('',))
                if n[0] == 'const' and 0 < n[1] < 0x10000:
                    o_ = regs['rdi'][1]; cover[o_] = max(cover.get(o_, 0), n[1])
            if l.startswith('callq') and 'ioctl_internalEP18ioctl_internal_req' in l:
                r = regs.get('rsi', ('',))
                if r[0] == 'stack':
                    R_ = r[1]; req = ioc = None
                    hdr = stack.get((R_, 8))
                    if hdr and hdr[0] == 'const': req, ioc = hdr[1] & 0xffffffff, hdr[1] >> 32
                    lo, hi = stack.get((R_, 4)), stack.get((R_ - 4, 4))
                    if lo and lo[0] == 'const': req = lo[1]
                    if hi and hi[0] == 'const': ioc = hi[1]
                    sites.append((req, ioc, stack.get((R_ - 8, 8)), dict(cover)))
            if l.startswith('callq'):
                for r_ in ('rax', 'rcx', 'rdx', 'rsi', 'rdi', 'r8', 'r9', 'r10', 'r11'): regs.pop(r_, None)
        return sites

    def extent(cover, x):
        pos = x
        while True:
            step = cover.get(pos) or next((cover[o] - (o - pos) for o in cover if o > pos > o - cover[o]), 0)
            if not step: break
            pos -= step
        return x - pos if pos != x else None

    result = {'_source': 'Ventura 13.7.8 22H730 IO80211Family (installer kernel collection), measured by '
                         'tools/abi/ventura_ioctl_sizes.py', 'get': {}, 'set': {}}
    for table, d in (('_gGetHandlerTable', 'get'), ('_gSetHandlerTable', 'set'),
                     ('_gGetHandlerTableLegacy', 'get'), ('_gSetHandlerTableLegacy', 'set')):
        o = off(names[table]); count = struct.unpack_from('<I', raw, off(names[table + 'Count']))[0]
        for i in range(count):
            v = ptr(struct.unpack_from('<Q', raw, o + 8 * i)[0])
            if v not in body: continue
            name, lines = body[v]
            handler = re.sub(r'^__ZL\d+', '', name.split('P17IO80211')[0])
            calls, copies = analyse(lines)
            for esi, edx, src, cover, cps, npush in calls:
                if esi not in (GET, SET) or edx is None: continue
                dd = 'get' if esi == GET else 'set'
                kind, size = 'unknown', None
                if src and src[0] == 'stack':
                    z = extent(cover, src[1])
                    if z: kind, size = 'zeroed', z
                    else:
                        c = [n for k, t, n in copies if t == src and n and k == ('out' if dd == 'get' else 'in')]
                        if c: kind, size = 'copy', max(c)
                        elif src[1] > 8 * npush: kind, size = 'frame', src[1] - 8 * npush
                elif src and src[0] == 'heap': kind, size = 'kalloc', src[1]
                elif src and src[0] in ('userptr', 'reqlen', 'reqfield', 'none'): kind, size = src
                if src and src[0] == 'reg' and not size:
                    c = [n for k, t, n in copies if n and k == ('out' if dd == 'get' else 'in')]
                    if c: kind, size = 'copy', max(c)
                key = str(edx); prev = result[dd].get(key)
                entry = dict(handler=handler, kind=kind, size=size)
                path = 'legacy' if table.endswith('Legacy') else 'client'
                # Several handlers can forward one ioctl, on two paths: the driver must fit the smallest buffer,
                # and an unknown one anywhere stays unknown.
                if not prev: result[dd][key] = dict(entry, paths={path: entry})
                else:
                    prev['paths'].setdefault(path, entry)
                    if prev['kind'] == 'unknown': continue
                    if kind == 'unknown' or prev['kind'] == 'userptr' or \
                            (size is not None and kind != 'userptr' and (prev['size'] is None or size < prev['size'])):
                        prev.update(entry)
    # AWDL and the other peer managers: requests built inside IO80211Family, sent by
    # IO80211PeerManager::ioctl_internal to the controller's apple80211VirtualRequest.
    result['internal'] = {'get': {}, 'set': {}}
    for name, lines in body.values():
        if not any('ioctl_internalEP18ioctl_internal_req' in l for l in lines) or 'ioctl_internal' in name: continue
        m = re.match(r'__ZN(\d+)', name)
        if m:
            n = int(m.group(1)); rest = name[m.end():]; cls = rest[:n]
            m2 = re.match(r'(\d+)', rest[n:])
            caller = cls + '::' + rest[n + m2.end():n + m2.end() + int(m2.group(1))] if m2 else name
        else:
            caller = name
        for req, ioc, data, cover in analyse_internal(lines):
            if req not in (GET, SET) or ioc is None: continue
            dd = 'get' if req == GET else 'set'
            kind, size = 'unknown', None
            if data and data[0] == 'stack':
                z = extent(cover, data[1])
                if z: kind, size = 'zeroed', z
            entry = dict(caller=caller, kind=kind, size=size)
            slot = result['internal'][dd].setdefault(str(ioc), dict(kind=kind, size=size, callers=[]))
            slot['callers'].append(entry)
            if slot['kind'] == 'unknown': continue
            if kind == 'unknown' or (size is not None and (slot['size'] is None or size < slot['size'])):
                slot['kind'], slot['size'] = kind, size
    for d in ('get', 'set'):
        result[d] = dict(sorted(result[d].items(), key=lambda kv: int(kv[0])))
        result['internal'][d] = dict(sorted(result['internal'][d].items(), key=lambda kv: int(kv[0])))
    out.write_text(json.dumps(result, indent=1) + '\n')
    from collections import Counter
    for d in ('get', 'set'):
        print(d, len(result[d]), dict(Counter(e['kind'] for e in result[d].values())))
        for k, e in result[d].items():
            if e['kind'] == 'unknown': print('   unknown', d, k, e['handler'])
        print('internal', d, len(result['internal'][d]), dict(Counter(e['kind'] for e in result['internal'][d].values())))

main()
