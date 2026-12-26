import numpy as np
print(np.array([1, 2, 3]))
print(repr(np.array([1, 2, 3])), np.array([1, 2, 3]).dtype)
print(np.array([1.0, 2.5, -3]), repr(np.array([1.0, 2.5, -3])))
print(np.array([[1, 2], [3, 4]]))
print(repr(np.array([[1, 2], [3, 4]], dtype=np.float32)))
print(np.zeros(3), np.ones((2, 3)), np.zeros((2, 2), dtype=int))
print(np.full((2, 2), 7), np.full(3, 0.5), np.eye(3), np.identity(2))
print(np.arange(10), np.arange(2, 10, 3), np.arange(0, 1, 0.1), np.arange(5, 0, -1), np.arange(5.0))
print(np.linspace(0, 1, 5), np.linspace(0, 10, 4, endpoint=False), np.linspace(1, 2, 3, retstep=True))
print(np.linspace(0, 10, 5, dtype=int), np.logspace(0, 3, 4), np.geomspace(1, 1000, 4))
print(np.array([True, False]), repr(np.array([True, False])))
print(np.array([1 + 2j, 3]) if True else np.sqrt(np.array([-1, 4], dtype=complex)))
print(np.empty((0, 3)).shape, np.array([]), repr(np.array([])), repr(np.zeros((0, 3))))
a = np.arange(12).reshape(3, 4)
print(a, a.shape, a.ndim, a.size, a.itemsize, a.nbytes, a.strides, a.T.shape)
print(a[0], a[1, 2], a[-1, -1], a[:, 1], a[1:, ::2], a[::-1, ::-1], a[..., 0], a[1][2])
print(a[a > 5], a[[0, 2]], a[[0, 2], [1, 3]], a[:, [0, 1]], a[np.array([True, False, True])])
b = a.copy()
b[0] = 100
b[1:, 0] = [7, 8]
b[b == 11] = -1
b[:, 1] += 5
print(b)
b[b > 50] *= 2
print(b, a.sum())
c = a[1:, 1:]
c[0, 0] = 55
print(a)
print(np.newaxis is None, a[:, np.newaxis].shape, a[None].shape, a[:, :, None].shape)
print(np.dtype("float32"), repr(np.dtype(float)), np.dtype(np.int8).name, np.float64(3), repr(np.float64(3)), repr(np.float32(0.1)), repr(np.int64(5)), repr(np.bool(True)))
print(type(np.float32(1)), type(a), type(a[0, 0]), type(a.dtype) is np.dtype or "dtype")
print(np.array([1, 2.5]).dtype, np.array([1, True]).dtype, np.array([True]).dtype, np.array([1], dtype="u1").dtype, np.array([1], dtype="<f4").dtype)
print(np.array([[1, 2, 3]]) * np.array([[1], [2]]))
print(np.array(5), repr(np.array(5)), np.array(5).shape, np.array(5) + 1, repr(np.array(5) + 1))
print(np.asarray([1, 2]) is not None, np.ndim(3), np.shape([[1, 2]]), np.size([1, 2, 3]))
print(np.zeros_like(a).sum(), np.ones_like(a, dtype=float)[0], np.full_like(a, 9)[0, 0])
print(np.tri(3), np.tril(a), np.triu(a), np.diag([1, 2]), np.diag(a), np.diag(a, 1), np.vander([1, 2, 3], 3))
print(np.meshgrid([1, 2, 3], [4, 5]))
print(np.indices((2, 3)))
x, y = np.mgrid[0:3, 0:2]
print(x, y, np.mgrid[0:1:5j], np.r_[1:4, 0, 4], np.c_[[1, 2], [3, 4]])
print(np.fromfunction(lambda i, j: i + j, (3, 3)), np.fromiter((k * k for k in range(4)), dtype=int), np.fromstring("1 2 3", sep=" "))
print(np.frombuffer(b"\x01\x02\x03\x04", dtype=np.uint8), np.frombuffer(b"\x01\x02\x03\x04", dtype=np.uint16), np.frombuffer(b"\x00\x00\x80?", dtype=np.float32))
print(np.iinfo(np.int16), np.iinfo(np.uint8).max, np.iinfo(np.int64).min, np.finfo(np.float32).eps, np.finfo(float).max, np.finfo(np.float32))
for e in ["np.zeros(3)[5]", "np.zeros((2,3))[0, 7]", "np.zeros((2,3)) + np.zeros(2)", "np.array([1,2]).reshape(3)", "np.zeros(3)[1.5]", "np.concatenate([])", "np.arange(4).reshape(-1, 3)", "np.array([[1,2],[3]])", "np.zeros(2)['a']", "np.nope", "np.ones(3).nope", "np.zeros((2,2))[0,0,0]", "bool(np.zeros(2))", "int(np.zeros(2))", "np.ones(3) @ np.ones(4)", "np.array([1,2,3]).sum(axis=1)"]:
    try:
        print(eval(e))
    except Exception as x:
        print(e, "->", type(x).__name__, x)
