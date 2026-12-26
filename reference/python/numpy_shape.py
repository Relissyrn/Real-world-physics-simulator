import numpy as np
a = np.arange(6).reshape(2, 3)
print(a.T, a.reshape(3, 2), a.reshape(-1), a.ravel(), a.flatten(), a.reshape((1, 6)), a.transpose(), np.transpose(a), a.swapaxes(0, 1), np.reshape(a, (3, 2), order="F"), a.ravel(order="F"))
print(np.concatenate([a, a]), np.concatenate([a, a], axis=1), np.vstack([a, [9, 9, 9]]), np.hstack([a, a]), np.stack([a, a]).shape, np.stack([a, a], axis=-1).shape, np.dstack([a, a]).shape, np.column_stack([[1, 2], [3, 4]]), np.block([[a, a], [a, a]]).shape)
print(np.split(np.arange(9), 3), np.array_split(np.arange(7), 3), np.hsplit(a, 3), np.vsplit(a, 2), np.split(np.arange(9), [2, 5]))
print(np.tile([1, 2], 3), np.tile([1, 2], (2, 2)), np.repeat([1, 2], 3), np.repeat(a, 2, axis=1), np.repeat(a, [1, 2], axis=0))
print(np.flip([1, 2, 3]), np.flip(a, 1), np.fliplr(a), np.flipud(a), np.rot90(a), np.rot90(a, 2), np.rot90(a, 3), np.roll([1, 2, 3, 4], 1), np.roll(a, 1, axis=1), np.roll(a, -1))
print(np.squeeze(np.zeros((1, 3, 1))).shape, np.expand_dims(a, 0).shape, np.moveaxis(np.zeros((2, 3, 4)), 0, -1).shape, np.rollaxis(np.zeros((2, 3, 4)), 2).shape, np.atleast_2d([1, 2]).shape, np.atleast_1d(3), np.atleast_3d([1, 2]).shape, np.broadcast_to([1, 2], (2, 2)))
print(np.pad([1, 2, 3], 2), np.pad([1, 2, 3], (1, 2), mode="edge"), np.pad([1, 2, 3], 2, mode="reflect"), np.pad([1, 2, 3], 2, mode="wrap"), np.pad([1, 2, 3], 2, mode="symmetric"), np.pad(a, 1, constant_values=9), np.pad(a, ((0, 1), (1, 0))))
print(np.append([1, 2], [3, 4]), np.append(a, [[7, 8, 9]], axis=0), np.insert([1, 2, 3], 1, 9), np.insert(a, 1, 5, axis=1), np.insert([1, 2, 3], [0, 2], [7, 8]), np.delete([1, 2, 3, 4], 1), np.delete(a, 1, axis=1), np.delete([1, 2, 3, 4], [0, 2]), np.resize(a, (3, 3)))
s = np.array([3, 1, 2, 3, 1])
print(np.sort(s), np.argsort(s, kind="stable"), np.unique(s), np.unique(s, return_counts=True), np.unique(s, return_index=True, return_inverse=True), np.sort(a[:, ::-1], axis=1), np.searchsorted([1, 3, 5], [0, 3, 6]), np.searchsorted([1, 3, 5], 3, side="right"), s[::-1].copy())
s.sort()
print(s, np.isin([1, 5, 2], s), np.intersect1d([1, 2, 3], [2, 3, 4]), np.union1d([1, 2], [2, 5]), np.setdiff1d([1, 2, 3], [2]), np.setxor1d([1, 2, 3], [2, 3, 4]), np.lexsort(([1, 0, 1], [2, 2, 1])))
print(np.take([10, 20, 30], [2, 0]), np.take(a, 1, axis=1), np.take_along_axis(a, np.argsort(-a, axis=1), axis=1), np.compress([True, False, True], a, axis=1), np.extract(a > 2, a), np.choose([0, 1, 0], [[1, 2, 3], [4, 5, 6]]))
print(np.unravel_index(5, (2, 3)), np.ravel_multi_index((1, 2), (2, 3)), np.argmax(a), np.unravel_index(np.argmax(a), a.shape), list(np.ndindex(2, 2)), [(k, int(v)) for k, v in np.ndenumerate(a)][:3], np.ix_([0, 1], [0, 2])[0].shape, a[np.ix_([0, 1], [0, 2])])
print(a.tolist(), a.astype(float), a.astype("float32").dtype, a.astype(np.uint8), a.tobytes()[:9], a.item(3), a.item(1, 2), np.array(3.5).item(), a.view(), a.any(), a.all(), a.nonzero())
x = np.arange(24).reshape(2, 3, 4)
print(x.sum(axis=(0, 2)), x[1, :, 1:3], x[:, 0], x.transpose(2, 0, 1).shape, x.max(axis=(1, 2)), x[..., 1], x[0, ..., 0], x.reshape(4, -1).shape, np.apply_along_axis(sum, 0, a), np.vectorize(lambda p, q: p + 2 * q)(a, 1))
b = np.zeros((2, 3))
b[:] = [1, 2, 3]
b[1, 1:] = 0
print(b, b.flat[4], np.may_share_memory(a, a) if False else "", b.shape)
b.shape = (3, 2)
print(b, b.fill(4), b, np.triu_indices(3), np.tril_indices(3, -1), np.diag_indices(2))
c = np.arange(5)
c[[0, 0, 1]] += 1
print(c, c[-2:], c[1:4][::-1], c[np.array([1, -1])])
np.fill_diagonal(b[:2], 0)
print(b, np.packbits([1, 0, 1, 1]), np.unpackbits(np.array([5], dtype=np.uint8)), np.trim_zeros([0, 0, 1, 2, 0]), np.broadcast_shapes((3, 1), (1, 4)), np.kron([1, 2], [1, 1]), np.trace(np.eye(3)))
for r in a:
    print(r, end=";")
print()
for i, r in enumerate(a):
    for v in r:
        print(i, v, end=" ")
print()
