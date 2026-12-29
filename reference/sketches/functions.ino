// Functions as values: pointers to them, lambdas and what these capture, std::function.
#include <functional>

typedef std::function<int(int, int)> Two;
typedef struct {
  const char* uri;
  int method;
  int (*handler)(int);
  void* context;
} route_t;

int total = 0;
String all = "";

void each(int n, void (*f)(int)) {
  for (int i = 0; i < n; i++) f(i);
}
void run(std::function<void(String)> f) { f("text"); }
void twice(const std::function<void(const String&)>& f) {
  f("a");
  f("b");
}
int apply(int (*f)(int), int x) { return f(x); }
int triple(int x) { return 3 * x; }
std::function<int(int)> maker(int k) {
  return [k](int x) mutable { k++; return x * k; };
}
void enter(route_t* r) {
  Serial.println(r->uri);
  Serial.println(r->handler(4));
  if (r->context == NULL) Serial.println("no context");
}

class Button {
public:
  std::function<void(int)> onPress;
  int pin, n = 0;
  Button(int p) : pin(p) {
    onPress = [this](int x) { n += x; Serial.printf("own %d %d\n", pin, n); };
  }
  void press(int x) { if (onPress) onPress(x); }
  void later() {
    auto f = [=]() { n = n + 100; return n; };
    Serial.println(f());
  }
};
Button button(4);
std::function<void()> global = []() { Serial.println("global"); };

void setup() {
  Serial.begin(115200);
  each(3, [](int i) { total += i; });
  Serial.println(total);
  int k = 10;
  auto add = [k](int a) { return a + k; };
  auto up = [&]() { k++; };
  up(), up();
  Serial.println(add(5) * 100 + k);
  run([](String s) { Serial.println("got " + s); });
  Two product = [](int a, int b) -> int { return a * b; };
  Serial.println(product(6, 7));
  std::function<void()> none;
  if (!none) Serial.println("empty");
  none = [=]() { Serial.println(k); };
  none();
  route_t route = { .uri = "/", .method = 1, .handler = triple, .context = NULL };
  enter(&route);

  global();
  button.press(3), button.press(4), button.later();
  button.onPress = [](int x) { Serial.println(x); };
  button.press(8);
  button.onPress = nullptr;
  button.press(9);
  auto grows = maker(2);
  Serial.println(grows(10));
  Serial.println(grows(10));
  String s = "x";
  int count = 0;
  twice([&](const String& t) { s += t; count++; all += t; });
  Serial.println(s + count + all);
  int three[3] = {1, 2, 3};
  auto change = [&three]() { three[1] = 50; };
  change();
  auto copy = [three]() mutable { three[0] = 9; return three[0]; };
  Serial.println(copy() * 100 + three[0] + three[1]);
  Serial.println(apply(triple, 5) + apply([](int x) { return x - 1; }, 5));
  auto outer = [&count](int x) {
    auto inner = [&count, x]() { count += x; };
    inner(), inner();
    return count;
  };
  Serial.println(outer(5));
  auto sign = [](float x) -> const char* { if (x < 0) return "neg"; return "pos"; };
  Serial.println(sign(-1));
  auto made = [v = count * 2] { return v; };
  Serial.println(made());
  static int calls = 0;
  auto called = [] { return ++calls; };
  called();
  Serial.println(called());
  Serial.println([] { return 4; }());
}
void loop() {}
