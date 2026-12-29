// Templates, unions, structs that are packed or stand in a function: what a real compiler makes of them.
#include <Arduino.h>

// ---- Functions
template <typename T> T biggest(T a, T b) { return a > b ? a : b; }
template <class T, size_t N> size_t lengthOf(const T (&all)[N]) { return N; }
template <typename T> T sumOf(const T* all, int n) {
  T s = 0;
  for (int i = 0; i < n; i++) s += all[i];
  return s;
}
template <typename T> void swapped(T& a, T& b) {
  T was = a;
  a = b;
  b = was;
}
template <typename To, typename From> To turned(From x) { return (To)x; }
template <typename T> const char* kindOf(T) { return "something else"; }
const char* kindOf(int) { return "an int"; }
const char* kindOf(float) { return "a float"; }
template <typename T> int counted(T) {
  static int calls = 0;
  return ++calls;
}
template <typename T, int Times = 3> T repeated(T x) { return x * Times; }
template <class T> inline Print& operator<<(Print& out, T what) {
  out.print(what);
  return out;
}
template <typename F> void each(int n, F what) {
  for (int i = 0; i < n; i++) what(i);
}
template <typename T> int bytesOf(const T& value, byte* to) {
  const byte* p = (const byte*)(const void*)&value;
  for (size_t i = 0; i < sizeof(value); i++) to[i] = p[i];
  return sizeof(value);
}

// ---- Classes
struct Reading {
  uint32_t at;
  float value;
};
template <typename T, int N = 4> class Ring {
public:
  static const int kRoom = N;
  Ring() : at_(0), n_(0) {}
  void push(const T& x);
  T& operator[](int i) { return all_[(at_ + N - n_ + i) % N]; }
  int size() const { return n_; }
  bool full() const { return n_ == N; }
  T last() const { return all_[(at_ + N - 1) % N]; }
private:
  T all_[N];
  int at_, n_;
};
template <typename T, int N> void Ring<T, N>::push(const T& x) {
  all_[at_] = x;
  at_ = (at_ + 1) % N;
  if (n_ < N) n_++;
}
template <typename A, typename B> struct Pair {
  A first;
  B second;
  Pair(A a, B b) : first(a), second(b) {}
  Pair<B, A> turned() const { return Pair<B, A>(second, first); }
};
template <typename T> struct Smooth {
  Ring<T, 3> last;
  T operator()(T x) {
    last.push(x);
    T s = 0;
    for (int i = 0; i < last.size(); i++) s += last[i];
    return s / last.size();
  }
};
template <typename T, int N> T sumOf(Ring<T, N>& r) {
  T s = 0;
  for (int i = 0; i < r.size(); i++) s += r[i];
  return s;
}
class Log {
public:
  template <typename T> Log& add(const char* name, T value) {
    Serial.print(name);
    Serial.print('=');
    Serial.print(value);
    Serial.print(' ');
    n_++;
    return *this;
  }
  int n() const { return n_; }
private:
  int n_ = 0;
};
typedef Ring<float> Floats;
using Names = Ring<const char*, 2>;
Ring<int, 3> ints;
Floats floats;
Ring<Reading, 2> readings;
Smooth<float> smooth;

// ---- Unions
union Number {
  float f;
  uint32_t u;
  uint8_t b[4];
};
typedef union {
  struct {
    uint8_t low, high;
  };
  uint16_t word_;
} Word;
struct Message {
  uint8_t kind;
  union {
    float celsius;
    int32_t steps;
    char name[8];
  };
  uint8_t last;
};
union Colour {
  uint32_t all;
  struct {
    uint8_t blue, green, red, white;
  } part;
};

// ---- Closer together
struct __attribute__((packed)) Tight {
  uint8_t kind;
  uint32_t at;
  double value;
};
typedef struct {
  uint8_t a;
  uint16_t b;
  uint8_t c;
} __attribute__((packed)) Three;
#pragma pack(push, 1)
struct Frame {
  uint8_t start;
  uint16_t length;
  Three three;
  float x[2];
};
#pragma pack(pop)
#pragma pack(2)
struct Even {
  uint8_t a;
  uint32_t b;
};
#pragma pack()
struct Inner {
  uint32_t a, b, c;
  uint8_t d;
};
struct Outer {
  uint8_t a;
  Inner inner;
  uint8_t b;
  Three three;
  uint16_t c;
};

void hexed(const uint8_t* b, int n) {
  for (int i = 0; i < n; i++) {
    if (b[i] < 16) Serial.print('0');
    Serial.print(b[i], HEX);
  }
  Serial.println();
}
void half(Number& x) { x.f /= 2; }

void setup() {
  Serial.begin(9600);
  Serial.println(biggest(3, 8));
  Serial.println(biggest(2.5f, 1.5f));
  Serial.println(biggest<long>(3, 80000L));
  Serial.println(biggest('a', 'q'));
  const int table[] = {4, 5, 6, 7, 8};
  const char* const names[] = {"one", "two"};
  Serial.println(lengthOf(table) + 10 * lengthOf(names));
  Serial.println(sumOf(table, 5));
  float some[] = {0.5f, 0.25f, 1.0f};
  Serial.println(sumOf(some, 3), 3);
  int a = 1, b = 2;
  swapped(a, b);
  Serial.println(a * 10 + b);
  Reading r1 = {1, 1.5f}, r2 = {2, 2.5f};
  swapped(r1, r2);
  Serial.println(r1.value + 10 * r2.at);
  Serial.println(turned<int>(3.9));
  Serial.println(turned<float>(7) / 2);
  Serial.println(kindOf(1));
  Serial.println(kindOf(1.5f));
  Serial.println(kindOf("text"));
  Serial.println(kindOf(2UL));
  int all = counted(1);
  all = all * 10 + counted(2);
  all = all * 10 + counted(1.5f);
  all = all * 10 + counted(3);
  Serial.println(all);
  Serial.println(repeated(7) + repeated<int, 5>(2));
  Serial << "x = " << 5 << ", y = " << 2.5 << '\n';
  int squares = 0;
  each(4, [&](int i) { squares += i * i; });
  Serial.println(squares);
  byte bytes[8];
  const int n = bytesOf(r1, bytes);
  hexed(bytes, n);
  Serial.println(bytesOf((int16_t)-2, bytes));
  hexed(bytes, 2);

  for (int i = 1; i <= 6; i++) {
    ints.push(i);
    floats.push(i * 0.5f);
    readings.push({(uint32_t)i, i / 4.0f});
  }
  Serial.print(ints.size()), Serial.print(' '), Serial.print(sumOf(ints)), Serial.print(' '), Serial.println(ints[0]);
  Serial.print(floats.size()), Serial.print(' '), Serial.print(sumOf(floats)), Serial.print(' '), Serial.println(floats.full() ? "full" : "not full");
  Serial.println(readings[0].value + readings.last().at);
  Serial.println(Ring<int, 3>::kRoom + Floats::kRoom);
  Names two;
  two.push("first"), two.push("second"), two.push("third");
  Serial.println(two[0]);
  Pair<int, float> p(3, 0.5f);
  Pair<float, int> q = p.turned();
  Serial.println(q.first * q.second);
  Serial.print(smooth(3)), Serial.print(' '), Serial.print(smooth(6)), Serial.print(' '), Serial.print(smooth(9)), Serial.print(' '), Serial.println(smooth(12));
  Log log;
  log.add("i", 5).add("f", 1.25).add("s", "text").add("c", 'c');
  Serial.println(log.n());

  Number x;
  x.f = 3.14f;
  hexed(x.b, 4);
  Serial.println(x.u, HEX);
  x.b[3] = 0x41;
  Serial.println(x.f, 4);
  x.u += 0x00800000;
  Serial.println(x.f, 4);
  half(x);
  Serial.println(x.b[2], HEX);
  uint8_t come[] = {0, 0, 0x20, 0xC1};
  memcpy(x.b, come, 4);
  Serial.println(x.f);
  come[3] = 0x42;
  memcpy(&x, come, sizeof(x));
  Serial.println(x.f);
  Number y = x, many[2];
  y.f = 1;
  many[1] = y;
  many[1].b[0] = 1;
  Serial.print(x.f), Serial.print(' '), Serial.print(y.u, HEX), Serial.print(' '), Serial.println(many[1].u, HEX);
  Word w;
  w.word_ = 0x1234;
  Serial.println(w.low, HEX);
  w.high++;
  Serial.println(w.word_, HEX);
  Message m;
  m.kind = 1, m.last = 9;
  m.steps = -5;
  Serial.print(sizeof(m)), Serial.print(' '), Serial.println((uint8_t)m.name[0], HEX);
  strcpy(m.name, "lamp");
  Serial.print(m.steps, HEX), Serial.print(' '), Serial.println(m.last);
  Colour c = {0x00FF8000};
  c.part.blue = 0x11;
  c.part.green >>= 1;
  Serial.println(c.all, HEX);

  Serial.print(sizeof(Tight)), Serial.print(' '), Serial.print(sizeof(Three)), Serial.print(' '), Serial.print(sizeof(Frame)), Serial.print(' ');
  Serial.print(sizeof(Even)), Serial.print(' '), Serial.print(sizeof(Inner)), Serial.print(' '), Serial.println(sizeof(Outer));
  Frame f = {0xAA, 0x0102, {1, 0x0203, 4}, {1.0f, -2.0f}};
  hexed((const uint8_t*)&f, sizeof(f));
  Frame g;
  memcpy(&g, &f, sizeof(g));
  Serial.println(g.x[1] * g.three.b);

  struct Point {
    int x, y;
    int far_() const { return x * x + y * y; }
  };
  Point points[] = {{3, 4}, {6, 8}};
  Serial.println(points[1].far_());
  struct {
    int hits;
    float share;
  } state = {3, 0.75f};
  state.hits++;
  Serial.println(state.hits * state.share);
  typedef struct {
    char letter;
    int times;
  } Letter;
  Letter letters[2] = {{'a', 2}, {'b', 3}};
  for (const Letter& l : letters)
    for (int i = 0; i < l.times; i++) Serial.print(l.letter);
  Serial.println();
}
void loop() {}
