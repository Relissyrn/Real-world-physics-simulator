// app/lab_wifi.cpp - the circuit lab's wireless network: the router on the sheet, who is in its network, what they say to each
// other, and the dots that fly between them when they do.
#include "lab_pen.hpp"

namespace dpapp {

namespace {

using Link = ckt::Air::Link;

uint32_t airTint() { return theme::light ? 0x8250DF : 0xC79BFF; }  // of all that goes through the air

int            barsOf(double dbm) { return dbm > -55.0 ? 4 : dbm > -67.0 ? 3 : dbm > -78.0 ? 2 : dbm >= ckt::kHearing ? 1 : 0; }
const wchar_t* strengthOf(double dbm) { return dbm > -55.0 ? L"very good" : dbm > -67.0 ? L"good" : dbm > -78.0 ? L"fair" : dbm >= ckt::kHearing ? L"weak" : L"out of reach"; }
std::wstring   quoted(const std::string& s) { return L"\u201C" + fromUtf8(s) + L"\u201D"; }

// The first two lines of a router's words: the network's name and its password.
void cellOf(const ckt::Part& p, std::string& name, std::string& word) {
    const size_t at = p.text.find('\n');
    name = p.text.substr(0, at), word = at == std::string::npos ? "" : p.text.substr(at + 1);
}

// What bytes say to somebody who reads them: as text, and what is none as dots.
std::wstring legible(const std::string& bytes, size_t most) {
    const std::wstring all = fromUtf8(bytes.substr(0, most));
    std::wstring       t;
    for (wchar_t c : all)
        if (c == L'\n' || c == L'\t') t += c == L'\n' ? L'\n' : L' ';
        else if (c != L'\r') t += c < 32 || c == 0xFFFD || c == 127 ? L'\u00B7' : c;
    return t + (bytes.size() > most ? L" \u2026" : L"");
}

// How it is with a station's network.
std::wstring standingOf(const ckt::Air::Station& s) {
    const std::wstring name = quoted(s.wish.name);
    switch (s.is.link) {
        case Link::Seeks: return L"looks for " + name;
        case Link::NoSuchName: return L"there is no network " + name;
        case Link::WrongWord: return L"wrong password for " + name;
        case Link::On: return name;
        case Link::Lost: return L"has lost " + name;
        default: return s.tunes ? L"in no network" : L"the radio is off";
    }
}

}  // namespace

// The sign that everybody knows: a dot and three arcs over it. bars: 0 (none of them) to 4. turn: quarters, to the right.
void Lab::drawAirSign(const Point& at, float r, int bars, const Colour& on, const Colour& off, float width, int turn) {
    a_.disc(at, 0.14f * r, bars > 0 ? on : off);
    for (int i = 1; i <= 3; ++i) {
        const float q = r * (0.13f + 0.29f * static_cast<float>(i));
        scratch_.clear();
        for (int k = 0; k <= 8; ++k) {
            const float t = (-135.0f + 90.0f * static_cast<float>(k) / 8.0f + 90.0f * static_cast<float>(turn & 3)) * static_cast<float>(kPi) / 180.0f;
            scratch_.push_back({at.x + q * std::cos(t), at.y + q * std::sin(t)});
        }
        a_.polyline(scratch_, i < bars ? on : off, width, a_.roundStroke_);
    }
}

// Does this one send or get something at the moment? (Long enough for the eye.)
bool Lab::speaks(int id) {
    const auto it = spoken_.find(id);
    return it != spoken_.end() && now_ < it->second;
}

// ---- The router ------------------------------------------------------------------------------------------------------------------------
void Lab::drawRouter(const Pen& pen, const ckt::Part& p, int live, float alpha, bool tiny) {
    const ckt::Air&                air   = live_.air();
    const ckt::Air::Station* const s     = live >= 0 ? air.find(p.id) : nullptr;
    const bool                     power = live >= 0 ? s && s->on : p.get("on") > 0.5, on = power && (!s || live_.time() >= s->open);
    const auto                     paint = [&](uint32_t rgb, float strength = 1.0f) { return hex(rgb, strength * alpha); };
    const Colour                   white = paint(0xFFFFFF, 0.92f), dim = paint(0xFFFFFF, 0.55f), rim = paint(theme::light ? 0x2A3138 : 0x5C6773);
    const bool                     busy  = on && speaks(p.id);
    for (float side : {-1.0f, 1.0f}) {
        pen.line(side * 5.2f, -1.0f, side * 5.55f, -4.5f, rim, 9.6f), pen.line(side * 5.2f, -1.0f, side * 5.55f, -4.5f, paint(0x2B333B), 7.4f);
        pen.box(side * 5.2f - 0.55f, -1.75f, side * 5.2f + 0.55f, -0.9f, 2.0f, paint(0x1B2026), rim, 1.0f);
    }
    drawAirSign(pen.at(0.0f, -1.95f), 2.9f * kStep, on ? 4 : 0, busy ? paint(airTint()) : hex(theme::kText, 0.72f * alpha), hex(theme::kFaint, 0.4f * alpha), 2.4f, p.turn);
    pen.box(-6.5f, -1.2f, 6.5f, 4.5f, 8.0f, paint(0x23292F), rim, 1.2f);
    if (on) pen.light(-5.5f, 3.45f, 0.42f, 0x5BE37D, 0.45);
    if (busy) pen.light(-4.55f, 3.45f, 0.42f, 0xC79BFF, 0.9);
    pen.disc(-5.5f, 3.45f, 0.19f, on ? paint(0x5BE37D) : power ? paint(0xFFC14D) : paint(0x0A0C0F, 0.8f));
    pen.disc(-4.55f, 3.45f, 0.19f, busy ? paint(0xE4D0FF) : paint(0x0A0C0F, 0.8f));
    if (tiny) return;
    std::string name, word;
    cellOf(p, name, word);
    const size_t many = s ? air.guests(p.id).size() : 0;
    pen.label(cut(fromUtf8(name), 11.6f * kStep, kFontKey), 0.0f, 0.5f, 0, kFontKey, on ? white : dim);
    pen.label(wfmt(L"192.168.%d.1", static_cast<int>(p.get("lan"))), 0.0f, 1.85f, 0, kFontPin, dim);
    pen.label(!power ? L"off" : !on ? L"starts" : live < 0 ? L"" : many == 0 ? L"nobody is in it" : many == 1 ? L"1 device" : wfmt(L"%d devices", static_cast<int>(many)), 5.95f, 3.45f, -1, kFontPin,
              power ? dim : paint(0xFFC14D));
    if (p.get("broker") > 0.5) pen.label(L"MQTT", -3.95f, 3.45f, 1, kFontPin, paint(0xFFFFFF, on ? 0.55f : 0.25f));
}

// Its network's name and password, to be written there.
void Lab::drawCell(const ckt::Part& p, float& y) {
    std::string name, word;
    cellOf(p, name, word);
    const float x0  = sideX_ + 0.33f * sideW_;
    const int   id  = p.id;
    const auto  row = [&](int which, const wchar_t* label, const std::string& now, const wchar_t* tip) {
        const Box r{x0, y, sideX_ + sideW_, y + 26.0f};
        write(label, boxOf(sideX_, y, x0 - sideX_, 26.0f), kFontBody, hex(theme::kMuted));
        line(r, {wText, id, which}, fromUtf8(now), kFontBody, hex(theme::kText), [this, id, which](const std::wstring& t) {
            const int i = sheet_.part(id);
            if (i < 0) return true;
            std::string both[2];
            cellOf(sheet_.parts[static_cast<size_t>(i)], both[0], both[1]);
            const std::string said = toUtf8(t);
            if (said == both[which]) return true;
            if (which == 0 ? said.empty() || said.size() > 32 : !said.empty() && (said.size() < 8 || said.size() > 63)) {
                a_.showNotice(which == 0 ? L"A network's name has 1 to 32 letters" : L"A password has 8 to 63 letters; without any the network is open to everybody", true);
                return false;
            }
            both[which] = said;
            before(which == 0 ? L"the network's name" : L"its password", "cell" + std::to_string(id));
            sheet_.parts[static_cast<size_t>(i)].text = both[0] + "\n" + both[1];
            return values(), true;
        }, tip);
        edge(r, 4.0f, hex(theme::kLine));
        y += 32.0f;
    };
    row(0, L"Network", name, L"Under this name the boards find it. Programs have to write it exactly so, capitals and all.");
    row(1, L"Password", word, L"At least 8 letters, or none: then everybody may join. A Raspberry Pi knows it; in the program of an ESP32 or a Pico W it has to stand.");
    y += 4.0f;
}

// ---- Who is there -----------------------------------------------------------------------------------------------------------------------
std::wstring Lab::airName(int id) const {
    if (id <= 0 && !live_.air().find(id)) return L"all";
    if (const int i = sheet_.part(id); i >= 0) return fromUtf8(sheet_.parts[static_cast<size_t>(i)].name);
    const ckt::Air::Station* const s = live_.air().find(id);
    return s ? fromUtf8(s->part) : L"?";
}

std::wstring Lab::airText(const ckt::Part& p) const {
    const ckt::Air&                air = live_.air();
    const ckt::Air::Station* const s   = air.find(p.id);
    if (!s || (p.is != ckt::Is::Router && !s->on)) return L"";
    if (p.is == ckt::Is::Router) {
        std::string name, word;
        cellOf(p, name, word);
        std::wstring t = quoted(name) + (s->on ? L"" : L", switched off");
        for (int id : air.guests(p.id)) t += (id == air.guests(p.id).front() ? L"   " : L", ") + airName(id);
        return t;
    }
    if (s->is.link != Link::On) return s->wish.on ? standingOf(*s) : !s->cell.empty() ? L"makes the network " + quoted(s->cell) : L"";
    return quoted(s->wish.name) + L"   " + fromUtf8(ckt::addressText(s->is.ip)) + wfmt(L"   %.0f dBm", air.dbm(p.id, s->is.cell));
}

// All that are in the network of 'cell', but for one; the one that makes it first.
void Lab::drawGuests(int cell, int but, float& y) {
    const ckt::Air&  air = live_.air();
    std::vector<int> all;
    if (cell != but) all.push_back(cell);
    for (int id : air.guests(cell))
        if (id != but) all.push_back(id);
    const auto seat = [&](int id) { return id == cell ? air.ownAddress(id) : air.addressIn(id); };
    std::stable_sort(all.begin(), all.end(), [&](int a, int b) { return seat(a) < seat(b); });
    for (int id : all) {
        const ckt::Air::Station& s    = *air.find(id);
        const int                i    = sheet_.part(id);
        const Id                 me{wAir, id, 0};
        const Box                r    = boxOf(sideX_ - 6.0f, y, sideW_ + 12.0f, 21.0f);
        const double             dbm  = air.dbm(id, id == cell && but ? but : cell);
        std::wstring             kind = i >= 0 ? fromUtf8(sheet_.parts[static_cast<size_t>(i)].kind().name) : L"of this computer";
        if (!s.local.empty()) kind = fromUtf8(s.local + ".local");
        Hot& h  = hot(r, me, i < 0 ? std::function<void()>() : [this, id] { picked_ = {id}, showPart(id); });
        h.title = airName(id), h.tip = fromUtf8(ckt::macText(air.macOf(id))) + (id == cell ? L"\nIt makes this network." : wfmt(L"\nIts signal: %.0f dBm, ", dbm) + strengthOf(dbm) + L".");
        const std::vector<int> doors = air.listening(id);
        if (!doors.empty()) {
            h.tip += L"\nIt answers at port ";
            for (size_t k = 0; k < doors.size() && k < 8; ++k) h.tip += (k ? L", " : L"") + std::to_wstring(doors[k]);
        }
        if (i < 0) h.cursor = IDC_ARROW, h.tip = L"Your browser has asked for a page of a board. For it the boards are at addresses of this computer, like 127.168.1.141 for 192.168.1.141. Nobody else can call them there.";
        if (over(me)) round(r, 4.0f, hex(theme::kInk, 0.05f));
        write(fromUtf8(ckt::addressText(seat(id))), boxOf(sideX_, y, 110.0f, 21.0f), kFontKey, hex(theme::kText));
        write(cut(airName(id) + L"  " + kind, sideW_ - 104.0f - 26.0f, kFontBody), boxOf(sideX_ + 104.0f, y, sideW_, 21.0f), kFontBody, hex(theme::kText));
        if (id != cell || but) drawAirSign({sideX_ + sideW_ - 9.0f, y + 15.5f}, 11.0f, barsOf(dbm), hex(theme::kGood), hex(theme::kFaint, 0.35f), 1.5f);
        y += 21.0f;
    }
}

// ---- What was said -----------------------------------------------------------------------------------------------------------------------
// The latest first; only: of this one and with it; cell: not what was said in another network than this one's. (While it goes on the list holds still for a moment each time, so that it can be read.)
void Lab::drawSayings(int only, int cell, float& y) {
    const std::deque<ckt::Saying>& all = live_.air().said();
    if (tick_ || heardFor_ != (only ? only : cell) || paused_) {
        heardFor_ = only ? only : cell;
        heard_.clear();
        for (size_t i = all.size(); i-- > 0 && heard_.size() < 60;)
            if (only ? all[i].from == only || all[i].to == only : !all[i].cell || all[i].cell == cell) heard_.push_back(all[i]);
    }
    section(L"LAST SAID", y);
    if (heard_.empty()) {
        y = paragraph(L"Nothing yet. What goes through the air will stand here: who joins, who calls whom, web pages, MQTT messages.", sideX_, y, sideW_, kFontSmall, hex(theme::kFaint));
        return;
    }
    const float whoAt = sideX_ + 52.0f, textAt = sideX_ + (only ? 126.0f : 146.0f);
    int         k     = 0;
    for (const ckt::Saying& s : heard_) {
        const bool         out  = only && s.from == only;
        const std::wstring who  = only ? airName(out ? s.to : s.from) : airName(s.from) + L"\u2192" + airName(s.to), text = fromUtf8(ckt::sayingText(s));
        const Box          r    = boxOf(sideX_ - 6.0f, y, sideW_ + 12.0f, 17.0f);
        const uint32_t     tone = s.kind == 'R' ? theme::kBad : s.kind == 'J' || s.kind == 'L' || s.kind == 'C' || s.kind == 'N' ? theme::kMuted : theme::kText;
        const Id           me{wAir, k++, 1};
        Hot&               h = hot(r, me, nullptr);
        h.cursor             = IDC_ARROW;
        h.title              = airName(s.from) + L" \u2192 " + airName(s.to) + (s.port ? wfmt(L", port %d", s.port) : L"") + (s.size ? wfmt(L", %d bytes", static_cast<int>(s.size)) : L"");
        h.tip                = s.kind == 'T' || s.kind == 'U' || s.kind == 'E' ? legible(s.bytes, 500) : text;
        if (over(me)) round(r, 3.0f, hex(theme::kInk, 0.05f));
        write(wfmt(s.at < 99.9995 ? L"%.3f" : L"%.2f", s.at), {sideX_ - 8.0f, y, sideX_ + 42.0f, y + 17.0f}, kFontSmallRight, hex(theme::kFaint));
        write(cut(who, textAt - whoAt - (only ? 18.0f : 4.0f), kFontSmall), boxOf(whoAt, y, 100.0f, 17.0f), kFontSmall, hex(theme::kMuted));
        if (only) write(out ? L"\u2192" : L"\u2190", boxOf(textAt - 16.0f, y, 14.0f, 17.0f), kFontSmall, hex(out ? theme::kAccent : theme::kGood));
        write(cut(text, sideX_ + sideW_ - textAt, kFontSmall), boxOf(textAt, y, sideW_, 17.0f), kFontSmall, hex(tone));
        y += 17.0f;
    }
}

// ---- The panel of a router, and the tab of a board that has a radio -----------------------------------------------------------------------
void Lab::drawNet(const ckt::Part& p, float& y) {
    const ckt::Air&                air = live_.air();
    const ckt::Air::Station* const s   = air.find(p.id);
    if (!s) return;
    section(L"WHO IS IN ITS NETWORK", y);
    const float top = y;
    drawGuests(p.id, 0, y);
    for (const auto& [id, q] : air.stations()) {  // those that would like to be
        if (id == p.id || !q->on || !q->wish.on || q->is.link == Link::On) continue;
        const bool here = q->wish.name == s->cell;
        if (!here && q->is.link != Link::NoSuchName) continue;
        const Id  me{wAir, id, 0};
        const Box r = boxOf(sideX_ - 6.0f, y, sideW_ + 12.0f, 21.0f);
        hot(r, me, [this, part = id] { picked_ = {part}, showPart(part); });
        if (over(me)) round(r, 4.0f, hex(theme::kInk, 0.05f));
        write(airName(id), boxOf(sideX_, y, 100.0f, 21.0f), kFontKey, hex(theme::kMuted));
        write(cut(standingOf(*q), sideW_ - 104.0f, kFontSmall), boxOf(sideX_ + 104.0f, y, sideW_, 21.0f), kFontSmall, hex(q->is.link == Link::Seeks ? theme::kMuted : theme::kWarn));
        y += 21.0f;
    }
    if (y == top)
        y = paragraph(s->on ? L"Nobody yet. A Raspberry Pi joins it by itself. An ESP32 or a Pico W does when its program says so, with the name and the password from above."
                            : L"It is switched off.",
                      sideX_, y, sideW_, kFontSmall, hex(theme::kFaint));
    y += 10.0f;
    drawSayings(0, p.id, y);
}

void Lab::drawWifi(const ckt::Part& p, int live, float& y) {
    const ckt::Air&                air = live_.air();
    const ckt::Air::Station* const s   = live >= 0 ? air.find(p.id) : nullptr;
    if (!s) return;
    const ckt::Part* router = nullptr;
    for (const ckt::Part& q : sheet_.parts)
        if (q.is == ckt::Is::Router && (!router || q.id == s->is.cell)) router = &q;
    const auto row = [&](const wchar_t* label, const std::wstring& value, uint32_t tone = theme::kText) {
        write(label, boxOf(sideX_, y, sideW_, 20.0f), kFontBody, hex(theme::kMuted));
        write(cut(value, 0.68f * sideW_, kFontValue), boxOf(sideX_, y, sideW_, 20.0f), kFontValue, hex(tone));
        y += 20.0f;
    };
    const bool in = s->is.link == Link::On, own = !s->cell.empty();
    section(L"ITS NETWORK", y);
    if (!s->on) {
        y = paragraph(L"The board has no power, or its program is over.", sideX_, y, sideW_, kFontSmall, hex(theme::kFaint));
    } else if (!s->tunes && !in && !own) {
        std::string name = "Lab", word = "12345678";
        if (router) cellOf(*router, name, word);
        y = paragraph(s->homely ? L"It joins the network of a Wi-Fi router by itself, but there is none on the sheet."
                                : L"Its program has not switched the radio on. " + (p.get("language") > 0.5 || !ckt::boardOf(p.is).both ? L"In a sketch WiFi.begin(\"" + fromUtf8(name) + L"\", \"" + fromUtf8(word) + L"\") does that."
                                                                                                                                       : L"In MicroPython network.WLAN(network.STA_IF).active(True) does that."),
                      sideX_, y, sideW_, kFontSmall, hex(theme::kFaint));
    } else {
        if (in || !own) row(L"Network", standingOf(*s), in ? theme::kText : s->is.link == Link::Seeks || s->is.link == Link::Off ? theme::kMuted : theme::kWarn);
        if (in) {
            const double dbm = air.dbm(p.id, s->is.cell);
            row(L"Address", fromUtf8(ckt::addressText(s->is.ip)));
            row(L"Signal", steady({wAir, p.id, 2}, [&] { return wfmt(L"%.0f dBm, ", dbm) + strengthOf(dbm); }), barsOf(dbm) > 1 ? theme::kText : theme::kWarn);
        }
        if (own) {
            row(L"Makes the network", quoted(s->cell) + (s->word.empty() ? L", open" : L""));
            row(L"Address there", fromUtf8(ckt::addressText(air.ownAddress(p.id))));
        }
        if (!s->name.empty()) row(L"Name", fromUtf8(s->local.empty() ? s->name : s->local + ".local"));
        row(L"Its radio's number", fromUtf8(ckt::macText(air.macOf(p.id))));
        if (const std::vector<int> doors = air.listening(p.id); !doors.empty()) {
            std::wstring t;
            for (size_t k = 0; k < doors.size() && k < 6; ++k) t += (k ? L", " : L"") + std::to_wstring(doors[k]);
            row(doors.size() == 1 ? L"Answers at port" : L"Answers at ports", t);
        }
    }
    y += 8.0f;
    if (s->on && (in || own) && Browser::portOf(air, p.id)) {
        button(boxOf(sideX_, y, 214.0f, 28.0f), {wAir, p.id, 4}, L"Open its page in the browser", false, [this, id = p.id] { browse(id); },
               L"Your own browser gets the page from the board on the sheet, over an address that only this computer has. The lab may lie behind its window meanwhile.");
        if (const std::string where = browser_.address(air, p.id); !where.empty()) {
            float right = sideX_ + sideW_ + 5.0f;
            link(right, y + 32.0f, {wAir, p.id, 5}, L"Copy", [this, where] { a_.showNotice(setClipboardText(a_.hwnd_, fromUtf8(where)) ? L"The address is on the clipboard" : L"The clipboard is in use by another program"); }, L"Its address, for a browser or a program of this computer");
            write(cut(fromUtf8(where), right - sideX_, kFontSmall), boxOf(sideX_, y + 32.0f, sideW_, 20.0f), kFontSmall, hex(theme::kMuted));
            y += 20.0f;
        }
        y += 40.0f;
    }
    if (!router && !own) {
        button(boxOf(sideX_, y, 200.0f, 28.0f), {wAir, p.id, 3}, L"Put a Wi-Fi router there", false, [this, id = p.id] {
            ckt::Finding f;
            f.part = id, f.fix = ckt::Finding::Router, f.offer = "a Wi-Fi router";
            mend(f);
        }, L"One beside the board. It needs no wires.");
        y += 40.0f;
    }
    if (in || own) {
        section(L"WHO ELSE IS THERE", y);
        const float top = y;
        if (in) drawGuests(s->is.cell, p.id, y);
        if (own) drawGuests(p.id, p.id, y);
        if (y == top) y = paragraph(L"Nobody else yet.", sideX_, y, sideW_, kFontSmall, hex(theme::kFaint));
        y += 10.0f;
    }
    drawSayings(p.id, 0, y);
}

// ---- What flies from one to the other ------------------------------------------------------------------------------------------------------
// Where the sign of a part is that has a radio, on the sheet.
Lab::Point Lab::antennaOf(const ckt::Part& p) const {
    float x = 0.0f, y = p.is == ckt::Is::Router ? -2.6f : signY(p.is);
    if (p.flip) x = -x;
    for (int i = 0; i < (p.turn & 3); ++i) {
        const float t = x;
        x = -y, y = t;
    }
    return {(static_cast<float>(p.at.x) + x) * kStep, (static_cast<float>(p.at.y) + y) * kStep};
}

// This computer's browser has no part on the sheet: a small window beside the router, or beside the board that makes the network, stands for it.
bool Lab::seatOf(int station, Point& at) const {
    const bool                     here = station == Browser::kId;
    const ckt::Air::Station* const s    = here ? live_.air().find(station) : nullptr;
    const int                      i    = sheet_.part(!here ? station : s && s->is.link == Link::On ? s->is.cell : 0);
    if (i < 0) return false;
    const ckt::Part& p = sheet_.parts[static_cast<size_t>(i)];
    const ckt::Rect  b = sheet_.box(p);
    at = here ? Point{(static_cast<float>(b.x1) + 2.6f) * kStep, (static_cast<float>(b.y0 + b.y1) * 0.5f + 1.0f) * kStep} : antennaOf(p);
    return true;
}
void Lab::drawBrowser() {
    Point at;
    if (!browser_.on() || !seatOf(Browser::kId, at)) return;
    const bool   busy = speaks(Browser::kId);
    const Box    r    = {at.x - 21.0f, at.y - 15.0f, at.x + 21.0f, at.y + 15.0f};
    const Colour rim  = busy ? hex(airTint()) : hex(theme::kMuted, 0.8f);
    round(r, 4.0f, hex(theme::kPanel));
    round({r.left, r.top, r.right, r.top + 8.0f}, 4.0f, hex(theme::kInk, 0.14f));
    edge(r, 4.0f, rim);
    for (int k = 0; k < 3; ++k) a_.disc({r.left + 6.0f + 5.0f * static_cast<float>(k), r.top + 4.2f}, 1.3f, rim);
    for (int k = 0; k < 3; ++k) fill({r.left + 6.0f, r.top + 12.5f + 5.0f * static_cast<float>(k), r.right - (k == 2 ? 18.0f : 7.0f), r.top + 14.0f + 5.0f * static_cast<float>(k)}, hex(theme::kMuted, 0.55f));
    write(L"Browser", {at.x - 40.0f, r.bottom + 1.0f, at.x + 40.0f, r.bottom + 15.0f}, kFontSmallCenter, hex(theme::kMuted));
}

// Asks the board for its page with whatever browser this computer uses.
void Lab::browse(int id) {
    std::string       error;
    const std::string where = browser_.page(live_, id, error);
    if (where.empty()) return a_.showNotice(fromUtf8(error), true);
    if (paused_) paused_ = false;  // (nothing would come)
    if (opens_) opens_(fromUtf8(where));
    else ShellExecuteW(a_.hwnd_, L"open", fromUtf8(where).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// One dot for what is said, from whoever says it through the router to whom it is for. (Not as fast as light: so that it is seen.)
void Lab::landAll() {
    flights_.clear(), flightAt_.clear(), spoken_.clear();
    flownTill_ = -1.0;
}
void Lab::drawFlights() {
    drawBrowser();
    const ckt::Air&                air  = live_.air();
    const std::deque<ckt::Saying>& all  = air.said();
    constexpr double               kFly = 0.42, kRing = 0.3;
    if (all.empty() || flownTill_ > all.back().last + 1.0) flownTill_ = all.empty() ? -1.0 : std::min(flownTill_, all.back().last);  // (it has begun again)
    double newest = flownTill_;
    for (size_t i = all.size(), n = 0; i-- > 0 && n < 60; ++n) {
        const ckt::Saying& s = all[i];
        if (s.last <= flownTill_) continue;
        newest = std::max(newest, s.last);
        spoken_[s.from] = now_ + 0.14, spoken_[s.to] = now_ + 0.14 + 0.5 * kFly;
        const ckt::Air::Station* const from = air.find(s.from);
        if (!from || s.last < live_.time() - 1.0) continue;
        const int cell = s.kind == 'E' ? 0 : from->is.link == Link::On && from->is.cell != s.to ? from->is.cell : 0;
        double&   next = flightAt_[{s.from, s.to}];
        if (next > now_ + 0.25) continue;  // (there are enough of them in the air)
        next = std::max(next + 0.06, now_);
        flights_.push_back({s.from, cell == s.from ? 0 : cell, s.kind == 'R' ? 0 : s.to, next, s.kind == 'R', s.to == 0 && s.kind != 'R'});
    }
    flownTill_ = newest;
    const float wide = std::max(1.0f, 0.62f / zoom_);
    for (size_t k = 0; k < flights_.size();) {
        const Flight& f = flights_[k];
        const double  t = (now_ - f.since) / kFly;
        Point         way[3];
        if (t > 1.0 + kRing / kFly || now_ < f.since - 1.0 || !seatOf(f.from, way[0])) {
            flights_.erase(flights_.begin() + static_cast<std::ptrdiff_t>(k));
            continue;
        }
        ++k;
        if (t < 0.0) continue;
        const uint32_t rgb = f.lost ? theme::kBad : airTint();
        int            n   = 1;
        if (f.over && seatOf(f.over, way[n])) ++n;
        if (f.to && seatOf(f.to, way[n])) ++n;
        const auto ring = [&](const Point& at, float from0, float to0, double u) {
            if (u > 0.0 && u < 1.0) a_.circle(at, (from0 + (to0 - from0) * static_cast<float>(u)) * wide, hex(rgb, 0.75f * static_cast<float>(1.0 - u)), 1.8f * wide);
        };
        if (f.all) ring(way[0], 6.0f, 70.0f, t / 1.5);
        if (n < 2) {
            if (f.lost) ring(way[0], 6.0f, 34.0f, t);
            continue;
        }
        float all2 = 0.0f;
        for (int i = 0; i + 1 < n; ++i) all2 += std::hypot(way[i + 1].x - way[i].x, way[i + 1].y - way[i].y);
        const auto along = [&](float s) {
            for (int i = 0; i + 1 < n; ++i) {
                const float l = std::hypot(way[i + 1].x - way[i].x, way[i + 1].y - way[i].y);
                if (s <= l || i + 2 == n) {
                    const float u = l > 0.0f ? std::min(s / l, 1.0f) : 1.0f;
                    return Point{way[i].x + (way[i + 1].x - way[i].x) * u, way[i].y + (way[i + 1].y - way[i].y) * u};
                }
                s -= l;
            }
            return way[0];
        };
        if (t < 1.0) {
            const float s = static_cast<float>(t * t * (3.0 - 2.0 * t)) * all2;
            for (int i = 5; i >= 1; --i)
                if (const float back = s - 7.0f * wide * static_cast<float>(i); back > 0.0f) dot(along(back), (2.7f - 0.36f * static_cast<float>(i)) * wide, hex(rgb, 0.62f - 0.1f * static_cast<float>(i)));
            dot(along(s), 3.4f * wide, hex(rgb)), dot(along(s), 1.5f * wide, hex(theme::light ? 0xFFFFFF : 0xF4ECFF));
        } else {
            ring(way[n - 1], 4.0f, 17.0f, (t - 1.0) * kFly / kRing);
        }
    }
}

}  // namespace dpapp
