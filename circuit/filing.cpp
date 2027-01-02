// =============================================================================
//  circuit/filing.cpp  -  files, as programs see them: open(), os, io and json
// =============================================================================
//  What was put beside a program lies on its computer, and so does what the program
//  itself writes: on the card of a Raspberry Pi, in the flash of a Pico. That stays
//  there when the program is started again, until the circuit begins anew.
// =============================================================================
#include "air.hpp"
#include "linux.hpp"
#include "machine.hpp"
#include "modules.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <set>

namespace ckt {

bool isFile(const Value* v) { return v && v->is(Sort::Gadget) && static_cast<Gadget*>(v->o)->thing == Thing::File; }

namespace {

Did needs(Call& c, const std::string& what) { return c.raise("TypeError", what); }
// The other half of a built-in function is in a library: a function there answers.
Did asks(Call& c, const std::string& module, const char* function, std::vector<Value> with) {
    const std::pair<bool, std::string> key{false, "\1" + module + "." + function};
    auto known = c.m.texts.find(key);
    if (known == c.m.texts.end()) {
        ScriptError error;
        const int   code = compileAsk(module, function, static_cast<int>(with.size()), c.m, error);
        if (code < 0) return c.raise("RuntimeError", error.text);
        known = c.m.texts.emplace(key, code).first;
    }
    c.m.wanted.gen  = Value::of(static_cast<Object*>(c.m.make<Func>(known->second)));
    c.m.wanted.sent = c.m.list(std::move(with), Sort::Tuple);
    return Did::Run;
}

// ---- What lies on the computer ----------------------------------------------------------------------------------------------
// On a small board "./log.txt" and "/log.txt" are the same. A Raspberry Pi has a whole tree, and its programs are at home in
// /home/pi: what lies there keeps the name that it has there ("log.txt", "data/a.csv"), everything else its whole path
// ("/tmp/a.txt"). So a program that knows nothing of the tree finds what was put beside it, as it always has.
const std::pair<const char*, const char*> kSame[] = {{"/bin", "/usr/bin"}, {"/sbin", "/usr/sbin"}, {"/lib", "/usr/lib"}, {"/var/run", "/run"},
                                                     {"/proc/device-tree", "/sys/firmware/devicetree/base"}};  // one folder under two names
bool within(const std::string& name, const char* folder) {
    const size_t n = std::strlen(folder);
    return name.compare(0, n, folder) == 0 && (name.size() == n || name[n] == '/');
}
std::string plainName(const Machine& m, std::string s) {
    if (m.language != Language::Python) {
        const bool inside = s.empty() || s[0] != '/';
        for (const char* const front : {"./", "/home/pi/", "/flash/"})
            if (s.compare(0, std::strlen(front), front) == 0) s.erase(0, std::strlen(front));
        if (inside && !m.where.empty()) s = s.empty() || s == "." ? m.where : m.where + "/" + s;  // (os.chdir)
        if (s.size() > 1 && s[0] == '/') s.erase(0, 1);
        while (s.size() > 1 && s.back() == '/') s.pop_back();
        if (const size_t up = s.find(".."); up == std::string::npos || (up > 0 && s[up - 1] != '/')) return s;
        std::vector<std::string> parts;
        for (size_t at = 0; at <= s.size();) {
            const size_t      end = std::min(s.find('/', at), s.size());
            const std::string one = s.substr(at, end - at);
            if (one == ".." && !parts.empty()) parts.pop_back();
            else if (one != ".." && one != "." && !one.empty()) parts.push_back(one);
            at = end + 1;
        }
        std::string all = s[0] == '/' ? "/" : "";
        for (size_t k = 0; k < parts.size(); ++k) all += (k > 0 ? "/" : "") + parts[k];
        return all;
    }
    // (Nearly always it is the plain name of something at home already.)
    if (m.where.empty() && !s.empty() && s[0] != '/' && s[0] != '.' && s.back() != '/' && s.find("/.") == std::string::npos && s.find("//") == std::string::npos) return s;
    const std::string from = !s.empty() && s[0] == '/' ? std::string() : m.where.empty() ? std::string("/home/pi") : m.where[0] == '/' ? m.where : "/home/pi/" + m.where;
    const std::string path = from + "/" + s;
    std::vector<std::string> parts;
    for (size_t at = 0; at <= path.size();) {
        const size_t      end = std::min(path.find('/', at), path.size());
        const std::string one = path.substr(at, end - at);
        if (one == "..") {
            if (!parts.empty()) parts.pop_back();
        } else if (one != "." && !one.empty()) parts.push_back(one);
        at = end + 1;
    }
    std::string all;
    for (const std::string& p : parts) all += "/" + p;
    if (all.empty()) return "/";
    for (const auto& same : kSame)
        if (within(all, same.first)) all.replace(0, std::strlen(same.first), same.second);
    if (within(all, "/proc/self")) all.replace(6, 4, std::to_string(m.pid ? m.pid : 1289));
    if ((all == "/boot/firmware/config.txt" || all == "/boot/config.txt") && m.disk && m.files.find("config.txt")) return "config.txt";
    if (all == "/boot/config.txt" || all == "/boot/cmdline.txt") all.insert(5, "/firmware");
    if (all == "/home/pi") return "";
    return all.compare(0, 9, "/home/pi/") == 0 ? all.substr(9) : all;
}
std::string pathOf(const std::string& name) { return name.empty() ? "/home/pi" : name[0] == '/' ? name : "/home/pi/" + name; }  // the whole path of a plain name on a Raspberry Pi
// A folder that is another card, or something in it: _cards knows what is there.
bool mounted(const Machine& m, const std::string& name) {
    return std::any_of(m.mounts.begin(), m.mounts.end(), [&](const std::string& at) { return name.compare(0, at.size(), at) == 0 && (name.size() == at.size() || name[at.size()] == '/'); });
}
// ---- A Raspberry Pi's tree ---------------------------------------------------------------------------------------------------
// The folders that its system has whatever is in them, the devices that are files only by name, and what Linux tells in files
// that are none.
const char* const kFolders[] = {"/boot", "/boot/firmware", "/dev", "/dev/shm", "/etc", "/etc/systemd", "/etc/systemd/system", "/home", "/home/pi", "/media", "/media/pi", "/mnt", "/opt", "/proc",
                                "/root", "/run", "/run/user", "/run/user/1000", "/srv", "/sys", "/sys/bus", "/sys/bus/w1", "/sys/bus/w1/devices", "/sys/class", "/sys/class/net",
                                "/sys/class/net/eth0", "/sys/class/net/lo", "/sys/class/net/wlan0", "/sys/class/thermal", "/sys/class/thermal/thermal_zone0", "/sys/devices",
                                "/sys/devices/system", "/sys/devices/system/cpu", "/sys/devices/system/cpu/cpu0", "/sys/devices/system/cpu/cpu0/cpufreq", "/sys/firmware",
                                "/sys/firmware/devicetree", "/sys/firmware/devicetree/base", "/tmp", "/usr", "/usr/bin", "/usr/lib", "/usr/lib/systemd", "/usr/lib/systemd/system",
                                "/usr/local", "/usr/local/bin", "/usr/sbin", "/usr/share", "/var", "/var/lib", "/var/log", "/var/spool", "/var/spool/cron", "/var/spool/cron/crontabs", "/var/tmp"};
const char* const kNodes[]   = {"/dev/console", "/dev/full", "/dev/gpiochip0", "/dev/gpiomem", "/dev/i2c-1", "/dev/mmcblk0", "/dev/mmcblk0p1", "/dev/mmcblk0p2", "/dev/null", "/dev/ptmx",
                                "/dev/random", "/dev/serial0", "/dev/spidev0.0", "/dev/spidev0.1", "/dev/stderr", "/dev/stdin", "/dev/stdout", "/dev/tty", "/dev/tty1", "/dev/ttyAMA0", "/dev/ttyS0",
                                "/dev/urandom", "/dev/zero"};
enum class Tells { Temp, Zone, Model, Serial, Kind, Cpu, Host, Load, Up, Mem, Release, Version, Cmdline, Mounts, Debian, Issue, Motd, Hosts, Users, Groups, Clock, Tab, Image, Shells, Config, Boot,
                   EthAddress, EthState, WlanAddress, WlanState, LoAddress, LoState, Freq, Fastest, Slowest, Governor, Cores, Names, Kernel, Sort, Shadow, Sudoers, Swaps, Stat };
const struct {
    const char* path;
    Tells       what;
} kTells[] = {{"/sys/class/thermal/thermal_zone0/temp", Tells::Temp}, {"/sys/class/thermal/thermal_zone0/type", Tells::Zone}, {"/sys/firmware/devicetree/base/model", Tells::Model},
              {"/sys/firmware/devicetree/base/serial-number", Tells::Serial}, {"/sys/firmware/devicetree/base/compatible", Tells::Kind}, {"/proc/cpuinfo", Tells::Cpu}, {"/etc/hostname", Tells::Host},
              {"/proc/loadavg", Tells::Load}, {"/proc/uptime", Tells::Up}, {"/proc/meminfo", Tells::Mem}, {"/etc/os-release", Tells::Release}, {"/usr/lib/os-release", Tells::Release},
              {"/proc/version", Tells::Version}, {"/proc/cmdline", Tells::Cmdline}, {"/proc/mounts", Tells::Mounts}, {"/etc/debian_version", Tells::Debian}, {"/etc/issue", Tells::Issue},
              {"/etc/motd", Tells::Motd}, {"/etc/hosts", Tells::Hosts}, {"/etc/passwd", Tells::Users}, {"/etc/group", Tells::Groups}, {"/etc/timezone", Tells::Clock}, {"/etc/fstab", Tells::Tab},
              {"/etc/resolv.conf", Tells::Names}, {"/proc/sys/kernel/osrelease", Tells::Kernel}, {"/proc/sys/kernel/hostname", Tells::Host}, {"/proc/sys/kernel/ostype", Tells::Sort},
              {"/etc/rpi-issue", Tells::Image}, {"/etc/shells", Tells::Shells}, {"/etc/shadow", Tells::Shadow}, {"/etc/sudoers", Tells::Sudoers}, {"/proc/swaps", Tells::Swaps}, {"/proc/stat", Tells::Stat}, {"/boot/firmware/config.txt", Tells::Config}, {"/boot/firmware/cmdline.txt", Tells::Boot},
              {"/sys/class/net/eth0/address", Tells::EthAddress}, {"/sys/class/net/eth0/operstate", Tells::EthState}, {"/sys/class/net/wlan0/address", Tells::WlanAddress},
              {"/sys/class/net/wlan0/operstate", Tells::WlanState}, {"/sys/class/net/lo/address", Tells::LoAddress}, {"/sys/class/net/lo/operstate", Tells::LoState},
              {"/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", Tells::Freq}, {"/sys/devices/system/cpu/cpu0/cpufreq/scaling_max_freq", Tells::Fastest},
              {"/sys/devices/system/cpu/cpu0/cpufreq/scaling_min_freq", Tells::Slowest}, {"/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor", Tells::Governor},
              {"/sys/devices/system/cpu/online", Tells::Cores}, {"/sys/devices/system/cpu/present", Tells::Cores}};
std::string tells(const Machine& m, Tells what) {
    const std::string board = m.pace.board;
    const bool        five = board == "PI5", zero = board == "PIZERO";
    const double      t    = m.fibers.empty() ? 0.0 : m.fibers.front()->clock;
    const std::string model = five ? "Raspberry Pi 5 Model B Rev 1.0" : zero ? "Raspberry Pi Zero 2 W Rev 1.0" : "Raspberry Pi 4 Model B Rev 1.4";
    const char* const kernel = five ? "6.12.47+rpt-rpi-2712" : "6.12.47+rpt-rpi-v8";
    Air* const        air    = m.pins.air();
    switch (what) {
        case Tells::Temp: return std::to_string(static_cast<int>(48200.0 + 1500.0 * std::sin(0.21 * t) + 400.0 * std::sin(1.7 * t))) + "\n";
        case Tells::Zone: return "cpu-thermal\n";
        case Tells::Model: return model + '\0';
        case Tells::Serial: return std::string("10000000c1c0a5ed") + '\0';
        case Tells::Kind: return std::string(five ? "raspberrypi,5-model-b" : zero ? "raspberrypi,model-zero-2-w" : "raspberrypi,4-model-b") + '\0' + (five ? "brcm,bcm2712" : zero ? "brcm,bcm2837" : "brcm,bcm2711") + '\0';
        case Tells::Cpu: {
            std::string all;
            const char* const features = five ? "fp asimd evtstrm aes pmull sha1 sha2 crc32 atomics fphp asimdhp cpuid asimdrdm lrcpc dcpop asimddp" : "fp asimd evtstrm crc32 cpuid";
            for (int k = 0; k < 4; ++k)
                all += "processor\t: " + std::to_string(k) + "\nBogoMIPS\t: " + (zero ? "38.40" : "108.00") + "\nFeatures\t: " + features + "\nCPU implementer\t: 0x41\nCPU architecture: 8\nCPU variant\t: " +
                       (five ? "0x4" : "0x0") + "\nCPU part\t: " + (five ? "0xd0b" : zero ? "0xd03" : "0xd08") + "\nCPU revision\t: " + (five ? "1" : zero ? "4" : "3") + "\n\n";
            return all + "Revision\t: " + (five ? "c04170" : zero ? "902120" : "c03114") + "\nSerial\t\t: 10000000c1c0a5ed\nModel\t\t: " + model + "\n";
        }
        case Tells::Host: return "raspberrypi\n";
        case Tells::Load: {
            int runs = 0, all = 0, last = 1289;
            if (m.system)
                for (const System::Seen& p : m.system->seen()) ++all, runs += p.busy, last = std::max(last, p.pid);
            char b[64] = "0.12 0.08 0.05";
            if (m.system) std::snprintf(b, sizeof b, "%.2f %.2f %.2f", m.system->load(0), m.system->load(1), m.system->load(2));
            return std::string(b) + " " + std::to_string(std::max(1, runs)) + "/" + std::to_string(m.system ? 206 + all : 214) + " " + std::to_string(last) + "\n";
        }
        case Tells::Up: {
            const long long k   = std::llround(100.0 * (m.system ? m.system->up(t) : 61.0 + t));  // (it had been on for a minute)
            const auto      two = [](long long n) { return std::to_string(n / 100) + (n % 100 < 10 ? ".0" : ".") + std::to_string(n % 100); };
            return two(k) + " " + two(4 * k - k / 3) + "\n";
        }
        case Tells::Mem: {
            const long long all = five ? 4137984 : zero ? 425984 : 3885056;
            return "MemTotal:       " + std::to_string(all) + " kB\nMemFree:        " + std::to_string(all / 9 * 7) + " kB\nMemAvailable:   " + std::to_string(all / 9 * 8) + " kB\nBuffers:          " +
                   std::to_string(all / 90) + " kB\nCached:          " + std::to_string(all / 10) + " kB\nSwapTotal:        524284 kB\nSwapFree:         524284 kB\n";
        }
        case Tells::Release:
            return "PRETTY_NAME=\"Debian GNU/Linux 13 (trixie)\"\nNAME=\"Debian GNU/Linux\"\nVERSION_ID=\"13\"\nVERSION=\"13 (trixie)\"\nVERSION_CODENAME=trixie\nDEBIAN_VERSION_FULL=13.1\nID=debian\n"
                   "HOME_URL=\"https://www.debian.org/\"\nSUPPORT_URL=\"https://www.debian.org/support\"\nBUG_REPORT_URL=\"https://bugs.debian.org/\"\n";
        case Tells::Version: return std::string("Linux version ") + kernel + " (aarch64-linux-gnu-gcc-14 (Debian 14.2.0-19) 14.2.0, GNU ld (GNU Binutils for Debian) 2.44) #1 SMP PREEMPT Debian 1:6.12.47-1+rpt1 (2025-09-16)\n";
        case Tells::Cmdline: case Tells::Boot: return "console=serial0,115200 console=tty1 root=PARTUUID=c1c0a5ed-02 rootfstype=ext4 fsck.repair=yes rootwait quiet\n";
        case Tells::Mounts:
            return "/dev/mmcblk0p2 / ext4 rw,noatime 0 0\ndevtmpfs /dev devtmpfs rw,relatime 0 0\nproc /proc proc rw,relatime 0 0\nsysfs /sys sysfs rw,nosuid,nodev,noexec,relatime 0 0\n"
                   "tmpfs /run tmpfs rw,nosuid,nodev,mode=755 0 0\ntmpfs /tmp tmpfs rw,nosuid,nodev 0 0\n/dev/mmcblk0p1 /boot/firmware vfat rw,relatime 0 0\n";
        case Tells::Debian: return "13.1\n";
        case Tells::Issue: return "Debian GNU/Linux 13 \\n \\l\n\n";
        case Tells::Motd:
            return "\nThe programs included with the Debian GNU/Linux system are free software;\nthe exact distribution terms for each program are described in the\nindividual files in /usr/share/doc/*/copyright.\n\n"
                   "Debian GNU/Linux comes with ABSOLUTELY NO WARRANTY, to the extent\npermitted by applicable law.\n";
        case Tells::Hosts: return "127.0.0.1\tlocalhost\n::1\t\tlocalhost ip6-localhost ip6-loopback\nff02::1\t\tip6-allnodes\nff02::2\t\tip6-allrouters\n\n127.0.1.1\traspberrypi\n";
        case Tells::Users:
            return "root:x:0:0:root:/root:/bin/bash\ndaemon:x:1:1:daemon:/usr/sbin:/usr/sbin/nologin\nbin:x:2:2:bin:/bin:/usr/sbin/nologin\nsys:x:3:3:sys:/dev:/usr/sbin/nologin\n"
                   "nobody:x:65534:65534:nobody:/nonexistent:/usr/sbin/nologin\nmessagebus:x:100:107::/nonexistent:/usr/sbin/nologin\npi:x:1000:1000:,,,:/home/pi:/bin/bash\n";
        case Tells::Groups:
            return "root:x:0:\ndaemon:x:1:\nbin:x:2:\nsys:x:3:\nadm:x:4:pi\ntty:x:5:\ndisk:x:6:\ndialout:x:20:pi\ncdrom:x:24:pi\nsudo:x:27:pi\naudio:x:29:pi\nshadow:x:42:\nvideo:x:44:pi\n"
                   "plugdev:x:46:pi\nstaff:x:50:\ngames:x:60:pi\nusers:x:100:pi\nnogroup:x:65534:\ninput:x:102:pi\nrender:x:105:pi\nnetdev:x:106:pi\nmessagebus:x:107:\n"
                   "spi:x:995:pi\ni2c:x:994:pi\ngpio:x:993:pi\npi:x:1000:\n";
        case Tells::Stat: {  // hundredths of a second that its four cores have spent: a little for the system itself, and what its programs have computed
            const double    up = m.system ? m.system->up(t) : 61.0 + t;
            const long long k  = std::llround(100.0 * up), did = m.system ? std::llround(100.0 * m.system->allWork()) : 0;
            std::string     out;
            const auto      row = [&out](const std::string& name, long long of, long long more) {
                const long long idle = std::max(0LL, of - of / 50 - of / 100 - of / 200 - of / 400 - more);
                out += name + " " + std::to_string(of / 50 + more) + " 0 " + std::to_string(of / 100) + " " + std::to_string(idle) + " " + std::to_string(of / 200) + " 0 " + std::to_string(of / 400) +
                       " 0 0 0\n";
            };
            row("cpu ", 4 * k, did);
            for (int core = 0; core < 4; ++core) row("cpu" + std::to_string(core), k, did / 4);
            int last = 1289;
            if (m.system)
                for (const System::Seen& p : m.system->seen()) last = std::max(last, p.pid);
            return out + "intr " + std::to_string(211 * k) + "\nctxt " + std::to_string(388 * k) + "\nbtime " + std::to_string(kNoon + std::llround(t - up)) + "\nprocesses " +
                   std::to_string(last) + "\nprocs_running 1\nprocs_blocked 0\nsoftirq " + std::to_string(97 * k) + "\n";
        }
        case Tells::Swaps: return "Filename\t\t\t\tType\t\tSize\t\tUsed\t\tPriority\n/var/swap                               file\t\t524284\t\t0\t\t-2\n";
        case Tells::Shadow:  // (nobody has a password here: the lab asks for none)
            return "root:*:20362:0:99999:7:::\ndaemon:*:20362:0:99999:7:::\nbin:*:20362:0:99999:7:::\nsys:*:20362:0:99999:7:::\nnobody:*:20362:0:99999:7:::\nmessagebus:!:20362::::::\n"
                   "pi:!:20454:0:99999:7:::\n";
        case Tells::Sudoers:
            return "#\n# This file MUST be edited with the 'visudo' command as root.\n#\nDefaults\tenv_reset\nDefaults\tmail_badpass\n"
                   "Defaults\tsecure_path=\"/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin\"\n\n# User privilege specification\nroot\tALL=(ALL:ALL) ALL\n\n"
                   "# Allow members of group sudo to execute any command\n%sudo\tALL=(ALL:ALL) ALL\n\n@includedir /etc/sudoers.d\n";
        case Tells::Clock: return "Etc/UTC\n";
        case Tells::Tab: return "proc            /proc           proc    defaults          0       0\nPARTUUID=c1c0a5ed-01  /boot/firmware  vfat    defaults          0       2\nPARTUUID=c1c0a5ed-02  /               ext4    defaults,noatime  0       1\n";
        case Tells::Image: return "Raspberry Pi reference 2025-10-01\n";
        case Tells::Shells: return "# /etc/shells: valid login shells\n/bin/sh\n/usr/bin/sh\n/bin/bash\n/usr/bin/bash\n/bin/rbash\n/usr/bin/rbash\n/usr/bin/dash\n";
        case Tells::Config:
            return "# For more options and information see\n# http://rptl.io/configtxt\n# Some settings may impact device functionality. See link above for details\n\n"
                   "# Uncomment some or all of these to enable the optional hardware interfaces\ndtparam=i2c_arm=on\n#dtparam=i2s=on\ndtparam=spi=on\n\n# Enable audio (loads snd_bcm2835)\ndtparam=audio=on\n\n"
                   "# Automatically load overlays for detected cameras\ncamera_auto_detect=1\n\n# Automatically load overlays for detected DSI displays\ndisplay_auto_detect=1\n\n"
                   "# Enable DRM VC4 V3D driver\ndtoverlay=vc4-kms-v3d\nmax_framebuffers=2\n\n# Run in 64-bit mode\narm_64bit=1\n\n[all]\nenable_uart=1\n";
        case Tells::EthAddress: return "d8:3a:dd:c1:c0:a5\n";
        case Tells::EthState: return "down\n";
        case Tells::WlanAddress: return (air ? macText(air->macOf(m.pins.station())) : "d8:3a:dd:c1:c0:a6") + "\n";
        case Tells::WlanState: return air && air->station(m.pins.station()).is.link == Air::Link::On ? "up\n" : "down\n";
        case Tells::LoAddress: return "00:00:00:00:00:00\n";
        case Tells::LoState: return "unknown\n";
        case Tells::Freq: case Tells::Fastest: return five ? "2400000\n" : zero ? "1000000\n" : "1800000\n";
        case Tells::Slowest: return five ? "1500000\n" : "600000\n";
        case Tells::Governor: return "ondemand\n";
        case Tells::Cores: return "0-3\n";
        case Tells::Kernel: return std::string(kernel) + "\n";
        case Tells::Sort: return "Linux\n";
        case Tells::Names: {  // whom it asks for the address behind a name: the router of its network, as long as it is in one
            const Air::Station* const net = air && air->station(m.pins.station()).is.link == Air::Link::On ? air->find(air->station(m.pins.station()).is.cell) : nullptr;
            return std::string("# Generated by NetworkManager\n") + (net ? "nameserver " + addressText(net->base + static_cast<Address>(net->mine)) + "\n" : "");
        }
    }
    return "";
}
// A Raspberry Pi Zero 2 W has no socket for a network cable, so the system tells nothing of one.
bool onBoard(const Machine& m, const char* path) { return std::strncmp(path, "/sys/class/net/eth0", 19) != 0 || std::strcmp(m.pace.board, "PIZERO") != 0; }
bool isNode(const std::string& path) {
    return path.compare(0, 5, "/dev/") == 0 && std::any_of(std::begin(kNodes), std::end(kNodes), [&](const char* p) { return path == p; });
}
// What Linux tells of a Raspberry Pi in files that are none.
bool special(const Machine& m, const std::string& path, std::string& text) {
    if (m.language != Language::Python || path.size() < 5 || path[0] != '/') return false;
    for (const auto& k : kTells)
        if (path == k.path && onBoard(m, k.path)) return text = tells(m, k.what), true;
    for (const size_t n : {size_t{9}, size_t{10}})  // /usr/bin/ls, /usr/sbin/ifconfig: each command lies where Raspberry Pi OS keeps it
        if (path.compare(0, n, n == 9 ? "/usr/bin/" : "/usr/sbin/") == 0 && linuxCommand(path.substr(n)) && linuxSbin(path.substr(n)) == (n == 10))
            return text = "#!/bin/lab\n# " + path.substr(n) + ": one of the commands of the lab's own Linux. It is no program that another computer could run.\n", true;
    if (path.compare(0, 6, "/proc/") != 0 || !m.system || !std::isdigit(static_cast<unsigned char>(path[6]))) return false;
    const size_t slash = path.find('/', 6);
    if (slash == std::string::npos) return false;
    const int         pid  = std::atoi(path.c_str() + 6);
    const std::string what = path.substr(slash + 1);
    for (const System::Seen& p : m.system->seen()) {  // one of those that run
        if (p.pid != pid) continue;
        std::string name = p.argv.empty() ? "" : p.argv[0].substr(p.argv[0].rfind('/') + 1);
        if (!name.empty() && name[0] == '-') name.erase(0, 1);
        if (!name.empty() && name[0] == '[') name = name.substr(1, name.size() - 2);
        name = name.substr(0, 15);
        const std::string n = std::to_string(pid), user = p.root ? "0" : "1000";
        if (what == "comm") return text = name + "\n", true;
        if (what == "cmdline") {
            for (const std::string& a : p.argv) text += a + '\0';
            return true;
        }
        if (what == "status")
            return text = "Name:\t" + name + "\nUmask:\t0022\nState:\t" + (p.stopped ? "T (stopped)" : p.busy ? "R (running)" : "S (sleeping)") + "\nTgid:\t" + n + "\nPid:\t" + n + "\nPPid:\t" + std::to_string(p.parent) + "\nUid:\t" +
                          user + "\t" + user + "\t" + user + "\t" + user + "\nGid:\t" + user + "\t" + user + "\t" + user + "\t" + user + "\nThreads:\t" + std::to_string(p.threads) + "\n", true;
        return false;
    }
    return false;
}
bool isTask(const Machine& m, const std::string& path) {  // "/proc/1289": a folder while that program runs
    if (path.compare(0, 6, "/proc/") != 0 || !m.system || path.size() < 7 || path.find_first_not_of("0123456789", 6) != std::string::npos) return false;
    const int  pid = std::atoi(path.c_str() + 6);
    const auto all = m.system->seen();
    return std::any_of(all.begin(), all.end(), [&](const System::Seen& p) { return p.pid == pid; });
}
// May this program change what lies there? On a Raspberry Pi everything but a few places belongs to root, and /proc and /sys to nobody.
bool mine(const std::string& name) {
    if (name.empty() || name[0] != '/') return true;
    for (const char* const p : {"/tmp", "/var/tmp", "/dev/shm", "/run/user/1000", "/media/pi"})
        if (within(name, p)) return true;
    return false;
}
bool owns(const Machine& m, const std::string& name) {
    if (m.language != Language::Python || name.empty() || name[0] != '/') return true;
    if (within(name, "/proc") || within(name, "/sys")) return false;
    return m.asRoot || mine(name);
}
// The rights of what lies under a plain name, as Linux counts them: those that chmod has given it, or the usual ones.
int rightsOf(const Machine& m, const std::string& name, bool folder) {
    if (const auto k = m.disk->modes.find(name); k != m.disk->modes.end()) return k->second;
    if (m.language == Language::Python && name.empty()) return 0700;  // (/home/pi, as adduser has made it since Debian 12)
    if (m.language != Language::Python || name.empty() || name[0] != '/') return folder ? 0755 : 0644;
    if (name == "/tmp" || name == "/var/tmp" || name == "/dev/shm") return 01777;
    if (name == "/root" || name == "/run/user/1000") return 0700;
    if (name == "/var/spool/cron/crontabs") return 01730;  // (the tables are for the crontab command alone)
    if (name == "/etc/shadow" || name == "/etc/sudoers") return name[5] == 'h' ? 0640 : 0440;  // (only root reads these)
    if (within(name, "/proc") || within(name, "/sys")) return folder ? 0555 : 0444;
    if (folder) return 0755;
    if (within(name, "/usr/bin") || within(name, "/usr/sbin") || within(name, "/usr/local/bin")) return 0755;
    if (within(name, "/dev")) return name == "/dev/null" || name == "/dev/zero" || name == "/dev/full" || name == "/dev/random" || name == "/dev/urandom" || name == "/dev/tty" || name == "/dev/ptmx" ? 0666 : 0660;
    return 0644;
}
bool mayRead(const Machine& m, const std::string& name, bool folder) {
    if (m.language != Language::Python || m.asRoot) return true;
    if (within(name, "/root") || within(name, "/var/spool/cron/crontabs")) return false;
    return (rightsOf(m, name, folder) & (mine(name) ? 0400 : 0004)) != 0;  // (so /etc/shadow is not for pi)
}
bool mayWrite(const Machine& m, const std::string& name) {
    if (!owns(m, name)) return false;
    return m.language != Language::Python || m.asRoot || (rightsOf(m, name, false) & 0200) != 0;
}
// When it was last written, in seconds of the circuit's time: what the system came with is older than that.
double timeOf(const Machine& m, const std::string& name) {
    if (const auto k = m.disk->times.find(name); k != m.disk->times.end()) return k->second;
    if (name.empty() || name[0] != '/') return -3600.0;
    return within(name, "/proc") || within(name, "/sys") || within(name, "/dev") || within(name, "/run") || within(name, "/tmp") ? -61.0 : -7992000.0;  // (since it started; 1 October 2025)
}
const char* const kWire = "/sys/bus/w1/devices";
bool onWire(const Machine& m, const std::string& path) { return m.language == Language::Python && path.compare(0, std::strlen(kWire), kWire) == 0; }  // (that needs a talk with who hangs there)
const std::string* lies(const Machine& m, const std::string& name) {
    if (const auto k = m.disk->written.find(name); k != m.disk->written.end()) return k->second.get();
    if (m.disk->gone.count(name)) return nullptr;
    return m.files.find(name);
}
std::vector<std::string> names(const Machine& m) {
    std::set<std::string> all;
    for (const auto& f : m.files.all())
        if (!m.disk->gone.count(f.first)) all.insert(f.first);
    for (const auto& f : m.disk->written) all.insert(f.first);
    return {all.begin(), all.end()};
}
// An OSError with its number: as a small board it has only that.
Did fails(Call& c, const char* cls, int number, const std::string& text) {
    const bool little = c.m.language == Language::MicroPython;
    c.m.blame(little ? "OSError" : cls, "");
    static_cast<Instance*>(c.m.thrown_.o)->attrs.back().second = c.m.list(little ? std::vector<Value>{Value::of(number)} : std::vector<Value>{Value::of(number), c.m.str(text)}, Sort::Tuple);
    return Did::Raise;
}
Did missing(Call& c, const std::string& name) { return fails(c, "FileNotFoundError", 2, "No such file or directory: " + c.m.repr(c.m.str(name))); }
Did full(Call& c) { return fails(c, "OSError", 28, "No space left on device"); }
Did denied(Call& c, const std::string& name) { return fails(c, "PermissionError", 13, "Permission denied: " + c.m.repr(c.m.str(name))); }

// What it costs: a card in a Raspberry Pi; flash memory that is written block by block.
struct Speed {
    double open, read, write;  // s; s for a byte
};
Speed speedOf(const Machine& m) { return m.language == Language::MicroPython ? Speed{1.5e-3, 3e-7, 8e-6} : Speed{1.5e-4, 2e-8, 3e-8}; }

// ---- An open file --------------------------------------------------------------------------------------------------------------
OpenFile* fileOf(Call& c) {
    OpenFile& f = *static_cast<OpenFile*>(c.self.o);
    return f.open ? &f : (c.raise("ValueError", c.m.language == Language::MicroPython ? "" : "I/O operation on closed file."), nullptr);
}
Did cannot(Call& c, const char* what) { return c.m.language == Language::MicroPython ? fails(c, "OSError", 9, "") : c.raise("UnsupportedOperation", what); }
// The end of so many characters from there on.
size_t after(const std::string& s, size_t at, long long n, bool binary) {
    if (n < 0 || (binary && static_cast<size_t>(n) >= s.size() - std::min(at, s.size()))) return s.size();
    if (binary) return at + static_cast<size_t>(n);
    for (; n > 0 && at < s.size(); --n)
        do ++at;
        while (at < s.size() && (static_cast<unsigned char>(s[at]) & 0xC0) == 0x80);
    return std::min(at, s.size());
}
bool readable(const std::string& s, size_t& wrong) {  // is it UTF-8?
    for (size_t i = 0; i < s.size();) {
        const unsigned char b = static_cast<unsigned char>(s[i]);
        const size_t        n = b < 0x80 ? 1 : b >= 0xC2 && b < 0xE0 ? 2 : b >= 0xE0 && b < 0xF0 ? 3 : b >= 0xF0 && b < 0xF5 ? 4 : 0;
        bool                good = n > 0 && i + n <= s.size();
        for (size_t k = 1; good && k < n; ++k) good = (static_cast<unsigned char>(s[i + k]) & 0xC0) == 0x80;
        if (!good) return wrong = i, false;
        i += n;
    }
    return true;
}
Did give(Call& c, OpenFile& f, size_t to) {
    const std::string part = f.text().substr(std::min(f.at, f.text().size()), to - std::min(f.at, to));
    size_t            wrong = 0;
    if (!f.binary && !readable(part, wrong))
        return c.raise("UnicodeDecodeError", c.m.language == Language::MicroPython ? "" : "'utf-8' codec can't decode byte 0x" + std::string(1, "0123456789abcdef"[static_cast<unsigned char>(part[wrong]) >> 4]) + "0123456789abcdef"[part[wrong] & 15] + " in position " + std::to_string(wrong) + ": invalid start byte");
    f.at = to;
    c.f.clock += speedOf(c.m).read * static_cast<double>(part.size());
    c.m.toil(part.size());
    return c.give(f.binary ? c.m.data(part) : c.m.str(part));
}
size_t lineEnd(const OpenFile& f) {
    const size_t k = f.text().find('\n', std::min(f.at, f.text().size()));
    return k == std::string::npos ? f.text().size() : k + 1;
}
bool canRead(Call& c, const OpenFile& f) { return f.reads || (cannot(c, f.binary ? "read" : "not readable"), false); }

Did fRead(Call& c) {
    OpenFile* const f = fileOf(c);
    if (!f || !canRead(c, *f)) return Did::Raise;
    const Value* const n = c.get(0, "size");
    return give(c, *f, after(f->text(), f->at, n && n->whole() ? n->i : -1, f->binary));
}
Did fReadLine(Call& c) {
    OpenFile* const f = fileOf(c);
    return f && canRead(c, *f) ? give(c, *f, lineEnd(*f)) : Did::Raise;
}
Did fReadLines(Call& c) {
    std::vector<Value> all;
    OpenFile* const    f = fileOf(c);
    if (!f || !canRead(c, *f)) return Did::Raise;
    while (f->at < f->text().size()) {
        if (give(c, *f, lineEnd(*f)) == Did::Raise) return Did::Raise;
        all.push_back(c.out);
    }
    return c.give(c.m.list(std::move(all)));
}
Did fReadInto(Call& c) {
    OpenFile* const f = fileOf(c);
    if (!f || !canRead(c, *f)) return Did::Raise;
    if (c.n < 1 || !c.pos[0].is(Sort::Bytes) || !static_cast<Bytes*>(c.pos[0].o)->open) return needs(c, "readinto() needs a bytearray");
    Bytes&       b = *static_cast<Bytes*>(c.pos[0].o);
    const size_t n = std::min(b.size(), f->text().size() - std::min(f->at, f->text().size()));
    std::copy_n(f->text().begin() + static_cast<std::ptrdiff_t>(std::min(f->at, f->text().size())), n, b.data());
    f->at += n;
    c.f.clock += speedOf(c.m).read * static_cast<double>(n);
    return c.give(Value::of(static_cast<long long>(n)));
}
Did put(Call& c, OpenFile& f, const Value& v) {
    if (!f.writes) return cannot(c, f.binary ? "write" : "not writable");
    if (f.binary ? !v.is(Sort::Bytes) : !v.is(Sort::Str))
        return needs(c, f.binary ? std::string("a bytes-like object is required, not '") + c.m.typeName(v) + "'" : std::string("write() argument must be str, not ") + c.m.typeName(v));
    const std::string s = f.binary ? static_cast<Bytes*>(v.o)->text() : static_cast<Str*>(v.o)->s;
    if (!f.named && !f.plain.empty()) {  // a device: what is written there is gone ("/dev/null")
        if (f.plain == "/dev/full") return full(c);
        long long gone = static_cast<long long>(s.size());
        if (!f.binary) c.m.length(v, gone);
        return c.give(Value::of(gone));
    }
    std::string&      t = *f.own;
    if (f.adds) f.at = t.size();
    const size_t end = f.at + s.size(), more = end > t.size() ? end - t.size() : 0;
    if (more > 0) c.m.hold(more);
    if (f.named && c.m.disk->bytes() + c.m.files.bytes() + more > c.m.disk->room) return full(c);
    if (f.at > t.size()) t.resize(f.at, '\0');
    t.replace(f.at, std::min(s.size(), t.size() - f.at), s);
    f.at = end;
    if (f.named) c.f.clock += speedOf(c.m).write * static_cast<double>(s.size()), ++c.m.disk->changes, c.m.disk->times[f.plain] = c.f.clock;
    long long n = static_cast<long long>(s.size());
    if (!f.binary) c.m.length(v, n);
    return c.give(Value::of(n));
}
Did fWrite(Call& c) {
    OpenFile* const f = fileOf(c);
    return !f ? Did::Raise : c.n < 1 ? needs(c, "write() needs something to write") : put(c, *f, c.pos[0]);
}
Did fWriteLines(Call& c) {
    OpenFile* const    f = fileOf(c);
    std::vector<Value> all;
    if (!f || (c.n > 0 && !c.m.iterate(c.pos[0], all))) return Did::Raise;
    for (const Value& v : all)
        if (put(c, *f, v) == Did::Raise) return Did::Raise;
    return c.nothing();
}
Did fSeek(Call& c) {
    OpenFile* const f = fileOf(c);
    if (!f) return Did::Raise;
    const long long to = c.whole(0, "offset", 0), from = c.whole(1, "whence", 0), at = to + (from == 1 ? static_cast<long long>(f->at) : from == 2 ? static_cast<long long>(f->text().size()) : 0);
    if (at < 0) return c.raise("ValueError", "negative seek position " + std::to_string(at));
    f->at = static_cast<size_t>(at);
    return c.give(Value::of(at));
}
Did fTell(Call& c) {
    OpenFile* const f = fileOf(c);
    return f ? c.give(Value::of(static_cast<long long>(f->at))) : Did::Raise;
}
Did fTruncate(Call& c) {
    OpenFile* const f = fileOf(c);
    if (!f) return Did::Raise;
    if (!f->writes) return cannot(c, "truncate");
    f->own->resize(std::min(f->own->size(), static_cast<size_t>(std::max(0ll, c.whole(0, "size", static_cast<long long>(f->at))))));
    return c.give(Value::of(static_cast<long long>(f->own->size())));
}
Did fValue(Call& c) {  // of a StringIO or a BytesIO
    OpenFile* const f = fileOf(c);
    if (!f) return Did::Raise;
    return c.give(f->binary ? c.m.data(f->text()) : c.m.str(f->text()));
}
Did fFlush(Call& c) { return fileOf(c) ? c.nothing() : Did::Raise; }
Did fClose(Call& c) {
    OpenFile& f = *static_cast<OpenFile*>(c.self.o);
    if (f.open && f.named && f.writes) c.f.clock += speedOf(c.m).open;
    f.open = false, f.own.reset(), f.put.reset();
    return c.nothing();
}
Did fEnter(Call& c) { return fileOf(c) ? c.give(c.self) : Did::Raise; }
Did fLeave(Call& c) { return fClose(c) == Did::Raise ? Did::Raise : c.give(Value::of(false)); }

const struct {
    const char* name;
    NativeFn    fn;
} kFile[] = {{"read", fRead}, {"readline", fReadLine}, {"readlines", fReadLines}, {"readinto", fReadInto}, {"write", fWrite}, {"writelines", fWriteLines}, {"seek", fSeek}, {"tell", fTell},
             {"truncate", fTruncate}, {"getvalue", fValue}, {"flush", fFlush}, {"close", fClose}, {"__enter__", fEnter}, {"__exit__", fLeave}};

template <bool binary>
Did inMemory(Call& c) {  // io.StringIO, io.BytesIO
    OpenFile& f = *c.m.make<OpenFile>(binary ? "_io.BytesIO" : "_io.StringIO");
    c.out       = Value::of(static_cast<Object*>(&f));
    f.binary = binary, f.reads = f.writes = true;
    f.own    = std::make_shared<std::string>();
    if (const Value* v = c.get(0, "initial_value"); v && !v->isNone()) {
        if (binary ? !v->is(Sort::Bytes) : !v->is(Sort::Str)) return needs(c, binary ? "BytesIO() needs bytes" : "StringIO() needs a text");
        *f.own = binary ? static_cast<Bytes*>(v->o)->text() : static_cast<Str*>(v->o)->s;
        c.m.hold(f.own->size());
    }
    return Did::Done;
}

// ---- os ---------------------------------------------------------------------------------------------------------------------------
bool nameIn(Call& c, int k, std::string& name) {
    if (c.n <= k || !c.pos[k].is(Sort::Str)) return needs(c, "the name of a file is needed"), false;
    return name = plainName(c.m, static_cast<Str*>(c.pos[k].o)->s), true;
}
bool isFolder(const Machine& m, const std::string& name) {
    if (name.empty() || name == "." || name == "/" || name == "/home/pi" || m.disk->folders.count(name)) return true;
    if (name[0] == '/' && m.language == Language::Python && (std::any_of(std::begin(kFolders), std::end(kFolders), [&](const char* p) { return name == p && onBoard(m, p); }) || isTask(m, name))) return true;
    for (const std::string& n : names(m))
        if (n.size() > name.size() && n[name.size()] == '/' && n.compare(0, name.size(), name) == 0) return true;
    return false;
}
bool isFixed(const Machine& m, const std::string& name) {  // a folder that the system has, whatever a program does
    return name.empty() || name == "/" || std::any_of(std::begin(kFolders), std::end(kFolders), [&](const char* p) { return name == p && onBoard(m, p); }) || isTask(m, name);
}
// What is there under a plain name: 0 nothing, 1 a file, 2 a folder, 3 a device, 4 something that Linux tells
int kindOf(const Machine& m, const std::string& name) {
    if (lies(m, name)) return 1;
    if (isFolder(m, name)) return 2;
    std::string told;
    return m.language != Language::Python ? 0 : isNode(name) ? 3 : special(m, name, told) ? 4 : 0;
}
// What a folder of a Raspberry Pi has in it.
std::set<std::string> insideOf(const Machine& m, const std::string& of) {
    std::set<std::string> found;
    const std::string     front = of == "/" ? "/" : pathOf(of) + "/";
    const auto            one   = [&](const std::string& path) {  // something that lies in it, or deeper
        if (path.size() > front.size() && path.compare(0, front.size(), front) == 0) found.insert(path.substr(front.size(), path.find('/', front.size()) - front.size()));
    };
    for (const std::string& n : names(m)) one(pathOf(n));
    for (const std::string& n : m.disk->folders) one(pathOf(n));
    for (const std::string& n : m.mounts) one(pathOf(n));
    if (within(front, "/home/pi")) return found;  // (nothing of the system is in there)
    for (const char* const p : kFolders)
        if (onBoard(m, p)) one(p);
    for (const char* const p : kNodes) one(p);
    for (const auto& k : kTells)
        if (onBoard(m, k.path)) one(k.path);
    for (const auto& same : kSame) one(same.first);
    if (front == "/usr/bin/" || front == "/usr/sbin/")
        for (const std::string& n : linuxCommands())
            if (linuxSbin(n) == (front.size() == 10)) found.insert(n);
    if (front == "/proc/" && m.system) {
        found.insert("self");
        for (const System::Seen& p : m.system->seen()) found.insert(std::to_string(p.pid));
    }
    if (isTask(m, of)) found = {"cmdline", "comm", "status"};
    return found;
}
Did oList(Call& c) {
    std::string of = c.m.where;
    if (c.n > 0 && !nameIn(c, 0, of)) return Did::Raise;
    if (mounted(c.m, of)) return asks(c, "_cards", "listdir", {c.m.str(of)});
    if (onWire(c.m, of)) return asks(c, "_sysfs", "listed", {c.m.str(of)});
    const bool pi = c.m.language == Language::Python;
    if (!isFolder(c.m, of)) return pi && kindOf(c.m, of) ? fails(c, "NotADirectoryError", 20, "Not a directory: " + c.m.repr(c.m.str(of))) : missing(c, of);
    if (pi && !mayRead(c.m, of, true)) return denied(c, of);
    std::set<std::string> found;
    if (pi) found = insideOf(c.m, of);
    else {
        const std::string front = of.empty() || of == "." || of == "/" || of == "/home/pi" ? "" : of + "/";
        for (const std::string& n : names(c.m))
            if (n.compare(0, front.size(), front) == 0 && n[0] != '/') found.insert(n.substr(front.size(), n.find('/', front.size()) - front.size()));
        for (const std::string& n : c.m.disk->folders)
            if (n.compare(0, front.size(), front) == 0 && n.find('/', front.size()) == std::string::npos) found.insert(n.substr(front.size()));
        if (front.empty())
            for (const std::string& n : c.m.mounts) found.insert(n.substr(0, n.find('/')));
    }
    std::vector<Value> v;
    for (const std::string& n : found) v.push_back(c.m.str(n));
    return c.give(c.m.list(std::move(v)));
}
// A folder's own time is that of the last coming or going in it.
void stirs(Machine& m, const std::string& name, double at) {
    if (m.language != Language::Python) return;
    const size_t cut = name.rfind('/');
    m.disk->times[cut == std::string::npos ? std::string() : cut == 0 ? std::string("/") : name.substr(0, cut)] = at;
}
// What chmod and the clock know of a name goes with it to another one.
void moveFacts(Disk& d, const std::string& from, const std::string& to) {
    if (const auto k = d.modes.find(from); k != d.modes.end()) d.modes[to] = k->second, d.modes.erase(from);
    else d.modes.erase(to);
    if (const auto k = d.times.find(from); k != d.times.end()) d.times[to] = k->second, d.times.erase(from);
    else d.times.erase(to);
}
Did oRemove(Call& c) {
    std::string name;
    if (!nameIn(c, 0, name)) return Did::Raise;
    if (mounted(c.m, name)) return asks(c, "_cards", "remove", {c.m.str(name)});
    if (!lies(c.m, name)) {
        const int kind = c.m.language == Language::Python ? kindOf(c.m, name) : 0;
        if (kind == 2) return fails(c, "IsADirectoryError", 21, "Is a directory: " + c.m.repr(c.m.str(name)));
        if (kind > 2) return c.m.asRoot ? fails(c, "PermissionError", 1, "Operation not permitted: " + c.m.repr(c.m.str(name))) : denied(c, name);
        return missing(c, name);
    }
    if (!owns(c.m, name)) return denied(c, name);
    c.m.disk->written.erase(name), c.m.disk->modes.erase(name), c.m.disk->times.erase(name), ++c.m.disk->changes;
    if (c.m.files.find(name)) c.m.disk->gone.insert(name);
    return stirs(c.m, name, c.f.clock), c.nothing();
}
Did oRename(Call& c) {
    std::string from, to;
    if (!nameIn(c, 0, from) || !nameIn(c, 1, to)) return Did::Raise;
    if (mounted(c.m, from) || mounted(c.m, to)) return asks(c, "_cards", "rename", {c.m.str(from), c.m.str(to)});
    Disk&                    d   = *c.m.disk;
    const bool               pi  = c.m.language == Language::Python;
    const std::string* const was = lies(c.m, from);
    if (!was && !(pi && isFolder(c.m, from))) return missing(c, from);
    if (!owns(c.m, from) || !owns(c.m, to)) return denied(c, owns(c.m, from) ? to : from);
    if (was) {
        if (pi && isFolder(c.m, to)) return fails(c, "IsADirectoryError", 21, "Is a directory: " + c.m.repr(c.m.str(from)) + " -> " + c.m.repr(c.m.str(to)));
        if (from == to) return c.nothing();
        auto copy = std::make_shared<std::string>(*was);
        d.written.erase(from), ++d.changes;
        if (c.m.files.find(from)) d.gone.insert(from);
        d.written[to] = std::move(copy), d.gone.erase(to);
        moveFacts(d, from, to), stirs(c.m, from, c.f.clock), stirs(c.m, to, c.f.clock);
        return c.nothing();
    }
    // A folder of a Raspberry Pi: everything in it goes along.
    if (isFixed(c.m, from)) return c.m.asRoot ? fails(c, "OSError", 16, "Device or resource busy: " + c.m.repr(c.m.str(from))) : denied(c, from);
    if (lies(c.m, to)) return fails(c, "NotADirectoryError", 20, "Not a directory: " + c.m.repr(c.m.str(from)) + " -> " + c.m.repr(c.m.str(to)));
    if (within(to, from.c_str())) return from == to ? c.nothing() : fails(c, "OSError", 22, "Invalid argument: " + c.m.repr(c.m.str(from)) + " -> " + c.m.repr(c.m.str(to)));
    if (isFolder(c.m, to) && (isFixed(c.m, to) || !insideOf(c.m, to).empty())) return fails(c, "OSError", 39, "Directory not empty: " + c.m.repr(c.m.str(from)) + " -> " + c.m.repr(c.m.str(to)));
    const std::string                                front = from + "/";
    std::vector<std::pair<std::string, std::string>> moved;
    for (const std::string& n : names(c.m))
        if (n.compare(0, front.size(), front) == 0) moved.emplace_back(n, to + n.substr(from.size()));
    for (const auto& one : moved) {
        auto copy = std::make_shared<std::string>(*lies(c.m, one.first));
        d.written.erase(one.first);
        if (c.m.files.find(one.first)) d.gone.insert(one.first);
        d.written[one.second] = std::move(copy), d.gone.erase(one.second);
        moveFacts(d, one.first, one.second);
    }
    std::set<std::string> folders;
    for (const std::string& n : d.folders) folders.insert(n == from ? to : n.compare(0, front.size(), front) == 0 ? to + n.substr(from.size()) : n);
    folders.insert(to);
    d.folders = std::move(folders), moveFacts(d, from, to), ++d.changes;
    return stirs(c.m, from, c.f.clock), stirs(c.m, to, c.f.clock), c.nothing();
}
Did oRemoveFolder(Call& c) {
    std::string name;
    if (!nameIn(c, 0, name)) return Did::Raise;
    if (mounted(c.m, name)) return asks(c, "_cards", "rmdir", {c.m.str(name)});
    const bool pi = c.m.language == Language::Python;
    if (!isFolder(c.m, name)) return pi && kindOf(c.m, name) ? fails(c, "NotADirectoryError", 20, "Not a directory: " + c.m.repr(c.m.str(name))) : missing(c, name);
    if (pi && !owns(c.m, name)) return denied(c, name);
    if (pi && isFixed(c.m, name)) return c.m.asRoot ? fails(c, "OSError", 16, "Device or resource busy: " + c.m.repr(c.m.str(name))) : denied(c, name);
    const auto inside = [&](const std::string& n) { return n.size() > name.size() && n[name.size()] == '/' && n.compare(0, name.size(), name) == 0; };
    const auto all    = names(c.m);
    if (std::any_of(all.begin(), all.end(), inside) || std::any_of(c.m.disk->folders.begin(), c.m.disk->folders.end(), inside)) return fails(c, "OSError", 39, "Directory not empty: " + c.m.repr(c.m.str(name)));
    return c.m.disk->folders.erase(name), c.m.disk->modes.erase(name), c.m.disk->times.erase(name), stirs(c.m, name, c.f.clock), c.nothing();
}
template <bool deep>
Did oMake(Call& c) {  // os.mkdir(), and os.makedirs(), which makes those around it too
    std::string name;
    if (!nameIn(c, 0, name)) return Did::Raise;
    if (mounted(c.m, name)) return asks(c, "_cards", "mkdir", {c.m.str(name)});
    const bool pi = c.m.language == Language::Python;
    if (isFolder(c.m, name) ? !c.yes(-1, "exist_ok", false) : pi && kindOf(c.m, name) != 0) return fails(c, "FileExistsError", 17, "File exists: " + c.m.repr(c.m.str(name)));
    if (pi && !owns(c.m, name)) return denied(c, name);
    if (const size_t up = name.rfind('/'); pi && !deep && up != std::string::npos && up > 0 && !isFolder(c.m, name.substr(0, up))) return missing(c, name);
    const bool masked = pi && c.m.keptBack != 022;  // (umask: new folders with other rights than the usual ones)
    for (size_t at = name.find('/', 1); at != std::string::npos; at = name.find('/', at + 1))
        if (!isFolder(c.m, name.substr(0, at))) {  // (those around it)
            c.m.disk->folders.insert(name.substr(0, at)), c.m.disk->times[name.substr(0, at)] = c.f.clock, stirs(c.m, name.substr(0, at), c.f.clock);
            if (masked) c.m.disk->modes[name.substr(0, at)] = (0777 & ~c.m.keptBack) | 0300;  // (the one that makes them can always go on into them)
        }
    if (!isFolder(c.m, name)) {
        c.m.disk->folders.insert(name), c.m.disk->times[name] = c.f.clock, stirs(c.m, name, c.f.clock);
        if (masked) c.m.disk->modes[name] = 0777 & ~c.m.keptBack;
    }
    return c.nothing();
}
unsigned numberOf(const std::string& name) {  // a number of its own for each (its "inode")
    unsigned h = 2166136261u;
    for (const char ch : name) h = (h ^ static_cast<unsigned char>(ch)) * 16777619u;
    return 1000 + h % 900000;
}
Did oStat(Call& c) {
    std::string name;
    if (!nameIn(c, 0, name)) return Did::Raise;
    if (mounted(c.m, name)) return asks(c, "_cards", "stat", {c.m.str(name)});
    const bool         pi = c.m.language == Language::Python;
    std::string        told;
    const std::string* s  = lies(c.m, name);
    if (!s && pi && !isFolder(c.m, name) && special(c.m, name, told)) s = &told;
    const bool node = !s && pi && isNode(name);
    if (!s && !node && !isFolder(c.m, name)) return missing(c, name);
    std::vector<Value> v(10, Value::of(0));
    v[0] = Value::of(s ? 0x8000 : 0x4000), v[6] = Value::of(s ? static_cast<long long>(s->size()) : 0ll);
    if (!pi) return c.give(c.m.list(std::move(v), Sort::Tuple));
    // A Raspberry Pi: what Linux knows of it, in the order of os.stat_result.
    const bool   folder = !s && !node;
    const double when   = c.m.epoch + timeOf(c.m, name);
    v[0] = Value::of((s ? 0100000 : !node ? 0040000 : name.compare(0, 11, "/dev/mmcblk") == 0 ? 0060000 : 0020000) | rightsOf(c.m, name, folder));
    v[1] = Value::of(static_cast<long long>(numberOf(name))), v[2] = Value::of(45826), v[3] = Value::of(1);
    if (folder) {  // (as many names as it has: its own, "." in itself, and ".." in each folder that lies in it)
        int               held = 2;
        const std::string front = name.empty() ? std::string() : name == "/" ? name : name + "/";
        for (const std::string& n : insideOf(c.m, name)) held += isFolder(c.m, front + n) ? 1 : 0;
        v[3] = Value::of(held);
    }
    v[4] = v[5] = Value::of(mine(name) && name != "/tmp" && name != "/var/tmp" && name != "/dev/shm" && name != "/media/pi" ? 1000 : 0);  // (open to all, and root's)
    if (folder) v[6] = Value::of(4096);
    v[7] = v[8] = v[9] = Value::of(when);
    return asks(c, "_os", "_stat", {c.m.list(std::move(v), Sort::Tuple)});
}
Did oUmask(Call& c) {  // umask(rights): what this program makes from now on is not given these; gives what it was before
    const int was = c.m.keptBack;
    c.m.keptBack  = static_cast<int>(c.whole(0, "mask", 022) & 0777);
    return c.give(Value::of(was));
}
Did oChmod(Call& c) {
    std::string name;
    if (!nameIn(c, 0, name)) return Did::Raise;
    const int kind = kindOf(c.m, name);
    if (kind == 0) return missing(c, name);
    if (kind > 2 || !owns(c.m, name)) return fails(c, "PermissionError", 1, "Operation not permitted: " + c.m.repr(c.m.str(name)));
    c.m.disk->modes[name] = static_cast<int>(c.whole(1, "mode", 0644) & 07777), ++c.m.disk->changes;
    return c.nothing();
}
Did oUtime(Call& c) {  // os.utime(path, (atime, mtime)): when it was last written; without times: now
    std::string name;
    if (!nameIn(c, 0, name)) return Did::Raise;
    const int kind = kindOf(c.m, name);
    if (kind == 0) return missing(c, name);
    if (kind > 2 || !owns(c.m, name)) return denied(c, name);
    double at = c.f.clock;
    if (const Value* const v = c.get(1, "times"); v && (v->is(Sort::Tuple) || v->is(Sort::List)) && static_cast<List*>(v->o)->v.size() == 2) {
        const Value& w = static_cast<List*>(v->o)->v[1];
        if (w.t == Value::tFloat || w.t == Value::tInt) at = (w.t == Value::tFloat ? w.f : static_cast<double>(w.i)) - c.m.epoch;
    }
    c.m.disk->times[name] = at, ++c.m.disk->changes;
    return c.nothing();
}
Did oAccess(Call& c) {  // os.access(path, mode): 0 is it there, 4 may it be read, 2 written, 1 run
    std::string name;
    if (!nameIn(c, 0, name)) return Did::Raise;
    const int       kind = kindOf(c.m, name);
    const long long how  = c.whole(1, "mode", 0);
    if (kind == 0) return c.give(Value::of(false));
    const int rights = rightsOf(c.m, name, kind == 2);
    bool      can    = true;
    if (how & 4) can = can && mayRead(c.m, name, kind == 2);
    if (how & 2) can = can && (kind == 3 ? c.m.asRoot || (rights & 0002) != 0 : kind == 2 ? owns(c.m, name) : mayWrite(c.m, name));
    if (how & 1) can = can && (kind == 2 || (rights & (c.m.asRoot ? 0111 : mine(name) ? 0100 : 0001)) != 0);
    return c.give(Value::of(can));
}
Did oWhere(Call& c) {
    const std::string& s = c.m.where;
    if (c.m.language == Language::MicroPython) return c.give(c.m.str("/" + s));
    return c.give(c.m.str(s.empty() ? "/home/pi" : s[0] == '/' ? s : "/home/pi/" + s));
}
Did oChange(Call& c) {  // os.chdir()
    std::string name;
    if (!nameIn(c, 0, name)) return Did::Raise;
    if (mounted(c.m, name)) return asks(c, "_cards", "chdir", {c.m.str(name)});
    if (!isFolder(c.m, name)) return missing(c, name);
    const bool home = name.empty() || name == "." || name == "/home/pi" || (name == "/" && c.m.language == Language::MicroPython);
    return c.m.where = home ? "" : name, c.nothing();
}
Did oSystem(Call& c) { return c.n < 1 ? needs(c, "system() needs a command") : asks(c, "_shell", "system", {c.pos[0]}); }
Did pSize(Call& c) {
    std::string name, told;
    if (!nameIn(c, 0, name)) return Did::Raise;
    const std::string* s = lies(c.m, name);
    if (!s && c.m.language == Language::Python && isFolder(c.m, name)) return c.give(Value::of(4096));
    if (!s && special(c.m, name, told)) s = &told;
    return s ? c.give(Value::of(static_cast<long long>(s->size()))) : missing(c, name);
}
template <int what>
Did pIs(Call& c) {  // 0: anything, 1: a file, 2: a folder
    std::string name, text;
    if (!nameIn(c, 0, name)) return Did::Raise;
    if (onWire(c.m, name)) return asks(c, "_sysfs", "there", {c.m.str(name), Value::of(what)});
    const bool folder = isFolder(c.m, name);
    return c.give(Value::of((what != 2 && !folder && (lies(c.m, name) || special(c.m, name, text))) || (what != 1 && folder) || (what == 0 && c.m.language == Language::Python && isNode(name))));
}
Did pJoin(Call& c) {
    std::string all;
    for (int k = 0; k < c.n; ++k) {
        if (!c.pos[k].is(Sort::Str)) return needs(c, "join() needs names");
        const std::string& s = static_cast<Str*>(c.pos[k].o)->s;
        if (!s.empty() && s[0] == '/') all.clear();
        if (!all.empty() && all.back() != '/') all += '/';
        all += s;
    }
    return c.give(c.m.str(all));
}
template <int what>
Did pPart(Call& c) {  // 0: basename, 1: dirname, 2: splitext, 3: abspath
    if (c.n < 1 || !c.pos[0].is(Sort::Str)) return needs(c, "the name of a file is needed");
    const std::string s    = static_cast<Str*>(c.pos[0].o)->s;
    const size_t      last = s.rfind('/'), dot = s.rfind('.');
    const bool        has  = dot != std::string::npos && dot > (last == std::string::npos ? 0 : last + 1);
    switch (what) {
        case 0: return c.give(c.m.str(last == std::string::npos ? s : s.substr(last + 1)));
        case 1: return c.give(c.m.str(last == std::string::npos ? "" : last == 0 ? "/" : s.substr(0, last)));
        case 2: return c.give(c.m.list({c.m.str(has ? s.substr(0, dot) : s), c.m.str(has ? s.substr(dot) : "")}, Sort::Tuple));
        default: {
            const std::string all = plainName(c.m, s);
            return c.give(c.m.str(!s.empty() && s[0] == '/' ? s : !all.empty() && all[0] == '/' ? all : "/home/pi/" + all));
        }
    }
}

// ---- json -----------------------------------------------------------------------------------------------------------------------------
struct Parser {
    Machine&           m;
    const std::string& s;
    size_t             at = 0;
    struct Wrong {
        std::string what;
        size_t      at;
    };
    void blanks() {
        while (at < s.size() && (s[at] == ' ' || s[at] == '\n' || s[at] == '\r' || s[at] == '\t')) ++at;
    }
    void letter(std::string& to, unsigned n) {
        if (n < 0x80) to += static_cast<char>(n);
        else if (n < 0x800) to += static_cast<char>(0xC0 | n >> 6), to += static_cast<char>(0x80 | (n & 63));
        else if (n < 0x10000) to += static_cast<char>(0xE0 | n >> 12), to += static_cast<char>(0x80 | (n >> 6 & 63)), to += static_cast<char>(0x80 | (n & 63));
        else to += static_cast<char>(0xF0 | n >> 18), to += static_cast<char>(0x80 | (n >> 12 & 63)), to += static_cast<char>(0x80 | (n >> 6 & 63)), to += static_cast<char>(0x80 | (n & 63));
    }
    unsigned four(size_t from) {
        unsigned n = 0;
        for (size_t k = from; k < from + 4; ++k) {
            const char c = k < s.size() ? s[k] : ' ';
            const int  d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) throw Wrong{"Invalid \\uXXXX escape", from};
            n = n * 16 + static_cast<unsigned>(d);
        }
        return n;
    }
    std::string text() {
        const size_t begin = at++;
        std::string  r;
        for (;; ++at) {
            if (at >= s.size()) throw Wrong{"Unterminated string starting at", begin};
            const char c = s[at];
            if (c == '"') return ++at, r;
            if (static_cast<unsigned char>(c) < 32) throw Wrong{"Invalid control character at", at};
            if (c != '\\') {
                r += c;
                continue;
            }
            const char e = ++at < s.size() ? s[at] : ' ';
            const char* const known = "\"\\/bfnrt";
            const char* const k     = std::strchr(known, e);
            if (e == 'u') {
                unsigned n = four(at + 1);
                at += 4;
                if (n >= 0xD800 && n < 0xDC00 && at + 2 < s.size() && s[at + 1] == '\\' && s[at + 2] == 'u') {
                    const unsigned low = four(at + 3);
                    if (low >= 0xDC00 && low < 0xE000) n = 0x10000 + ((n - 0xD800) << 10) + (low - 0xDC00), at += 6;
                }
                letter(r, n >= 0xD800 && n < 0xE000 ? '?' : n);
            } else if (e != '\0' && k) r += "\"\\/\b\f\n\r\t"[k - known];
            else throw Wrong{"Invalid \\escape", at - 1};
        }
    }
    Value value(int deep) {
        if (deep > 100) throw Trouble{"RecursionError", "maximum recursion depth exceeded"};
        blanks();
        const size_t from = at;
        const char   c    = at < s.size() ? s[at] : '\0';
        if (c == '"') return m.str(text());
        if (c == '[') {
            const Value held = m.list({});
            List&       l    = *static_cast<List*>(held.o);
            ++at, blanks();
            if (at < s.size() && s[at] == ']') return ++at, held;
            for (;;) {
                m.grow(l, 1);
                l.v.push_back(value(deep + 1));
                blanks();
                if (at < s.size() && s[at] == ']') return ++at, held;
                if (at >= s.size() || s[at] != ',') throw Wrong{"Expecting ',' delimiter", at};
                ++at;
            }
        }
        if (c == '{') {
            Dict* const d    = m.make<Dict>();
            const Value held = Value::of(static_cast<Object*>(d));
            ++at, blanks();
            if (at < s.size() && s[at] == '}') return ++at, held;
            for (;;) {
                blanks();
                if (at >= s.size() || s[at] != '"') throw Wrong{"Expecting property name enclosed in double quotes", at};
                const Value key = m.str(text());
                blanks();
                if (at >= s.size() || s[at] != ':') throw Wrong{"Expecting ':' delimiter", at};
                ++at;
                m.store(*d, key, value(deep + 1));
                blanks();
                if (at < s.size() && s[at] == '}') return ++at, held;
                if (at >= s.size() || s[at] != ',') throw Wrong{"Expecting ',' delimiter", at};
                ++at;
            }
        }
        const struct {
            const char* word;
            Value       v;
        } kWords[] = {{"null", Value::none()}, {"true", Value::of(true)}, {"false", Value::of(false)}, {"NaN", Value::of(std::nan(""))}, {"Infinity", Value::of(HUGE_VAL)}, {"-Infinity", Value::of(-HUGE_VAL)}};
        for (const auto& w : kWords)
            if (s.compare(at, std::strlen(w.word), w.word) == 0) return at += std::strlen(w.word), w.v;
        if (c == '-') ++at;
        const size_t digits = at;
        while (at < s.size() && s[at] >= '0' && s[at] <= '9' && !(at == digits + 1 && s[digits] == '0')) ++at;
        if (at == digits) throw Wrong{"Expecting value", from};
        bool whole = true;
        if (at + 1 < s.size() && s[at] == '.' && s[at + 1] >= '0' && s[at + 1] <= '9')
            for (whole = false, ++at; at < s.size() && s[at] >= '0' && s[at] <= '9';) ++at;
        if (at < s.size() && (s[at] == 'e' || s[at] == 'E')) {
            size_t k = at + 1;
            if (k < s.size() && (s[k] == '+' || s[k] == '-')) ++k;
            if (k < s.size() && s[k] >= '0' && s[k] <= '9')
                for (whole = false, at = k; at < s.size() && s[at] >= '0' && s[at] <= '9';) ++at;
        }
        const std::string number = s.substr(from, at - from);
        if (whole && number.size() < 19) return Value::of(static_cast<long long>(std::strtoll(number.c_str(), nullptr, 10)));
        return Value::of(m.kept(std::strtod(number.c_str(), nullptr)));
    }
};
Did parse(Call& c, const std::string& s) {
    Parser p{c.m, s};
    c.m.toil(s.size());
    c.f.clock += 40.0 * c.m.pace.instruction * static_cast<double>(s.size()) / 8.0;
    try {
        const Value v = p.value(0);
        p.blanks();
        if (p.at < s.size()) throw Parser::Wrong{"Extra data", p.at};
        return c.give(v);
    } catch (const Parser::Wrong& w) {
        if (c.m.language == Language::MicroPython) return c.raise("ValueError", "syntax error in JSON");
        const std::string before = s.substr(0, std::min(w.at, s.size()));
        const size_t      line   = before.rfind('\n');
        return c.raise("JSONDecodeError", w.what + ": line " + std::to_string(1 + std::count(before.begin(), before.end(), '\n')) + " column " + std::to_string(before.size() - (line == std::string::npos ? 0 : line + 1) + 1) + " (char " + std::to_string(w.at) + ")");
    }
}
Did jLoads(Call& c) {
    const Value* const v = c.get(0, "s");
    if (v && v->is(Sort::Str)) return parse(c, static_cast<Str*>(v->o)->s);
    if (v && v->is(Sort::Bytes)) return parse(c, static_cast<Bytes*>(v->o)->text());
    return needs(c, std::string("the JSON object must be str, bytes or bytearray, not ") + (v ? c.m.typeName(*v) : "nothing"));
}
Did jLoad(Call& c) {
    if (const Value* const fp = c.get(0, "fp"); fp && fp->is(Sort::Instance)) return asks(c, "_os", "_load", {*fp});
    if (!isFile(c.get(0, "fp"))) return needs(c, "load() needs an open file");
    c.self = *c.get(0, "fp");
    OpenFile* const f = fileOf(c);
    if (!f || !canRead(c, *f)) return Did::Raise;
    const std::string s = f->text().substr(std::min(f->at, f->text().size()));
    f->at = f->text().size();
    c.f.clock += speedOf(c.m).read * static_cast<double>(s.size());
    return parse(c, s);
}

bool isFloat(const Value& v) { return v.t == Value::tFloat || (v.t == Value::tReal && v.kind == Number::F64); }  // (np.float64 is one of Python's too, np.float32 is not)
struct Writer {
    explicit Writer(Machine& on) : m(on) {}
    Machine&    m;
    int         indent = -1;
    bool        sorted = false, ascii = true;
    std::string comma = ", ", colon = ": ", r;
    void text(const std::string& s) {
        r += '"';
        for (size_t i = 0; i < s.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if (c == '"' || c == '\\') r += '\\', r += s[i];
            else if (c == '\n') r += "\\n";
            else if (c == '\r') r += "\\r";
            else if (c == '\t') r += "\\t";
            else if (c < 32 || (c == 127 && ascii)) code(c);
            else if (c < 0x80 || !ascii) r += s[i];
            else {
                const int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
                unsigned  u = c & (0x3Fu >> n);
                for (int k = 0; k < n && i + 1 < s.size(); ++k) u = u << 6 | (static_cast<unsigned char>(s[++i]) & 63u);
                if (u >= 0x10000) code(0xD800 + ((u - 0x10000) >> 10)), code(0xDC00 + ((u - 0x10000) & 0x3FF));
                else code(u);
            }
        }
        r += '"';
    }
    void code(unsigned u) {
        r += "\\u";
        for (int k = 12; k >= 0; k -= 4) r += "0123456789abcdef"[u >> k & 15];
    }
    void row(int deep) {
        if (indent >= 0) r += '\n', r.append(static_cast<size_t>(indent * deep), ' ');
    }
    void value(const Value& v, int deep) {
        if (deep > 100) throw Trouble{"ValueError", "Circular reference detected"};
        m.toil(16);
        if (v.isNone()) r += "null";
        else if (v.t == Value::tBool) r += v.i ? "true" : "false";
        else if (isFloat(v) && !std::isfinite(v.f)) r += std::isnan(v.f) ? "NaN" : v.f > 0.0 ? "Infinity" : "-Infinity";
        else if (v.t == Value::tInt || isFloat(v)) r += m.show(v);
        else if (v.is(Sort::Str)) text(static_cast<Str*>(v.o)->s);
        else if (v.is(Sort::List) || v.is(Sort::Tuple)) {
            const std::vector<Value>& all = static_cast<List*>(v.o)->v;
            r += '[';
            for (size_t k = 0; k < all.size(); ++k) {
                if (k) r += comma;
                row(deep + 1), value(all[k], deep + 1);
            }
            if (!all.empty()) row(deep);
            r += ']';
        } else if (v.is(Sort::Dict)) {
            std::vector<std::pair<std::string, Value>> all;
            for (const auto& [k, x] : static_cast<Dict*>(v.o)->v) {
                if (!k.is(Sort::Str) && !k.isNone() && !isFloat(k) && k.t != Value::tInt && k.t != Value::tBool) throw Trouble{"TypeError", std::string("keys must be str, int, float, bool or None, not ") + m.typeName(k)};
                all.emplace_back(k.is(Sort::Str) ? static_cast<Str*>(k.o)->s : k.isNone() ? "null" : k.t == Value::tBool ? (k.i ? "true" : "false") : m.show(k), x);
            }
            if (sorted) std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            r += '{';
            for (size_t k = 0; k < all.size(); ++k) {
                if (k) r += comma;
                row(deep + 1), text(all[k].first), r += colon, value(all[k].second, deep + 1);
            }
            if (!all.empty()) row(deep);
            r += '}';
        } else {
            const std::string is = m.typeName(v);
            throw Trouble{"TypeError", "Object of type " + (is.compare(0, 6, "numpy.") == 0 ? is.substr(6) : is) + " is not JSON serializable"};
        }
    }
};
bool written(Call& c, std::string& s) {
    const Value* const v = c.get(0, "obj");
    if (!v) return needs(c, "dumps() needs a value"), false;
    Writer w(c.m);
    if (const Value* i = c.get(-1, "indent"); i && i->whole()) w.indent = static_cast<int>(std::clamp(i->i, 0ll, 40ll)), w.comma = ",";
    w.sorted = c.yes(-1, "sort_keys", false), w.ascii = c.yes(-1, "ensure_ascii", c.m.language == Language::Python);
    if (const Value* p = c.get(-1, "separators"); p && (p->is(Sort::Tuple) || p->is(Sort::List)) && static_cast<List*>(p->o)->v.size() == 2) {
        const std::vector<Value>& two = static_cast<List*>(p->o)->v;
        if (two[0].is(Sort::Str) && two[1].is(Sort::Str)) w.comma = static_cast<Str*>(two[0].o)->s, w.colon = static_cast<Str*>(two[1].o)->s;
    }
    w.value(*v, 0);
    c.f.clock += 5.0 * c.m.pace.instruction * static_cast<double>(w.r.size());
    s = std::move(w.r);
    return true;
}
Did jDumps(Call& c) {
    std::string s;
    return written(c, s) ? c.give(c.m.str(s)) : Did::Raise;
}
Did jDump(Call& c) {
    std::string        s;
    const Value* const to = c.get(1, "fp");
    if (!isFile(to) && !(to && to->is(Sort::Instance))) return needs(c, "dump() needs an open file");
    const Value fp = *to;
    if (!written(c, s)) return Did::Raise;
    if (!isFile(&fp)) return asks(c, "_os", "_dump", {fp, c.m.str(s)});
    c.self = fp;
    OpenFile* const f = fileOf(c);
    if (!f || put(c, *f, c.m.str(s)) == Did::Raise) return Did::Raise;
    return c.nothing();
}

const std::vector<Entry> kOs     = {{"listdir", oList, 0, 0}, {"remove", oRemove, 0, 0}, {"unlink", oRemove, 0, 0}, {"rename", oRename, 0, 0}, {"replace", oRename, 0, 0}, {"mkdir", oMake<false>, 0, 0}, {"makedirs", oMake<true>, 0, 0},
                                    {"rmdir", oRemoveFolder, 0, 0},
                                    {"stat", oStat, 0, 0}, {"lstat", oStat, 0, 0}, {"chmod", oChmod, 0, 0}, {"umask", oUmask, 0, 0}, {"utime", oUtime, 0, 0}, {"access", oAccess, 0, 0}, {"getcwd", oWhere, 0, 0}, {"chdir", oChange, 0, 0},
                                    {"system", oSystem, 0, 0}};
const std::vector<Entry> kOsPath = {{"exists", pIs<0>, 0, 0}, {"isfile", pIs<1>, 0, 0}, {"isdir", pIs<2>, 0, 0}, {"getsize", pSize, 0, 0}, {"join", pJoin, 0, 0}, {"basename", pPart<0>, 0, 0}, {"dirname", pPart<1>, 0, 0},
                                    {"splitext", pPart<2>, 0, 0}, {"abspath", pPart<3>, 0, 0}};
const std::vector<Entry> kIo     = {{"open", fileOpen, 0, 0}, {"StringIO", inMemory<false>, 0, 0}, {"BytesIO", inMemory<true>, 0, 0}};
const std::vector<Entry> kJson   = {{"loads", jLoads, 0, 0}, {"load", jLoad, 0, 0}, {"dumps", jDumps, 0, 0}, {"dump", jDump, 0, 0}};

}  // namespace

const std::string* fileNamed(const Machine& m, const std::string& path) { return lies(m, plainName(m, path)); }
std::string plainPath(const Machine& m, const std::string& path) { return plainName(m, path); }
const std::vector<Entry>& osEntries() { return kOs; }
const std::vector<Entry>& osPathEntries() { return kOsPath; }
const std::vector<Entry>& ioEntries() { return kIo; }
const std::vector<Entry>& jsonEntries() { return kJson; }

NativeFn fileMethod(const std::string& name) {
    for (const auto& k : kFile)
        if (name == k.name) return k.fn;
    return nullptr;
}
bool fileAttribute(Machine& m, const Gadget& g, const std::string& name, Value& out) {
    const OpenFile& f = static_cast<const OpenFile&>(g);
    if (name == "closed") return out = Value::of(!f.open), true;
    if (name == "name" && f.named) return out = m.str(f.path), true;
    if (name == "mode" && f.named) return out = m.str(f.mode), true;
    return false;
}
// The next line of a file that a loop goes over; false: there is none.
bool fileLine(Machine& m, Gadget& g, Value& out) {
    OpenFile& f = static_cast<OpenFile&>(g);
    if (!f.open) throw Trouble{"ValueError", "I/O operation on closed file."};
    if (!f.reads) throw Trouble{"UnsupportedOperation", "not readable"};
    if (f.at >= f.text().size()) return false;
    const size_t      end  = lineEnd(f);
    const std::string line = f.text().substr(f.at, end - f.at);
    f.at = end;
    return out = f.binary ? m.data(line) : m.str(line), true;
}
bool filePrint(Call& c, const Value& to, const std::string& s) {  // print(..., file=f); false: an exception
    if (!isFile(&to)) return true;
    c.self = to;
    OpenFile* const f = fileOf(c);
    return f && put(c, *f, c.m.str(s)) != Did::Raise;
}
bool specialFile(const Machine& m, const std::string& path, std::string& text) { return special(m, path, text); }

Did fileOpen(Call& c) {
    std::string        name;
    const Value* const given = c.get(0, "file");
    if (!given || !given->is(Sort::Str)) return needs(c, "open() needs the name of a file");
    name = plainName(c.m, static_cast<Str*>(given->o)->s);
    const Value* const how = c.get(1, "mode");
    OpenFile&          f   = *c.m.make<OpenFile>("_io.TextIOWrapper");
    const Value        held = Value::of(static_cast<Object*>(&f));
    f.mode = how && how->is(Sort::Str) ? static_cast<Str*>(how->o)->s : "r";
    f.path = static_cast<Str*>(given->o)->s, f.named = true;
    char way = 0;
    for (char k : f.mode) {
        if (k == 'b') f.binary = true;
        else if (k == '+') f.reads = f.writes = true;
        else if (k == 'r' || k == 'w' || k == 'a' || k == 'x') way = way ? '?' : k;
        else if (k != 't') way = '?';
    }
    if (way == 0 || way == '?') return c.raise("ValueError", "invalid mode: '" + f.mode + "'");
    if (mounted(c.m, name)) return asks(c, "_cards", "open_", {c.m.str(name), c.m.str(f.mode)});
    (way == 'r' ? f.reads : f.writes) = true;
    f.adds = way == 'a', f.plain = name;
    c.f.clock += speedOf(c.m).open;
    if (way == 'r' && onWire(c.m, name)) return asks(c, "_sysfs", "opened", {c.m.str(name), c.m.str(f.mode)});
    const bool pi = c.m.language == Language::Python;
    if (pi && isNode(name)) {  // a device: a few of them are something to a program that opens them
        const bool zero = name == "/dev/zero", chance = name == "/dev/urandom" || name == "/dev/random";
        if (!zero && !chance && name != "/dev/null" && name != "/dev/full")
            return fails(c, "OSError", 5, "Input/output error: " + c.m.repr(*given) + " (in the lab a program reaches a device like this through its library)");
        f.named = false, f.own = std::make_shared<std::string>(zero || chance ? 65536 : 0, '\0');
        if (chance)
            for (char& b : *f.own) b = static_cast<char>(static_cast<int>(c.m.random() * 256.0) & 255);
        c.m.hold(f.own->size());
        if (f.binary) f.name = "_io.BufferedReader";
        return c.give(held);
    }
    if (isFolder(c.m, name)) return fails(c, "IsADirectoryError", 21, "Is a directory: " + c.m.repr(*given));
    std::string told;
    const std::string* there = lies(c.m, name);
    if (!there && special(c.m, name, told)) there = &told;
    if (way == 'r' && !there) return missing(c, f.path);
    if (way == 'x' && there) return fails(c, "FileExistsError", 17, "File exists: " + c.m.repr(*given));
    if (const size_t up = name.rfind('/'); f.writes && !there && up != std::string::npos && up > 0 && !isFolder(c.m, name.substr(0, up))) return missing(c, f.path);
    if (pi && ((f.writes && !mayWrite(c.m, name)) || (there && f.reads && !mayRead(c.m, name, false)))) return denied(c, f.path);
    if (f.writes) {
        std::shared_ptr<std::string>& own = c.m.disk->written[name];
        if (!own) own = std::make_shared<std::string>(way == 'r' || way == 'a' ? (there ? *there : std::string()) : std::string());
        else if (way == 'w') own->clear();
        c.m.disk->gone.erase(name), ++c.m.disk->changes;
        if (way == 'w' || way == 'x' || !there) c.m.disk->times[name] = c.f.clock;  // made, or made empty
        if (!there) stirs(c.m, name, c.f.clock);
        if (!there && pi && c.m.keptBack != 022) c.m.disk->modes[name] = 0666 & ~c.m.keptBack;  // (umask: a new file with fewer rights, or more)
        f.own = own;
        if (f.adds) f.at = own->size();
    } else if (const auto k = c.m.disk->written.find(name); k != c.m.disk->written.end()) f.own = k->second;
    else if (there == &told) f.own = std::make_shared<std::string>(told);
    else f.put = c.m.files.all().at(name);
    if (f.binary) f.name = "_io.BufferedReader";
    return c.give(held);
}

}  // namespace ckt
