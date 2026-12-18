import struct, pathlib, sys

def pack(kernel_gz, dtb, ramdisk, cmdline, name, out):
    kg = pathlib.Path(kernel_gz).read_bytes()
    dt = pathlib.Path(dtb).read_bytes()
    rd = pathlib.Path(ramdisk).read_bytes()
    cmd = pathlib.Path(cmdline).read_bytes()[:511]
    page = 4096
    hdr = b'ANDROID!'
    hdr += struct.pack('<10I', len(kg)+len(dt), 0x8000, len(rd), 0x1000000, 0, 0xf00000, 0x100, page, 1, 0)
    nm = name.encode()[:15].ljust(16, b'\x00')
    hdr += nm
    hdr += cmd.ljust(512, b'\x00')
    hdr += b'\x00'*8
    hdr += b'\x00'*1024
    hdr += struct.pack('<III', 0, 0, 0)
    hdr = hdr.ljust(page, b'\x00')
    body = kg + dt
    body = body.ljust((len(body)+page-1)//page*page, b'\x00')
    rd_p = rd.ljust((len(rd)+page-1)//page*page, b'\x00')
    data = hdr + body + rd_p
    pathlib.Path(out).write_bytes(data)
    print(out, len(data), 'k', len(kg)+len(dt), 'rd', len(rd))

if __name__ == "__main__":
    pack(sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5], sys.argv[6])
