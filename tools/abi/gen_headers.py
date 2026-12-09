#!/usr/bin/env python3
"""Generate IO80211/IOSkywalk headers whose virtual tables and instance sizes match a native macOS build.

Usage: gen_headers.py <native-vtables.json> <template dir> <out dir> [--extras=file] File:Class:Parent:Size[:field=offset,...] [...]

Every slot of the dump carries the mangled name of the method Apple's binary puts there, so slot order and
parameter types come from the binary itself. For each class:
  - a slot the class overrides from its parent is declared with its real type (an override has to be declared,
    or the driver's subclass would inherit the grandparent's method and skip Apple's);
  - a new slot whose method the driver names somewhere is declared with its real type;
  - any other new slot is a placeholder bound to Apple's exact symbol, `_abi_<offset>` with __asm__, as the
    macOS26 headers do, so no type has to be guessed for methods the driver never touches.
Return types are not in a mangled name. They come from the template header's declaration of the same method,
then from any header in include/Airport or the SDK; a typed method none of them knows is an error.
The template (the macOS26 header of the same name) supplies everything outside the class: includes, forward
declarations, helper structs, and the class's non-virtual members. Its class body is replaced.
Checks: tools/abi/audit_vtable.py, and the build's undefined-symbol check against the target kernel's exports."""
import json, re, subprocess, sys
from pathlib import Path

R = Path(__file__).resolve().parents[2]
tables = json.loads(Path(sys.argv[1]).read_text())
tmpl, out = Path(sys.argv[2]), Path(sys.argv[3]); out.mkdir(parents=True, exist_ok=True)
args = sys.argv[4:]
extras = {}; known_ret = {}
if args and args[0].startswith('--extras='):
    for l in Path(args.pop(0).split('=', 1)[1]).read_text().splitlines():
        if l.strip() and not l.startswith('#'):
            c, d = l.split('|', 1)
            if c.startswith('@'): known_ret[c[1:]] = d.strip()   # @method|return type, decoded from the binary
            else: extras.setdefault(c, []).append(d)
jobs = [a.split(':') for a in args]

def demangle(names):
    r = subprocess.run(['c++filt', '-_'], input='\n'.join(names), capture_output=True, text=True, check=True)
    return r.stdout.splitlines()

VDECL = re.compile(r'virtual\s+([^;{}()]+?)\s*\b([A-Za-z_]\w*)\s*\(')
def returns(text):
    d = {}
    for m in VDECL.finditer(text):
        ret = re.sub(r'\s+', ' ', m.group(1)).strip()
        if ret and m.group(2) != 'operator' and not m.group(2).startswith('_abi'): d.setdefault(m.group(2), ret)
    return d
known = {}
top = sorted((R / 'include/Airport').glob('*.h'))
for h in top + sorted((R / 'include/Airport').rglob('*.h')) + sorted((R / 'MacKernelSDK/Headers').rglob('*.h')):
    if 'macOS13' in h.parts: continue
    for k, v in returns(h.read_text(errors='replace')).items(): known.setdefault(k, v)

# Identifiers the driver uses (compiled sources and project headers, comments removed): such a method gets a typed declaration.
used = set()
srcs = [R / l.strip() for l in (R / 'tools/sources.txt').read_text().splitlines() if l.strip() and not l.startswith('#')]
srcs += [f for d in ('ForbiddenItlwm', 'include', 'itlwm', 'itl80211') for f in (R / d).rglob('*') if f.suffix in ('.hpp', '.h') and 'Airport' not in f.parts]
for f in srcs:
    if not f.exists(): continue
    t = re.sub(r'/\*.*?\*/', ' ', f.read_text(errors='replace'), flags=re.S)
    t = re.sub(r'//[^\n]*', ' ', t)
    used |= set(re.findall(r'\b[A-Za-z_]\w*\b', t))

# Type names any header declares or defines; a typed declaration that names another one gets a forward declaration.
declared = set()
for h in sorted((R / 'include').rglob('*.h*')) + sorted((R / 'MacKernelSDK/Headers').rglob('*.h')):
    if {'macOS13', 'macOS14', 'macOS15', 'macOS26'} & set(h.parts): continue   # version folders this target doesn't see
    t = h.read_text(errors='replace')
    declared |= set(re.findall(r'\b(?:struct|class|enum|union)\s+([A-Za-z_]\w*)', t))
    declared |= set(re.findall(r'\}\s*([A-Za-z_]\w*)\s*;', t))
    declared |= set(re.findall(r'typedef[^;{]*?\b([A-Za-z_]\w*)\s*;', t))
BUILTIN = {'bool','char','short','int','long','unsigned','signed','void','float','double','const','UInt32','UInt64','UInt','SInt32','UInt8','UInt16'}

def split_sig(d):
    m = re.match(r'^(?:[\w:]+::)?(~?\w+)\((.*)\)( const)?$', d)
    if not m: raise SystemExit('cannot parse ' + d)
    return m.group(1), m.group(2), bool(m.group(3))

def params(args):
    if args in ('', 'void'): return ''
    return args.replace('unsigned long long', 'UInt64').replace('unsigned int', 'UInt32')

def class_span(text, cls):
    m = re.search(r'^class %s\s*:\s*public\s+\w+\s*\{' % cls, text, re.M)
    if not m: raise SystemExit(f'{cls} not in template')
    end = text.index('\n};', m.end()) + 3
    while True:   # the template's size and offset asserts for this class go with the body
        sa = re.match(r'\s*static_assert\((sizeof\(|__offsetof\()%s\b[^\n]*\n' % cls, text[end:])
        if not sa: break
        end += sa.end()
    return m.start(), end

parents = {j[1]: j[2] for j in jobs}
def descendants(cls):
    # Nearest first: the classes of this run whose parent chain reaches cls.
    out = []
    for c in parents:
        p, d = parents.get(c), 1
        while p and p != cls: p, d = parents.get(p), d + 1
        if p == cls: out.append((d, c))
    return [c for _, c in sorted(out)]

def pure_name(cls, i):
    for other in (tables[c] for c in descendants(cls)):
        if len(other['entries']) > i and other['entries'][i]['symbols'][0] != '___cxa_pure_virtual':
            o = other['entries'][i]['symbols'][0]; m = re.match(r'^__ZN(K?)(\d+)', o)
            if m: return '__ZN' + m.group(1) + f'{len(cls)}{cls}' + o[len(m.group(0)) + int(m.group(2)):]
    raise SystemExit(f'{cls} slot {i}: pure virtual with no concrete table')

chain = {}   # class -> {slot: placeholder name}, inherited down the class chain only
for job in jobs:
    fname, cls, parent, size = job[:4]
    fields = [f.split('=') for f in job[4].split(',')] if len(job) > 4 else []
    placeholders = dict(chain.get(parent, {})); chain[cls] = placeholders
    text = (tmpl / fname).read_text()
    a, b = class_span(text, cls)
    body = text[a:b]
    local = returns(body)
    # Non-virtual members of the template class (helpers the driver calls), kept as they are.
    keep = [l for l in body.split('\n')[1:] if re.match(r'^\s+[A-Za-z_][^;]*\([^;]*\)\s*(const)?\s*;', l)
            and 'virtual' not in l and 'OSDeclare' not in l and '_layout' not in l and 'static_assert' not in l]
    # Nested types the driver names (RegistrationInfo, ExpansionData) and the fields given on the command line.
    types = [l for l in body.split('\n') if re.match(r'^\s+struct \w+', l)]
    fdecl = {n: next(l for l in body.split('\n') if re.search(r'\b%s;' % n, l)) for n, _ in fields}
    e = tables[cls]['entries']; pe = tables[parent]['entries']
    syms = [x['symbols'][0] for x in e]
    pure = {i for i, s in enumerate(syms) if s == '___cxa_pure_virtual'}
    for i in pure: syms[i] = pure_name(cls, i)
    dem = demangle(syms)
    decl = []
    for i, (s, d) in enumerate(zip(syms, dem)):
        own = re.match(r'^__ZNK?%d%s' % (len(cls), cls), s)
        if i < len(pe):
            if s == pe[i]['symbols'][0] or not own or re.search(r'D[012]Ev$|getMetaClassEv$', s): continue
            kind = 'override'
        else:
            if not own: raise SystemExit(f'{cls} slot {i} is new but holds {s}')
            kind = 'new'
        name, args, const = split_sig(d)
        off = f'{i * 8:04x}'
        if kind == 'override' and i in placeholders:
            decl.append(f'private: virtual void {placeholders[i]}() APPLE_KEXT_OVERRIDE __asm__("{s}"); public:'); continue
        if kind == 'new' and (name not in used or name.startswith('_RESERVED')):
            placeholders[i] = f'_abi_{off}'
            decl.append(f'private: virtual void _abi_{off}() __asm__("{s}"); public:'); continue
        ret = known_ret.get(name) or known.get(name) or local.get(name)
        # apple80211 ioctl handlers (getFOO_BAR / setFOO_BAR) all return IOReturn.
        if ret is None and re.match(r'^(get|set)[A-Z0-9_]+$', name): ret = 'IOReturn'
        if ret is None: raise SystemExit(f'{cls}::{name} (slot {i:#x}): return type unknown; add it to a header')
        tail = (' const' if const else '') + (' APPLE_KEXT_OVERRIDE' if kind == 'override' else '') + (' = 0' if i in pure else '')
        decl.append(f'    virtual {ret} {name}({params(args)}){tail};   // {off}')
    fwd = sorted({w for l in decl if not l.startswith('private:') for w in re.findall(r'\b[A-Za-z_]\w*\b', l.split('(', 1)[1].rsplit(')', 1)[0])}
                 - declared - BUILTIN)
    new = [f'struct {w};' for w in fwd] + [f'class {cls} : public {parent} {{', f'    OSDeclareAbstractStructors({cls})', '', 'public:', *types, *decl]
    at = f'sizeof({parent})'; asserts = []
    for k, (n, o) in enumerate(fields):
        new += [f'private: uint8_t _layout{k}[{o} - {at}];', 'public:', fdecl[n]]
        ftype = re.match(r'^\s*(.+?)\s*\b%s;' % n, fdecl[n]).group(1)
        at = f'{o} + sizeof({ftype})'
        asserts.append(f'static_assert(__offsetof({cls}, {n}) == {o}, "Ventura 22H730 ABI offset");')
    new += [f'private: uint8_t _layout[{size} - ({at})];', 'public:', *keep, *extras.get(cls, []), '};',
            f'static_assert(sizeof({cls}) == {size}, "Ventura 22H730 ABI size");', *asserts, '']
    text = text[:a] + '\n'.join(new) + text[b:]
    text = text.replace('WCL ABI size', 'Ventura 22H730 ABI size')
    (out / fname).write_text('// Generated by tools/abi/gen_headers.py from the macOS 13.7.8 (22H730) tables; macOS26/' + fname + ' as template.\n' + text)
    print(fname, cls, len(e), 'slots,', sum('virtual' in l and '_abi_' not in l for l in decl), 'typed,', sum('_abi_' in l for l in decl), 'placeholders')
