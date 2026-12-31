# WebSockets, with asyncio and with threads.
import asyncio, websockets
from websockets.exceptions import ConnectionClosed, ConnectionClosedOK, ConnectionClosedError, InvalidStatus
from websockets.asyncio.server import serve, broadcast
from websockets.asyncio.client import connect
import http
clients, over = set(), []
async def echo(ws):
    clients.add(ws)
    try:
        async for message in ws:
            if message == "bye": await ws.close(4001, "enough"); break
            if message == "crash": raise ValueError("no")
            if message == "all": broadcast(clients, "to all"); continue
            await ws.send(message)
        over.append("%s %s" % (ws.close_code, ws.close_reason))
    except ConnectionClosed as e: over.append("closed: %s" % e)
    finally: clients.discard(ws)
def ask(connection, request):
    if request.path == "/healthz": return connection.respond(http.HTTPStatus.OK, "OK\n")
    if request.path == "/no": return connection.respond(403, "no\n")
async def main():
    async with serve(echo, "127.0.0.1", 8765, process_request=ask) as server:
        print(server.is_serving(), len(server.sockets))
        async with connect("ws://127.0.0.1:8765/chat?x=1") as ws:
            print(ws.request.path, ws.response.status_code, ws.state, ws.subprotocol, ws.remote_address)
            await ws.send("Hello world!"); m = await ws.recv(); print(type(m).__name__, m)
            await ws.send(b"\x00\x01\xff"); m = await ws.recv(); print(type(m).__name__, m)
            await ws.send(["a", "b", "c"]); print(await ws.recv())
            await ws.send("x" * 70000); print(len(await ws.recv()))
            await ws.send("text"); print(await ws.recv(decode=False))
            w = await ws.ping(); print((await w) >= 0, ws.latency >= 0)
            try: await ws.send({"a": 1})
            except TypeError as e: print("TypeError", e)
            try: await ws.send(5)
            except TypeError as e: print("TypeError", e)
            try: await asyncio.wait_for(ws.recv(), 0.1)
            except asyncio.TimeoutError: print("nothing came")
            async def r(): return await ws.recv()
            t = asyncio.create_task(r()); await asyncio.sleep(0.01)
            try: await ws.recv()
            except Exception as e: print(type(e).__name__, e)
            await ws.send("still there"); print(await t)
            async with connect("ws://127.0.0.1:8765/") as b:
                await b.send("all"); print(await ws.recv(), await b.recv(), len(server.connections))
            print(b.close_code, repr(b.close_reason), b.state)
        try: await ws.send("x")
        except ConnectionClosed as e: print(type(e).__name__, e, e.rcvd, e.sent)
        try: await ws.recv()
        except ConnectionClosedOK as e: print("OK", e)
        ws = await connect("ws://127.0.0.1:8765")
        await ws.send("bye")
        try:
            while True: print(await ws.recv())
        except ConnectionClosedError as e: print(type(e).__name__, e, ws.close_code, ws.close_reason)
        async for ws in connect("ws://127.0.0.1:8765"):
            await ws.send("ping"); print(await ws.recv()); await ws.close(); break
        for path in ("healthz", "no"):
            try: await connect("ws://127.0.0.1:8765/" + path)
            except InvalidStatus as e: print(e, e.response.status_code, bytes(e.response.body))
        ws = await connect("ws://127.0.0.1:8765", max_size=10)
        await ws.send("a longer text than that")
        try: await ws.recv()
        except ConnectionClosed as e: print(type(e).__name__, str(e)[:90])
        for uri in ("http://127.0.0.1/", "ws://"):
            try: await connect(uri)
            except Exception as e: print(type(e).__name__, e)
        try: await connect("ws://127.0.0.1:8799")
        except OSError as e: print(type(e).__name__)
        r, w = await asyncio.open_connection("127.0.0.1", 8765)
        w.write(b"GET / HTTP/1.1\r\nHost: x\r\n\r\n"); b = await r.read(); print(b.split(b"\r\n")[0], b[b.index(b"\r\n\r\n") + 4:]); w.close()
    print("server closed", server.is_serving(), sorted(over))
asyncio.run(main())

import threading, time
from websockets.sync.server import serve
from websockets.sync.client import connect
from websockets.exceptions import ConnectionClosed, ConnectionClosedOK
ends = []
def repeat(ws):
    for message in ws:
        if message == "bye": ws.close(1001, "going"); break
        ws.send(message)
    ends.append(ws.close_code)
with serve(repeat, "127.0.0.1", 8766) as server:
    t = threading.Thread(target=server.serve_forever); t.start()
    with connect("ws://127.0.0.1:8766/x") as ws:
        ws.send("Hello"); print(ws.recv()); ws.send(b"ab"); print(ws.recv())
        ws.send(iter(["1", "2"])); print(ws.recv())
        try: ws.recv(timeout=0.2)
        except TimeoutError as e: print("TimeoutError", e)
        print(ws.ping().wait(1), ws.remote_address, ws.state, ws.latency >= 0)
    print(ws.close_code, ws.state)
    try: ws.send("x")
    except ConnectionClosed as e: print(type(e).__name__, e)
    with connect("ws://127.0.0.1:8766/x") as ws: ws.send("bye"); print([m for m in ws], ws.close_code, ws.close_reason)
    time.sleep(0.2)
    server.shutdown(); t.join(); print("over", ends)
