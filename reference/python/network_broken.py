# Answers that are none: what requests says to them
import socket, threading, requests
s = socket.create_server(("127.0.0.1", 0)); port = s.getsockname()[1]
def one():
    for said in (b"you said GET / HTTP/1.1\r\n", b"", b"\r\n", b"HTTP/1.1 abc\r\n", b"HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nabc"):
        c, _ = s.accept(); c.recv(1000); c.sendall(said); c.close()
threading.Thread(target=one, daemon=True).start()
for i in range(5):
    try: r = requests.get("http://127.0.0.1:%d/" % port, timeout=2); print(r.status_code, r.text)
    except requests.RequestException as e: print(type(e).__name__, str(e))
