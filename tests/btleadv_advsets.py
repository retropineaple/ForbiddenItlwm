#!/usr/bin/env python3
"""Check BTLEAdvFixup's advertisingSets pattern against a real bluetoothd.

Default: the Tahoe window against this Mac's /usr/sbin/bluetoothd.
  --target sequoia --binary <path>   the Sequoia window against a 15.7.3 to 15.8.3 bluetoothd
  --target sonoma --binary <path>    the Sonoma window against a 14.8.7 to 14.8.9 bluetoothd
  --target ventura --binary <path>   the Ventura window against a 13.7.8 (22H730) bluetoothd
The binary can be the universal file or its x86_64 slice.

The window ends in "test r14d,r14d; je" ("test ebx,ebx; je" on Ventura), the branch that returns 0 advertising sets for chipset 0. This
checks the window matches exactly once, sits in one page (each page is patched on its own), and that the
patch turns only that je into two nops. It doesn't show the controller then accepts the toggle.
"""
import argparse,re
from pathlib import Path
root=Path(__file__).resolve().parents[1]
parser=argparse.ArgumentParser()
parser.add_argument('--target',choices=('tahoe','sequoia','sonoma','ventura'),default='tahoe')
parser.add_argument('--binary',type=Path,default=Path('/usr/sbin/bluetoothd'))
args=parser.parse_args()
whole=(root/'BTLEAdvFixup/BTLEAdvPatches.hpp').read_text()
body=whole.split('#if !defined(BTLEADV_SEQUOIA) && !defined(BTLEADV_SONOMA) && !defined(BTLEADV_VENTURA)',1)[1]
tahoe,rest=body.split('\n#elif defined(BTLEADV_SEQUOIA)\n',1)
sequoia,rest=rest.split('\n#elif defined(BTLEADV_VENTURA)\n',1)
ventura,sonoma=rest.split('\n#else\n',1)
sonoma=sonoma.split('\n#endif',1)[0]
sources={'tahoe':tahoe,'sequoia':sequoia,'sonoma':sonoma,'ventura':ventura}
def table(source,name):
    found=re.search(r'%s\[\] = \{(.*?)\};'%name,source,re.S)
    assert found,name
    return bytes(int(x,16) for x in re.findall(r'0x[0-9a-f]{2}',found.group(1)))
raw=args.binary.read_bytes()
binary=raw
if raw[:4]==bytes.fromhex('cafebabe'):
    binary=None
    for i in range(int.from_bytes(raw[4:8],'big')):
        entry=raw[8+20*i:28+20*i]
        if int.from_bytes(entry[:4],'big')==0x1000007:
            offset=int.from_bytes(entry[8:12],'big');binary=raw[offset:offset+int.from_bytes(entry[12:16],'big')]
    assert binary,'no x86_64 slice'
else:
    assert raw[:4]==bytes.fromhex('cffaedfe') and int.from_bytes(raw[4:8],'little')==0x1000007,'not an x86_64 Mach-O'
find,replace=table(sources[args.target],'advertisingSetsFind'),table(sources[args.target],'advertisingSetsReplace')
assert len(find)==len(replace)
# With the kext loaded, a read can return the page it already patched. Check against the original bytes.
if binary.count(find)==0 and binary.count(replace)==1:
    binary=binary.replace(replace,find)
    print('advertisingSets: this read returned the patched page, checked against the original bytes')
if binary.count(find)!=1:
    raise SystemExit('advertisingSets pattern matches %d times: not a %s bluetoothd this window was checked on'%(binary.count(find),args.target))
offset=binary.index(find)
assert offset//4096==(offset+len(find)-1)//4096,'pattern crosses a page, Lilu may miss it'
assert binary.count(replace)==0
changed=[i for i in range(len(find)) if find[i]!=replace[i]]
# Only the short je after "test r14d,r14d" (Ventura: "test ebx,ebx") changes, to two nops.
test=bytes.fromhex('85db74' if args.target=='ventura' else '4585f674')
j=find.find(test)
assert j>=0 and find.count(test)==1,'no single test; je'
k=j+len(test)-1
assert changed==[k,k+1],changed
assert replace[k:k+2]==b'\x90\x90'
if args.target=='ventura':
    # mov ebx,[rdi+0x280]; cmp ebx,2000.
    assert find[:2]==bytes.fromhex('8b9f') and find[6:12]==bytes.fromhex('81fbd0070000')
elif args.target!='tahoe':
    # These windows start at the chipset load: mov r14d,[rdi+offset]; cmp r14d,2000.
    assert find[:3]==bytes.fromhex('448bb7') and find[7:14]==bytes.fromhex('4181fed0070000')
# Each window must belong to one macOS only: the others match nothing here.
for other,source in sources.items():
    if other!=args.target:
        for name in ('advertisingSetsFind','advertisingSetsReplace'):
            assert binary.count(table(source,name))==0,('%s window matches'%other,name)
print('BTLEAdvFixup %s advertisingSets pattern: passed against %s at file offset %#x (no controller test)'%(args.target,args.binary,offset))
