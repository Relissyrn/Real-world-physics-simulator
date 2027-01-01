// =============================================================================
//  circuit/sheet.cpp  -  the schematic (see sheet.hpp)
// =============================================================================
#include "sheet.hpp"
#include "boards.hpp"

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <queue>
#include <sstream>

namespace ckt {

namespace {

constexpr int kFar = 2000;  // no part lies further out than this

// A place in a part's own coordinates, seen from the sheet; 'x' and 'y' need not be whole.
void turned(const Part& p, double x, double y, double& sx, double& sy) {
    if (p.flip) x = -x;
    for (int i = 0; i < (p.turn & 3); ++i) {
        const double was = x;
        x = -y, y = was;
    }
    sx = p.at.x + x, sy = p.at.y + y;
}

// Drops corners that are none: doubled ones, and those in the middle of a straight stretch.
std::vector<Spot> simple(const std::vector<Spot>& pts) {
    std::vector<Spot> r;
    for (const Spot& s : pts) {
        if (!r.empty() && r.back() == s) continue;
        if (r.size() >= 2) {
            const Spot &a = r[r.size() - 2], &b = r.back();
            const bool level = a.y == b.y && b.y == s.y, upright = a.x == b.x && b.x == s.x;
            if ((level && (b.x - a.x > 0) == (s.x - b.x > 0)) || (upright && (b.y - a.y > 0) == (s.y - b.y > 0))) {
                r.back() = s;
                continue;
            }
        }
        r.push_back(s);
    }
    return r;
}

// Every stretch horizontal or vertical: where one is slanted, a corner is put in.
std::vector<Spot> squared(const std::vector<Spot>& pts) {
    std::vector<Spot> r;
    for (const Spot& s : pts) {
        if (!r.empty() && r.back().x != s.x && r.back().y != s.y) r.push_back({s.x, r.back().y});
        r.push_back(s);
    }
    return simple(r);
}

int sign(int v) { return v > 0 ? 1 : v < 0 ? -1 : 0; }

std::string number(double v) {
    char b[40];
    for (int digits : {6, 9, 12, 17}) {  // the shortest that reads back the same
        std::snprintf(b, sizeof b, "%.*g", digits, v);
        if (std::atof(b) == v) break;
    }
    return b;
}

std::string upper(std::string s) {
    for (char& c : s)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    return s;
}

std::string clean(const std::string& s) {  // a part's name: one word
    std::string r;
    for (char c : s)
        if (c == '+' || c == '-' || c == '_' || c == '/' || c == '.' || (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c & 0x80)) r += c;
    return r.substr(0, 24);
}

}  // namespace

// ---- Parts ---------------------------------------------------------------------------------------------------
int Sheet::part(int id) const {
    for (size_t i = 0; i < parts.size(); ++i)
        if (parts[i].id == id) return static_cast<int>(i);
    return -1;
}
int Sheet::wire(int id) const {
    for (size_t i = 0; i < wires.size(); ++i)
        if (wires[i].id == id) return static_cast<int>(i);
    return -1;
}
int Sheet::named(const std::string& name) const {
    for (size_t i = 0; i < parts.size(); ++i)
        if (parts[i].name == name) return static_cast<int>(i);
    return -1;
}
bool Sheet::pinAt(const std::string& pin, Spot& at) const {
    const size_t dot = pin.find('.');
    const int    i   = named(pin.substr(0, dot));
    if (i < 0) return false;
    const Part& p = parts[static_cast<size_t>(i)];
    int         k = dot == std::string::npos ? 0 : p.kind().pin(pin.substr(dot + 1).c_str());
    if (k < 0 && isBoard(p.is)) k = boardOf(p.is).pinNamed(pin.substr(dot + 1));
    if (k < 0 || k >= static_cast<int>(p.kind().pins.size())) return false;
    at = p.pin(k);
    return true;
}
std::string Sheet::freeName(const std::string& letter) const {
    int most = 0;
    for (const Part& p : parts) {
        if (p.name.compare(0, letter.size(), letter) != 0 || p.name.size() == letter.size() || p.name.size() > letter.size() + 6) continue;
        if (p.name.find_first_not_of("0123456789", letter.size()) == std::string::npos) most = std::max(most, std::atoi(p.name.c_str() + letter.size()));
    }
    return letter + std::to_string(most + 1);
}
int Sheet::add(Part p) {
    p.id   = next_++;
    p.name = clean(p.name);
    if (p.name.empty() || named(p.name) >= 0) p.name = freeName(p.kind().letter);
    p.at.x = std::clamp(p.at.x, -kFar, kFar), p.at.y = std::clamp(p.at.y, -kFar, kFar);
    parts.push_back(std::move(p));
    return static_cast<int>(parts.size()) - 1;
}
// Two networks of the same name: a board joins the nearer one, and does not reach those that are in the other.
void Sheet::ownNetwork(Part& p) const {
    if (p.is != Is::Router) return;
    const auto        nameOf = [](const Part& q) { return q.text.substr(0, q.text.find('\n')); };
    const auto        taken  = [&](const std::string& s) { return std::any_of(parts.begin(), parts.end(), [&](const Part& q) { return q.is == Is::Router && nameOf(q) == s; }); };
    const std::string name   = nameOf(p);
    if (!taken(name)) return;
    const size_t end  = name.find_last_not_of("0123456789");
    std::string  base = end != std::string::npos && end + 1 < name.size() && name[end] == ' ' ? name.substr(0, end) : name.substr(0, 28);
    int          k    = 2;
    while (taken(base + " " + std::to_string(k))) ++k;
    p.text.replace(0, name.size(), base + " " + std::to_string(k));
    p.put("lan", std::min(k, 254));
}
bool Sheet::rename(int id, const std::string& name) {
    const std::string s = clean(name);
    const int         i = part(id), other = named(s);
    if (i < 0 || s.empty() || (other >= 0 && other != i)) return false;
    parts[static_cast<size_t>(i)].name = s;
    return true;
}
size_t Sheet::bytes() const {
    size_t n = 0;
    for (const Part& p : parts) n += sizeof(Part) + 60 + p.v.size() * sizeof(p.v[0]) + p.text.size() + 100 * p.files.all().size() + p.files.bytes() / 16;  // (copies share the files)
    for (const Wire& w : wires) n += sizeof(Wire) + 20 + w.pts.size() * sizeof(Spot);
    return n;
}
void Sheet::erase(const std::set<int>& ids) {
    parts.erase(std::remove_if(parts.begin(), parts.end(), [&](const Part& p) { return ids.count(p.id) != 0; }), parts.end());
    wires.erase(std::remove_if(wires.begin(), wires.end(), [&](const Wire& w) { return ids.count(w.id) != 0; }), wires.end());
    tidy();
}
void Sheet::join(const std::vector<Spot>& pts) {
    Wire w;
    w.pts = squared(pts);
    if (w.pts.size() < 2) return;
    w.id = next_++;
    wires.push_back(std::move(w));
}

// ---- Order among the wires --------------------------------------------------------------------------------------
void Sheet::tidy() {
    struct Stretch {
        int from, to, id;
    };
    std::map<int, std::vector<Stretch>> level, upright;  // by row, by column
    std::set<Spot>                      ends, pinned;     // where something ends; where a pin is
    for (const Part& p : parts)
        for (size_t k = 0; k < p.kind().pins.size(); ++k) pinned.insert(p.pin(static_cast<int>(k)));
    for (Wire& w : wires) {
        w.pts = squared(w.pts);
        for (size_t i = 0; i + 1 < w.pts.size(); ++i) {
            const Spot a = w.pts[i], b = w.pts[i + 1];
            if (a.y == b.y) level[a.y].push_back({std::min(a.x, b.x), std::max(a.x, b.x), w.id});
            else upright[a.x].push_back({std::min(a.y, b.y), std::max(a.y, b.y), w.id});
            ends.insert(a), ends.insert(b);
        }
    }
    ends.insert(pinned.begin(), pinned.end());
    // Cut into edges between neighbouring points at which something ends.
    struct Edge {
        Spot a, b;
        int  id;
        bool used = false;
    };
    std::vector<Edge>                       edges;
    std::map<Spot, std::vector<size_t>>     at;
    std::map<int, std::vector<int>>         byRow, byColumn;
    for (const Spot& s : ends) byRow[s.y].push_back(s.x), byColumn[s.x].push_back(s.y);
    auto cut = [&](std::map<int, std::vector<Stretch>>& lines, std::map<int, std::vector<int>>& points, bool across) {
        for (auto& [line, all] : lines) {
            std::vector<int>& marks = points[line];
            std::sort(marks.begin(), marks.end());
            std::sort(all.begin(), all.end(), [](const Stretch& p, const Stretch& q) { return p.from != q.from ? p.from < q.from : p.id < q.id; });
            for (size_t i = 0; i < all.size();) {  // stretches on top of each other are one
                int to = all[i].to;
                size_t j = i + 1;
                while (j < all.size() && all[j].from < to) to = std::max(to, all[j].to), ++j;
                for (size_t k = 0; k + 1 < marks.size(); ++k) {
                    if (marks[k] < all[i].from || marks[k + 1] > to) continue;
                    Edge e;
                    e.a = across ? Spot{marks[k], line} : Spot{line, marks[k]}, e.b = across ? Spot{marks[k + 1], line} : Spot{line, marks[k + 1]};
                    e.id = all[i].id;
                    for (size_t n = i; n < j; ++n)
                        if (all[n].from <= marks[k] && all[n].to >= marks[k + 1]) {
                            e.id = all[n].id;
                            break;
                        }
                    at[e.a].push_back(edges.size()), at[e.b].push_back(edges.size());
                    edges.push_back(e);
                }
                i = j;
            }
        }
    };
    cut(level, byRow, true);
    cut(upright, byColumn, false);
    // And put together again, from junction to junction.
    std::vector<Wire> fresh;
    std::set<int>     taken;
    auto              walk = [&](const Spot& from, size_t first) {
        Wire   w;
        Spot   here = from;
        size_t e    = first;
        w.pts.push_back(here);
        w.id = edges[e].id;
        for (;;) {
            edges[e].used = true;
            here          = edges[e].a == here ? edges[e].b : edges[e].a;
            w.pts.push_back(here);
            const std::vector<size_t>& out = at[here];
            if (out.size() != 2 || pinned.count(here)) break;
            const size_t next = out[0] == e ? out[1] : out[0];
            if (edges[next].used) break;
            e = next;
        }
        w.pts = simple(w.pts);
        if (w.pts.size() < 2) return;
        if (!taken.insert(w.id).second) w.id = next_++, taken.insert(w.id);
        fresh.push_back(std::move(w));
    };
    for (const auto& [spot, out] : at)
        if (out.size() != 2 || pinned.count(spot))
            for (size_t e : out)
                if (!edges[e].used) walk(spot, e);
    for (size_t e = 0; e < edges.size(); ++e)
        if (!edges[e].used) walk(edges[e].a, e);  // (rings)
    std::sort(fresh.begin(), fresh.end(), [](const Wire& a, const Wire& b) { return a.id < b.id; });
    wires.swap(fresh);
}

bool Sheet::insert(int id) {
    tidy();
    const int i = part(id);
    if (i < 0 || parts[static_cast<size_t>(i)].kind().pins.size() != 2) return false;
    const Spot a = parts[static_cast<size_t>(i)].pin(0), b = parts[static_cast<size_t>(i)].pin(1);
    for (size_t w = 0; w < wires.size(); ++w) {
        const std::vector<Spot>& p = wires[w].pts;
        if (p.size() != 2 || !((p[0] == a && p[1] == b) || (p[0] == b && p[1] == a))) continue;
        wires.erase(wires.begin() + static_cast<std::ptrdiff_t>(w));
        return true;
    }
    return false;
}

// ---- Moving ----------------------------------------------------------------------------------------------------------
// The places that go along when 'ids' are moved: their pins, the ends of their wires, and the junctions between them.
std::set<Spot> Sheet::moving(const std::set<int>& ids) const {
    std::set<Spot> go, stay;
    for (const Part& p : parts)
        for (size_t k = 0; k < p.kind().pins.size(); ++k) (ids.count(p.id) ? go : stay).insert(p.pin(static_cast<int>(k)));
    std::set<Spot> pins = go;
    pins.insert(stay.begin(), stay.end());
    for (const Spot& s : stay) go.erase(s);
    std::map<Spot, std::vector<size_t>> at;
    for (size_t w = 0; w < wires.size(); ++w) {
        for (const Spot& end : {wires[w].pts.front(), wires[w].pts.back()}) {
            at[end].push_back(w);
            if (ids.count(wires[w].id) && !pins.count(end)) go.insert(end);
        }
    }
    for (bool more = true; more;) {
        more = false;
        for (const auto& [spot, all] : at) {
            if (pins.count(spot) || go.count(spot)) continue;
            const bool goes = std::all_of(all.begin(), all.end(), [&](size_t w) { return go.count(wires[w].pts.front() == spot ? wires[w].pts.back() : wires[w].pts.front()) != 0; });
            if (goes) go.insert(spot), more = true;
        }
    }
    return go;
}

std::vector<int> Sheet::grouping(const Nets& n) {
    std::map<int, int> seen;
    std::vector<int>   r;
    for (const std::vector<int>& pins : n.pins)
        for (int net : pins) r.push_back(seen.insert({net, static_cast<int>(seen.size())}).first->second);
    return r;
}

// Which pins should be connected once everything is at its new place: those that were; and where a pin or a junction has come
// onto another pin or onto a wire that stays, these two nets as well.
std::vector<int> Sheet::meant(const std::map<Spot, Spot>& now, const std::set<int>& whole, const Nets& before) const {
    std::vector<int> up(static_cast<size_t>(before.count) + 1);
    for (size_t i = 0; i < up.size(); ++i) up[i] = static_cast<int>(i);
    auto root  = [&](int n) { while (up[static_cast<size_t>(n)] != n) n = up[static_cast<size_t>(n)]; return n; };
    auto unite = [&](int a, int b) { up[static_cast<size_t>(std::max(root(a), root(b)))] = std::min(root(a), root(b)); };
    auto end   = [&](const Spot& s) { const auto it = now.find(s); return it == now.end() ? s : it->second; };
    std::map<Spot, int> places;
    auto                is = [&](const Spot& s, int net) { unite(places.insert({s, net}).first->second, net); };
    for (size_t i = 0; i < parts.size(); ++i)
        for (size_t k = 0; k < before.pins[i].size(); ++k) is(parts[i].pin(static_cast<int>(k)), before.pins[i][k]);
    for (size_t w = 0; w < before.wires.size(); ++w)
        for (const Spot& s : {wires[w].pts.front(), wires[w].pts.back()}) is(whole.count(wires[w].id) ? s : end(s), before.wires[w]);
    for (size_t w = 0; w < before.wires.size(); ++w) {
        const std::vector<Spot>& p = wires[w].pts;
        if (whole.count(wires[w].id) || now.count(p.front()) || now.count(p.back())) continue;
        for (const auto& [s, net] : places)
            for (size_t i = 0; i + 1 < p.size(); ++i)
                if (s.x >= std::min(p[i].x, p[i + 1].x) && s.x <= std::max(p[i].x, p[i + 1].x) && s.y >= std::min(p[i].y, p[i + 1].y) && s.y <= std::max(p[i].y, p[i + 1].y)) unite(net, before.wires[w]);
    }
    Nets n = before;
    for (std::vector<int>& pins : n.pins)
        for (int& net : pins) net = root(net);
    return grouping(n);
}

// Leads wires anew. Later attempts take them in another order, and no longer spare those that have moved as a whole. 'hard' gets
// the wires that found no way without touching others; these go first the next time, while there is still room.
void Sheet::lead(std::vector<Lead> open, int attempt, std::vector<int>& hard) {
    std::set<int> todo;
    if (attempt == 0) open.erase(std::remove_if(open.begin(), open.end(), [](const Lead& l) { return l.rigid; }), open.end());
    for (const Lead& l : open) todo.insert(wires[l.wire].id);
    auto far = [](const Lead& l) { return std::abs(l.a.x - l.b.x) + std::abs(l.a.y - l.b.y); };
    if (attempt == 1) std::reverse(open.begin(), open.end());
    if (attempt >= 2) std::stable_sort(open.begin(), open.end(), [&](const Lead& p, const Lead& q) { return attempt % 2 ? far(p) > far(q) : far(p) < far(q); });
    if (attempt >= 1)
        std::stable_sort(open.begin(), open.end(), [&](const Lead& p, const Lead& q) {
            return std::find(hard.begin(), hard.end(), wires[p.wire].id) < std::find(hard.begin(), hard.end(), wires[q.wire].id);
        });
    std::vector<int> stuck;
    for (size_t n = 0; n < open.size(); ++n) {
        Wire&      w = wires[open[n].wire];
        const Spot a = open[n].a, b = open[n].b;
        if (a == b) {
            w.pts = {a, a};
            todo.erase(w.id);
            continue;
        }
        Router way(*this, todo);
        for (size_t k = n + 1; k < open.size(); ++k) way.avoid(open[k].a), way.avoid(open[k].b);
        todo.erase(w.id);
        // The corners stay where they are if that makes a good way: only the last stretches grow or shrink.
        std::vector<Spot> kept = w.pts;
        auto              pull = [](std::vector<Spot>& p, Spot to) {  // moves the last point
            if (p.size() < 3) return false;
            const Spot was = p.back();
            Spot&      by  = p[p.size() - 2];
            if (by.y == was.y) by.y = to.y;
            else by.x = to.x;
            p.back() = to;
            return true;
        };
        bool fine = attempt == 0;
        if (fine && b != w.pts.back()) fine = pull(kept, b);
        if (fine && a != w.pts.front()) {
            std::reverse(kept.begin(), kept.end());
            fine = pull(kept, a);
            std::reverse(kept.begin(), kept.end());
        }
        const std::vector<Spot> best = way.path(a, b);
        kept  = squared(kept);
        w.pts = fine && kept.size() >= 2 && way.cost(kept) <= way.cost(best) + 8.0 ? kept : best;
        if (!way.clean(w.pts)) stuck.push_back(w.id);
    }
    for (int id : stuck) hard.erase(std::remove(hard.begin(), hard.end(), id), hard.end());
    hard.insert(hard.begin(), stuck.begin(), stuck.end());
    tidy();
}

// 'now' tells where places have gone; wires of which both ends did (their ids in 'whole') are there already.
void Sheet::follow(const std::map<Spot, Spot>& now, const std::set<int>& whole, const Nets& before) {
    const std::vector<int> wanted = meant(now, whole, before);
    std::vector<Lead>      open;
    auto                   end = [&](const Spot& s) {
        const auto it = now.find(s);
        return it == now.end() ? s : it->second;
    };
    for (size_t i = 0; i < wires.size(); ++i) {
        const Spot a = wires[i].pts.front(), b = wires[i].pts.back();
        if (whole.count(wires[i].id)) open.push_back({i, a, b, true});
        else if (now.count(a) || now.count(b)) open.push_back({i, end(a), end(b), false});
    }
    const std::vector<Wire> start = wires;
    std::vector<Wire>       best;
    std::vector<int>        hard;
    int                     most = -1;
    for (int attempt = 0; attempt < 10; ++attempt) {
        wires = start;
        lead(open, attempt, hard);
        const Nets n = nets();
        if (grouping(n) == wanted) return;  // no wire has touched another one that is not of its net
        if (n.count > most) most = n.count, best = wires;
    }
    wires = best;  // (where pins stand side by side there may be no way out)
}

void Sheet::move(const std::set<int>& ids, int dx, int dy) {
    if (dx == 0 && dy == 0) return;
    const Nets           before = nets();
    const std::set<Spot> go     = moving(ids);
    std::map<Spot, Spot> now;
    for (const Spot& s : go) now[s] = {s.x + dx, s.y + dy};
    // Two pins that touch are pulled apart: a wire takes the place of their contact.
    std::set<Spot>                 staying;
    std::vector<std::vector<Spot>> bonds;
    for (const Part& p : parts)
        if (!ids.count(p.id))
            for (size_t k = 0; k < p.kind().pins.size(); ++k) staying.insert(p.pin(static_cast<int>(k)));
    for (Part& p : parts) {
        if (!ids.count(p.id)) continue;
        for (size_t k = 0; k < p.kind().pins.size(); ++k) {
            const Spot s = p.pin(static_cast<int>(k));
            if (staying.count(s)) bonds.push_back({s, {s.x + dx, s.y + dy}});
        }
        p.at.x = std::clamp(p.at.x + dx, -kFar, kFar), p.at.y = std::clamp(p.at.y + dy, -kFar, kFar);
    }
    std::set<int> whole;
    for (Wire& w : wires) {
        if (!go.count(w.pts.front()) || !go.count(w.pts.back())) continue;
        whole.insert(w.id);
        for (Spot& s : w.pts) s.x += dx, s.y += dy;
    }
    // Wires that were picked but hang on something that stays keep their ends there.
    for (const auto& b : bonds) join(Router(*this).path(b[0], b[1])), whole.insert(wires.back().id);
    follow(now, whole, before);
}

void Sheet::turn(const std::set<int>& ids, int quarters) {
    quarters = ((quarters % 4) + 4) % 4;
    if (quarters == 0 || ids.empty()) return;
    long long x = 0, y = 0, n = 0;
    for (const Part& p : parts)
        if (ids.count(p.id)) x += p.at.x, y += p.at.y, ++n;
    if (n == 0) return;
    const Spot mid{static_cast<int>(std::floor(static_cast<double>(x) / static_cast<double>(n) + 0.5)), static_cast<int>(std::floor(static_cast<double>(y) / static_cast<double>(n) + 0.5))};
    auto       to = [&](Spot s) {
        for (int i = 0; i < quarters; ++i) s = Spot{mid.x - (s.y - mid.y), mid.y + (s.x - mid.x)};
        return s;
    };
    const Nets           before = nets();
    const std::set<Spot> go     = moving(ids);
    std::map<Spot, Spot> now;
    for (const Spot& s : go) now[s] = to(s);
    for (Part& p : parts)
        if (ids.count(p.id)) p.at = to(p.at), p.turn = (p.turn + quarters) & 3;
    std::set<int> whole;
    for (Wire& w : wires) {
        if (!go.count(w.pts.front()) || !go.count(w.pts.back())) continue;
        whole.insert(w.id);
        for (Spot& s : w.pts) s = to(s);
    }
    follow(now, whole, before);
}

void Sheet::mirror(const std::set<int>& ids) {
    long long x = 0, n = 0;
    for (const Part& p : parts)
        if (ids.count(p.id)) x += p.at.x, ++n;
    if (n == 0) return;
    const int              mid    = static_cast<int>(std::floor(static_cast<double>(x) / static_cast<double>(n) + 0.5));
    auto                   to     = [&](Spot s) { return Spot{2 * mid - s.x, s.y}; };
    const Nets             before = nets();
    const std::set<Spot>   go     = moving(ids);
    std::map<Spot, Spot>   now;
    for (const Spot& s : go) now[s] = to(s);
    for (Part& p : parts)
        if (ids.count(p.id)) p.at = to(p.at), p.turn = (4 - p.turn) & 3, p.flip = !p.flip;
    std::set<int> whole;
    for (Wire& w : wires) {
        if (!go.count(w.pts.front()) || !go.count(w.pts.back())) continue;
        whole.insert(w.id);
        for (Spot& s : w.pts) s = to(s);
    }
    follow(now, whole, before);
}

void Sheet::shift(int id, int stretch, int by) {
    const int i = wire(id);
    if (i < 0 || by == 0) return;
    std::vector<Spot>& p = wires[static_cast<size_t>(i)].pts;
    if (stretch < 0 || stretch + 1 >= static_cast<int>(p.size())) return;
    const size_t k    = static_cast<size_t>(stretch);
    const bool   flat = p[k].y == p[k + 1].y;
    Spot         a = p[k], b = p[k + 1];
    (flat ? a.y : a.x) += by, (flat ? b.y : b.x) += by;
    std::vector<Spot> r(p.begin(), p.begin() + static_cast<std::ptrdiff_t>(k));
    if (k == 0) r.push_back(p.front());
    r.push_back(a), r.push_back(b);
    if (k + 2 == p.size()) r.push_back(p.back());
    r.insert(r.end(), p.begin() + static_cast<std::ptrdiff_t>(k) + 2, p.end());
    p = squared(r);
    tidy();
}

// ---- Shapes ---------------------------------------------------------------------------------------------------------------
Rect Sheet::box(const Part& p) const {
    const Kind& k  = p.kind();
    double      x1 = k.x1, y1 = k.y1;
    if (p.is == Is::Label || p.is == Is::Note) {  // as wide as their words
        size_t widest = 0, now = 0, lines = 1;
        for (char c : p.text) {
            if (c == '\n') widest = std::max(widest, now), now = 0, ++lines;
            else now += (c & 0xC0) != 0x80;
        }
        x1 = (p.is == Is::Label ? 1.0 : 0.4) + 0.62 * static_cast<double>(std::max(widest, now));
        if (p.is == Is::Note) y1 = -0.7 + 1.4 * static_cast<double>(lines);
    }
    double ax, ay, bx, by;
    turned(p, k.x0, k.y0, ax, ay), turned(p, x1, y1, bx, by);
    return {std::min(ax, bx), std::min(ay, by), std::max(ax, bx), std::max(ay, by)};
}
Rect Sheet::bounds() const {
    std::set<int> all;
    for (const Part& p : parts) all.insert(p.id);
    for (const Wire& w : wires) all.insert(w.id);
    return bounds(all);
}
Rect Sheet::bounds(const std::set<int>& ids) const {
    Rect r{1e9, 1e9, -1e9, -1e9};
    for (const Part& p : parts) {
        if (!ids.count(p.id)) continue;
        const Rect b = box(p);
        r.take(b.x0, b.y0), r.take(b.x1, b.y1);
        for (size_t k = 0; k < p.kind().pins.size(); ++k) r.take(p.pin(static_cast<int>(k)).x, p.pin(static_cast<int>(k)).y);
    }
    for (const Wire& w : wires)
        if (ids.count(w.id))
            for (const Spot& s : w.pts) r.take(s.x, s.y);
    return r.x0 > r.x1 ? Rect{0.0, 0.0, 0.0, 0.0} : r;
}

std::string Sheet::option(const std::string& key) const {
    for (const auto& [k, v] : options_)
        if (k == key) return v;
    return "";
}
double Sheet::option(const std::string& key, double otherwise) const {
    const std::string v = option(key);
    return v.empty() ? otherwise : std::atof(v.c_str());
}
void Sheet::setOption(const std::string& key, const std::string& value) {
    const auto it = std::find_if(options_.begin(), options_.end(), [&](const auto& o) { return o.first == key; });
    if (value.empty()) {
        if (it != options_.end()) options_.erase(it);
    } else if (it != options_.end()) {
        it->second = value;
    } else {
        options_.push_back({key, value});
    }
}
void Sheet::setOption(const std::string& key, double value) { setOption(key, number(value)); }

// ---- What is connected -------------------------------------------------------------------------------------------------------
int bottomOf(const Part& p) {
    switch (p.is) {
        case Is::Battery: case Is::Supply: case Is::Sine: case Is::Generator: case Is::Solar: case Is::CurrentSource: return 1;
        case Is::Timer: return 0;
        case Is::Regulator: case Is::Infrared: return 1;
        case Is::Bridge: return 6;
        case Is::Adc: return 15;
        case Is::Servo: return 2;
        case Is::Ultrasonic: return 3;
        case Is::Encoder: case Is::Uln2003: return 4;
        case Is::Joystick: case Is::Lcd16: return 0;
        case Is::Pir: return 2;
        case Is::A4988: return 9;
        case Is::OpAmp: case Is::Comparator: return 4;
        default: break;
    }
    if (isBoard(p.is)) {
        const Board& b = boardOf(p.is);
        for (size_t i = 0; i < b.pins.size(); ++i)
            if (b.pins[i].foot == Foot::Ground) return static_cast<int>(i);
    }
    return -1;
}

int Sheet::length(const Wire& w) {
    int sum = 0;
    for (size_t i = 0; i + 1 < w.pts.size(); ++i) sum += std::abs(w.pts[i + 1].x - w.pts[i].x) + std::abs(w.pts[i + 1].y - w.pts[i].y);
    return sum;
}

Nets Sheet::nets(bool apart) const {
    Nets                n;
    n.apart = apart;
    std::map<Spot, int> places;
    std::vector<int>    up, wiresAt, pinsAt;
    auto                place = [&](Spot s) {
        const auto [it, fresh] = places.insert({s, static_cast<int>(up.size())});
        if (fresh) up.push_back(it->second), wiresAt.push_back(0), pinsAt.push_back(0);
        return static_cast<size_t>(it->second);
    };
    std::function<size_t(size_t)> root = [&](size_t i) {
        while (up[i] != static_cast<int>(i)) i = static_cast<size_t>(up[i] = up[static_cast<size_t>(up[i])]);
        return i;
    };
    auto join = [&](size_t a, size_t b) {
        a = root(a), b = root(b);
        if (a != b) up[std::max(a, b)] = static_cast<int>(std::min(a, b));
    };
    std::vector<std::vector<size_t>> of(parts.size());
    std::map<std::string, size_t>    named;
    std::map<size_t, std::string>    said;
    size_t                           ground = SIZE_MAX;
    for (size_t i = 0; i < parts.size(); ++i) {
        const Part& p = parts[i];
        for (size_t k = 0; k < p.kind().pins.size(); ++k) {
            const size_t s = place(p.pin(static_cast<int>(k)));
            of[i].push_back(s), ++pinsAt[s];
        }
        std::string name = p.is == Is::Label ? upper(clean(p.text)) : std::string();
        if (p.is == Is::Ground || name == "GND" || name == "0V") {
            if (ground == SIZE_MAX) ground = of[i][0];
            else join(ground, of[i][0]);
        } else if (!name.empty()) {
            const auto [it, fresh] = named.insert({name, of[i][0]});
            if (!fresh) join(it->second, of[i][0]);
        }
    }
    for (const Wire& w : wires) {
        const size_t a = place(w.pts.front()), b = place(w.pts.back());
        ++wiresAt[a], ++wiresAt[b];
        if (!apart) join(a, b);
        n.wires.push_back(static_cast<int>(a)), n.ends.push_back(static_cast<int>(b));
    }
    for (const Part& p : parts)
        if (p.is == Is::Label) {
            const size_t r = root(place(p.at));
            if (!said.count(r)) said[r] = clean(p.text);
        }
    n.ground = ground != SIZE_MAX;
    // Without a ground symbol the pin that people would take for 0 V: a computer's GND, a battery's minus. (Gates have
    // theirs already, inside: then no other net is made to be it.)
    if (!n.ground) {
        int best = 100;
        for (const Part& p : parts)
            if (p.is >= Is::Not && p.is <= Is::FlipFlop) best = 99;
        for (size_t i = 0; i < parts.size(); ++i) {
            const int  b    = bottomOf(parts[i]);
            const Is   is   = parts[i].is;
            const int  rank = b < 0 ? 99 : isBoard(is) ? 1 : is == Is::Battery || is == Is::Supply ? 2 : 3;
            const auto used = [&](size_t s) { return pinsAt[s] + wiresAt[s] > 1; };
            if (parts[i].kind().pins.empty() || is == Is::Label || is == Is::Probe) continue;
            if (b >= 0) {  // (of a computer's grounds, one that something is connected to)
                int pin = b;
                if (isBoard(is))
                    for (size_t k = 0; k < of[i].size() && !used(of[i][static_cast<size_t>(pin)]); ++k)
                        if (boardOf(is).pins[k].foot == Foot::Ground && used(of[i][k])) pin = static_cast<int>(k);
                if (rank < best) best = rank, ground = of[i][static_cast<size_t>(pin)], n.zeroPart = static_cast<int>(i), n.zeroPin = pin;
            } else if (rank < best) {
                best = rank, ground = of[i][0], n.zeroPart = static_cast<int>(i), n.zeroPin = 0;
            }
        }
    }
    // Numbers: 0 is ground; then those that a floating part of the circuit would be measured from, then the rest.
    std::vector<int> number(up.size(), -1);
    if (ground != SIZE_MAX) number[root(ground)] = 0;
    for (int round = 0; round < 2; ++round)
        for (size_t i = 0; i < parts.size(); ++i) {
            const int b = bottomOf(parts[i]);
            for (size_t k = 0; k < of[i].size(); ++k) {
                if (round == 0 && static_cast<int>(k) != b) continue;
                int& m = number[root(of[i][k])];
                if (m < 0) m = ++n.count;
            }
        }
    for (std::vector<int>* side : {&n.wires, &n.ends})
        for (int& w : *side) {
            int& m = number[root(static_cast<size_t>(w))];
            if (m < 0) m = ++n.count;
            w = m;
        }
    n.names.assign(static_cast<size_t>(n.count) + 1, "");
    n.names[0] = "GND";
    for (const auto& [r, name] : said)
        if (number[root(r)] > 0) n.names[static_cast<size_t>(number[root(r)])] = name;
    for (size_t i = 1; i < n.names.size(); ++i)
        if (n.names[i].empty()) n.names[i] = "N" + std::to_string(i);
    for (size_t i = 0; i < parts.size(); ++i) {
        n.pins.emplace_back(), n.loose.emplace_back();
        for (size_t s : of[i]) n.pins.back().push_back(number[root(s)]), n.loose.back().push_back(pinsAt[s] + wiresAt[s] < 2);
    }
    for (const auto& [spot, s] : places)
        if (wiresAt[static_cast<size_t>(s)] + pinsAt[static_cast<size_t>(s)] >= 3 && wiresAt[static_cast<size_t>(s)] >= 1) n.knots.push_back(spot);
    return n;
}

// ---- Ways for wires -----------------------------------------------------------------------------------------------------------------
Router::Router(const Sheet& s, const std::set<int>& without) {
    const Rect all = s.bounds();
    x0_ = static_cast<int>(std::floor(all.x0)) - 2, y0_ = static_cast<int>(std::floor(all.y0)) - 2;
    w_  = std::min(4 * kFar, static_cast<int>(std::ceil(all.x1)) - x0_ + 3), h_ = std::min(4 * kFar, static_cast<int>(std::ceil(all.y1)) - y0_ + 3);
    map_.assign(static_cast<size_t>(w_) * static_cast<size_t>(h_), 0);
    for (const Part& p : s.parts) {
        if (without.count(p.id)) continue;
        const Rect b = s.box(p);
        for (int y = static_cast<int>(std::ceil(b.y0)); y <= b.y1; ++y)
            for (int x = static_cast<int>(std::ceil(b.x0)); x <= b.x1; ++x) mark(x, y, kBody);
        for (size_t k = 0; k < p.kind().pins.size(); ++k) {
            const Spot q = p.pin(static_cast<int>(k));
            mark(q.x, q.y, kPin);
            // It points to where it sticks out of the part.
            const double left = b.x0 - q.x, right = q.x - b.x1, up = b.y0 - q.y, down = q.y - b.y1, most = std::max({left, right, up, down});
            if (most > 0.0 && !points_.count(q)) points_[q] = most == left ? Spot{-1, 0} : most == right ? Spot{1, 0} : most == up ? Spot{0, -1} : Spot{0, 1};
        }
    }
    for (const Wire& w : s.wires) {
        if (without.count(w.id)) continue;
        for (size_t i = 0; i + 1 < w.pts.size(); ++i) {
            Spot       a = w.pts[i];
            const Spot b = w.pts[i + 1];
            mark(a.x, a.y, kEnd), mark(b.x, b.y, kEnd);
            const int dx = sign(b.x - a.x), dy = sign(b.y - a.y);
            for (a.x += dx, a.y += dy; a != b && (dx || dy); a.x += dx, a.y += dy) mark(a.x, a.y, dx ? kAcross : kUp);
        }
    }
}
void Router::mark(int x, int y, unsigned char what) {
    if (x < x0_ || y < y0_ || x >= x0_ + w_ || y >= y0_ + h_) return;
    unsigned char& m = map_[static_cast<size_t>(y - y0_) * static_cast<size_t>(w_) + static_cast<size_t>(x - x0_)];
    m = static_cast<unsigned char>(m | what);
}
namespace {
constexpr double kBend = 3.0, kTouch = 4000.0;  // what a corner costs; and what it costs to touch something that must not be touched
constexpr double kAside = 0.6;                // to leave a pin otherwise than it points: less than one step more
}
double Router::aside(Spot pin, int dx, int dy) const {
    const auto p = points_.find(pin);
    return p == points_.end() || p->second == Spot{dx, dy} ? 0.0 : kAside;
}
double Router::enter(int x, int y, bool across) const {
    const unsigned char m = at(x, y);
    double              c = 1.0;
    if (m & kBody) c += 25.0;
    if (m & (kPin | kEnd)) c += kTouch;
    if (m & (across ? kAcross : kUp)) c += kTouch;
    if (m & (across ? kUp : kAcross)) c += 2.0;
    return c;
}
double Router::cost(const std::vector<Spot>& way) const {
    double c = 0.0;
    for (size_t i = 0; i + 1 < way.size(); ++i) {
        const int dx = sign(way[i + 1].x - way[i].x), dy = sign(way[i + 1].y - way[i].y);
        if (i == 0) c += aside(way.front(), dx, dy);
        if (i + 2 == way.size()) c += aside(way.back(), -dx, -dy);
        if (i > 0) {
            c += kBend + (at(way[i].x, way[i].y) & (kAcross | kUp) ? kTouch : 0.0);
            const int bx = sign(way[i].x - way[i - 1].x), by = sign(way[i].y - way[i - 1].y);
            if (bx == -dx && by == -dy) c += kTouch;  // it goes back over itself
        }
        for (Spot s{way[i].x + dx, way[i].y + dy};; s.x += dx, s.y += dy) {
            if (s == way.back() && i + 2 == way.size()) {
                c += 1.0;
                break;
            }
            c += enter(s.x, s.y, dx != 0);
            if (s == way[i + 1]) break;
        }
    }
    return c;
}
bool Router::clean(const std::vector<Spot>& way) const { return cost(way) < kTouch; }
std::vector<Spot> Router::path(Spot a, Spot b) const {
    if (a == b) return {a, b};
    const int reach = 14, x0 = std::min(a.x, b.x) - reach, y0 = std::min(a.y, b.y) - reach, w = std::abs(a.x - b.x) + 2 * reach + 1, h = std::abs(a.y - b.y) + 2 * reach + 1;
    if (static_cast<long long>(w) * h > 400000) return squared({a, b});  // (from one end of the world to the other)
    static const int kX[] = {1, 0, -1, 0}, kY[] = {0, 1, 0, -1};
    const size_t     states = static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
    std::vector<float> best(states, 1e30f);
    std::vector<int>   from(states, -1);
    using Item = std::pair<float, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> open;
    auto index = [&](int x, int y, int d) { return ((y - y0) * w + (x - x0)) * 4 + d; };
    auto left  = [&](int x, int y, int d) {  // at least so much is still to come
        const int dx = b.x - x, dy = b.y - y;
        double    c  = std::abs(dx) + std::abs(dy);
        if ((dx && kX[d] == 0) || (dy && kY[d] == 0)) c += kBend;
        return c;
    };
    for (int d = 0; d < 4; ++d) {
        const float c = static_cast<float>(aside(a, kX[d], kY[d]));
        best[static_cast<size_t>(index(a.x, a.y, d))] = c, open.push({c + static_cast<float>(left(a.x, a.y, d)), index(a.x, a.y, d)});
    }
    int end = -1;
    while (!open.empty()) {
        const Item top = open.top();
        open.pop();
        const int s = top.second, d = s & 3, x = x0 + (s >> 2) % w, y = y0 + (s >> 2) / w;
        if (x == b.x && y == b.y) {
            end = s;
            break;
        }
        const float here = best[static_cast<size_t>(s)];
        if (top.first > here + static_cast<float>(left(x, y, d)) + 1e-3f) continue;
        for (int n = 0; n < 4; ++n) {
            if (n == ((d + 2) & 3)) continue;
            const int nx = x + kX[n], ny = y + kY[n];
            if (nx < x0 || ny < y0 || nx >= x0 + w || ny >= y0 + h) continue;
            double c = here;
            if (n != d) {
                if (from[static_cast<size_t>(s)] < 0) continue;  // (at the start every direction is there already)
                c += kBend + (at(x, y) & (kAcross | kUp) ? kTouch : 0.0);
            }
            c += nx == b.x && ny == b.y ? 1.0 + aside(b, -kX[n], -kY[n]) : enter(nx, ny, kX[n] != 0);
            const int next = index(nx, ny, n);
            if (static_cast<float>(c) >= best[static_cast<size_t>(next)]) continue;
            best[static_cast<size_t>(next)] = static_cast<float>(c), from[static_cast<size_t>(next)] = s;
            open.push({static_cast<float>(c + left(nx, ny, n)), next});
        }
    }
    if (end < 0) return squared({a, b});
    std::vector<Spot> way;
    for (int s = end; s >= 0; s = from[static_cast<size_t>(s)]) way.push_back({x0 + (s >> 2) % w, y0 + (s >> 2) / w});
    std::reverse(way.begin(), way.end());
    return simple(way);
}

// ---- Words beside a part -------------------------------------------------------------------------------------------------------------
std::string valueOf(const Part& p) {
    auto show = [&](const char* key, int digits = 3) {
        const int i = p.kind().field(key);
        return i < 0 ? std::string() : showValue(p.v[static_cast<size_t>(i)], p.kind().fields[static_cast<size_t>(i)].unit, digits, true);
    };
    // "9 V block, alkaline" is the model; what stands before a comma says enough.
    const std::string model = p.model.substr(0, p.model.find(','));
    switch (p.is) {
        case Is::Resistor: case Is::Thermistor: return show("ohms", 4);
        case Is::Pot: return show("ohms", 4) + ", " + show("turn");
        case Is::Capacitor: case Is::Electrolytic: return show("farads");
        case Is::Inductor: return show("henries");
        case Is::Photoresistor: return show("lux");
        case Is::Transformer: return show("ratio", 4);
        case Is::Fuse: return show("amps");
        case Is::Crystal: return show("hertz", 6);
        case Is::Battery: return show("volts");
        case Is::Supply: return show("volts", 4);
        case Is::Sine: return show("volts") + ", " + show("hertz");
        case Is::Generator: {  // "0\xE2\x80\xA6" "5 V, 1 kHz"
            const double low = p.get("low"), high = p.get("high");
            return (low == 0.0 ? "0\xE2\x80\xA6" + show("high") : low == -high ? "\xC2\xB1" + show("high") : show("low") + " \xE2\x80\xA6 " + show("high")) + ", " + show("hertz");
        }
        case Is::CurrentSource: return show("amps");
        case Is::Solar: return show("volts") + ", " + show("light");
        case Is::VoltageGain: return "\xC3\x97 " + show("gain");
        case Is::CurrentGain: return show("siemens");
        case Is::Zener: return show("volts");
        case Is::Diode: case Is::Npn: case Is::Pnp: case Is::Nmos: case Is::Pmos: case Is::OpAmp: case Is::Timer: case Is::Regulator: case Is::Bridge: case Is::Servo: case Is::Pendulum:
            return p.model.empty() ? std::string("own values") : model;
        case Is::Lamp: return show("volts") + ", " + show("watts");
        case Is::Motor: return show("volts");
        case Is::Stepper: return model;
        case Is::A4988: return show("amps");
        case Is::Relay: return show("volts");
        case Is::Speaker: return show("ohms");
        case Is::Ultrasonic: return show("metres");
        case Is::Coil: return showValue(p.get("turns"), "", 4, true) + " turns";
        case Is::CoilPair: return show("distance");
        case Is::Plates: return show("area");
        case Is::Wire: return show("metres");
        case Is::Line: return show("metres") + ", " + show("ohms");
        default: return "";
    }
}

// ---- Files ----------------------------------------------------------------------------------------------------------------------------
namespace {

// Lines of words, each behind a mark.
void lines(std::ostringstream& out, const char* mark, const std::string& text) {
    size_t from = 0;
    for (;;) {
        const size_t end = text.find('\n', from);
        std::string  s   = text.substr(from, end == std::string::npos ? std::string::npos : end - from);
        while (!s.empty() && s.back() == '\r') s.pop_back();
        out << mark << s << '\n';
        if (end == std::string::npos) break;
        from = end + 1;
    }
}

// Any bytes as letters and digits: four of them for three bytes.
const char* const kLetters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
void              writeFile(std::ostringstream& out, const std::string& name, const std::string& bytes) {
    out << "  file " << bytes.size() << ' ' << name << '\n';
    std::string row;
    for (size_t at = 0; at < bytes.size(); at += 57) {
        row = "  : ";
        for (size_t k = at; k < std::min(at + 57, bytes.size()); k += 3) {
            const auto     one = [&](size_t i) { return i < bytes.size() ? static_cast<unsigned>(static_cast<unsigned char>(bytes[i])) : 0u; };
            const unsigned v   = one(k) << 16 | one(k + 1) << 8 | one(k + 2);
            for (int i = 0; i < 4; ++i) row += kLetters[v >> (18 - 6 * i) & 63];
        }
        out << row << '\n';
    }
}
void readBytes(const std::string& row, size_t from, std::string& bytes) {
    unsigned v = 0;
    int      n = 0;
    for (size_t i = from; i < row.size(); ++i) {
        const char* k = row[i] ? std::strchr(kLetters, row[i]) : nullptr;
        if (!k) continue;
        v = v << 6 | static_cast<unsigned>(k - kLetters);
        if (++n % 4 == 0) bytes += static_cast<char>(v >> 16 & 255), bytes += static_cast<char>(v >> 8 & 255), bytes += static_cast<char>(v & 255), v = 0;
    }
}

void writePart(std::ostringstream& out, const Part& p) {
    const Kind& k = p.kind();
    out << "part " << k.key << ' ' << p.name << ' ' << p.at.x << ',' << p.at.y;
    if (p.turn) out << " turn=" << p.turn;
    if (p.flip) out << " flip=1";
    if (p.trace != makePart(p.is).trace) out << " trace=" << p.trace;
    out << '\n';
    if (!k.fields.empty()) {
        out << "  values";
        for (size_t i = 0; i < k.fields.size(); ++i) out << ' ' << k.fields[i].key << '=' << number(p.v[i]);
        out << '\n';
    }
    if (!p.model.empty()) out << "  model " << p.model << '\n';
    if (!p.text.empty()) lines(out, "  | ", p.text);
    for (const auto& [name, bytes] : p.files.all()) writeFile(out, name, *bytes);
}
void writeWire(std::ostringstream& out, const Wire& w) {
    out << "wire";
    for (const Spot& s : w.pts) out << ' ' << s.x << ',' << s.y;
    out << '\n';
}

}  // namespace

bool readSpot(const std::string& s, Spot& at) {
    const char* p   = s.c_str();
    char*       end = nullptr;
    const long  x   = std::strtol(p, &end, 10);
    if (end == p || *end != ',') return false;
    p = end + 1;
    const long y = std::strtol(p, &end, 10);
    if (end == p || *end != 0 || x < -kFar || x > kFar || y < -kFar || y > kFar) return false;
    at = {static_cast<int>(x), static_cast<int>(y)};
    return true;
}

std::string Sheet::save() const {
    std::ostringstream out;
    out << "circuit lab 1\n";
    if (!title.empty()) out << "title " << title.substr(0, title.find('\n')) << '\n';
    if (!about.empty()) lines(out, "about ", about);
    for (const auto& [k, v] : options_) out << "option " << k << ' ' << v << '\n';
    for (const Part& p : parts) writePart(out, p);
    for (const Wire& w : wires) writeWire(out, w);
    return out.str();
}
std::string Sheet::save(const std::set<int>& ids) const {
    std::ostringstream out;
    out << "circuit lab 1\n";
    for (const Part& p : parts)
        if (ids.count(p.id)) writePart(out, p);
    for (const Wire& w : wires)
        if (ids.count(w.id)) writeWire(out, w);
    return out.str();
}

bool Sheet::load(const std::string& text, std::string& error) {
    Sheet              s;
    std::istringstream in(text);
    std::string        line;
    int                n    = 0;
    int                last = -1;  // the part that the indented lines belong to
    std::vector<bool>  given;      // which of its values the file names; its type gives the others
    bool               words = false;
    std::string        file, bytes;  // one that is being read, and how large it is to be
    size_t             size = 0;
    auto               fail = [&](const std::string& what) {
        error = "line " + std::to_string(n) + ": " + what;
        return false;
    };
    if (text.size() > 2 * kMostBytes) return error = "this file is too large for a circuit", false;
    while (std::getline(in, line)) {
        ++n;
        while (!line.empty() && line.back() == '\r') line.pop_back();
        if (n == 1) {
            if (line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
            if (line.compare(0, 11, "circuit lab") != 0) return error = "this is not a circuit of the circuit lab", false;
            continue;
        }
        const size_t text0 = line.find("| ");
        if (last >= 0 && line.size() >= 3 && line.compare(0, 3, "  |") == 0) {
            Part& p = s.parts[static_cast<size_t>(last)];
            if (!words) p.text.clear();
            else p.text += '\n';
            words = true;
            p.text += text0 == 2 ? line.substr(4) : std::string();
            continue;
        }
        if (last >= 0 && !file.empty() && line.compare(0, 4, "  : ") == 0) {
            readBytes(line, 4, bytes);
            if (bytes.size() >= size) bytes.resize(size), s.parts[static_cast<size_t>(last)].files.put(file, std::exchange(bytes, std::string())), file.clear();
            continue;
        }
        std::istringstream row(line);
        std::string        word;
        if (!(row >> word) || word[0] == '#') continue;
        auto rest = [&] {
            std::string r;
            std::getline(row, r);
            const size_t a = r.find_first_not_of(' ');
            return a == std::string::npos ? std::string() : r.substr(a);
        };
        if (word == "title") {
            s.title = rest();
        } else if (word == "about") {
            s.about += (s.about.empty() ? "" : "\n") + rest();
        } else if (word == "option") {
            std::string key, value;
            if (row >> key >> value && std::isfinite(std::atof(value.c_str()))) s.setOption(key, value);
        } else if (word == "part") {
            std::string key, name, place, more;
            if (!(row >> key >> name >> place)) return fail("a part needs a kind, a name and a place");
            const Kind* k = kindNamed(key);
            Spot        at;
            if (!k) return fail("there is no part '" + key + "'");
            if (!readSpot(place, at)) return fail("'" + place + "' is not a place");
            if (s.full()) return fail("too many parts: " + std::to_string(kMostParts) + " are the most");
            Part p = makePart(k->is, at);
            p.name = name;
            p.model.clear();
            while (row >> more) {
                if (more.compare(0, 5, "turn=") == 0) p.turn = std::atoi(more.c_str() + 5) & 3;
                if (more == "flip=1") p.flip = true;
                if (more.compare(0, 6, "trace=") == 0) p.trace = std::atoi(more.c_str() + 6) & 7;
            }
            last  = s.add(std::move(p));
            words = false;
            given.assign(k->fields.size(), false);
        } else if (word == "values" && last >= 0) {
            Part& p = s.parts[static_cast<size_t>(last)];
            while (row >> word) {
                const size_t is = word.find('=');
                const int    f  = is == std::string::npos ? -1 : p.kind().field(word.substr(0, is).c_str());
                if (f < 0) continue;  // (from a later version)
                const Field& d = p.kind().fields[static_cast<size_t>(f)];
                const double v = std::atof(word.c_str() + is + 1);
                if (std::isfinite(v)) p.v[static_cast<size_t>(f)] = d.scale == sLogZero && v <= 0.0 ? 0.0 : std::clamp(v, d.lo, d.hi), given[static_cast<size_t>(f)] = true;
            }
        } else if (word == "file" && last >= 0) {
            bytes.clear();
            if (row >> size) file = rest();
            if (size == 0 && !file.empty()) s.parts[static_cast<size_t>(last)].files.put(file, std::string()), file.clear();
        } else if (word == "model" && last >= 0) {
            const std::string m = rest();
            Part&             p = s.parts[static_cast<size_t>(last)];
            for (const Model& x : p.kind().models) {
                if (m != x.name) continue;
                p.model = m;
                for (const auto& [key, value] : x.values)
                    if (const int f = p.kind().field(key); f >= 0 && !given[static_cast<size_t>(f)]) p.v[static_cast<size_t>(f)] = value;
            }
        } else if (word == "wire") {
            Wire w;
            while (row >> word) {
                Spot at;
                if (!readSpot(word, at)) return fail("'" + word + "' is not a place");
                w.pts.push_back(at);
            }
            if (s.wires.size() > 3 * kMostWires) return fail("too many wires");
            s.join(w.pts);
            last = -1;
        }
        // Lines that a later version may add are passed over.
    }
    if (n == 0) return error = "this file is empty", false;
    s.tidy();
    *this = std::move(s);
    return true;
}

// Whether it lies on the sheet when it is moved like this.
static bool within(const Rect& b, int dx, int dy) { return std::min(b.x0 + dx, b.y0 + dy) >= -kFar && std::max(b.x1 + dx, b.y1 + dy) <= kFar; }

Spot Sheet::room(const Sheet& piece, Spot wish) const {
    auto taken = [](const Sheet& s) {  // the parts with their pins, and the stretches of the wires
        std::vector<Rect> all;
        for (const Part& p : s.parts) {
            const Rect   r    = s.bounds({p.id});
            const double more = isBoard(p.is) ? 1.2 : 0.0;  // (its name and its cable stand outside)
            all.push_back({r.x0 - more, r.y0 - more, r.x1 + more, r.y1 + more});
        }
        for (const Wire& w : s.wires)
            for (size_t i = 0; i + 1 < w.pts.size(); ++i) {
                Rect r{static_cast<double>(w.pts[i].x), static_cast<double>(w.pts[i].y), static_cast<double>(w.pts[i].x), static_cast<double>(w.pts[i].y)};
                r.take(w.pts[i + 1].x, w.pts[i + 1].y);
                all.push_back(r);
            }
        return all;
    };
    const std::vector<Rect> here = taken(*this), there = taken(piece);
    long long               looks = 0;  // (among thousands of parts the search has to come to an end)
    auto free = [&](int dx, int dy) {
        for (const Rect& a : there)
            for (const Rect& c : here)
                if (++looks, c.meets({a.x0 + dx - 0.4, a.y0 + dy - 0.4, a.x1 + dx + 0.4, a.y1 + dy + 0.4})) return false;
        return true;
    };
    Spot   best  = wish;
    double least = 1e9;
    for (int ring = 0; ring <= 30 && ring < least && looks < 40000000; ++ring)  // squares around the wish, the nearest first
        for (int y = -ring; y <= ring; ++y)
            for (int x = -ring; x <= ring; x += std::abs(y) == ring || ring == 0 ? 1 : 2 * ring) {
                const Spot   to{wish.x + x, wish.y + y};
                const double off = std::hypot(x, y) - (to.x == 0 || to.y == 0 ? 3.5 : 0.0);  // (level with where it was, if that is as good)
                if (off < least && free(to.x, to.y)) least = off, best = to;
            }
    if (least < 1e9) return best;
    // There is none near: beside everything, on the side that is nearest. (A copy of all of it then stands level with the original.)
    const Rect a = bounds(), b = piece.bounds();
    auto       level = [](int w) { return std::abs(w) <= 3 ? 0 : w; };
    const int  x = level(wish.x), y = level(wish.y);
    for (const Spot& s : {Spot{static_cast<int>(std::ceil(a.x1 - b.x0)) + 3, y}, Spot{x, static_cast<int>(std::ceil(a.y1 - b.y0)) + 3},
                          Spot{static_cast<int>(std::floor(a.x0 - b.x1)) - 3, y}, Spot{x, static_cast<int>(std::floor(a.y0 - b.y1)) - 3}}) {
        const double off = std::hypot(s.x - wish.x, s.y - wish.y);
        if (off < least && within(b, s.x, s.y)) least = off, best = s;
    }
    return best;
}

bool Sheet::paste(const std::string& text, int dx, int dy, std::set<int>& ids, std::string& error) {
    Sheet s;
    error.clear();
    if (!s.load(text, error)) return false;
    // (All this before anything is changed: half of a circuit would be worse than none.)
    if (parts.size() + s.parts.size() > kMostParts) error = "A sheet takes " + std::to_string(kMostParts) + " parts at most: with these it would have " + std::to_string(parts.size() + s.parts.size());
    else if (wires.size() + s.wires.size() > kMostWires) error = "A sheet takes " + std::to_string(kMostWires) + " wires at most";
    else if (save().size() + text.size() > kMostBytes) error = "The programs and notes on this sheet would get too long";
    else if (!within(s.bounds(), dx, dy)) error = "There is no room for this on the sheet";
    if (!error.empty()) return false;
    ids.clear();
    for (Part p : s.parts) {
        p.at.x += dx, p.at.y += dy;
        ownNetwork(p);
        ids.insert(parts[static_cast<size_t>(add(std::move(p)))].id);
    }
    for (const Wire& w : s.wires) {
        std::vector<Spot> pts = w.pts;
        for (Spot& at : pts) at.x += dx, at.y += dy;
        join(pts);
        ids.insert(wires.back().id);
    }
    tidy();
    return true;
}

}  // namespace ckt
