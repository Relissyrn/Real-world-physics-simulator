// =============================================================================
//  circuit/card.cpp  -  a memory card: what its controller does (see card.hpp)
// =============================================================================
#include "card.hpp"

#include <algorithm>

namespace ckt {

namespace {

constexpr int kIdle = 0x01, kIllegal = 0x04, kSum = 0x08, kOrder = 0x10, kAddress = 0x20, kParameter = 0x40;  // the bits of its first answer
constexpr double kWakes = 1e-3, kStarts = 0.05;  // s: from its supply to the first command; until it is ready

std::string bits(const int (&fields)[20][2], int n) {  // {value, how many bits} one after the other, the highest first
    std::string s;
    int         byte = 0, have = 0;
    for (int k = 0; k < n; ++k)
        for (int b = fields[k][1] - 1; b >= 0; --b) {
            byte = byte << 1 | (fields[k][0] >> b & 1);
            if (++have == 8) s += static_cast<char>(byte), byte = have = 0;
        }
    return s;
}

}  // namespace

int cardSum7(const std::string& bytes) {
    int s = 0;
    for (char c : bytes)
        for (int b = 7; b >= 0; --b) s = (s << 1 ^ (((s >> 6 ^ static_cast<unsigned char>(c) >> b) & 1) != 0 ? 0x09 : 0)) & 0x7f;
    return s << 1 | 1;  // (and the bit that ends it)
}
int cardSum16(const std::string& bytes) {
    int s = 0;
    for (char c : bytes) {
        s ^= static_cast<unsigned char>(c) << 8;
        for (int b = 0; b < 8; ++b) s = (s & 0x8000 ? s << 1 ^ 0x1021 : s << 1) & 0xffff;
    }
    return s;
}

void CardChip::power(bool on, double t) {
    if (on_ && !on && t < safe_) store_->write(stored_, 1, reinterpret_cast<const unsigned char*>(before_.data()));  // (what it was writing has not got there)
    on_ = on && store_ != nullptr, begun_ = t, spi_ = app_ = sums_ = knows_ = refused_ = many_ = false, idle_ = true;
    early_ = asked_ = erases_ = 0, last_ = -1, out_ = 0xff, busy_ = ready_ = moves_ = started_ = shown_ = safe_ = -1.0;
    gets_ = Gets::Commands, sends_ = Sends::Nothing, came_.clear(), goes_.clear(), own_.clear(), gone_ = 0, length_ = kBlockBytes, lately_ = 0xffffffffu;
}
void CardChip::select(bool down, double t) {
    down_ = down, heard_ = t;
    if (gets_ == Gets::Data) gets_ = many_ ? Gets::Token : Gets::Commands;  // (half a block or half a command counts for nothing)
    came_.clear();
    if (sends_ == Sends::Many && on_) return;  // (if it reads one after the other it waits where it is: MicroPython's library counts on that)
    goes_.clear(), gone_ = 0, out_ = 0xff, sends_ = Sends::Nothing;
    if (down && on_) out_ = decide(t);
}

int CardChip::decide(double t) {
    if (gone_ < goes_.size()) return static_cast<unsigned char>(goes_[gone_++]);
    if (shown_ >= 0.0) moves_ = std::max(moves_, t) + (t - shown_), shown_ = -1.0;  // (so long it has been at work with it)
    if (t < busy_) return 0x00;
    if (sends_ == Sends::Nothing || t < ready_) return 0xff;
    goes_.clear(), gone_ = 0;
    std::string b = std::move(own_);
    own_.clear();
    if (b.empty()) {
        b.assign(kBlockBytes, '\0');
        if (!store_->read(block_, 1, reinterpret_cast<unsigned char*>(&b[0]))) {
            sends_ = Sends::Nothing;
            return 0x08;  // (there is no such block)
        }
        if (length_ < kBlockBytes) b = b.substr(offset_, length_);
        lately_ = block_++, ++blocksRead;
    }
    const int sum = cardSum16(b);
    goes_ = std::move(b) + static_cast<char>(sum >> 8) + static_cast<char>(sum & 255), shown_ = t;
    if (sends_ == Sends::One) sends_ = Sends::Nothing;
    else ready_ = t + pace.reads / 6.0;
    return 0xfe;
}

void CardChip::takes(int byte, double t) {
    if (!on_ || !down_) return;
    byte &= 255, heard_ = t;
    if (sends_ == Sends::One || (gone_ < goes_.size() && sends_ != Sends::Many)) {
        // it speaks, and does not listen
    } else if (gets_ == Gets::Data) {
        came_ += static_cast<char>(byte);
        if (came_.size() == kBlockBytes + 2) stored(t);
    } else if (!came_.empty()) {
        came_ += static_cast<char>(byte);
        if (came_.size() == 6) {
            if (gets_ == Gets::Token) gets_ = Gets::Commands, many_ = false;  // (it has changed its mind)
            obey(t), came_.clear();
        }
    } else if (t >= busy_) {
        if ((byte & 0xc0) == 0x40) came_ += static_cast<char>(byte);
        else if (gets_ == Gets::Token && byte == (many_ ? 0xfc : 0xfe)) gets_ = Gets::Data;
        else if (gets_ == Gets::Token && many_ && byte == 0xfd) gets_ = Gets::Commands, many_ = false, goes_ = "\xff", gone_ = 0, busy_ = t + pace.writes;
    }
    out_ = decide(t);
}
// A block has come, and the sum behind it.
void CardChip::stored(double t) {
    const int  sum  = static_cast<unsigned char>(came_[kBlockBytes]) << 8 | static_cast<unsigned char>(came_[kBlockBytes + 1]);
    const bool good = !sums_ || sum == cardSum16(came_.substr(0, kBlockBytes));
    before_.assign(kBlockBytes, '\0');
    const bool there = good && store_->read(block_, 1, reinterpret_cast<unsigned char*>(&before_[0])) && store_->write(block_, 1, reinterpret_cast<const unsigned char*>(came_.data()));
    goes_ = good ? there ? "\xe5" : "\xed" : "\xeb", gone_ = 0, came_.clear(), gets_ = many_ ? Gets::Token : Gets::Commands;
    if (!there) return;
    lately_ = stored_ = block_++, ++worn_, ++good_, ++blocksWritten;
    busy_ = safe_ = t + (many_ ? pace.writes / 8.0 : pace.writes) + (worn_ % 251 == 97 ? pace.pause : 0.0);
}

void CardChip::answer(int r1, const std::string& more) { goes_ = "\xff", goes_ += static_cast<char>(r1), goes_ += more, gone_ = 0; }
void CardChip::hands(std::string bytes, double at) { own_ = std::move(bytes), sends_ = Sends::One, ready_ = at; }
bool CardChip::place(std::uint32_t argument, std::uint32_t& block) {
    block = make_ == Make::High ? argument : argument / kBlockBytes, offset_ = make_ == Make::High ? 0 : argument % kBlockBytes;
    if (block >= store_->count()) return answer(kParameter), false;
    if (offset_ + length_ > kBlockBytes) return answer(kAddress), false;
    return true;
}
std::string CardChip::registerOf(int command) const {
    const std::uint32_t blocks = store_->count();
    std::string         s;
    if (command == 10) {  // CID: who has made it, its name, its number, and when
        const std::uint32_t gigabytes = (blocks + 1000000) / 2000000;
        s = "~CLSIM", s += static_cast<char>('0' + gigabytes / 10 % 10), s += static_cast<char>('0' + gigabytes % 10), s += '\x10';
        for (int k = 24; k >= 0; k -= 8) s += static_cast<char>(serial_ >> k & 255);
        s += '\x01', s += '\xa6';  // June 2026
    } else if (make_ == Make::High) {
        const int f[20][2] = {{1, 2}, {0, 6}, {0x0e, 8}, {0, 8}, {0x32, 8}, {0x5b5, 12}, {9, 4}, {0, 4}, {0, 6}, {static_cast<int>(blocks / 1024 - 1), 22}, {0, 1}, {1, 1}, {0x7f, 7}, {0, 7}, {0, 1}, {0, 2}, {2, 3}, {9, 4}, {0, 6}, {0, 8}};
        s = bits(f, 20);
    } else {
        const int large = blocks > 2097152 ? 10 : 9, size = static_cast<int>(blocks / (large == 10 ? 1024 : 512)) - 1;
        const int f[20][2] = {{0, 2}, {0, 6}, {0x26, 8}, {0, 8}, {0x32, 8}, {0x5b5, 12}, {large, 4}, {8, 4}, {0, 2}, {size, 12}, {0x2d, 6}, {0x2d, 6}, {7, 3}, {1, 1}, {0x7f, 7}, {0, 7}, {0, 1}, {2, 5}, {large, 4}, {0, 14}};
        s = bits(f, 20);
    }
    return s + static_cast<char>(cardSum7(s));
}

void CardChip::obey(double t) {
    const auto          at       = [this](size_t k) { return static_cast<std::uint32_t>(static_cast<unsigned char>(came_[k])); };
    const std::uint32_t argument = at(1) << 24 | at(2) << 16 | at(3) << 8 | at(4);
    const int           command  = static_cast<int>(at(0) & 63);
    const bool          app      = std::exchange(app_, false), good = cardSum7(came_.substr(0, 5)) == static_cast<int>(at(5) | 1);
    std::uint32_t       block    = 0;
    ++asked_, last_ = app ? 100 + command : command;
    if (!spi_) {  // it still listens to other wires; only this command brings it here
        refused_ = early_ < 74 || t < begun_ + kWakes;
        if (command != 0 || !good || refused_) return;
    }
    if (command == 0) {
        if (!good) return answer(kSum | (idle_ ? kIdle : 0));
        spi_ = idle_ = true, sums_ = knows_ = many_ = false, started_ = -1.0, sends_ = Sends::Nothing, gets_ = Gets::Commands, erases_ = 0, length_ = kBlockBytes, busy_ = -1.0;
        return answer(kIdle);
    }
    const int r1 = idle_ ? kIdle : 0;
    if ((sums_ || command == 8) && !good) return answer(r1 | kSum);
    const bool high = make_ == Make::High;
    if (command == 1 || (app && command == 41)) {  // so that it gets ready. One that counts in blocks wants to know that the other side can, too.
        if (!high || (command == 41 && knows_ && (argument >> 30 & 1))) {
            if (started_ < 0.0) started_ = t;
            if (t >= started_ + kStarts) idle_ = false;
        }
        return answer(idle_ ? kIdle : 0);
    }
    if (command == 8) {
        if (make_ == Make::Old) return answer(r1 | kIllegal);
        knows_ = true;
        return answer(r1, std::string("\0\0", 2) + static_cast<char>((argument >> 8 & 15) == 1 ? 1 : 0) + static_cast<char>(argument & 255));
    }
    if (command == 55) return app_ = true, answer(r1);
    if (command == 58) return answer(r1, std::string(1, static_cast<char>(idle_ ? 0x00 : high ? 0xc0 : 0x80)) + std::string("\xff\x80\0", 3));
    if (command == 59) return sums_ = (argument & 1) != 0, answer(r1);
    if (idle_) return answer(kIdle | kIllegal);
    if (sends_ == Sends::Many && command != 12) return;  // (until somebody says stop)
    if (erases_ > 0 && command != 32 && command != 33 && command != 38 && command != 13) erases_ = 0;
    if (app) {
        switch (command) {
            case 13: return answer(0, std::string(1, '\0')), hands(std::string(64, '\0'), t + 1e-5);
            case 22: {
                std::string n;
                for (int k = 24; k >= 0; k -= 8) n += static_cast<char>(good_ >> k & 255);
                return answer(0), hands(n, t + 1e-5);
            }
            case 23: case 42: return answer(0);
            case 51: return answer(0), hands(std::string(make_ == Make::Old ? "\x01\x25\0\0\0\0\0\0" : high ? "\x02\x35\x80\0\0\0\0\0" : "\x02\x25\0\0\0\0\0\0", 8), t + 1e-5);
            default: return answer(kIllegal);
        }
    }
    switch (command) {
        case 6: {
            std::string s(64, '\0');
            s[1] = '\x64', s[3] = s[5] = s[7] = s[9] = s[11] = '\x01', s[2] = s[4] = s[6] = s[8] = s[10] = '\x80', s[12] = '\x80', s[13] = '\x01', s[16] = static_cast<char>((argument & 15) == 15 ? 0 : argument & 1);
            return answer(0), hands(s, t + 1e-5);
        }
        case 9: case 10: return answer(0), hands(registerOf(command), t + 1e-5);
        case 12:
            if (sends_ != Sends::Many) return answer(kIllegal);
            sends_ = Sends::Nothing, shown_ = -1.0, busy_ = t + 2e-5;
            return answer(0);
        case 13: return answer(0, std::string(1, '\0'));
        case 16:
            if (argument == 0 || argument > kBlockBytes) return answer(kParameter);
            length_ = high ? kBlockBytes : argument;
            return answer(0);
        case 17: case 18: {
            if (!place(argument, block)) return;
            block_ = block, sends_ = command == 17 ? Sends::One : Sends::Many, ready_ = t + (block == lately_ + 1 ? pace.reads / 6.0 : pace.reads);
            return answer(0);
        }
        case 24: case 25:
            if (length_ != kBlockBytes) return answer(kParameter);
            if (!place(argument, block)) return;
            block_ = block, many_ = command == 25, good_ = 0, gets_ = Gets::Token;
            return answer(0);
        case 32: case 33:
            if (!place(argument, block)) return;
            if (command == 33 && erases_ != 1) return erases_ = 0, answer(kOrder);
            (command == 32 ? first_ : end_) = block, erases_ = command == 32 ? 1 : 2;
            return answer(0);
        case 38:
            if (std::exchange(erases_, 0) != 2 || end_ < first_) return answer(kOrder);
            store_->zero(first_, end_ - first_ + 1), busy_ = t + 2e-3 + 2e-7 * static_cast<double>(end_ - first_);
            return answer(0);
        default: return answer(kIllegal);
    }
}

// What comes out with the next bytes whatever goes in, or as long as nothing but 0xff does.
Offer CardChip::offers() const {
    Offer o;
    o.bytes.assign(1, static_cast<char>(out_));
    if (gone_ < goes_.size()) {
        o.bytes += goes_.substr(gone_), o.blind = sends_ != Sends::Many;
    } else if (heard_ < busy_) {
        o.bytes.append(4095, '\0'), o.until = busy_;
    } else if (sends_ != Sends::Nothing) {
        o.bytes.append(4095, '\xff'), o.until = ready_, o.blind = sends_ != Sends::Many;
    } else if (gets_ == Gets::Token) {
        o.bytes.append(many_ ? 1 : 6 - came_.size(), '\xff');
    } else if (gets_ == Gets::Data) {
        o.bytes.append(kBlockBytes + 1 - came_.size(), '\xff');
    } else {
        o.bytes.append(6 - came_.size(), '\xff');
    }
    if (!o.blind && !came_.empty() && o.bytes.size() > 6 - came_.size()) o.bytes.resize(6 - came_.size());  // (a command that has begun will be complete then)
    return o;
}

}  // namespace ckt
