// =============================================================================
//  circuit_tests_networks.hpp  -  checks of neural networks on the simulated
//                                 computers, and of what they are to move and see
// =============================================================================
//  A part of circuit_tests.cpp, whose helpers it uses.
// =============================================================================
#pragma once

namespace {

constexpr double kDegrees = 57.29577951308232;  // in a radian

// ---- The double pendulum ----------------------------------------------------------------------------------------------------------
struct Swinging {  // a pendulum with a supply for its sensors, and what its motors are connected to
    Draft d{"", ""};
    Swinging(std::initializer_list<std::pair<const char*, double>> values, std::initializer_list<std::pair<const char*, const char*>> pins) {
        Part& p = d.put(Is::Pendulum, "DP1", 0, 0);
        for (const auto& [key, value] : values) p.put(key, value);
        d.put(Is::Supply, "V1", -40, 0).put("volts", 3.3);
        call(d, "V1.+", "V3"), call(d, "V1.-", "GND"), call(d, "DP1.VCC", "V3"), call(d, "DP1.GND", "GND");
        for (const auto& [pin, net] : pins) call(d, (std::string("DP1.") + pin).c_str(), net);
    }
    void source(const char* name, const char* net, double volts) {
        Part& p = d.put(Is::Supply, name, -40, 20 * static_cast<int>(d.sheet.parts.size()));
        p.put("volts", volts), p.put("amps", 50.0);
        call(d, (std::string(name) + ".+").c_str(), net), call(d, (std::string(name) + ".-").c_str(), "GND");
    }
};

void testPendulum() {
    // What flows into it becomes heat, or is in its arms and coils. (Two motors that brake, two that drive, and none at all.)
    std::string bad, told;
    double      worst = 0.0;
    const auto  books = [&](const char* what, Swinging& s) {
        Live l;
        l.window(0.05), l.update(s.d.done());
        const int k = l.deviceOf(l.sheet().named("DP1"));
        Engine&   e = *l.engine();
        double    in = 0.0, out = 0.0, w0 = e.watts(k), h0 = e.device(k).heat(), s0 = e.device(k).stored(e.local(k).data()), size = 0.0;
        while (e.time() < 3.0 && e.step(3.0)) {
            const double h = e.lastStep(), w = e.watts(k), q = e.device(k).heat();
            in += 0.5 * h * (w0 + w), out += 0.5 * h * (h0 + q), size += h * (std::fabs(w) + std::fabs(q)), w0 = w, h0 = q;
        }
        const double off = std::fabs(in - out - (e.device(k).stored(e.local(k).data()) - s0)) / std::max(1.0, size);
        worst = std::max(worst, off);
        if (!s.d.trouble.empty() || !e.error().empty() || !(off < 3e-4)) bad += say(" %s: %.2g%s;", what, off, s.d.trouble.c_str());
    };
    const std::initializer_list<std::pair<const char*, double>> loose = {{"from1", 170.0}, {"from2", -120.0}, {"friction", 0.0}, {"dry", 0.0}};
    {
        Swinging a(loose, {{"M1-", "GND"}, {"M2-", "GND"}}), b({{"from1", 170.0}, {"from2", -120.0}, {"friction", 0.1}, {"dry", 0.3}}, {{"M1-", "GND"}, {"M2-", "GND"}});
        Swinging c(loose, {{"M1-", "GND"}, {"M1+", "GND"}, {"M2-", "GND"}, {"M2+", "GND"}}), e({}, {{"M1-", "GND"}, {"M1+", "A"}, {"M2-", "GND"}, {"M2+", "B"}});
        e.source("V2", "A", 8.0), e.source("V3", "B", -5.0);
        books("free", a), books("with friction", b), books("both motors shorted", c), books("8 V and -5 V", e);
    }
    result(bad.empty(), "A double pendulum's energy adds up", say("over 3 s, at most %.1g of what has flowed is missing%s", worst, bad.c_str()));

    // 2 V at 0.4 ohms, and 0.01 in the supply, are 4.88 A, and 4.88 N m: they hold a ball of a kilogram where m g l sin a is as much.
    Swinging s({{"friction", 0.01}, {"dry", 0.0}, {"ball2", 1e-3}}, {{"M1-", "GND"}, {"M1+", "A"}});
    s.source("V2", "A", 2.0);
    Live l;
    l.window(0.05), l.update(s.d.done()), l.run(12.0, kPatience);
    const Device* p    = l.device(l.sheet().named("DP1"));
    const double  amps = 2.0 / 0.41, want = std::asin(amps / (1.001 * 9.81)) * kDegrees, up = p->seen(kAngle) * kDegrees, low = p->seen(kAngle2) * kDegrees;
    result(s.d.trouble.empty() && std::fabs(up - want) < 0.05 && std::fabs(low) < 0.05 && std::fabs(p->seen(kTorque1) - amps) < 0.01, "A current holds its arm at a slant",
           say("2 V at 0.4 ohms: %.2f N m, the upper arm at %.2f degrees (%.2f by hand), the lower one at %.2f%s", p->seen(kTorque1), up, want, low, s.d.trouble.c_str()));
}

// Three computers read both of its sensors over SPI.
const char* const kAnglesPi = R"_(import spidev
def ask(select):
    spi = spidev.SpiDev()
    spi.open(0, select)
    spi.max_speed_hz, spi.mode = 1000000, 1
    spi.xfer2([0xFF, 0xFF])
    a, b = spi.xfer2([0xC0, 0x00])
    w = a << 8 | b
    return (w & 0x3FFF) * 360 / 16384 if bin(w).count("1") % 2 == 0 else -1
print("%.1f %.1f" % (ask(0), ask(1)))
)_";
const char* const kAnglesPico = R"_(from machine import Pin, SPI
spi = SPI(0, baudrate=4000000, polarity=0, phase=1, sck=Pin(18), mosi=Pin(19), miso=Pin(16))
cs = [Pin(17, Pin.OUT, value=1), Pin(20, Pin.OUT, value=1)]
def word(which, w):
    out, back = bytes([w >> 8, w & 255]), bytearray(2)
    cs[which](0)
    spi.write_readinto(out, back)
    cs[which](1)
    return back[0] << 8 | back[1]
word(0, 0xFFFF), word(1, 0xFFFF)
print("%.1f %.1f" % tuple((word(k, 0xC000) & 0x3FFF) * 360 / 16384 for k in (0, 1)))
)_";
const char* const kAnglesUno = R"_(#include <SPI.h>
unsigned int word16(int cs, unsigned int w) {
  SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE1));
  digitalWrite(cs, LOW);
  unsigned int r = SPI.transfer16(w);
  digitalWrite(cs, HIGH);
  SPI.endTransaction();
  return r;
}
void setup() {
  Serial.begin(115200);
  pinMode(9, OUTPUT); pinMode(10, OUTPUT);
  digitalWrite(9, HIGH); digitalWrite(10, HIGH);
  SPI.begin();
  word16(10, 0xFFFF); word16(9, 0xFFFF);
  Serial.print((word16(10, 0xC000) & 0x3FFF) * 360.0 / 16384, 1); Serial.print(" ");
  Serial.println((word16(9, 0xC000) & 0x3FFF) * 360.0 / 16384, 1);
}
void loop() {}
)_";
void testAngles() {
    const struct {
        Is                       is;
        const char *             name, *text, *supply;
        std::vector<const char*> pins;  // SCK, MISO, MOSI, CS1, CS2
    } all[] = {{Is::Pi5, "PI1", kAnglesPi, "3V3", {"GPIO11", "GPIO9", "GPIO10", "GPIO8", "GPIO7"}}, {Is::Pico, "PC1", kAnglesPico, "3V3", {"GP18", "GP16", "GP19", "GP17", "GP20"}},
               {Is::Uno, "UNO1", kAnglesUno, "5V", {"13", "12", "~11", "~10", "~9"}}};
    static const char* const kPins[5] = {"SCK", "MISO", "MOSI", "CS1", "CS2"};
    std::string              bad, told;
    for (const auto& b : all) {
        Draft d("", "");
        Part& p = d.put(Is::Pendulum, "DP1", 40, 0);  // (arms of cork, and gears that hold them)
        p.put("ball1", 1e-3), p.put("ball2", 1e-3), p.put("dry", 1.0), p.put("from1", 100.0), p.put("from2", -30.0);
        d.put(b.is, b.name, 0, 0).text = b.text;
        call(d, "DP1.VCC", "SUPPLY"), call(d, (std::string(b.name) + "." + b.supply).c_str(), "SUPPLY"), call(d, "DP1.GND", "GND"), call(d, (std::string(b.name) + ".GND").c_str(), "GND");
        for (size_t k = 0; k < 5; ++k) call(d, (std::string("DP1.") + kPins[k]).c_str(), kPins[k]), call(d, (std::string(b.name) + "." + b.pins[k]).c_str(), kPins[k]);
        Live l;
        l.window(0.02), l.update(d.done()), l.run(0.4, kPatience);
        const std::string got = l.computer(l.sheet().named(b.name))->program().printed();
        double            up = 0.0, low = 0.0;
        std::istringstream(got) >> up >> low;
        told += std::string(told.empty() ? "" : ", ") + b.name + ": " + got.substr(0, got.find_first_of("\r\n"));
        if (!d.trouble.empty() || std::fabs(up - 100.0) > 0.15 || std::fabs(low - 230.0) > 0.15) bad += d.trouble + " " + b.name + " says '" + got + "';";
    }
    result(bad.empty(), "Three computers read its angles", told + " (100 against the stand, -130 between the arms)" + bad);
}

// The network that the simulator has trained, at the real electronics of the ready circuit.
void testBalance() {
    Runner r("balance");
    if (!r.complete) return result(true, "A network balances the double pendulum", "policy.onnx is not in this folder: left out");
    r.go(2.6);
    const double      stood = r.seen("DP1", kUpright), hot = r.seen("DP1", kAngle);
    const std::string said  = r.printed("PI1");
    result(stood > 1.0 && said.find("swings") != std::string::npos && said.find("upright") != std::string::npos && r.l.error().empty(), "A network balances the double pendulum",
           say("policy.onnx on a Raspberry Pi 5, two bridges, 24 V: upright for %.1f s after %.1f s, the upper arm at %.1f degrees", stood, r.l.time(), hot * kDegrees));
}

// ---- Networks against the real tools: reference/networks/answers.py has asked them ----------------------------------------------------
std::string wholeFile(const char* path) {
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}
// A tensor of a file: as a part of a model, so that the lab's own reader reads it.
Tensor tensorOf(const std::string& proto) {
    const auto field = [](int number, const std::string& bytes) {
        std::string r(1, static_cast<char>(number << 3 | 2));
        for (size_t n = bytes.size(), more = 1; more; n >>= 7) more = n > 127, r += static_cast<char>((n & 127) | (more ? 128 : 0));
        return r + bytes;
    };
    const std::string node = field(2, "x") + field(4, "Constant") + field(5, field(1, "value") + field(5, proto));
    return Network::read(field(7, field(1, node) + field(12, field(1, "x"))))->graph.nodes[0].with.at("value").tensor;
}
std::string differs(const Tensor& is, const Tensor& should, double relative, double absolute, double& worst) {
    if (!is) return "there is no answer";
    if (is.shape != should.shape) return "shape " + shapeText(is.shape) + " instead of " + shapeText(should.shape);
    if (is.kind != should.kind) return std::string(nameOf(is.kind)) + " instead of " + nameOf(should.kind);
    if (isPair(is.kind)) return "";
    const Tensor a = convert(is, Number::F64), b = convert(should, Number::F64);
    for (long long i = 0; i < a.count(); ++i) {
        const double p = a.as<double>()[i], q = b.as<double>()[i];
        if (p == q || (std::isnan(p) && std::isnan(q))) continue;
        const double off = std::fabs(p - q) / (absolute + relative * std::fabs(q));
        if (!(off <= 1.0)) return say("%.9g instead of %.9g at %lld of %lld", p, q, i, a.count());
        worst = std::max(worst, off);
    }
    return "";
}
// What answers.bin holds: for each network a line about it, the network, what goes in and what has to come out.
std::vector<std::vector<std::string>> answersFile() {
    const std::string file = wholeFile("reference/networks/answers.bin");
    size_t            at = 0;
    const auto        number = [&] {
        size_t n = 0;
        for (int k = 0; k < 4 && at < file.size(); ++k) n |= static_cast<size_t>(static_cast<unsigned char>(file[at++])) << 8 * k;
        return n;
    };
    std::vector<std::vector<std::string>> all;
    while (at < file.size()) {
        std::vector<std::string> pieces(std::min<size_t>(number(), 1000));
        for (std::string& p : pieces) {
            const size_t n = number();
            p = file.substr(std::min(at, file.size()), n), at += n;
        }
        if (pieces.size() < 2) break;
        all.push_back(std::move(pieces));
    }
    return all;
}
void testPowers() {
    // The powers of e that are made in pairs, against the C++ library's: over floating-point numbers of all sizes, from 1e-38 to 1e38.
    struct Curve {
        const char* name;
        __m128d (*pair)(__m128d);
        double (*exact)(double);
    };
    const Curve curves[] = {{"exp", ckt::expOf, [](double x) { return std::exp(x); }}, {"sigmoid", ckt::sigmoidOf, [](double x) { return 1.0 / (1.0 + std::exp(-x)); }},
                            {"tanh", ckt::tanhOf, [](double x) { return std::tanh(x); }}, {"erf", ckt::erfOf, [](double x) { return std::erf(x); }}};
    std::string        bad;
    size_t             same = 0, all = 0;
    std::vector<float> x;
    for (std::uint32_t bits = 0; bits < 0x7F800000u; bits += 4099)  // (up to infinity)
        for (const std::uint32_t sign : {0u, 0x80000000u}) {
            const std::uint32_t b = bits | sign;
            float               v;
            std::memcpy(&v, &b, sizeof v), x.push_back(v);
        }
    for (int k = -4000; k <= 4000; ++k) x.push_back(static_cast<float>(k) * 0.0025f);  // (and where they bend)
    std::vector<float> y(x.size());
    for (const Curve& c : curves) {
        ckt::inPairs(x.data(), y.data(), x.size(), c.pair);
        for (size_t i = 0; i < x.size(); ++i) {
            const float  right = static_cast<float>(c.exact(static_cast<double>(x[i])));
            const double off = std::fabs(static_cast<double>(y[i]) - static_cast<double>(right));
            ++all, same += y[i] == right;
            if (!(y[i] == right || off <= 1.2e-7 * std::fabs(static_cast<double>(right)) + 1e-44) && bad.size() < 300) bad += say(" %s(%.9g) = %.9g, not %.9g;", c.name, static_cast<double>(x[i]), static_cast<double>(y[i]), static_cast<double>(right));
        }
        const float odd = std::numeric_limits<float>::quiet_NaN();
        float       none = 0.0f;
        ckt::inPairs(&odd, &none, 1, c.pair);
        if (!std::isnan(none)) bad += say(" %s of no number is %.3g;", c.name, static_cast<double>(none));
        for (size_t n = 1; n < 8; ++n) {  // (a number's place must not matter)
            float few[8];
            ckt::inPairs(&x[x.size() - 3000], few, n, c.pair);
            if (std::memcmp(few, &y[x.size() - 3000], n * sizeof(float)) != 0) bad += say(" %s: %zu numbers alone come out otherwise;", c.name, n);
        }
    }
    result(bad.empty(), "Powers of e in pairs", say("of %zu values of exp, sigmoid, tanh and erf all but %zu are the exact ones, rounded to 32 bits, and those are one step beside them%s", all, all - same, bad.c_str()));
}

void testAnswers() {
    const auto all = answersFile();
    if (all.empty()) return result(true, "Networks answer as the real tools say", "reference/networks/answers.bin is not here: left out");
    int         good = 0, bad = 0, large = 0;
    double      worst = 0.0;
    std::string wrong;
    for (const std::vector<std::string>& pieces : all) {
        std::istringstream words(pieces[0]);
        std::string        name, why;
        size_t             ins = 0, outs = 0;
        double             relative = 0.0, absolute = 0.0;
        words >> name >> ins >> outs >> relative >> absolute;
        try {
            const auto net = Network::read(pieces[1]);
            Run        run;
            for (size_t k = 0; k < ins && k < net->graph.in.size(); ++k) run.in.emplace_back(net->graph.in[k], tensorOf(pieces.at(2 + k)));
            net->run(run);
            for (size_t k = 0; k < outs && why.empty(); ++k) why = differs(k < run.out.size() ? run.out[k] : Tensor(), tensorOf(pieces.at(2 + ins + k)), relative, absolute, worst);
            large += net->graph.nodes.size() > 8;
        } catch (const NetworkFault& f) {
            why = f.text;
        } catch (const Trouble& t) {
            why = t.text;
        }
        if (why.empty()) ++good;
        else if (++bad <= 40) wrong += " " + name + ": " + why.substr(0, 120) + ";";
    }
    result(bad == 0 && good > 300, "Networks answer as the real tools say", say("%d of %d answer as in the ONNX project's own tests or as onnxruntime does, %d of them with more than 8 layers.", good, good + bad, large) + wrong);
}

// ---- Files that are damaged ---------------------------------------------------------------------------------------------------------------
// Some of their bytes are others, are missing, or are there twice. The lab has to refuse such a file or to make the best of it, but nothing may go
// round for ever or read what lies beside it. (Whoever changes a layer may let this run longer, and with an address sanitizer.)
std::string damaged(std::string s, std::mt19937& dice) {
    const bool still = s.size() > 8 && s.compare(4, 4, "TFL3") == 0;  // (if its bytes move, nothing of it can be read)
    for (size_t k = 1 + dice() % 3; k-- > 0 && s.size() > 8;) {
        const size_t at = dice() % (dice() % 3 ? s.size() : std::min<size_t>(s.size(), 400));
        switch (still ? 2 + dice() % 6 : dice() % 8) {
            case 0: s.erase(at, 1 + dice() % 12); break;
            case 1: s.insert(at, s.substr(dice() % s.size(), 1 + dice() % 12)); break;
            case 2: s[at] = static_cast<char>(dice()); break;
            case 3: s[at] = static_cast<char>(s[at] ^ (1 << dice() % 8)); break;
            default: {  // another whole number
                static const std::int32_t kOthers[] = {0, 1, -1, 2, 3, 7, 100, 65536, 0x7fffffff, -0x7fffffff - 1};
                const size_t              place = at / 4 * 4;
                if (place + 4 <= s.size()) std::memcpy(&s[place], &kOthers[dice() % 10], 4);
                break;
            }
        }
    }
    return s;
}
void testDamaged() {
    std::mt19937             dice(7);
    std::vector<std::string> nets = {modelNamed("digits.tflite"), modelNamed("sine.tflite")};
    for (const auto& pieces : answersFile())
        if (pieces[1].size() < 20000) nets.push_back(pieces[1]);
    int         read = 0, ran = 0, slow = 0, pictures = 0, many = 0;
    std::string bad;
    for (int k = 0; k < 3000; ++k) {
        const std::string file = damaged(nets[k % 8 < 2 ? static_cast<size_t>(k % 8) : dice() % nets.size()], dice);
        try {
            const auto net = Network::read(file);
            ++read, (void)net->arena();
            for (const Stage& s : stagesOf(*net)) (void)weightsOf(*net, s);
            Run run;
            run.keeps = true;
            for (const int at : net->graph.in) {
                const Port& p = net->graph.ports[static_cast<size_t>(at)];
                Shape       s = p.shape;
                for (long long& n : s) n = std::clamp(n, 1ll, 40ll);
                run.in.emplace_back(at, Tensor(p.kind, s.size() > 5 ? Shape(s.size(), 1) : s));
            }
            Chore chore(net, std::move(run), Network::Memory());
            if (!chore.done(2.0)) ++slow;
            else if (chore.fault.code == 0) ++ran;
        } catch (const NetworkFault&) {}
    }
    // Pictures of each kind.
    Picture p(45, 31, 3);
    for (size_t k = 0; k < p.dots.size(); ++k) p.dots[k] = static_cast<unsigned char>(k * k / 97 + (k % 3) * 40);
    const std::vector<std::string> files = {jpegOf(p, 80), jpegOf(p, 60, true), jpegOf(withEach(p, 1), 70), pngOf(p), pngOf(withEach(p, 1)), bmpOf(p), ppmOf(p)};
    for (const std::string& f : files) {
        Picture     to;
        std::string why;
        if (!readPicture(f, to, why) || to.w != p.w || to.h != p.h) bad += " a sound picture cannot be read: " + why + ";";
    }
    for (int k = 0; k < 6000; ++k) {
        Picture     to;
        std::string why;
        ++many;
        if (!readPicture(damaged(files[dice() % files.size()], dice), to, why)) continue;
        ++pictures;
        if (to.dots.size() != static_cast<size_t>(to.w) * static_cast<size_t>(to.h) * static_cast<size_t>(to.each)) bad += " a picture has not as many dots as it says;";
    }
    result(bad.empty() && slow == 0 && read > 600 && ran > 300 && pictures > 500, "Damaged networks and pictures do no harm",
           say("of 3000 networks with other bytes %d can still be read and %d run, of %d pictures %d%s", read, ran, many, pictures, bad.c_str()));
}

// ---- The two networks of the ready circuits ----------------------------------------------------------------------------------------------
std::vector<Tensor> answersOf(const Network& net, const Tensor& in, std::vector<Tensor>* values = nullptr) {
    Run run;
    run.in.emplace_back(net.graph.in[0], in), run.keeps = values != nullptr;
    net.run(run);
    if (values) *values = run.values;
    return run.out;
}
void testDigits() {
    const std::string file = wholeFile("reference/networks/digits.bin"), model = modelNamed("digits.tflite");
    const auto        net  = Network::read(model);
    if (file.empty()) return result(true, "A network with 8 bits reads digits as well as the one it was made of", "reference/networks/digits.bin is not here: left out");
    constexpr size_t kDots = 28 * 28, kMany = 80;
    int              right = 0, same = 0;
    double           off = 0.0, worst = 0.0;
    for (size_t k = 0; k < kMany && file.size() == kMany * (kDots + 1 + 40); ++k) {
        Tensor in(Number::I8, {1, 28, 28, 1});
        for (size_t i = 0; i < kDots; ++i) in.as<signed char>()[i] = static_cast<signed char>(static_cast<unsigned char>(file[k * kDots + i]) - 128);
        const Tensor out = answersOf(*net, in)[0];
        float        should[10];
        std::memcpy(should, file.data() + kMany * (kDots + 1) + 40 * k, sizeof should);
        int best = 0, wanted = 0;
        for (int d = 0; d < 10; ++d) {
            const double is = (out.as<signed char>()[d] + 128) / 256.0;
            off += std::fabs(is - should[d]) / (10.0 * kMany), worst = std::max(worst, std::fabs(is - should[d]));
            if (out.as<signed char>()[d] > out.as<signed char>()[best]) best = d;
            if (should[d] > should[wanted]) wanted = d;
        }
        right += best == file[kMany * kDots + k], same += best == wanted;
    }
    result(model.size() == 17632 && same >= 79 && right >= 78 && off < 0.005, "A network with 8 bits reads digits as well as the one it was made of",
           say("digits.tflite, %zu bytes: of 80 pictures it has never seen %d right, %d as in PyTorch; its probabilities are off by %.2f %% on average, by %.0f %% at worst", model.size(), right, same, 100.0 * off, 100.0 * worst));
}

// ---- What the lab shows of a network ------------------------------------------------------------------------------------------------------
void testStages() {
    std::string bad, told;
    const auto  read = [](const std::string& bytes) { return Network::read(bytes); };
    // The small steps of a file make up the layers that people speak of.
    const auto drawn = [&](const char* what, const Network& net, const std::string& should) {
        std::string is;
        for (const Stage& s : stagesOf(net)) {
            is += (is.empty() ? "" : ", ") + s.name + (s.curve.empty() ? "" : " " + s.curve) + (s.units > 0 ? "/" + std::to_string(s.units) : "");
            if (s.from.size() > 1) is += " of " + std::to_string(s.from.size());
        }
        if (is != should) bad += std::string(" ") + what + ": " + is + ";";
    };
    const auto digits = read(modelNamed("digits.tflite")), sine = read(modelNamed("sine.tflite"));
    drawn("digits", *digits, "picture/1, Conv 3\xc3\x97" "3 ReLU/8, Max pool 2\xc3\x97" "2/8, Conv 3\xc3\x97" "3 ReLU/16, Max pool 2\xc3\x97" "2/16, Dense ReLU/32, Dense softmax/10");
    drawn("sine", *sine, "x/1, Dense ReLU/16, Dense ReLU/16, Dense/1");
    if (const std::string policy = wholeFile("policy.onnx"); !policy.empty())
        drawn("policy", *read(policy), "observation/6, Normalise clipped/6, Dense tanh/64, Dense tanh/64, Dense clipped/2, Dense tanh/64, Dense tanh/64, Dense/1");
    // The weights that it shows are those that count: twice through the network, and the difference of what comes out of a layer without a curve
    // is that of what goes in, times the weights.
    {
        const std::vector<Stage> stages = stagesOf(*sine);
        const Stage&             last   = stages.back();
        const std::vector<float> w      = weightsOf(*sine, last);
        double                   worst  = 0.0;
        std::vector<double>      in[2], out[2];
        for (int turn = 0; turn < 20; ++turn) {
            Tensor x(Number::F32, {1, 1});
            x.as<float>()[0] = 0.3f * static_cast<float>(turn);
            std::vector<Tensor> values;
            answersOf(*sine, x, &values);
            const int now = turn % 2;
            in[now].resize(16), out[now].resize(1);
            numbersAt(*sine, stages[static_cast<size_t>(last.from[0])].views[0], values[static_cast<size_t>(last.enters)], 0, 1, 16, in[now].data());
            numbersAt(*sine, last.views[0], values[static_cast<size_t>(last.views[0].at)], 0, 1, 1, out[now].data());
            if (turn == 0) continue;
            double sum = 0.0;
            for (size_t k = 0; k < 16 && w.size() == 16; ++k) sum += w[k] * (in[1][k] - in[0][k]);
            worst = std::max(worst, std::fabs(sum - (out[1][0] - out[0][0])));
        }
        if (w.size() != 16 || worst > 2e-6) bad += say(" the weights of the sine's last layer are off by %.2g (%zu of them);", worst, w.size());
        told += say("weights times differences are the differences of the outputs within %.0e; ", worst);
    }
    // And those of 8 bits: a layer's outputs from its inputs, within a step of its numbers.
    {
        const std::vector<Stage> stages = stagesOf(*digits);
        const Stage&             dense = stages[5];
        const std::vector<float> w = weightsOf(*digits, dense);
        std::mt19937             dice(4);
        std::vector<double>      in[2], out[2];
        double                   worst = 0.0;
        int                      compared = 0;
        for (int turn = 0; turn < 2; ++turn) {
            Tensor x(Number::I8, {1, 28, 28, 1});
            for (int i = 0; i < 784; ++i) x.as<signed char>()[i] = static_cast<signed char>(i % 28 > 9 && i % 28 < 18 + turn && dice() % 7 ? 127 : -128);
            std::vector<Tensor> values;
            answersOf(*digits, x, &values);
            in[turn].resize(400), out[turn].resize(32);
            numbersAt(*digits, stages[4].views[0], values[static_cast<size_t>(dense.enters)], 0, 1, 400, in[turn].data());
            numbersAt(*digits, dense.views[0], values[static_cast<size_t>(dense.views[0].at)], 0, 1, 32, out[turn].data());
        }
        const double step = digits->graph.ports[static_cast<size_t>(dense.views[0].at)].scale.empty() ? 0.0 : static_cast<double>(digits->graph.ports[static_cast<size_t>(dense.views[0].at)].scale[0]);
        for (size_t row = 0; row < 32 && w.size() == 12800; ++row) {
            if (out[0][row] <= 0.0 || out[1][row] <= 0.0) continue;  // (what a ReLU has cut off cannot be compared)
            double sum = 0.0;
            for (size_t k = 0; k < 400; ++k) sum += w[row * 400 + k] * (in[1][k] - in[0][k]);
            worst = std::max(worst, std::fabs(sum - (out[1][row] - out[0][row]))), ++compared;
        }
        if (compared < 5 || step <= 0.0 || worst > 1.01 * step) bad += say(" the weights of the digits' dense layer: %d compared, off by %.3g with steps of %.3g;", compared, worst, step);
        told += say("%d of 8 bits within %.2f steps; ", compared, step > 0.0 ? worst / step : 0.0);
    }
    // Of a program that runs: nothing is kept until somebody looks.
    {
        Runner r("digits");
        r.go(0.5);
        const auto all = r.l.computer(r.at("PI1"))->program().minds();
        if (all.size() != 1) return result(false, "The lab shows what goes on in a network", say("%zu networks instead of one", all.size()));
        Mind&           m    = *all[0];
        const long long runs = m.runs;
        const bool      bare = m.values.empty();
        m.look(), r.go(0.4);
        double sum = 0.0;
        if (m.stages.size() == 7 && !m.values.empty()) {
            double p[10] = {};
            numbersAt(*m.net, m.stages[6].views[0], m.values[static_cast<size_t>(m.stages[6].views[0].at)], 0, 1, 10, p);
            for (const double x : p) sum += x;
            if (p[3] < 0.9) bad += say(" the last layer gives a 3 only %.0f %%;", 100.0 * p[3]);
        }
        size_t kept = 0;
        for (const Tensor& t : m.values) kept += t ? 1 : 0;
        if (m.name != "digits.tflite" || runs < 1 || m.runs <= runs || !bare || std::fabs(sum - 1.0) > 0.03 || kept != 7) bad += say(" of the running program: '%s', %lld and %lld runs, %d, %zu tensors kept, together %.3f;", m.name.c_str(), runs, m.runs, bare, kept, sum);
        told += say("of a running one %zu tensors are kept once somebody looks", kept);
    }
    result(bad.empty(), "The lab shows what goes on in a network", bad.empty() ? told : bad);
}

// ---- The ready circuits with cameras and networks --------------------------------------------------------------------------------------------
constexpr const char *kSevenDrawn = "k70 -180,-300 180,-300 -20,320", *kFiveDrawn = "k70 170,-300 -130,-300 -150,-40 40,-70 170,40 170,200 40,310 -150,280",
                     *kNoughtDrawn = "k60 0,-310 -150,-200 -180,0 -150,200 0,310 150,200 180,0 150,-200 0,-310";
void testReaders() {
    std::string bad, told;
    for (const char* key : {"digits", "camdigits"}) {
        Runner      r(key);
        const char* board = key[0] == 'd' ? "PI1" : "ESP1";
        const auto  last  = [&] {  // what it has printed last
            std::string s = r.printed(board);
            while (!s.empty() && s.back() == '\n') s.pop_back();
            return s.substr(s.rfind('\n') + 1);
        };
        r.go(1.0);
        std::string all = last();
        if (all.compare(0, 3, "3: ") != 0) bad += std::string(" ") + key + " takes the 3 for \"" + all + "\";";
        for (const char* drawing : {kSevenDrawn, kFiveDrawn, kNoughtDrawn}) {
            partOf(r.s, "CAM1").text = drawing, r.l.update(r.s), r.go(0.6);
            const char wanted = drawing == kSevenDrawn ? '7' : drawing == kFiveDrawn ? '5' : '0';
            if (last()[0] != wanted) bad += std::string(" ") + key + " takes a " + wanted + " for \"" + last() + "\";";
        }
        told += std::string(key) + ": " + all + "; ";
        // An empty sheet is no digit.
        partOf(r.s, "CAM1").text.clear(), r.l.update(r.s), r.go(0.6);
        const size_t lines = r.printed(board).size();
        const std::string empty = last();
        r.go(0.5);
        if (key[0] == 'd' ? empty != "Nothing that I know" : r.printed(board).size() != lines) bad += std::string(" ") + key + " reads an empty sheet as \"" + last() + "\";";
        // By the light of a candle the pictures are noisy, and it still sees the 3.
        partOf(r.s, "CAM1").put("lux", key[0] == 'd' ? 8.0 : 40.0), partOf(r.s, "CAM1").text = exampleNamed(key)->make().parts[static_cast<size_t>(r.at("CAM1"))].text, r.l.update(r.s), r.go(1.5);
        if (last().compare(0, 3, "3: ") != 0) bad += std::string(" ") + key + " takes the 3 in the evening for \"" + last() + "\";";
        if (!r.l.error().empty()) bad += " " + r.l.error();
        if (const ScriptError& e = r.l.computer(r.at(board))->mistake(); !e.text.empty()) bad += " " + e.text;
    }
    result(bad.empty(), "A Raspberry Pi and an ESP32-CAM read what is written before their camera", bad.empty() ? told : bad);
}
void testLearnedSine() {
    Runner r("learned");
    r.go(1.3);
    // The voltages of a whole period: what is right, what it has learned, and the op-amp's difference.
    double     wrong = 0.0, most = 0.0;
    int        n = 0, amplified = 0;
    const auto volts = [&](const char* name) { return r.l.volts(r.at(name), 0); };
    for (int k = 0; k < 500; ++k) {
        r.go(0.002);
        const double right = volts("right"), learned = volts("learned"), error = volts("error_x10");
        // The op-amp's own offset, 3 mV, comes out eleven times as large.
        if (std::fabs(error - 10.0 * (learned - right) - 0.033) > 0.01) continue;  // (one of the two voltages has just changed, the other one not yet)
        wrong += std::fabs(learned - right), most = std::max(most, std::fabs(learned - right)), ++n, ++amplified;
    }
    wrong /= n;
    const double full = 100.0 / 255.0 * 3.3;  // V: what a sine of 1 is
    result(wrong / full < 0.02 && most / full < 0.06 && wrong > 0.0 && amplified > 480 && r.l.error().empty(), "A network on an ESP32 has learned the sine",
           say("off by %.3f on average and %.3f at most; in %d of 500 looks the op-amp shows ten times the difference, and its own offset, within 10 mV", wrong / full, most / full, amplified));
}
void testWatching() {
    Runner r("watching");
    Part&  pi = partOf(r.s, "PI1");
    // Its program says what it sees, too.
    const std::string mark = "        servo.angle = ";
    const size_t      at   = pi.text.find(mark);
    if (at == std::string::npos) return result(false, "A camera and OpenCV follow the pendulum", "the program has changed");
    pi.text.insert(at, "        print(f\"{time.monotonic():.4f} {upper:.2f} {lower:.2f}\")\n");
    r.l.update(r.s), r.l.restart();
    std::vector<std::array<double, 3>> way;  // where the arms are
    for (int k = 0; k < 480; ++k) r.go(1.0 / 240.0), way.push_back({r.l.time(), r.seen("DP1", kAngle) * kDegrees, r.seen("DP1", kAngle2) * kDegrees});
    std::istringstream said(r.printed("PI1"));
    double             t = 0.0, upper = 0.0, lower = 0.0, worst = 0.0, sum = 0.0;
    int                pictures = 0, good = 0;
    for (std::string line; std::getline(said, line);) {
        std::istringstream numbers(line);
        if (!(numbers >> t >> upper >> lower)) continue;  // (libcamera says something, too)
        // The picture was taken up to a tenth of a second before.
        double best = 1e9;
        for (const auto& w : way)
            if (w[0] < t && w[0] > t - 0.1) best = std::min(best, std::max(std::fabs(std::remainder(w[1] - upper, 360.0)), std::fabs(std::remainder(w[2] - lower, 360.0))));
        if (best < 1e8) ++pictures, worst = std::max(worst, best), sum += best, good += best < 3.0;
    }
    result(pictures > 35 && good > 0.95 * pictures && r.l.error().empty(), "A camera and OpenCV follow the pendulum",
           say("%d pictures in 2 s: both angles within %.1f degrees on average, %.1f at worst", pictures, pictures ? sum / pictures : 0.0, worst));
}

}  // namespace
