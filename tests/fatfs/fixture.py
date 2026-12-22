#!/usr/bin/env python3
"""SPDX-License-Identifier: MIT; Copyright (c) 2026 MJD.
Create known FAT16/FAT32 fixtures; independently inspect resulting FAT chains.
No FatFs code is used by this fixture builder or verifier.
"""
import struct
import sys
from pathlib import Path
HELLO=b'6502caEd independent FAT fixture\r\n'
def u16(b,o):return struct.unpack_from('<H',b,o)[0]
def u32(b,o):return struct.unpack_from('<I',b,o)[0]
def entry(name,cluster,size):
 b=bytearray(32);b[:11]=name;b[11]=0x20;struct.pack_into('<H',b,20,cluster>>16);struct.pack_into('<H',b,26,cluster&65535);struct.pack_into('<I',b,28,size);return b
def create(path,kind,partitioned):
 fat32=kind=='fat32';start=2048 if partitioned else 0
 sectors=262144 if fat32 else 32768;spc=2 if fat32 else 4;reserved=32 if fat32 else 1;fatsz=1024 if fat32 else 32;rootsectors=0 if fat32 else 32
 with path.open('xb') as f:
  f.truncate((sectors+start)*512)
  if start:
   mbr=bytearray(512);mbr[446+1:446+4]=bytes([0xfe,0xff,0xff]);mbr[450]=0x0c if fat32 else 0x06;mbr[451:454]=bytes([0xfe,0xff,0xff]);struct.pack_into('<II',mbr,454,start,sectors);mbr[510:]=b'\x55\xaa';f.write(mbr)
  boot=bytearray(512);boot[:3]=b'\xeb\x58\x90' if fat32 else b'\xeb\x3c\x90';boot[3:11]=b'6502TEST';struct.pack_into('<H',boot,11,512);boot[13]=spc;struct.pack_into('<H',boot,14,reserved);boot[16]=2;struct.pack_into('<H',boot,17,0 if fat32 else 512);struct.pack_into('<H',boot,19,0 if fat32 else sectors);boot[21]=0xf8;struct.pack_into('<H',boot,22,0 if fat32 else fatsz);struct.pack_into('<HHI',boot,24,32,64,start);struct.pack_into('<I',boot,32,sectors if fat32 else 0)
  ext=64 if fat32 else 36;boot[ext]=0x80;boot[ext+2]=0x29;struct.pack_into('<I',boot,ext+3,0x6502face);boot[ext+7:ext+18]=b'SDTEST     ';boot[ext+18:ext+26]=b'FAT32   ' if fat32 else b'FAT16   ';boot[510:]=b'\x55\xaa'
  if fat32:struct.pack_into('<IHHIHH',boot,36,fatsz,0,0,2,1,6)
  f.seek(start*512);f.write(boot)
  if fat32:
   info=bytearray(512);struct.pack_into('<I',info,0,0x41615252);struct.pack_into('<III',info,484,0x61417272,0xffffffff,4);struct.pack_into('<I',info,508,0xaa550000)
   for sector,data in [(1,info),(6,boot),(7,info)]:f.seek((start+sector)*512);f.write(data)
  fat=bytearray(fatsz*512)
  if fat32:struct.pack_into('<IIII',fat,0,0x0ffffff8,0xffffffff,0x0fffffff,0x0fffffff)
  else:struct.pack_into('<HHH',fat,0,0xfff8,0xffff,0xffff)
  for i in range(2):f.seek((start+reserved+i*fatsz)*512);f.write(fat)
  data_sector=start+reserved+2*fatsz+rootsectors
  root_sector=data_sector if fat32 else start+reserved+2*fatsz
  f.seek(root_sector*512);f.write(entry(b'HELLO   TXT',3 if fat32 else 2,len(HELLO)))
  f.seek((data_sector+(1 if fat32 else 0)*spc)*512);f.write(HELLO)
def verify(path):
 with path.open('rb') as f:
  def at(offset,n):f.seek(offset);b=f.read(n);assert len(b)==n;return b
  b=at(0,512);start=0
  if b[3:11]!=b'6502TEST':start=u32(b,454);b=at(start*512,512)
  assert b[510:]==b'\x55\xaa' and u16(b,11)==512
  spc=b[13];reserved=u16(b,14);fatsz=u16(b,22) or u32(b,36);roots=u16(b,17);fat32=roots==0
  total=u16(b,19) or u32(b,32);rootsecs=(roots*32+511)//512
  data_sector=start+reserved+2*fatsz+rootsecs;clusterbytes=spc*512
  clusters=(total-reserved-2*fatsz-rootsecs)//spc
  assert (clusters>=65525)==fat32
  fat=at((start+reserved)*512,fatsz*512);assert fat==at((start+reserved+fatsz)*512,fatsz*512),'FAT copies differ'
  claimed=set()
  def chain(cluster):
   seen=set();parts=[]
   while cluster<(0x0ffffff8 if fat32 else 0xfff8):
    assert 2<=cluster<clusters+2 and cluster not in seen and cluster not in claimed,'Bad, cyclic or cross-linked FAT chain';seen.add(cluster);claimed.add(cluster)
    parts.append(at((data_sector+(cluster-2)*spc)*512,clusterbytes))
    cluster=(u32(fat,cluster*4)&0x0fffffff) if fat32 else u16(fat,cluster*2)
   return b''.join(parts)
  def directory(raw):
   result={}
   for i in range(0,len(raw),32):
    e=raw[i:i+32]
    if not e or e[0]==0:break
    if e[0]==0xe5 or e[11]&8:continue
    name=e[:8].decode('ascii').rstrip();ext=e[8:11].decode('ascii').rstrip();name+=('.'+ext) if ext else ''
    result[name]=(e[11],u16(e,26)+(u16(e,20)<<16),u32(e,28))
   return result
  root=directory(chain(u32(b,44)) if fat32 else at((start+reserved+2*fatsz)*512,rootsecs*512))
  attrs,cluster,size=root['HELLO.TXT'];assert chain(cluster)[:size]==HELLO
  assert 'DELETE.TMP' not in root
  attrs,cluster,size=root['TESTDIR'];assert attrs&16
  sub=directory(chain(cluster));assert 'VERIFY.BIN' not in sub
  attrs,cluster,size=sub['RESULT.BIN'];assert size==18000
  expected=bytes((i*37+(i>>8))&255 for i in range(18000));assert chain(cluster)[:size]==expected
  allocated={i for i in range(2,clusters+2) if ((u32(fat,i*4)&0x0fffffff) if fat32 else u16(fat,i*2))!=0}
  assert allocated==claimed,'Lost/orphaned FAT clusters'
 print(f'{path.name}: independent Python FAT-chain and byte-content verification PASS')
if __name__=='__main__':
 if len(sys.argv)<3:raise SystemExit('Usage: fixture.py create PATH fat16|fat32 super|partitioned | verify PATH')
 path=Path(sys.argv[2])
 if sys.argv[1]=='create':create(path,sys.argv[3],sys.argv[4]=='partitioned')
 elif sys.argv[1]=='verify':verify(path)
 else:raise SystemExit('Unknown operation')
