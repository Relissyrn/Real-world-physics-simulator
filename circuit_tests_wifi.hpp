// =============================================================================
//  circuit_tests_wifi.hpp  -  checks of the simulated Wi-Fi: who gets into it, what
//                             the boards' programs and libraries say to one another
//                             there, what the review finds, and the ready circuits
// =============================================================================
//  A part of circuit_tests.cpp, whose helpers it uses.
// =============================================================================
#pragma once

namespace {

// How what was printed differs from what should be there. In 'want' a * stands for anything within its line: times that nobody can know.
std::string differs(const std::string& printed, const std::string& want) {
    std::istringstream a(printed), b(want);
    std::string        x, y;
    for (int line = 1; std::getline(b, y); ++line) {
        if (!std::getline(a, x)) x = "(nothing)";
        size_t     at   = 0, from = 0;
        bool       same = true;
        const bool open = y.find('*') != std::string::npos;
        while (same && from <= y.size()) {
            const size_t      star = y.find('*', from);
            const std::string part = y.substr(from, star == std::string::npos ? star : star - from);
            const size_t      here = from == 0 ? (x.compare(0, part.size(), part) == 0 ? 0 : std::string::npos) : star == std::string::npos ? (x.size() >= at + part.size() ? x.size() - part.size() : std::string::npos) : x.find(part, at);
            same = here != std::string::npos && x.compare(here, part.size(), part) == 0;
            at   = same ? here + part.size() : at;
            if (star == std::string::npos) break;
            from = star + 1;
        }
        if (!same || (!open && x != y)) return say(", line %d: '", line) + x.substr(0, 200) + "' instead of '" + y.substr(0, 200) + "';";
    }
    return std::getline(a, x) && x != "(the program has ended)" ? " goes on with '" + x.substr(0, 200) + "';" : std::string();
}

// ---- Boards in one network -------------------------------------------------------------------------------------------------------------
struct Neighbours {
    Sheet       s;
    Live        l;
    std::string bad;
    explicit Neighbours(const char* router = "Lab\n12345678") {  // (its name, and its password)
        if (!router) return;
        Part r = makePart(Is::Router, {0, -60});
        r.name = "NET1", r.text = router;
        s.add(r);
    }
    void add(Is is, const char* name, const std::string& program, std::initializer_list<std::pair<const char*, double>> values = {}) {
        Part p = makePart(is, {40 * static_cast<int>(s.parts.size()), 0});
        p.name = name, p.text = program;
        if (program.find("void setup()") != std::string::npos && boardOf(is).both) p.put("language", 1.0);
        for (const auto& [key, value] : values) p.put(key, value);
        s.add(p);
    }
    void go(double seconds) {  // so long, or until all programs are over
        l.update(s);
        const auto on = [this] {
            for (size_t i = 0; i < s.parts.size(); ++i)
                if (const Computer* c = l.computer(static_cast<int>(i)); c && (!c->program().over() || (c->asleep() >= 0.0 && c->asleep() < kNever))) return true;
            return false;
        };
        for (const double end = l.time() + seconds; l.time() < end - 1e-9 && l.error().empty() && on();) l.run(std::min(0.5, end - l.time()), kPatience);
        if (!l.error().empty()) bad += " " + l.error();
    }
    std::string said(const char* name) {
        const Computer& c = *l.computer(placeOf(s, name));
        std::string     t = linesOf(c.program().printed());
        if (const ScriptError& e = c.mistake(); !e.text.empty()) t += say("(mistake in line %d: ", e.line) + e.text + ")\n";
        return t;
    }
    void says(const char* name, const std::string& want) {  // its program has to have printed just this
        if (const std::string d = differs(said(name), want); !d.empty()) bad += std::string(" ") + name + d;
    }
    void tells(const char* title, const char* what) { result(bad.empty(), title, bad.empty() ? std::string(what) : bad); }
};

// What a sketch and a program in MicroPython begin with that want to get in.
const char* const kSketchIn = R"cpp(#include <WiFi.h>
void in() {
  Serial.begin(115200);
  WiFi.begin("Lab", "12345678");
  while (WiFi.status() != WL_CONNECTED) delay(100);
}
)cpp";
const char* const kMicroIn = R"py(import network, time
w = network.WLAN(network.STA_IF)
w.active(True)
w.connect("Lab", "12345678")
while not w.isconnected():
    time.sleep(0.1)
)py";

void testJoining() {
    // By the right words one gets in, and nobody else; who has been in comes back when the router does.
    const auto asks = [](const char* name, const char* word) {
        return std::string("import network, time\nw = network.WLAN(network.STA_IF)\nw.active(True)\nw.connect(\"") + name + "\", \"" + word + R"py(")
while w.status() == network.STAT_CONNECTING:
    time.sleep(0.1)
print(w.isconnected(), {network.STAT_GOT_IP: "in", network.STAT_WRONG_PASSWORD: "wrong password", network.STAT_NO_AP_FOUND: "nobody has this name"}.get(w.status(), w.status()))
if w.isconnected():
    print(w.ifconfig(), w.config("mac").hex(), round(w.status("rssi") / 5) * 5)
    while w.isconnected():
        time.sleep(0.1)
    print("lost at %d s" % (time.ticks_ms() // 1000))
    while not w.isconnected():  # (an ESP32 looks for it by itself, a Pico W wants to be told)
        time.sleep(1)
        if w.config("mac")[0] == 0x28 and w.status() not in (network.STAT_CONNECTING, network.STAT_GOT_IP):
            w.connect("Lab", "12345678")
    print("back:", time.ticks_ms() < 16000)
)py";
    };
    Neighbours n;
    n.add(Is::Esp32, "ESP1", asks("Lab", "12345678"), {{"metres", 1.0}});
    n.add(Is::Esp32, "ESP2", asks("Lab", "87654321"));
    n.add(Is::Esp32, "ESP3", asks("Cellar", "12345678"));
    n.add(Is::Esp32, "ESP4", asks("Lab", "12345678"), {{"metres", 300.0}});
    n.add(Is::PicoW, "PICO1", asks("Lab", "12345678"), {{"metres", 10.0}});
    n.add(Is::Pico, "PICO2", "import network");
    n.add(Is::Pi5, "PI1", "import socket, subprocess\nprint(socket.gethostname(), subprocess.check_output(['hostname', '-I'], text=True).strip(), socket.gethostbyname('router'))\n"
                          "print(subprocess.run(['iwgetid', '-r'], capture_output=True, text=True).stdout.strip())\n");
    n.add(Is::Esp32, "ESP5", std::string(kSketchIn) + R"cpp(
void setup() {
  in();
  Serial.println(WiFi.localIP());
  Serial.println(WiFi.SSID() + " " + WiFi.macAddress() + " " + (WiFi.RSSI() - 2) / 5 * 5);
  while (WiFi.status() == WL_CONNECTED) delay(100);
  Serial.println(WiFi.status() == WL_CONNECTION_LOST || WiFi.status() == WL_DISCONNECTED ? "lost" : "?");
  while (WiFi.status() != WL_CONNECTED) delay(100);
  Serial.println("back");
}
void loop() { delay(1000); }
)cpp", {{"metres", 1.0}});
    n.go(6.0);
    partOf(n.s, "NET1").put("on", 0.0), n.go(3.0);
    partOf(n.s, "NET1").put("on", 1.0), n.go(7.0);
    n.says("ESP1", "True in\n('192.168.1.141', '255.255.255.0', '192.168.1.1', '192.168.1.1') 246f2800008d -20\nlost at 6 s\nback: True\n");
    n.says("ESP2", "False wrong password\n");
    n.says("ESP3", "False nobody has this name\n");
    n.says("ESP4", "False nobody has this name\n");
    n.says("PICO1", "True in\n('192.168.1.121', '255.255.255.0', '192.168.1.1', '192.168.1.1') 28cdc1000079 -50\nlost at 6 s\nback: True\n");
    n.says("PICO2", "line 1: ImportError: no module named 'network' (a Pico has no radio: a Pico W has one)\n(mistake in line 1: *)\n");
    n.says("PI1", "raspberrypi 192.168.1.101 192.168.1.1\nLab\n");
    n.says("ESP5", "192.168.1.145\nLab 24:6F:28:00:00:91 -20\nlost\nback\n");
    n.tells("Wi-Fi: who gets in, and who does not", "a password, a name and a distance that do not do; whoever was in comes back with the router");
}

void testNetworkErrors() {
    // A door that is closed, an address where nobody is, a name that nobody has, somebody who does not answer, and no network at all.
    const std::string python = R"py(import errno, socket, time
def t(name, f):
    begin = time.monotonic()
    try: f(); print(name, "went", round(time.monotonic() - begin, 1))
    except OSError as e: print(name, type(e).__name__, errno.errorcode.get(e.errno, e.errno), round(time.monotonic() - begin, 1))
def call(who, port, wait=None):
    s = socket.socket(); s.settimeout(wait); s.connect((who, port)); return s
)py";
    const std::string tests = R"py(
t("closed", lambda: call("192.168.1.142", 81))
t("nobody", lambda: call("192.168.1.77", 80))
t("name", lambda: call("nobody.local", 80))
t("silent", lambda: call("192.168.1.142", 80, 0.5).recv(5))
t("outside", lambda: call("203.0.113.7", 80, 2))
)py";
    Neighbours n;
    n.add(Is::Pi4, "PI1", python + "time.sleep(4)" + tests);
    n.add(Is::Esp32, "ESP1", std::string(kMicroIn) + "import errno, socket\ntime.sleep(3)\ndef t(name, f):\n    begin = time.ticks_ms()\n    try:\n        f()\n        print(name, \"went\")\n    except OSError as e:\n"
                             "        print(name, errno.errorcode.get(e.errno, e.errno), time.ticks_diff(time.ticks_ms(), begin) // 500 / 2)\n"
                             "def call(who, port, wait=None):\n    s = socket.socket()\n    s.settimeout(wait)\n    s.connect(socket.getaddrinfo(who, port)[0][-1])\n    return s\n" + tests);
    n.add(Is::Esp32, "ESP2", std::string(kSketchIn) + "WiFiServer server(80);\nvoid setup() { in(); server.begin(); Serial.println(\"open\"); }\nvoid loop() { delay(1000); }\n");
    n.add(Is::Esp32, "ESP3", std::string(kSketchIn) + R"cpp(
void ask(const char* who, int port) {
  WiFiClient c;
  unsigned long begin = millis();
  bool on = c.connect(who, port);
  Serial.printf("%s:%d %s after %.1f s\n", who, port, on ? "on" : "off", (millis() - begin) / 1000.0);
}
void setup() { in(); delay(3000); ask("192.168.1.142", 80); ask("192.168.1.142", 81); ask("192.168.1.77", 80); ask("nobody.local", 80); }
void loop() { delay(1000); }
)cpp");
    n.add(Is::Pi5, "PI2", python + "t('no net', lambda: call('192.168.1.142', 80))\n", {{"metres", 900.0}});
    n.go(16.0);
    n.says("PI1", "closed ConnectionRefusedError ECONNREFUSED *\nnobody OSError EHOSTUNREACH 3.0\nname gaierror -2 *\nsilent TimeoutError None 0.*\noutside *\n");
    n.says("ESP1", "closed ECONNRESET 0.0\nnobody ECONNABORTED *\nname -202 *\nsilent ETIMEDOUT 0.5\noutside *\n");
    n.says("ESP2", "open\n");
    n.says("ESP3", "192.168.1.142:80 on after 0.0 s\n192.168.1.142:81 off after 0.0 s\n192.168.1.77:80 off after 3.0 s\nnobody.local:80 off after *\n");
    n.says("PI2", "no net OSError ENETUNREACH 0.0\n");
    n.tells("Wi-Fi: calls that fail do so as on real boards", "refused, nobody there, no such name, no answer, no network: the errors of Linux, MicroPython and the ESP32's libraries");
}

void testTransfer() {
    // 300,000 bytes from a Raspberry Pi to an ESP32 and back come whole and in order, no faster than the radio of an ESP32 can.
    Neighbours n;
    n.add(Is::Pi5, "PI1", R"py(import hashlib, socket, threading, time
data = bytes((i * i >> 3) & 255 for i in range(300000))
s = socket.create_server(("", 5000))
c, who = s.accept()
begin = time.monotonic()
threading.Thread(target=c.sendall, args=(data,)).start()  # (both ends would wait for each other if it did not listen meanwhile)
back = b""
while len(back) < len(data):
    back += c.recv(8192)
print(who[0], back == data, 0.3 < time.monotonic() - begin < 3.0, hashlib.sha256(data).hexdigest()[:8])
)py");
    n.add(Is::Esp32, "ESP1", std::string(kMicroIn) + R"py(import socket, hashlib
time.sleep(1)
s = socket.socket()
s.connect(socket.getaddrinfo("raspberrypi.local", 5000)[0][-1])
h, n, b = hashlib.sha256(), 0, bytearray(2048)
while n < 300000:
    k = s.readinto(b, min(2048, 300000 - n))
    h.update(memoryview(b)[:k])
    s.write(memoryview(b)[:k])
    n += k
print(n, h.digest()[:4].hex())
)py");
    n.go(8.0);
    n.says("PI1", "192.168.1.141 True True 94cd1d1b\n"), n.says("ESP1", "300000 94cd1d1b\n");
    n.tells("Wi-Fi: 300,000 bytes there and back", "whole, in order, and as fast as the slower radio");
}

// ---- The web ---------------------------------------------------------------------------------------------------------------------------
const char* const kWebSketch = R"cpp(#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>
#include <uri/UriBraces.h>
WebServer server(80);
const char page[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<h1>Hello from ESP32!</h1><p class="big">%d</p>)rawliteral";
int asked = 0;
void root() {
  char text[200];
  snprintf(text, sizeof(text), page, ++asked);
  server.send(200, "text/html", text);
}
void lost() {
  String message = "File Not Found\nURI: " + server.uri() + "\nMethod: " + (server.method() == HTTP_GET ? "GET" : "POST");
  for (uint8_t i = 0; i < server.args(); i++) message += "\n" + server.argName(i) + ": " + server.arg(i);
  server.send(404, "text/plain", message);
}
void setup() {
  Serial.begin(115200);
  WiFi.mode(WIFI_STA);
  WiFi.begin("Lab", "12345678");
  while (WiFi.status() != WL_CONNECTED) delay(500);
  if (MDNS.begin("lamp")) Serial.println("mDNS on");
  server.on("/", root);
  server.on(UriBraces("/users/{}"), []() { server.send(200, "text/plain", "User: '" + server.pathArg(0) + "'"); });
  server.on("/set", HTTP_POST, []() {
    JsonDocument in, out;
    if (deserializeJson(in, server.arg("plain"))) return server.send(400, "text/plain", "no JSON");
    out["was"] = in["led"].as<bool>();
    out["sum"] = in["v"][0].as<int>() + in["v"][1].as<int>();
    String text;
    serializeJson(out, text);
    Serial.println("got " + server.arg("plain") + " from " + server.client().remoteIP().toString());
    server.send(201, "application/json", text);
  });
  server.on("/secret", []() {
    if (!server.authenticate("admin", "esp32")) return server.requestAuthentication();
    server.send(200, "text/plain", "Login OK");
  });
  server.on("/away", []() { server.sendHeader("Location", "/users/you", true); server.send(302, "text/plain", ""); });
  server.onNotFound(lost);
  server.begin();
}
void loop() { server.handleClient(); delay(2); }
)cpp";

void testWebServer() {
    Neighbours n;
    n.add(Is::Esp32, "ESP1", kWebSketch);
    n.add(Is::Pi5, "PI1", R"py(import json, requests, time, urllib.request
while True:
    try: requests.get("http://lamp.local/users/first", timeout=2); break
    except requests.ConnectionError: time.sleep(0.5)
with requests.Session() as s:
    r = s.get("http://lamp.local/"); print(r.status_code, r.reason, r.headers["Content-Type"], r.headers["Content-Length"], r.text.splitlines()[-1], r.elapsed.total_seconds() < 0.2)
    r = s.post("http://lamp.local/set", json={"led": True, "v": [40, 2]}); print(r.status_code, r.json())
    print(s.post("http://lamp.local/set", data="{led").text, s.get("http://lamp.local/secret").status_code, s.get("http://lamp.local/secret", auth=("admin", "esp32")).text)
    r = s.get("http://lamp.local/away"); print(r.url, [h.status_code for h in r.history], r.text)
    print(repr(s.get("http://lamp.local/no/where", params={"a": 1, "b": "two words"}).text))
with urllib.request.urlopen("http://192.168.1.141/users/ann") as r: print(r.status, r.read())
)py");
    n.add(Is::PicoW, "PICO1", std::string(kMicroIn) + R"py(import urequests
time.sleep(5)
r = urequests.get("http://192.168.1.141/users/pico")
print(r.status_code, r.reason, r.text)
r.close()
r = urequests.post("http://192.168.1.141/set", json={"led": False, "v": [1, 2]}, headers={"X-Lab": "yes"})
print(r.status_code, r.json()["sum"])
r.close()
)py");
    n.add(Is::Esp32, "ESP2", std::string(kSketchIn) + R"cpp(#include <HTTPClient.h>
void show(HTTPClient& http, int code) { Serial.printf("%d %s\n", code, code > 0 ? http.getString().c_str() : http.errorToString(code).c_str()); http.end(); }
void setup() {
  in(); delay(5500);
  HTTPClient http;
  http.begin("http://192.168.1.141/users/esp"); show(http, http.GET());
  http.begin("http://192.168.1.141/set"); http.addHeader("Content-Type", "application/json"); show(http, http.POST("{\"led\":true,\"v\":[5,6]}"));
  http.begin("http://192.168.1.141/nothing?x=1"); show(http, http.GET());
  http.begin("http://192.168.1.141:8080/"); show(http, http.GET());
}
void loop() { delay(1000); }
)cpp");
    n.go(10.0);
    n.says("ESP1", "mDNS on\ngot {\"led\": true, \"v\": [40, 2]} from 192.168.1.101\ngot {\"led\": false, \"v\": [1, 2]} from 192.168.1.121\ngot {\"led\":true,\"v\":[5,6]} from 192.168.1.142\n");
    n.says("PI1", "200 OK text/html 62 <h1>Hello from ESP32!</h1><p class=\"big\">1</p> True\n201 {'was': True, 'sum': 42}\nno JSON 401 Login OK\nhttp://lamp.local/users/you [302] User: 'you'\n"
                  "'File Not Found\\nURI: /no/where\\nMethod: GET\\na: 1\\nb: two words'\n200 b\"User: 'ann'\"\n");
    n.says("PICO1", "200 b'OK' User: 'pico'\n201 3\n");
    n.says("ESP2", "200 User: 'esp'\n201 {\"was\":true,\"sum\":11}\n404 File Not Found\nURI: /nothing\nMethod: GET\nx: 1\n-1 connection refused\n");
    n.tells("A sketch's web server, asked by three kinds of boards", "WebServer, mDNS and ArduinoJson; requests, urllib, urequests and HTTPClient");
}

const char* const kFlask = R"py(from flask import Flask, request, jsonify, render_template_string, redirect, url_for, abort, session, flash, get_flashed_messages, Response, Blueprint
import logging, time
logging.getLogger("werkzeug").setLevel(logging.ERROR)
app = Flask(__name__)
app.secret_key = "secret"
state = {"led": False}
@app.after_request
def end(r): r.headers["X-Lab"] = "yes"; return r
@app.route("/")
def index(): return render_template_string("<h1>{{ title }}</h1>{% for m in get_flashed_messages() %}[{{ m }}]{% endfor %}<a href='{{ url_for('led', on=1) }}'>{{ request.args.get('q', '-') }} {{ session.get('n', 0) }}</a>", title="<Lab>")
@app.route("/led/<int:on>", methods=["GET", "POST"])
def led(on): state["led"] = bool(on); flash("led %d" % on); session["n"] = session.get("n", 0) + 1; return redirect(url_for("index"))
@app.route("/api/<name>")
def api(name): return jsonify(name=name, n=request.args.get("n", 1, type=int), led=state["led"])
@app.route("/json", methods=["POST"])
def js(): return {"got": request.json["a"]}, 201
@app.route("/form", methods=["POST"])
def form(): return "%s %s" % (request.form["user"], request.form.getlist("x"))
@app.route("/teapot")
def tea(): abort(418)
@app.route("/crash")
def crash(): return state["no"]
@app.route("/stream")
def stream():
    def parts():
        for i in range(3): yield "part %d\n" % i; time.sleep(0.05)
    return Response(parts(), mimetype="text/plain")
@app.errorhandler(404)
def lost(e): return "nothing at " + request.path, 404
two = Blueprint("two", __name__, url_prefix="/two")
@two.route("/x")
def x(): return url_for(".x", a=1)
app.register_blueprint(two)
app.run(host="0.0.0.0", port=5000)
)py";
void testFlask() {
    Neighbours n;
    n.add(Is::Pi5, "PI1", kFlask);
    n.add(Is::Pi4, "PI2", R"py(import requests, time
b = "http://192.168.1.101:5000"
time.sleep(1.5)
s = requests.Session()
for path in ("/", "/?q=<b>", "/api/pi?n=7", "/api/pi?n=z", "/teapot", "/nothing", "/two/x", "/crash"):
    r = s.get(b + path); print(path, r.status_code, r.headers["Content-Type"], r.headers["X-Lab"], repr(r.text if len(r.text) < 90 else r.text.splitlines()[1]))
print(s.get(b + "/led/1").text, s.post(b + "/led/0").text, s.get(b + "/").text, sep="\n")
r = s.post(b + "/json", json={"a": [1, 2]}); print(r.status_code, r.json(), s.post(b + "/json", data="x").status_code)
print(s.post(b + "/form", data={"user": "me", "x": ["1", "2"]}).text, s.post(b + "/form").status_code, s.put(b + "/form").status_code, s.head(b + "/").headers["Content-Length"])
with s.get(b + "/stream", stream=True) as r: print([line for line in r.iter_lines(decode_unicode=True)])
)py");
    n.add(Is::Esp32, "ESP1", std::string(kSketchIn) + R"cpp(#include <HTTPClient.h>
#include <ArduinoJson.h>
void setup() {
  in(); delay(4000);
  HTTPClient http;
  http.begin("http://192.168.1.101:5000/api/esp?n=5");
  int code = http.GET();
  JsonDocument doc;
  deserializeJson(doc, http.getString());
  Serial.printf("%d %s %d\n", code, doc["name"].as<const char*>(), doc["n"].as<int>());
}
void loop() { delay(1000); }
)cpp");
    n.go(8.0);
    n.says("PI2", "/ 200 text/html; charset=utf-8 yes \"<h1>&lt;Lab&gt;</h1><a href='/led/1'>- 0</a>\"\n/?q=<b> 200 text/html; charset=utf-8 yes \"<h1>&lt;Lab&gt;</h1><a href='/led/1'>&lt;b&gt; 0</a>\"\n"
                  "/api/pi?n=7 200 application/json yes '{\"led\":false,\"n\":7,\"name\":\"pi\"}\\n'\n/api/pi?n=z 200 application/json yes '{\"led\":false,\"n\":1,\"name\":\"pi\"}\\n'\n"
                  "/teapot 418 text/html; charset=utf-8 yes '<html lang=en>'\n/nothing 404 text/html; charset=utf-8 yes 'nothing at /nothing'\n/two/x 200 text/html; charset=utf-8 yes '/two/x?a=1'\n"
                  "/crash 500 text/html; charset=utf-8 yes '<html lang=en>'\n"
                  "<h1>&lt;Lab&gt;</h1>[led 1]<a href='/led/1'>- 1</a>\n<h1>&lt;Lab&gt;</h1>[led 0]<a href='/led/1'>- 2</a>\n<h1>&lt;Lab&gt;</h1><a href='/led/1'>- 2</a>\n"
                  "201 {'got': [1, 2]} 415\nme ['1', '2'] 400 405 44\n['part 0', 'part 1', 'part 2']\n");
    n.says("ESP1", "200 esp 5\n");
    if (n.said("PI1").find("KeyError: 'no'") == std::string::npos) n.bad += " the page that fails has not been told of;";
    n.tells("Flask on a Raspberry Pi", "routes, templates, sessions, JSON, forms, errors and streams, asked by another Raspberry Pi and an ESP32");
}

// ---- Messages ----------------------------------------------------------------------------------------------------------------------------
void testMqtt() {
    Neighbours n;
    n.add(Is::Esp32, "ESP1", R"cpp(#include <WiFi.h>
#include <PubSubClient.h>
WiFiClient net;
PubSubClient client(net);
void got(char* topic, byte* payload, unsigned int length) {
  String text;
  for (unsigned int i = 0; i < length; i++) text += (char)payload[i];
  Serial.printf("[%s] %s\n", topic, text.c_str());
}
void setup() {
  Serial.begin(115200);
  WiFi.begin("Lab", "12345678");
  while (WiFi.status() != WL_CONNECTED) delay(100);
  client.setServer("test.mosquitto.org", 1883);
  client.setKeepAlive(4);
  client.setCallback(got);
  while (!client.connect("esp", "lab/esp", 1, true, "gone")) delay(500);
  client.subscribe("lab/+/lamp");
  client.publish("lab/esp", "here", true);
}
void loop() {
  static bool on = true;
  if (on && !client.connected()) on = false, Serial.printf("off %d\n", client.state());
  client.loop();
  delay(5);
}
)cpp");
    n.add(Is::PicoW, "PICO1", std::string(kMicroIn) + R"py(from umqtt.simple import MQTTClient
def got(topic, msg): print("got", topic, msg)
c = MQTTClient("pico", "192.168.1.1", keepalive=30)
c.set_callback(got)
c.connect()
c.subscribe(b"lab/#")
c.publish("lab/pico/temperature", "21.5", retain=True)
time.sleep(3)
c.publish(b"lab/pico/lamp", b"on", qos=1)
for i in range(60):
    c.check_msg()
    time.sleep(0.1)
c.disconnect()
print("end")
)py");
    n.add(Is::Pi4, "PI1", R"py(import paho.mqtt.client as mqtt, paho.mqtt.subscribe as subscribe, time
time.sleep(6)
def on_connect(client, userdata, flags, code, properties): print("connected", code, code == 0); client.subscribe([("lab/#", 1)])
def on_message(client, userdata, m): print(m.topic, m.payload.decode(), m.qos, m.retain)
c = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
c.on_connect, c.on_message = on_connect, on_message
c.connect("router", 1883)
c.loop_start()
time.sleep(1)
i = c.publish("lab/pi/lamp", "off", qos=1); i.wait_for_publish(); time.sleep(0.5); print("sent", i.rc)
while subscribe.simple("lab/esp", hostname="router").payload == b"here": time.sleep(0.5)
c.loop_stop(); c.disconnect()
print(mqtt.topic_matches_sub("a/+/c", "a/b/c"), mqtt.topic_matches_sub("a/#", "b"))
)py");
    n.go(10.0);
    partOf(n.s, "ESP1").put("metres", 500.0), n.go(10.0);  // it is carried away: after a while the broker tells its last will
    n.says("ESP1", "[lab/pico/lamp] on\n[lab/pi/lamp] off\noff *\n");
    n.says("PICO1", "got b'lab/esp' b'here'\ngot b'lab/pico/temperature' b'21.5'\ngot b'lab/pico/lamp' b'on'\ngot b'lab/pi/lamp' b'off'\nend\n");
    n.says("PI1", "connected Success True\nlab/esp here 0 True\nlab/pico/temperature 21.5 0 True\nlab/pi/lamp off 1 False\nsent 0\nlab/esp gone 1 False\nTrue False\n");
    n.tells("MQTT between three kinds of boards", "PubSubClient, umqtt and paho: what is kept, what is for many names, and the last will of a board that is carried away");
}

// From radio to radio, and without a router: to one, to one who is too far away, and to all.
void testRadios() {
    Neighbours n(nullptr);
    n.add(Is::Esp32, "ESP1", R"cpp(#include <esp_now.h>
#include <WiFi.h>
uint8_t two[] = {0x24, 0x6F, 0x28, 0x00, 0x00, 0x8E}, four[] = {0x24, 0x6F, 0x28, 0x00, 0x00, 0x90}, all[] = {255, 255, 255, 255, 255, 255};
struct Message { char name[32]; int b; float c; bool d; };
Message m = {"hello", 7, 1.5, true};
void sent(const wifi_tx_info_t* info, esp_now_send_status_t status) { Serial.printf("%02X %s\n", info->des_addr[5], status == ESP_NOW_SEND_SUCCESS ? "got it" : "did not get it"); }
void got(const esp_now_recv_info_t* from, const uint8_t* data, int n) { Serial.printf("%02X says %.*s\n", from->src_addr[5], n, (const char*)data); }
void send(const uint8_t* mac) {
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, mac, 6);
  if (esp_now_add_peer(&peer) != ESP_OK) Serial.println("no peer");
  esp_now_send(mac, (uint8_t*)&m, sizeof(m));
  m.b++;
  delay(100);
}
void setup() {
  Serial.begin(115200);
  WiFi.mode(WIFI_STA);
  Serial.println(WiFi.macAddress());
  if (esp_now_send(two, (uint8_t*)&m, sizeof(m)) == ESP_ERR_ESPNOW_NOT_INIT) Serial.println("not yet");
  if (esp_now_init() != ESP_OK) return;
  esp_now_register_send_cb(sent);
  esp_now_register_recv_cb(got);
  delay(500);
  send(two); send(four); send(all);
}
void loop() { delay(1000); }
)cpp");
    n.add(Is::Esp32, "ESP2", R"cpp(#include <esp_now.h>
#include <WiFi.h>
struct Message { char name[32]; int b; float c; bool d; } m;
void got(const esp_now_recv_info_t* from, const uint8_t* data, int n) {
  memcpy(&m, data, sizeof(m));
  Serial.printf("%d bytes from %02X: %s %d %.1f %d%s\n", n, from->src_addr[5], m.name, m.b, m.c, m.d, from->des_addr[5] == 255 ? " for all" : "");
}
void setup() { Serial.begin(115200); WiFi.mode(WIFI_STA); esp_now_init(); esp_now_register_recv_cb(got); }
void loop() { delay(1000); }
)cpp");
    n.add(Is::Esp32, "ESP3", R"py(import network, espnow, struct
w = network.WLAN(network.STA_IF)
w.active(True)
e = espnow.ESPNow()
e.active(True)
host, msg = e.recv()
name, b, c, d = struct.unpack("<32sif?", msg[:41])
print(host.hex(), len(msg), name.rstrip(b"\0"), b, c, d)
e.add_peer(host)
print(e.send(host, b"thanks"), e.recv(300))
)py");
    n.add(Is::Esp32, "ESP4", "import network, espnow\nnetwork.WLAN(network.STA_IF).active(True)\ne = espnow.ESPNow()\ne.active(True)\nprint(e.recv(1500))\n", {{"metres", 600.0}});
    n.go(2.5);
    n.says("ESP1", "24:6F:28:00:00:8D\nnot yet\n8E got it\n90 did not get it\nFF got it\n8F says thanks\n");
    n.says("ESP2", "44 bytes from 8D: hello 7 1.5 1\n44 bytes from 8D: hello 9 1.5 1 for all\n");
    n.says("ESP3", "246f2800008d 44 b'hello' 9 1.5 True\nTrue (None, None)\n"), n.says("ESP4", "(None, None)\n");
    n.tells("ESP-NOW: from radio to radio", "to one, to one who is too far away, to all, and an answer from MicroPython");
}

// An ESP32 is itself the network that others join.
void testAccessPoint() {
    Neighbours n(nullptr);
    n.add(Is::Esp32, "ESP1", R"cpp(#include <WiFi.h>
#include <WebServer.h>
WebServer server(80);
void got(WiFiEvent_t event, WiFiEventInfo_t info) { Serial.printf("%02X has joined\n", info.wifi_ap_staconnected.mac[5]); }
void setup() {
  Serial.begin(115200);
  pinMode(2, OUTPUT);
  WiFi.onEvent(got, ARDUINO_EVENT_WIFI_AP_STACONNECTED);
  Serial.println(WiFi.softAP("Lamp", "secret123"));
  Serial.println(WiFi.softAPIP());
  server.on("/", [] { server.send(200, "text/html", "Click <a href=\"/on\">here</a>"); });
  server.on("/on", HTTP_GET, []() { digitalWrite(2, HIGH); server.send(200, "text/plain", String(WiFi.softAPgetStationNum()) + " in, lamp " + digitalRead(2)); });
  server.begin();
}
void loop() { server.handleClient(); delay(1); }
)cpp");
    n.add(Is::PicoW, "PICO1", R"py(import network, time, urequests
w = network.WLAN(network.STA_IF)
w.active(True)
print([(name, level) for name, mac, channel, rssi, level, hidden in w.scan()])
w.connect("Lamp", "secret123")
while w.status() == network.STAT_CONNECTING or not w.isconnected():
    time.sleep(0.1)
print(w.ifconfig())
for path in ("/", "/on"):
    r = urequests.get("http://192.168.4.1" + path)
    print(r.status_code, r.text)
    r.close()
)py");
    n.add(Is::Esp32, "ESP2", R"cpp(#include <WiFiManager.h>
void setup() {
  Serial.begin(115200);
  WiFi.mode(WIFI_STA);
  WiFiManager wm;
  wm.setDebugOutput(false);
  wm.setConfigPortalTimeout(30);
  wm.setAPCallback([](WiFiManager* m) { Serial.println("setup page of " + m->getConfigPortalSSID()); });
  Serial.println(wm.autoConnect("Setup", "password") ? "in " + WiFi.SSID() : "nobody has come");
}
void loop() { delay(1000); }
)cpp");
    n.add(Is::Esp32, "ESP3", R"py(import network, time, socket, requests
w = network.WLAN(network.STA_IF)
w.active(True)
while "Setup" not in [n[0].decode() for n in w.scan()]:
    time.sleep(0.5)
w.connect("Setup", "password")
while not w.isconnected():
    time.sleep(0.1)
print(socket.getaddrinfo("whatever.example.com", 80)[0][-1])
r = requests.get("http://192.168.4.1/wifisave?s=Lamp&p=secret123")
print(r.status_code)
r.close()
)py");
    n.go(14.0);
    n.says("ESP1", "1\n192.168.4.1\n*\n*\n"), n.says("PICO1", "[(b'Lamp', *)*\n('192.168.4.*', '255.255.255.0', '192.168.4.1', *)\n200 Click <a href=\"/on\">here</a>\n200 * in, lamp 1\n");
    n.says("ESP2", "setup page of Setup\nin Lamp\n"), n.says("ESP3", "('192.168.4.1', 80)\n200\n");
    n.tells("An ESP32 as a network of its own", "others join it and get its page; another one is told the password at its setup page (WiFiManager)");
}

// WebSockets between the libraries of sketches and those of Python.
void testWebSockets() {
    Neighbours n;
    n.add(Is::Esp32, "ESP1", std::string(kSketchIn) + R"cpp(#include <WebSocketsServer.h>
WebSocketsServer ws(81);
void event(uint8_t num, WStype_t type, uint8_t* payload, size_t length) {
  switch (type) {
    case WStype_DISCONNECTED: Serial.printf("[%u] gone\n", num); break;
    case WStype_CONNECTED: Serial.printf("[%u] from %s: %s\n", num, ws.remoteIP(num).toString().c_str(), (const char*)payload); ws.sendTXT(num, "welcome"); break;
    case WStype_TEXT: Serial.printf("[%u] says %s\n", num, (const char*)payload); ws.broadcastTXT("for all"); break;
    case WStype_BIN: ws.sendBIN(num, payload, length); break;
    default: break;
  }
}
void setup() { in(); ws.begin(); ws.onEvent(event); }
void loop() { ws.loop(); }
)cpp");
    n.add(Is::Esp32, "ESP2", std::string(kSketchIn) + R"cpp(#include <ESPAsyncWebServer.h>
AsyncWebServer server(80);
AsyncWebSocket ws("/ws");
bool lit = false;
void event(AsyncWebSocket* server, AsyncWebSocketClient* client, AwsEventType type, void* arg, uint8_t* data, size_t len) {
  if (type == WS_EVT_CONNECT) Serial.printf("#%u from %s\n", client->id(), client->remoteIP().toString().c_str());
  else if (type == WS_EVT_DISCONNECT) Serial.printf("#%u gone\n", client->id());
  else if (type == WS_EVT_DATA) {
    AwsFrameInfo* info = (AwsFrameInfo*)arg;
    if (!info->final || info->index || info->len != len || info->opcode != WS_TEXT) return;
    data[len] = 0;
    if (strcmp((char*)data, "toggle") == 0) lit = !lit, ws.textAll(String("lit ") + lit);
  }
}
String fill(const String& name) { return name == "STATE" ? String(lit ? "ON" : "OFF") : String(); }
void setup() {
  in();
  ws.onEvent(event);
  server.addHandler(&ws);
  server.on("/", HTTP_GET, [](AsyncWebServerRequest* r) { r->send(200, "text/html", "<p>%STATE%</p>", fill); });
  server.on("/get", HTTP_GET, [](AsyncWebServerRequest* r) { r->send(200, "text/plain", r->hasParam("m") ? r->getParam("m")->value() : String("nothing")); });
  server.onNotFound([](AsyncWebServerRequest* r) { r->send(404, "text/plain", "no " + r->url()); });
  server.begin();
}
void loop() { ws.cleanupClients(); delay(10); }
)cpp");
    n.add(Is::Pi5, "PI1", R"py(import asyncio, requests, time, websockets
from websockets.sync.client import connect
time.sleep(3)
with connect("ws://192.168.1.141:81/chat") as ws:
    print(ws.recv())
    ws.send("hello"); print(ws.recv())
    ws.send(bytes(range(250)) * 4); print(ws.recv() == bytes(range(250)) * 4)
b = "http://192.168.1.142"
print(requests.get(b + "/").text, requests.get(b + "/get", params={"m": "a b"}).text, requests.get(b + "/x").text)
with connect("ws://192.168.1.142/ws") as ws:
    ws.send("toggle"); print(ws.recv())
    ws.send("toggle"); print(ws.recv())
    ws.send("toggle"); print(ws.recv(), requests.get(b + "/").text)
async def talk(ws):
    async for m in ws:
        await ws.send(m.upper() if isinstance(m, str) else m)
        if m == "bye": break
    done.set()
async def main():
    global done
    done = asyncio.Event()
    async with websockets.serve(talk, "", 8765): await done.wait()
    print("served")
asyncio.run(main())
)py");
    n.add(Is::Esp32, "ESP3", std::string(kSketchIn) + R"cpp(#include <WebSocketsClient.h>
WebSocketsClient ws;
int step = 0;
void event(WStype_t type, uint8_t* payload, size_t length) {
  if (type == WStype_CONNECTED) Serial.printf("on %s\n", (const char*)payload), ws.sendTXT("one");
  if (type == WStype_TEXT) { Serial.printf("got %s\n", (const char*)payload); if (++step == 1) ws.sendTXT("bye"); }
}
void setup() { in(); ws.begin("192.168.1.101", 8765, "/up"); ws.onEvent(event); ws.setReconnectInterval(500); }
void loop() { ws.loop(); }
)cpp");
    n.go(8.0);
    n.says("ESP1", "[0] from 192.168.1.101: /chat\n[0] says hello\n[0] gone\n"), n.says("ESP2", "#1 from 192.168.1.101\n#1 gone\n");
    n.says("PI1", "welcome\nfor all\nTrue\n<p>OFF</p> a b no /x\nlit 1\nlit 0\nlit 1 <p>ON</p>\nserved\n"), n.says("ESP3", "on /up\ngot ONE\ngot BYE\n");
    n.tells("WebSockets", "WebSocketsServer, WebSocketsClient, ESPAsyncWebServer and Python's websockets understand one another");
}

// The time from a server, zones, and datagrams to one and to all.
void testTimeAndDatagrams() {
    Neighbours n;
    n.add(Is::Esp32, "ESP1", std::string(kSketchIn) + R"cpp(#include <WiFiUdp.h>
#include "time.h"
WiFiUDP udp;
char buffer[64];
void show() {
  struct tm now;
  if (!getLocalTime(&now)) { Serial.println("no time"); return; }
  Serial.println(&now, "%A, %d %B %Y %H:%M");
}
void setup() {
  in();
  Serial.println(time(nullptr) < 100);
  configTime(7200, 3600, "pool.ntp.org");
  show();
  configTzTime("EST5EDT,M3.2.0,M11.1.0", "time.nist.gov");
  delay(300);
  show();
  udp.begin(4210);
}
void loop() {
  if (int size = udp.parsePacket()) {
    int n = udp.read(buffer, sizeof(buffer) - 1);
    buffer[n] = 0;
    Serial.printf("%d bytes from %s: %s\n", size, udp.remoteIP().toString().c_str(), buffer);
    udp.beginPacket(udp.remoteIP(), udp.remotePort());
    udp.print("got ");
    udp.print(n);
    udp.endPacket();
  }
  delay(5);
}
)cpp");
    n.add(Is::PicoW, "PICO1", std::string(kMicroIn) + R"py(import ntptime, machine, socket
print(time.localtime()[0] < 2026)
ntptime.settime()
print(time.localtime()[:5], machine.RTC().datetime()[:4])
time.sleep(3)
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.settimeout(1)
s.sendto(b"hello", ("192.168.1.141", 4210))
print(s.recvfrom(100))
s.sendto(b"nobody", ("192.168.1.141", 4211))
try:
    s.recvfrom(100)
except OSError as e:
    print(e.errno)
)py");
    n.add(Is::Pi4, "PI1", R"py(import datetime, ntplib, socket, time
r = ntplib.NTPClient().request("pool.ntp.org")
print(datetime.datetime.fromtimestamp(r.tx_time, datetime.timezone.utc).strftime("%Y-%m-%d %H:%M"), abs(r.offset) < 1, r.stratum > 0)
time.sleep(6)
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
s.settimeout(1)
s.sendto("to all \u00e4".encode(), ("255.255.255.255", 4210))
print(s.recvfrom(100))
)py");
    n.go(9.0);
    n.says("ESP1", "1\nThursday, 01 January 2026 15:00\nThursday, 01 January 2026 07:00\n5 bytes from 192.168.1.121: hello\n9 bytes from 192.168.1.101: to all \xc3\xa4\n");
    n.says("PICO1", "True\n(2026, 1, 1, 12, 0) (2026, 1, 1, 3)\n(b'got 5', ('192.168.1.141', 4210))\n110\n");
    n.says("PI1", "2026-01-01 12:00 True True\n(b'got 9', ('192.168.1.141', 4210))\n");
    n.tells("The time from the network, and datagrams", "configTime, ntptime and ntplib; to one board, to a closed door, and to all");
}

// Many conversations at once in one program, with asyncio in both Pythons.
void testStreams() {
    Neighbours n;
    n.add(Is::Esp32, "ESP1", std::string(kMicroIn) + R"py(import asyncio
async def serve(reader, writer):
    while True:
        line = await reader.readline()
        if not line:
            break
        await asyncio.sleep_ms(200)
        writer.write(b"<" + line.strip() + b">\n")
        await writer.drain()
    writer.close()
    await writer.wait_closed()
ticks = 0
async def tick():
    global ticks
    while True:
        await asyncio.sleep_ms(50)
        ticks += 1
async def main():
    asyncio.create_task(tick())
    await asyncio.start_server(serve, "0.0.0.0", 7000)
    await asyncio.sleep(6)
    print(ticks > 80)
asyncio.run(main())
)py");
    n.add(Is::Pi5, "PI1", R"py(import asyncio, time
async def ask(name):
    r, w = await asyncio.open_connection("192.168.1.141", 7000)
    for k in range(3): w.write(f"{name}{k}\n".encode())
    all = [(await r.readline()).decode().strip() for k in range(3)]
    w.close(); await w.wait_closed()
    return all
async def main():
    await asyncio.sleep(2.5)
    begin = time.monotonic()
    for all in await asyncio.gather(*(ask(n) for n in "abcd")): print(*all)
    print(0.6 < time.monotonic() - begin < 0.9)
    try: await asyncio.wait_for(asyncio.open_connection("192.168.1.99", 1), 0.5)
    except TimeoutError: print("nobody there")
asyncio.run(main())
)py");
    n.go(8.0);
    n.says("ESP1", "True\n"), n.says("PI1", "<a0> <a1> <a2>\n<b0> <b1> <b2>\n<c0> <c1> <c2>\n<d0> <d1> <d2>\nTrue\nnobody there\n");
    n.tells("asyncio: four conversations at once", "a server in MicroPython, asked by a Raspberry Pi");
}

// ---- What the review finds in a network, and what its remedies do ------------------------------------------------------------------------
void testNetworkReview() {
    std::string bad;
    int         found = 0, mended = 0;
    const auto  finds = [&](Neighbours& n, double seconds, const char* what, bool mends) {
        n.go(seconds);
        std::string all;
        for (const Finding& f : review(n.l)) {
            all += " '" + f.text + "'";
            if (f.text.find(what) == std::string::npos) continue;
            ++found;
            if (!mends) return;
            std::string error;
            if (f.offer.empty() || !mend(n.s, f, error)) return void(bad += std::string(" '") + what + "' cannot be mended " + error + ";");
            n.l.update(n.s), n.l.restart(), n.go(seconds);
            for (const Finding& g : review(n.l))
                if (g.text.find(what) != std::string::npos) return void(bad += std::string(" '") + what + "' is there even after '" + f.offer + "';");
            if (n.said("ESP1").find("in") == std::string::npos && n.said("PI1").find("in") == std::string::npos) bad += std::string(" after '") + f.offer + "' nobody gets in;";
            ++mended;
            return;
        }
        bad += std::string(" '") + what + "' is not found, only" + (all.empty() ? " nothing" : all) + ";";
    };
    const std::string joins = std::string(kSketchIn) + "void setup() { in(); Serial.println(\"in\"); }\nvoid loop() { delay(1000); }\n";
    const auto        with  = [&](const char* from, const char* to) { std::string s = joins; return s.replace(s.find(from), std::strlen(from), to); };
    const std::string calls = "import requests, time\nwhile True:\n    try:\n        requests.get('http://192.168.1.141:81/', timeout=2)\n        print('in')\n    except requests.RequestException: pass\n    time.sleep(1)\n";
    {
        Neighbours none(nullptr), pi(nullptr), name, word, off, far_("Lab\n12345678"), door, self, lost, unknown, twice, broker, both;
        none.add(Is::Esp32, "ESP1", joins), none.add(Is::Pi5, "PI1", "print('PI')");
        pi.add(Is::Pi5, "PI1", "import socket\ns = socket.create_server(('', 5000))\nprint('in' if socket.gethostbyname(socket.gethostname()) else '')\ns.accept()\n"), pi.add(Is::Esp32, "ESP1", "print('ESP')");
        name.add(Is::Esp32, "ESP1", with("Lab", "Home")), name.add(Is::Pi5, "PI1", "print('PI')");
        word.add(Is::Esp32, "ESP1", with("12345678", "12345679")), word.add(Is::Pi5, "PI1", "print('PI')");
        off.add(Is::Esp32, "ESP1", joins), off.add(Is::Pi5, "PI1", "print('PI')"), partOf(off.s, "NET1").put("on", 0.0);
        far_.add(Is::Esp32, "ESP1", joins, {{"metres", 400.0}}), far_.add(Is::Pi5, "PI1", "print('PI')");
        finds(none, 3.0, "there is none of that name", true), finds(pi, 1.0, "uses the network, and there is none", true), finds(name, 4.0, "there is none of that name", true);
        finds(word, 4.0, "has a wrong password", true), finds(off, 4.0, "is switched off", true), finds(far_, 4.0, "is too far from", true);
        door.add(Is::Esp32, "ESP1", joins), door.add(Is::Pi5, "PI1", calls), finds(door, 4.0, "nobody answers there", false);
        self.add(Is::Pi5, "PI1", "import socket\nsocket.create_server(('127.0.0.1', 5000)).accept()\n"), self.add(Is::Pi4, "PI2", "import socket, time\ntime.sleep(1)\nsocket.create_connection(('192.168.1.101', 5000))\n");
        finds(self, 2.0, "only to itself", false);
        lost.add(Is::Pi5, "PI1", "import socket\nsocket.create_connection(('192.168.1.50', 80))\n"), finds(lost, 5.0, "nobody has this address", false);
        unknown.add(Is::Pi5, "PI1", "import socket\nsocket.gethostbyname('lamp.local')\n"), finds(unknown, 7.0, "nobody is called so", false);
        const std::string fixed = with("WiFi.begin(", "WiFi.config(IPAddress(192, 168, 1, 77), IPAddress(192, 168, 1, 1), IPAddress(255, 255, 255, 0));\n  WiFi.begin(");
        twice.add(Is::Esp32, "ESP1", fixed), twice.add(Is::Esp32, "ESP2", fixed), finds(twice, 4.0, "have the same address", false);
        partOf(broker.s, "NET1").put("broker", 0.0);
        broker.add(Is::Pi5, "PI1", "import paho.mqtt.client as mqtt, time\nc = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)\nwhile True:\n    try: c.connect('router'); print('in'); break\n    except OSError: time.sleep(1)\n");
        broker.add(Is::Esp32, "ESP1", "print('ESP')"), finds(broker, 3.0, "has no broker", true);
        Part r = makePart(Is::Router, {60, -60});
        r.name = "NET2", r.text = "Lab\n12345678", both.s.add(r), both.add(Is::Esp32, "ESP1", joins), both.add(Is::Pi5, "PI1", "print('PI')");
        finds(both, 3.0, "both call their network", true);
        for (const Neighbours* n : {&none, &pi, &name, &word, &off, &far_, &door, &self, &lost, &unknown, &twice, &broker, &both}) bad += n->bad;
    }
    result(bad.empty(), "The review finds what is wrong in a network", bad.empty() ? say("%d kinds of mistakes; %d of them it can mend, and then the boards get in", found, mended) : bad);
}

// ---- The ready circuits --------------------------------------------------------------------------------------------------------------------
void testWifiExamples() {
    std::string bad, told;
    const char* key   = "";
    const auto  until = [&](Runner& r, const char* who, const std::string& text, double most) {  // until it has printed that
        const double begin = r.l.time();
        while (r.l.time() < begin + most && r.printed(who).find(text) == std::string::npos && r.l.error().empty()) r.go(0.25);
        if (r.printed(who).find(text) != std::string::npos) return true;
        bad += std::string(" '") + key + "': " + who + " does not say '" + text + "' but '" + linesOf(r.printed(who)).substr(0, 400) + "' " + r.l.error() + ";";
        return false;
    };
    const auto is   = [&](bool fine, const std::string& what) {
        if (!fine) bad += std::string(" '") + key + "': " + what + ";";
    };
    const auto lone = [](Runner& r, std::initializer_list<const char*> probes) {  // without these probes: the bits of its messages need not be calculated
        for (const char* p : probes) r.s.parts.erase(r.s.parts.begin() + placeOf(r.s, p));
        r.l.update(r.s);
    };
    const auto pi = [](Runner& r, const char* name, const std::string& program) {
        Part p = makePart(Is::Pi5, {0, 90});
        p.name = name, p.text = program, r.s.add(p), r.l.update(r.s);
    };
    {   // A Raspberry Pi in the place of a browser: it gets the page, sees the warmth and presses the button.
        Runner r(key = "web");
        pi(r, "PI7", R"py(import requests, time
b = "http://192.168.1.141"
while True:
    try: page = requests.get(b + "/", timeout=2); break
    except requests.RequestException: time.sleep(0.3)
print(page.status_code, "<title>ESP32</title>" in page.text, page.text.rstrip()[-7:])
print(requests.get(b + "/state").json())
print(requests.post(b + "/lamp").json()["lit"], "after the button")
)py");
        if (until(r, "PI7", "after the button", 12.0)) {
            is(r.printed("PI7") == say("200 True </html>\n{'t': %.1f, 'h': %.1f, 'lit': False}\nTrue after the button\n(the program has ended)\n", partOf(r.s, "U1").get("celsius"), partOf(r.s, "U1").get("percent")), "the Raspberry Pi gets " + r.printed("PI7"));
            r.go(0.1), is(r.seen("D1", kGlow) > 0.2 && r.printed("ESP1").find("The lamp is on") != std::string::npos, "the lamp does not shine");
            told += "a page and a lamp; ";
        }
    }
    {
        Runner r(key = "mqtt");
        lone(r, {"SCL", "SDA"});
        if (until(r, "PI1", "21.4 degrees: heater off", 15.0)) {
            r.put("U1", "celsius", 19.0);
            if (until(r, "PI1", ": heater on", 15.0)) r.go(0.5), is(r.l.volts(r.at("heater"), 0) > 2.0, "the heater stays off"), told += "a thermostat of three boards; ";
        }
    }
    {
        Runner r(key = "eye");
        lone(r, {"SCL", "SDA"});
        pi(r, "PI7", R"py(import requests, time, cv2, numpy as np
while True:
    try: r = requests.get("http://192.168.1.141:81/stream", stream=True, timeout=2); break
    except requests.RequestException: time.sleep(0.3)
data, n = b"", 0
for piece in r.iter_content(4096):
    data += piece
    a = data.find(b"\xff\xd8"); b = data.find(b"\xff\xd9", a + 2)
    if a < 0 or b < 0: continue
    picture = cv2.imdecode(np.frombuffer(data[a:b + 2], np.uint8), cv2.IMREAD_COLOR)
    data, n = data[b + 2:], n + 1
    if n == 3: break
r.close()
print(n, "pictures", picture.shape)
)py");
        if (until(r, "PI1", "3: ", 15.0) && until(r, "PI7", "3 pictures (240, 320, 3)", 5.0)) {
            partOf(r.s, "CAM1").text = kSevenDrawn, r.l.update(r.s);
            if (until(r, "PI1", "7: ", 4.0)) told += "digits through the air, and a film; ";
        }
    }
    {
        Runner r(key = "panel");
        if (until(r, "PICO1", "0 -> {", 12.0)) {
            r.put("RV1", "turn", 80.0);
            if (until(r, "PICO1", "54 -> {", 2.0)) r.go(0.6), is(std::fabs(r.seen("M1", kAngle) * kDegrees - 54.0) < 3.0, say("the arm is at %.1f degrees and not at 54", r.seen("M1", kAngle) * kDegrees)), told += "a panel and its arm; ";
        }
    }
    {
        Runner r(key = "remote");
        if (until(r, "ESP2", "I hear 00:8d", 4.0)) {
            r.go(1.0);
            const double one = r.seen("M1", kAngle) * kDegrees;
            r.press("S1", true), r.put("RV1", "turn", 20.0), r.go(1.0);
            const double two = r.seen("M1", kAngle) * kDegrees;
            is(std::fabs(std::fabs(one - two) - 90.0) < 7.0 && r.seen("D1", kGlow) > 0.2, say("the servo goes from %.1f to %.1f degrees, the lamp shines with %.2f", one, two, r.seen("D1", kGlow)));
            r.put("ESP2", "metres", 300.0);
            if (until(r, "ESP2", "Nothing more to hear", 3.0)) told += "a remote control; ";
        }
    }
    {
        Runner r(key = "time");
        if (until(r, "ESP1", "It is 13:00:0", 8.0)) is(r.printed("ESP1").find("on Thursday, 01 January 2026") != std::string::npos, "it is " + r.printed("ESP1")), told += "a clock";
    }
    result(bad.empty(), "The ready circuits for Wi-Fi do what they say", bad.empty() ? told : bad);
}

// Libraries that fewer people use: Python's other one for WebSockets, MicroPython's ESP-NOW with asyncio, and a camera's film out of Flask.
void testRarerLibraries() {
    std::string bad;
    {
        Neighbours n;
        n.add(Is::Esp32, "ESP1", std::string(kSketchIn) + R"cpp(#include <WebSocketsServer.h>
WebSocketsServer webSocket = WebSocketsServer(81);
void webSocketEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t length) {
  switch (type) {
    case WStype_DISCONNECTED: Serial.printf("[%u] gone\n", num); break;
    case WStype_CONNECTED: {
      IPAddress ip = webSocket.remoteIP(num);
      Serial.printf("[%u] from %d.%d.%d.%d%s\n", num, ip[0], ip[1], ip[2], ip[3], payload);
      webSocket.sendTXT(num, "Connected");
      break;
    }
    case WStype_TEXT:
      Serial.printf("[%u] %s\n", num, payload);
      if (strncmp((char*)payload, "hello", 5) == 0) webSocket.broadcastTXT("to all");
      else webSocket.sendTXT(num, String("echo ") + (char*)payload);
      break;
    case WStype_BIN:
      Serial.printf("[%u] %u bytes\n", num, length);
      webSocket.sendBIN(num, payload, length);
      break;
    default: break;
  }
}
void setup() {
  in();
  webSocket.begin();
  webSocket.onEvent(webSocketEvent);
}
void loop() { webSocket.loop(); }
)cpp");
        n.add(Is::Pi5, "PI1", R"py(import threading, time, websocket
time.sleep(3)
U = "ws://192.168.1.141:81/chat"
def on_message(ws, message):
    print("message:", message)
    if message == "to all": ws.send(b"\x01\x02\x03", websocket.ABNF.OPCODE_BINARY)
    if isinstance(message, bytes): ws.close()
def on_open(ws):
    print("opened")
    ws.send("hello from the Pi")
app = websocket.WebSocketApp(U, on_open=on_open, on_message=on_message, on_close=lambda ws, code, text: print("closed", code, text))
print("over:", app.run_forever())
ws = websocket.create_connection(U, timeout=2)
print(repr(ws.recv()))
ws.send("Hello, World")
print(repr(ws.recv()), ws.connected)
ws.settimeout(0.3)
try: ws.recv()
except websocket.WebSocketTimeoutException as e: print("nothing:", e)
ws.close(); print(ws.connected)
try: ws.send("x")
except Exception as e: print(type(e).__name__, e)
app = websocket.WebSocketApp(U, on_message=on_message)
t = threading.Thread(target=app.run_forever, daemon=True); t.start(); time.sleep(0.5); app.send("from a thread"); time.sleep(0.5); app.close(); t.join(2); print(t.is_alive())
)py");
        n.go(9.0);
        n.says("PI1", "opened\nmessage: Connected\nmessage: to all\nmessage: b'\\x01\\x02\\x03'\nclosed None None\nover: False\n'Connected'\n'echo Hello, World' True\nnothing: Connection timed out\n"
                      "False\nWebSocketConnectionClosedException socket is already closed.\nmessage: Connected\nmessage: echo from a thread\nFalse\n");
        n.says("ESP1", "[0] from 192.168.1.101/chat\n[0] hello from the Pi\n[0] 3 bytes\n[0] gone\n[0] from 192.168.1.101/chat\n[0] Hello, World\n[0] gone\n"
                       "[0] from 192.168.1.101/chat\n[0] from a thread\n[0] gone\n");
        bad += n.bad;
    }
    {
        Neighbours n(nullptr);
        n.add(Is::Esp32, "ESP1", R"py(import network, asyncio, aioespnow
w = network.WLAN(network.STA_IF); w.active(True)
e = aioespnow.AIOESPNow(); e.active(True)
peer = b"\x24\x6f\x28\x00\x00\x8e"
e.add_peer(peer)
async def heartbeat():
    for i in range(3):
        print("sent" if await e.asend(peer, b"ping %d" % i) else "lost", i)
        await asyncio.sleep(0.4)
async def answers():
    async for mac, msg in e:
        print(mac == peer, msg)
        if msg == b"echo ping 2": break
async def main():
    asyncio.create_task(heartbeat())
    try: await asyncio.wait_for(answers(), 5)
    except asyncio.TimeoutError: print("time is over")
asyncio.run(main())
print(e.stats())
)py");
        n.add(Is::Esp32, "ESP2", R"py(import network, asyncio, aioespnow
w = network.WLAN(network.STA_IF); w.active(True)
e = aioespnow.AIOESPNow(); e.active(True)
async def echo():
    async for mac, msg in e:
        try: await e.asend(mac, b"echo " + msg)
        except OSError as err:
            if err.args[1] == "ESP_ERR_ESPNOW_NOT_FOUND": e.add_peer(mac); await e.asend(mac, b"echo " + msg)
asyncio.run(echo())
)py");
        n.go(4.0);
        n.says("ESP1", "sent 0\nTrue b'echo ping 0'\nsent 1\nTrue b'echo ping 1'\nsent 2\nTrue b'echo ping 2'\n(3, 3, 0, 3, 0)\n");
        bad += n.bad;
    }
    {
        Neighbours n;
        n.add(Is::Pi5, "PI1", R"py(from flask import Flask, Response, render_template_string
from picamera2 import Picamera2
import cv2
app = Flask(__name__)
camera = Picamera2()
camera.configure(camera.create_video_configuration(main={"format": "RGB888", "size": (320, 240)}))
camera.start()
def frames():
    while True:
        frame = camera.capture_array()
        cv2.putText(frame, "Raspberry Pi", (20, 40), cv2.FONT_HERSHEY_SIMPLEX, 1, (0, 255, 0), 2)
        yield b"--frame\r\nContent-Type: image/jpeg\r\n\r\n" + cv2.imencode(".jpg", frame)[1].tobytes() + b"\r\n"
@app.route("/")
def index(): return render_template_string("<img src=\"{{ url_for('film') }}\">")
@app.route("/film")
def film(): return Response(frames(), mimetype="multipart/x-mixed-replace; boundary=frame")
app.run(host="0.0.0.0", port=5000, threaded=True)
)py");
        Part cam = makePart(Is::Camera, {0, 40});
        cam.name = "CAM1", n.s.add(cam);
        Spot from, to;
        if (n.s.pinAt("PI1.CAM0", from) && n.s.pinAt("CAM1.CSI", to)) n.s.parts.back().at.x += from.x - to.x, n.s.parts.back().at.y += from.y - to.y;
        n.add(Is::Pi4, "PI2", R"py(import cv2, numpy as np, requests, time
time.sleep(1.5)
print(requests.get("http://192.168.1.101:5000/", timeout=3).text)
r = requests.get("http://192.168.1.101:5000/film", stream=True, timeout=5)
print(r.status_code, r.headers["Content-Type"])
data, n, begin = b"", 0, time.time()
for chunk in r.iter_content(4096):
    data += chunk
    a = data.find(b"\xff\xd8"); b = data.find(b"\xff\xd9", a + 2)
    if a < 0 or b < 0: continue
    picture = cv2.imdecode(np.frombuffer(data[a:b + 2], np.uint8), cv2.IMREAD_COLOR)
    data, n = data[b + 2:], n + 1
    if n == 1: print(picture.shape)
    if n == 16: break
print(round((n - 1) / (time.time() - begin) / 5) * 5, "pictures a second")
r.close()
)py");
        n.go(4.0);
        n.says("PI2", "<img src=\"/film\">\n200 multipart/x-mixed-replace; boundary=frame\n(240, 320, 3)\n30 pictures a second\n");
        bad += n.bad;
    }
    result(bad.empty(), "Libraries for the network that fewer people use", bad.empty() ? "websocket-client, aioespnow, and the film of a camera out of Flask" : bad);
}

// ---- As with the real ones ----------------------------------------------------------------------------------------------------------------
// Programs of reference/python that speak with themselves, by the address 127.0.0.1: what they print has to be what they printed in a real Python.
void testNetworkLibraries() {
    const char* const kTitle = "Python's libraries for the network";
    std::string       bad;
    int               done = 0, all = 0;
    for (const char* name : {"network_sockets", "network_http", "network_urls", "network_templates", "network_websockets", "network_broken"}) {
        const std::string path = std::string("reference/python/") + name, text = linesOf(wholeFile((path + ".py").c_str())), want = linesOf(wholeFile((path + ".txt").c_str()));
        if (text.empty() || want.empty()) return result(true, kTitle, "reference/python is not here: left out");
        Neighbours n(nullptr);
        n.add(Is::Pi5, "PI1", text), n.go(20.0);
        int lines = 0;
        if (const std::string d = unlike(n.said("PI1"), want, lines); !d.empty() || !n.bad.empty()) bad += std::string(" ") + name + ":" + d + n.bad + ";";
        ++done, all += lines;
    }
    result(bad.empty(), kTitle, bad.empty() ? say("%d programs print %d lines as in a real Python: sockets, http, urllib, requests, Jinja2, websockets, asyncio", done, all) : bad);
}
// The client that many tutorials for the ESP32 use: everything it tells comes through functions of the sketch, and timers join it again.
void testAsyncMqtt() {
    Neighbours n;
    n.add(Is::Esp32, "ESP1", R"cpp(#include <WiFi.h>
extern "C" {
  #include "freertos/FreeRTOS.h"
  #include "freertos/timers.h"
}
#include <AsyncMqttClient.h>
#define MQTT_HOST IPAddress(192, 168, 1, 1)
#define MQTT_PORT 1883
AsyncMqttClient mqttClient;
TimerHandle_t   mqttReconnectTimer, wifiReconnectTimer;
void connectToWifi() { WiFi.begin("Lab", "12345678"); }
void connectToMqtt() { mqttClient.connect(); }
void WiFiEvent(WiFiEvent_t event) {
  switch (event) {
    case SYSTEM_EVENT_STA_GOT_IP:
      Serial.println("in the network");
      connectToMqtt();
      break;
    case SYSTEM_EVENT_STA_DISCONNECTED:
      Serial.println("lost the network");
      xTimerStop(mqttReconnectTimer, 0);
      xTimerStart(wifiReconnectTimer, 0);
      break;
    default: break;
  }
}
void onMqttConnect(bool sessionPresent) {
  Serial.printf("connected, session %d\n", sessionPresent);
  uint16_t a = mqttClient.subscribe("test/lol", 2);
  Serial.printf("subscribing at QoS 2: %u\n", a);
  mqttClient.publish("test/lol", 0, true, "test 1");
  uint16_t b = mqttClient.publish("test/lol", 1, true, "test 2");
  uint16_t c = mqttClient.publish("test/lol", 2, false, "test 3");
  Serial.printf("publishing: %u, %u\n", b, c);
}
void onMqttDisconnect(AsyncMqttClientDisconnectReason reason) {
  Serial.printf("disconnected: %d\n", (int)reason);
  if (reason == AsyncMqttClientDisconnectReason::TCP_DISCONNECTED && WiFi.isConnected()) xTimerStart(mqttReconnectTimer, 0);
}
void onMqttSubscribe(uint16_t packetId, uint8_t qos) { Serial.printf("subscribed: %u, QoS %u\n", packetId, qos); }
void onMqttUnsubscribe(uint16_t packetId) { Serial.printf("unsubscribed: %u\n", packetId); }
void onMqttPublish(uint16_t packetId) { Serial.printf("acknowledged: %u\n", packetId); }
void onMqttMessage(char* topic, char* payload, AsyncMqttClientMessageProperties properties, size_t len, size_t index, size_t total) {
  String text;
  for (size_t i = 0; i < len; i++) text += payload[i];
  Serial.printf("%s: %s, QoS %d, dup %d, retain %d, %u of %u\n", topic, text.c_str(), properties.qos, properties.dup, properties.retain, len, total);
  if (text == "test 3") mqttClient.unsubscribe("test/lol"), mqttClient.disconnect();
}
int rounds = 0;
void setup() {
  Serial.begin(115200);
  mqttReconnectTimer = xTimerCreate("mqttTimer", pdMS_TO_TICKS(2000), pdFALSE, (void*)0, reinterpret_cast<TimerCallbackFunction_t>(connectToMqtt));
  wifiReconnectTimer = xTimerCreate("wifiTimer", pdMS_TO_TICKS(2000), pdFALSE, (void*)0, reinterpret_cast<TimerCallbackFunction_t>(connectToWifi));
  WiFi.onEvent(WiFiEvent);
  mqttClient.onConnect(onMqttConnect);
  mqttClient.onDisconnect(onMqttDisconnect);
  mqttClient.onSubscribe(onMqttSubscribe);
  mqttClient.onUnsubscribe(onMqttUnsubscribe);
  mqttClient.onMessage(onMqttMessage);
  mqttClient.onPublish(onMqttPublish);
  mqttClient.setServer(MQTT_HOST, MQTT_PORT);
  mqttClient.setCredentials("REPLACE_WITH_YOUR_USER", "REPLACE_WITH_YOUR_PASSWORD");
  Serial.println(mqttClient.getClientId());
  connectToWifi();
}
void loop() { delay(1000); }
)cpp");
    n.go(5.0);
    const auto round = [](int first, bool kept) {
        return say("connected, session 0\nsubscribing at QoS 2: %d\npublishing: %d, %d\nsubscribed: %d, QoS 2\n", first, first + 1, first + 2, first) +
               (kept ? "test/lol: test 2, QoS 0, dup 0, retain 1, 6 of 6\n" : "") + "test/lol: test 1, QoS 0, dup 0, retain 0, 6 of 6\n" + say("acknowledged: %d\n", first + 1) +
               "test/lol: test 2, QoS 1, dup 0, retain 0, 6 of 6\ntest/lol: test 3, QoS 2, dup 0, retain 0, 6 of 6\ndisconnected: 0\n";
    };
    n.says("ESP1", "esp32-246f2800008d\nin the network\n" + round(1, false) + round(5, true));
    n.tells("AsyncMqttClient", "it joins the router's broker, gets back all three qualities of service and what was kept, and joins again after two seconds");
}

// A sketch of several files, with a page that gzip has packed, a picture that is sent piece by piece, and the ESP32's own web server.
void testManyFiles() {
    Neighbours n;
    n.add(Is::EspCam, "ESP1", R"cpp(#include <WiFi.h>
#include "page.h"
void startServer();
int  visits = 0;
void setup() {
  Serial.begin(115200);
  WiFi.begin("Lab", "12345678");
  while (WiFi.status() != WL_CONNECTED) delay(100);
  startServer();
  Serial.println("ready");
}
void loop() {
  static int told = 0;
  if (visits != told) Serial.printf("%d: %s\n", told = visits, last);
  delay(5);
}
)cpp");
    n.s.parts.back().files.put("page.h", R"cpp(#pragma once
#include <Arduino.h>
#define PAGE_SIZE 64
const uint8_t page[] PROGMEM = {0x1F, 0x8B, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0xFF, 0xB3, 0xC9, 0x30, 0xB4, 0xF3, 0x48, 0xCD, 0xC9, 0xC9, 0x57, 0x48, 0x2B, 0xCA, 0xCF, 0x55, 0x48, 0x54, 0x28, 0xCE, 0x4E, 0x2D, 0x49, 0xCE, 0x50, 0xC8, 0x4F, 0x53, 0x28, 0x4E, 0x2D, 0x4B, 0x2D, 0x4A, 0xCC, 0x51, 0x48, 0xCB, 0xCC, 0x49, 0x2D, 0xB6, 0xD1, 0x07, 0x2A, 0x04, 0x00, 0xCC, 0x79, 0xD9, 0xB0, 0x2D, 0x00, 0x00, 0x00};  // packed by gzip
extern const char* last;
extern int visits;
)cpp");
    n.s.parts.back().files.put("server.cpp", R"cpp(#include "esp_http_server.h"
#include "img_converters.h"
#include "page.h"
const char* last = "nobody yet";
typedef struct { httpd_req_t* req; size_t len; } jpg_chunking_t;
static size_t jpg_encode_stream(void* arg, size_t index, const void* data, size_t len) {
  jpg_chunking_t* j = (jpg_chunking_t*)arg;
  if (!index) j->len = 0;
  if (httpd_resp_send_chunk(j->req, (const char*)data, len) != ESP_OK) return 0;
  j->len += len;
  return len;
}
static esp_err_t index_handler(httpd_req_t* req) {
  last = "the page", visits++;
  httpd_resp_set_type(req, "text/html");
  httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
  return httpd_resp_send(req, (const char*)page, PAGE_SIZE);
}
static esp_err_t picture_handler(httpd_req_t* req) {
  static uint8_t grey[80 * 60];
  for (int y = 0; y < 60; y++) for (int x = 0; x < 80; x++) grey[80 * y + x] = x < 40 ? 40 : 200;
  struct timeval now;
  gettimeofday(&now, NULL);
  char ts[32];
  snprintf(ts, 32, "%lld.%06ld", (long long)now.tv_sec, now.tv_usec);
  httpd_resp_set_type(req, "image/jpeg");
  httpd_resp_set_hdr(req, "X-Timestamp", (const char*)ts);
  jpg_chunking_t chunks = {req, 0};
  bool good = fmt2jpg_cb(grey, sizeof(grey), 80, 60, PIXFORMAT_GRAYSCALE, 80, jpg_encode_stream, &chunks);
  httpd_resp_send_chunk(req, NULL, 0);
  last = good && chunks.len > 500 ? "the picture" : "no picture", visits++;
  return good ? ESP_OK : ESP_FAIL;
}
static esp_err_t parse_get(httpd_req_t* req, char** obuf) {  // it hands back a text by a pointer to a pointer
  size_t n = httpd_req_get_url_query_len(req) + 1;
  if (n > 1) {
    char* buf = (char*)malloc(n);
    if (!buf) return httpd_resp_send_500(req), ESP_FAIL;
    if (httpd_req_get_url_query_str(req, buf, n) == ESP_OK) {
      *obuf = buf;
      return ESP_OK;
    }
    free(buf);
  }
  httpd_resp_send_404(req);
  return ESP_FAIL;
}
static esp_err_t control_handler(httpd_req_t* req) {
  char* buf = NULL;
  char  variable[32], value[32];
  if (parse_get(req, &buf) != ESP_OK) return ESP_FAIL;
  if (httpd_query_key_value(buf, "var", variable, sizeof(variable)) != ESP_OK || httpd_query_key_value(buf, "val", value, sizeof(value)) != ESP_OK) {
    free(buf);
    httpd_resp_send_404(req);
    return ESP_FAIL;
  }
  free(buf);
  static char json[64];
  char* p = json;
  *p++ = '{';
  p += sprintf(p, "\"%s\":%d", variable, atoi(value));
  *p++ = '}';
  *p++ = 0;
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, json, strlen(json));
}
void startServer() {
  httpd_handle_t server = NULL;
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  httpd_uri_t uris[] = {
    {.uri = "/", .method = HTTP_GET, .handler = index_handler, .user_ctx = NULL},
    {.uri = "/picture", .method = HTTP_GET, .handler = picture_handler, .user_ctx = NULL},
    {.uri = "/control", .method = HTTP_GET, .handler = control_handler, .user_ctx = NULL},
  };
  if (httpd_start(&server, &config) == ESP_OK)
    for (httpd_uri_t& u : uris) httpd_register_uri_handler(server, &u);
}
)cpp");
    n.add(Is::Pi5, "PI1", R"py(import requests, io, time
from PIL import Image
url = "http://192.168.1.141"
while True:
    try:
        r = requests.get(url + "/", timeout=1)
        break
    except requests.RequestException: time.sleep(0.2)
print(r.status_code, r.headers["Content-Encoding"], r.text)
time.sleep(0.05)
r = requests.get(url + "/picture")
p = Image.open(io.BytesIO(r.content)).convert("L")
print(p.size, p.mode, [round(p.getpixel((x, 30)) / 10) * 10 for x in (5, 75)], "." in r.headers["X-Timestamp"])
print(requests.get(url + "/control", params={"var": "lamp", "val": 7}).json())
print(requests.get(url + "/control").status_code)
)py");
    n.go(9.0);
    n.says("ESP1", "ready\n1: the page\n2: the picture\n");
    n.says("PI1", "200 gzip <h1>Hello from a sketch of several files</h1>\n(80, 60) L [40, 200] True\n{'lamp': 7}\n404\n(the program has ended)\n");
    n.tells("A sketch of several files", "esp_http_server.h sends a page that gzip has packed, a JPEG in pieces and JSON, and texts come back by pointers to pointers");
}

// Small things of the Arduino core, on an Uno.
void testCoreWords() {
    const Ran r = runsWith({"core", Language::Arduino, {{"sketch.ino", R"cpp(#include <EEPROM.h>
void setup() {
  Serial.begin(115200);
  EEPROM[3] = 250;
  EEPROM[3] += 10;
  EEPROM[4] = EEPROM[3];
  Serial.print(EEPROM.read(3)), Serial.print(' '), Serial.println(EEPROM[4] * 2);
  String s = "one,two,three";
  Serial.print(s.lastIndexOf(',', 6)), Serial.print(' '), Serial.print(s.startsWith("two", 4)), Serial.print(' '), Serial.println(s.startsWith("two"));
  for (char c : {'a', ' ', '\t', '7', '\n', '\x7f'}) Serial.print(isAscii(c)), Serial.print(isSpace(c)), Serial.print(isWhitespace(c)), Serial.print(isGraph(c)), Serial.print(isControl(c)), Serial.print(isHexadecimalDigit(c)), Serial.print(' ');
  Serial.println();
  char line[] = "speed=20;turn=-5";
  char *rest, *part = strtok_r(line, ";", &rest);
  while (part) {
    char* eq = strchr(part, '=');
    *eq = 0;
    Serial.print(part), Serial.print(' '), Serial.println(atoi(eq + 1));
    part = strtok_r(NULL, ";", &rest);
  }
  const char* fruits[] = {"apple", "pear", "plum"};
  const char** p = fruits + 1;
  Serial.print(*p), Serial.print(' '), Serial.println(*++p);
}
void loop() {}
)cpp"}}, ""}, 1.0, nullptr, "UNO");
    const std::string want = "4 8\n3 1 0\n100101 111000 111010 100101 110010 100010 \nspeed 20\nturn -5\npear plum\n";
    std::string       d    = differs(linesOf(r.printed), want) + r.mistake;
    const Ran e = runsWith({"pins", Language::Arduino, {{"sketch.ino", "void setup() { int A4 = 7; Serial.println(A0 * 100 + A3); Serial.println(A4); }\nvoid loop() {}\n"}}, ""}, 0.1, nullptr, "ESP32");
    d += differs(linesOf(e.printed), "3639\n7\n") + e.mistake;
    result(d.empty(), "Small things of the Arduino core", d.empty() ? "EEPROM[i] += 10 in 8 bits, lastIndexOf() and startsWith() from a place on, what a character is, strtok_r(), pointers to pointers" : d);
}

// Sketches of reference/sketches, which a real compiler has compiled, too.
void testSketchLanguage() {
    const char* const kTitle = "Sketches print what they print when a real compiler has compiled them";
    std::string       bad;
    int               done = 0, all = 0;
    for (const char* name : {"functions", "types", "texts", "pointers", "handed", "moulds", "views", "cut"}) {
        const std::string path = std::string("reference/sketches/") + name, text = linesOf(wholeFile((path + ".ino").c_str())), want = linesOf(wholeFile((path + ".txt").c_str()));
        if (text.empty() || want.empty()) return result(true, kTitle, "reference/sketches is not here: left out");
        const Ran ran = runsWith({name, Language::Arduino, {{"sketch.ino", text.c_str()}}, ""}, 1.0, nullptr, "ESP32");
        int       lines = 0;
        if (const std::string d = unlike(linesOf(ran.printed), want, lines); !d.empty() || !ran.mistake.empty()) bad += std::string(" ") + name + ":" + d + " " + ran.mistake + ";";
        ++done, all += lines;
    }
    result(bad.empty(), kTitle, bad.empty() ? say("%d sketches, %d lines: lambdas, std::function, vectors, templates, unions, packed structures and their bytes, pointers that move, texts cut in their place", done, all) : bad);
}

}  // namespace
