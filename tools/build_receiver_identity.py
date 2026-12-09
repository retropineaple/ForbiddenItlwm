#!/usr/bin/env python3
"""Reproduce the exact-build UUID presence payload and run owned ABI fixtures."""
from pathlib import Path
import argparse,hashlib,re,subprocess,sys,tempfile
ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT/'tools/receiver_identity'
HEADER=ROOT/'BTLEAdvFixup/BTLEAdvReceiverIdentityPayload.hpp'
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--write-header',action='store_true');a=p.parse_args()
 defines=['-DRECEIVER_PAYLOAD_BASE=0x7698d0','-DRECEIVER_MEMBERSHIP_TRACE=0','-DRECEIVER_IDENTITY_ONLY=1']
 with tempfile.TemporaryDirectory(prefix='receiver-identity-') as directory:
  work=Path(directory)
  def run(cmd):subprocess.run([str(x) for x in cmd],cwd=work,check=True)
  run(['xcrun','swiftc','-sanitize=address','-parse-as-library','-emit-library',SOURCE/'InlineData.swift','-o',work/'inline-fixture.dylib'])
  common=['xcrun','clang++','-arch','x86_64','-std=c++17','-Wall','-Wextra','-Werror','-Wno-cast-function-type-mismatch','-fsanitize=address,undefined',*defines]
  for name,suffix in [('ScopedKeyFixture','.cpp'),('FactoryFixture','.mm')]:
   run(common+[SOURCE/(name+suffix),work/'inline-fixture.dylib','-framework','Foundation','-o',work/name]);run([work/name])
  run(['xcrun','clang++','-arch','x86_64','-std=c++17','-Oz','-fno-exceptions','-fno-rtti','-fno-stack-protector','-fno-asynchronous-unwind-tables',*defines,'-c',SOURCE/'ScopedFactory.cpp','-o',work/'factory.o'])
  if subprocess.check_output(['xcrun','nm','-u',str(work/'factory.o')],text=True).strip():raise RuntimeError('Unexpected external factory dependency')
  run([sys.executable,SOURCE/'extract_text.py',work/'factory.o',work/'compact-factory.bin']);run(['xcrun','clang','-arch','x86_64',*defines,'-c',SOURCE/'Payload.S','-o',work/'payload.o']);run([sys.executable,SOURCE/'extract_text.py',work/'payload.o',work/'payload.bin'])
  run(common+[SOURCE/'PayloadFixture.mm',SOURCE/'Invoke.S',work/'inline-fixture.dylib','-framework','Foundation','-o',work/'fixture']);run([work/'fixture',work/'payload.bin'])
  data=(work/'payload.bin').read_bytes();assert 0<len(data)<=1024
  if a.write_header:
   rows='\n'.join('    '+','.join('0x%02x'%b for b in data[i:i+16])+',' for i in range(0,len(data),16));HEADER.write_text('// SPDX-License-Identifier: MIT\n// Generated from tools/receiver_identity; presence callers only, no logging.\n#pragma once\n#include <stdint.h>\nnamespace BTLEAdv {\nstatic constexpr uint8_t kReceiverIdentityPayload[] = {\n'+rows+'\n};\n}\n')
  else:
   old=HEADER.read_text().split('kReceiverIdentityPayload[] = {',1)[1].split('};',1)[0];assert bytes(int(v,16) for v in re.findall(r'0x([0-9a-fA-F]{2})',old))==data,'Generated payload differs'
  print('UUID presence payload verified:',len(data),'bytes, SHA256',hashlib.sha256(data).hexdigest(),'; owned fixtures only, no system change')
if __name__=='__main__':main()
