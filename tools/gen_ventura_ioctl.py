#!/usr/bin/env python3
"""Generate ForbiddenItlwm/AirportVenturaIOCTL.cpp, the Ventura (22H730) ioctl dispatcher.

Run it after adding, removing or renaming a get<NAME>/set<NAME> handler (python3 tools/gen_ventura_ioctl.py). A
build for any other macOS version never compiles the output.

How Ventura reaches the driver. On Sonoma and later IO80211Family calls one virtual method per station ioctl
(IO80211InfraProtocol::getSSID and so on), and the driver overrides those. Ventura's IO80211Family has no such
methods: its handlers call IO80211Controller::apple80211SkywalkRequest(request, ioctl, interface, data), with
request 0xc03069c9 for a get and 0x803069c8 for a set and data pointing at a buffer of the structure Ventura
declares. This file routes each ioctl to the driver's handler of the same name, so Ventura reaches the same code
the other versions reach, and a new handler is picked up by rerunning this script.

Buffer safety. tools/abi/ioctl-sizes-22H730.json (from tools/abi/ventura_ioctl_sizes.py) holds, for every ioctl
Ventura forwards, the smallest buffer it passes. The generated code compares that with sizeof() of the driver's
structure at compile time: a structure that fits gets Ventura's buffer itself, a larger one a zeroed copy of which
only Ventura's bytes go back. A driver handler can't reach past Ventura's buffer, whatever it's changed to later.
Ioctls Ventura never forwards get no case. Station handlers live in AirportItlwmSkywalkInterface; the controller's
own (POWER, CARD_CAPABILITIES, versions, COUNTRY_CODE, GET_DEBUG_INFO) in AirportItlwm, and win, as on Sonoma.
Ioctl numbers come from Ventura's own name table (tools/abi/ioctl-names-22H730.json).

AirDrop. The same handler-table requests can name the AWDL interface (awdl0): those go to ItlAWDLInterface's
handler of the same name, with the same size rule. IO80211Family's own AWDL code (IO80211AWDLPeerManager and the
other peer managers) instead sends IO80211PeerManager::ioctl_internal requests, which Ventura delivers to
IO80211Controller::apple80211VirtualRequest with the AWDL interface (OFFLOAD_BEACONS and SOFTAP_TRIGGER_CSA go to
apple80211SkywalkRequest with the station interface). Sonoma's apple80211RouteInternal handles the same requests
through gInternalGet/SetHandlerTable: the AWDL interface's handler, else the controller's (CARD_CAPABILITIES), else
unsupported. This file does the same. Those buffers are filled by the same callers as on Sonoma, with the same
stack layout (checked per call site, see docs/VENTURA.md), and Sonoma hands them to the driver as they are, so the
internal route does too; the "internal" part of the sizes file lists the ioctls Ventura sends, and only those get
a case."""
import json, re
from pathlib import Path

R = Path(__file__).resolve().parents[1]
ioc = json.loads((R / 'tools/abi/ioctl-names-22H730.json').read_text())
for m in re.finditer(r'#define\s+APPLE80211_IOC_(\w+)\s+(\d+)\b', (R / 'include/Airport/apple80211_ioctl.h').read_text()):
    if m.group(1) in ioc and ioc[m.group(1)] != int(m.group(2)):
        raise SystemExit(f'APPLE80211_IOC_{m.group(1)} is {m.group(2)} in the header but {ioc[m.group(1)]} on Ventura')
sizes = json.loads((R / 'tools/abi/ioctl-sizes-22H730.json').read_text())

def handlers(path, params):
    text = re.sub(r'//[^\n]*', '', (R / path).read_text())
    found = {}
    for m in re.finditer(r'(?:virtual\s+)?IOReturn\s+((get|set)([A-Z0-9_]+))\s*\(([^)]*)\)', text):
        args = [a.strip() for a in m.group(4).split(',') if a.strip()]
        if len(args) != params: continue
        t = args[-1] if args[-1].endswith('*') else re.sub(r'\s*\b\w+$', '', args[-1])
        t = re.sub(r'^(struct\s+)', '', t).replace(' ', '')
        if not t.endswith('*'): continue
        found[m.group(1)] = (m.group(2), m.group(3), t[:-1])
    return found

sta = handlers('ForbiddenItlwm/AirportItlwmSkywalkInterface.hpp', 1)
ctl = handlers('ForbiddenItlwm/AirportItlwmV2.hpp', 2)
awdl = handlers('ForbiddenItlwm/AirportAWDLInterface.hpp', 1)

def collect(tables, sized):
    """Cases for one route: the first table with a handler wins; sized maps an ioctl to its buffer entry."""
    cases, skipped = {'get': [], 'set': []}, []
    for table, owner in tables:
        for name, (d, ioctl, t) in sorted(table.items()):
            if ioctl not in ioc or any(c[1] == ioctl for c in cases[d]): continue
            size = sized[d].get(str(ioc[ioctl]))
            if not size: skipped.append(name); continue        # Ventura never sends it this way
            cases[d].append((ioc[ioctl], ioctl, owner, name, t, size))
    return cases, skipped

cases, skipped = collect(((ctl, 'ctl'), (sta, 'sta')), sizes)
awdl_cases, _ = collect(((ctl, 'ctl'), (awdl, 'awdl')), sizes)
# Internal requests: Sonoma's order, the AWDL interface's handler first, then the controller's.
direct = {d: {k: dict(kind='direct', size=None) for k in sizes['internal'][d]} for d in ('get', 'set')}
internal_cases, _ = collect(((awdl, 'awdl'), (ctl, 'ctl')), direct)

out = ['// Generated by tools/gen_ventura_ioctl.py from the driver\'s handlers and tools/abi/ioctl-sizes-22H730.json.',
       '// Do not edit; rerun the generator. Ventura 13.7.8 (22H730) only: see the generator for how it works.',
       '#include "AirportItlwmV2.hpp"', '#include "AirportItlwmSkywalkInterface.hpp"', '#include "AirportAWDLInterface.hpp"', '',
       '#ifdef ITL_VENTURA', '',
       'static constexpr UInt kVenturaGet = 0xc03069c9;   // SIOCGA80211, as IO80211Family 1200.13 passes it',
       'static constexpr UInt kVenturaSet = 0x803069c8;   // SIOCSA80211', '',
       'namespace {',
       '// sizeof(T), or 0 for a structure the driver never defines (its handler then can\'t look inside).',
       'template<class T, class = void> struct ItlVenturaSize { static constexpr size_t value = 0; };',
       'template<class T> struct ItlVenturaSize<T, decltype(void(sizeof(T)))> { static constexpr size_t value = sizeof(T); };',
       '',
       '// Ventura owns `available` bytes at data. A driver structure that fits gets that buffer; a larger one gets a',
       '// zeroed copy holding Ventura\'s bytes, and only those go back (for a get).',
       'template<class T, size_t available, bool fits = (ItlVenturaSize<T>::value <= available)>',
       'struct ItlVenturaArg {',
       '    template<class F> static IOReturn call(void *data, bool, F f) { return f(reinterpret_cast<T *>(data)); }',
       '};',
       'template<class T, size_t available>',
       'struct ItlVenturaArg<T, available, false> {',
       '    template<class F> static IOReturn call(void *data, bool get, F f) {',
       '        T *copy = reinterpret_cast<T *>(IOMallocZero(sizeof(T)));',
       '        if (!copy)',
       '            return kIOReturnNoMemory;',
       '        memcpy(copy, data, available);',
       '        const IOReturn result = f(copy);',
       '        if (get)',
       '            memcpy(data, copy, available);',
       '        IOFree(copy, sizeof(T));',
       '        return result;',
       '    }',
       '};',
       '}', '',
       ]

OWNER = {'ctl': '{name}(interface, {arg})', 'sta': 'sta->{name}({arg})', 'awdl': 'awdl->{name}({arg})'}

def emit(cases, indent):
    pad = ' ' * indent
    for d in ('get', 'set'):
        out.append(f'{pad}if ({"get" if d == "get" else "!get"}) {{')
        out.append(f'{pad}    switch (cmd) {{')
        for num, ioctl, owner, name, t, size in sorted(cases[d]):
            call = OWNER[owner]
            if size['kind'] == 'direct':
                out.append(f'{pad}        case {num}:   // APPLE80211_IOC_{ioctl}; Sonoma-identical caller buffer')
                out.append(f'{pad}            return {call.format(name=name, arg=f"reinterpret_cast<{t} *>(data)")};')
                continue
            out.append(f'{pad}        case {num}:   // APPLE80211_IOC_{ioctl}; Ventura passes {size["kind"]}, {size["size"]} bytes')
            if size['kind'] == 'none' or t == 'void':
                out.append(f'{pad}            return {call.format(name=name, arg=f"reinterpret_cast<{t} *>(data)")};')
                continue
            out.append(f'{pad}            if (!data) return kIOReturnBadArgument;')
            out.append(f'{pad}            return ItlVenturaArg<{t}, {size["size"]}>::call(data, get, [&]({t} *p) {{ return {call.format(name=name, arg="p")}; }});')
        out.append(f'{pad}        default:')
        out.append(f'{pad}            return kIOReturnUnsupported;')
        out.append(f'{pad}    }}')
        out.append(f'{pad}}}')

out += ['SInt32 AirportItlwm::itlVenturaStationRequest(UInt request, int cmd, IO80211SkywalkInterface *interface, void *data)',
        '{',
        '    const bool get = request == kVenturaGet;',
        '    if (!interface || (!get && request != kVenturaSet))',
        '        return kIOReturnUnsupported;',
        '    // The driver\'s own station interface.',
        '    if (fNetIf && interface == static_cast<IO80211SkywalkInterface *>(fNetIf)) {',
        '        AirportItlwmSkywalkInterface *sta = static_cast<AirportItlwmSkywalkInterface *>(fNetIf);',
        '        (void)sta;']
emit(cases, 8)
out += ['    }',
        '    // The driver\'s AWDL interface (awdl0), only once AirDrop is allowed on this build.',
        '    if (awdlInterfaceTest && fAWDLInterface && interface == static_cast<IO80211SkywalkInterface *>(fAWDLInterface)) {',
        '        ItlAWDLInterface *awdl = static_cast<ItlAWDLInterface *>(fAWDLInterface);',
        '        (void)awdl;']
emit(awdl_cases, 8)
out += ['    }',
        '    return kIOReturnUnsupported;', '}', '',
        'SInt32 AirportItlwm::itlVenturaVirtualRequest(UInt request, int cmd, IO80211VirtualInterface *vif, void *data)',
        '{',
        '    const bool get = request == kVenturaGet;',
        '    if (!awdlInterfaceTest || !fAWDLInterface || vif != fAWDLInterface || (!get && request != kVenturaSet))',
        '        return kIOReturnUnsupported;',
        '    IO80211SkywalkInterface *interface = vif;',
        '    ItlAWDLInterface *awdl = static_cast<ItlAWDLInterface *>(fAWDLInterface);',
        '    (void)interface; (void)awdl;']
emit(internal_cases, 4)
out += ['    return kIOReturnUnsupported;', '}', '', '#endif', '']
(R / 'ForbiddenItlwm/AirportVenturaIOCTL.cpp').write_text('\n'.join(out))
print('station get', len(cases['get']), 'set', len(cases['set']), '| awdl0 get', len(awdl_cases['get']), 'set', len(awdl_cases['set']),
      '| internal get', len(internal_cases['get']), 'set', len(internal_cases['set']), '| station handlers Ventura never forwards:', len(skipped))
