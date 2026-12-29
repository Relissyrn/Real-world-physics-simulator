// =============================================================================
//  circuit/air_router.cpp  -  what the router of a circuit's network does by itself
// =============================================================================
//  It knows the names of whoever is in its network, and of a few places in the internet
//  that it plays itself: the servers that tell the time (NTP), and the public brokers of
//  MQTT. A broker passes messages on: whoever publishes one to a topic need not know who
//  has subscribed to it. Any board can run one, too.
//
//  At the end: what was said, in words.
// =============================================================================
#include "air.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

namespace ckt {
namespace {

bool endsWith(const std::string& s, const std::string& with) { return s.size() >= with.size() && s.compare(s.size() - with.size(), with.size(), with) == 0; }
bool beginsWith(const std::string& s, const std::string& with) { return s.compare(0, with.size(), with) == 0; }

// ---- MQTT, version 3.1.1 -------------------------------------------------------------------------------------------------------------------
enum Mqtt { kConnect = 1, kConnack, kPublish, kPuback, kPubrec, kPubrel, kPubcomp, kSubscribe, kSuback, kUnsubscribe, kUnsuback, kPingreq, kPingresp, kDisconnect };

std::string lengthOf(size_t n) {
    std::string s;
    do {
        const unsigned b = static_cast<unsigned>(n % 128);
        n /= 128;
        s += static_cast<char>(n ? b | 128 : b);
    } while (n);
    return s;
}
std::string number(int n) { return {static_cast<char>(n >> 8 & 255), static_cast<char>(n & 255)}; }
std::string packet(int type, int flags, const std::string& body) { return static_cast<char>(type << 4 | flags) + lengthOf(body.size()) + body; }

// Reads what an MQTT message consists of. Whoever reads too far gets nothing, and 'fine' is false.
struct Reads {
    const std::string& s;
    size_t             at   = 0;
    bool               fine = true;
    int byte() { return at < s.size() ? static_cast<unsigned char>(s[at++]) : (fine = false, 0); }
    int two() {
        const int a = byte();
        return a << 8 | byte();
    }
    std::string text() {
        const size_t n = static_cast<size_t>(two());
        if (at + n > s.size()) return fine = false, std::string();
        at += n;
        return s.substr(at - n, n);
    }
};

}  // namespace

size_t mqttLength(const std::string& s, size_t from) {
    size_t n = 0, k = from + 1;
    for (int shift = 0; k < s.size() && shift < 28; shift += 7) {
        const unsigned b = static_cast<unsigned char>(s[k++]);
        n |= static_cast<size_t>(b & 127) << shift;
        if (!(b & 128)) return s.size() - from >= k - from + n ? k - from + n : 0;
    }
    return 0;
}
bool mqttMatches(const std::string& filter, const std::string& topic) {
    if (!topic.empty() && topic[0] == '$' && !filter.empty() && (filter[0] == '#' || filter[0] == '+')) return false;
    size_t f = 0, t = 0;
    for (;;) {
        const size_t fe = std::min(filter.find('/', f), filter.size()), te = std::min(topic.find('/', t), topic.size());
        const bool   any = fe == f + 1 && filter[f] == '+';
        if (fe == f + 1 && filter[f] == '#') return true;
        if (!any && filter.compare(f, fe - f, topic, t, te - t) != 0) return false;
        if (te == topic.size()) return fe == filter.size() || filter.compare(fe, std::string::npos, "/#") == 0;  // ("home/#" is "home", too)
        if (fe == filter.size()) return false;
        f = fe + 1, t = te + 1;
    }
}

// ---- Names -----------------------------------------------------------------------------------------------------------------------------------
Address Air::named(const Station& asked, const std::string& name) const {
    std::string host  = name;
    const bool  local = endsWith(host, ".local");
    for (const char* end : {".local", ".lan", ".home", ".localdomain", ".fritz.box"})
        if (endsWith(host, end)) {
            host.resize(host.size() - std::string(end).size());
            break;
        }
    const Address own = asked.base + static_cast<Address>(asked.mine);
    if (asked.router && !local && (host == "router" || host == "_gateway" || host == "gateway")) return own;
    for (const auto& [id, s] : stations_) {
        const bool guest = s->is.link == Link::On && s->is.cell == asked.id;
        if (s->on && (guest || id == asked.id) && !host.empty() && host == lower(local ? s->local : s->name)) return guest ? s->is.ip : own;
    }
    if (!local)  // (what a DNSServer.h on an ESP32 has been told)
        for (const std::string& k : {name, std::string("*")})
            if (const auto to = asked.leads.find(k); to != asked.leads.end()) return to->second;
    if (!asked.router || local) return 0;
    const size_t      dot   = name.find('.');
    const std::string first = name.substr(0, dot);
    if (dot == std::string::npos) return 0;
    if (endsWith(name, "ntp.org") || beginsWith(first, "ntp") || beginsWith(first, "time")) return kOutside;
    if (asked.broker && (first == "mqtt" || beginsWith(first, "broker") || name == "test.mosquitto.org" || name == "public.mqtthq.com" || name == "iot.eclipse.org")) return kOutside;
    return 0;
}

// ---- The time: an NTP server's answer ------------------------------------------------------------------------------------------------------------
void Air::tellTime(const Event& e) {
    const auto asker = stations_.find(e.from), me = stations_.find(e.to);
    if (e.bytes.size() < 48 || asker == stations_.end() || me == stations_.end()) return;
    std::string  r(48, '\0');
    const double now  = epoch + e.at + 2208988800.0;  // (NTP counts from 1900)
    const auto   when = [&r](size_t at, double t) {
        const double s = std::floor(t);
        const auto   a = static_cast<std::uint32_t>(s), b = static_cast<std::uint32_t>((t - s) * 4294967296.0);
        for (size_t k = 0; k < 4; ++k) r[at + k] = static_cast<char>(a >> (24 - 8 * k) & 255), r[at + 4 + k] = static_cast<char>(b >> (24 - 8 * k) & 255);
    };
    r[0] = static_cast<char>((static_cast<unsigned char>(e.bytes[0]) & 0x38) | 4), r[1] = 2, r[2] = e.bytes[2], r[3] = static_cast<char>(0xEC);
    r[6] = 1, r[10] = 1, r[12] = 10, r[15] = 1;
    when(16, now - 17.0), when(32, now), when(40, now + 3e-5);
    r.replace(24, 8, e.bytes, 40, 8);  // (the time that the asker has written there)
    const double arrives = wayTo(*me->second, *asker->second, r.size(), e.at + 3e-5, false);
    say({e.at, e.to, e.from, 'U', 123, 0, r, r.size()});
    if (arrives >= kEver) return;
    Event back;
    back.what = Event::Datagram, back.at = arrives, back.to = e.from, back.from = e.to, back.here = e.there, back.there = e.here, back.bytes = std::move(r);
    post(std::move(back));
}

// ---- The broker -------------------------------------------------------------------------------------------------------------------------------
void Air::reply(int k, const std::string& bytes, double t) {
    if (room(k) >= bytes.size()) put(k, bytes.data(), bytes.size(), t);  // (else its guest does not listen any more: the message is gone)
}
void Air::serve(int k, double t) {
    char b[4096];
    while (const size_t n = get(k, b, sizeof b, t)) end(k)->part.append(b, n);
    while (End* const m = end(k)) {
        if (m->closed) return;
        const size_t n = mqttLength(m->part);
        if (!n) {
            if (m->part.size() < 200000) return;
            return gone(k, t), close(k, t);  // (that is no message)
        }
        const int         head = static_cast<unsigned char>(m->part[0]);
        size_t            from = 1;
        while (static_cast<unsigned char>(m->part[from++]) & 128) {}
        const std::string body = m->part.substr(from, n - from);
        m->part.erase(0, n), m->heard = t;
        if (!message(k, head >> 4, head & 15, body, t)) return close(k, t);
    }
}
bool Air::message(int k, int type, int flags, const std::string& body, double t) {
    End&  m = *end(k);
    Reads r{body};
    if (type == kConnect) {
        const std::string protocol = r.text();
        const int         level = r.byte(), how = r.byte(), alive = r.two();
        std::string       client = r.text();
        if (!r.fine || (protocol != "MQTT" && protocol != "MQIsdp") || m.greeted) return gone(k, t), false;
        if (level != 3 && level != 4) return reply(k, packet(kConnack, 0, {'\0', '\1'}), t), false;  // (5 is not known here)
        if (how & 4) m.willTopic = r.text(), m.will = r.text(), m.willStays = (how & 32) != 0, m.willGrade = std::min(2, how >> 3 & 3);
        if (client.empty()) client = "auto-" + std::to_string(k);
        std::vector<int> twins;
        for (const auto& [j, e] : ends_)
            if (j != k && e.served && e.id == m.id && e.greeted && e.client == client) twins.push_back(j);
        for (int j : twins) gone(j, t), close(j, t);  // (whoever has the same name takes its place)
        m.client = client, m.greeted = true, m.alive = 1.5 * alive;
        if (alive > 0) {
            Event e;
            e.what = Event::Again, e.at = t + m.alive, e.to = e.from = m.id, e.end = k, e.n = 1;
            post(std::move(e));
        }
        return reply(k, packet(kConnack, 0, {'\0', '\0'}), t), true;
    }
    if (!m.greeted) return false;
    switch (type) {
        case kPublish: {
            const std::string topic = r.text();
            const int         grade = flags >> 1 & 3, id = grade ? r.two() : 0;
            if (!r.fine || topic.empty() || topic.find_first_of("+#") != std::string::npos || grade == 3) return gone(k, t), false;
            if (grade) reply(k, packet(grade == 1 ? kPuback : kPubrec, 0, number(id)), t);
            return publish(topic, body.substr(r.at), grade, (flags & 1) != 0, m.id, t), true;
        }
        case kPubrec: return reply(k, packet(kPubrel, 2, number(r.two())), t), true;
        case kPubrel: return reply(k, packet(kPubcomp, 0, number(r.two())), t), true;
        case kSubscribe: {
            std::string              answer = number(r.two());
            std::vector<std::string> fresh;
            while (r.fine && r.at < body.size()) {
                const std::string filter = r.text();
                const int         grade  = std::min(2, r.byte());
                if (!r.fine || filter.empty()) return gone(k, t), false;
                const auto old = std::find_if(m.wants.begin(), m.wants.end(), [&](const auto& w) { return w.first == filter; });
                if (old != m.wants.end()) old->second = grade;
                else m.wants.emplace_back(filter, grade);
                answer += static_cast<char>(grade), fresh.push_back(filter);
            }
            reply(k, packet(kSuback, 0, answer), t);
            for (const auto& [topic, payload] : kept_)  // (what was to stay for whoever comes later)
                for (const std::string& f : fresh)
                    if (topic.first == m.id && mqttMatches(f, topic.second)) {
                        reply(k, packet(kPublish, 1, number(static_cast<int>(topic.second.size())) + topic.second + payload), t);
                        break;
                    }
            return true;
        }
        case kUnsubscribe: {
            const std::string answer = number(r.two());
            while (r.fine && r.at < body.size()) {
                const std::string filter = r.text();
                m.wants.erase(std::remove_if(m.wants.begin(), m.wants.end(), [&](const auto& w) { return w.first == filter; }), m.wants.end());
            }
            return reply(k, packet(kUnsuback, 0, answer), t), true;
        }
        case kPingreq: return reply(k, packet(kPingresp, 0, {}), t), true;
        case kDisconnect: return m.greeted = false, m.wants.clear(), false;
        case kPuback: case kPubcomp: return true;
        default: return gone(k, t), false;
    }
}
void Air::publish(const std::string& topic, const std::string& payload, int grade, bool stays, int broker, double t) {
    if (stays) {
        if (payload.empty()) kept_.erase({broker, topic});
        else if (kept_.size() < 1000) kept_[{broker, topic}] = payload;
    }
    std::vector<std::pair<int, int>> who;  // (the best that one of its filters allows)
    for (const auto& [k, e] : ends_) {
        if (!e.served || e.id != broker || !e.greeted) continue;
        int best = -1;
        for (const auto& [filter, most] : e.wants)
            if (mqttMatches(filter, topic)) best = std::max(best, std::min(most, grade));
        if (best >= 0) who.emplace_back(k, best);
    }
    for (const auto& [k, best] : who) {
        std::string body = number(static_cast<int>(topic.size())) + topic;
        if (best) packets_ = packets_ % 65535 + 1, body += number(packets_);
        reply(k, packet(kPublish, best << 1, body + payload), t);
    }
}
void Air::gone(int k, double t) {
    End* const m = end(k);
    if (!m || !m->greeted) return;
    m->greeted = false, m->wants.clear();
    if (!m->willTopic.empty()) publish(std::string(m->willTopic), std::string(m->will), m->willGrade, m->willStays, m->id, t);
}

// ---- In words ----------------------------------------------------------------------------------------------------------------------------------
namespace {
std::string sizeText(size_t n) {
    char b[40];
    if (n < 1000) std::snprintf(b, sizeof b, "%u byte%s", static_cast<unsigned>(n), n == 1 ? "" : "s");
    else if (n < 1000000) std::snprintf(b, sizeof b, "%.1f kB", static_cast<double>(n) / 1e3);
    else std::snprintf(b, sizeof b, "%.1f MB", static_cast<double>(n) / 1e6);
    return b;
}
// Text as it is, anything else as numbers.
std::string shown(const std::string& s, size_t most = 60) {
    size_t odd = 0, n = std::min<size_t>(s.size(), 200);
    for (size_t i = 0; i < n; ++i) odd += static_cast<unsigned char>(s[i]) < 32 && s[i] != '\n' && s[i] != '\r' && s[i] != '\t';
    std::string r;
    if (odd * 12 > n) {
        for (size_t i = 0; i < std::min<size_t>(s.size(), 16); ++i) {
            char b[8];
            std::snprintf(b, sizeof b, "%s%02X", i ? " " : "", static_cast<unsigned>(static_cast<unsigned char>(s[i])));
            r += b;
        }
        return r + (s.size() > 16 ? " \xE2\x80\xA6" : "");
    }
    for (char c : s) {
        if (static_cast<unsigned char>(c) >= 32) r += c;
        else if (!r.empty() && r.back() != ' ') r += ' ';
        if (r.size() > most) break;
    }
    while (!r.empty() && r.back() == ' ') r.pop_back();
    if (r.size() < most && r.size() + 2 >= std::min(s.size(), most)) return r;
    size_t cut = std::min(r.size(), most);
    while (cut > 0 && cut < r.size() && (static_cast<unsigned char>(r[cut]) & 0xC0) == 0x80) --cut;  // (not in the middle of a character)
    return r.substr(0, cut) + "\xE2\x80\xA6";
}
std::string mqttText(const std::string& s) {
    if (s.size() < 2) return {};
    const int type = static_cast<unsigned char>(s[0]) >> 4;
    size_t    from = 1;
    while (from < s.size() && from < 5 && static_cast<unsigned char>(s[from]) & 128) ++from;
    const std::string body = s.substr(std::min(s.size(), from + 1));
    Reads             r{body};
    switch (type) {
        case kConnect: {
            r.text(), r.byte(), r.byte(), r.two();
            const std::string who = r.text();
            return "connects as " + (who.empty() ? "nobody in particular" : "\"" + shown(who, 40) + "\"");
        }
        case kConnack: r.byte(); return r.byte() == 0 ? "welcome" : "not let in";
        case kPublish: {
            const std::string topic = r.text();
            if (static_cast<unsigned char>(s[0]) & 6) r.two();
            return topic + ": " + shown(body.substr(std::min(body.size(), r.at)));
        }
        case kPuback: case kPubcomp: return "got it";
        case kPubrec: case kPubrel: return "got it, and once only";
        case kSubscribe: r.two(); return "wants to hear of " + shown(r.text(), 50);
        case kSuback: return "you will";
        case kUnsubscribe: r.two(); return "wants no more of " + shown(r.text(), 50);
        case kUnsuback: return "you will not";
        case kPingreq: return "are you there?";
        case kPingresp: return "yes";
        case kDisconnect: return "goodbye";
        default: return {};
    }
}
std::string httpText(const Saying& s) {
    const std::string& b    = s.bytes;
    const size_t       line = std::min(b.find_first_of("\r\n"), b.size());
    if (beginsWith(b, "HTTP/1.")) {
        std::string r = b.substr(std::min<size_t>(line, 9), std::min<size_t>(60, line - std::min<size_t>(line, 9)));
        std::string low = b.substr(0, std::min(b.find("\r\n\r\n"), b.size()));
        for (char& c : low) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        if (const size_t at = low.find("content-type:"); at != std::string::npos) {
            const size_t a = low.find_first_not_of(' ', at + 13), z = low.find_first_of(";\r\n", a);
            if (a != std::string::npos) r += ", " + low.substr(a, std::min<size_t>(60, std::min(z, low.size()) - a));
        }
        return r + ", " + sizeText(s.size);
    }
    for (const char* m : {"GET ", "POST ", "PUT ", "DELETE ", "HEAD ", "PATCH ", "OPTIONS "}) {
        if (!beginsWith(b, m)) continue;
        std::string r = b.substr(0, std::min(b.rfind(" HTTP/", line), line));
        if (const size_t at = b.find("\r\n\r\n"); at != std::string::npos && at + 4 < b.size()) r += "  " + shown(b.substr(at + 4));
        return shown(r, 90);
    }
    return {};
}
std::string service(int port) {
    static const std::pair<int, const char*> kKnown[] = {{80, "HTTP"}, {443, "HTTPS"}, {1883, "MQTT"}, {8883, "MQTT"}, {53, "names"}, {123, "time"}, {23, "Telnet"}, {22, "SSH"}, {21, "FTP"}, {502, "Modbus"}, {3232, "OTA"}};
    for (const auto& [p, name] : kKnown)
        if (p == port) return "port " + std::to_string(port) + " (" + name + ")";
    return "port " + std::to_string(port);
}
}  // namespace

std::string sayingText(const Saying& s) {
    switch (s.kind) {
        case 'C': return "calls " + service(s.port);
        case 'R': return "calls " + (s.to ? "" : s.bytes + ", ") + service(s.port) + (!s.to ? ": no answer" : s.bytes.empty() ? ": refused, nobody listens there" : ": refused, that one only listens to itself");
        case 'X': return "nobody is called " + s.bytes;
        case 'J': return "joins as " + s.bytes;
        case 'L': return "leaves the network";
        case 'N': return "where is " + s.bytes + "?";
        case 'E': return shown(s.bytes);
        case 'U':
            if (s.port == 123 && s.size >= 48) return (static_cast<unsigned char>(s.bytes[0]) & 7) == 3 ? "what time is it?" : "tells the time";
            return shown(s.bytes);
        default: break;
    }
    if (s.port == 1883) {
        if (const std::string t = mqttText(s.bytes); !t.empty()) return t;
    }
    if (const std::string t = httpText(s); !t.empty()) return t;
    return shown(s.bytes) + (s.size > 60 ? " (" + sizeText(s.size) + ")" : "");
}

}  // namespace ckt
