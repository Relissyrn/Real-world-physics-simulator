# Sockets as they are: calls, answers, ends, times that are over, many at once, datagrams, and streams of asyncio.
import asyncio, select, selectors, socket, socketserver, struct, threading, time
def t(name, f):
    try: print(name, f())
    except Exception as e: print(name, type(e).__name__, e if "timed out" in str(e) or isinstance(e, ValueError) else "")
listener = socket.create_server(("127.0.0.1", 0)); port = listener.getsockname()[1]
print(listener.family.name, listener.type.name, listener.getsockname()[0], port > 1000, listener.gettimeout(), socket.getdefaulttimeout())
served = []
def serve():
    while True:
        c, who = listener.accept()
        with c:
            head = c.recv(4, socket.MSG_WAITALL)
            if head == b"quit": break
            if len(head) < 4: continue  # (that one has only looked)
            n = struct.unpack(">I", head)[0]; body = b""
            while len(body) < n: body += c.recv(min(4096, n - len(body)))
            c.sendall(struct.pack(">I", sum(body)) + body[:5]); c.shutdown(socket.SHUT_WR); rest = c.recv(10)
            served.append((n, who[0], rest))
worker = threading.Thread(target=serve); worker.start()
def ask(data, late=b""):
    with socket.create_connection(("127.0.0.1", port), timeout=5) as s:
        s.sendall(struct.pack(">I", len(data)) + data); f = s.makefile("rb"); total = struct.unpack(">I", f.read(4))[0]; rest = f.read(); s.sendall(late or b"x"); f.close()
        return total, rest, s.getpeername()[1] == port
t("small", lambda: ask(b"abcdefgh")); t("large", lambda: ask(bytes(range(256)) * 800, b"thanks"))
s = socket.socket(); s.settimeout(0.2); s.connect(("127.0.0.1", port)); t("silence", lambda: s.recv(5)); s.setblocking(False); t("at once", lambda: s.recv(5)); print(s.connect_ex(("127.0.0.1", port)) != 0, s.fileno() >= 0); s.close(); t("closed", lambda: s.recv(5)); print(s.fileno())
with socket.create_connection(("127.0.0.1", port)) as s: s.sendall(b"quit")
worker.join(); print(served); listener.close(); t("refused", lambda: socket.create_connection(("127.0.0.1", port), 3)); t("name", lambda: socket.gethostbyname("127.0.0.1")); t("bad port", lambda: socket.socket().connect(("127.0.0.1", 70000)))
# select and selectors
a, b = socket.socketpair(); print(select.select([a], [a], [], 0)[0:2] == ([], [a])); b.send(b"one"); print(select.select([a], [], [], 1)[0] == [a], a.recv(10)); chosen = selectors.DefaultSelector(); chosen.register(a, selectors.EVENT_READ, "a")
print(chosen.select(0), len(chosen.get_map())); b.send(b"two"); print([(k.data, m) for k, m in chosen.select(1)], a.recv(2), a.recv(2)); b.close(); print(a.recv(5), [k.data for k, m in chosen.select(1)]); chosen.unregister(a); chosen.close(); a.close()
# Datagrams
u, v = socket.socket(socket.AF_INET, socket.SOCK_DGRAM), socket.socket(socket.AF_INET, socket.SOCK_DGRAM); u.bind(("127.0.0.1", 0)); v.sendto(b"first", u.getsockname()); v.sendto(b"second one", u.getsockname()); got, who = u.recvfrom(100); u.sendto(b"back", who); v.settimeout(1); print(got, u.recv(3) if False else u.recvfrom(100)[0], v.recvfrom(9)[0], who[0])
u.settimeout(0.1); t("no more", lambda: u.recvfrom(5)); u.close(); v.close()
class Upper(socketserver.StreamRequestHandler):
    def handle(self):
        for line in self.rfile: self.wfile.write(line.upper())
with socketserver.ThreadingTCPServer(("127.0.0.1", 0), Upper) as server:
    threading.Thread(target=server.serve_forever, daemon=True).start()
    with socket.create_connection(server.server_address) as s:
        f = s.makefile("rw"); f.write("hello\nworld\n"); f.flush(); print(f.readline(), end=""); print(f.readline(), end=""); f.close()
    server.shutdown()
# asyncio
async def answer(reader, writer):
    while line := await reader.readline(): writer.write(line[::-1].strip() + b"\n"); await writer.drain()
    writer.close()
async def client(port, word, wait):
    r, w = await asyncio.open_connection("127.0.0.1", port); await asyncio.sleep(wait); w.write(word + b"\n"); w.write_eof(); back = await r.read(); w.close(); await w.wait_closed(); return back
async def main():
    server = await asyncio.start_server(answer, "127.0.0.1", 0); port = server.sockets[0].getsockname()[1]
    async with server:
        print(await asyncio.gather(*[client(port, x, 0.05 * k) for k, x in enumerate((b"abc", b"de", b"f"))]))
        r, w = await asyncio.open_connection("127.0.0.1", port); w.writelines([b"x" * 5, b"y\n", b"zz\n"]); print(await r.readuntil(b"\n"), await r.readexactly(3), w.get_extra_info("peername")[0])
        try: await asyncio.wait_for(r.read(5), 0.1)
        except asyncio.TimeoutError: print("nothing more")
        w.close()
    try: await asyncio.open_connection("127.0.0.1", port)
    except OSError as e: print(type(e).__name__)
    loop = asyncio.get_running_loop(); print(await loop.run_in_executor(None, lambda: socket.inet_ntoa(b"\x7f\0\0\1")))
    class Echo(asyncio.DatagramProtocol):
        def connection_made(self, transport): self.transport = transport
        def datagram_received(self, data, addr): self.transport.sendto(data * 2, addr)
    class Ask(asyncio.DatagramProtocol):
        def __init__(self): self.done = loop.create_future()
        def connection_made(self, transport): transport.sendto(b"ab")
        def datagram_received(self, data, addr): self.done.set_result(data)
    here, _ = await loop.create_datagram_endpoint(Echo, local_addr=("127.0.0.1", 0)); there, ask = await loop.create_datagram_endpoint(Ask, remote_addr=here.get_extra_info("sockname")); print(await ask.done); here.close(); there.close()
asyncio.run(main())
