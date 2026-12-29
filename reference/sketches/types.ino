// Enumerations, name spaces, classes that inherit, structures and their bytes, vectors.
#include <functional>
#include <vector>

enum class Mode : uint8_t { Off, On };
typedef enum { RED, GREEN, BLUE = 7 } colour_t;
static const int N = 3;
constexpr float K = 1.5f;
namespace cfg {
  const int port = 80;
  int twice(int x) { return 2 * x; }
}
using Number = int;
typedef struct struct_message { char a[32]; int b; float c; bool d; } struct_message;
struct Packed { char a[8]; int b; float c; uint8_t d; uint16_t e; };

struct Base {
  virtual int f() { return 1; }
  virtual ~Base() {}
  int g() { return f(); }
};
struct Derived : public Base {
  int f() override { return 2; }
};

Mode mode = Mode::On;
struct_message message;
Packed one, two;
uint8_t buffer[64];
std::vector<int> v;
struct Listed { std::vector<int> list; int n; };

void take(const uint8_t* mac, const uint8_t* data, int len) {
  memcpy(&two, data, sizeof(two));
  Serial.printf("%s %d %.2f %d %d, %d bytes from %02X\n", two.a, two.b, two.c, two.d, two.e, len, mac[1]);
}
void add(std::vector<int>& to, int x) { to.push_back(x); }

void setup() {
  Serial.begin(115200);
  switch (mode) {
    case Mode::Off: Serial.println("off"); break;
    case Mode::On: Serial.println("on"); break;
  }
  colour_t colour = GREEN;
  Serial.println(cfg::port + cfg::twice(4) + colour + BLUE + N);
  Number n = 5;
  Serial.println(static_cast<float>(n) / 2 * K);
  Derived d;
  Base* b = &d;
  Serial.println(b->g());
  b = new Base();
  Serial.println(b->f());
  delete b;

  strcpy(message.a, "THIS IS A CHAR");
  message.b = 5, message.c = 1.2, message.d = true;
  Serial.printf("%s %d %.1f %d of %d\n", message.a, message.b, message.c, message.d, (int)sizeof(message));
  strcpy(one.a, "abc");
  one.b = -5, one.c = 1.25, one.d = 200, one.e = 60000;
  uint8_t mac[] = {1, 0xAB};
  memcpy(buffer, &one, sizeof(one));
  take(mac, buffer, sizeof(one));
  one.b++;
  take(mac, (uint8_t*)&one, sizeof(one));
  Serial.println((int)sizeof(Packed));
  memset(&one, 0, sizeof(one));
  Serial.println(one.b);

  v.push_back(3), v.push_back(1);
  for (auto& x : v) x *= 2;
  Serial.println((int)v.size() * 100 + v[0] * 10 + v[1]);
  std::vector<String> names = {"b", "a"};
  names.push_back("c");
  names.insert(names.begin() + 1, "x");
  for (const String& s : names) Serial.print(s + ",");
  names.erase(names.begin());
  Serial.println((int)names.size());
  std::vector<int> w = v;
  w[0] = 77;
  auto sum = [&w]() { int s = 0; for (int x : w) s += x; return s; };
  Serial.println(sum() * 1000 + v[0]);
  w.clear();
  Serial.println(w.empty());
  w.resize(3, 4);
  Serial.println(sum());
  std::vector<std::function<void()>> all;
  for (int i = 0; i < 3; i++) all.push_back([i]() { Serial.println(i * 10); });
  for (auto& f : all) f();
  std::vector<std::vector<int>> grid(2, std::vector<int>(3, 1));
  grid[1][2] = 5;
  Serial.println(grid[0][2] + grid[1][2]);
  Listed s;
  s.list.push_back(4);
  Listed t = s;
  t.list.push_back(5);
  Serial.println((int)(s.list.size() * 10 + t.list.size()));
  add(v, 9);
  Serial.println(v.back());
}
void loop() {}
