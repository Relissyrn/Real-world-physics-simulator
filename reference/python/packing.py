import gzip
import io
import zlib

text = b"".join(b"line %d of a text that says the same again and again\n" % (n % 97) for n in range(800))
noise = bytes((n * n * 7 + n // 3 * 11) % 251 for n in range(5000))
print(zlib.crc32(text), zlib.crc32(noise, 77), zlib.adler32(text), zlib.adler32(noise, 77), zlib.crc32(b""), zlib.adler32(b""))
for data in (b"", b"a", text, noise, bytes(100000), text + noise):
    for wbits in (15, -15, 31):
        for level in (0, 1, 6, 9):
            packed = zlib.compress(data, level, wbits)
            assert zlib.decompress(packed, wbits) == data
            if wbits > 0:
                assert zlib.decompress(packed, 47) == data
                print(len(data), level, packed[:2].hex() if wbits == 15 else packed[:4].hex(), packed[-4:].hex())
assert len(zlib.compress(text)) < len(text) / 8
# What the real one has packed, with codes of its own
REAL = {15: "78daf32c51c82c56c8cb2f51c82d4dced051482a050a80c532f2f3528b4b14caf38bb2751412f352a0c204945a2918181a199b989a995b580200b9a81e5d", -15: "f32c51c82c56c8cb2f51c82d4dced051482a050a80c532f2f3528b4b14caf38bb2751412f352a0c204945a2918181a199b989a995b580200"}
for wbits, data in REAL.items():
    print(zlib.decompress(bytes.fromhex(data), wbits))
c = zlib.compressobj(9, zlib.DEFLATED, 31)
packed = c.compress(text[:100]) + c.compress(text[100:]) + c.flush()
d = zlib.decompressobj(31)
got = b""
for k in range(0, len(packed), 13):
    got += d.decompress(packed[k:k + 13])
print(got + d.flush() == text, d.eof, d.unused_data)
d = zlib.decompressobj()
print(d.decompress(zlib.compress(b"hello") + b"and more"), d.unused_data, d.eof)
good = zlib.compress(b"hello hello hello")
for bad in (b"", b"x", b"no header here", good[:-3], good[:6], good[:-1] + b"!", b"\x1f\x8b\x08\x00"):
    for wbits in (15, 31):
        try:
            print(zlib.decompress(bad, wbits))
        except zlib.error as e:
            print(type(e).__name__, e)
with gzip.open("some.gz", "wb") as f:
    print(f.write(text), f.writable(), f.readable())
with gzip.open("some.gz") as f:
    print(f.read(20), f.tell(), f.readline(), len(f.read()), f.read(5))
with gzip.open("some.gz", "rt") as f:
    print(sum(1 for line in f), f.closed)
print(f.closed, gzip.decompress(gzip.compress(noise)) == noise, open("some.gz", "rb").read(3))
with gzip.open("lines.gz", "wt", encoding="utf-8") as f:
    f.write("première\n")
    f.write("zwölf\n")
with gzip.open("lines.gz", "rt", encoding="utf-8") as f:
    print([line.rstrip() for line in f])
two = gzip.compress(b"one ") + gzip.compress(b"and two")
print(gzip.decompress(two), gzip.GzipFile(fileobj=io.BytesIO(two)).read())
for bad in (b"hello", gzip.compress(b"hello")[:-3]):
    try:
        print(gzip.decompress(bad))
    except (gzip.BadGzipFile, EOFError) as e:
        print(type(e).__name__, e)
