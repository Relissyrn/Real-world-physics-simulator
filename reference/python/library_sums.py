# The sums of hashlib and hmac, over pieces of many sizes.
import hashlib, hmac
data = bytes((i * i >> 3) & 255 for i in range(5000))
for name in ("md5", "sha1", "sha224", "sha256", "sha384", "sha512"):
    for step in (1, 63, 127, 128, 129, 1000, 1001, 2500, 5000):
        h = hashlib.new(name)
        for k in range(0, len(data), step): h.update(data[k:k + step])
        g = h.copy()
        g.update(b"more")
        h.update(memoryview(data)[:7])
        print(name, step, h.hexdigest()[:16], g.hexdigest()[-16:], h.digest() == hashlib.new(name, data + data[:7]).digest(), h.digest_size, h.block_size)
    for n in (0, 55, 56, 63, 64, 111, 112, 119, 120, 127, 128, 1023, 1024, 1025): print(name, n, hashlib.new(name, data[:n]).hexdigest()[:24])
    print(hmac.new(b"key", data, name).hexdigest()[:32], hmac.new(data[:200], b"text", name).hexdigest()[:32])
h = hashlib.sha256(b"abc")
print(h.name, h.hexdigest(), h.digest() == h.digest(), hashlib.sha1().hexdigest())
