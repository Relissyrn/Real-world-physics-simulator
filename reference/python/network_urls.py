# Addresses: urllib.parse, html, ipaddress, http.HTTPStatus and mimetypes.
from urllib.parse import *
import html, ipaddress, urllib.parse
for u in ("http://user:pw@Host.example:8080/a/b;p?x=1&y=2#frag", "https://a.b/c?d", "/only/path?q", "mqtt://broker:1883", "a/b", "http://h", "file:///home/pi/x.txt", "//net/path", "mailto:a@b"):
    p, s = urlparse(u), urlsplit(u); print(p, p.hostname, p.port, p.username, p.password, p.geturl(), s, s.geturl(), tuple(p) == tuple(urlparse(u)))
for b, r in (("http://a/b/c/d?q", "g"), ("http://a/b/c/d?q", "./g/"), ("http://a/b/c/d", "../../x"), ("http://a/b/c/d", "../../../x"), ("http://a/b", "/x?y"), ("http://a/b", "?z=1"), ("http://a/b", "#f"), ("http://a/b", "http://c/d"), ("http://a", "x"), ("http://a/b/", ".."), ("http://a/b/c/d", "//z/y"), ("", "x"), ("http://a/b/c", "")):
    print(repr(urljoin(b, r)), end=" ")
print()
print(quote("a b/c&d=e?ü~"), quote("a/b", safe=""), quote_plus("a b/c+d"), unquote("a%20b%2Fc%C3%BC%zz%4"), unquote_plus("a+b%2B"), quote(b"\x00\xff"), quote_plus("x y", safe="/"))
print(urlencode({"a": 1, "b": "x y", "c": "ü&"}), urlencode([("a", [1, 2])], doseq=True), urlencode({"a": [1, 2]}))
print(parse_qs("a=1&b=2&a=3&c=&d"), parse_qsl("a=1&b=%20x+y&c="), parse_qs("a=&b=1", keep_blank_values=True))
print(html.escape("<a href='x'>\"&\"</a>"), html.unescape("&lt;b&gt; &amp;amp; &#65;&#x42; &deg;C &nosuch; & x"))
a = ipaddress.ip_address("192.168.1.10"); n = ipaddress.ip_network("192.168.1.0/29")
print(a, repr(a), a + 5, a.is_private, int(a), a > ipaddress.ip_address("10.0.0.1"), a in n, ipaddress.ip_address("192.168.1.6") in n, list(n.hosts()), n.netmask, n.broadcast_address, n.num_addresses, n[1], n[-1], a.packed, a.is_loopback, ipaddress.ip_address("8.8.8.8").is_global)
for bad in ("300.1.1.1", "1.2.3", "a.b.c.d"):
    try: ipaddress.ip_address(bad)
    except ValueError as e: print("ValueError:", e)
try: ipaddress.ip_network("192.168.1.5/24")
except ValueError as e: print(e)
print(ipaddress.ip_interface("192.168.1.5/24").network, list(ipaddress.ip_network("10.0.0.0/30").subnets()))
from http import HTTPStatus
print(HTTPStatus.OK, repr(HTTPStatus.NOT_FOUND), HTTPStatus.OK == 200, HTTPStatus(404).phrase, HTTPStatus.OK.value + 1, "%d" % HTTPStatus.CREATED)
import mimetypes; print(mimetypes.guess_type("x.tar.png"), mimetypes.guess_type("a.html"), mimetypes.guess_type("noend"))
