# SPDX-License-Identifier: MIT
# Extract one reloc-free Mach-O object __text section for offline fixtures only.
from pathlib import Path
import struct,sys
b=Path(sys.argv[1]).read_bytes()
magic,cpu,_,kind,ncmds,_,_,_=struct.unpack_from('<8I',b)
assert magic==0xfeedfacf and cpu==0x1000007 and kind==1
p=32;found=[]
for _ in range(ncmds):
 cmd,size=struct.unpack_from('<II',b,p)
 assert size>=8 and p+size<=len(b)
 if cmd==0x19:
  count=struct.unpack_from('<I',b,p+64)[0]
  for i in range(count):
   q=p+72+i*80
   name,seg,addr,length,offset,align,reloff,nreloc,*_=struct.unpack_from('<16s16sQQ8I',b,q)
   if name.rstrip(b'\0')==b'__text':
    assert nreloc==0, 'Unresolved relocation in payload'
    assert offset+length<=len(b)
    found.append(b[offset:offset+length])
 p+=size
assert len(found)==1
Path(sys.argv[2]).write_bytes(found[0])
print(f'{sys.argv[2]}: {len(found[0])} bytes, no relocations')
