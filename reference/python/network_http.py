# A web server and its clients in one program: http.server, http.client, urllib and requests.
import http.server, http.client, socketserver, threading, time, urllib.request, urllib.error, urllib.parse, json, sys, io, os
class H(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path == "/slow": time.sleep(0.3)
        if self.path == "/moved":
            self.send_response(302); self.send_header("Location", "/json?again=1"); self.end_headers(); return
        if self.path.startswith("/chunk"):
            self.send_response(200); self.send_header("Transfer-Encoding", "chunked"); self.end_headers()
            for part in (b"one ", b"two\n", b"three" * 50): self.wfile.write(b"%x\r\n%s\r\n" % (len(part), part))
            self.wfile.write(b"0\r\n\r\n"); return
        if self.path == "/bad": self.send_error(404, "Nothing <here>"); return
        q = urllib.parse.urlparse(self.path)
        body = json.dumps({"path": q.path, "query": urllib.parse.parse_qs(q.query), "agent": self.headers["User-Agent"][:14], "none": self.headers["X-None"]}).encode()
        self.send_response(200); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
    def do_POST(self):
        n = int(self.headers.get("content-length", 0)); d = self.rfile.read(n)
        self.send_response(201); self.end_headers(); self.wfile.write(b"got " + d + b" as " + self.headers["Content-Type"].encode())
    def log_message(self, format, *args): log.append(format % args)
log = []
class S(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
s = S(("127.0.0.1", 8123), H); worker = threading.Thread(target=s.serve_forever, daemon=True); worker.start()
print(s.server_address, s.server_port)
base = "http://127.0.0.1:8123"
with urllib.request.urlopen(base + "/json?a=1&b=x%20y") as r: print(r.status, r.reason, r.headers["Content-Type"], r.getheader("server")[:8], json.loads(r.read()), r.geturl() == base + "/json?a=1&b=x%20y")
r = urllib.request.urlopen(base + "/moved"); print(r.url, r.read())
r = urllib.request.urlopen(base + "/x", data=urllib.parse.urlencode({"v": 5}).encode()); print(r.status, r.read())
r = urllib.request.urlopen(urllib.request.Request(base + "/y", b"{}", {"Content-Type": "application/json"}, method="POST")); print(r.getcode(), r.read())
try: urllib.request.urlopen(base + "/bad")
except urllib.error.HTTPError as e: print(e, e.code, e.reason, repr(e), b"<h1>Error response</h1>" in e.read())
try: urllib.request.urlopen("http://127.0.0.1:8124/")
except urllib.error.URLError as e: print(type(e.reason).__name__)
try: urllib.request.urlopen(base + "/slow", timeout=0.1)
except Exception as e: print(type(e).__name__, e)
c = http.client.HTTPConnection("127.0.0.1", 8123, timeout=5)
c.request("GET", "/chunk"); r = c.getresponse(); print(r.status, r.reason, r.version, r.getheaders()[2:], r.readline(), len(r.read())); c.close()
c = http.client.HTTPConnection("127.0.0.1:8123"); c.request("PUT", "/"); r = c.getresponse(); print(r.status, r.reason)
import requests
r = requests.get(base + "/json", params={"q": "a b", "n": [1, 2]}); print(r, r.ok, r.status_code, r.url, r.json(), r.headers["content-type"], r.encoding, r.elapsed.total_seconds() < 1)
r = requests.get(base + "/moved"); print(r.url, r.history, r.json()["query"])
r = requests.post(base + "/p", json={"a": [1, None, True]}); print(r.status_code, r.reason, r.text)
r = requests.post(base + "/p", data={"a": 1, "b": "x y"}); print(r.text, bool(r))
r = requests.post(base + "/p", files={"f": ("a.txt", b"hello")}); print("multipart" in r.text, b'filename="a.txt"' in r.content)
r = requests.get(base + "/bad"); print(r, bool(r))
try: r.raise_for_status()
except requests.exceptions.HTTPError as e: print(e, e.response.status_code)
for u, t in (("http://127.0.0.1:8124/", 3), (base + "/slow", 0.1), ("noscheme", 1), ("ftp://x/", 1)):
    try: requests.get(u, timeout=t)
    except requests.RequestException as e: print(type(e).__name__, str(e)[:60], isinstance(e, ValueError))
print(b"".join(requests.get(base + "/chunk", stream=True).iter_content(7))[:12], [len(x) for x in requests.get(base + "/chunk", stream=True).iter_lines()])
with requests.Session() as x: x.headers["X-A"] = "b"; x.auth = ("u", "p"); print(x.get(base + "/z").request.headers["authorization"])
s.shutdown(); s.server_close(); worker.join(2); print("over", worker.is_alive(), len(log), *sorted(log), sep="\n")
