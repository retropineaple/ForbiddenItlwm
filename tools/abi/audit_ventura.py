"""Check every virtual slot of the Ventura build's three driver classes against 22H730's native tables.

Usage: python3 tools/abi/audit_ventura.py <build>/obj [tools/abi/native-vtables-22H730.json]
  AirportItlwm                  against IO80211Controller        (458 slots)
  AirportItlwmSkywalkInterface  against IO80211InfraInterface    (443 slots)
  ItlAWDLInterface              against IO80211VirtualInterface  (640 slots)
A slot passes when it holds the native function, or the driver's override of the same method and signature
(compared demangled, since the mangled names compress the class name differently). Exits 1 on any mismatch.
The Sonoma-and-later targets use audit_vtable.py instead."""
import json, re, struct, subprocess, sys
from pathlib import Path
obj_dir = Path(sys.argv[1])
tables = json.loads((Path(sys.argv[2]) if len(sys.argv) > 2 else Path(__file__).parent / 'native-vtables-22H730.json').read_text())
pairs = [('AirportItlwm', 'IO80211Controller', 'AirportItlwmV2-'),
         ('AirportItlwmSkywalkInterface', 'IO80211InfraInterface', 'AirportItlwmSkywalkInterface-'),
         ('ItlAWDLInterface', 'IO80211VirtualInterface', 'AirportItlwmV2-')]

def load(path):
    raw = path.read_bytes(); sections = []; p = 32
    for _ in range(struct.unpack_from('<I', raw, 16)[0]):
        cmd, size = struct.unpack_from('<II', raw, p)
        if cmd == 0x19:
            for i in range(struct.unpack_from('<I', raw, p + 64)[0]):
                q = p + 72 + i * 80
                addr, length, offset, align, reloff, nreloc = struct.unpack_from('<QQIIII', raw, q + 32)
                sections.append(dict(addr=addr, offset=offset, reloff=reloff, nreloc=nreloc))
        if cmd == 2: so, n, st, sz = struct.unpack_from('<IIII', raw, p + 8)
        p += size
    syms = []
    for i in range(n):
        si, nt, sec, desc, value = struct.unpack_from('<IBBHQ', raw, so + i * 16)
        syms.append(dict(name=raw[st + si:raw.find(b'\0', st + si)].decode(), value=value, section=sec))
    return raw, sections, syms

def demangled(name):
    out = subprocess.run(['xcrun', 'c++filt', '-_', name], capture_output=True, text=True).stdout.strip()
    return re.sub(r'^.*?::(?=[^:]+\()', '', out)   # drop the class: "probe(IOService*, int*)"

def strip(name, cls):
    m = re.match(r'__ZN(K?)%d%s(.*)$' % (len(cls), cls), name)
    return (m.group(1), m.group(2)) if m else None

bad_total = 0
for cls, parent, prefix in pairs:
    path = next(obj_dir.glob(prefix + '*.o'))
    raw, sections, syms = load(path)
    vt = next(s for s in syms if s['name'] == '__ZTV%d%s' % (len(cls), cls))
    sec = sections[vt['section'] - 1]
    rel = {}
    for i in range(sec['nreloc']):
        addr, info = struct.unpack_from('<II', raw, sec['reloff'] + i * 8)
        if (info >> 27) & 1: rel[addr] = syms[info & 0xffffff]['name']
        else:
            v = struct.unpack_from('<Q', raw, sec['offset'] + addr)[0]
            c = [s['name'] for s in syms if s['section'] and s['value'] == v]
            rel[addr] = c[0] if c else hex(v)
    native = tables[parent]['entries']
    bad = []
    for e in native:
        want = e['symbols'][0] if e['symbols'] else None
        got = rel.get(vt['value'] - sec['addr'] + 16 + e['slot'])
        if got == want: continue
        if want == '___cxa_pure_virtual' and got and strip(got, cls): continue
        w = None
        for s in e['symbols'] or []:
            m = re.match(r'__ZN(K?)\d+(?:IO80211\w+?|IOSkywalk\w+?|IOService|IOEthernetController|IONetworkController|OSObject|IORegistryEntry)(\d.*)$', s)
            if m: w = (m.group(1), m.group(2))
        g = strip(got, cls) if got else None
        if w and g and w == g: continue
        if got and want and demangled(got) == demangled(want): continue
        # destructor slots and getMetaClass name the subclass
        if e['slot'] in (0, 8, 0x38) and g: continue
        bad.append((hex(e['slot']), want, got))
    print(f'{cls} vs {parent}: {len(native)} slots, {len(bad)} mismatched')
    for b in bad[:40]: print('   ', b)
    bad_total += len(bad)
sys.exit(1 if bad_total else 0)
