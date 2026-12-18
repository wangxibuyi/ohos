import base64, sys, zlib, struct
src, dst = sys.argv[1], sys.argv[2]
t = open(src, 'rb').read().decode('utf-8', 'replace')
b = ''.join(t.split('FBDUMP-BEGIN',1)[1].split('FBDUMP-END',1)[0].split())
raw = base64.b64decode(b)
hdr_end = raw.find(b'255\n') + 4
parts = raw[:hdr_end].split()
w, h = int(parts[1]), int(parts[2])
data = raw[hdr_end:hdr_end + w*h*3]
S = 8
rows = []
for y in range(h):
    row = data[y*w*3:(y+1)*w*3]
    big = b''.join(row[x*3:x*3+3]*S for x in range(w))
    rows.extend([b'\x00'+big]*S)
png = b'\x89PNG\r\n\x1a\n'
def chunk(t, d):
    return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t+d) & 0xffffffff)
png += chunk(b'IHDR', struct.pack('>IIBBBBB', w*S, h*S, 8, 2, 0, 0, 0))
png += chunk(b'IDAT', zlib.compress(b''.join(rows), 9))
png += chunk(b'IEND', b'')
open(dst, 'wb').write(png)
nz = sum(1 for x in data if x)
print(f'{w}x{h} nz={nz}/{len(data)} max={max(data)} -> {dst}')
