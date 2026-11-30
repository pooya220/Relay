#!/usr/bin/env python3
"""Bench-only image packer and offline W25 provisioning.
Never writes a device. Preserve existing web/log bytes from a full W25 dump.
"""
import argparse, pathlib, struct, zlib
APP=0x08004000
APP_MAX=0x1B000
STAGE1=0x08001000
STAGE1_MAX=0x3000
IMG=0x31474D49
META=0x3141544D
BOARD=0x4D584101
def crc(data): return zlib.crc32(data)&0xffffffff
def words(*v): return struct.pack("<"+"I"*len(v),*v)
def read(p): return pathlib.Path(p).read_bytes()
def write(p,b): pathlib.Path(p).write_bytes(b)
def package(data,target,limit,version):
    if not 8<=len(data)<=limit: raise ValueError("Invalid binary size")
    sp,pc=struct.unpack_from("<II",data)
    if not (0x20000000<sp<=0x20005000 and sp%8==0 and pc&1 and target<=(pc&~1)<target+len(data)):
        raise ValueError("Invalid vector table or wrong linker origin")
    header=words(IMG,1,BOARD,target,len(data),version,crc(data))
    return header+words(crc(header))+data
def put_slot(dump,base,package,span=0x40000):
    dump[base:base+span]=b"\xff"*span
    dump[base:base+32]=package[:32]
    dump[base+0x1000:base+0x1000+len(package)-32]=package[32:]
def provision(args):
    dump=bytearray(read(args.existing))
    if len(dump)!=0x800000: raise ValueError("Expected complete 8 MiB W25Q64 dump")
    app=package(read(args.app),APP,APP_MAX,args.version)
    boot=package(read(args.stage1),STAGE1,STAGE1_MAX,1)
    for base in (0x100000,0x140000,0x1c0000): put_slot(dump,base,app)
    dump[0x180000:0x1c0000]=b"\xff"*0x40000
    put_slot(dump,0x200000,boot,0x10000)
    dump[0xf8000:0xfa000]=b"\xff"*0x2000
    m=words(META,1,1,0,0,1,2,0)
    dump[0xf8000:0xf8000+36]=m+words(crc(m))
    write(args.output,dump)
def main():
    p=argparse.ArgumentParser(description=__doc__)
    sub=p.add_subparsers(dest="cmd",required=True)
    pack=sub.add_parser("pack");pack.add_argument("app");pack.add_argument("output")
    pack.add_argument("--version",type=int,required=True)
    init=sub.add_parser("provision")
    for x in ("existing","app","stage1","output"):init.add_argument(x)
    init.add_argument("--version",type=int,required=True)
    args=p.parse_args()
    if args.cmd=="pack":write(args.output,package(read(args.app),APP,APP_MAX,args.version))
    else:provision(args)
if __name__=="__main__":main()
