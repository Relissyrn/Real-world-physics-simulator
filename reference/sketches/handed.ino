// Pointers to pointers: what a function hands back, and rows of texts and numbers.
struct Lamp { int pin; bool on; const char* room; };
struct Window { size_t size, index, count; int sum; int* values; };
Lamp lamps[] = {{4, false, "hall"}, {5, true, "cellar"}, {6, false, "attic"}};
const char* const kDays[] = {"Monday", "Tuesday", "Wednesday"};
const char* fruits[4] = {"apple", "pear", "plum"};
int low[] = {1, 2, 3}, high[] = {40, 50};
Lamp* chosen = nullptr;
static Window window_;

// memory of its own, given to whoever asked
static int copied(const char* text, char** out) {
  char* buf = NULL;
  size_t n = strlen(text) + 1;
  if (n < 2) return -1;
  buf = (char*)malloc(n);
  if (!buf) return -2;
  strcpy(buf, text);
  buf[0] = toupper(buf[0]);
  *out = buf;
  return n - 1;
}
void numbers(uint8_t** out, size_t* n) {
  *n = 5;
  *out = (uint8_t*)malloc(*n);
  for (size_t i = 0; i < *n; i++) (*out)[i] = i * i;
}
bool words(char** out, int n) {
  *out = new char[n + 1];
  memset(*out, 'x', n);
  (*out)[n] = '\0';
  return true;
}
// a place in a text that moves on
void spaces(const char** p) { while (**p == ' ') (*p)++; }
long number(const char** p) {
  long v = 0;
  spaces(p);
  while (isdigit(**p)) v = 10 * v + (*(*p)++ - '0');
  return v;
}
char sign_(const char** p) {
  spaces(p);
  char c = **p;
  if (c) ++*p;
  return c;
}
long sum(const char* text) {
  const char* at = text;
  long v = number(&at);
  while (char c = sign_(&at)) v = c == '+' ? v + number(&at) : v - number(&at);
  return v;
}
// rows
void menu(const char** items, int n) {
  for (int i = 0; i < n; i++) Serial.printf("%d %s%c", i, items[i], i + 1 < n ? ',' : '\n');
}
void days(const char* const* items, int n) {
  while (n--) Serial.printf("%.3s ", *items), items[0];
  Serial.println();
}
int all(int** rows, const int* n, int k) {
  int s = 0;
  for (int i = 0; i < k; i++)
    for (int j = 0; j < n[i]; j++) s += rows[i][j];
  return s;
}
void longer(const char** a, const char** b) {
  if (strlen(*a) < strlen(*b)) {
    const char* t = *a;
    *a = *b;
    *b = t;
  }
}
// objects
bool find(int pin, Lamp** out) {
  for (Lamp& l : lamps)
    if (l.pin == pin) {
      if (out) *out = &l;
      return true;
    }
  return false;
}
int lit(Lamp** all, int n) {
  int k = 0;
  for (int i = 0; i < n; i++) k += all[i]->on;
  return k;
}
static Window* begun(Window* w, size_t n) {
  memset(w, 0, sizeof(Window));
  w->values = (int*)malloc(n * sizeof(int));
  if (!w->values) return NULL;
  memset(w->values, 0, n * sizeof(int));
  w->size = n;
  return w;
}
static int mean(Window* w, int v) {
  if (!w->values) return v;
  w->sum -= w->values[w->index];
  w->values[w->index] = v;
  w->sum += w->values[w->index];
  w->index++;
  w->index = w->index % w->size;
  if (w->count < w->size) w->count++;
  return w->sum / w->count;
}
static int field(char* p, const char* name, int v) { return sprintf(p, "\"%s\":%d,", name, v); }

void setup() {
  Serial.begin(115200);
  char* text = NULL;
  Serial.println(copied("lamp", &text));
  Serial.println(text);
  text[3] = 'b';
  Serial.println(text);
  free(text);
  text = NULL;
  Serial.println(copied("", &text));
  Serial.println(text ? "something" : "nothing");
  uint8_t* data = NULL;
  size_t n = 0;
  numbers(&data, &n);
  Serial.printf("%u %d %d\n", (unsigned)n, data[2], data[n - 1]);
  char* row = nullptr;
  if (words(&row, 6)) Serial.println(row);
  delete[] row;
  Serial.println(sum("12 + 30 - 2 +  5"));
  Serial.println(sum("7"));
  const char* p = "  42 left";
  Serial.println(number(&p));
  Serial.println(p);
  menu(fruits, 3);
  fruits[3] = kDays[1];
  menu(fruits + 1, 3);
  days(kDays, 2);
  int* rows[] = {low, high, low};
  int sizes[] = {3, 2, 1};
  Serial.println(all(rows, sizes, 3));
  const char *a = "to", *b = "three";
  longer(&a, &b);
  Serial.printf("%s %s\n", a, b);
  Serial.println(find(5, &chosen));
  Serial.println(chosen->room);
  chosen->on = false;
  Serial.println(lamps[1].on);
  Lamp* other = NULL;
  Serial.println(find(9, &other));
  Serial.println(other == NULL ? "none" : other->room);
  Serial.println(find(6, NULL));
  Lamp* some[] = {&lamps[0], &lamps[2], chosen};
  lamps[0].on = lamps[2].on = true;
  Serial.println(lit(some, 3));
  Window* w = begun(&window_, 3);
  for (int v : {3, 6, 9, 12}) Serial.printf("%d ", mean(w, v));
  Serial.println(window_.count);
  static char json[64];
  char* at = json;
  *at++ = '{';
  at += field(at, "a", 5);
  at += field(at, "bc", -17);
  at += sprintf(at, "\"d\":%u", 8u);
  *at++ = '}';
  *at++ = 0;
  Serial.println(json);
  Serial.println((int)strlen(json));
  char line[] = "one,two;three";
  char* rest = NULL;
  for (char* t = strtok_r(line, ",;", &rest); t; t = strtok_r(NULL, ",;", &rest)) Serial.printf("[%s]", t);
  Serial.println();
  char* end = NULL;
  long v = strtol("77 bottles", &end, 10);
  Serial.printf("%ld|%s\n", v, end);
}
void loop() {}
