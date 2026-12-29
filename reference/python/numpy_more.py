import numpy as np, json, os, math, time
a = np.arange(6, dtype=np.float32).reshape(2, 3)
np.save("a.npy", a)
b = np.load("a.npy")
print(b, b.dtype, b.shape, os.path.getsize("a.npy"))
np.savez("b.npz", x=a, y=np.array([1, 2]))
z = np.load("b.npz")
print(sorted(z.files), z["x"], z["y"].dtype)
np.savez_compressed("c.npz", w=np.zeros((50, 50)), k=np.arange(3))
z = np.load("c.npz")
print(z["w"].shape, z["k"], "w" in z)
np.savetxt("d.csv", a, delimiter=",", fmt="%.2f")
print(open("d.csv").read(), np.loadtxt("d.csv", delimiter=","), np.genfromtxt("d.csv", delimiter=","))
np.savetxt("e.txt", [1.5, 2.25], header="v")
print(open("e.txt").read(), np.loadtxt("e.txt"))
a.tofile("f.bin")
print(np.fromfile("f.bin", dtype=np.float32), len(a.tobytes()), bytes(np.array([1, 2], dtype=np.uint8)), bytearray(np.array([65, 66], dtype=np.uint8)))
print(json.dumps(np.arange(3).tolist()), json.dumps({"a": float(np.float32(0.5)), "b": np.float64(1.5)}))
try:
    json.dumps(np.float32(1))
except TypeError as e:
    print("TypeError", e)
try:
    json.dumps(np.arange(2))
except TypeError as e:
    print("TypeError", e)
print(math.sqrt(np.float64(4)), math.floor(np.float32(2.7)), round(np.float32(2.567), 2), int(np.float32(3.9)), range(np.int64(3)), [1, 2, 3][np.int64(1)], "ab" * np.int64(2), bool(np.float64(0)), divmod(np.int64(7), 2), pow(np.int64(2), 3), abs(np.int8(-3)), -np.float32(2), max(np.float32(1), 2), sum(np.array([1.5, 2])))
print(np.float64(1) == 1, np.int32(3) in [1, 2, 3], {np.int64(1), 1}, np.int64(3) < 4.5, np.float32(0.1) == 0.1, np.float32(0.5) == 0.5, not np.bool(False), np.bool(True) and 5, np.bool(True) + 1, np.array([1, 2, 3])[np.bool(True)].shape)
c = np.zeros(3)
c += 1
c[0] -= 5
c *= [1, 2, 3]
c /= 2
c **= 2
print(c, c.dtype, c // 2, c.astype(int) % 2)
i = np.arange(3)
try:
    i += 1.5
except TypeError as e:
    print(type(e).__name__, e)
i[1] = 7.9
print(i, i / i.sum(), 1.0 / np.array([0.0, 1, -1]) if False else "", np.array([[1, 2], [3, 4]]).sum() / 4)
print(a.shape == (2, 3), len(a), a.size, tuple(a.shape), a.T.shape, list(a[0]), a.max(), type(a.max()).__name__, type(a.max().item()).__name__, a[0].tolist(), a.astype(int).tolist())
def relu(x): return np.maximum(0, x)
def softmax(x):
    e = np.exp(x - np.max(x, axis=-1, keepdims=True))
    return e / e.sum(axis=-1, keepdims=True)
w = np.linspace(-1, 1, 12).reshape(3, 4)
print(softmax(relu(a @ w)), relu(-a - 1), softmax(np.array([1.0, 2, 3])).sum())
print(np.array(["a", "b"]) if False else "", np.iterable(a), np.isscalar(3), np.isscalar(a), np.result_type(np.int8, np.float32), np.promote_types("i4", "u4"), np.can_cast("i4", "f4"), a.flags.writeable if False else "")
print(np.busday_count if False else "", np.array([3, 1, 2]).argsort(), np.array([1, 2, 3]).clip(2), np.array([1.234, 5.678]).round(1), a.swapaxes(0, 1).shape, a.repeat(2).shape, a.std(), a.var(), a.ptp() if False else "", a.trace(), a.diagonal(), a.squeeze().shape, a.cumsum(), a.dot(a.T))
print(np.array([1, 2, 3], dtype=np.float32) / 3, np.float32(1) / 3 * 3, np.array(1.5, dtype=np.float16) * 2, np.arange(3, dtype=np.uint8) - 1 if False else "", np.array([250], dtype=np.uint8) + np.array([10], dtype=np.uint8), np.array([1, 2]) / np.array([2, 4], dtype=np.float32), np.arange(3) * np.float32(0.5))
print("%s %s" % (np.float32(2.5), np.int8(4)), "%5.2f|%d|%x" % (np.float32(2.5), np.uint8(200), np.int64(255)), f"{np.int64(5):03d} {np.float32(0.25):>8.3f} {np.float64(1e-7):g} {a[0, 1]:.1f}")
t = time.time()
print(np.sum(np.arange(1000.0) ** 2), abs(time.time() - t) < 1)
