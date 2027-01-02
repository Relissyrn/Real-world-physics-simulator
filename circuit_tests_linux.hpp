// =============================================================================
//  circuit_tests_linux.hpp  -  checks of the Linux of a Raspberry Pi: what
//                              one sees at its terminal
// =============================================================================
//  A part of circuit_tests.cpp, whose helpers it uses. Each session here is what
//  stands in the terminal of a Raspberry Pi after somebody has worked at it: the
//  commands that were typed, and under each one what the computer answered. They
//  are written as Raspberry Pi OS (Debian 13) answers, and the lab has to answer
//  the same, letter for letter. Where the lab knowingly answers otherwise, it says
//  so in brackets in its own words, and the session holds those words.
// =============================================================================
#pragma once

#include <optional>

namespace {

// ---- A Raspberry Pi at whose terminal somebody types ------------------------------------------------------------------------------------------
// A transcript is what one sees there, as one would copy it out of a real terminal: a line that begins with "$ " is typed as soon as
// the prompt is there, and the lines after it are what the computer has to answer, letter for letter. Besides:
//     %< text    is typed while something runs: for a program that reads
//     %c %d %z   the keys Ctrl+C, Ctrl+D and Ctrl+Z
//     %w 2.5     so many seconds pass
//     %s 40 12   the terminal shows 40 columns and 12 lines from now on
//     ~          in a line of the answer stands for anything: a time, a number that is another one each time
//     ~~         alone in a line: any lines
//     \          before a line: the line is part of the answer although it begins like one of these
//     <U+2018>   the character with this number: the transcripts here are written in ASCII
// Blanks at the end of a line do not count, so that an editor that takes them away does no harm.
struct Desk {
    Sheet       s;
    Live        l;
    std::string name;          // of the computer on the sheet
    int         at    = -1;
    bool        begun = false;
    double      most  = 60.0;  // s: so long the prompt may take to come back

    // One alone. It waits at its prompt, unless it is to start its program as the lab's computers usually do.
    explicit Desk(Is board = Is::Pi4, const std::string& program = "pass\n", bool prompt = true) : name("PC1") {
        Draft d("", "");
        Part& p = d.put(board, "PC1", 0, 0);
        p.text  = program;
        if (prompt) p.put("prompt", 1.0);
        s  = d.done();
        at = s.named(name);
    }
    // One of the ready circuits, whose Raspberry Pi is called PI1. Its own program lies there as a file of this name, and is not started:
    // the computer waits at its prompt, unless it is given another program to start with.
    Desk(const char* ready, const char* as, const char* instead = "") : name("PI1") {
        if (const Example* const e = exampleNamed(ready)) s = e->make();
        at = s.named(name);
        if (at < 0) return;
        Part& p = s.parts[static_cast<size_t>(at)];
        p.files.put(as, p.text);
        p.text = *instead ? instead : "pass\n";
        if (!*instead) p.put("prompt", 1.0);
    }
    Desk& file(const std::string& called, const std::string& text) {
        if (at >= 0) s.parts[static_cast<size_t>(at)].files.put(called, text);
        return *this;
    }
    Computer* pc() {
        if (!begun) l.window(0.05), l.update(s), begun = true;
        return at < 0 ? nullptr : l.computer(at);
    }
    long long   count() { return pc()->program().printedInAll(); }
    std::string since(long long from) {  // what its console has got since then
        const std::string& all = pc()->program().printed();
        const long long    n   = count() - from;
        return n >= static_cast<long long>(all.size()) ? all : all.substr(all.size() - static_cast<size_t>(n));
    }
    void pass(double seconds) {
        for (const double end = l.time() + seconds; l.time() < end - 1e-9 && l.error().empty();) l.run(std::min(0.02, end - l.time()), kPatience);
    }
    // Where the shell's prompt begins, if the text ends with one.
    static size_t promptIn(const std::string& t) {
        if (t.size() < 2 || t.back() != ' ' || (t[t.size() - 2] != '$' && t[t.size() - 2] != '#')) return std::string::npos;
        const size_t line = t.rfind('\n') == std::string::npos ? 0 : t.rfind('\n') + 1;
        for (const char* const who : {"pi@raspberrypi:", "root@raspberrypi:"})
            if (const size_t k = t.rfind(who); k != std::string::npos && k >= line) return k;
        return std::string::npos;
    }
    bool settle() {  // until the prompt is there, or nothing runs at all: then the next line begins a shell
        for (const double end = l.time() + most; l.time() < end && l.error().empty(); pass(0.02))
            if (promptIn(pc()->program().printed()) != std::string::npos || pc()->program().over()) return true;
        return false;
    }
    // What a terminal shows of it: a carriage return goes back to the start of the line, and what comes then is written over what is there.
    static std::string onScreen(const std::string& raw) {
        std::string out;
        size_t      line = 0, to = 0;  // where the present line begins, and the place in it that is written next
        for (const char c : raw) {
            if (c == '\r') to = line;
            else if (c == '\n') out += '\n', line = to = out.size();
            else if (to < out.size()) out[to++] = c;
            else out += c, ++to;
        }
        return out;
    }
    static std::string decoded(const std::string& ascii) {  // <U+2018> becomes the character with that number
        std::string out;
        for (size_t i = 0; i < ascii.size();) {
            char*               end  = nullptr;
            const unsigned long code = ascii.compare(i, 3, "<U+") == 0 ? std::strtoul(ascii.c_str() + i + 3, &end, 16) : 0;
            if (!end || *end != '>' || end - (ascii.c_str() + i) < 7 || code > 0xFFFF) {
                out += ascii[i++];
                continue;
            }
            if (code < 0x80) out += static_cast<char>(code);
            else if (code < 0x800) out += static_cast<char>(0xC0 | (code >> 6)), out += static_cast<char>(0x80 | (code & 0x3F));
            else out += static_cast<char>(0xE0 | (code >> 12)), out += static_cast<char>(0x80 | ((code >> 6) & 0x3F)), out += static_cast<char>(0x80 | (code & 0x3F));
            i = static_cast<size_t>(end - ascii.c_str()) + 1;
        }
        return out;
    }
    static std::string trimmed(std::string line) {
        while (!line.empty() && (line.back() == ' ' || line.back() == '\t')) line.pop_back();
        return line;
    }
    static bool fits(const std::string& want, const std::string& got, size_t i = 0, size_t k = 0) {  // "~" is anything
        for (; i < want.size(); ++i, ++k) {
            if (want[i] == '~') {
                for (size_t from = k; from <= got.size(); ++from)
                    if (fits(want, got, i + 1, from)) return true;
                return false;
            }
            if (k >= got.size() || want[i] != got[k]) return false;
        }
        return k == got.size();
    }
    static bool agree(const std::vector<std::string>& want, const std::vector<std::string>& got, size_t i, size_t k, size_t& far) {  // "~~" is any lines
        far = std::max(far, k);
        if (i == want.size()) return k == got.size();
        if (want[i] == "~~") {
            for (size_t from = k; from <= got.size(); ++from)
                if (agree(want, got, i + 1, from, far)) return true;
            return false;
        }
        return k < got.size() && fits(want[i], got[k]) && agree(want, got, i + 1, k + 1, far);
    }
    static std::vector<std::string> lines(const std::string& text) {
        std::vector<std::string> all;
        for (size_t from = 0; from < text.size();) {
            const size_t end = text.find('\n', from);
            all.push_back(text.substr(from, end == std::string::npos ? std::string::npos : end - from));
            from = end == std::string::npos ? text.size() : end + 1;
        }
        return all;
    }
    // What the computer answers otherwise than the transcript says; nothing: it is as it says. (shown: all that it has answered.)
    std::string play(const std::string& transcript, std::string* shown = nullptr) {
        if (!pc()) return "there is no such computer";
        std::string              bad, asked;
        std::vector<std::string> want;
        long long                from  = 0;
        bool                     typed = false;  // there is a command that is being answered
        const auto done = [&] {
            // (What a computer's own program has said before anything was typed is taken as it is: nobody waits for a prompt there.)
            const bool  back = !typed || settle();
            std::string got  = onScreen(since(from));
            // The line is shown as it was typed: alone, or after the prompt of the shell that it has started.
            const std::string first = got.substr(0, got.find('\n'));
            const bool        after = first.size() > asked.size() && first.compare(first.size() - asked.size(), asked.size(), asked) == 0 &&
                                      promptIn(first.substr(0, first.size() - asked.size())) == 0;
            if (typed && got.size() > first.size() && (first == asked || after)) got.erase(0, first.size() + 1);
            else if (typed) bad += " '" + asked + "' was not shown as it was typed;";
            if (const size_t k = promptIn(got); k != std::string::npos) got.erase(k);
            else if (!back) bad += " after '" + asked + "' the prompt did not come back;";
            if (shown) *shown += (typed ? "$ " + asked + "\n" : std::string()) + got + (got.empty() || got.back() == '\n' ? "" : "\n");
            std::vector<std::string> answer = lines(got);
            for (std::string& a : answer) a = trimmed(a);
            size_t                         far    = 0;
            if (agree(want, answer, 0, 0, far)) return;
            bad += " '" + asked + "', line " + std::to_string(far + 1) + ": '" + (far < answer.size() ? answer[far].substr(0, 120) : std::string("(nothing more)")) + "'";
            // (which line of the transcript that was meant to be: the one at the same place, if there are no "~~" before it)
            if (far < want.size() && std::find(want.begin(), want.begin() + static_cast<std::ptrdiff_t>(far), "~~") == want.begin() + static_cast<std::ptrdiff_t>(far)) bad += " instead of '" + want[far].substr(0, 120) + "'";
            bad += ";";
        };
        for (const std::string& line : lines(decoded(transcript))) {
            if (line.compare(0, 2, "$ ") == 0) {
                done();
                if (!typed) settle();
                asked = line.substr(2), from = count(), typed = true, want.clear();
                pc()->type(asked);
                for (int k = 0; k < 100 && count() == from; ++k) pass(0.02);  // (until the shell has taken it)
            } else if (line.compare(0, 3, "%< ") == 0) pass(0.15), pc()->type(line.substr(3));
            else if (line == "%c") pass(0.15), pc()->interrupt();
            else if (line == "%d") pass(0.15), pc()->end();
            else if (line == "%z") pass(0.15), pc()->suspend();
            else if (line.compare(0, 3, "%w ") == 0) pass(std::atof(line.c_str() + 3));
            else if (line.compare(0, 3, "%s ") == 0) {  // the terminal shows so many columns and lines from now on
                char* rest = nullptr;
                const long across = std::strtol(line.c_str() + 3, &rest, 10);
                pc()->window(static_cast<int>(across), static_cast<int>(std::strtol(rest, nullptr, 10)));
            }
            else want.push_back(trimmed(line[0] == '\\' ? line.substr(1) : line));
        }
        done();
        if (!l.error().empty()) bad += " the circuit: " + l.error() + ";";
        return bad;
    }
};

// ---- What lies in the folder of some of them ------------------------------------------------------------------------------------------------
const char* const kFileSealedRe = R"_(print("(my own re.py)")
def sub(a, b, c):
    return "mine"
)_";
const char* const kFileSealedJson = R"_(def dumps(x):
    return "my json"
)_";
const char* const kFileSealedBashx = R"_(raise SystemExit("this is not the shell's own")
)_";
const char* const kFileOwnMain = R"_(from gpiozero import LED
from time import sleep
led = LED(18)
for k in range(3):
    led.toggle()
    print("step", k)
    sleep(0.2)
name = input("name? ")
print("hello", name)
)_";
const char* const kFileOwn2Main = R"_(from gpiozero import LED
from time import sleep
led = LED(18)
print("blinking")
while True:
    led.toggle()
    sleep(0.1)
)_";
const char* const kFileOwn3Main = R"_(import time
begun = time.time()
print("sleeping")
try:
    time.sleep(60)
except KeyboardInterrupt:
    print("woken after", round(time.time() - begun), "s")
print("done")
)_";
const char* const kFileOwn4Main = R"_(import subprocess
from smbus2 import SMBus

bus = SMBus(1)
count = 0
try:
    while True:
        bus.read_i2c_block_data(0x68, 0x3b, 6)   # the six bytes of the three accelerations
        count += 1
except KeyboardInterrupt:
    print("stopped after", "some" if count else "no", "readings")
# The system's driver has seen the last conversation through: both wires are up again.
print(subprocess.run(["pinctrl", "get", "2,3"], capture_output=True, text=True).stdout, end="")
print("WHO_AM_I:", hex(bus.read_byte_data(0x68, 0x75)))
)_";
const char* const kFileWebApp = R"_(from flask import Flask, request, redirect, jsonify
app = Flask(__name__)
@app.route("/")
def home():
    return "home\n"
@app.route("/old")
def old():
    return redirect("/new")
@app.route("/new")
def new():
    return "the new page\n"
@app.route("/loop")
def loop():
    return redirect("/loop")
@app.route("/echo", methods=["GET", "POST", "PUT"])
def echo():
    return jsonify(method=request.method, args=dict(request.args), form=dict(request.form), json=request.get_json(silent=True), kind=request.headers.get("Content-Type"),
                   agent=request.headers.get("User-Agent"), accept=request.headers.get("Accept"), auth=request.headers.get("Authorization"), data=request.get_data(as_text=True))
app.run(host="0.0.0.0", port=5000)
)_";

// ---- The sessions -----------------------------------------------------------------------------------------------------------------------
const char* const kSessionWords = R"_($ echo hello   world; echo "two  spaces" 'single $HOME' "double $USER"
hello world
two  spaces single $HOME double pi
$ x=5; y="a b"; echo $x ${x}th "$y" $y | cat; echo ${#y} ${y:2} ${y:0:1}
5 5th a b a b
3 b a
$ unset x; echo "[${x:-none}] [${x:+set}] [${y:+set}] [${x:=now}] [$x]"
[none] [] [set] [now] [now]
$ f=/home/pi/photo.tar.gz; echo ${f##*/} ${f%/*} ${f%.*} ${f%%.*} ${f#*.} ${f/photo/image} ${f//o/0}
photo.tar.gz /home/pi /home/pi/photo.tar /home/pi/photo tar.gz /home/pi/image.tar.gz /h0me/pi/ph0t0.tar.gz
$ s="Hello World"; echo ${s,,} ${s^^} ${s,} ${s^} ${#s}
hello world HELLO WORLD hello World Hello World 11
$ echo $((2 + 3 * 4)) $(( (2 + 3) * 4 )) $((7 / 2)) $((-7 / 2)) $((7 % 3)) $((2 ** 10)) $((0x1f)) $((017)) $((1 << 4)) $((5 > 3 && 2 > 1)) $((5 == 3 ? 10 : 20))
14 20 3 -3 1 1024 31 15 16 1 20
$ i=3; echo $((i++)) $i $((++i)) $((i += 10)) $i; ((i > 10)) && echo big; let "j = i * 2"; echo $j
3 4 5 15 15
big
30
$ echo $((1 / 0))
-bash: 1 / 0: division by 0 (error token is "0")
$ echo {1..5} {a..e} {1..10..3} {a,b}{1,2} pre{x,y}post {01..03}
1 2 3 4 5 a b c d e 1 4 7 10 a1 a2 b1 b2 prexpost preypost 01 02 03
$ echo "today is $(echo Mon)" `echo back` $(echo nested $(echo deep))
today is Mon back nested deep
$ a=(one two "three four"); echo ${a[0]} ${a[2]} ${#a[@]} "${a[@]:1}"; a+=(five); a[1]=TWO; echo "${a[*]}"; for w in "${a[@]}"; do echo "<$w>"; done
one three four 3 two three four
one TWO three four five
<one>
<TWO>
<three four>
<five>
$ for k in "${!a[@]}"; do echo -n "$k=${a[$k]};"; done; echo; unset 'a[1]'; echo ${#a[@]}
0=one;1=TWO;2=three four;3=five;
3
$ ref=HOME; echo ${!ref}; set -- p1 "p 2" p3; echo $# $1 "$2" "$*" ; shift; echo $# $1; for p in "$@"; do echo "[$p]"; done
/home/pi
3 p1 p 2 p1 p 2 p3
2 p 2
[p 2]
[p3]
$ echo ~ ~/x ~root "~" $HOME $PWD $USER $SHELL $$ $? $0
/home/pi /home/pi/x /root ~ /home/pi /home/pi pi /bin/bash 1140 0 -bash
$ echo 'it'"'"'s' "a \"quote\"" a\ b $'tab\there' "back\\slash" '\n'
it's a "quote" a b tab	here back\slash \n
$ echo -e "one\ntwo\tx" ; echo -n "no newline"; echo; printf "%s-%d-%5.2f-%x|%-4s|%04d\n" str 42 3.14159 255 ab 7
one
two	x
no newline
str-42- 3.14-ff|ab  |0007
$ printf "%s\n" a b c; printf "%d%%\n" 50; printf '%q\n' 'a b'
a
b
c
50%
a\ b
$ IFS=, read -r a1 b1 c1 <<< "x,y,z"; echo "$c1$b1$a1"; v=" padded "; echo "[$v]" [$v]
zyx
[ padded ] [ padded ]
$ touch f1.txt f2.txt g.log; echo *.txt; echo f?.txt; echo [fg]*; echo *.none; echo "*.txt"
f1.txt f2.txt
f1.txt f2.txt
f1.txt f2.txt g.log
*.none
*.txt
$ echo $UNSET_THING; echo "${UNSET_THING}"; echo ${UNSET_THING?not there}
\

-bash: UNSET_THING: not there
$ echo ${x:?}; echo $RANDOM | grep -c '^[0-9]*$'; echo ${#RANDOM}; echo $((RANDOM < 32768))
now
1
~
1
$ SECONDS=100; sleep 2.2; echo $((SECONDS == 102 || SECONDS == 103)); SECONDS=x; echo $SECONDS; x=$SECONDS; sleep 1.1; echo $((SECONDS - x))
1
0
1
$ SECONDS=0; read -s -t 1.5 v; echo "[$v] $? $((SECONDS < 3))"; read -t 0; echo $?; read -s -p "secret: " v; echo "[$v]"
%w 2.5
%< hidden
[] 142 1
1
secret: [hidden]
)_";

const char* const kSessionFlow = R"_($ if [ -f /etc/hostname ]; then echo file; elif [ -d /etc ]; then echo dir; else echo none; fi; if [ -d /nowhere ]; then echo yes; else echo no; fi
file
no
$ [ 3 -lt 5 ] && echo less; [ abc = abc ] && echo same; [ abc != abd ] && echo differ; [ -z "" ] && echo empty; [ -n "x" ] && echo full; [ 5 -ge 5 -a 2 -le 3 ] && echo both
less
same
differ
empty
full
both
$ [ -e /etc/passwd ] && [ -r /etc/passwd ] && [ ! -w /etc/passwd ] && [ ! -x /etc/passwd ] && [ -s /etc/passwd ] && echo "a file of the system"
a file of the system
$ [[ abc == a* ]] && echo glob; [[ abc =~ ^a(b)c$ ]] && echo "regex ${BASH_REMATCH[1]}"; [[ 10 -gt 9 && "a b" == "a b" ]] && echo "no splitting"; [[ -z $nothing ]] && echo unset
glob
regex b
no splitting
unset
$ [ 1 -eq one ]; echo $?; test; echo $?; [ ; echo $?
-bash: [: one: integer expression expected
2
1
-bash: [: missing `]'
2
$ for i in 1 2 3; do echo -n "$i "; done; echo; for ((i = 0; i < 3; i++)); do echo -n "[$i]"; done; echo; for f in *.nothing; do echo "$f"; done
1 2 3 
[0][1][2]
*.nothing
$ n=0; while [ $n -lt 3 ]; do n=$((n + 1)); done; echo $n; until [ $n -le 0 ]; do n=$((n - 1)); done; echo $n
3
0
$ for i in 1 2 3 4 5; do [ $i -eq 2 ] && continue; [ $i -eq 4 ] && break; echo $i; done; for a in 1 2; do for b in x y; do [ $b = y ] && continue 2; echo $a$b; done; done
1
3
1x
2x
$ case apple in a*) echo starts with a;; b*) echo b;; esac; case 42 in [0-9]) echo one digit;; [0-9][0-9]) echo two digits;; *) echo more;; esac; case x in a|b) echo ab;; *) echo other;; esac
starts with a
two digits
other
$ greet() { local who=${1:-world}; echo "hello $who"; return 3; }; greet; echo $?; greet pi; who=outside; greet > /dev/null; echo $who
hello world
3
hello pi
outside
$ function count { echo $#; }; count a "b c" d; fact() { [ $1 -le 1 ] && echo 1 || echo $(( $1 * $(fact $(($1 - 1))) )); }; fact 5; type greet | head -1; unset -f greet; greet
3
120
greet is a function
-bash: greet: command not found
$ true && echo and; false || echo or; true || echo not; false && echo not; ! false && echo negated; true; echo $?; false; echo $?
and
or
negated
0
1
$ (exit 7); echo $?; (cd /tmp; pwd); pwd; { echo grouped; echo together; } | wc -l; x=1; (x=2); echo $x; { x=3; }; echo $x
7
/tmp
/home/pi
2
1
3
$ select_none() { :; }; select_none; echo $?; nosuchcommand; echo $?; /etc/hostname; echo $?; cat /nowhere; echo $?
0
-bash: nosuchcommand: command not found
127
-bash: /etc/hostname: Permission denied
126
cat: /nowhere: No such file or directory
1
$ echo one; echo two >&2; echo three 2> /dev/null; ls /nowhere 2> err.txt; cat err.txt; ls /nowhere > all.txt 2>&1; cat all.txt; ls /nowhere &> /dev/null; echo $?
one
two
three
ls: cannot access '/nowhere': No such file or directory
ls: cannot access '/nowhere': No such file or directory
2
$ echo first > out.txt; echo second >> out.txt; cat out.txt; cat < out.txt | tr a-z A-Z; wc -l < out.txt; cat <<< "here string"; set -C; echo x > out.txt; set +C; echo again >| out.txt; cat out.txt
first
second
FIRST
SECOND
2
here string
-bash: out.txt: cannot overwrite existing file
again
$ cat << END
%< plain $HOME $((1 + 1))
%< END
> plain $HOME $((1 + 1))
> END
plain /home/pi 2
$ cat << 'END' | tr a-z A-Z
%< quoted $HOME
%< END
> quoted $HOME
> END
QUOTED $HOME
$ seq 5 | sort -r | head -3 | paste -sd+ | bc; echo a b c | tr ' ' '\n' | wc -l; false | true; echo ${PIPESTATUS[0]} ${PIPESTATUS[1]} $?; set -o pipefail; false | true; echo $?; set +o pipefail
12
3
1 0 0
1
$ x=outer; f() { local x=inner; g; }; g() { echo $x; }; f; echo $x; h() { y=global; }; h; echo $y; declare -i num=5; num+=3; echo $num; readonly c=1; c=2; echo $c
inner
outer
global
8
-bash: c: readonly variable
$ export GREETING=hi; bash -c 'echo $GREETING $PLAIN'; PLAIN=p bash -c 'echo $PLAIN'; PLAIN=q; bash -c 'echo [$PLAIN]'; env | grep -c GREETING; unset GREETING; env | grep -c GREETING
hi
p
[]
1
0
$ eval 'echo evaluated $((6 * 7))'; cmd="echo built"; $cmd up; alias ll='ls -l'; alias | grep ll; unalias ll; ll
evaluated 42
built up
alias ll='ls -l'
-bash: ll: command not found
$ echo $(( 5 > 3 )); echo $((010 + 0x10)); echo $((2#1010)); a=5 b=7; echo $((a * b)) $(( (a + b) / 2 )) $((a ** 2 + b ** 2))
1
24
10
35 6 74
$ unset u; echo a; echo ${u:?gone}; echo not this
a
-bash: u: gone
$ echo b; echo $((1/0)); echo not this
b
-bash: 1/0: division by 0 (error token is "0")
$ echo "the next line: $?"; readonly r=1; r=2 true; echo "the command counts: $?"; for r in 1 2; do echo loop; done; echo "after the loop: $?"
the next line: 1
-bash: r: readonly variable
the command counts: 0
-bash: r: readonly variable
after the loop: 1
$ (r=2; echo not this); echo "brackets: $?"; x=$(r=2; echo not this); echo "[$x] $?"; r=2 | cat; echo "a pipe: $?"; echo c; r=2; echo not this
-bash: r: readonly variable
brackets: 1
-bash: r: readonly variable
[] 1
-bash: r: readonly variable
a pipe: 0
c
-bash: r: readonly variable
$ printf 'echo a; echo $((1/0)); echo not this\necho the next line: $?\nf() {\n echo in f\n echo ${nothing:?}\n echo not this\n}\nf\necho nor this\n' > gone.sh; bash gone.sh; echo $?
a
gone.sh: line 1: 1/0: division by 0 (error token is "0")
the next line: 1
in f
gone.sh: line 5: nothing: parameter null or not set
1
$ eval 'echo $((1/0)); echo not this'; echo after eval; printf 'echo $((1/0)); echo not this\necho the next line of the file\n' > inc.sh; . inc.sh; bash -c '. ./inc.sh; echo after'
-bash: 1/0: division by 0 (error token is "0")
after eval
-bash: 1/0: division by 0 (error token is "0")
the next line of the file
./inc.sh: line 1: 1/0: division by 0 (error token is "0")
the next line of the file
after
$ (( 1/0 )); echo $?; echo $(( 1 + ))
-bash: ((: 1/0 : division by 0 (error token is "0 ")
1
-bash: 1 + : syntax error: operand expected (error token is "+ ")
$ echo $(( a b ))
-bash: a b : syntax error in expression (error token is "b ")
$ declare r=5; let r=4; (( r = 4 )); g() { local r=2; echo "local: $?"; }; g; echo ${9x}; echo not this
-bash: declare: r: readonly variable
-bash: r: readonly variable
-bash: r: readonly variable
-bash: local: r: readonly variable
local: 1
-bash: ${9x}: bad substitution
$ printf 'set -u\necho a; echo $nothing; echo not this\necho nor this\n' > u.sh; bash u.sh; echo $?; printf 'set -e\necho a; echo $((1/0)); echo not this\necho but this\n' > e.sh; bash e.sh; echo $?
a
u.sh: line 2: nothing: unbound variable
1
a
e.sh: line 2: 1/0: division by 0 (error token is "0")
but this
0
$ printf 'trap "echo \\$((1/0)); echo not this" EXIT\ncase $((1/0)) in *) echo not this;; esac\necho a > out$((1/0)).txt; echo not this\nwhile echo $((1/0)); do echo not this; done\nls out*.txt\n' > t.sh; bash t.sh; echo $?; rm -f gone.sh inc.sh u.sh e.sh t.sh
t.sh: line 2: 1/0: division by 0 (error token is "0")
t.sh: line 3: 1/0: division by 0 (error token is "0")
t.sh: line 4: 1/0: division by 0 (error token is "0")
out.txt
t.sh: line 1: 1/0: division by 0 (error token is "0")
0
)_";

const char* const kSessionRedir = R"_($ mkdir fdtest; cd fdtest; exec 3> three.txt; echo first >&3; echo second >&3; exec 3>&-; cat three.txt; echo x >&3
first
second
-bash: 3: Bad file descriptor
$ printf 'one\ntwo\nthree\n' > lines.txt; exec 4< lines.txt; read -u 4 a; read b <&4; echo "$a+$b"; cat <&4; exec 4<&-; read -u 4 c; echo $?
one+two
three
-bash: read: 4: invalid file descriptor: Bad file descriptor
1
$ echo to stderr > /dev/stderr; echo to stdout > /dev/stdout; echo err 2> /dev/null >&2; echo tty > /dev/tty; echo shown >&2 2> /dev/null
to stderr
to stdout
tty
shown
$ exec 3>&1; x=$(echo captured; echo direct >&3); echo "x=$x"; exec 3>&-
direct
x=captured
$ { echo out; echo err >&2; } 3>&1 1> both.txt 2>&1; cat both.txt; { echo a >&5; echo b; } 5> five.txt; cat five.txt
out
err
b
a
$ printf 'exec > inner.txt\necho written by the script\nexec 2>&1\nls /nowhere\necho done\n' > redir.sh; bash redir.sh; echo back at the terminal; cat inner.txt
back at the terminal
written by the script
ls: cannot access '/nowhere': No such file or directory
done
$ ( exec > sub.txt; echo in brackets ); echo outside; cat sub.txt
outside
in brackets
$ while read -u 7 line; do echo "got $line"; done 7< lines.txt; while read line <&8; do echo "again $line"; done 8< lines.txt
got one
got two
got three
again one
again two
again three
$ exec 9< lines.txt; while read -r line <&9; do n=$((n + 1)); done; echo $n lines; exec 9<&-
3 lines
$ echo bad >&6; echo $?; cat <&6; echo $?; exec 6>&-; echo $?
-bash: 6: Bad file descriptor
1
-bash: 6: Bad file descriptor
1
0
$ f() { echo in f; echo f err >&2; }; f > f.txt 2>&1; cat f.txt; f 2>&1 | sed 's/^/| /'
in f
f err
| in f
| f err
$ exec 3<> rw.txt; echo $?; ls | wc -l; echo x >&3; exec 3<&-
0
9
-bash: 3: (the lab's shell has opened this for reading only, although <> asks for both)
$ bash -c 'exec > inner2.txt; echo two; echo three >&2'; cat inner2.txt; cat < /dev/null; cat /dev/null | wc -c
three
two
0
$ exec > all.txt
$ echo hidden; ls three.txt; echo visible >&2
visible
$ exec > /dev/tty
$ echo back; cat all.txt
back
hidden
three.txt
$ echo old > keep.txt; set -C; echo new > keep.txt; echo newer >| keep.txt; cat keep.txt; set +C; echo newest > keep.txt; cat keep.txt
-bash: keep.txt: cannot overwrite existing file
newer
newest
$ printf 'exec 2>&1\necho one\nls /nowhere\necho two\n' > join.sh; bash join.sh | sed 's/^/| /'; x=$(bash join.sh); echo "${x}" | wc -l
| one
| ls: cannot access '/nowhere': No such file or directory
| two
3
$ exec > >(cat); echo $?; exec 3< <(echo from a command; echo second line); read -u 3 a; read -u 3 b; echo "$a / $b"; exec 3<&-
-bash: (the lab's shell cannot turn an output to >(commands) for good: write the commands after a | instead)
1
from a command / second line
$ printf 'exec >> log.txt 2>&1\necho started\ndate -d @0 +%%Y\nnosuchcommand\n' > svc.sh; bash svc.sh; bash svc.sh; cat log.txt
started
1970
svc.sh: line 4: nosuchcommand: command not found
started
1970
svc.sh: line 4: nosuchcommand: command not found
$ printf 'echo a\nnosuchcommand\nls /nowhere\ncd /nowhere\necho b >&7\n\nf() {\n  cat < /nofile\n}\nf\n[ 1 -eq x ]\necho $((1/0))\nexit 3\n' > err.sh; bash err.sh; echo $?
a
err.sh: line 2: nosuchcommand: command not found
ls: cannot access '/nowhere': No such file or directory
err.sh: line 4: cd: /nowhere: No such file or directory
err.sh: line 5: 7: Bad file descriptor
err.sh: line 8: /nofile: No such file or directory
err.sh: line 11: [: x: integer expression expected
err.sh: line 12: 1/0: division by 0 (error token is "0")
3
$ chmod +x err.sh; ./err.sh 2>&1 | head -3
a
./err.sh: line 2: nosuchcommand: command not found
ls: cannot access '/nowhere': No such file or directory
$ bash -c 'nosuchcommand; cd /nowhere'; bash -c $'echo ok\nreadonly r=1\nr=2\necho goes on'; echo $?
bash: line 1: nosuchcommand: command not found
bash: line 1: cd: /nowhere: No such file or directory
ok
bash: line 3: r: readonly variable
goes on
0
$ printf 'cd /nowhere 2> e.txt\ncat e.txt\n( nosuch1 )\nnosuch2 | cat\nnosuch3 2>&1 | sed "s/^/| /"\nx=$(nosuch4 2>&1); echo "$x"\nnosuch5 &\nwait\neval "nosuch6"\ny=$(\n  nosuch8\n)\necho $LINENO\n{ sleep 0.1\n  nosuch9; } &\nwait\n' > e2.sh; bash e2.sh
e2.sh: line 1: cd: /nowhere: No such file or directory
e2.sh: line 3: nosuch1: command not found
e2.sh: line 4: nosuch2: command not found
| e2.sh: line 5: nosuch3: command not found
e2.sh: line 6: nosuch4: command not found
e2.sh: line 7: nosuch5: command not found
e2.sh: line 9: nosuch6: command not found
e2.sh: line 12: nosuch8: command not found
13
e2.sh: line 15: nosuch9: command not found
$ nosuch; ( nosuch ); nosuch | cat; f() { nosuch; cd /nowhere; }; f; printf 'nosuch\n' > s.sh; . s.sh; source s.sh
-bash: nosuch: command not found
-bash: nosuch: command not found
-bash: nosuch: command not found
-bash: nosuch: command not found
-bash: cd: /nowhere: No such file or directory
-bash: nosuch: command not found
-bash: nosuch: command not found
$ bash
$ nosuch; cd /nowhere; ( nosuch ); echo $0; exit
bash: nosuch: command not found
bash: cd: /nowhere: No such file or directory
bash: nosuch: command not found
bash
exit
$ sudo bash -c 'nosuch'; printf 'trap "echo bye; nosuch7" EXIT\necho one\nexit 4\n' > t.sh; bash t.sh; echo $?; x=$(bash t.sh 2>&1); echo "[$x]"
bash: line 1: nosuch: command not found
one
bye
t.sh: line 1: nosuch7: command not found
4
[one
bye
t.sh: line 1: nosuch7: command not found]
$ printf 'exec > out.txt\ntrap "echo at the end" EXIT\necho body\n' > t2.sh; bash t2.sh; cat out.txt; printf 'trap "exit 9" EXIT\nfalse\n' > t3.sh; bash t3.sh; echo $?
body
at the end
9
$ printf 'f() { return 5; }\nf\necho $?\ntrap "echo \\$? at exit" EXIT\n(exit 3)\n' > t4.sh; bash t4.sh; echo $?; cd ..; rm -r fdtest
5
3 at exit
3
)_";

const char* const kSessionWords2 = R"_($ a="x y  z"; echo $a; echo "$a"; echo '$a'; echo "${a}"; echo ${a// /_}; echo "${a%% *}|${a#* }|${a##* }|${a% *}"; echo ${#a}
x y z
x y  z
$a
x y  z
x_y__z
x|y  z|z|x y 
6
$ set -- one "two three" four; echo "$#: $1|$2|$3"; echo "$*"; echo "$@" | wc -w; IFS=:; echo "$*"; unset IFS; echo "${@:2}"; echo "${@: -1}"; echo ${*:1:2}
3: one|two three|four
one two three four
4
one:two three:four
two three four
four
one two three
$ x=; echo "[${x:-d}] [${x-d}] [${x:+s}] [${x+s}]"; unset x; echo "[${x:-d}] [${x-d}] [${x:+s}] [${x+s}]"; echo "[${x:=new}] [$x]"
[d] [] [] [s]
[d] [d] [] []
[new] [new]
$ s=abcdef; echo ${s:1} ${s:1:2} ${s: -2} ${s:0:-1} ${s:(-3):2} "${s:10}" ${#s}; n=3; echo ${s:n} ${s:n-1:n}
bcdef bc ef abcde de  6
def cde
$ f=a.b.c.tar.gz; echo ${f%.*} ${f%%.*} ${f#*.} ${f##*.} ${f/./-} ${f//./-} ${f/#a/A} ${f/%gz/xz} ${f^} ${f^^} ${f,,}
a.b.c.tar a b.c.tar.gz gz a-b.c.tar.gz a-b-c-tar-gz A.b.c.tar.gz a.b.c.tar.xz A.b.c.tar.gz A.B.C.TAR.GZ a.b.c.tar.gz
$ v="Hello, World"; echo ${v:7:5} ${v/World/There} ${v//o/0} ${v^^} ${v,,} ${v~} ${#v}; echo ${v//[aeiou]/*} ${v//[^a-z]/}
World Hello, There Hell0, W0rld HELLO, WORLD hello, world hello, World 12
H*ll*, W*rld elloorld
$ arr=(a b c d e); echo ${arr[@]:1:3} ${arr[@]: -2} ${#arr[@]} ${!arr[@]} ${arr[-1]} ${arr[@]/b/B}; arr[7]=h; echo ${#arr[@]} ${!arr[@]}; unset 'arr[0]'; echo ${arr[@]} ${arr[0]:-none}
b c d d e 5 0 1 2 3 4 e a B c d e
6 0 1 2 3 4 7
b c d e h none
$ w=(one two three); for i in "${!w[@]}"; do printf '%s=%s ' "$i" "${w[$i]}"; done; echo; echo "${w[*]}"; IFS=-; echo "${w[*]}"; unset IFS; echo ${#w[1]} ${w[@]^}
0=one 1=two 2=three 
one two three
one-two-three
3 One Two Three
$ echo $((10 % 3)) $((10 / 3)) $((-10 / 3)) $((-10 % 3)) $((2 ** 8)) $((1 << 10)) $((0xff)) $((8#17)) $((2#1111)) $((36#z)) $((1 + 2 * 3)) $(( (1 + 2) * 3 ))
1 3 -3 -1 256 1024 255 15 15 35 7 9
$ i=5; echo $((i++ + ++i)) $i $((i--)) $((--i)) $((i *= 2)) $((i /= 3)) $((i %= 2)) $((i |= 6)) $((i &= 3)) $((i ^= 1)) $((i <<= 2)) $((i >>= 1)) $((~i)) $((!i)) $((-i))
12 7 7 5 10 3 1 7 3 2 8 4 -5 0 -4
$ echo $((3 > 2)) $((3 < 2)) $((3 >= 3)) $((3 <= 2)) $((3 == 3)) $((3 != 3)) $((1 && 0)) $((1 || 0)) $((5 & 3)) $((5 | 3)) $((5 ^ 3)) $((1 ? 2 : 3)) $((0 ? 2 : 3)) $((1, 2, 3))
1 0 1 0 1 0 0 1 1 7 6 2 3 3
$ echo {a,b,c} {1..3} {3..1} {a..e..2} {1..10..4} {01..10..3} x{1,2}y{a,b} {a,b}{,c} {} {a} {a..c}{1..2} ~+ | tr ' ' '\n' | wc -l; echo {z..w} {-2..2} {10..1..-3}
36
z y x w -2 -1 0 1 2 10 7 4 1
$ echo "a\tb" 'a\tb' $'a\tb' "a\\b" 'a\\b' "a\$b" "a\"b" 'a"b' "a'b" a\'b "\a" '\a' | cat -A
a\tb a\tb a^Ib a\b a\\b a$b a"b a"b a'b a'b \a \a$
$ printf '%s\n' "a b" c; printf '%5s|%-5s|%05d|%x|%X|%o|%c|%%|%e|%.3f|%10.2f|%+d\n' ab cd 42 255 255 8 xyz 1234.5 3.14159 2.5 7; printf '%s %s\n' a b c d e; printf '%d\n' 0x10 010 "'A"; printf '[%3d] [%-3d] [%03d]\n' 5 5 5
a b
c
   ab|cd   |00042|ff|FF|10|x|%|1.234500e+03|3.142|      2.50|+7
a b
c d
e 
16
8
65
[  5] [5  ] [005]
$ printf '%b\n' 'a\tb\nc\\d\x41\101'; printf 'no newline'; echo; printf '%q ' 'a b' "it's" 'x$y' '' 'plain' $'tab\there'; echo; printf '%(%Y)T\n' 0; printf -v out '%03d' 7; echo $out
a	b
c\dAA
no newline
a\ b it\'s x\$y '' plain $'tab\there' 
1970
007
$ echo -n a; echo -e 'b\tc\n\x41\0101\e[0m' | od -c | head -3; echo -E 'a\nb'; echo -ne 'x\cy'; echo; echo -- -n; echo -e; echo ''
a0000000   b  \t   c  \n   A   A 033   [   0   m  \n
0000013
a\nb
x
-- -n


$ read a b c <<< "1 2 3 4 5"; echo "$a|$b|$c"; read -r line <<< 'back\slash'; echo "$line"; read line <<< 'back\slash'; echo "$line"; IFS=: read -r u p rest <<< "pi:x:1000:1000"; echo "$u $rest"; read -a parts <<< "x y z"; echo ${#parts[@]} ${parts[1]}; read -n 3 three <<< abcdef; echo $three; read -d , first <<< "a,b"; echo $first
1|2|3 4 5
back\slash
backslash
pi 1000:1000
3 y
abc
a
$ while IFS=, read -r name qty; do echo "$qty x $name"; done <<< $'tea,2\ncake,1'; printf 'a b\nc d\n' | while read x y; do echo "$y $x"; done; echo "after: [$x]"; mapfile -t lines <<< $'l1\nl2\nl3'; echo ${#lines[@]} ${lines[2]}
2 x tea
1 x cake
b a
d c
after: [new]
3 l3
$ test -n "a" -a -z "" && echo and; [ "a" = "a" -o 1 -eq 2 ] && echo or; [ ! -e /nowhere ] && echo not; [ -d / -a -r / ] && echo dir; [ 10 -gt 9 ] && echo num; [ 10 \> 9 ]; echo $?; [ a \< b ] && echo lex; [ -z ]; echo $?; [ ]; echo $?; [ a ]; echo $?
and
or
not
dir
num
1
lex
0
1
0
$ [[ abc == a?c ]] && echo glob; [[ abc == "a?c" ]] || echo quoted; [[ abc =~ ^(a)(b)(c)$ ]] && echo ${BASH_REMATCH[0]} ${BASH_REMATCH[2]} ${#BASH_REMATCH[@]}; [[ a < b && b > a ]] && echo lex; [[ -n $unset || -z $unset ]] && echo either; [[ 5 -gt 3 ]] && echo num; [[ ! -e /nowhere ]] && echo not; x="a b"; [[ $x == "a b" ]] && echo nosplit
glob
quoted
abc b 4
lex
either
num
not
nosplit
$ case "hello world" in hello*) echo starts;; esac; case 7 in [0-9]) echo digit;; esac; case abc in a|b) echo no;; ab*|x) echo alt;; esac; case x in y) echo no;; *) echo default;; esac; case a in a) echo one;& b) echo two;; c) echo three;; esac; case a in a) echo first;;& *) echo also;; esac
starts
digit
alt
default
one
two
first
also
$ f() { echo "$# args: $*"; return 7; }; f a "b c"; echo $?; g() { local a=1 b; b=2; echo $a $b; }; a=0; g; echo $a ${b:-unset}; h() { echo ${FUNCNAME[0]} $#; h2; }; h2() { echo ${FUNCNAME[1]}; }; h x y; declare -f h2 | head -3; type -t f ls cd if nosuch; echo $?
2 args: a b c
7
1 2
0 2
h 2
h
h2() { echo ${FUNCNAME[1]}; }
function
file
builtin
keyword
1
$ for x in a b c; do for y in 1 2; do [ $y = 2 ] && continue 2; echo $x$y; done; done; i=0; while :; do i=$((i+1)); [ $i -ge 3 ] && break; done; echo $i; until [ $i -eq 0 ]; do ((i--)); done; echo $i; for ((a=0, b=10; a < b; a+=4, b-=1)); do echo $a $b; done
a1
b1
c1
3
0
0 10
4 9
$ x=5; if ((x > 3)); then echo big; elif ((x > 1)); then echo mid; else echo small; fi; if ! false; then echo not; fi; if true && false || true; then echo chain; fi; true && { echo group; false; } || echo failed; (exit 3) || echo "sub $?"
big
not
chain
group
failed
sub 3
$ cat <<EOF
%< $x $(echo sub) $((x * 2)) \$x "q" 'q'
%< EOF
> $x $(echo sub) $((x * 2)) \$x "q" 'q'
> EOF
5 sub 10 $x "q" 'q'
$ cat <<'EOF'
%< $x $(echo sub) \n
%< EOF
> $x $(echo sub) \n
> EOF
$x $(echo sub) \n
$ cat <<-EOF
%< 	tabbed $x
%< 	EOF
> 	tabbed $x
> 	EOF
tabbed 5
$ cat <<< "here $x"; cat <<< 'here $x'; wc -l <<< $'a\nb'; tr a-z A-Z <<EOF
%< shout
%< EOF
> shout
> EOF
here 5
here $x
2
SHOUT
$ echo out; echo err >&2; { echo o; echo e >&2; } 2>&1 | wc -l; { echo o; echo e >&2; } 2>/dev/null | wc -l; echo x > f1; echo y >> f1; cat f1; cat < f1 > f2; cat f2; : > f1; wc -c < f1; echo a | tee f3 | tr a b; cat f3; rm f1 f2 f3
out
err
2
1
x
y
x
y
0
b
a
$ ls /nowhere 2>&1 | wc -l; ls /nowhere > /dev/null 2>&1; echo $?; ls /nowhere &> /dev/null || echo failed; echo to3 3>&1 >&3 | wc -c; exec 5>&1; echo via5 >&5; exec 5>&-; cat < /dev/null | wc -c; echo "$(< /dev/null)|"
1
2
failed
-bash: (the lab's shell cannot copy an output that it collects itself: copy it where nothing collects it, as at the beginning of a script)
0
via5
0
|
$ true | false; echo $?; false | true; echo $? ${PIPESTATUS[@]}; ! true; echo $?; ! false; echo $?; echo a | (read x; echo "got $x"); echo b | { read x; echo "got $x"; }; seq 3 | tac | head -1; yes | head -2 | wc -l; echo $?
1
0 1 0
1
0
got a
got b
3
2
0
$ x=$(echo a; echo b); echo "$x" | wc -l; echo $x; y=`echo \`echo nested\``; echo $y; echo "$(echo "inner $(echo "quotes")")"; z=$(exit 4); echo $?; echo "[$(true)]" "$(printf 'trailing\n\n\n')|"
2
a b
nested
inner quotes
4
[] trailing|
$ set -x; echo traced "two words"; x=1; [ $x -eq 1 ]; set +x; echo quiet
+ echo traced 'two words'
traced two words
+ x=1
+ '[' 1 -eq 1 ']'
+ set +x
quiet
$ set -e; true; set +e; false; echo "after false $?"; set -o | grep -c .; set -o noglob; echo *; set +o noglob; shopt -s nullglob; echo none*; shopt -u nullglob; echo none*; shopt nullglob; echo $-
after false 1
27
*

none*
nullglob       	off
himBHs
$ trap 'echo trapped' USR1; kill -USR1 $$; trap; trap - USR1; trap 'echo bye' EXIT; trap -p EXIT; trap - EXIT; trap -l | head -2
trapped
trap -- 'echo trapped' SIGUSR1
trap -- 'echo bye' EXIT
 1) SIGHUP	 2) SIGINT	 3) SIGQUIT	 4) SIGILL	 5) SIGTRAP
 6) SIGABRT	 7) SIGBUS	 8) SIGFPE	 9) SIGKILL	10) SIGUSR1
$ getopts_demo() { local OPTIND o; while getopts "ab:c" o; do case $o in a) echo A;; b) echo "B=$OPTARG";; c) echo C;; ?) echo bad;; esac; done; shift $((OPTIND - 1)); echo "rest: $*"; }; getopts_demo -a -b val -c x y; getopts_demo -ab v2 z; getopts_demo -x 2>&1
A
B=val
C
rest: x y
A
B=v2
rest: z
-bash: illegal option -- x
bad
rest: 
$ shift 2>/dev/null; echo $?; set -- a b c d; shift 2; echo $*; shift 5; echo $? $*; set --; echo $#; set -- "$@" x; echo $#
0
c d
1 c d
0
1
$ alias hi='echo hello'; hi there; alias; unalias hi; hi 2>&1; type echo; type type; type ls | cut -c1-5; command -v echo; command -v ls; command -v nosuch; echo $?; hash -r; builtin echo builtin; command echo command
-bash: hi: command not found
alias hi='echo hello'
-bash: hi: command not found
echo is a shell builtin
type is a shell builtin
ls is
echo
/usr/bin/ls
1
builtin
command
$ declare -i n=5; n=n+3; echo $n; n="2 * 4"; echo $n; declare -r ro=1; ro=2 2>&1; echo $ro; declare -a list=(1 2); echo ${list[1]}; declare -x ex=v; env | grep ^ex=; declare -p n ro list ex; declare -u up=abc; echo $up; declare -l low=ABC; echo $low
8
8
-bash: ro: readonly variable
$ export A=1 B=2; env | grep -E '^(A|B)=' | sort; export -n A; env | grep -c '^A='; export -p | grep ' B='; unset B; echo "[$B]"; readonly R=3; unset R; echo $R; local x 2>&1; echo $?
A=1
B=2
0
declare -x B="2"
[]
-bash: unset: R: cannot unset: readonly variable
3
-bash: local: can only be used in a function
1
$ echo $BASH_VERSION | cut -c1-3; echo ${BASH_VERSINFO[0]}; echo $HOSTTYPE $OSTYPE | wc -w; echo $PPID | grep -c '^[0-9]*$'; echo $UID $EUID | wc -w; echo ${SHLVL} $OPTIND "$IFS" | od -c | head -2; echo $LINENO $SECONDS | wc -w; echo ${RANDOM} | grep -c .
5.2
5
2
1
2
0000000   1       1      \n
0000005
2
1
$ let a=5+3 b=a*2; echo $a $b; let a++ "b = b - 1"; echo $a $b; let 0; echo $?; let 1; echo $?; ((a = b = 4)); echo $a $b; ((a > 3 && b < 5)); echo $?; echo $((a > 3 ? a : b)); ((0)); echo $?
8 16
9 15
1
0
4 4
0
4
1
$ eval "x=1; y=\$((x + 1))"; echo $y; cmd='echo "a b" | wc -w'; eval $cmd; eval 'for i in 1 2; do echo $i; done'; v=name; eval "$v=value"; echo $name; eval; echo $?
2
2
1
2
value
0
$ echo "a b c" | { read -a w; echo ${#w[@]}; }; echo $(echo a b | wc -w); n=$(ls / | wc -l); [ $n -gt 5 ] && echo many; echo "$(echo one; echo two)" | tail -1; basename "$(dirname /a/b/c)"
3
2
many
two
b
$ printf 'x\n' > "my file.txt"; cat my\ file.txt; ls my*; f="my file.txt"; cat "$f"; cat $f 2>&1 | head -2; rm "$f"; touch a.txt b.txt; for f in *.txt; do echo "<$f>"; done; rm *.txt; echo *.txt
x
my file.txt
x
cat: my: No such file or directory
cat: file.txt: No such file or directory
<a.txt>
<b.txt>
*.txt
)_"
    R"_($ true; echo ${PIPESTATUS[*]}; echo a | grep b | wc -l; echo ${PIPESTATUS[*]}; (exit 2) | (exit 3); echo $? ${PIPESTATUS[*]}; : ; echo $_ ; echo last arg; echo $_
0
0
0 1 0
3 2 3
:
last arg
arg
$ sleep 0.1 & wait $!; echo "waited $?"; (exit 5) & wait $!; echo $?; { sleep 0.1; exit 2; } & { sleep 0.2; exit 3; } & wait; echo $?; wait 99999 2>&1 | head -1
[1] 1295
[1]+  Done                    sleep 0.1
waited 0
[1] 1296
[1]+  Exit 5                  ( exit 5 )
5
[1] 1297
[2] 1298
[1]-  Exit 2                  { sleep 0.1; exit 2; }
[2]+  Exit 3                  { sleep 0.2; exit 3; }
0
-bash: wait: pid 99999 is not a child of this shell
$ time true 2>&1 | wc -l; { time true; } 2>&1 | grep -c real; TIMEFORMAT=%R; { time true; } 2>&1 | grep -c '^0'; times | wc -l; ulimit -n | grep -c .; umask; umask 027; umask; umask 022; umask -S
0

real	0m0.0~s
user	0m0.0~s
sys	0m0.0~s
1
1
2
1
0022
0027
u=rwx,g=rx,o=rx
$ cd /; pwd; cd - > /dev/null; pwd | grep -c .; cd /usr/../etc; pwd; cd; pushd / > /dev/null; pushd /etc > /dev/null; dirs; popd > /dev/null; pwd; popd > /dev/null; dirs | grep -c .; cd /nowhere 2>&1; echo $?; cd
/
1
/etc
/etc / ~
/
1
-bash: cd: /nowhere: No such file or directory
1
$ printf 'echo a\neval "echo b; if then"\necho "after eval: $?"\ntrap "if then" EXIT\necho c\n' > s.sh; bash s.sh; echo $?
a
s.sh: eval: line 2: syntax error near unexpected token `then'
s.sh: eval: line 2: `echo b; if then'
after eval: 2
c
s.sh: exit trap: line 1: syntax error near unexpected token `then'
s.sh: exit trap: line 1: `if then'
0
$ y="a b"; declare x=$y; echo "[$x]"; export e=$y; echo "[$e]"; f() { local l=$y; echo "[$l]"; local -a arr=(1 "2 3" 4); echo ${#arr[@]} "${arr[1]}"; local n; echo "[${n-unset}]"; }; f; readonly ra=(x y); echo ${ra[1]}
[a b]
[a b]
[a b]
3 2 3
[unset]
y
$ declare -a list=(1 2 3); list+=(4); echo ${list[@]}; declare -p list; declare -A 2>/dev/null; declare -i num=2+3; echo $num; declare -p num; declare -r fixed=1; declare -p fixed; declare -x ex=1; declare -p ex; declare -p nosuch; echo $?
1 2 3 4
declare -a list=([0]="1" [1]="2" [2]="3" [3]="4")
5
declare -i num="5"
declare -r fixed="1"
declare -x ex="1"
-bash: declare: nosuch: not found
1
$ mapfile -t rows < <(printf 'a b\nc\n\nd\n'); echo ${#rows[@]} "[${rows[0]}]" "[${rows[2]}]"; printf 'x\ny\nz\n' > m.txt; mapfile all < m.txt; echo ${#all[@]} "${all[1]}" | cat -A; readarray -t -n 2 two < m.txt; echo ${two[@]}; mapfile -t -s 1 skip < m.txt; echo ${skip[@]}; mapfile -t -O 2 two < m.txt; echo ${two[@]} ${#two[@]}
4 [a b] []
3 y$
$
x y
y z
x y x y z 5
$ read -d , first <<< "a,b"; echo "[$first]"; read -d '' all < m.txt; echo $?; echo "$all" | wc -l; read -r -d : x y <<< "p q:r"; echo "[$x][$y]"; printf 'k=v' | { read line; echo "$? [$line]"; }; read -N 2 two <<< abcdef; echo $two; read -p 'ask: ' reply <<< typed; echo $reply; read <<< "  spaced  out  "; echo "[$REPLY]"
[a]
1
3
[p][q]
1 [k=v]
ab
typed
[  spaced  out  ]
$ printf '%(%Y-%m-%d)T\n' 0; printf '%(%H:%M)T|%5s|\n' 86400 x; printf '%(%Y)T\n' -1 | grep -c '^20'; printf '%(%s)T\n' 12345; printf '[%()T]\n' 0 | wc -c; printf '%(%j %a %b)T\n' 0
1970-01-01
00:00|    x|
1
12345
11
001 Thu Jan
$ echo one two; echo $_; : a b c; echo "$_"; x=5; echo "[$_]"; ls -d / > /dev/null; echo $_; true; echo "[$_]"; f() { echo "in f: $_"; }; f q; echo "$_"
one two
two
c
[]
/
[true]
in f: [true]
q
$ f() { echo "${FUNCNAME[0]} ${FUNCNAME[1]} ${#FUNCNAME[@]} $FUNCNAME"; g; }; g() { echo "${FUNCNAME[*]}"; }; f; echo "[${FUNCNAME[0]}] ${#FUNCNAME[@]}"; echo ${BASH_VERSINFO[0]} ${#BASH_VERSINFO[@]} ${BASH_VERSINFO[4]}; echo ${BASH_SOURCE[0]:-none} $BASH_SUBSHELL $(echo $BASH_SUBSHELL) $BASHPID | wc -w
f  1 f
g f
[] 0
5 6 release
4
$ shopt | wc -l; shopt | head -5; shopt -s nullglob; shopt nullglob; echo none*; shopt -u nullglob; shopt -q nullglob; echo $?; shopt -p nullglob; shopt nosuch; echo $?; shopt -s nosuch; echo $?; shopt -o | head -3; shopt -s | head -3
57
autocd         	off
assoc_expand_once	off
cdable_vars    	off
cdspell        	off
checkhash      	off
nullglob       	on

1
shopt -u nullglob
-bash: shopt: nosuch: invalid shell option name
1
-bash: shopt: nosuch: invalid shell option name
1
allexport      	off
braceexpand    	on
emacs          	on
checkwinsize   	on
cmdhist        	on
complete_fullquote	on
$ touch .hid vis; echo *; shopt -s dotglob; echo *; shopt -u dotglob; shopt -s nocaseglob; echo V*; shopt -u nocaseglob; shopt -s nocasematch; [[ ABC == abc ]] && echo nocase; case ABC in abc) echo nocase2;; esac; shopt -u nocasematch; [[ ABC == abc ]] || echo case; rm .hid vis
main.py m.txt s.sh vis
.hid main.py m.txt s.sh vis
vis
nocase
nocase2
case
$ mkdir -p d1/d2; touch d1/a.txt d1/d2/b.txt; echo d1/**; shopt -s globstar; echo d1/**; echo **/*.txt; shopt -u globstar; rm -r d1
d1/a.txt d1/d2
d1/ d1/a.txt d1/d2 d1/d2/b.txt
d1/a.txt d1/d2/b.txt m.txt
$ set -o | head -4; set -o | wc -l; set +o | head -2; set -o nosuch; echo $?; set -o errexit; echo $-; set +o errexit; echo $SHELLOPTS
allexport      	off
braceexpand    	on
emacs          	on
errexit        	off
27
set +o allexport
set -o braceexpand
-bash: set: nosuch: invalid option name
2
ehimBHs
braceexpand:emacs:hashall:histexpand:history:interactive-comments:monitor
$ cd /usr; pushd /etc; pushd /; dirs; dirs -v; popd; pwd; pushd; pwd; popd; popd; popd; echo $?; dirs; pushd /nowhere; echo $?; pushd +1; cd; dirs -c; dirs; echo ${DIRSTACK[0]}
/etc /usr
/ /etc /usr
/ /etc /usr
 0  /
 1  /etc
 2  /usr
/etc /usr
/etc
/usr /etc
/usr
/etc
-bash: popd: directory stack empty
-bash: popd: directory stack empty
1
/etc
-bash: pushd: /nowhere: No such file or directory
1
-bash: pushd: directory stack empty
~
/home/pi
$ TIMEFORMAT='%R %U %S'; { time true; } 2>&1 | wc -w; TIMEFORMAT='took %3R'; { time true; } 2>&1 | cut -c1-6; TIMEFORMAT='%lR'; { time true; } 2>&1 | cut -c1-2; TIMEFORMAT=''; { time true; } 2>&1 | wc -c; unset TIMEFORMAT; { time true; } 2>&1 | wc -l; { time -p true; } 2>&1 | head -1 | cut -c1-5
3
took 0
0m
0
4
real 
$ umask; umask -S; umask 027; umask; umask -S; touch u1; mkdir ud; ls -ld u1 ud | cut -c1-10; umask u=rwx,g=rx,o=rx; umask; umask -p; umask 999; echo $?; rm -r u1 ud; (umask 077; umask); umask
0022
u=rwx,g=rx,o=rx
0027
u=rwx,g=rx,o=
-rw-r-----
drwxr-x---
0022
umask 0022
-bash: umask: 999: octal number out of range
1
0077
0022
$ arr=(a b c); arr[7]=h; echo ${#arr[@]} ${!arr[@]} "[${arr[5]}]"; unset 'arr[0]'; echo ${arr[@]} ${arr[0]:-none} ${!arr[@]}; arr+=(z); echo ${!arr[@]}; for i in "${!arr[@]}"; do printf '%s ' "$i=${arr[$i]}"; done; echo; echo ${arr[@]:1:2} ${arr[-1]} ${arr[-2]}; arr=("${arr[@]}"); echo ${!arr[@]}; declare -p arr
4 0 1 2 7 []
b c h none 1 2 7
1 2 7 8
1=b 2=c 7=h 8=z 
b c z h
0 1 2 3
declare -a arr=([0]="b" [1]="c" [2]="h" [3]="z")
$ v="hello World"; echo ${v~} ${v~~} ${v^h} ${v,W}; echo {a..e..2} {e..a..2} {A..C} {a..c..0} {1..3..0} {1..a} {a..3} {05..1} {1..-1} {-5..5..5} {1.5..3} {a,b}{1..2}{x,y} | fold -w 60
Hello World HELLO wORLD Hello World hello World
a c e e c a A B C a b c 1 2 3 {1..a} {a..3} 05 04 03 02 01 1
 0 -1 -5 0 5 {1.5..3} a1x a1y a2x a2y b1x b1y b2x b2y
$ x=b; case a in a) echo one;& b) echo two;; c) echo three;; esac; case a in a) echo first;;& b) echo no;;& *) echo also;; esac; case c in a) echo no;& b) echo no;; c) echo only;& esac; case $x in a|b) echo ab;;& [a-c]) echo range;;& ?) echo any;; esac
one
two
first
also
only
ab
range
any
$ h2() { echo hi; }; declare -f h2; type h2; h3() { if true; then echo a | cat; else for i in 1 2; do echo $i; done; fi; while false; do :; done; case $1 in a) echo A;; *) echo other > /dev/null;; esac; x=$(echo sub) y=2 cmd "q w" 'single' $var; }; declare -f h3; declare -F h2; declare -F | head -3
h2() { echo hi; }
h2 is a function
h2() { echo hi; }
h3() { if true; then echo a | cat; else for i in 1 2; do echo $i; done; fi; while false; do :; done; case $1 in a) echo A;; *) echo other > /dev/null;; esac; x=$(echo sub) y=2 cmd "q w" 'single' $var; }
declare -f h2
declare -f f
declare -f g
declare -f getopts_demo
$ command -v echo ls nosuch if h2; echo $?; command -V echo ls if h2 nosuch; echo $?; type -a echo | head -3; type -t h2 echo ls if nosuch; alias la='ls -a'; command -v la; command -V la; type la; unalias la; command ls -d /; command -p ls -d /
echo
/usr/bin/ls
if
h2
0
echo is a shell builtin
ls is hashed (/usr/bin/ls)
if is a shell keyword
h2 is a function
h2() { echo hi; }
-bash: command: nosuch: not found
0
echo is a shell builtin
echo is /usr/bin/echo
echo is /bin/echo
function
builtin
file
keyword
alias la='ls -a'
la is aliased to `ls -a'
la is aliased to `ls -a'
/
/
$ printf 'a\tb \n\x01\x7f\xc3\xa9\n' | cat -A; printf 'a\tb\n' | cat -T; printf 'a\tb \n' | cat -E; printf '\x01\x02\n\n\n\nx\n' | cat -v -s -n; printf 'a\n' | cat -b -e; printf 'no newline' | cat -A; echo
a^Ib $
^A^?M-CM-)$
a^Ib
a	b $
     1	^A^B
     2	
     3	x
     1	a$
no newline
$ alias hi='echo hello'; alias twice='hi; hi'; alias up='echo update && echo upgrade'; alias ll='ls -d / | tr / S'; alias q="echo 'quoted text'"; alias sp='echo '; alias word=expanded; alias rec='rec2 x'; alias rec2='echo rec'; alias ls='ls -d'
$ hi there; twice; up; ll; q; sp word word; rec y; ls /; \ls -d /; 'hi' 2>&1; command hi 2>&1; x=1 hi assigned; hi | tr a-z A-Z; if hi; then hi; fi; (hi); { hi; }; ! hi; echo $?; for i in 1; do hi; done; f() { hi from f; }; f; echo hi
hello there
hello
hello
update
upgrade
S
quoted text
expanded word
rec x y
/
/
-bash: hi: command not found
-bash: hi: command not found
hello assigned
HELLO
hello
hello
hello
hello
hello
1
hello
hello from f
hi
$ alias; alias hi; alias nosuch; echo $?; unalias nosuch; echo $?; unalias -a; alias | wc -l; alias a=b c='d e'; alias | wc -l; alias -p | head -1; unalias a c
alias hi='echo hello'
alias ll='ls -d / | tr / S'
alias ls='ls -d'
alias q='echo '\''quoted text'\'''
alias rec='rec2 x'
alias rec2='echo rec'
alias sp='echo '
alias twice='hi; hi'
alias up='echo update && echo upgrade'
alias word='expanded'
alias hi='echo hello'
-bash: alias: nosuch: not found
1
-bash: unalias: nosuch: not found
1
0
2
alias a='b'
$ echo $BASH_SUBSHELL | cat; (echo $BASH_SUBSHELL; (echo $BASH_SUBSHELL)); echo $(echo $BASH_SUBSHELL) $BASH_SUBSHELL; { echo $BASH_SUBSHELL; }; echo $BASH_SUBSHELL & wait; f() { echo $BASH_SUBSHELL; }; f | cat; (f)
0
1
2
1 0
0
[1] 1302
1
[1]+  Done                    echo $BASH_SUBSHELL
0
1
$ printf 'echo "[${BASH_SOURCE[0]}] [$0] ${#BASH_SOURCE[@]}"\nf() { echo "in f: ${BASH_SOURCE[*]} ${FUNCNAME[*]}"; }\nf\n. ./inc.sh\n' > src.sh; printf 'echo "inc: ${BASH_SOURCE[0]} ${BASH_SOURCE[1]} $0"\n' > inc.sh; bash src.sh; bash ./src.sh; . ./inc.sh; echo "[${BASH_SOURCE[0]}]"; bash -c 'echo "[${BASH_SOURCE[0]}] $0"'; rm src.sh inc.sh
[src.sh] [src.sh] 1
in f: src.sh src.sh f main
inc: ./inc.sh src.sh src.sh
[./src.sh] [./src.sh] 1
in f: ./src.sh ./src.sh f main
inc: ./inc.sh ./src.sh ./src.sh
inc: ./inc.sh  -bash
[]
[] bash
)_"
    R"_($ [ "$BASHPID" = "$$" ] && echo same; (echo $BASHPID | grep -c '^[0-9]*$'); export A=1; unset A; A=2; env | grep -c '^A='; declare -i n=5; unset n; n=n+3; echo $n; printf '\xc3\xa9\n' | wc -c; printf '\303\251\n' | wc -c
same
1
0
n+3
3
3
$ printf '\xc3\xa9\n' | od -c | head -2; echo -e '\xc3\xa9' | od -c | head -1; echo $'\xc3\xa9' | wc -c; printf '\303\251\n' | wc -c; printf 'x\xe2\x82\xacy\n' | wc -m; printf '%b\n' '\xc3\xa9' | wc -m; printf 'a\x41\x\n'
0000000 303 251  \n
0000003
0000000 303 251  \n
3
3
4
2
-bash: printf: missing hex digit for \x
aA\x
$ declare -i n=5; n=n+3; echo $n; n="2 * 4"; echo $n; n+=2; echo $n; declare -p n; unset n; n=n+3; echo $n; unset n
8
8
10
declare -i n="10"
n+3
$ umask 027; umask; umask -S; touch u1; mkdir ud; ls -ld u1 ud | cut -c1-10; (umask 077; umask; touch u2); umask; ls -l u2 | cut -c1-10; python3 -c 'import os; open("u3","w").close(); print(oct(os.stat("u3").st_mode & 0o777), oct(os.umask(0)))'; umask 022; touch u4; ls -l u4 | cut -c1-10; rm -r u1 u2 u3 u4 ud
0027
u=rwx,g=rx,o=
-rw-r-----
drwxr-x---
0077
0027
-rw-------
0o640 0o27
-rw-r--r--
$ printf 'umask\numask 077\ntouch s1\n' > um.sh; umask 027; bash um.sh; ls -l s1 | cut -c1-10; umask; umask 022; rm um.sh s1; umask a-w; umask; umask -S; umask u+w,g+w; umask; umask 022; umask x; umask u/r; echo $?
0027
-rw-------
0027
0222
u=rx,g=rx,o=rx
0002
-bash: umask: `x': invalid symbolic mode operator
-bash: umask: `/': invalid symbolic mode operator
1
$ printf 'a\x\n'; echo $?; umask u=q; echo $?; umask u=rwx,g; echo $?; umask; umask -S u=rwx,g=rx,o=rx; umask 022
-bash: printf: missing hex digit for \x
a\x
0
-bash: umask: `q': invalid symbolic mode character
1
-bash: umask: `': invalid symbolic mode operator
1
0022
u=rwx,g=rx,o=rx
)_";

const char* const kSessionSyntax = R"_($ a="x y  z"; echo "${a%% *}"; echo ${a%% *}; x="${a#* }"; echo "$x"; echo "${a/ /-}"; echo "${a:-d e}"; u=; echo "${u:-d  e}"; echo "${a%z}"
x
x
y  z
x-y  z
x y  z
d  e
x y  
$ echo {a,b,c} | wc -w; echo {1..3} {3..1} | wc -w; echo {a..e..2} {1..10..4}; echo {01..10..3}; echo x{1,2}y{a,b} {a,b}{,c}; echo {} {a}; echo {a..c}{1..2}; echo ~+
3
6
a c e 1 5 9
01 04 07 10
x1ya x1yb x2ya x2yb a ac b bc
{} {a}
a1 a2 b1 b2 c1 c2
/home/pi
$ printf 'echo a\nif then\necho b\n' > s.sh; bash s.sh; echo $?; printf 'alias hi="echo hello"\nhi there\n' > al.sh; bash al.sh; echo $?; alias hi='echo hello'
a
s.sh: line 2: syntax error near unexpected token `then'
s.sh: line 2: `if then'
2
al.sh: line 2: hi: command not found
127
$ hi there; alias two='hi two;'; two echo three; alias ll='ls -l | head -1'; ll; f() { hi in f; }; f; unalias hi two ll; rm s.sh al.sh
hello there
-bash: two: command not found
-bash: ll: command not found
hello in f
$ command -v echo; command -v ls; command -v nosuch; echo $?; command -V echo; command -V ls; type -a echo | head -2; type -p ls; type -P ls; command -v if; command -v f
echo
/usr/bin/ls
1
echo is a shell builtin
ls is /usr/bin/ls
echo is a shell builtin
echo is /usr/bin/echo
/usr/bin/ls
/usr/bin/ls
if
f
$ printf 'echo a\nif then\necho b\n' > s.sh; bash s.sh; echo $?
a
s.sh: line 2: syntax error near unexpected token `then'
s.sh: line 2: `if then'
2
$ bash -c 'echo a; if then'; echo $?
bash: -c: line 1: syntax error near unexpected token `then'
bash: -c: line 1: `echo a; if then'
2
$ bash -c $'echo a\nif then\necho b'; echo $?
a
bash: -c: line 2: syntax error near unexpected token `then'
bash: -c: line 2: `if then'
2
$ eval 'echo a; if then'; echo $?
-bash: syntax error near unexpected token `then'
2
$ eval $'echo a\nif then\necho b'; echo $?
a
-bash: syntax error near unexpected token `then'
2
$ . s.sh; echo $?; bash -c '. ./s.sh; echo after'; echo $?
a
-bash: s.sh: line 2: syntax error near unexpected token `then'
-bash: s.sh: line 2: `if then'
2
a
./s.sh: line 2: syntax error near unexpected token `then'
./s.sh: line 2: `if then'
after
0
$ if then
-bash: syntax error near unexpected token `then'
$ echo a; fi
-bash: syntax error near unexpected token `fi'
$ printf 'echo a\necho "b\necho c\n' > q.sh; bash q.sh; echo $?
a
q.sh: line 2: unexpected EOF while looking for matching `"'
q.sh: line 4: syntax error: unexpected end of file
2
$ printf 'echo a\nfor x in 1; do\necho b\n' > q.sh; bash q.sh; echo $?
a
q.sh: line 4: syntax error: unexpected end of file
2
$ printf 'echo a\n)\n' > q.sh; bash q.sh; echo $?
a
q.sh: line 2: syntax error near unexpected token `)'
q.sh: line 2: `)'
2
$ x=$(echo a; if then); echo "[$x] $?"
-bash: syntax error near unexpected token `then' while looking for matching `)'
$ trap 'if then' USR1; kill -USR1 $$; echo $?; trap - USR1
-bash: trap: line 1: syntax error near unexpected token `then'
-bash: trap: line 1: `if then'
0
$ if true; then fi
-bash: syntax error near unexpected token `fi'
$ { }
-bash: syntax error near unexpected token `}'
$ ( )
-bash: syntax error near unexpected token `)'
$ while do done
-bash: syntax error near unexpected token `do'
$ f() { }
-bash: syntax error near unexpected token `}'
$ case x in x) ;; esac; echo $?
0
$ echo a ) b
-bash: syntax error near unexpected token `)'
$ echo a; ; echo b
-bash: syntax error near unexpected token `;'
$ echo a && ; echo b
-bash: syntax error near unexpected token `;'
$ | cat
-bash: syntax error near unexpected token `|'
$ for in 1; do echo; done
-bash: syntax error near unexpected token `1'
$ for x in; do echo; done; echo $?
0
$ echo a > ; echo b
-bash: syntax error near unexpected token `;'
$ > new.txt; ls new.txt; < new.txt; echo $?; 2> err.txt nosuch; cat err.txt; > a.txt echo into a; cat a.txt; rm new.txt err.txt a.txt s.sh q.sh
new.txt
0
-bash: nosuch: command not found
into a
$ a=hello; echo ${a/l/[&]} ${a//l/<&>} "${a/l/[&]}" ${a/l/\&} ${a/l/"&"}; b='&x'; echo ${a/l/$b} ${a/e*/(&)}
he[l]lo he<l><l>o he[l]lo he&lo he&lo
helxlo h(ello)
$ echo "${a%l*}" "${a%%l*}" "${a#*l}" "${a##*l}" "${a%'l'*}" "${a%"l"*}" "${a/h*l/_}" "${a^}" "${a^^[el]}"; p='l*'; echo "${a%$p}" "${a%"$p"}" ${a%$p}
hel he lo o hel hel _o Hello hELLo
hel hello hel
)_";

const char* const kSessionJobs = R"_($ fg; bg; jobs; wait; echo $?
-bash: fg: current: no such job
-bash: bg: current: no such job
0
$ sleep 30 &
[1] ~
$ jobs; jobs -l | sed 's/[0-9][0-9][0-9][0-9]/PID/'; jobs -p | wc -l; echo $! | wc -c
[1]+  Running                 sleep 30 &
[1]+  PID Running                 sleep 30 &
1
5
$ kill %1; sleep 0.2; jobs; jobs
[1]+  Terminated              sleep 30
$ sleep 20 & sleep 21 & sleep 22 &
[1] ~
[2] ~
[3] ~
$ jobs; kill %2; sleep 0.2
[1]   Running                 sleep 20 &
[2]-  Running                 sleep 21 &
[3]+  Running                 sleep 22 &
[2]-  Terminated              sleep 21
$ jobs; kill %sleep; kill %?22; kill %-; sleep 0.2; echo done
[1]-  Running                 sleep 20 &
[3]+  Running                 sleep 22 &
-bash: kill: sleep: ambiguous job spec
[1]-  Terminated              sleep 20
[3]+  Terminated              sleep 22
done
$ sleep 40 &
[1] ~
$ jobs; kill %1; kill %7; sleep 0.2
[1]+  Running                 sleep 40 &
-bash: kill: %7: no such job
[1]+  Terminated              sleep 40
$ (sleep 0.3; echo late) & echo early; wait; echo after
[1] ~
early
late
[1]+  Done                    ( sleep 0.3; echo late )
after
$ sleep 0.2 & wait $!; echo $?; (exit 3) & wait $!; echo $?; wait 99999; echo $?
[1] ~
[1]+  Done                    sleep 0.2
0
[1] ~
[1]+  Exit 3                  ( exit 3 )
3
-bash: wait: pid 99999 is not a child of this shell
127
$ sleep 0.1 &
%w 0.5
%< 
%w 0.2
[1] ~
pi@raspberrypi:~ $ 
[1]+  Done                    sleep 0.1
$ wait $!; echo $?; jobs
0
$ sleep 10 & pid=$!; kill -0 $pid; echo $?; kill -9 $pid; wait $pid; echo $?; kill -0 $pid; echo $?
[1] ~
0
[1]+  Killed                  sleep 10
137
-bash: kill: (~) - No such process
1
$ sleep 10 & kill -STOP $!; sleep 0.1; jobs; kill -CONT $!; sleep 0.1; jobs; kill $!; wait; jobs
[1] ~

[1]+  Stopped                 sleep 10
[1]+  Stopped                 sleep 10
[1]+  Running                 sleep 10 &
[1]+  Terminated              sleep 10
$ sleep 10 & kill -STOP %1; sleep 0.1; jobs -l | sed 's/[0-9][0-9][0-9][0-9]/PID/'; wait; kill %1; sleep 0.1; jobs
[1] ~

[1]+  Stopped                 sleep 10
[1]+  PID Stopped (signal)        sleep 10
-bash: wait: warning: job 1[~] stopped
[1]+  Terminated              sleep 10
$ kill -l | head -3; kill -l | tail -1 | od -c | tail -2 | head -1; kill -l 9; kill -l TERM; kill -l 130; kill -l SIGHUP 15; kill; kill -s HUP; kill abc; kill 99999; kill -l | wc -l
 1) SIGHUP	 2) SIGINT	 3) SIGQUIT	 4) SIGILL	 5) SIGTRAP
 6) SIGABRT	 7) SIGBUS	 8) SIGFPE	 9) SIGKILL	10) SIGUSR1
11) SIGSEGV	12) SIGUSR2	13) SIGPIPE	14) SIGALRM	15) SIGTERM
0000020   4   )       S   I   G   R   T   M   A   X  \t  \n
KILL
15
INT
1
TERM
kill: usage: kill [-s sigspec | -n signum | -sigspec] pid | jobspec ... or kill -l [sigspec]
kill: usage: kill [-s sigspec | -n signum | -sigspec] pid | jobspec ... or kill -l [sigspec]
-bash: kill: abc: arguments must be process or job IDs
-bash: kill: (~) - No such process
13
$ sleep 5
%c
^C
$ echo $?; sleep 5 | cat
%c
130
^C
$ echo $?; while true; do sleep 1; done
%w 1.5
%c
130
^C
$ echo status $?
status 130
$ trap 'echo caught' INT; sleep 5
%c
^C
caught
$ echo $?; trap - INT; trap 'echo bye' EXIT; trap -p; trap - EXIT
130
trap -- 'echo bye' EXIT
$ cat
%< first line
%< second line
%d
first line
first line
second line
second line
$ cat > typed.txt
%< kept
%d
kept
$ cat typed.txt; wc -l
%< a
%< b
%d
kept
a
b
2
$ read -p "name? " who; echo "hello $who"
%< pi
name? pi
hello pi
$ read who
%d
$ echo $?; sleep 100 &
1
[1] ~
$ fg
%w 0.5
%c
sleep 100
^C
$ echo $?; nohup sleep 0.1 > /dev/null 2>&1 & wait; timeout 0.3 sleep 5; echo $?; timeout 2 true; echo $?; timeout -s KILL 0.2 sleep 5; echo $?
130
[1] ~
[1]+  Done                    nohup sleep 0.1 > /dev/null 2>&1
124
0
137
$ ps | sed 's/^ *[0-9]* /N /' ; ps -o pid,comm | head -1; ps aux | head -1; ps -ef | head -1; ps -e | grep -c bash
N PID TTY          TIME CMD
N tty1     00:00:00 bash
N tty1     00:00:00 ps
    PID COMMAND
USER         PID %CPU %MEM    VSZ   RSS TTY      STAT START   TIME COMMAND
UID          PID    PPID  C STIME TTY          TIME CMD
1
$ sleep 50 & sleep 0.1; pgrep sleep | wc -l; pgrep -x sleep > /dev/null; echo $?; pgrep nothing; echo $?; pkill sleep; sleep 0.1; pgrep sleep; echo $?
[1] ~
1
0
1
[1]+  Terminated              sleep 50
1
$ sleep 50 & sleep 0.1; pidof sleep | wc -w; killall sleep; sleep 0.1; killall sleep; echo $?; pidof sleep; echo $?
[1] ~
1
[1]+  Terminated              sleep 50
sleep: no process found
1
1
$ sleep 3 & disown; jobs; pgrep sleep | wc -l; kill $!; sleep 0.1; disown; disown %4
[1] ~
1
-bash: disown: current: no such job
-bash: disown: %4: no such job
$ set -m; echo $-; set -eu; echo $-; set +eu; (sleep 0.1 &); wait; echo ok
himBHs
ehimuBHs
ok
$ f() { sleep 0.2; echo in function; }; f & wait; { sleep 0.1; echo group; } & wait
[1] ~
in function
[1]+  Done                    f
[1] ~
group
[1]+  Done                    { sleep 0.1; echo group; }
$ for i in 1 2 3; do (sleep 0.$i; echo job $i) & done; wait; echo all done
[1] ~
[2] ~
[3] ~
job 1
[1]   Done                    ( sleep 0.$i; echo job $i )
job 2
[2]-  Done                    ( sleep 0.$i; echo job $i )
job 3
[3]+  Done                    ( sleep 0.$i; echo job $i )
all done
$ for i in 3 2 1; do (sleep 0.$i; echo job $i) & done; wait; echo all done
[1] ~
[2] ~
[3] ~
job 1
job 2
job 3
[1]   Done                    ( sleep 0.$i; echo job $i )
[2]-  Done                    ( sleep 0.$i; echo job $i )
[3]+  Done                    ( sleep 0.$i; echo job $i )
all done
$ sleep 0.1 & sleep 0.3; echo now
[1] ~
[1]+  Done                    sleep 0.1
now
$ sleep 0.1 >/dev/null& sleep 0.2|cat; echo now
[1] ~
[1]+  Done                    sleep 0.1 > /dev/null
now
$ yes | head -3; echo ${PIPESTATUS[@]}
y
y
y
141 0
$ echo $$ $PPID | wc -w; echo $BASHPID | grep -c '^[0-9]*$'; echo $0; echo $SHLVL; bash -c 'echo $SHLVL $0'; bash -c 'bash -c "echo \$SHLVL"'; bash -c 'exit 5'; echo $?; bash -c 'kill -TERM $$'; echo $?
2
1
-bash
1
2 bash
3
5
143
$ printf 'import time\nn = 0\nwhile True:\n    n += 1\n    print("tick", n, flush=True)\n    time.sleep(1)\n' > tick.py; python3 tick.py
%w 2.5
%z
tick 1
tick 2
tick 3
^Z
[1]+  Stopped                 python3 tick.py
$ echo $?; jobs; jobs -l | sed 's/[0-9][0-9][0-9][0-9]/PID/'; ps -o stat,comm | grep python
148
[1]+  Stopped                 python3 tick.py
[1]+  PID Stopped                 python3 tick.py
T    python3
$ sleep 2; echo nothing ticked
nothing ticked
$ bg
%w 2.2
%< fg
%w 1.5
%z
[1]+ python3 tick.py &
pi@raspberrypi:~ $ tick 4
tick 5
tick 6
fg
python3 tick.py
tick 7
tick 8
^Z
[1]+  Stopped                 python3 tick.py
$ jobs; kill %1; sleep 0.2; jobs
[1]+  Stopped                 python3 tick.py
[1]+  Terminated              python3 tick.py
$ python3 tick.py
%w 1.5
%z
tick 1
tick 2
^Z
[1]+  Stopped                 python3 tick.py
$ sleep 60 &
[2] ~
$ jobs; bg %2; bg %1 > /dev/null; sleep 0.1; jobs | cut -c1-30; kill -STOP %1; sleep 0.1; jobs | cut -c1-30
[1]+  Stopped                 python3 tick.py
[2]-  Running                 sleep 60 &
-bash: bg: job 2 already in background
[1]-  Running                 
[2]+  Running                 

[1]+  Stopped                 python3 tick.py
[1]+  Stopped                 
[2]-  Running                 
$ fg %1
%w 1.2
%c
python3 tick.py
tick 3
tick 4
^CTraceback (most recent call last):
  File "/home/pi/tick.py", line 6, in <module>
    time.sleep(1)
KeyboardInterrupt

$ jobs; kill %2; sleep 0.2
[2]+  Running                 sleep 60 &
[2]+  Terminated              sleep 60
$ a=$(date +%s.%N); sleep 2; b=$(date +%s.%N); echo "$a $b" | awk '{ printf "%.1f s\n", $2 - $1 }'
%w 0.5
%z
^Z
(the lab's shell can stop only a program that runs by itself, such as python3 ...: this goes on. Ctrl+C ends it)
2.0 s
$ python3 tick.py | cat
%w 1.5
%z
%w 1.5
%c
tick 1
tick 2
^Z
(the lab's shell can stop only a program that runs by itself, such as python3 ...: this goes on. Ctrl+C ends it)
tick 3
tick 4
^CTraceback (most recent call last):
  File "/home/pi/tick.py", line 6, in <module>
    time.sleep(1)
KeyboardInterrupt

$ echo $?; for i in 1 2 3; do python3 tick.py; echo round $i; done; echo after the loop
%w 0.5
%z
130
tick 1
^Z
[1]+  Stopped                 python3 tick.py
after the loop
$ kill %1; printf 'import signal, time\ndef heard(n, f):\n    print("heard", n, flush=True)\nsignal.signal(signal.SIGUSR1, heard)\nt = time.time()\ntime.sleep(2)\nprint(round(time.time() - t, 1))\n' > heard.py
[1]+  Terminated              python3 tick.py
$ python3 heard.py & sleep 0.5; kill -USR1 $!; wait
[1] ~
heard 10
2.0
[1]+  Done                    python3 heard.py
$ a=$(date +%s.%N); python3 -c 'import time; time.sleep(30)'; echo not reached
%w 0.7
%c
^CTraceback (most recent call last):
  File "<string>", line 1, in <module>
    import time; time.sleep(30)
KeyboardInterrupt

$ echo $?; b=$(date +%s.%N); echo "$a $b" | awk '{ print ($2 - $1 < 2 ? "at once" : "late") }'
130
at once
$ python3 -c 'input()'
%w 0.5
%c
^CTraceback (most recent call last):
  File "<string>", line 1, in <module>
    input()
KeyboardInterrupt

$ echo $?; python3 -c 'import signal; signal.pause()'
%w 0.5
%c
130
^CTraceback (most recent call last):
  File "<string>", line 1, in <module>
    import signal; signal.pause()
KeyboardInterrupt

$ echo $?; python3 -c 'input("? ")'
%w 0.5
%d
130
? Traceback (most recent call last):
  File "<string>", line 1, in <module>
    input("? ")
EOFError: EOF when reading a line
$ echo $?
1
$ python3 tick.py
%w 0.5
%z
tick 1
^Z
[1]+  Stopped                 python3 tick.py
$ exit
logout
There are stopped jobs.
$ echo again; exit
again
logout
There are stopped jobs.
$ jobs; exit
[1]+  Stopped                 python3 tick.py
logout
$ time python3 -c 'import time; time.sleep(30)' 2> /dev/null
%w 2
%c
^C

real	0m2.~s
user	0m~s
sys	0m~s
$ printf 'import time\ntry:\n    time.sleep(30)\nexcept KeyboardInterrupt:\n    print("stopped early")\n' > nap.py; SECONDS=0; python3 nap.py
%w 1.5
%c
^Cstopped early
$ echo $? $((SECONDS < 5)); python3 -c 'import time; time.sleep(30)' 2>&1 | cat &
0 1
[1] ~
$ sleep 0.5; pkill -INT python3; sleep 0.5; echo after; rm nap.py
Traceback (most recent call last):
  File "<string>", line 1, in <module>
    import time; time.sleep(30)
KeyboardInterrupt
[1]+  Done                    python3 -c 'import time; time.sleep(30)' 2>&1 | cat
after
$ python3 -q
%< while True: pass
%< 
%w 0.5
%c
%< 1 + 1
%c
%d
>>> while True: pass
... 
^CTraceback (most recent call last):
  File "<stdin>", line 1, in <module>
KeyboardInterrupt
>>> 1 + 1
2
>>> ^C
KeyboardInterrupt
>>> 
$ printf 'import time\nprint("started", flush=True)\ntime.sleep(30)\n' > late.py; python3 late.py > late.log 2>&1 & sleep 0.5; ps -o pid,comm | grep -c bash; echo $(($! == $(pgrep -f late.py))); jobs; kill $!; wait 2> /dev/null; cat late.log; jobs
[1] ~
1
1
[1]+  Running                 python3 late.py > late.log 2>&1 &
started
)_"
    R"_($ python3 -c 'import time; time.sleep(30)'
%w 1.5
%z
^Z
[1]+  Stopped                 python3 -c 'import time; time.sleep(30)'
$ kill %%; wait %% 2> /dev/null; jobs | grep -c Stopped
0
)_";

const char* const kSessionFiles = R"_($ pwd; ls; ls -a; mkdir -p work/deep/er; cd work; pwd; cd ..; cd -; cd; pwd; cd /nowhere; echo $?
/home/pi
main.py
.  ..  main.py
/home/pi/work
/home/pi/work
/home/pi
-bash: cd: /nowhere: No such file or directory
1
$ printf 'banana\napple\ncherry\napple\n' > fruit.txt; cat fruit.txt; cat -n fruit.txt; wc fruit.txt; wc -l < fruit.txt
banana
apple
cherry
apple
     1	banana
     2	apple
     3	cherry
     4	apple
 4  4 26 fruit.txt
4
$ sort fruit.txt; sort -r fruit.txt | head -2; sort -u fruit.txt | tail -1; sort fruit.txt | uniq -c; sort fruit.txt | uniq -d
apple
apple
banana
cherry
cherry
banana
cherry
      2 apple
      1 banana
      1 cherry
apple
$ grep apple fruit.txt; grep -n an fruit.txt; grep -c apple fruit.txt; grep -v apple fruit.txt; grep -i APPLE fruit.txt | wc -l; grep -o 'an' fruit.txt; grep -q cherry fruit.txt; echo $?; grep pear fruit.txt; echo $?
apple
apple
1:banana
2
banana
cherry
2
an
an
0
1
$ grep -E '^(a|c)' fruit.txt | sort -u; grep -rn cherry .; grep -l apple *.txt; grep -w app fruit.txt; echo $?; grep apple nofile; echo $?
apple
cherry
./fruit.txt:3:cherry
fruit.txt
1
grep: nofile: No such file or directory
2
$ head -n 2 fruit.txt; tail -n 1 fruit.txt; head -c 3 fruit.txt; echo; tail -n +3 fruit.txt; head -n -3 fruit.txt
banana
apple
apple
ban
cherry
apple
banana
$ cut -c1-3 fruit.txt | paste -sd,; echo "a:b:c" | cut -d: -f2; echo "a:b:c" | cut -d: -f1,3; echo "a b c" | cut -d' ' -f2-; echo abc | rev; echo "hello" | tr a-y b-z; echo "a  b" | tr -s ' '; echo hello | tr -d l
ban,app,che,app
b
a:c
b c
cba
ifmmp
a b
heo
$ cp fruit.txt copy.txt; mv copy.txt moved.txt; ls; cp fruit.txt work/; ls work; rm moved.txt; rm moved.txt; echo $?; rm -f moved.txt; echo $?
fruit.txt  main.py  moved.txt  work
deep  fruit.txt
rm: cannot remove 'moved.txt': No such file or directory
1
0
$ cp nofile x; mv nofile x; mkdir work; rmdir work; rm work; cp work other; cat work; touch /etc/new
cp: cannot stat 'nofile': No such file or directory
mv: cannot stat 'nofile': No such file or directory
mkdir: cannot create directory <U+2018>work<U+2019>: File exists
rmdir: failed to remove 'work': Directory not empty
rm: cannot remove 'work': Is a directory
cp: -r not specified; omitting directory 'work'
cat: work: Is a directory
touch: cannot touch '/etc/new': Permission denied
$ cp -r work backup; find . -name '*.txt' | sort; find work -type d | sort; find . -maxdepth 1 -type f -name 'f*'; rm -r backup; ls
./backup/fruit.txt
./fruit.txt
./work/fruit.txt
work
work/deep
work/deep/er
./fruit.txt
fruit.txt  main.py  work
$ ls -l fruit.txt; ls -ld work; chmod 600 fruit.txt; ls -l fruit.txt; chmod +x fruit.txt; ls -l fruit.txt | cut -c1-10; chmod u-x,go+r fruit.txt; stat -c '%a %s %n %U' fruit.txt
-rw-r--r-- 1 pi pi 26 Jan  1 12:00 fruit.txt
drwxr-xr-x 3 pi pi 4096 Jan  1 12:00 work
-rw------- 1 pi pi 26 Jan  1 12:00 fruit.txt
-rwx--x--x
655 26 fruit.txt pi
$ ls -1; ls work/deep; ls *.py; ls nofile; echo $?; ls -la work | head -3; ls -R work | head -4
fruit.txt
main.py
work
er
main.py
ls: cannot access 'nofile': No such file or directory
2
total 16
drwxr-xr-x 3 pi pi 4096 Jan  1 12:00 .
drwx------ 3 pi pi 4096 Jan  1 12:00 ..
work:
deep
fruit.txt

$ echo "one two three" > w.txt; wc -w w.txt; wc -c w.txt; echo -n abc | wc -c; basename /a/b/c.txt; basename /a/b/c.txt .txt; dirname /a/b/c.txt; realpath work/../fruit.txt; readlink -f .
3 w.txt
14 w.txt
3
c.txt
c
/a/b
/home/pi/fruit.txt
/home/pi
$ seq 3; seq 2 5 | paste -sd' '; seq 10 -3 1 | tr '\n' ' '; echo; seq -w 8 10 | paste -sd,; seq 1 0.5 2 | paste -sd' '
1
2
3
2 3 4 5
10 7 4 1 
08,09,10
1.0 1.5 2.0
$ echo hello | tee t1.txt t2.txt; cat t1.txt t2.txt; echo more | tee -a t1.txt > /dev/null; wc -l t1.txt; echo "a b c" | xargs -n 1 echo item; ls *.txt | xargs wc -l | tail -1; find . -name 't?.txt' | sort | xargs rm; ls t?.txt
hello
hello
hello
2 t1.txt
item a
item b
item c
 8 total
ls: cannot access 't?.txt': No such file or directory
$ printf 'a\nb\nc\n' > one.txt; printf 'a\nx\nc\nd\n' > two.txt; diff one.txt two.txt; echo $?; diff one.txt one.txt; echo $?; cmp one.txt two.txt; comm -12 one.txt two.txt; printf 'a\nc\nd\nx\n' > three.txt; comm -12 one.txt three.txt; comm -3 one.txt three.txt; comm one.txt
2c2
< b
---
> x
3a4
> d
1
0
one.txt two.txt differ: byte 3, line 2
a
comm: file 2 is not in sorted order
comm: input is not in sorted order
a
c
b
	d
	x
comm: missing operand after <U+2018>one.txt<U+2019>
Try 'comm --help' for more information.
$ diff -u one.txt two.txt | tail -n +3; md5sum one.txt; sha256sum one.txt | cut -c1-16; echo -n abc | md5sum; echo -n abc | base64; echo YWJj | base64 -d; echo
@@ -1,3 +1,4 @@
 a
-b
+x
 c
+d
40c53c58fdafacc83cfff6ee3d2f6d69  one.txt
880553fca8fcea94
900150983cd24fb0d6963f7d28e17f72  -
YWJj
abc
$ echo -e "3 c\n1 a\n2 b" | sort -n | head -1; echo -e "b 2\na 10\nc 1" | sort -k2 -n | cut -d' ' -f1 | paste -sd '\0'; echo -e "x,3\ny,1" | sort -t, -k2 | head -1; printf '10\n9\n100\n' | sort; printf '10\n9\n100\n' | sort -n | paste -sd' '
1 a
cba
y,1
10
100
9
9 10 100
$ tac one.txt | paste -sd' '; nl one.txt | head -1; fold -w 3 <<< abcdefgh; expand <<< "a	b" | tr ' ' .; echo "  trim  " | xargs; yes ok | head -2; echo abc | od -c | head -1; echo AB | xxd
c b a
     1	a
abc
def
gh
a.......b
trim
ok
ok
0000000   a   b   c  \n
00000000: 4142 0a                                  AB.
$ du -sh work | cut -f2; df -h / | tail -1 | awk '{print $1, $6}'; touch -d '2025-06-01 10:00' old.txt; ls -l old.txt | cut -d' ' -f6-; date -r old.txt +%Y-%m-%d; [ old.txt -ot fruit.txt ] && echo older; file fruit.txt main.py work
work
/dev/mmcblk0p2 /
Jun  1  2025 old.txt
2025-06-01
older
fruit.txt: ASCII text
main.py:   Python script, ASCII text executable
work:      directory
$ ln -s fruit.txt link.txt; echo $?; ln fruit.txt hard.txt; echo $?
ln: (the lab's files have no links: copy the file with cp instead)
1
ln: (the lab's files have no links: copy the file with cp instead)
1
$ date +%Y-%m-%d; date +%H:%M; date -d '2026-03-01' +%A; date -d @0 +%Y; date -u +%Z; date +%s | cut -c1-6; cal 1 2026 | head -3
2026-01-01
12:00
Sunday
1970
UTC
176726
    January 2026
Su Mo Tu We Th Fr Sa
             1  2  3
$ sleep 0.5; time sleep 0.2 | cat; which ls python3 nothing; echo $?; whoami; id -u; id -un; hostname; echo $HOSTNAME; nproc; arch

real	0m0.2~s
user	0m0.0~s
sys	0m0.0~s
/usr/bin/ls
/usr/bin/python3
1
pi
1000
pi
raspberrypi
raspberrypi
4
aarch64
$ echo abcdefghij | fold -w 4; printf 'a\tb\n' | expand -t 4 | tr ' ' .; printf 'name size\nmain.py 120\nx 7\n' | column -t; factor 84 97; shuf -i 5-5; echo hello | od -c; echo hello | od -An -tx1
abcd
efgh
ij
a...b
name     size
main.py  120
x        7
84: 2 2 3 7
97: 97
5
0000000   h   e   l   l   o  \n
0000006
 68 65 6c 6c 6f 0a
$ echo 0123456789 | head -c 4; echo; echo 0123456789 | tail -c 4; echo abc | hexdump -C; echo abcd | hexdump | head -1
0123
789
00000000  61 62 63 0a                                       |abc.|
00000004
0000000 6261 6463 000a
$ date -d '2026-03-01' +%A; date -d '2026-03-01 10:30' '+%d.%m.%Y %H:%M:%S'; date -d tomorrow +%F; date -d yesterday +%F; date -d '2 days ago' +%F; date -d 'next week' +%F; date -d '+1 month' +%F; date -d '1 Jan 2027' +%j; date -d 'Feb 28, 2028 + 1 day' +%F
Sunday
01.03.2026 10:30:00
2026-01-02
2025-12-31
2025-12-30
2026-01-08
2026-02-01
001
2028-02-29
$ date -d nonsense; echo $?; date -d '2026-01-01 18:05' '+%I:%M %p %a %b %e %y %T %D %R %u %U'; date -d 'friday' +%F; date -d 'last monday' +%F; date -d '10:15 tomorrow' '+%F %T'; date -s '2030-01-01' > /dev/null; echo $?
date: invalid date <U+2018>nonsense<U+2019>
1
06:05 PM Thu Jan  1 26 18:05:00 01/01/26 18:05 4 00
2026-01-02
2025-12-29
2026-01-02 10:15:00
date: cannot set date: Operation not permitted
1
$ touch -t 202412241830 eve.txt; ls -l eve.txt | cut -d' ' -f6-; date -r eve.txt '+%F %R'; touch -d 'yesterday' y.txt; date -r y.txt +%F; touch -d nonsense z.txt; ls z.txt; touch eve.txt; date -r eve.txt +%F
Dec 24  2024 eve.txt
2024-12-24 18:30
2025-12-31
touch: invalid date format <U+2018>nonsense<U+2019>
ls: cannot access 'z.txt': No such file or directory
2026-01-01
$ stat -c '%A %h %U %n' . .. / /tmp /root /etc/passwd /usr/bin/python3; ls -l /dev/null; mkdir work/second; stat -c '%h' work; rmdir work/second; stat -c '%h' work
drwx------ 3 pi .
drwxr-xr-x 3 root ..
drwxr-xr-x ~ root /
drwxrwxrwt ~ root /tmp
drwx------ 2 root /root
-rw-r--r-- 1 root /etc/passwd
-rwxr-xr-x 1 root /usr/bin/python3
crw-rw-rw- 1 root root 1, 3 Jan  1 11:58 /dev/null
4
3
$ tar -czf x.tgz work; echo $?; nosuch --help; echo $?
-bash: tar: (a real Raspberry Pi has this command, the lab's does not:  help  lists the ones that it has)
127
-bash: nosuch: command not found
127
)_";

const char* const kSessionText = R"_($ printf 'alice 30 london\nbob 25 paris\ncarol 35 london\ndave 25 rome\n' > people.txt; awk '{print $1}' people.txt | paste -sd,; awk '{print $2, $1}' people.txt | head -2; awk '{print NR": "$0}' people.txt | tail -1; awk 'END {print NR}' people.txt
alice,bob,carol,dave
30 alice
25 bob
4: dave 25 rome
4
$ awk '$2 > 26' people.txt; awk '$3 == "london" {print $1}' people.txt; awk '/^b/ {print $3}' people.txt; awk '!/london/ {n++} END {print n}' people.txt; awk 'NR == 2, NR == 3 {print $1}' people.txt
alice 30 london
carol 35 london
alice
carol
paris
2
bob
carol
$ awk '{s += $2} END {print s, s / NR}' people.txt; awk '{a[$3]++} END {for (k in a) print k, a[k]}' people.txt | sort; awk 'BEGIN {print 1 / 3; printf "%.2f %5d|%-5s|%s\n", 3.14159, 42, "ab", "end"}'; awk 'BEGIN {print length("hello"), substr("hello", 2, 3), index("hello", "l"), toupper("abc"), tolower("ABC")}'
115 28.75
london 2
paris 1
rome 1
0.333333
3.14    42|ab   |end
5 ell 3 ABC abc
$ echo "a:b:c" | awk -F: '{print $2, NF}'; echo "a b c" | awk '{$2 = "X"; print}'; echo "a b c" | awk -v OFS=- '{$1 = $1; print}'; awk -v n=3 'BEGIN {for (i = 1; i <= n; i++) printf "%d ", i * i; print ""}'; echo "x=1,y=2" | awk -F'[=,]' '{print $2 + $4}'
b 3
a X c
a-b-c
1 4 9 
3
$ awk 'BEGIN {n = split("a,b,c", p, ","); print n, p[1], p[3]; s = "hello world"; gsub(/o/, "0", s); print s; sub(/h/, "J", s); print s; if (s ~ /^J/) print "match"; print (3 > 2 ? "yes" : "no")}'
3 a c
hell0 w0rld
Jell0 w0rld
match
yes
$ awk '{print $NF}' people.txt | sort -u | wc -l; awk 'length($1) > 3 {print $1}' people.txt; awk '{print > "out_" $3 ".txt"}' people.txt; cat out_london.txt; awk 'BEGIN {while ((getline line < "people.txt") > 0) n++; print n}'; awk 'NR % 2' people.txt | wc -l
3
alice
carol
dave
alice 30 london
carol 35 london
4
2
$ awk '{printf "%s%s", sep, $1; sep = ","} END {print ""}' people.txt; awk 'BEGIN {x["a"] = 1; delete x["a"]; print length(x); print substr("abc", 0), int(3.9), int(-3.9), 7 % 3, 2 ^ 10, 2 ** 3}'; awk 'BEGIN {printf "%c%c %x %o %e\n", 72, "i", 255, 8, 1234.5}'
alice,bob,carol,dave
0
abc 3 -3 1 1024 8
Hi ff 10 1.234500e+03
$ echo "one two" | awk '{print toupper(substr($1, 1, 1)) substr($1, 2)}'; awk 'BEGIN {print "a" "b", 1 " " 2, 1 + "3x", "10" + 5, 1 == 1.0, "a" < "b"}'; awk 'function sq(x) {return x * x} BEGIN {print sq(7)}'; awk 'BEGIN {print ENVIRON["HOME"], ARGC, ARGV[1]}' x y; awk '{print' people.txt; echo $?
One
ab 1 2 4 15 1 1
49
/home/pi 3 x
~
2
$ sed 's/london/LONDON/' people.txt | head -1; sed -n '2p' people.txt; sed '1d;$d' people.txt; sed -n '/bob/,/carol/p' people.txt | wc -l; sed 's/ /,/g' people.txt | tail -1; sed -e 's/a/A/' -e 's/o/O/' people.txt | head -2
alice 30 LONDON
bob 25 paris
bob 25 paris
carol 35 london
2
dave,25,rome
Alice 30 lOndon
bOb 25 pAris
$ sed 's/\([a-z]*\) \([0-9]*\)/\2 \1/' people.txt | head -1; sed -E 's/([a-z]+) ([0-9]+)/\2 \1/' people.txt | head -1; sed 's/[0-9]\+/<&>/' people.txt | head -1; sed '/paris/d' people.txt | wc -l; sed -n '$=' people.txt; sed '2q' people.txt | wc -l
30 alice london
30 alice london
alice <30> london
3
4
2
$ cp people.txt p2.txt; sed -i 's/rome/ROME/' p2.txt; tail -1 p2.txt; sed -i '1i header line' p2.txt; head -2 p2.txt; sed -i '$a last line' p2.txt; tail -1 p2.txt; sed '2,3!d' people.txt; sed 's/o/0/2' people.txt | sed -n '1p;3p'; sed 'y/abc/ABC/' people.txt | head -1
dave 25 ROME
header line
alice 30 london
last line
bob 25 paris
carol 35 london
alice 30 lond0n
carol 35 l0ndon
AliCe 30 london
$ echo "hello world" | sed 's/world/there/; s/hello/Hi/'; echo "path/to/file" | sed 's|/|-|g'; echo "  padded  " | sed 's/^ *//; s/ *$//' | tr ' ' _; echo abc | sed 's/b/\n/' | wc -l; echo "aaa" | sed 's/a/b/g'; echo "Hello" | sed 's/hello/x/I'; printf 'a\n\nb\n' | sed '/^$/d' | wc -l
Hi there
path-to-file
padded
2
bbb
x
2
$ sed -n '/london/{s/ .*//;p}' people.txt; sed '1!G;h;$!d' people.txt | head -1; sed = people.txt | sed 'N;s/\n/ /' | tail -1; sed 's/x/y/' nofile; echo $?; echo abc | sed 's/b'; echo $?
alice
carol
dave 25 rome
4 dave 25 rome
sed: can't read nofile: No such file or directory
2
sed: -e expression #1, char 3: unterminated `s' command
1
$ echo "3 + 4 * 2" | bc; echo "scale=3; 10 / 3" | bc; echo "2 ^ 16" | bc; echo "sqrt(2)" | bc -l | cut -c1-8; echo "10 > 3" | bc; echo "obase=2; 10" | bc; echo "obase=16; 255" | bc; echo "ibase=16; FF" | bc
11
3.333
65536
1.414213
1
1010
FF
255
$ expr 3 + 4; expr 10 / 3; expr 10 % 3; expr 2 \* 6; expr length hello; expr substr hello 2 3; expr hello : 'h.*o'; expr 5 \> 3; expr 1 = 2; echo $?; expr abc : 'a\(.\)c'; expr index hello l
7
3
1
12
5
ell
5
1
0
1
b
3
$ printf 'b 2\na 1\nc 3\n' | sort -k2 -rn | head -1; printf 'x\ny\nx\nz\nx\n' | sort | uniq -c | sort -rn | head -1; printf 'B\na\nC\n' | sort; printf 'B\na\nC\n' | sort -f | paste -sd' '; printf '1.5\n1.25\n10\n' | sort -g | paste -sd' '; printf 'a b\na a\n' | sort -k2,2 | head -1; printf '3\n1\n2\n' | sort -c; echo $?
c 3
      3 x
a
B
C
a B C
1.25 1.5 10
a a
sort: -:2: disorder: 1
1
$ echo "Hello World" | tr 'A-Z' 'a-z'; echo "hello" | tr -d 'l' | tr 'a-z' 'A-Z'; echo "a,b;c" | tr ',;' '  '; echo "hello 123" | tr -cd '0-9\n'; echo "aabbcc" | tr -s 'ab'; echo hello | tr '[:lower:]' '[:upper:]'; echo "tab	sep" | tr '\t' ' '; echo abc | tr abc x
hello world
HEO
a b c
123
abcc
HELLO
tab sep
xxx
$ printf 'k1=v1\nk2=v2\n' | cut -d= -f2 | paste -sd+; echo "abcdef" | cut -c2-4; echo "abcdef" | cut -c-2,5-; echo "a,b,c,d" | cut -d, -f1,3 --output-delimiter=' '; echo "no delimiter" | cut -d, -f2; echo "no delimiter" | cut -s -d, -f2 | wc -l; echo "a b" | cut -f2
v1+v2
bcd
abef
a c
no delimiter
0
a b
$ printf 'one\ntwo\nthree\n' | grep -n -A1 one; printf 'one\ntwo\nthree\n' | grep -B1 three | head -1; printf 'a1\nb2\nc3\n' | grep -E '[ab][0-9]' | wc -l; echo "foo bar" | grep -o '[a-z]*' | wc -l; echo abc | grep -c .; echo "a.b" | grep -F 'a.b'; echo "axb" | grep -F 'a.b'; echo $?; printf 'x\n' | grep -x x; echo "The End" | grep -iw end
1:one
2-two
two
2
2
1
a.b
1
x
The End
$ echo "one two three" | xargs -n 2; printf 'a\nb\n' | xargs -I{} echo "<{}>"; echo "1 2 3" | xargs; printf '%s\n' f1 f2 | xargs touch; ls f1 f2; echo | xargs echo none; echo "a b" | xargs -n1 | wc -l; seq 3 | xargs -I N sh -c 'echo $((N * 2))' | paste -sd,
one two
three
<a>
<b>
1 2 3
f1  f2
none
2
2,4,6
$ printf 'x y\n' | while read a b; do echo "$b $a"; done; printf 'l1\nl2\n' | while IFS= read -r line; do echo "[$line]"; done; while read n; do s=$((s + n)); done < <(seq 4); echo $s; cat people.txt | wc -l | tr -d ' '; tr -d '\n' < people.txt | wc -c
y x
[l1]
[l2]
10
4
54
)_";

const char* const kSessionSystem = R"_($ uname -a; uname -r; uname -m; uname -s -n; hostname; whoami; id; groups
Linux raspberrypi 6.12.47+rpt-rpi-v8 #1 SMP PREEMPT Debian 1:6.12.47-1+rpt1 (2025-09-16) aarch64 GNU/Linux
6.12.47+rpt-rpi-v8
aarch64
Linux raspberrypi
raspberrypi
pi
uid=1000(pi) gid=1000(pi) groups=1000(pi),4(adm),20(dialout),24(cdrom),27(sudo),29(audio),44(video),46(plugdev),60(games),100(users),102(input),105(render),106(netdev),993(gpio),994(i2c),995(spi)
pi adm dialout cdrom sudo audio video plugdev games users input render netdev gpio i2c spi
$ head -4 /etc/os-release; cat /etc/debian_version; cat /etc/hostname; lsb_release -a; cat /etc/issue
PRETTY_NAME="Debian GNU/Linux 13 (trixie)"
NAME="Debian GNU/Linux"
VERSION_ID="13"
VERSION="13 (trixie)"
13.1
raspberrypi
No LSB modules are available.
Distributor ID:	Debian
Description:	Debian GNU/Linux 13 (trixie)
Release:	13
Codename:	trixie
Debian GNU/Linux 13 \n \l

$ grep -E 'Model|Revision|Serial' /proc/cpuinfo; cat /proc/device-tree/model; echo; tr -d '\0' < /sys/firmware/devicetree/base/model; echo; grep -c processor /proc/cpuinfo
Revision	: c03114
Serial		: 10000000c1c0a5ed
Model		: Raspberry Pi 4 Model B Rev 1.4
Raspberry Pi 4 Model B Rev 1.4<U+0000>
Raspberry Pi 4 Model B Rev 1.4
4
$ vcgencmd measure_temp; vcgencmd get_throttled; vcgencmd measure_volts; vcgencmd get_mem gpu; vcgencmd get_mem arm; vcgencmd version | head -2; cat /sys/class/thermal/thermal_zone0/temp; vcgencmd nosuch
temp=48.3'C
throttled=0x0
volt=0.8600V
gpu=76M
arm=948M
Sep 16 2025 13:02:05 
Copyright (c) 2012 Broadcom
482~
error=1 error_msg="Command not registered"
$ free -h; free -m | head -2; head -3 /proc/meminfo; df -h /; df -h | head -4; lsblk
               total        used        free      shared  buff/cache   available
Mem:           3.7Gi       421Mi       2.9Gi          0B       421Mi       3.3Gi
Swap:          511Mi          0B       511Mi
               total        used        free      shared  buff/cache   available
Mem:            3794         421        2950           0         421        3372
MemTotal:       3885056 kB
MemFree:        3021704 kB
MemAvailable:   3453376 kB
Filesystem      Size  Used Avail Use% Mounted on
/dev/mmcblk0p2   29G  5.6G   23G  20% /
Filesystem      Size  Used Avail Use% Mounted on
/dev/mmcblk0p2   29G  5.6G   23G  20% /
devtmpfs        1.6G     0  1.6G   0% /dev
tmpfs           1.9G     0  1.9G   0% /dev/shm
NAME        MAJ:MIN RM  SIZE RO TYPE MOUNTPOINTS
mmcblk0     179:0    0 29.7G  0 disk 
<U+251C><U+2500>mmcblk0p1 179:1    0  512M  0 part /boot/firmware
<U+2514><U+2500>mmcblk0p2 179:2    0 29.2G  0 part /
$ uptime; cat /proc/uptime; cat /proc/loadavg; nproc; lscpu | head -9; getconf LONG_BIT; arch
 12:00:00 up 1 min,  1 user,  load average: 0.12, 0.08, 0.05
61.12 224.11
0.12 0.08 0.05 1/215 1289
4
Architecture:                aarch64
  CPU op-mode(s):            32-bit, 64-bit
  Byte Order:                Little Endian
CPU(s):                      4
  On-line CPU(s) list:       0-3
Vendor ID:                   ARM
  Model name:                Cortex-A72
    Model:                   3
    Thread(s) per core:      1
64
aarch64
$ date; date -u +%F; timedatectl | head -4; cat /etc/timezone; cal | head -3
Thu  1 Jan 12:00:00 UTC 2026
2026-01-01
               Local time: Thu 2026-01-01 12:00:00 UTC
           Universal time: Thu 2026-01-01 12:00:00 UTC
                 RTC time: n/a
                Time zone: Etc/UTC (UTC, +0000)
Etc/UTC
    January 2026
Su Mo Tu We Th Fr Sa
             1  2  3
$ ps aux | head -5; ps -ef | head -3; ps; pstree
USER         PID %CPU %MEM    VSZ   RSS TTY      STAT START   TIME COMMAND
root           1  0.0  0.3 168692 11264 ?        Ss   11:58   0:00 /sbin/init
root           2  0.0  0.0      0     0 ?        S    11:58   0:00 [kthreadd]
root         312  0.0  0.3  41120 13440 ?        Ss   11:58   0:00 /usr/lib/systemd/systemd-journald
root         350  0.0  0.2  27484  6912 ?        Ss   11:58   0:00 /usr/lib/systemd/systemd-udevd
UID          PID    PPID  C STIME TTY          TIME CMD
root           1       0  0 11:58 ?        00:00:00 /sbin/init
root           2       0  0 11:58 ?        00:00:00 [kthreadd]
    PID TTY          TIME CMD
   1140 tty1     00:00:00 bash
   1141 tty1     00:00:00 ps
-bash: pstree: (a real Raspberry Pi has this command, the lab's does not:  help  lists the ones that it has)
$ env | sort | head -8; echo $PATH; echo $SHELL $TERM $LANG $HOME $USER $PWD; tty; stty size; locale | head -2
HOME=/home/pi
LANG=en_GB.UTF-8
LOGNAME=pi
PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin:/usr/local/games:/usr/games
SHELL=/bin/bash
SHLVL=1
TERM=linux
USER=pi
/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin:/usr/local/games:/usr/games
/bin/bash linux en_GB.UTF-8 /home/pi pi /home/pi
/dev/tty1
24 80
-bash: locale: (a real Raspberry Pi has this command, the lab's does not:  help  lists the ones that it has)
$ ls /; ls /home /boot/firmware | head -12; ls -ld /tmp /root /home/pi /; ls /dev | head -8; ls /proc | tail -6
bin   dev  home  media  opt   root  sbin  sys  usr
boot  etc  lib   mnt    proc  run   srv   tmp  var
/boot/firmware:
cmdline.txt
config.txt

/home:
pi
drwxr-xr-x 17 root root 4096 Oct  1 00:00 /
drwx------  2 pi   pi   4096 Jan  1 11:00 /home/pi
drwx------  2 root root 4096 Oct  1 00:00 /root
drwxrwxrwt  2 root root 4096 Jan  1 11:58 /tmp
console
full
gpiochip0
gpiomem
i2c-1
mmcblk0
mmcblk0p1
mmcblk0p2
mounts
self
stat
swaps
uptime
version
$ head -5 /boot/firmware/config.txt; cat /boot/firmware/cmdline.txt; cat /etc/fstab; mount | head -3; cat /proc/version; cat /proc/cmdline
# For more options and information see
# http://rptl.io/configtxt
# Some settings may impact device functionality. See link above for details

# Uncomment some or all of these to enable the optional hardware interfaces
console=serial0,115200 console=tty1 root=PARTUUID=c1c0a5ed-02 rootfstype=ext4 fsck.repair=yes rootwait quiet
proc            /proc           proc    defaults          0       0
PARTUUID=c1c0a5ed-01  /boot/firmware  vfat    defaults          0       2
PARTUUID=c1c0a5ed-02  /               ext4    defaults,noatime  0       1
/dev/mmcblk0p2 on / type ext4 (rw,noatime)
devtmpfs on /dev type devtmpfs (rw,relatime)
proc on /proc type proc (rw,relatime)
Linux version 6.12.47+rpt-rpi-v8 (aarch64-linux-gnu-gcc-14 (Debian 14.2.0-19) 14.2.0, GNU ld (GNU Binutils for Debian) 2.44) #1 SMP PREEMPT Debian 1:6.12.47-1+rpt1 (2025-09-16)
console=serial0,115200 console=tty1 root=PARTUUID=c1c0a5ed-02 rootfstype=ext4 fsck.repair=yes rootwait quiet
$ sudo whoami; sudo -l; sudo id; sudo head -1 /etc/shadow; cat /etc/shadow; grep -E '^(root|pi):' /etc/passwd; grep -E '^(gpio|i2c|spi|video|sudo):' /etc/group
root
User pi may run the following commands on raspberrypi:
    (ALL : ALL) ALL
    (ALL) NOPASSWD: ALL
uid=0(root) gid=0(root) groups=0(root)
root:*:20362:0:99999:7:::
cat: /etc/shadow: Permission denied
root:x:0:0:root:/root:/bin/bash
pi:x:1000:1000:,,,:/home/pi:/bin/bash
sudo:x:27:pi
video:x:44:pi
spi:x:995:pi
i2c:x:994:pi
gpio:x:993:pi
$ touch /etc/test; sudo touch /etc/test; ls -l /etc/test; sudo rm /etc/test; echo hi > /root/x; sudo sh -c 'echo hi > /root/x'; sudo cat /root/x; sudo rm /root/x; sudo -u pi whoami; sudo -i whoami
touch: cannot touch '/etc/test': Permission denied
-rw-r--r-- 1 root root 0 Jan  1 12:00 /etc/test
-bash: /root/x: Permission denied
hi
pi
root
$ raspi-config nonint get_i2c; sudo raspi-config nonint do_i2c 0; raspi-config nonint get_i2c; raspi-config nonint get_spi; raspi-config nonint get_camera; raspi-config nonint get_hostname; raspi-config
0
0
0
0
raspberrypi
Script must be run as root. Try 'sudo raspi-config'
$ dmesg | head -3; dmesg | tail -2; lsusb; lsmod | head -4; lspci; lshw 2>&1 | head -2
[    0.000000] Booting Linux on physical CPU 0x0000000000 [0x410fd083]
[    0.000000] Linux version 6.12.47+rpt-rpi-v8 (serge@raspberrypi.com) (aarch64-linux-gnu-gcc-14 (Debian 14.2.0-19) 14.2.0, GNU ld (GNU Binutils for Debian) 2.44) #1 SMP PREEMPT Debian 1:6.12.47-1+rpt1 (2025-09-16)
[    0.000000] Machine model: Raspberry Pi 4 Model B Rev 1.4
[    9.118000] Bluetooth: hci0: BCM: chip id 107
[   11.420000] systemd[1]: Reached target multi-user.target - Multi-User System.
Bus 001 Device 001: ID 1d6b:0002 Linux Foundation 2.0 root hub
Bus 002 Device 001: ID 1d6b:0003 Linux Foundation 3.0 root hub
Bus 001 Device 002: ID 2109:3431 VIA Labs, Inc. Hub
Module                  Size  Used by
brcmfmac_wcc           12288  0
brcmfmac              352256  1 brcmfmac_wcc
cfg80211              995328  1 brcmfmac
-bash: lspci: (a real Raspberry Pi has this command, the lab's does not:  help  lists the ones that it has)
-bash: lshw: command not found
$ which ls python3 bash nosuch; type cd ls ll python3 nosuch; command -v python3 cd; whereis python3; file /usr/bin/python3 /etc/hostname /home; ls -l /usr/bin/python3 /bin/sh
/usr/bin/ls
/usr/bin/python3
/usr/bin/bash
cd is a shell builtin
ls is hashed (/usr/bin/ls)
-bash: type: ll: not found
python3 is /usr/bin/python3
-bash: type: nosuch: not found
/usr/bin/python3
cd
-bash: whereis: (a real Raspberry Pi has this command, the lab's does not:  help  lists the ones that it has)
/usr/bin/python3: POSIX shell script, ASCII text executable
/etc/hostname:    ASCII text
/home:            directory
-rwxr-xr-x 1 root root 111 Oct  1 00:00 /bin/sh
-rwxr-xr-x 1 root root 116 Oct  1 00:00 /usr/bin/python3
$ history | tail -2; alias; help | head -2; man ls; whatis ls; clear; reset; echo after
   16  which ls python3 bash nosuch; type cd ls ll python3 nosuch; command -v python3 cd; whereis python3; file /usr/bin/python3 /etc/hostname /home; ls -l /usr/bin/python3 /bin/sh
   17  history | tail -2; alias; help | head -2; man ls; whatis ls; clear; reset; echo after
GNU bash, version 5.2.37(1)-release (aarch64-unknown-linux-gnu)
(This is the lab's own small shell. What it knows, besides the language of the shell itself:)
man: (the lab's Raspberry Pi has no manual pages.  help  lists the commands that it knows)
whatis: (the lab's Raspberry Pi has no manual pages.  help  lists the commands that it knows)
<U+001B>[H<U+001B>[2J<U+001B>[3J<U+001B>[H<U+001B>[2J<U+001B>[3Jafter
$ pinout | head -20; raspi-gpio get 17; pinctrl get 17; gpiodetect; gpioinfo | head -4
Description        : Raspberry Pi 4B rev 1.4
Revision           : c03114
SoC                : BCM2711
RAM                : 4GB
Storage            : MicroSD
USB ports          : 4 (of which 2 USB3)
Ethernet ports     : 1 (1000Mbps max. speed)
Wi-fi              : True
Bluetooth          : True
Camera ports (CSI) : 1
Display ports (DSI): 1

(the lab leaves out the drawing of the board that a real Raspberry Pi shows here)

J8:
   3V3  (1) (2)  5V    
 GPIO2  (3) (4)  5V    
 GPIO3  (5) (6)  GND   
 GPIO4  (7) (8)  GPIO14
   GND  (9) (10) GPIO15
raspi-gpio is deprecated - use `pinctrl` instead.
17: ip    pd | lo // GPIO17 = input
17: ip    pd | lo // GPIO17 = input
gpiochip0 [pinctrl-bcm2711] (58 lines)
gpiochip1 [raspberrypi-exp-gpio] (8 lines)
gpiochip0 - 58 lines:
	line   0:	"ID_SDA"        	input
	line   1:	"ID_SCL"        	input
	line   2:	"GPIO2"         	input
)_"
    R"_($ i2cdetect -y 1; i2cdetect -l; ls /dev/i2c* /dev/spi* /dev/video* /dev/ttyS0 /dev/serial0 2>&1; rpicam-hello --list-cameras; libcamera-hello --list-cameras
     0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f
00:                         -- -- -- -- -- -- -- -- 
10: -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- 
20: -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- 
30: -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- 
40: -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- 
50: -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- 
60: -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- 
70: -- -- -- -- -- -- -- --                         
i2c-1	i2c       	bcm2835 (i2c@7e804000)          	I2C adapter
ls: cannot access '/dev/video*': No such file or directory
/dev/i2c-1  /dev/serial0  /dev/spidev0.0  /dev/spidev0.1  /dev/ttyS0
No cameras available!
No cameras available!
$ su; su -; passwd; nano x.txt; apt update; sudo apt update; sudo apt install -y python3-smbus; sudo apt-get upgrade; dpkg -l | head -2; snap; wget; git clone x; ssh pi@x
su: (the lab's Raspberry Pi asks for no password: sudo works at once, as on a fresh Raspberry Pi OS)
su: (the lab's Raspberry Pi asks for no password: sudo works at once, as on a fresh Raspberry Pi OS)
passwd: (the lab's Raspberry Pi asks for no password: sudo works at once, as on a fresh Raspberry Pi OS)
nano: (the lab's terminal shows lines, not a whole screen, so nano cannot run in it. Edit the file in the lab's own editor, or write it here:  cat > x.txt <<'END'  and then its lines, and END on a line of its own)
Error: Could not open lock file /var/lib/apt/lists/lock - open (13: Permission denied)
Error: Unable to lock directory /var/lib/apt/lists/
apt: (the lab's Raspberry Pi has no archive of packages to install from. The libraries that the lab's Python knows are there already:  pip list  names them)
apt: (the lab's Raspberry Pi has no archive of packages to install from. The libraries that the lab's Python knows are there already:  pip list  names them)
apt-get: (the lab's Raspberry Pi has no archive of packages to install from. The libraries that the lab's Python knows are there already:  pip list  names them)
dpkg: (the lab's Raspberry Pi has no archive of packages to install from. The libraries that the lab's Python knows are there already:  pip list  names them)
snap: (the lab's Raspberry Pi has no archive of packages to install from. The libraries that the lab's Python knows are there already:  pip list  names them)
wget: missing URL
Usage: wget [OPTION]... [URL]...

Try `wget --help' for more options.
git: (the lab's Raspberry Pi is not connected to the internet outside the lab, so git has nothing to fetch from)
ssh: (the lab's Raspberry Pi has one terminal, this one: there is no other computer to log in from or to)
$ w; who; last | head -2; users; logname; finger; id -u; id -un; id -Gn; getent passwd pi; getent hosts localhost
 12:00:06 up 1 min,  1 user,  load average: 0.12, 0.08, 0.05
USER     TTY      FROM             LOGIN@   IDLE   JCPU   PCPU  WHAT
pi       tty1     -                11:59    0.00s  0.05s  0.00s w
pi       tty1         2026-01-01 11:59
-bash: last: (a real Raspberry Pi has this command, the lab's does not:  help  lists the ones that it has)
-bash: users: (a real Raspberry Pi has this command, the lab's does not:  help  lists the ones that it has)
-bash: logname: (a real Raspberry Pi has this command, the lab's does not:  help  lists the ones that it has)
-bash: finger: command not found
1000
pi
pi adm dialout cdrom sudo audio video plugdev games users input render netdev gpio i2c spi
pi:x:1000:1000:,,,:/home/pi:/bin/bash
127.0.0.1       localhost
$ ulimit -n; ulimit -a | head -3; umask; sysctl kernel.hostname; sysctl -n vm.swappiness; cat /proc/sys/kernel/osrelease; swapon --show; cat /proc/swaps
1024
real-time non-blocking time  (microseconds, -R) unlimited
core file size              (blocks, -c) 0
data seg size               (kbytes, -d) unlimited
0022
-bash: sysctl: (a real Raspberry Pi has this command, the lab's does not:  help  lists the ones that it has)
-bash: sysctl: (a real Raspberry Pi has this command, the lab's does not:  help  lists the ones that it has)
6.12.47+rpt-rpi-v8
NAME      TYPE SIZE USED PRIO
/var/swap file 512M   0B   -2
Filename				Type		Size		Used		Priority
/var/swap                               file		524284		0		-2
$ top
%w 4
%< q
~~
$ echo back $?; htop -bn1 | head -1
back 0
(the lab's htop shows the table of its top)
$ /usr/bin/ls -d /etc; /bin/echo by its path; /usr/sbin/ifconfig lo | head -1; sudo /sbin/i2cdetect -l; env /usr/bin/basename /a/b; /usr/bin/true; echo $?
/etc
by its path
lo: flags=73<UP,LOOPBACK,RUNNING>  mtu 65536
i2c-1	i2c       	bcm2835 (i2c@7e804000)          	I2C adapter
b
0
$ ls() { echo "a function"; }; ls; /bin/ls -d /etc; unset -f ls; /usr/bin/ifconfig; /usr/sbin/ls; ls /usr/sbin | wc -l; ls /usr/bin | wc -l
a function
/etc
-bash: /usr/bin/ifconfig: No such file or directory
-bash: /usr/sbin/ls: No such file or directory
28
212
$ cp /usr/bin/ls myls; ./myls -d /etc; printf '#!/usr/bin/awk -f\nBEGIN { print "awk says hi" }\n' > a.awk; chmod +x a.awk; ./a.awk; rm myls a.awk
/etc
awk says hi
$ printf '#!/bin/nonesuch\n' > n.sh; chmod +x n.sh; ./n.sh; echo $?; rm n.sh; which reboot lsmod ls; type -a halt
-bash: ./n.sh: /bin/nonesuch: bad interpreter: No such file or directory
126
/usr/sbin/reboot
/usr/sbin/lsmod
/usr/bin/ls
halt is /usr/sbin/halt
halt is /sbin/halt
$ pgrep -l bash; pgrep -c systemd; pgrep -x nonesuch; echo $?; pkill bash; echo "still here"; sleep 30 & pgrep -c sleep; pkill sleep; wait; pgrep sleep; echo $?
1140 bash
3
1
still here
[1] ~
1
[1]+  Terminated              sleep 30
1
$ echo /usr/sbin/* | wc -w; pip list | head -1; pip list | grep -c numpy; pip list | grep -c -w socket; pip3 freeze | wc -l; pip install numpy; pip install nosuchlib; echo $?
28
(the lab's Python has these libraries besides Python's own, by the names that a program imports. It cannot fetch others:)
1
0
13
Requirement already satisfied: numpy in /usr/lib/python3/dist-packages
pip: (the lab's Raspberry Pi cannot fetch libraries from the internet. Those that the lab's Python knows are there already:  pip list  names them)
1
$ nohup python3 -c 'print("kept")'; cat nohup.out; nohup echo quiet > n.txt 2>&1; cat n.txt; echo x | nohup cat; tail -1 nohup.out; nohup nosuch; echo $?; nohup cd /; echo $?; nohup echo to a file > n.txt; rm -f nohup.out n.txt
nohup: ignoring input and appending output to 'nohup.out'
kept
nohup: ignoring input
quiet
nohup: appending output to 'nohup.out'
x
nohup: ignoring input and appending output to 'nohup.out'
nohup: failed to run command 'nosuch': No such file or directory
127
nohup: ignoring input and appending output to 'nohup.out'
nohup: failed to run command 'cd': No such file or directory
127
nohup: ignoring input and redirecting stderr to stdout
)_";

const char* const kSessionWork = R"_($ printf 'import time\nwhile True:\n    t = time.monotonic()\n    while time.monotonic() - t < 0.01:\n        pass\n    time.sleep(0.03)\n' > quarter.py; printf 'while True:\n    pass\n' > busy.py; printf 'import time\nwhile True:\n    time.sleep(1)\n' > idle.py; printf 'x = 0\nfor i in range(100000):\n    x += i\n' > sum.py; printf 'import signal\nsignal.pause()\n' > wait.py; printf 'import RPi.GPIO as GPIO\nGPIO.setmode(GPIO.BCM)\nGPIO.setup(17, GPIO.IN, pull_up_down=GPIO.PUD_DOWN)\nGPIO.wait_for_edge(17, GPIO.RISING)\n' > edge.py; printf 'import socket\ns = socket.socket()\ns.bind(("", 8000))\ns.listen()\ns.accept()\n' > serve.py
$ python3 quarter.py > /dev/null 2>&1 & python3 busy.py > /dev/null 2>&1 & python3 idle.py > /dev/null 2>&1 & python3 wait.py > /dev/null 2>&1 & python3 edge.py > /dev/null 2>&1 & python3 serve.py > /dev/null 2>&1 &
[1] 1297
[2] 1298
[3] 1299
[4] 1300
[5] 1301
[6] 1302
$ cat /proc/loadavg | cut -d' ' -f1-3; a=$(awk 'NR == 1 { print $2 }' /proc/stat); sleep 6; b=$(awk 'NR == 1 { print $2 }' /proc/stat); echo $(( b - a > 700 && b - a < 800 )); ps -o pid,pcpu,time,etimes,args
0.12 0.08 0.05
1
    PID %CPU     TIME ELAPSED COMMAND
   1140  0.~ 00:00:00       6 -bash
   1297 2~ 00:00:01       6 python3 quarter.py
   1298  100 00:00:06       6 python3 busy.py
   1299  0.4 00:00:00       6 python3 idle.py
   1300  0.4 00:00:00       6 python3 wait.py
   1301  0.4 00:00:00       6 python3 edge.py
   1302  0.4 00:00:00       6 python3 serve.py
   1303  0.0 00:00:00       0 ps -o pid,pcpu,time,etimes,args
$ top -bn1 | head -12
top - 12:00:06 up 1 min,  1 user,  load average: 0.21, 0.10, 0.06
Tasks: 221 total,   2 running, 219 sleeping,   0 stopped,   0 zombie
\%Cpu(s): 3~ us,  1.2 sy,  0.0 ni, 6~ id,  0.0 wa,  0.0 hi,  0.0 si,  0.0 st 
MiB Mem :   3794.0 total,   2950.9 free,    421.6 used,    421.6 buff/cache     
MiB Swap:    512.0 total,    512.0 free,      0.0 used.   3372.4 avail Mem 

    PID USER      PR  NI    VIRT    RES    SHR S  %CPU  %MEM     TIME+ COMMAND
   1298 pi        20   0   18004  11520   6400 R 100.0   0.3   0:06.~ python3
   1297 pi        20   0   18004  11520   6400 ~  2~   0.3   0:01.~ python3
   1140 pi        20   0    8604   4224   2346 S   0.~   0.1   0:00.0~ bash
   1302 pi        20   0   18004  11520   6400 S   0.0   0.3   0:00.03 python3
   1301 pi        20   0   18004  11520   6400 S   0.0   0.3   0:00.03 python3
$ ps aux | grep -E '[p]ython3|%CPU'; ps -ef | grep -E '[p]ython3|STIME'; awk '{ print ($1 > 0.18 && $1 < 0.26), ($1 > $2), ($2 > $3) }' /proc/loadavg; uptime | cut -d, -f3 | cut -c1-20
USER         PID %CPU %MEM    VSZ   RSS TTY      STAT START   TIME COMMAND
pi          1297 2~  0.3  18004 11520 tty1     ~    12:00   0:01 python3 quarter.py
pi          1298  10~  0.3  18004 11520 tty1     R    12:00   0:06 python3 busy.py
pi          1299  0.4  0.3  18004 11520 tty1     S    12:00   0:00 python3 idle.py
pi          1300  0.4  0.3  18004 11520 tty1     S    12:00   0:00 python3 wait.py
pi          1301  0.4  0.3  18004 11520 tty1     S    12:00   0:00 python3 edge.py
pi          1302  0.4  0.3  18004 11520 tty1     S    12:00   0:00 python3 serve.py
UID          PID    PPID  C STIME TTY          TIME CMD
pi          1297    1140 2~ 12:00 tty1     00:00:01 python3 quarter.py
pi          1298    1140 99 12:00 tty1     00:00:06 python3 busy.py
pi          1299    1140  0 12:00 tty1     00:00:00 python3 idle.py
pi          1300    1140  0 12:00 tty1     00:00:00 python3 wait.py
pi          1301    1140  0 12:00 tty1     00:00:00 python3 edge.py
pi          1302    1140  0 12:00 tty1     00:00:00 python3 serve.py
1 1 1
  load average: 0.21
$ time sleep 1

real	0m1.000s
user	0m0.000s
sys	0m0.000s
$ time python3 sum.py

real	0m0.2~s
user	0m0.~s
sys	0m0.000s
$ time ls > /dev/null

real	0m0.00~s
user	0m0.00~s
sys	0m0.000s
$ TIMEFORMAT='%R %U %S'; t=$( { time python3 sum.py; } 2>&1 ); unset TIMEFORMAT; echo $t | awk '{ print ($1 > 0.15 && $1 < 0.3), ($2 > 0.15 && $2 <= $1), $3 }'; time -p sleep 0.5
1 1 0.000
real 0.50
user 0.00
sys 0.00
$ python3 -c 'import time, os; time.sleep(0.5); t = time.process_time(); a = os.getloadavg(); print(0.01 < t < 0.1, len(a), a[0] > 0.18)'
True 3 True
$ a=$(cut -d' ' -f1 /proc/loadavg); kill %1 %2 %3 %4 %5 %6
[1]   Terminated              python3 quarter.py > /dev/null 2>&1
[2]   Terminated              python3 busy.py > /dev/null 2>&1
[3]   Terminated              python3 idle.py > /dev/null 2>&1
[4]   Terminated              python3 wait.py > /dev/null 2>&1
[5]-  Terminated              python3 edge.py > /dev/null 2>&1
[6]+  Terminated              python3 serve.py > /dev/null 2>&1
$ sleep 60; b=$(cut -d' ' -f1 /proc/loadavg); awk -v a=$a -v b=$b 'BEGIN { print (b < 0.75 * a), (b > 0.2 * a) }'; top -bn1 | sed -n 3p | cut -c1-36
1 1
\%Cpu(s):  0.4 us,  0.3 sy,  0.0 ni, 
$ printf 'import threading, time\ndef f():\n    while True:\n        time.sleep(0.5)\nfor i in range(3):\n    threading.Thread(target=f, daemon=True).start()\ntime.sleep(100)\n' > th.py; python3 th.py & sleep 1; ps -o pid,nlwp,stat,args | grep 'th[.]py'; grep -E 'State|Threads' /proc/$!/status; kill -STOP $!; sleep 0.2; grep State /proc/$!/status; top -bn1 | sed -n 2p; top -bn1 | grep -c ' T '; kill -CONT $!; kill $!
[1] 1308
   1308    4 S    python3 th.py
State:	S (sleeping)
Threads:	4

[1]+  Stopped                 python3 th.py
State:	T (stopped)
Tasks: 216 total,   1 running, 214 sleeping,   1 stopped,   0 zombie
1
[1]+  Terminated              python3 th.py
)_";

const char* const kSessionId4 = R"_($ cat /proc/device-tree/model; echo; uname -a; uname -m; nproc; grep -m1 Model /proc/cpuinfo; grep Revision /proc/cpuinfo; grep -c processor /proc/cpuinfo; free -m | sed -n 2p | tr -s ' ' | cut -d' ' -f1,2
Raspberry Pi 4 Model B Rev 1.4<U+0000>
Linux raspberrypi 6.12.47+rpt-rpi-v8 #1 SMP PREEMPT Debian 1:6.12.47-1+rpt1 (2025-09-16) aarch64 GNU/Linux
aarch64
4
Model		: Raspberry Pi 4 Model B Rev 1.4
Revision	: c03114
4
Mem: 3794
$ vcgencmd get_mem arm; vcgencmd get_config total_mem 2>&1; raspi-config nonint get_pi_type; raspi-config nonint is_pifive; echo $?; raspi-config nonint is_pizero; echo $?; python3 -c $'from gpiozero import pi_info\nprint(pi_info().model, pi_info().revision, pi_info().soc, pi_info().memory)'
arm=948M
total_mem=4096
4
1
1
4B c03114 BCM2711 4096
$ pinout | sed -n 1,12p
Description        : Raspberry Pi 4B rev 1.4
Revision           : c03114
SoC                : BCM2711
RAM                : 4GB
Storage            : MicroSD
USB ports          : 4 (of which 2 USB3)
Ethernet ports     : 1 (1000Mbps max. speed)
Wi-fi              : True
Bluetooth          : True
Camera ports (CSI) : 1
Display ports (DSI): 1

$ gpiodetect; pinctrl get 2,4,14,18; pinctrl funcs 18; pinctrl funcs 0; pinctrl lev 18; i2cdetect -l; lsmod | sed -n 5,8p
gpiochip0 [pinctrl-bcm2711] (58 lines)
gpiochip1 [raspberrypi-exp-gpio] (8 lines)
 2: a0    pu | hi // GPIO2 = SDA1
 4: ip    pu | hi // GPIO4 = input
14: a5    pd | lo // GPIO14 = TXD1
18: ip    pd | lo // GPIO18 = input
18, GPIO18, PCM_CLK, SD10, DPI_D14, SPI6_CE0_N, SPI1_CE0_N, PWM0_0
0, ID_SDA/GPIO0, SDA0, SA5, PCLK, SPI3_CE0_N, TXD2, SDA6
0
i2c-1	i2c       	bcm2835 (i2c@7e804000)          	I2C adapter
bcm2835_v4l2           40563  0
i2c_bcm2835            16384  0
spi_bcm2835            20480  0
i2c_dev                16384  0
$ lscpu | sed -n 1,14p
Architecture:                aarch64
  CPU op-mode(s):            32-bit, 64-bit
  Byte Order:                Little Endian
CPU(s):                      4
  On-line CPU(s) list:       0-3
Vendor ID:                   ARM
  Model name:                Cortex-A72
    Model:                   3
    Thread(s) per core:      1
    Core(s) per cluster:     4
    Socket(s):               -
    Cluster(s):              1
    CPU(s) scaling MHz:      100%
    CPU max MHz:             1800.0000
$ lsusb; lsblk; df -h / | tail -1; vcgencmd measure_clock arm | cut -c1-14; cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_max_freq; ls /sys/class/net; iw dev wlan0 info | sed -n 1,3p
Bus 001 Device 001: ID 1d6b:0002 Linux Foundation 2.0 root hub
Bus 002 Device 001: ID 1d6b:0003 Linux Foundation 3.0 root hub
Bus 001 Device 002: ID 2109:3431 VIA Labs, Inc. Hub
NAME        MAJ:MIN RM  SIZE RO TYPE MOUNTPOINTS
mmcblk0     179:0    0 29.7G  0 disk 
<U+251C><U+2500>mmcblk0p1 179:1    0  512M  0 part /boot/firmware
<U+2514><U+2500>mmcblk0p2 179:2    0 29.2G  0 part /
/dev/mmcblk0p2   29G  5.6G   23G  20% /
frequency(48)=
1800000
eth0  lo  wlan0
-bash: iw: (a real Raspberry Pi has this command, the lab's does not:  help  lists the ones that it has)
$ python3 -c $'import platform, os, sys\nprint(platform.machine(), platform.node(), platform.release(), os.cpu_count(), sys.platform)'; dmesg | grep -i 'machine model\|brcmfmac'; hostnamectl | grep -i 'hardware\|kernel\|operating'
aarch64 raspberrypi 6.12.47+rpt-rpi-v8 4 linux
[    0.000000] Machine model: Raspberry Pi 4 Model B Rev 1.4
[    6.770000] brcmfmac: brcmf_fw_alloc_request: using brcm/brcmfmac43455-sdio for chip BCM4345/6
-bash: hostnamectl: (a real Raspberry Pi has this command, the lab's does not:  help  lists the ones that it has)
$ cat /sys/firmware/devicetree/base/model; echo; cat /proc/cpuinfo | grep -i 'hardware\|bogomips' | sort -u; vcgencmd version | tail -1 | cut -c1-8; vcgencmd otp_dump | grep '^30:'; cat /etc/os-release | head -2; cat /etc/rpi-issue | head -1
Raspberry Pi 4 Model B Rev 1.4<U+0000>
BogoMIPS	: 108.00
version 
30:00c03114
PRETTY_NAME="Debian GNU/Linux 13 (trixie)"
NAME="Debian GNU/Linux"
Raspberry Pi reference 2025-10-01
)_";

const char* const kSessionId5 = R"_($ cat /proc/device-tree/model; echo; uname -a; uname -m; nproc; grep -m1 Model /proc/cpuinfo; grep Revision /proc/cpuinfo; grep -c processor /proc/cpuinfo; free -m | sed -n 2p | tr -s ' ' | cut -d' ' -f1,2
Raspberry Pi 5 Model B Rev 1.0<U+0000>
Linux raspberrypi 6.12.47+rpt-rpi-2712 #1 SMP PREEMPT Debian 1:6.12.47-1+rpt1 (2025-09-16) aarch64 GNU/Linux
aarch64
4
Model		: Raspberry Pi 5 Model B Rev 1.0
Revision	: c04170
4
Mem: 4041
$ vcgencmd get_mem arm; vcgencmd get_config total_mem 2>&1; raspi-config nonint get_pi_type; raspi-config nonint is_pifive; echo $?; raspi-config nonint is_pizero; echo $?; python3 -c $'from gpiozero import pi_info\nprint(pi_info().model, pi_info().revision, pi_info().soc, pi_info().memory)'
arm=1020M
total_mem=4096
5
0
1
5B c04170 BCM2712 4096
$ pinout | sed -n 1,12p
Description        : Raspberry Pi 5B rev 1.0
Revision           : c04170
SoC                : BCM2712
RAM                : 4GB
Storage            : MicroSD
USB ports          : 4 (of which 2 USB3)
Ethernet ports     : 1 (1000Mbps max. speed)
Wi-fi              : True
Bluetooth          : True
Camera ports (CSI) : 2
Display ports (DSI): 2

$ gpiodetect; pinctrl get 2,4,14,18; pinctrl funcs 18; pinctrl funcs 0; pinctrl lev 18; i2cdetect -l; lsmod | sed -n 5,8p
gpiochip0 [pinctrl-rp1] (54 lines)
gpiochip10 [gpio-brcmstb@107d508500] (32 lines)
gpiochip11 [gpio-brcmstb@107d508520] (4 lines)
gpiochip12 [gpio-brcmstb@107d517c00] (17 lines)
gpiochip13 [gpio-brcmstb@107d517c20] (6 lines)
 2: a3    pu | hi // GPIO2 = SDA1
 4: no    pu | -- // GPIO4 = none
14: a4    pd | lo // GPIO14 = TXD0
18: no    pd | -- // GPIO18 = none
18, GPIO18, SPI1_CE0, DPI_D14, I2S0_SCLK, PWM0_CHAN2, I2S1_SCLK, SYS_RIO018, PROC_RIO018, PIO18, GPCLK1
0, ID_SDA/GPIO0, SPI0_SIO3, DPI_PCLK, TXD1, SDA0, -, SYS_RIO00, PROC_RIO00, PIO0, SPI2_CE0
-
i2c-1	i2c       	Synopsys DesignWare I2C adapter 	I2C adapter
i2c_designware_platform    20480  0
i2c_designware_core    32768  1 i2c_designware_platform
spi_dw_mmio            16384  0
spi_dw                 28672  1 spi_dw_mmio
$ lscpu | sed -n 1,14p
Architecture:                aarch64
  CPU op-mode(s):            32-bit, 64-bit
  Byte Order:                Little Endian
CPU(s):                      4
  On-line CPU(s) list:       0-3
Vendor ID:                   ARM
  Model name:                Cortex-A76
    Model:                   1
    Thread(s) per core:      1
    Core(s) per cluster:     4
    Socket(s):               -
    Cluster(s):              1
    CPU(s) scaling MHz:      100%
    CPU max MHz:             2400.0000
$ lsusb; lsblk; df -h / | tail -1; vcgencmd measure_clock arm | cut -c1-14; cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_max_freq; ls /sys/class/net; iw dev wlan0 info | sed -n 1,3p
Bus 001 Device 001: ID 1d6b:0002 Linux Foundation 2.0 root hub
Bus 002 Device 001: ID 1d6b:0003 Linux Foundation 3.0 root hub
Bus 003 Device 001: ID 1d6b:0002 Linux Foundation 2.0 root hub
Bus 004 Device 001: ID 1d6b:0003 Linux Foundation 3.0 root hub
NAME        MAJ:MIN RM  SIZE RO TYPE MOUNTPOINTS
mmcblk0     179:0    0 29.7G  0 disk 
<U+251C><U+2500>mmcblk0p1 179:1    0  512M  0 part /boot/firmware
<U+2514><U+2500>mmcblk0p2 179:2    0 29.2G  0 part /
/dev/mmcblk0p2   29G  5.6G   23G  20% /
frequency(0)=2
2400000
eth0  lo  wlan0
-bash: iw: (a real Raspberry Pi has this command, the lab's does not:  help  lists the ones that it has)
$ python3 -c $'import platform, os, sys\nprint(platform.machine(), platform.node(), platform.release(), os.cpu_count(), sys.platform)'; dmesg | grep -i 'machine model\|brcmfmac'; hostnamectl | grep -i 'hardware\|kernel\|operating'
aarch64 raspberrypi 6.12.47+rpt-rpi-2712 4 linux
[    0.000000] Machine model: Raspberry Pi 5 Model B Rev 1.0
[    6.770000] brcmfmac: brcmf_fw_alloc_request: using brcm/brcmfmac43455-sdio for chip BCM4345/6
-bash: hostnamectl: (a real Raspberry Pi has this command, the lab's does not:  help  lists the ones that it has)
$ cat /sys/firmware/devicetree/base/model; echo; cat /proc/cpuinfo | grep -i 'hardware\|bogomips' | sort -u; vcgencmd version | tail -1 | cut -c1-8; vcgencmd otp_dump | grep '^30:'; cat /etc/os-release | head -2; cat /etc/rpi-issue | head -1
Raspberry Pi 5 Model B Rev 1.0<U+0000>
BogoMIPS	: 108.00
version 
30:00c04170
PRETTY_NAME="Debian GNU/Linux 13 (trixie)"
NAME="Debian GNU/Linux"
Raspberry Pi reference 2025-10-01
)_";

const char* const kSessionId0 = R"_($ cat /proc/device-tree/model; echo; uname -a; uname -m; nproc; grep -m1 Model /proc/cpuinfo; grep Revision /proc/cpuinfo; grep -c processor /proc/cpuinfo; free -m | sed -n 2p | tr -s ' ' | cut -d' ' -f1,2
Raspberry Pi Zero 2 W Rev 1.0<U+0000>
Linux raspberrypi 6.12.47+rpt-rpi-v8 #1 SMP PREEMPT Debian 1:6.12.47-1+rpt1 (2025-09-16) aarch64 GNU/Linux
aarch64
4
Model		: Raspberry Pi Zero 2 W Rev 1.0
Revision	: 902120
4
Mem: 416
$ vcgencmd get_mem arm; vcgencmd get_config total_mem 2>&1; raspi-config nonint get_pi_type; raspi-config nonint is_pifive; echo $?; raspi-config nonint is_pizero; echo $?; python3 -c $'from gpiozero import pi_info\nprint(pi_info().model, pi_info().revision, pi_info().soc, pi_info().memory)'
arm=448M
total_mem=512
3
1
1
Zero2W 902120 BCM2837 512
$ pinout | sed -n 1,12p
Description        : Raspberry Pi Zero2W rev 1.0
Revision           : 902120
SoC                : BCM2837
RAM                : 512MB
Storage            : MicroSD
USB ports          : 1 (of which 0 USB3)
Ethernet ports     : 0 (0Mbps max. speed)
Wi-fi              : True
Bluetooth          : True
Camera ports (CSI) : 1
Display ports (DSI): 0

$ gpiodetect; pinctrl get 2,4,14,18; pinctrl funcs 18; pinctrl funcs 0; pinctrl lev 18; i2cdetect -l; lsmod | sed -n 5,8p
gpiochip0 [pinctrl-bcm2835] (54 lines)
 2: a0    pu | hi // GPIO2 = SDA1
 4: ip    pu | hi // GPIO4 = input
14: a5    pd | lo // GPIO14 = TXD1
18: ip    pd | lo // GPIO18 = input
18, GPIO18, PCM_CLK, SD10, DPI_D14, I2CSL_SDA_MOSI, SPI1_CE0_N, PWM0
0, ID_SDA/GPIO0, SDA0, SA5, PCLK, AVEOUT_VCLK, AVEIN_VCLK, -
0
i2c-1	i2c       	bcm2835 (i2c@7e804000)          	I2C adapter
bcm2835_v4l2           40563  0
i2c_bcm2835            16384  0
spi_bcm2835            20480  0
i2c_dev                16384  0
$ lscpu | sed -n 1,14p
Architecture:                aarch64
  CPU op-mode(s):            32-bit, 64-bit
  Byte Order:                Little Endian
CPU(s):                      4
  On-line CPU(s) list:       0-3
Vendor ID:                   ARM
  Model name:                Cortex-A53
    Model:                   4
    Thread(s) per core:      1
    Core(s) per cluster:     4
    Socket(s):               -
    Cluster(s):              1
    CPU(s) scaling MHz:      100%
    CPU max MHz:             1000.0000
$ lsusb; lsblk; df -h / | tail -1; vcgencmd measure_clock arm | cut -c1-14; cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_max_freq; ls /sys/class/net; iw dev wlan0 info | sed -n 1,3p
Bus 001 Device 001: ID 1d6b:0002 Linux Foundation 2.0 root hub
NAME        MAJ:MIN RM  SIZE RO TYPE MOUNTPOINTS
mmcblk0     179:0    0 29.7G  0 disk 
<U+251C><U+2500>mmcblk0p1 179:1    0  512M  0 part /boot/firmware
<U+2514><U+2500>mmcblk0p2 179:2    0 29.2G  0 part /
/dev/mmcblk0p2   29G  5.6G   23G  20% /
frequency(48)=
1000000
lo  wlan0
-bash: iw: (a real Raspberry Pi has this command, the lab's does not:  help  lists the ones that it has)
$ python3 -c $'import platform, os, sys\nprint(platform.machine(), platform.node(), platform.release(), os.cpu_count(), sys.platform)'; dmesg | grep -i 'machine model\|brcmfmac'; hostnamectl | grep -i 'hardware\|kernel\|operating'
aarch64 raspberrypi 6.12.47+rpt-rpi-v8 4 linux
[    0.000000] Machine model: Raspberry Pi Zero 2 W Rev 1.0
[    6.770000] brcmfmac: brcmf_fw_alloc_request: using brcm/brcmfmac43436-sdio for chip BCM43430/2
-bash: hostnamectl: (a real Raspberry Pi has this command, the lab's does not:  help  lists the ones that it has)
$ cat /sys/firmware/devicetree/base/model; echo; cat /proc/cpuinfo | grep -i 'hardware\|bogomips' | sort -u; vcgencmd version | tail -1 | cut -c1-8; vcgencmd otp_dump | grep '^30:'; cat /etc/os-release | head -2; cat /etc/rpi-issue | head -1
Raspberry Pi Zero 2 W Rev 1.0<U+0000>
BogoMIPS	: 38.40
version 
30:00902120
PRETTY_NAME="Debian GNU/Linux 13 (trixie)"
NAME="Debian GNU/Linux"
Raspberry Pi reference 2025-10-01
)_";

const char* const kSessionSize = R"_($ tput cols; tput lines; stty size; echo $COLUMNS $LINES; python3 -c 'import os, shutil; print(os.get_terminal_size(), shutil.get_terminal_size().lines)'; mkdir d; cd d; touch alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu nu xi omicron; ls
%w 1
%s 40 12
80
24
24 80
80 24
terminal_size(columns=80, lines=24) 24
alpha  delta    eta    iota   lambda  nu       theta  zeta
beta   epsilon  gamma  kappa  mu      omicron  xi
$ tput cols; tput lines; stty size; echo $COLUMNS $LINES; ls; ls | head -2; stty size | cat; python3 -c 'import os; print(os.get_terminal_size())' 2>&1 | tail -1
40
12
12 40
40 12
alpha  epsilon  iota    mu       theta
beta   eta      kappa   nu       xi
delta  gamma    lambda  omicron  zeta
alpha
beta
12 40
OSError: [Errno 25] Inappropriate ioctl for device
$ ps aux | awk '{ if (length($0) > 40) n++ } END { print n + 0 }'; ps aux | sed -n 2p; ps auxw | sed -n 2p; ps aux
11
root           1  0.0  0.3 168692 11264 ?        Ss   11:58   0:00 /sbin/init
root           1  0.0  0.3 168692 11264 ?        Ss   11:58   0:00 /sbin/init
USER         PID %CPU %MEM    VSZ   RSS 
root           1  0.0  0.3 168692 11264 
root           2  0.0  0.0      0     0 
root         312  0.0  0.3  41120 13440 
root         350  0.0  0.2  27484  6912 
root         655  0.0  0.1   6612  2688 
root         702  0.0  0.5 261000 18432 
root         718  0.0  0.3  17680 10752 
root        1102  0.0  0.1  10460  4352 
pi          1140  0.~  0.1   8604  4224 
pi          1141  0.0  0.1  10236  4480 
$ top -n 1
~top - 12:00:~ up 1 min,  1 user,  load 
Tasks: 215 total,   1 running, 214 sleep
\%Cpu(s):  0.~ us,  0.3 sy,  0.0 ni, 99.~
MiB Mem :   3794.0 total,   2950.9 free,
MiB Swap:    512.0 total,    512.0 free,

    PID USER      PR  NI    VIRT    RES 
   1140 pi        20   0    8604   4224 
   1141 pi        20   0   11700   5120 
   1102 root      20   0   10460   4352 
    718 root      20   0   17680  10752 
$ watch -n 1 'echo hello; seq 20'
%w 0.5
%c
~   raspberrypi: Thu Jan  1 12:00:~ 2026

hello
1
2
3
4
5
6
7
8
^C
$ printf 'import signal, os, time\ndef f(n, s):\n    print("now", os.get_terminal_size().columns)\nsignal.signal(signal.SIGWINCH, f)\nprint("first", os.get_terminal_size().columns)\ntime.sleep(2)\nprint("end")\n' > w.py; python3 w.py
%w 0.8
%s 100 30
%w 2
first 40
now 100
end
$ echo $COLUMNS $LINES; watch -n 1 date
%w 0.5
%c
100 30
~Every 1.0s: date                                               raspberrypi: Thu Jan  1 12:00:~ 2026

Thu  1 Jan 12:00:~ UTC 2026
^C
$ tput cup 2 5 | od -c | head -1; tput nothing; echo $?; stty raw
0000000 033   [   3   ;   6   H
tput: unknown terminfo capability 'nothing'
4
stty: (the lab's terminal tells its size and its settings, stty size and stty -a, and has nothing that can be set)
)_";

const char* const kSessionPython = R"_($ python3 --version; python3 -V; python --version; which python3 python; python3 -c 'import sys; print(sys.version_info[:3], sys.executable, sys.platform)'
Python 3.13.5
Python 3.13.5
Python 3.13.5
/usr/bin/python3
/usr/bin/python
(3, 13, 5) /usr/bin/python3 linux
$ python3 -c 'print("hi")'; python3 -c "import sys; print(sys.argv)" a "b c"; echo $?
hi
['-c', 'a', 'b c']
0
$ mkdir py; cd py; printf 'import sys\nprint("args:", sys.argv)\nprint(__name__, __file__)\n' > a.py; python3 a.py x y; python3 ./a.py; python3 /home/pi/py/a.py 1
args: ['a.py', 'x', 'y']
__main__ /home/pi/py/a.py
args: ['./a.py']
__main__ /home/pi/py/a.py
args: ['/home/pi/py/a.py', '1']
__main__ /home/pi/py/a.py
$ python3 nofile.py; echo $?; python3 -c 'import sys; sys.exit(7)'; echo $?; python3 -c 'raise SystemExit("bye")'; echo $?; python3 -c 'import sys; sys.exit()'; echo $?
python3: can't open file '/home/pi/py/nofile.py': [Errno 2] No such file or directory
2
7
bye
1
0
$ python3 -c 'print(1/0)'; echo $?
Traceback (most recent call last):
  File "<string>", line 1, in <module>
    print(1/0)
ZeroDivisionError: division by zero
1
$ echo 'print(6*7)' | python3; python3 - <<< 'print("from stdin")'; python3 < a.py; python3 - one two < a.py
42
from stdin
args: ['']
Traceback (most recent call last):
  File "<stdin>", line 1, in <module>
NameError: name '__file__' is not defined
args: ['-', 'one', 'two']
Traceback (most recent call last):
  File "<stdin>", line 1, in <module>
NameError: name '__file__' is not defined
$ printf '#!/usr/bin/env python3\nimport sys\nprint("shebang", sys.argv[1:])\n' > s.py; chmod +x s.py; ./s.py 1 2; head -1 s.py; printf '#!/usr/bin/python3\nprint("also")\n' > s2; chmod +x s2; ./s2
shebang ['1', '2']
#!/usr/bin/env python3
also
$ python3 -c 'import os; print(os.getcwd(), os.getpid() > 1, os.environ["HOME"], os.environ.get("X"))'; X=5 python3 -c 'import os; print(os.environ["X"])'; export Y=7; python3 -c 'import os; print(os.environ["Y"])'
/home/pi/py True /home/pi None
5
7
$ python3 -c 'import os; print(os.system("echo from a shell; exit 3"))'; python3 -c 'import subprocess; r = subprocess.run(["echo", "hi"], capture_output=True, text=True); print(repr(r.stdout), r.returncode)'
from a shell
768
'hi\n' 0
$ python3 -c 'import subprocess; print(subprocess.check_output("uname -m", shell=True).decode().strip())'; python3 -c 'import os; print(os.popen("ls /home").read().split())'
aarch64
['pi']
$ python3 -c 'x = input("name? "); print("hello", x)'
%< Ada
name? Ada
hello Ada
$ python3 -c 'import sys; print(sys.stdin.read().upper(), end="")' < a.py; printf 'a\nb\n' | python3 -c 'import sys; [print(l.strip() * 2) for l in sys.stdin]'
IMPORT SYS
PRINT("ARGS:", SYS.ARGV)
PRINT(__NAME__, __FILE__)
aa
bb
$ python3 -c 'import sys; sys.stdout.write("no newline")'; echo; python3 -c 'import sys; print("to err", file=sys.stderr)' 2> /dev/null; python3 -c 'import sys; print("to err", file=sys.stderr)' 2>&1 | tr a-z A-Z
no newline
TO ERR
$ printf 'def f(n):\n    return g(n) + 1\ndef g(n):\n    return 10 // n\nprint(f(2))\nprint(f(0))\n' > t.py; python3 t.py; echo $?
6
Traceback (most recent call last):
  File "/home/pi/py/t.py", line 6, in <module>
    print(f(0))
  File "/home/pi/py/t.py", line 2, in f
    return g(n) + 1
  File "/home/pi/py/t.py", line 4, in g
    return 10 // n
ZeroDivisionError: integer division or modulo by zero
1
$ printf 'import helper\nprint(helper.twice(4))\nhelper.broken()\n' > m.py; printf 'def twice(x):\n    return 2 * x\ndef broken():\n    raise ValueError("broken on purpose")\n' > helper.py; python3 m.py
8
Traceback (most recent call last):
  File "/home/pi/py/m.py", line 3, in <module>
    helper.broken()
  File "/home/pi/py/helper.py", line 4, in broken
    raise ValueError("broken on purpose")
ValueError: broken on purpose
$ printf 'def f(:\n    pass\n' > bad.py; python3 bad.py; echo $?; python3 -c 'import nosuchmodule'; python3 -c 'print(undefined_name)'
  File "/home/pi/py/bad.py", line 1
    def f(:
SyntaxError: this '(' is never closed
1
Traceback (most recent call last):
  File "<string>", line 1, in <module>
    import nosuchmodule
ModuleNotFoundError: No module named 'nosuchmodule'
Traceback (most recent call last):
  File "<string>", line 1, in <module>
    print(undefined_name)
NameError: name 'undefined_name' is not defined
$ python3 -c 'import json; print(json.loads("{"))' 2>&1 | tail -1; python3 -c 'open("/nowhere/x")' 2>&1 | tail -1; python3 -c 'int("x")' 2>&1 | tail -1; python3 -c '[][1]' 2>&1 | tail -1; python3 -c '{}["k"]' 2>&1 | tail -1
JSONDecodeError: Expecting property name enclosed in double quotes: line 1 column 2 (char 1)
FileNotFoundError: [Errno 2] No such file or directory: '/nowhere/x'
ValueError: invalid literal for int() with base 10: 'x'
IndexError: list index out of range
KeyError: 'k'
$ python3 -c 'import time; time.sleep(30)'
%w 0.5
%c
^CTraceback (most recent call last):
  File "<string>", line 1, in <module>
    import time; time.sleep(30)
KeyboardInterrupt

$ echo $?; time python3 -c 'import time; time.sleep(1)'
130

real	0m1.02~s
user	0m0.02~s
sys	0m0.000s
$ printf 'import signal, time, os\ndef h(n, f):\n    print("heard", n)\nsignal.signal(signal.SIGUSR1, h)\nprint(os.getpid() > 0)\nt = time.time()\ntime.sleep(2)\nprint(round(time.time() - t, 1))\n' > sig.py; python3 sig.py & sleep 0.5; kill -USR1 $!; wait
[1] ~
True
heard 10
2.0
[1]+  Done                    python3 sig.py
$ python3 -m pip --version; pip --version; pip3 list; pip install requests; pip install nosuchlib; echo $?; python3 -m venv env; python3 -m nosuchmodule; echo $?; python3 -m numpy
pip 25.1.1 from /usr/lib/python3/dist-packages/pip (python 3.13)
pip 25.1.1 from /usr/lib/python3/dist-packages/pip (python 3.13)
(the lab's Python has these libraries besides Python's own, by the names that a program imports. It cannot fetch others:)
~~
Requirement already satisfied: requests in /usr/lib/python3/dist-packages
pip: (the lab's Raspberry Pi cannot fetch libraries from the internet. Those that the lab's Python knows are there already:  pip list  names them)
1
python3: (the lab's Raspberry Pi has one Python with all its libraries: it needs no virtual environment, and can make none)
/usr/bin/python3: No module named nosuchmodule
1
python3: (the lab's Python has the library numpy, but cannot run it as a program)
$ echo '{"b": [1, 2], "a": null}' | python3 -m json.tool; echo '{"b": 1, "a": 2}' | python3 -m json.tool --sort-keys --compact; echo '{' | python3 -m json.tool; echo $?
{
    "b": [
        1,
        2
    ],
    "a": null
}
{"a": 2, "b": 1}
Expecting property name enclosed in double quotes: line 2 column 1 (char 2)
1
$ printf 'import sys\nprint("run as", __name__, sys.argv)\n' > tool.py; python3 -m tool a b; python3 -h | head -2; python3 -VV
run as __main__ ['/home/pi/py/tool.py', 'a', 'b']
usage: python3 [option] ... [-c cmd | -m mod | file | -] [arg] ...
Options (and corresponding environment variables):
Python 3.13.5 (main, Jun 25 2025, 18:55:22) [GCC 14.2.0]
$ python3 -c 'import sys; print(sys.path[0] == "", sys.path[-1])'; python3 a.py | tail -1; python3 -c 'print(__file__)' 2>&1 | tail -1; python3 -c 'import helper; print(helper.__file__, helper.__name__)'
True /usr/lib/python3/dist-packages
__main__ /home/pi/py/a.py
NameError: name '__file__' is not defined
/home/pi/py/helper.py helper
$ python3 -c 'import RPi.GPIO as GPIO; print(GPIO.VERSION, GPIO.RPI_INFO["TYPE"], GPIO.RPI_INFO["PROCESSOR"])'; python3 -c 'import gpiozero; print(gpiozero.__version__)'
0.7.2 Pi 4 Model B BCM2711
2.0.1
$ python3 -c 'import numpy; print(numpy.arange(3) * 2)'; python3 -c 'import platform; print(platform.machine(), platform.system(), platform.release())'
[0 2 4]
aarch64 Linux 6.12.47+rpt-rpi-v8
$ python3
%< 1 + 1
%< import math; math.pi
%< def sq(x):
%<     return x * x
%< 
%< sq(12)
%< print("a", "b", sep="-")
%< _ 
%< 1/0
%< x = 5
%< x
%< "text"
%< None
%< [i * i for i in range(5)]
%< a = 2; b = 3; a * b; a - b
%< s = 'x;y'; s
%< for i in range(2):
%<     print(i)
%< 
%< exit()
Python 3.13.5 (main, Jun 25 2025, 18:55:22) [GCC 14.2.0] on linux
Type "help", "copyright", "credits" or "license" for more information.
>>> 1 + 1
2
>>> import math; math.pi
3.141592653589793
>>> def sq(x):
...     return x * x
... 
>>> sq(12)
144
>>> print("a", "b", sep="-")
a-b
>>> _ 
144
>>> 1/0
Traceback (most recent call last):
  File "<stdin>", line 1, in <module>
ZeroDivisionError: division by zero
>>> x = 5
>>> x
5
>>> "text"
'text'
>>> None
>>> [i * i for i in range(5)]
[0, 1, 4, 9, 16]
>>> a = 2; b = 3; a * b; a - b
6
-1
>>> s = 'x;y'; s
'x;y'
>>> for i in range(2):
...     print(i)
... 
0
1
>>> exit()
$ python3 -q
%< 2 ** 100
%d
>>> 2 ** 100
Traceback (most recent call last):
  File "<stdin>", line 1, in <module>
OverflowError: whole numbers end at 9.2e18 here
>>> 
$ python3 -i a.py; python3 -q
%< exit
python3: (the lab's Python has no -i: start the program without it, or python3 alone for the prompt)
>>> exit
$ cd ..; rm -r py
)_";

const char* const kSessionSealed = R"_($ ls; echo hello | grep -o ell; echo a1b2 | sed 's/[0-9]//g'; echo $((3 * 4)); date +%Y; echo '{"b": 1}' | tr b a; ls -l | wc -l
_bashx.py  json.py  main.py  re.py
ell
ab
12
2026
{"a": 1}
5
$ python3 -c 'import re; print(re.sub("a", "b", "cab"))'; python3 -c 'import json; print(json.dumps([1]))'
(my own re.py)
mine
my json
$ cd /tmp; python3 -c 'import re, json; print(re.sub("a", "b", "cab"), json.dumps([1]))'; cd; pwd
cbb [1]
/home/pi
$ python3 _bashx.py; echo $?; python3 -c 'import _bashx'; echo $?; echo still here | tr a-z A-Z
this is not the shell's own
1
this is not the shell's own
1
STILL HERE
$ curl -s -o /dev/null -w '%{http_code}\n' http://localhost:1/; echo $?; echo 'import re' > t.py; python3 t.py; grep -c SystemExit _bashx.py; awk 'BEGIN { print length("abc") }'
000
7
(my own re.py)
1
3
$ rm re.py json.py _bashx.py t.py; python3 -c 'import re, json; print(re.sub("a", "b", "cab"), json.dumps([1]))'; ls | wc -l
cbb [1]
1
)_";

const char* const kSessionOwn = R"_(%w 1.0
%< Ann
%w 0.5
step 0
step 1
step 2
name? Ann
hello Ann
(the program has ended: gpiozero lets go of its pins)
$ echo hi; ls; python3 main.py <<< Bob | tail -1; pinctrl get 18
hi
main.py
name? hello Bob
18: ip    pn | lo // GPIO18 = input
$ ps -o pid,tty,cmd | head -3; echo $$ $PPID $0 $-; tty; who | cut -c1-12
    PID TT       CMD
   1140 tty1     -bash
   1141 tty1     ps -o pid,tty,cmd
1140 1102 -bash himBHs
/dev/tty1
pi       tty
$ (crontab -l 2>/dev/null; echo '@reboot echo back > /home/pi/back.txt') | crontab -; sudo reboot
%w 3
%< Eve
%w 1
%< 

Broadcast message from root@raspberrypi on tty1 (Thu 2026-01-01 12:00:02 UTC):

The system will reboot now!

step 0
step 1
step 2
name? Eve
hello Eve
(the program has ended: gpiozero lets go of its pins)
pi@raspberrypi:~ $ 
$ cat back.txt; crontab -r; ls; who -b
back
back.txt  main.py
         system boot  2026-01-01 12:00
)_";

const char* const kSessionOwn2 = R"_(%w 1.2
%z
%w 0.3
%c
%w 0.3
blinking
KeyboardInterrupt
(the program has ended: gpiozero lets go of its pins)
$ pinctrl get 18 | cut -c1-6; ps -eo pid,tty,cmd | grep -v grep | grep 'main.py\|bash'; jobs; gpioinfo | grep GPIO18
18: ip
   1140 tty1     -bash
	line  18:	"GPIO18"        	input
$ python3 main.py > out.log &
%w 0.5
[1] ~
$ jobs; pinctrl get 18 | cut -c1-6; kill %1; wait 2> /dev/null; pinctrl get 18 | cut -c1-6; ps -eo pid,comm | sed -n 1,3p
[1]+  Running                 python3 main.py > out.log &
18: op
18: op
    PID COMMAND
      1 systemd
      2 kthreadd
)_";

const char* const kSessionOwn3 = R"_(%w 1.2
%c
%w 0.5
sleeping
woken after 1 s
done
(the program has ended)
$ echo $?; ls
0
main.py
)_";

const char* const kSessionOwn4 = R"_(%w 1.0
%c
%w 0.5
stopped after some readings
 2: a0    pu | hi // GPIO2 = SDA1
 3: a0    pu | hi // GPIO3 = SCL1
WHO_AM_I: 0x68
(the program has ended)
$ pinctrl get 2,3; i2cget -y 1 0x68 0x75; ls
 2: a0    pu | hi // GPIO2 = SDA1
 3: a0    pu | hi // GPIO3 = SCL1
0x68
level.py  main.py
)_";

const char* const kSessionBoot = R"_($ systemctl status | head -4; systemctl is-system-running; systemctl list-units --type=service --state=running | head -6; systemctl status ssh | head -3; systemctl is-active cron; systemctl is-enabled cron
<U+25CF> raspberrypi
    State: running
    Units: 227 loaded (incl. loaded aliases)
     Jobs: 0 queued
running
  UNIT                      LOAD   ACTIVE SUB     DESCRIPTION
  avahi-daemon.service      loaded active running Avahi mDNS/DNS-SD Stack
  bluetooth.service         loaded active running Bluetooth service
  cron.service              loaded active running Regular background program processing daemon
  dbus.service              loaded active running D-Bus System Message Bus
  getty@tty1.service        loaded active running Getty on tty1
<U+25CB> ssh.service - OpenBSD Secure Shell server
     Loaded: loaded (/usr/lib/systemd/system/ssh.service; disabled; preset: enabled)
     Active: inactive (dead)
active
enabled
$ printf 'import time\nn = 0\nwhile True:\n    n += 1\n    print("tick", n, flush=True)\n    time.sleep(1)\n' > ticker.py; printf '[Unit]\nDescription=Ticker\nAfter=multi-user.target\n\n[Service]\nExecStart=/usr/bin/python3 /home/pi/ticker.py\nRestart=on-failure\nUser=pi\n\n[Install]\nWantedBy=multi-user.target\n' > ticker.service; cat ticker.service | head -3
[Unit]
Description=Ticker
After=multi-user.target
$ cp ticker.service /etc/systemd/system/; sudo cp ticker.service /etc/systemd/system/; systemctl start ticker; sudo systemctl daemon-reload; sudo systemctl start ticker; echo $?
%w 2.5
cp: cannot create regular file '/etc/systemd/system/ticker.service': Permission denied
Failed to start ticker.service: Interactive authentication required.
See system logs and 'systemctl status ticker.service' for details.
0
$ systemctl is-active ticker; systemctl status ticker | sed 's/[0-9]\+ms\|[0-9.]\+s ago\|PID: [0-9]*\|<U+2500>[0-9]* /X/g' | head -12
active
<U+25CF> ticker.service - Ticker
     Loaded: loaded (/etc/systemd/system/ticker.service; disabled; preset: enabled)
     Active: active (running) since Thu 2026-01-01 12:00:00 UTC; X
 Invocation: 2e881368d863d99d0e64f1f19891d0f4
   Main X (python3)
      Tasks: 1 (limit: 3918)
        CPU: X
     CGroup: /system.slice/ticker.service
             <U+2514>X/usr/bin/python3 /home/pi/ticker.py

Jan 01 12:00:00 raspberrypi systemd[1]: Started ticker.service - Ticker.
Jan 01 12:00:00 raspberrypi python3[1293]: tick 1
$ journalctl -u ticker --no-pager | tail -3 | cut -c17-; journalctl -u ticker -n 2 --no-pager -o cat; pgrep -af ticker | cut -d' ' -f2-
raspberrypi python3[1293]: tick 1
raspberrypi python3[1293]: tick 2
raspberrypi python3[1293]: tick 3
tick 2
tick 3
python3 /home/pi/ticker.py
$ sudo systemctl stop ticker; systemctl is-active ticker; echo $?; systemctl status ticker | sed -n 3p | cut -c1-40; sudo systemctl enable ticker; systemctl is-enabled ticker; ls -l /etc/systemd/system/multi-user.target.wants/ | tail -1 | cut -c1-10,40-
inactive
3
     Active: inactive (dead) since Thu 2
Created symlink '/etc/systemd/system/multi-user.target.wants/ticker.service' <U+2192> '/etc/systemd/system/ticker.service'.
enabled
-rw-r--r--ticker.service
$ sudo systemctl restart ticker; sleep 1.2; sudo systemctl kill ticker; sleep 0.3; systemctl is-active ticker; sudo systemctl disable ticker; systemctl is-enabled ticker; sudo systemctl status nosuch; echo $?; sudo systemctl start nosuch; echo $?
inactive
Removed '/etc/systemd/system/multi-user.target.wants/ticker.service'.
disabled
Unit nosuch.service could not be found.
4
Failed to start nosuch.service: Unit nosuch.service not found.
5
$ systemctl cat ticker | head -3; systemctl show ticker -p ActiveState -p MainPID -p ExecMainStatus | head -3 | sed 's/MainPID=[0-9]*/MainPID=N/'; systemctl list-unit-files | grep -E 'ticker|cron' ; service cron status | head -2; sudo service ticker start; service ticker status | sed -n 3p | cut -c1-30
# /etc/systemd/system/ticker.service
[Unit]
Description=Ticker
ActiveState=inactive
MainPID=N
ExecMainStatus=15
cron.service              enabled  enabled
ticker.service            disabled enabled
<U+25CF> cron.service - Regular background program processing daemon
     Loaded: loaded (/usr/lib/systemd/system/cron.service; enabled; preset: enabled)
     Active: active (running) 
$ sudo systemctl stop ticker; crontab -l; (echo '* * * * * echo cron ran >> /home/pi/cron.log'; echo '@reboot echo booted >> /home/pi/boot.log') | crontab -; crontab -l; sudo crontab -l; ls /var/spool/cron/crontabs 2>&1; sudo ls /var/spool/cron/crontabs
%w 70
no crontab for pi
* * * * * echo cron ran >> /home/pi/cron.log
@reboot echo booted >> /home/pi/boot.log
no crontab for root
ls: cannot open directory '/var/spool/cron/crontabs': Permission denied
pi
$ cat cron.log; date +%H:%M; grep CRON /var/log/syslog 2>&1 | tail -1; journalctl -u cron --no-pager -n 1 -o cat; echo '@reboot echo booted >> /home/pi/boot.log' | crontab -; crontab -l; cat /var/spool/cron/crontabs/pi; sudo cat /var/spool/cron/crontabs/pi
cron ran
12:01
grep: /var/log/syslog: No such file or directory
(pi) CMD (echo cron ran >> /home/pi/cron.log)
@reboot echo booted >> /home/pi/boot.log
cat: /var/spool/cron/crontabs/pi: Permission denied
@reboot echo booted >> /home/pi/boot.log
$ cat /etc/rc.local 2>&1 | head -3; printf '#!/bin/sh -e\necho rc.local ran > /tmp/rc.txt\npython3 /home/pi/ticker.py > /tmp/ticks.txt &\nexit 0\n' | sudo tee /etc/rc.local > /dev/null; sudo chmod +x /etc/rc.local; ls -l /etc/rc.local | cut -c1-10
cat: /etc/rc.local: No such file or directory
-rwxr-xr-x
$ logger hello from the shell; journalctl -n 1 --no-pager -o cat; journalctl -b --no-pager | head -2 | cut -c17-; journalctl --no-pager -p err | head -2; journalctl -k --no-pager | head -1 | cut -c17-60; journalctl --disk-usage
hello from the shell
raspberrypi systemd[1]: Started ticker.service - Ticker.
raspberrypi python3[1293]: tick 1
-- No entries --
journalctl: (the lab's journal holds what the services say; for the kernel's lines try  dmesg)
Archived and active journals take up 1.3K in the file system.
$ uptime -p; sudo shutdown -c; shutdown; sudo shutdown +5; sudo shutdown -c; echo before the reboot > note.txt; echo temporary > /tmp/gone.txt; sudo reboot
%w 25
up 2 minutes
Shutdown scheduled for Thu 2026-01-01 12:02:14 UTC, use 'shutdown -c' to cancel.
Shutdown scheduled for Thu 2026-01-01 12:06:14 UTC, use 'shutdown -c' to cancel.

Broadcast message from root@raspberrypi on tty1 (Thu 2026-01-01 12:01:14 UTC):

The system will reboot now!

$ uptime -p; cat note.txt; cat /tmp/gone.txt; cat /tmp/rc.txt; head -2 /tmp/ticks.txt; cat boot.log; systemctl is-active ticker; pgrep -af ticker.py | cut -d' ' -f2-; who -b; uptime -s; cut -d. -f1 /proc/uptime
up 0 minutes
before the reboot
cat: /tmp/gone.txt: No such file or directory
rc.local ran
tick 1
tick 2
booted
inactive
python3 /home/pi/ticker.py
         system boot  2026-01-01 12:01
2026-01-01 12:01:14
24
$ journalctl --list-boots | cut -c1-4,37-; journalctl -b --no-pager | grep -c rc.local; journalctl -b -1 --no-pager | tail -2 | cut -c17-; journalctl -b -5 --no-pager; journalctl --boot=1 -o cat --no-pager | head -1 | cut -c1-20; ps -o pid,stime,cmd -p 1; head -1 /proc/stat | wc -w; crontab -r; crontab -l
IDX  FIRST ENTRY                 LAST ENTRY
 -1  Thu 2026-01-01 12:00:00 UTC Thu 2026-01-01 12:01:14 UTC
  0  Thu 2026-01-01 12:01:14 UTC Thu 2026-01-01 12:01:14 UTC
2
raspberrypi systemd[1]: Reached target reboot.target - System Reboot.
raspberrypi systemd[1]: Shutting down.
Data from the specified boot (-5) is not available: No such boot ID in journal
Started ticker.servi
    PID STIME CMD
      1 12:01 /sbin/init
11
no crontab for pi
$ sudo rm /etc/rc.local /etc/systemd/system/ticker.service; sudo pkill -f ticker.py; rm -f ticker.* note.txt boot.log cron.log; sudo systemctl daemon-reload; last reboot 2>&1 | head -1; sudo poweroff
%w 15
-bash: last: (a real Raspberry Pi has this command, the lab's does not:  help  lists the ones that it has)

Broadcast message from root@raspberrypi on tty1 (Thu 2026-01-01 12:01:39 UTC):

The system will power off now!

)_";

const char* const kSessionUnits = R"_($ printf 'while True:\n    pass\n' > busy.py; printf '[Unit]\nDescription=Busy\n\n[Service]\nExecStart=/usr/bin/python3 /home/pi/busy.py\n' | sudo tee /etc/systemd/system/busy.service > /dev/null; printf '[Unit]\nDescription=Bad path\n\n[Service]\nExecStart=/usr/bin/python3 /home/pi/nothere.py\nRestart=always\n' | sudo tee /etc/systemd/system/bad.service > /dev/null; printf '[Unit]\nDescription=No such program\n\n[Service]\nExecStart=/home/pi/nothere\n' | sudo tee /etc/systemd/system/none.service > /dev/null; printf '[Unit]\nDescription=Once\n\n[Service]\nType=oneshot\nExecStart=/usr/bin/python3 -c "print(1)"\n' | sudo tee /etc/systemd/system/once.service > /dev/null; printf 'import sys, time\nprint("<3>an error of my own", flush=True)\nprint("<4>a warning", file=sys.stderr, flush=True)\nprint("plain", flush=True)\ntime.sleep(60)\n' > say.py; printf '[Service]\nExecStart=/usr/bin/python3 /home/pi/say.py\n' | sudo tee /etc/systemd/system/say.service > /dev/null; sudo systemctl daemon-reload
$ sudo systemctl start busy; echo $?; sleep 3; systemctl status busy | grep -E 'Active|CPU|Main'; sudo systemctl stop busy; journalctl -u busy --no-pager -o cat; systemctl status busy | sed -n '3,6p'
0
     Active: active (running) since Thu 2026-01-01 12:00:00 UTC; 3s ago
   Main PID: 1293 (python3)
        CPU: 3.0~s
Started busy.service - Busy.
Stopping busy.service - Busy...
busy.service: Deactivated successfully.
Stopped busy.service - Busy.
busy.service: Consumed 3.0~s CPU time.
     Active: inactive (dead) since Thu 2026-01-01 12:00:03 UTC; 0s ago
    Process: 1293 ExecStart=/usr/bin/python3 /home/pi/busy.py (code=killed, signal=TERM)
   Main PID: 1293 (code=killed, signal=TERM)
        CPU: 3.0~s
$ sudo systemctl start bad; echo $?; sleep 2; systemctl --failed; systemctl status bad | head -8; journalctl -u bad --no-pager | tail -9
0
  UNIT        LOAD   ACTIVE SUB    DESCRIPTION
<U+25CF> bad.service loaded failed failed Bad path

Legend: LOAD   <U+2192> Reflects whether the unit definition was properly loaded.
        ACTIVE <U+2192> The high-level unit activation state, i.e. generalization of SUB.
        SUB    <U+2192> The low-level unit activation state, values depend on unit type.

1 loaded units listed.
<U+00D7> bad.service - Bad path
     Loaded: loaded (/etc/systemd/system/bad.service; static)
     Active: failed (Result: exit-code) since Thu 2026-01-01 12:00:03 UTC; 1s ago
    Process: 1303 ExecStart=/usr/bin/python3 /home/pi/nothere.py (code=exited, status=2/INVALIDARGUMENT)
   Main PID: 1303 (code=exited, status=2/INVALIDARGUMENT)
        CPU: 25ms

Jan 01 12:00:03 raspberrypi systemd[1]: bad.service: Failed with result 'exit-code'.
Jan 01 12:00:03 raspberrypi systemd[1]: bad.service: Scheduled restart job, restart counter is at 4.
Jan 01 12:00:03 raspberrypi systemd[1]: Started bad.service - Bad path.
Jan 01 12:00:03 raspberrypi python3[1303]: python3: can't open file '/home/pi/nothere.py': [Errno 2] No such file or directory
Jan 01 12:00:03 raspberrypi systemd[1]: bad.service: Main process exited, code=exited, status=2/INVALIDARGUMENT
Jan 01 12:00:03 raspberrypi systemd[1]: bad.service: Failed with result 'exit-code'.
Jan 01 12:00:03 raspberrypi systemd[1]: bad.service: Scheduled restart job, restart counter is at 5.
Jan 01 12:00:03 raspberrypi systemd[1]: bad.service: Start request repeated too quickly.
Jan 01 12:00:03 raspberrypi systemd[1]: bad.service: Failed with result 'exit-code'.
Jan 01 12:00:03 raspberrypi systemd[1]: Failed to start bad.service - Bad path.
$ sudo systemctl start none; echo $?; systemctl status none | head -7; journalctl -u none --no-pager
0
<U+00D7> none.service - No such program
     Loaded: loaded (/etc/systemd/system/none.service; static)
     Active: failed (Result: exit-code) since Thu 2026-01-01 12:00:05 UTC; 0s ago
    Process: 1306 ExecStart=/home/pi/nothere (code=exited, status=203/EXEC)
   Main PID: 1306 (code=exited, status=203/EXEC)
        CPU: 2ms

Jan 01 12:00:05 raspberrypi systemd[1]: Started none.service - No such program.
Jan 01 12:00:05 raspberrypi (nothere)[1306]: none.service: Unable to locate executable '/home/pi/nothere': No such file or directory
Jan 01 12:00:05 raspberrypi (nothere)[1306]: none.service: Failed at step EXEC spawning /home/pi/nothere: No such file or directory
Jan 01 12:00:05 raspberrypi systemd[1]: none.service: Main process exited, code=exited, status=203/EXEC
Jan 01 12:00:05 raspberrypi systemd[1]: none.service: Failed with result 'exit-code'.
$ sudo systemctl start once; echo $?; systemctl status once | head -8; journalctl -u once --no-pager -o cat
0
<U+25CB> once.service - Once
     Loaded: loaded (/etc/systemd/system/once.service; static)
     Active: inactive (dead) since Thu 2026-01-01 12:00:05 UTC; 0s ago
    Process: 1310 ExecStart=/usr/bin/python3 -c print(1) (code=exited, status=0/SUCCESS)
   Main PID: 1310 (code=exited, status=0/SUCCESS)
        CPU: 25ms

Jan 01 12:00:05 raspberrypi systemd[1]: Starting once.service - Once...
Starting once.service - Once...
1
once.service: Deactivated successfully.
Finished once.service - Once.
$ sudo systemctl start say; sleep 1; journalctl -p err --no-pager | cut -c17-; echo ==; journalctl -p warning..warning --no-pager -o cat | sort | uniq -c; echo ==; journalctl -p 5 -u bad --no-pager -o cat | sort | uniq -c; journalctl -u say -p 4 --no-pager -o cat; journalctl -p emerg --no-pager
raspberrypi systemd[1]: Failed to start bad.service - Bad path.
raspberrypi (nothere)[1306]: none.service: Failed at step EXEC spawning /home/pi/nothere: No such file or directory
raspberrypi python3[1312]: an error of my own
==
      1 a warning
      6 bad.service: Failed with result 'exit-code'.
      1 bad.service: Start request repeated too quickly.
      1 none.service: Failed with result 'exit-code'.
==
      6 bad.service: Failed with result 'exit-code'.
      5 bad.service: Main process exited, code=exited, status=2/INVALIDARGUMENT
      1 bad.service: Start request repeated too quickly.
      1 Failed to start bad.service - Bad path.
an error of my own
a warning
-- No entries --
$ logger -p user.err disk is full; logger -p local3.warn -s careful; logger plain words; logger -p nonsense x; logger -p user.nonsense x; logger -p nosuch.err x; journalctl -p notice -t pi --no-pager -o cat; journalctl -p err -t pi --no-pager -o cat; journalctl -p loud; echo $?; journalctl -p 1..x; echo $?
<156>Jan  1 12:00:06 pi: careful
logger: unknown priority name: nonsense
logger: unknown priority name: user.nonsense
logger: unknown facility name: nosuch.err
disk is full
careful
plain words
disk is full
Unknown log level loud
1
Failed to parse log level range 1..x
1
$ systemctl --failed --no-legend; systemctl list-units --state=failed,inactive --no-legend | cut -c1-40; sudo systemctl reset-failed; systemctl --failed; systemctl list-units | head -3; systemctl list-units | tail -2; systemctl list-units --state=inactive | tail -3; systemctl list-units --all | tail -2; systemctl list-units --type=service --state=running | tail -1; sudo systemctl stop say
<U+25CF> bad.service  loaded failed failed Bad path
<U+25CF> none.service loaded failed failed No such program
<U+25CF> bad.service      loaded failed   faile
  busy.service     loaded inactive dead 
<U+25CF> none.service     loaded failed   faile
  once.service     loaded inactive dead 
  pigpiod.service  loaded inactive dead 
  rc-local.service loaded inactive dead 
  ssh.service      loaded inactive dead 
  UNIT LOAD ACTIVE SUB DESCRIPTION

0 loaded units listed.
  UNIT                      LOAD   ACTIVE SUB     DESCRIPTION
  avahi-daemon.service      loaded active running Avahi mDNS/DNS-SD Stack
  bluetooth.service         loaded active running Bluetooth service
11 loaded units listed. Pass --all to see loaded but inactive units, too.
To show all installed unit files use 'systemctl list-unit-files'.

7 loaded units listed.
To show all installed unit files use 'systemctl list-unit-files'.
18 loaded units listed.
To show all installed unit files use 'systemctl list-unit-files'.
11 loaded units listed.
)_";

const char* const kSessionAgain = R"_($ printf 'import time\nwhile True:\n    time.sleep(0.5)\n' > a.py; cp a.py b.py; python3 a.py > log.txt 2>&1 &
[1] 1292
$ sleep 1; kill %1; (crontab -l 2>/dev/null; echo '@reboot python3 /home/pi/b.py > /home/pi/cron.log 2>&1') | crontab -; date +%T; uptime -p; cut -d. -f1 /proc/uptime; sudo reboot
%w 8
[1]+  Terminated              python3 a.py > log.txt 2>&1
12:00:01
up 1 minute
62

Broadcast message from root@raspberrypi on tty1 (Thu 2026-01-01 12:00:01 UTC):

The system will reboot now!

$ date +%T; uptime -s; who -b; uptime -p; cut -d. -f1 /proc/uptime; pgrep -af b.py | cut -d' ' -f2-; cut -d' ' -f1-3 /proc/loadavg; systemctl status cron | grep Active | cut -c1-70; journalctl --list-boots | cut -c1-4,37-
12:00:08
2026-01-01 12:00:01
         system boot  2026-01-01 12:00
up 0 minutes
6
sh -c python3 /home/pi/b.py > /home/pi/cron.log 2>&1
python3 /home/pi/b.py
0.00 0.00 0.00
     Active: active (running) since Thu 2026-01-01 12:00:01 UTC; 6s ag
IDX  FIRST ENTRY                 LAST ENTRY
 -1  Thu 2026-01-01 12:00:01 UTC Thu 2026-01-01 12:00:01 UTC
  0  Thu 2026-01-01 12:00:01 UTC Thu 2026-01-01 12:00:01 UTC
$ crontab -r; sudo pkill -f b.py; sleep 1; jobs; ps -o pid,args | grep -c python3; uptime | cut -d, -f1
0
 12:00:09 up 0 min
)_";

const char* const kSessionLinux = R"_($ systemctl status heartbeat | head -6
<U+25CF> heartbeat.service - A heartbeat on GPIO17
     Loaded: loaded (/etc/systemd/system/heartbeat.service; enabled; preset: enabled)
     Active: active (running) since Thu 2026-01-01 12:00:00 UTC; 0s ago
 Invocation: 4c6e579bf80039bd6fcff14788039f03
   Main PID: 1293 (python3)
      Tasks: 1 (limit: 3918)
$ sleep 12; journalctl -u heartbeat -n 3 --no-pager
Jan 01 12:00:00 raspberrypi systemd[1]: Started heartbeat.service - A heartbeat on GPIO17.
Jan 01 12:00:10 raspberrypi python3[1293]: 10 beats
$ pinctrl get 17,27,22; pinctrl set 27 op dh; pinctrl get 27; pinctrl set 27 op dl
17: op dh pd | hi // GPIO17 = output
27: ip    pd | lo // GPIO27 = input
22: ip    pd | lo // GPIO22 = input
27: op dh pd | hi // GPIO27 = output
$ crontab -l; ls -l
# m h  dom mon dow   command
* * * * * date >> /home/pi/minutes.log
total 12
-rw-r--r-- 1 pi pi 454 Jan  1 11:00 heartbeat.py
-rw-r--r-- 1 pi pi 333 Jan  1 11:00 main.py
-rw-r--r-- 1 pi pi 477 Jan  1 11:00 watch.sh
$ bash watch.sh
%w 2.5
%c
12:00:12  ~'C  load 0.1~  button up
12:00:13  ~'C  load 0.1~  button up
12:00:14  ~'C  load 0.1~  button up
^C
watched for 2 s
$ python3 main.py
%w 1.5
%c
Hold the button: the second LED lights. Ctrl+C ends this.
^CTraceback (most recent call last):
  File "/home/pi/main.py", line 11, in <module>
    pause()
KeyboardInterrupt

$ sleep 45; cat minutes.log; uptime
Thu  1 Jan 12:01:00 UTC 2026
 12:01:01 up 2 min,  1 user,  load average: 0.0~, 0.0~, 0.05
$ sudo systemctl stop heartbeat; systemctl is-active heartbeat; pinctrl get 17; ps aux | grep -c heartbeat
inactive
17: op dl pd | lo // GPIO17 = output
0
$ sudo systemctl start heartbeat; sudo reboot
%w 12

Broadcast message from root@raspberrypi on tty1 (Thu 2026-01-01 12:01:01 UTC):

The system will reboot now!

$ uptime -p; systemctl is-active heartbeat; pinctrl get 17 | cut -c1-5; journalctl -u heartbeat -b --no-pager -o cat | head -2; journalctl -b -1 --no-pager -o cat | tail -4; journalctl --list-boots | wc -l; ls
up 0 minutes
active
17: o
Started heartbeat.service - A heartbeat on GPIO17.
10 beats
heartbeat.service: Deactivated successfully.
Stopped heartbeat.service - A heartbeat on GPIO17.
Reached target reboot.target - System Reboot.
Shutting down.
3
heartbeat.py  main.py  minutes.log  watch.sh
)_";

const char* const kSessionNet = R"_($ hostname -I; hostname; ip -4 -br addr; ip route; cat /etc/resolv.conf; iwgetid; iwgetid -r; cat /sys/class/net/wlan0/operstate
192.168.1.101 
raspberrypi
lo               UNKNOWN        127.0.0.1/8 
wlan0            UP             192.168.1.101/24 
default via 192.168.1.1 dev wlan0 proto dhcp src 192.168.1.101 metric 600 
192.168.1.0/24 dev wlan0 proto kernel scope link src 192.168.1.101 metric 600 
# Generated by NetworkManager
nameserver 192.168.1.1
wlan0     ESSID:"Lab"
Lab
up
$ ip addr show wlan0; ip link show lo | head -1; ifconfig wlan0 | head -3; iwconfig wlan0 2>&1 | head -3; ip neigh
3: wlan0: <BROADCAST,MULTICAST,UP,LOWER_UP> mtu 1500 qdisc pfifo_fast state UP group default qlen 1000
    link/ether dc:a6:32:00:00:65 brd ff:ff:ff:ff:ff:ff
    inet 192.168.1.101/24 brd 192.168.1.255 scope global dynamic noprefixroute wlan0
       valid_lft 86337sec preferred_lft 86337sec
1: lo: <LOOPBACK,UP,LOWER_UP> mtu 65536 qdisc noqueue state UNKNOWN mode DEFAULT group default qlen 1000
wlan0: flags=4163<UP,BROADCAST,RUNNING,MULTICAST>  mtu 1500
        inet 192.168.1.101  netmask 255.255.255.0  broadcast 192.168.1.255
        ether dc:a6:32:00:00:65  txqueuelen 1000  (Ethernet)
wlan0     IEEE 802.11  ESSID:"Lab"  
          Mode:Managed  Frequency:2.437 GHz  Access Point: E8:48:B8:00:00:01   
          Bit Rate=72.2 Mb/s   Tx-Power=31 dBm   
192.168.1.1 dev wlan0 lladdr e8:48:b8:00:00:01 REACHABLE 
$ nmcli dev status; nmcli -t -f active,ssid dev wifi | head -2; nmcli dev wifi | head -2; rfkill; nmcli con show | head -3; nmcli general status | tail -1 | cut -c1-40; rfkill list | head -3
DEVICE  TYPE      STATE                   CONNECTION 
wlan0   wifi      connected               Lab        
lo      loopback  connected (externally)  lo         
eth0    ethernet  unavailable             --         
yes:Lab
IN-USE  BSSID              SSID  MODE   CHAN  RATE        SIGNAL  BARS  SECURITY 
*       E8:48:B8:00:00:01  Lab   Infra  6     130 Mbit/s  100     <U+2582><U+2584><U+2586><U+2588>  WPA2     
ID TYPE      DEVICE      SOFT      HARD
 0 bluetooth hci0   unblocked unblocked
 1 wlan      phy0   unblocked unblocked
NAME                UUID                                  TYPE      DEVICE 
Lab                 b06aa260-e841-c9d5-5066-eaa01050edfb  wifi      wlan0  
lo                  7ce8636c-076f-5f42-3166-76f7ca5ccfbe  loopback  lo     
connected   full          enabled  enabl
0: hci0: Bluetooth
	Soft blocked: no
	Hard blocked: no
$ ping -c 3 192.168.1.1 | sed 's/time=[0-9.]* ms/time=T ms/; s/time [0-9]*ms/time Tms/; s/= [0-9./]* ms/= T ms/'; echo $?; ping -c 1 -W 1 192.168.1.77 | tail -3; ping -c 2 192.168.1.77; echo $?; ping -c 1 -W 1 10.1.2.3 | tail -2
PING 192.168.1.1 (192.168.1.1) 56(84) bytes of data.
64 bytes from 192.168.1.1: icmp_seq=1 ttl=64 time=T ms
64 bytes from 192.168.1.1: icmp_seq=2 ttl=64 time=T ms
64 bytes from 192.168.1.1: icmp_seq=3 ttl=64 time=T ms

--- 192.168.1.1 ping statistics ---
3 packets transmitted, 3 received, 0% packet loss, time Tms
rtt min/avg/max/mdev = T ms
0

--- 192.168.1.77 ping statistics ---
1 packets transmitted, 0 received, 100% packet loss, time 0ms
PING 192.168.1.77 (192.168.1.77) 56(84) bytes of data.
From 192.168.1.101 icmp_seq=1 Destination Host Unreachable
From 192.168.1.101 icmp_seq=2 Destination Host Unreachable

--- 192.168.1.77 ping statistics ---
2 packets transmitted, 0 received, +2 errors, 100% packet loss, time 1000ms
pipe 2
1
--- 10.1.2.3 ping statistics ---
1 packets transmitted, 0 received, 100% packet loss, time 0ms
$ ping -c 1 raspberrypi.local | head -2 | sed 's/time=[0-9.]* ms/time=T ms/'; ping -c 1 localhost | sed -n 2p | sed 's/time=[0-9.]* ms/time=T ms/'; ping -c 1 8.8.8.8; echo $?; ping -c 1 example.com; echo $?
PING raspberrypi.local (192.168.1.101) 56(84) bytes of data.
64 bytes from raspberrypi.local (192.168.1.101): icmp_seq=1 ttl=64 time=T ms
64 bytes from localhost (127.0.0.1): icmp_seq=1 ttl=64 time=T ms
PING 8.8.8.8 (8.8.8.8) 56(84) bytes of data.

--- 8.8.8.8 ping statistics ---
1 packets transmitted, 0 received, 100% packet loss, time 0ms
1
ping: example.com: Name or service not known
2
$ python3 server.py > server.log 2>&1 &
%w 2
[1] ~
$ cat server.log; ss -tln; sudo ss -tlnp | tail -1; netstat -tln; sudo netstat -tlnp | tail -1; python3 server.py 2>&1 | tail -1; python3 -c $'from flask import Flask\nFlask("two").run(host="0.0.0.0", port=5000)' 2>&1 | tail -2; curl -s localhost:5000/state; echo; curl -s -X POST -H 'Content-Type: application/json' -d '{"lamp": 40}' http://127.0.0.1:5000/state; echo; curl -s "http://$(hostname -I | cut -d' ' -f1):5000/state"; echo
 * Serving Flask app 'server'
 * Debug mode: off
WARNING: This is a development server. Do not use it in a production deployment. Use a production WSGI server instead.
 * Running on all addresses (0.0.0.0)
 * Running on http://127.0.0.1:5000
 * Running on http://192.168.1.101:5000
Press CTRL+C to quit
192.168.1.121 - - [01/Jan/2026 12:00:12] "POST /state HTTP/1.0" 200 -
State  Recv-Q Send-Q Local Address:Port Peer Address:PortProcess
LISTEN 0      128          0.0.0.0:5000      0.0.0.0:*    
LISTEN 0      128          0.0.0.0:5000      0.0.0.0:*    users:(("python3",pid=1291,fd=3))
Active Internet connections (only servers)
Proto Recv-Q Send-Q Local Address           Foreign Address         State      
tcp        0      0 0.0.0.0:5000            0.0.0.0:*               LISTEN     
tcp        0      0 0.0.0.0:5000            0.0.0.0:*               LISTEN      1291/python3
lgpio.error: 'GPIO busy'
Address already in use
Port 5000 is in use by another program. Either identify and stop that program, or start the server with a different port.
{"arm":0,"lamp":0}

{"arm":0,"lamp":40}

{"arm":0,"lamp":40}

$ curl -sI localhost:5000/ | sed 's/^Date: .*/Date: D/' | tr -d '\r'; curl -s localhost:5000/ | head -2 | cut -c1-40; curl -s -o page.html -w '%{http_code} %{size_download}\n' localhost:5000/; wc -c < page.html; curl -s localhost:5000/nowhere | head -3; curl -s -o /dev/null -w '%{http_code}\n' localhost:5000/nowhere
HTTP/1.1 200 OK
Server: Werkzeug/3.1.3 Python/3.13.5
Date: D
Content-Type: text/html; charset=utf-8
Content-Length: 2004
Connection: close

<!doctype html>
<html lang="en"><head><meta charset="utf
200 2004
2004
<!doctype html>
<html lang=en>
<title>404 Not Found</title>
404
$ wget -qO- localhost:5000/state; echo; wget -q localhost:5000/state -O state.json; cat state.json; echo; wget localhost:5000/state 2>&1 | sed 's/^--.*--  /--T--  /; s/[0-9-]* [0-9:]* (.*) - /D (S) - /' ; ls state*
{"arm":0,"lamp":40}

{"arm":0,"lamp":40}

--T--  http://localhost:5000/state
Resolving localhost (localhost)... 127.0.0.1
Connecting to localhost (localhost)|127.0.0.1|:5000... connected.
HTTP request sent, awaiting response... 200 OK
Length: 20 [application/json]
Saving to: <U+2018>state<U+2019>

state               100%[===================>]      20  --.-KB/s    in 0.002s   

D (S) - <U+2018>state<U+2019> saved [20/20]

state  state.json
$ python3 -c $'import urllib.request, json\nr = urllib.request.urlopen("http://localhost:5000/state")\nprint(r.status, json.load(r))'; python3 -c $'import requests\nr = requests.post("http://localhost:5000/state", json={"arm": 30})\nprint(r.status_code, r.json())'; tail -2 server.log | sed 's/\[.*\]/[D]/'
200 {'arm': 0, 'lamp': 40}
200 {'arm': 30, 'lamp': 40}
127.0.0.1 - - [D] "GET /state HTTP/1.1" 200 -
127.0.0.1 - - [D] "POST /state HTTP/1.1" 200 -
$ nc -zv localhost 5000; nc -zv localhost 5001; echo $?; printf 'GET /state HTTP/1.0\r\n\r\n' | nc localhost 5000 | sed 's/^Date: .*/Date: D/' | tr -d '\r'; curl -s localhost:5001/; echo $?; curl -s --max-time 2 http://192.168.1.77/; echo $?; kill %1; sleep 0.2; curl -s localhost:5000/state; echo $?
Connection to localhost (127.0.0.1) 5000 port [tcp/*] succeeded!
nc: connect to localhost (127.0.0.1) port 5001 (tcp) failed: Connection refused
1
HTTP/1.1 200 OK
Server: Werkzeug/3.1.3 Python/3.13.5
Date: D
Content-Type: application/json
Content-Length: 21
Connection: close

{"arm":30,"lamp":40}
7
28
[1]+  Terminated              python3 server.py > server.log 2>&1
7
$ curl -s https://example.com | head -2; echo $?; curl -sS https://example.com; wget -q https://example.com; echo $?; ping -c 1 raspberrypi.org 2>&1 | head -2; nslookup example.com 2>&1 | head -3; host localhost 2>&1 | head -2; dig +short localhost 2>&1 | head -2
0
curl: (6) Could not resolve host: example.com
(the lab's network ends at its router: nothing of it goes out to the internet)
4
ping: raspberrypi.org: Name or service not known
Server:		192.168.1.1
Address:	192.168.1.1#53

localhost has address 127.0.0.1
-bash: dig: command not found
$ python3 -m http.server 8000 > web.log 2>&1 &
%w 2
[1] ~
$ curl -s localhost:8000/ | head -5; curl -s localhost:8000/state.json; echo; curl -s -o /dev/null -w '%{http_code}\n' localhost:8000/none; cat web.log | sed 's/\[.*\]/[D]/'; kill %1; wait 2> /dev/null; jobs
<!DOCTYPE HTML>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Directory listing for /</title>
{"arm":0,"lamp":40}

404
Serving HTTP on 0.0.0.0 port 8000 (http://0.0.0.0:8000/) ...
127.0.0.1 - - [D] "GET / HTTP/1.1" 200 -
127.0.0.1 - - [D] "GET /state.json HTTP/1.1" 200 -
127.0.0.1 - - [D] code 404, message File not found
127.0.0.1 - - [D] "GET /none HTTP/1.1" 404 -
$ ssh pi@192.168.1.1; scp a b; git clone https://example.com/x.git; ifconfig wlan0 down; ip link set wlan0 down; arp -a; arp | tail -1; sudo raspi-config nonint get_wifi_country
ssh: (the lab's Raspberry Pi has one terminal, this one: there is no other computer to log in from or to)
scp: (the lab's network ends at its router, and no computer in it takes files this way: there is nothing for scp to copy from or to)
git: (the lab's Raspberry Pi is not connected to the internet outside the lab, so git has nothing to fetch from)
SIOCSIFFLAGS: Operation not permitted
RTNETLINK answers: Operation not permitted
? (192.168.1.1) at e8:48:b8:00:00:01 [ether] on wlan0
192.168.1.1              ether   e8:48:b8:00:00:01   C                     wlan0
GB
$ sudo nmcli radio wifi off; sleep 1; hostname -I; nmcli radio wifi; iwgetid; echo $?; ip -4 -br addr; ping -c 1 192.168.1.1; echo $?; curl -sS http://192.168.1.1/; echo $?; sudo iwlist wlan0 scan; rfkill list | tail -3

disabled
255
lo               UNKNOWN        127.0.0.1/8 
ping: connect: Network is unreachable
2
curl: (7) Failed to connect to 192.168.1.1 port 80 after 0 ms: Could not connect to server
7
wlan0     Interface doesn't support scanning : Network is down

1: phy0: Wireless LAN
	Soft blocked: yes
	Hard blocked: no
$ sudo nmcli radio wifi on; sleep 8; hostname -I; nmcli -t -f active,ssid dev wifi; sudo ifconfig wlan0 down; sleep 1; cat /sys/class/net/wlan0/operstate; sudo ip link set wlan0 up; sleep 8; cat /sys/class/net/wlan0/operstate; ping -c 1 192.168.1.1 | tail -2 | head -1
192.168.1.101 
yes:Lab
down
up
1 packets transmitted, 1 received, 0% packet loss, time 2ms
)_"
    R"_($ sudo nmcli dev disconnect wlan0; sleep 1; hostname -I; sudo nmcli dev wifi connect Lab password wrong; echo $?; sudo nmcli dev wifi connect Nowhere password 12345678; echo $?; sudo nmcli dev wifi connect Lab password 12345678 | sed 's/with .*/with U/'; hostname -I
Device 'wlan0' successfully disconnected.

Error: Connection activation failed: Secrets were required, but not provided.
4
Error: No network with SSID 'Nowhere' found.
10
Device 'wlan0' successfully activated with U
192.168.1.101 
$ echo ping | nc -l -p 7000 > got.txt & sleep 0.5; echo hello over the wire | nc localhost 7000; wait; cat got.txt; nc -zv localhost 7000; nc -z nowhere.local 80; echo $?
[1] ~
ping
[1]+  Done                    echo ping | nc -l -p 7000 > got.txt
hello over the wire
nc: connect to localhost (127.0.0.1) port 7000 (tcp) failed: Connection refused
nc: getaddrinfo for host "nowhere.local" port 80: Name or service not known
1
)_";

const char* const kSessionWeb = R"_($ python3 web_app.py > web.log 2>&1 &
%w 3
[1] ~
$ curl localhost:5000/; curl -s localhost:5000/old; echo "[$?]"; curl -sL localhost:5000/old; curl -s -o /dev/null -w '%{http_code} %{redirect_url}\n' localhost:5000/old; curl -sL -o /dev/null -w '%{http_code} %{num_redirects} %{url_effective}\n' localhost:5000/old
home
<!doctype html>
<html lang=en>
<title>Redirecting...</title>
<h1>Redirecting...</h1>
<p>You should be redirected automatically to the target URL: <a href="/new">/new</a>. If not, click the link.
[0]
the new page
302 http://localhost:5000/new
200 1 http://localhost:5000/new
$ curl -sI localhost:5000/old | sed 's/^Date: .*/Date: D/' | tr -d '\r'; curl -sIL localhost:5000/old | grep -c HTTP; curl -sL localhost:5000/loop; echo "[$?]"; curl -sL --max-redirs 3 -w '%{num_redirects} %{exitcode} %{errormsg}\n' localhost:5000/loop
HTTP/1.1 302 FOUND
Server: Werkzeug/3.1.3 Python/3.13.5
Date: D
Location: /new
Content-Type: text/html; charset=utf-8
Content-Length: 195
Connection: close

2
[47]
3 47 Maximum (3) redirects followed
$ curl -s -o /dev/null -w '%{http_code}\n' http://localhost:1/; echo "[$?]"; curl -s -w '%{http_code} %{exitcode} [%{errormsg}] %{remote_port} %{http_version}|%{onerror}failed\n' localhost:1; curl -s -o /dev/null -w '%{http_code} %{http_version} %{scheme} %{remote_ip}:%{remote_port} %{content_type} %{size_download} %{method} %{nosuch}%%|%x|\t|%{onerror}no\n' localhost:5000/
000
[7]
000 7 [Failed to connect to localhost port 1 after 0 ms: Could not connect to server] -1 0|failed
curl: unknown --write-out variable: 'nosuch'
200 1.1 http 127.0.0.1:5000 text/html; charset=utf-8 5 GET %|%x|	|
$ curl -s -d a=1 -d b=2 localhost:5000/echo; curl -s -G -d q=tea --data-urlencode 'note=a b&c' localhost:5000/echo; curl -s --json '{"lamp": 40}' localhost:5000/echo; curl -s -X PUT -H 'Content-Type: text/plain' -H 'Accept:' -A robot/1.0 -u pi:raspberry -d hello localhost:5000/echo
{"accept":"*/*","agent":"curl/8.14.1","args":{},"auth":null,"data":"a=1&b=2","form":{"a":"1","b":"2"},"json":null,"kind":"application/x-www-form-urlencoded","method":"POST"}
{"accept":"*/*","agent":"curl/8.14.1","args":{"note":"a b&c","q":"tea"},"auth":null,"data":"","form":{},"json":null,"kind":null,"method":"GET"}
{"accept":"application/json","agent":"curl/8.14.1","args":{},"auth":null,"data":"{\"lamp\": 40}","form":{},"json":{"lamp":40},"kind":"application/json","method":"POST"}
{"accept":null,"agent":"robot/1.0","args":{},"auth":"Basic cGk6cmFzcGJlcnJ5","data":"hello","form":{},"json":null,"kind":"text/plain","method":"PUT"}
$ echo 'from a file' > note.txt; curl -s -d @note.txt localhost:5000/echo | grep -o '"data":"[^"]*"'; curl -s -T note.txt localhost:5000/echo | grep -o '"data":"[^"]*","form":{},"json":null,"kind":[^,]*,"method":"[A-Z]*"'; curl -s -d @nofile localhost:5000/echo; echo "[$?]"
"data":"from a file"
"data":"from a file\n","form":{},"json":null,"kind":null,"method":"PUT"
curl: Failed to open nofile
curl: option -d: error encountered when reading a file
curl: try 'curl --help' or 'curl --manual' for more information
[26]
$ curl -f localhost:5000/none; echo "[$?]"; curl -sf localhost:5000/none; echo "[$?]"; curl -s --fail-with-body localhost:5000/none | head -2; curl -sS -o /dev/null -w '%{http_code}\n' localhost:5000/none; curl -s -o out.txt localhost:5000/new; cat out.txt; curl -sO localhost:5000/new; cat new
curl: (22) The requested URL returned error: 404
[22]
[22]
<!doctype html>
<html lang=en>
404
the new page
the new page
$ curl localhost:5000/new | cat; curl localhost:5000/new -o out2.txt; curl localhost:1 | cat; x=$(curl -s localhost:5000/new); echo "$x"
the new page
  % Total    % Received % Xferd  Average Speed   Time    Time     Time  Current
                                 Dload  Upload   Total   Spent    Left  Speed
100    13  100    13    0     0 ~      0 --:--:-- --:--:-- --:--:-- ~
  % Total    % Received % Xferd  Average Speed   Time    Time     Time  Current
                                 Dload  Upload   Total   Spent    Left  Speed
100    13  100    13    0     0 ~      0 --:--:-- --:--:-- --:--:-- ~
  % Total    % Received % Xferd  Average Speed   Time    Time     Time  Current
                                 Dload  Upload   Total   Spent    Left  Speed
  0     0    0     0    0     0      0      0 --:--:-- --:--:-- --:--:--     0
curl: (7) Failed to connect to localhost port 1 after 0 ms: Could not connect to server
the new page
$ curl -v localhost:5000/new 2>&1 | sed 's/^< Date: .*/< Date: D/' | tr -d '\r'
* Host localhost:5000 was resolved.
* IPv6: (none)
* IPv4: 127.0.0.1
*   Trying 127.0.0.1:5000...
* Connected to localhost (127.0.0.1) port 5000
* using HTTP/1.x
> GET /new HTTP/1.1
> Host: localhost:5000
> User-Agent: curl/8.14.1
> Accept: */*
> 
* Request completely sent off
< HTTP/1.1 200 OK
< Server: Werkzeug/3.1.3 Python/3.13.5
< Date: D
< Content-Type: text/html; charset=utf-8
< Content-Length: 13
< Connection: close
< 
the new page
  % Total    % Received % Xferd  Average Speed   Time    Time     Time  Current
                                 Dload  Upload   Total   Spent    Left  Speed
100    13  100    13    0     0 ~      0 --:--:-- --:--:-- --:--:-- ~
* shutting down connection #0
$ curl -V | head -1; curl --help | head -3; curl -Q; echo "[$?]"; curl --nosuch x; curl -o; echo "[$?]"; curl ftp://localhost/x; echo "[$?]"; curl foo://localhost/x; curl file:///home/pi/note.txt; curl file:///home/pi/none; echo "[$?]"; curl -s -w '%{time_total}\n' -o /dev/null localhost:5000/ | sed 's/[0-9]/N/g'
curl 8.14.1 (aarch64-unknown-linux-gnu) libcurl/8.14.1
Usage: curl [options...] <url>
 -d, --data <data>           HTTP POST data
 -f, --fail                  Fail fast with no output on HTTP errors
curl: (the lab's curl has no option -Q: 'curl --help' lists what it has)
[2]
curl: (the lab's curl has no option --nosuch: 'curl --help' lists what it has)
curl: option -o: requires parameter
curl: try 'curl --help' or 'curl --manual' for more information
[2]
curl: (the lab's curl and wget speak HTTP only: they have no ftp)
[1]
curl: (1) Protocol "foo" not supported
from a file
curl: (37) Couldn't open file /home/pi/none
[37]
N.NNNNNN
$ wget -q -O - localhost:5000/old; wget localhost:5000/old 2>&1 | sed 's/^--.*--  /--T--  /; s/[0-9-]* [0-9:]* (.*) - /D (S) - /; s/in [0-9.]*s/in Ns/'; ls; wget -q localhost:5000/old; ls old*
the new page
--T--  http://localhost:5000/old
Resolving localhost (localhost)... 127.0.0.1
Connecting to localhost (localhost)|127.0.0.1|:5000... connected.
HTTP request sent, awaiting response... 302 FOUND
Location: /new [following]
--T--  http://localhost:5000/new
Connecting to localhost (localhost)|127.0.0.1|:5000... connected.
HTTP request sent, awaiting response... 200 OK
Length: 13 [text/html]
Saving to: <U+2018>old<U+2019>

old                 100%[===================>]      13  --.-KB/s    in Ns   

D (S) - <U+2018>old<U+2019> saved [13/13]

main.py  new  note.txt  old  out2.txt  out.txt  web_app.py  web.log
old  old.1
$ wget --spider localhost:5000/new 2>&1 | sed 's/^--.*--  /--T--  /'; wget --spider localhost:5000/none 2>&1 | tail -2; wget -q --spider localhost:5000/none; echo "[$?]"; wget -q localhost:5000/none; echo "[$?]"; wget -q localhost:1; echo "[$?]"
Spider mode enabled. Check if remote file exists.
--T--  http://localhost:5000/new
Resolving localhost (localhost)... 127.0.0.1
Connecting to localhost (localhost)|127.0.0.1|:5000... connected.
HTTP request sent, awaiting response... 200 OK
Length: 13 [text/html]
Remote file exists and could contain further links,
but recursion is disabled -- not retrieving.

HTTP request sent, awaiting response... 404 NOT FOUND
Remote file does not exist -- broken link!!!
[8]
[8]
[4]
$ wget -S -q -O /dev/null localhost:5000/new 2>&1 | sed 's/Date: .*/Date: D/'; wget -S -O /dev/null localhost:5000/new 2>&1 | sed -n 4,6p; wget localhost:5000/loop 2>&1 | tail -2; echo "[${PIPESTATUS[0]}]"; wget -V | head -1; wget ftp://localhost/x; wget foo://x/y; echo "[$?]"; wget; wget -O- -q localhost:5000/ | wc -c; wget localhost:5000/ -O - 2>&1 | sed 's/^--.*--  /--T--  /; s/[0-9-]* [0-9:]* (.*) - /D (S) - /; s/in [0-9.]*s/in Ns/'
  HTTP/1.1 200 OK
  Server: Werkzeug/3.1.3 Python/3.13.5
  Date: D
  Content-Type: text/html; charset=utf-8
  Content-Length: 13
  Connection: close
HTTP request sent, awaiting response... 
  HTTP/1.1 200 OK
  Server: Werkzeug/3.1.3 Python/3.13.5
HTTP request sent, awaiting response... 302 FOUND
20 redirections exceeded.
[8]
GNU Wget 1.25.0 built on linux-gnu.
wget: (the lab's curl and wget speak HTTP only: they have no ftp)
foo://x/y: Unsupported scheme <U+2018>foo<U+2019>.
[1]
wget: missing URL
Usage: wget [OPTION]... [URL]...

Try `wget --help' for more options.
5
--T--  http://localhost:5000/
Resolving localhost (localhost)... 127.0.0.1
Connecting to localhost (localhost)|127.0.0.1|:5000... connected.
HTTP request sent, awaiting response... 200 OK
Length: 5 [text/html]
Saving to: <U+2018>STDOUT<U+2019>

home
-                   100%[===================>]       5  --.-KB/s    in Ns   

D (S) - written to stdout [5/5]

$ kill %1; wait 2> /dev/null; cat web.log | sed 's/\[.*\]/[D]/' | tail -8
127.0.0.1 - - [D] "GET /loop HTTP/1.1" 302 -
127.0.0.1 - - [D] "GET /loop HTTP/1.1" 302 -
127.0.0.1 - - [D] "GET /loop HTTP/1.1" 302 -
127.0.0.1 - - [D] "GET /loop HTTP/1.1" 302 -
127.0.0.1 - - [D] "GET /loop HTTP/1.1" 302 -
127.0.0.1 - - [D] "GET /loop HTTP/1.1" 302 -
127.0.0.1 - - [D] "GET / HTTP/1.1" 200 -
127.0.0.1 - - [D] "GET / HTTP/1.1" 200 -
)_";

const char* const kSessionPins = R"_($ pinctrl get 18; pinctrl get 0,2-4; pinctrl get 99; pinctrl get 30; pinctrl lev 18; pinctrl set 18 op dh; pinctrl get 18; pinctrl lev 18,23; pinctrl set 18 dl; pinctrl lev 18; pinctrl set 18 ip pd; pinctrl get 18
18: no    pd | -- // GPIO18 = none
 0: ip    pu | hi // ID_SDA/GPIO0 = input
 2: a3    pu | hi // GPIO2 = SDA1
 3: a3    pu | hi // GPIO3 = SCL1
 4: no    pu | -- // GPIO4 = none
Unknown GPIO "99"
pinctrl: (GPIO 30 belongs to the board itself: the lab's Raspberry Pi has the GPIOs of its header, 0 to 27)
-
18: op dh pd | hi // GPIO18 = output
1 -
0
18: ip    pd | lo // GPIO18 = input
$ pinctrl get | sed -n 1,5p; pinctrl get | wc -l; pinctrl funcs 18; pinctrl funcs 16 | cut -c1-44; pinctrl help | head -3; raspi-gpio get 18; pinctrl -p | sed -n 1,4p; pinctrl -p get 12; pinctrl -p lev 12
 0: ip    pu | hi // ID_SDA/GPIO0 = input
 1: ip    pu | hi // ID_SCL/GPIO1 = input
 2: a3    pu | hi // GPIO2 = SDA1
 3: a3    pu | hi // GPIO3 = SCL1
 4: no    pu | -- // GPIO4 = none
28
18, GPIO18, SPI1_CE0, DPI_D14, I2S0_SCLK, PWM0_CHAN2, I2S1_SCLK, SYS_RIO018, PROC_RIO018, PIO18, GPCLK1
16, GPIO16, SPI1_CE2, DPI_D12, DSI0_TE_EXT, 
pinctrl shows and sets what the pins of the header are: (the lab's own summary)
  pinctrl [-p] [get [GPIO]]          what each pin is set to, its pull and its level
  pinctrl [-p] set GPIO [options]    ip: input  op: output  pu pd pn: pull up, down, none  dh dl: drive high, low
raspi-gpio is deprecated - use `pinctrl` instead.
18: ip    pd | lo // GPIO18 = input
 1: 3v3
 2: 5v
 3: a3    pu | hi // GPIO2 = SDA1
 4: 5v
12: ip    pd | lo // GPIO18 = input
0
$ pinctrl set 23 dh; pinctrl set; pinctrl set 18; pinctrl -x; pinctrl poll; pinctrl get 18 19; pinctrl set 18 zz; pinctrl get GPIO18; pinctrl get ID_SDA; pinctrl get 14,15; pinctrl get 7-11
Can't set pin value, not an output
Need GPIO number to set
Need a function or pull to set
Unknown option '-x' - try "pinctrl help"
Need GPIO number to poll
Too many arguments
Unknown argument "zz"
18: ip    pd | lo // GPIO18 = input
 0: ip    pu | hi // ID_SDA/GPIO0 = input
14: a4    pd | lo // GPIO14 = TXD0
15: a4    pd | lo // GPIO15 = RXD0
 7: op dh pu | hi // GPIO7 = output
 8: op dh pu | hi // GPIO8 = output
 9: a0    pd | lo // GPIO9 = SPI0_MISO
10: a0    pd | lo // GPIO10 = SPI0_MOSI
11: a0    pd | lo // GPIO11 = SPI0_SCLK
$ gpiodetect; gpioinfo | sed -n 1,4p; gpioinfo | grep -n 'GPIO18\|GPIO23'; gpioinfo GPIO18; gpioinfo -c gpiochip0 18; gpioget -c gpiochip0 23; gpioget --numeric -c gpiochip0 18 23; gpioget GPIO23; gpioget 23; gpioget -c gpiochip4 --unquoted 23
gpiochip0 [pinctrl-rp1] (54 lines)
gpiochip10 [gpio-brcmstb@107d508500] (32 lines)
gpiochip11 [gpio-brcmstb@107d508520] (4 lines)
gpiochip12 [gpio-brcmstb@107d517c00] (17 lines)
gpiochip13 [gpio-brcmstb@107d517c20] (6 lines)
gpiochip0 - 54 lines:
	line   0:	"ID_SDA"        	input
	line   1:	"ID_SCL"        	input
	line   2:	"GPIO2"         	input
20:	line  18:	"GPIO18"        	input
25:	line  23:	"GPIO23"        	input
gpiochip0 18	"GPIO18"        	input
gpiochip0 18	"GPIO18"        	input
"23"=inactive
0 0
"GPIO23"=inactive
gpioget: cannot find line '23'
23=inactive
$ gpioget -c gpiochip9 1; echo $?; gpioget -c gpiochip10 1; gpioget -c gpiochip0 40; gpioget -c gpiochip0 77; gpioget; gpioset; gpioset -c gpiochip0 18; gpioset -c gpiochip0 18=2; gpioget -b up GPIO23; gpioset -t 5x GPIO18=1; gpiomon -e up GPIO23; echo $?
gpioget: cannot find GPIO chip character device 'gpiochip9'
1
gpioget: (gpiochip10 belongs to the board itself: the lab has the chip with the lines of the header, gpiochip0)
gpioget: (line 40 belongs to the board itself: the lab has the lines of the header, 0 to 27)
gpioget: offset 77 is out of range on chip 'gpiochip0'
gpioget: at least one GPIO line must be specified
gpioset: at least one GPIO line value must be specified
gpioset: invalid line value: '18'
gpioset: invalid line value: '2'
gpioget: invalid bias: up
gpioset: invalid period: 5x
gpiomon: invalid edges: up
1
$ gpioset -c gpiochip0 -t 0 18=1; pinctrl lev 18; gpioset -c gpiochip0 18=1 & sleep 0.3; pinctrl lev 18; gpioinfo | grep GPIO18; gpioget -c gpiochip0 18; gpioset GPIO18=0; gpiomon GPIO18; echo $?; kill %1; wait 2> /dev/null; gpioinfo | grep GPIO18; gpioget -c gpiochip0 18
1
[1] ~
1
	line  18:	"GPIO18"        	output consumer="gpioset"
gpioget: unable to request lines: Device or resource busy
gpioset: unable to request lines on chip '/dev/gpiochip0': Device or resource busy
gpiomon: unable to request lines on chip /dev/gpiochip0: Device or resource busy
1
	line  18:	"GPIO18"        	output
"18"=inactive
$ python3 -c $'import RPi.GPIO as GPIO\nGPIO.setmode(GPIO.BCM)\nGPIO.setup(18, GPIO.OUT)\nGPIO.output(18, 1)\nprint(GPIO.input(18), GPIO.gpio_function(18) == GPIO.OUT, GPIO.gpio_function(2) == GPIO.I2C)\nGPIO.setup(23, GPIO.IN, pull_up_down=GPIO.PUD_UP)\nprint(GPIO.input(23), GPIO.gpio_function(23) == GPIO.IN)\nGPIO.cleanup()'; pinctrl get 18
1 True True
1 True
18: ip    pn | lo // GPIO18 = input
$ python3 -c $'from gpiozero import LED, Button\nled = LED(18)\nled.on()\nprint(led.value, led.pin, Button(23).is_pressed)'; python3 -c $'from gpiozero import LED\nLED(18)\nLED(18)' 2>&1 | tail -1; python3 -c $'import RPi.GPIO as GPIO\nGPIO.setup(18, GPIO.OUT)' 2>&1 | tail -1
1 GPIO18 False
GPIOPinInUse: pin GPIO18 is already in use by the LED
RuntimeError: Please set pin numbering mode using GPIO.setmode(GPIO.BOARD) or GPIO.setmode(GPIO.BCM)
$ python3 blink.py > blink.log &
%w 1.3
[1] ~
$ cat blink.log | head -3; pinctrl get 18 | cut -c1-9; gpioinfo | grep 'GPIO18\|GPIO23'; gpioset -c gpiochip0 -t 0 18=1; echo $?; gpioget -c gpiochip0 23; pinctrl lev 23
on
off
on
18: op dh
	line  18:	"GPIO18"        	output consumer="lg"
	line  23:	"GPIO23"        	input bias=pull-up edges=both consumer="lg"
gpioset: unable to request lines on chip '/dev/gpiochip0': Device or resource busy
1
gpioget: unable to request lines: Device or resource busy
1
$ python3 -c $'from gpiozero import LED\nLED(18).on()' 2>&1 | tail -1; python3 -c $'import RPi.GPIO as GPIO\nGPIO.setmode(GPIO.BCM)\nGPIO.setup(18, GPIO.OUT)' 2>&1 | tail -1; kill %1; wait 2> /dev/null; gpioinfo | grep GPIO18; pinctrl get 18 | cut -c1-6; python3 -c $'from gpiozero import LED\nLED(18).on()'; echo $?; pinctrl get 18
lgpio.error: 'GPIO busy'
lgpio.error: 'GPIO busy'
	line  18:	"GPIO18"        	output
18: op
0
18: ip    pn | lo // GPIO18 = input
$ ls /sys/class/gpio 2>&1 | head -3; ls /dev/gpiochip*; ls -l /dev/gpiomem | cut -c1-10; groups | tr ' ' '\n' | grep gpio; cat /sys/class/thermal/thermal_zone0/temp | cut -c1-2; vcgencmd measure_temp | cut -c1-7; vcgencmd get_throttled
ls: cannot access '/sys/class/gpio': No such file or directory
/dev/gpiochip0
crw-rw----
gpio
48
temp=48
throttled=0x0
$ gpiomon -c gpiochip0 -n 1 23 & sleep 0.2; jobs; gpioinfo | grep GPIO23; kill %1; wait 2> /dev/null; raspi-gpio set 18 op; raspi-gpio get 18 | tail -1
[1] ~
[1]+  Running                 gpiomon -c gpiochip0 -n 1 23 &
	line  23:	"GPIO23"        	input edges=both consumer="gpiomon"
raspi-gpio is deprecated - use `pinctrl` instead.
raspi-gpio is deprecated - use `pinctrl` instead.
18: op dl pd | lo // GPIO18 = output
$ gpiomon -c gpiochip0 -n 2 18 > mon.log & sleep 0.2; pinctrl set 18 op dh; sleep 0.1; pinctrl set 18 dl; wait; cut -f 2- mon.log; gpiomon -n 1 -e falling GPIO18 > mon.log & sleep 0.2; pinctrl set 18 op dh; sleep 0.1; pinctrl set 18 dl; wait; cut -f 2- mon.log
[1] ~
[1]+  Done                    gpiomon -c gpiochip0 -n 2 18 > mon.log
rising	gpiochip0 18 "GPIO18"
falling	gpiochip0 18 "GPIO18"
[1] ~
[1]+  Done                    gpiomon -n 1 -e falling GPIO18 > mon.log
falling	"GPIO18"
$ pinctrl set 18 op dl; pinctrl poll 18 > poll.log & sleep 0.2; pinctrl set 18 dh; sleep 0.1; kill %1; wait 2> /dev/null; sed 's/^+[0-9]*us/+us/' poll.log
[1] ~
18: lo // GPIO18
+us
18: hi // GPIO18
)_";

const char* const kSessionI2c = R"_($ i2cdetect -y 1; i2cdetect -l; i2cdetect -y 0 2>&1 | head -2; i2cdetect 2>&1 | head -2; i2cdetect -y 1 0x60 0x6f
     0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f
00:                         -- -- -- -- -- -- -- -- 
10: -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- 
20: -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- 
30: -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- 
40: 40 -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- 
50: -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- 
60: -- -- -- -- -- -- -- -- 68 -- -- -- -- -- -- -- 
70: -- -- -- -- -- -- -- --                         
i2c-1	i2c       	bcm2835 (i2c@7e804000)          	I2C adapter
Error: Could not open file `/dev/i2c-0' or `/dev/i2c/0': No such file or directory
Error: No i2c-bus specified!
Usage: i2cdetect [-y] [-a] [-q|-r] I2CBUS [FIRST LAST]
     0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f
00:                                                 
10:                                                 
20:                                                 
30:                                                 
40:                                                 
50:                                                 
60: -- -- -- -- -- -- -- -- 68 -- -- -- -- -- -- -- 
70:                                                 
$ i2cget -y 1 0x68 0x75; i2cget -y 1 0x68 0x6b; i2cset -y 1 0x68 0x6b 0; i2cget -y 1 0x68 0x6b; i2cget -y 1 0x68 0x3b w; i2cget -y 1 0x50 0; echo $?; i2cget -y 1 0x99 0; i2cget -y 1 0x68 0x75 b; i2cget -y 1 0x68
0x68
0x40
0x00
0xa510
Error: Read failed
2
Error: Chip address out of range (0x08-0x77)!
0x68
0x00
$ i2cdump -y 1 0x68 | head -4; i2cdump -y -r 0x70-0x75 1 0x68; i2cdump -y 1 0x40 | sed -n 1,3p
No size specified (using byte-data access)
     0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f    0123456789abcdef
00: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00    ................
10: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00    ................
20: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00    ................
No size specified (using byte-data access)
     0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f    0123456789abcdef
70: 00 00 00 00 00 68                                  .....h          
No size specified (using byte-data access)
     0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f    0123456789abcdef
00: 11 04 e2 e4 e8 e0 00 00 00 10 00 00 00 10 00 00    ??????...?...?..
10: 00 10 00 00 00 10 00 00 00 10 00 00 00 10 00 00    .?...?...?...?..
$ i2cset -y 1 0x40 0x00 0x10; i2cget -y 1 0x40 0x00; i2cset -y -r 1 0x40 0xfe 0x79; i2cset -y 1 0x40 0x00 0x20; i2cset -y 1 0x40 0x06 0 0 0x33 0x01 i; i2cget -y 1 0x40 0x08 w; i2cget -y 1 0x40 0xfe
0x10
Value 0x79 written, readback matched
0x0133
0x79
$ python3 -c $'from smbus2 import SMBus\nb = SMBus(1)\nprint(hex(b.read_byte_data(0x68, 0x75)))\nb.close()'; python3 -c $'import smbus\nb = smbus.SMBus(1)\nprint(b.read_byte_data(0x68, 0x75))'; python3 -c $'from smbus2 import SMBus\nSMBus(3)' 2>&1 | tail -1; python3 -c $'from smbus2 import SMBus\nSMBus(1).read_byte_data(0x50, 0)' 2>&1 | tail -1
0x68
104
FileNotFoundError: [Errno 2] No such file or directory: '/dev/i2c-3'
OSError: [Errno 121] Remote I/O error
$ raspi-config nonint get_i2c; ls -l /dev/i2c-1 | cut -c1-10; groups | tr ' ' '\n' | grep i2c; lsmod | grep i2c; grep -c i2c /boot/firmware/config.txt; pinctrl get 2,3
0
crw-rw----
i2c
i2c_bcm2835            16384  0
i2c_dev                16384  0
1
 2: a0    pu | hi // GPIO2 = SDA1
 3: a0    pu | hi // GPIO3 = SCL1
$ python3 level.py > level.log &
%w 2
[1] ~
$ head -3 level.log; i2cdetect -y 1 | sed -n 5,8p; i2cget -y 1 0x68 0x75; pinctrl get 2,3; kill %1; wait 2> /dev/null; pinctrl get 2,3
roll   2~   pitch  -1~
roll   2~   pitch  -1~
roll   2~   pitch  -1~
30: -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- 
40: 40 -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- 
50: -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- 
60: -- -- -- -- -- -- -- -- 68 -- -- -- -- -- -- -- 
0x68
 2: a0    pu | hi // GPIO2 = SDA1
 3: a0    pu | hi // GPIO3 = SCL1
 2: a0    pu | hi // GPIO2 = SDA1
 3: a0    pu | hi // GPIO3 = SCL1
$ printf 'from smbus2 import SMBus\nb = SMBus(1)\nn = 0\nwhile True:\n    b.read_i2c_block_data(0x68, 0x3b, 6)\n    n += 1\n    if n %% 100 == 0:\n        print(n, flush=True)\n' > busy.py; python3 busy.py > busy.log &
%w 0.5
[1] ~
$ python3 -c $'from smbus2 import SMBus\nb = SMBus(1)\nbad = 0\nfor k in range(100):\n    try:\n        if b.read_byte_data(0x68, 0x75) != 0x68: bad += 1\n    except OSError as e:\n        bad += 1\nprint("wrong answers:", bad)'; i2cget -y 1 0x68 0x75; i2cdetect -y 1 | sed -n 8p; jobs
wrong answers: 0
0x68
60: -- -- -- -- -- -- -- -- 68 -- -- -- -- -- -- -- 
[1]+  Running                 python3 busy.py > busy.log &
$ kill -STOP %1; sleep 0.2; a=$(wc -l < busy.log); pinctrl get 2,3; i2cget -y 1 0x68 0x75; sleep 0.3; echo $(($(wc -l < busy.log) - a)) more lines while it is stopped; kill -CONT %1; sleep 0.5; echo $(($(wc -l < busy.log) > a)); kill %1; wait 2> /dev/null; pinctrl get 2,3; i2cget -y 1 0x68 0x75

[1]+  Stopped                 python3 busy.py > busy.log
 2: a0    pu | hi // GPIO2 = SDA1
 3: a0    pu | hi // GPIO3 = SCL1
0x68
0 more lines while it is stopped
1
 2: a0    pu | hi // GPIO2 = SDA1
 3: a0    pu | hi // GPIO3 = SCL1
0x68
$ printf 'import threading, time\nfrom smbus2 import SMBus\nb = SMBus(1)\ndef work():\n    while True:\n        b.read_i2c_block_data(0x68, 0x3b, 6)\nthreading.Thread(target=work, daemon=True).start()\ntime.sleep(0.3)\nprint("the main thread ends")\n' > thread.py; python3 thread.py; pinctrl get 2,3; i2cget -y 1 0x68 0x75
the main thread ends
 2: a0    pu | hi // GPIO2 = SDA1
 3: a0    pu | hi // GPIO3 = SCL1
0x68
$ printf 'import subprocess\nfrom smbus2 import SMBus\nb = SMBus(1)\ntry:\n    while True:\n        b.read_i2c_block_data(0x68, 0x3b, 6)\nexcept KeyboardInterrupt:\n    print(subprocess.run(["pinctrl", "get", "2,3"], capture_output=True, text=True).stdout, end="")\n    print(hex(b.read_byte_data(0x68, 0x75)))\n' > caught.py; python3 caught.py
%w 0.7
%c
^C 2: a0    pu | hi // GPIO2 = SDA1
 3: a0    pu | hi // GPIO3 = SCL1
0x68
$ i2cget 1 0x68 0x75
%< y
WARNING! This program can confuse your I2C bus, cause data loss and worse!
I will read from device file /dev/i2c-1, chip address 0x68, data address
0x75, using read byte data.
Continue? [Y/n] y
0x68
$ i2cset 1 0x68 0x6b 0
%< n
WARNING! This program can confuse your I2C bus, cause data loss and worse!
I will write to device file /dev/i2c-1, chip address 0x68, data address
0x6b, data 0x00, mode byte.
Continue? [Y/n] n
Aborting on user request.
)_";

struct TerminalSession {
    const char* key;
    const char* title;
    Is          board;    // of a computer that is alone on its sheet
    const char* ready;    // or the ready circuit of this name ("": none), whose own program lies there as the file of the name `as`
    const char* as;
    const char* program;  // what the computer starts by itself ("": nothing, it waits at the prompt)
    std::vector<std::pair<const char*, const char*>> files;  // what else lies in its folder
    const char* transcript;
};
const TerminalSession kTerminalSessions[] = {
    {"words", "At the shell's prompt: words, quotes, variables, sums, patterns", Is::Pi4, "", "", "", {}, kSessionWords},
    {"flow", "At the shell's prompt: conditions, loops, functions, pipes", Is::Pi4, "", "", "", {}, kSessionFlow},
    {"redir", "At the shell's prompt: streams by their numbers, scripts and their mistakes", Is::Pi4, "", "", "", {}, kSessionRedir},
    {"words2", "At the shell's prompt: arrays, declare, shopt, umask, pushd, mapfile, and what bash knows of itself", Is::Pi4, "", "", "", {}, kSessionWords2},
    {"syntax", "At the shell's prompt: lines that cannot be read, and aliases", Is::Pi4, "", "", "", {}, kSessionSyntax},
    {"jobs", "At the shell's prompt: jobs, Ctrl+C, Ctrl+Z, signals and traps", Is::Pi4, "", "", "", {}, kSessionJobs},
    {"files", "Linux's commands for files and folders", Is::Pi4, "", "", "", {}, kSessionFiles},
    {"text", "Linux's commands for text: awk, sed, sort, grep", Is::Pi4, "", "", "", {}, kSessionText},
    {"system", "Linux's commands about the system itself", Is::Pi4, "", "", "", {}, kSessionSystem},
    {"work", "What the processor has done: ps, top, time and the load count what programs compute, not what they sleep or wait for", Is::Pi4, "", "", "", {}, kSessionWork},
    {"id4", "A Raspberry Pi 4 says what it is", Is::Pi4, "", "", "", {}, kSessionId4},
    {"id5", "A Raspberry Pi 5 says what it is", Is::Pi5, "", "", "", {}, kSessionId5},
    {"id0", "A Raspberry Pi Zero 2 W says what it is", Is::PiZero, "", "", "", {}, kSessionId0},
    {"size", "The terminal has a size: ls, ps, top and watch lay out what they say for it", Is::Pi4, "", "", "", {}, kSessionSize},
    {"python", "python3 at the shell's prompt", Is::Pi4, "", "", "", {}, kSessionPython},
    {"sealed", "A user's own re.py and json.py are theirs alone: Linux's commands do not take them", Is::Pi4, "", "", "", {{"re.py", kFileSealedRe}, {"json.py", kFileSealedJson}, {"_bashx.py", kFileSealedBashx}}, kSessionSealed},
    {"own", "A Raspberry Pi starts its program, and has its shell afterwards", Is::Pi4, "", "", kFileOwnMain, {}, kSessionOwn},
    {"own2", "A Raspberry Pi's own program is ended with Ctrl+C", Is::Pi4, "", "", kFileOwn2Main, {}, kSessionOwn2},
    {"own3", "A Raspberry Pi's own program catches Ctrl+C in its sleep", Is::Pi4, "", "", kFileOwn3Main, {}, kSessionOwn3},
    {"own4", "A Raspberry Pi's own program is interrupted while it talks to a chip: the conversation is seen through", Is::Pi4, "level", "level.py", kFileOwn4Main, {}, kSessionOwn4},
    {"boot", "Services, cron, rc.local, shutdown and reboot", Is::Pi4, "", "", "", {}, kSessionBoot},
    {"units", "Services as systemd keeps them: a program that fails, the limit of starts, one that is not there, and how grave a line is", Is::Pi4, "", "", "", {}, kSessionUnits},
    {"again", "A reboot after a job has ended and with a line for cron: the system comes up, and counts its time from there", Is::Pi4, "", "", "", {}, kSessionAgain},
    {"linux", "The ready circuit with Linux at its prompt: its service, its line for cron and its script", Is::Pi4, "linux", "main.py", "", {}, kSessionLinux},
    {"net", "The network at the shell's prompt: ip, ping, nmcli, ss, nc and a server", Is::Pi4, "panel", "server.py", "", {}, kSessionNet},
    {"web", "curl and wget with a server on the same board", Is::Pi4, "", "", "", {{"web_app.py", kFileWebApp}}, kSessionWeb},
    {"pins", "The pins at the shell's prompt: pinctrl, gpioget, gpioset, gpiomon", Is::Pi4, "pi", "blink.py", "", {}, kSessionPins},
    {"i2c", "The I2C tools with two real chips", Is::Pi4, "level", "level.py", "", {}, kSessionI2c},
};

void testSession(const char* key) {
    for (const TerminalSession& t : kTerminalSessions) {
        if (std::strcmp(t.key, key) != 0) continue;
        std::optional<Desk> d;
        if (*t.ready) d.emplace(t.ready, t.as, t.program);
        else d.emplace(t.board, *t.program ? t.program : "pass\n", !*t.program);
        for (const auto& f : t.files) d->file(f.first, f.second);
        const std::string bad = d->play(t.transcript);
        int               commands = 0, answers = 0;
        for (const std::string& line : Desk::lines(t.transcript)) {
            if (line.compare(0, 2, "$ ") == 0) ++commands;
            else if (line[0] != '%') ++answers;
        }
        result(bad.empty(), t.title, bad.empty() ? say("%d commands and the %d lines that answer them", commands, answers) : "otherwise than on a Raspberry Pi:" + bad);
        return;
    }
    result(false, key, "there is no such session");
}

// What a terminal shows of all that was printed: the text may clear it, put its cursor anywhere and erase, as top and watch do.
// (The app's console draws this.)
void testScreen() {
    Desk              d;
    const std::string bad = d.play("$ clear; printf 'one\\ntwo\\nthree\\n'; tput cup 0 4; printf X; tput cup 2 0; echo Y; printf 'a\\tb\\rc\\n'; printf 'gone\\033[2Kkept\\n12345\\033[3D\\033[K\\n'\n~~\n");
    std::string       shown;
    for (const char32_t c : d.pc()->program().screen()) shown += c < 128 ? static_cast<char>(c) : '?';
    const std::string want = "one X\ntwo\nYhree\nc       b\n    kept\n12\npi@raspberrypi:~ $ ";
    const bool        fine = bad.empty() && shown == want;
    result(fine, "What the terminal shows of what was printed",
           fine ? "cleared, the cursor put elsewhere, a tab, a return and erased ends of lines: 7 lines, each as a terminal has it" : bad + " '" + shown.substr(0, 300) + "'");
}

}  // namespace
