import numpy as np
np.set_printoptions(precision=6, suppress=True)
a = np.array([[4.0, 1, 2], [1, 3, 0], [2, 0, 5]])
b = np.array([1.0, 2, 3])
z = lambda x: np.round(x, 6) + 0.0
print(np.linalg.solve(a, b), z(np.linalg.inv(a)), round(np.linalg.det(a), 9), z(np.linalg.solve(a, np.eye(3))))
s, l = np.linalg.slogdet(a)
print(s, round(l, 9), np.linalg.slogdet(np.eye(2)))
w, v = np.linalg.eigh(a)
print(z(w), z(np.abs(v)), z(v @ np.diag(w) @ v.T), z(np.linalg.eigvalsh(a)))
w, v = np.linalg.eig(np.array([[2.0, 0], [0, 3]]))
print(w, v, np.linalg.eigvals(np.array([[0.0, 1], [-1, 0]])))
u, s, vt = np.linalg.svd(np.arange(6.0).reshape(2, 3))
print(u.shape, z(s), vt.shape, z(np.linalg.svd(a, compute_uv=False)))
u, s, vt = np.linalg.svd(np.arange(6.0).reshape(2, 3), full_matrices=False)
print(z(u @ np.diag(s) @ vt))
q, r = np.linalg.qr(a)
print(z(q), z(r), z(q @ r), z(np.linalg.cholesky(a)))
print(np.linalg.norm(b), np.linalg.norm(a), np.linalg.norm(a, axis=0), np.linalg.norm(a, 1), np.linalg.norm(a, np.inf), np.linalg.norm(b, 1), np.linalg.norm(b, np.inf), round(np.linalg.norm(a, 2), 9), np.linalg.norm(a, axis=1, keepdims=True))
print(np.linalg.matrix_rank(a), np.linalg.matrix_rank(np.ones((3, 3))), np.linalg.matrix_power(np.array([[1, 1], [1, 0]]), 10), round(np.linalg.cond(a), 6))
x, res, rank, sv = np.linalg.lstsq(np.array([[1.0, 1], [1, 2], [1, 3]]), np.array([1.0, 2, 2]), rcond=None)
print(z(x), z(res), rank, z(sv), z(np.linalg.pinv(np.array([[1.0, 2], [3, 4], [5, 6]]))))
print(z(np.linalg.multi_dot([a, a, b])), np.linalg.solve(np.array([a, 2 * a]), np.ones((2, 3, 1))).shape)
for e in ["np.linalg.inv(np.zeros((2, 2)))", "np.linalg.inv(np.zeros((2, 3)))", "np.linalg.cholesky(np.array([[1.0, 2], [2, 1]]))", "np.linalg.solve(a, np.ones(4))"]:
    try:
        print(eval(e))
    except np.linalg.LinAlgError as x:
        print(e, "->", type(x).__name__, x)
    except ValueError as x:
        print(e, "->", type(x).__name__, x)
f = np.fft.fft(np.array([1.0, 2, 3, 4, 5]))
print(z(f.real), z(f.imag), z(np.abs(f)), z(np.fft.ifft(f).real), z(np.abs(np.fft.rfft(np.arange(8.0)))), z(np.fft.irfft(np.fft.rfft(np.arange(8.0)))), np.fft.fftfreq(5, 0.1), np.fft.rfftfreq(8, 1 / 1000), np.fft.fftshift(np.arange(5)), np.fft.ifftshift(np.arange(5)))
print(z(np.abs(np.fft.fft2(np.arange(6.0).reshape(2, 3)))), z(np.fft.fft(np.eye(3), axis=0).real), z(np.abs(np.fft.fft([1.0, 2, 3], 8))), np.fft.rfft(np.arange(7.0)).shape)
t = np.arange(256) / 256
y = np.sin(2 * np.pi * 50 * t) + 0.5 * np.sin(2 * np.pi * 80 * t)
p = np.abs(np.fft.rfft(y)) / 128
print(np.argsort(p)[-2:], z(p[[50, 80, 10]]))
