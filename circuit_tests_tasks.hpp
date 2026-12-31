// =============================================================================
//  circuit_tests_tasks.hpp  -  checks of what an ESP32's own system gives a program:
//                              tasks on two cores, queues, interrupts, watchdogs,
//                              and sleep, with what then still flows and stays on
// =============================================================================
//  A part of circuit_tests.cpp, whose helpers it uses.
// =============================================================================
#pragma once

namespace {

// A board with a program in a circuit whose parts are joined by labels.
struct Wired {
    BusRig      r;
    Sheet       s;
    Live        l;
    std::string bad;
    Wired(Is is, const std::string& program) : r(is, program, program.find("void setup()") != std::string::npos) {}
    // It gets its current from a bench supply, through an ammeter.
    Wired& measured(double volts = 5.0) {
        partOf(r.d.sheet, "PC1").put("usb", 0.0);
        r.part(Is::Supply, "V1", {{"volts", volts}}).join("V1.-", "GND").join("V1.+", "IN").part(Is::Ammeter, "AM1").join("AM1.1", "IN").join("AM1.2", "V5");
        partOf(r.d.sheet, "AM1").trace = kTraceAmps;
        return *this;
    }
    Wired& button(const char* name, const char* net) {  // against ground
        r.part(Is::Button, name).join(std::string(name) + ".1", net).join(std::string(name) + ".2", "GND");
        return *this;
    }
    Wired& probe(const char* name, const std::string& pin) {
        Spot at;
        if (r.d.sheet.pinAt(pin, at)) r.d.probe(name, at.x, at.y);
        else r.d.trouble += " there is no pin " + pin;
        return *this;
    }
    void begin(double window = 0.05) { s = r.done(), l.window(window), l.update(s), l.window(window); }
    void go(double seconds) {
        l.run(seconds, kPatience);
        if (!l.error().empty()) bad += " " + l.error() + ";";
    }
    void press(const char* part, bool down) { partOf(s, part).pressed = down, l.update(s); }
    void put(const char* part, const char* key, double v) { partOf(s, part).put(key, v), l.update(s); }
    double volts(const char* probe) { return l.net(l.nets().pins[static_cast<size_t>(placeOf(s, probe))][0]); }
    double mean(const char* trace, double last) { return figuresOf(l, trace, last).mean; }
    std::string said() {
        std::string t = linesOf(printedBy(l));
        if (const ScriptError& e = l.computer(placeOf(s, "PC1"))->mistake(); !e.text.empty()) t += say("(mistake in line %d: ", e.line) + e.text + ")\n";
        return t;
    }
    void says(const char* what, const std::string& want) {
        if (const std::string d = differs(said(), want); !d.empty()) bad += std::string(" ") + what + d;
    }
    void is(const char* what, double got, double want, double within, const char* unit = "") {
        if (!(std::fabs(got - want) <= within)) bad += say(" %s: %.4g %s instead of %.4g;", what, got, unit, want);
    }
};

// ---- Tasks -------------------------------------------------------------------------------------------------------------------------------
void testCores() {
    Neighbours n(nullptr);
    n.add(Is::Esp32, "ESP1", R"cpp(volatile bool done1, done2;
void work(void* p) {
  volatile bool* flag = (volatile bool*)p;
  float x = 0;
  for (int i = 1; i < 20000; i++) x += 1.0f / i;
  *flag = true;
  vTaskDelete(NULL);
}
unsigned long measure(int coreA, int coreB) {
  done1 = done2 = false;
  unsigned long t = millis();
  xTaskCreatePinnedToCore(work, "a", 4000, (void*)&done1, 1, NULL, coreA);
  xTaskCreatePinnedToCore(work, "b", 4000, (void*)&done2, 1, NULL, coreB);
  while (!done1 || !done2) delay(1);
  return millis() - t;
}
void setup() {
  Serial.begin(115200);
  unsigned long two = measure(0, 1), one = measure(0, 0);
  Serial.printf("on one core it takes %.1f times as long\n", (float)one / two);
}
void loop() { delay(1000); }
)cpp");
    n.add(Is::Esp32, "ESP2", R"cpp(// Who is more urgent goes first, equals take turns, suspended ones stand still.
TaskHandle_t low, high;
volatile long lows = 0, highs = 0;
void busyLow(void*) { for (;;) lows++; }
void busyHigh(void*) { for (;;) if (++highs % 2000 == 0) vTaskDelay(5); }
void setup() {
  Serial.begin(115200);
  xTaskCreatePinnedToCore(busyLow, "low", 2048, NULL, 1, &low, 0);
  xTaskCreatePinnedToCore(busyHigh, "high", 2048, NULL, 3, &high, 0);
  delay(50);
  vTaskSuspend(high);
  long h = highs, l = lows;
  delay(20);
  Serial.printf("high stands still: %d, low goes on: %d\n", h == highs, lows > l);
  vTaskResume(high);
  vTaskSuspend(low);
  l = lows, h = highs;
  delay(20);
  Serial.printf("low stands still: %d, high goes on: %d\n", l == lows, highs > h);
  vTaskPrioritySet(low, 5);
  Serial.printf("priorities %u %u, states %d %d\n", (unsigned)uxTaskPriorityGet(low), (unsigned)uxTaskPriorityGet(high), (int)eTaskGetState(low), (int)eTaskGetState(high));
  vTaskDelete(low);
  vTaskDelete(high);
  delay(5);
  Serial.printf("states %d %d, I am %s on core %d\n", (int)eTaskGetState(low), (int)eTaskGetState(high), pcTaskGetName(NULL), xPortGetCoreID());
}
void loop() { delay(1000); }
)cpp");
    n.add(Is::Esp32, "ESP3", R"cpp(// Two cores add to one number: some of it is lost, unless only one may do it at a time.
volatile int shared = 0;
int how = 0;
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
SemaphoreHandle_t done, mutex;
void adds(void*) {
  for (int i = 0; i < 1000; i++) {
    if (how == 1) portENTER_CRITICAL(&mux);
    if (how == 2) xSemaphoreTake(mutex, portMAX_DELAY);
    int v = shared;
    v++;
    shared = v;
    if (how == 1) portEXIT_CRITICAL(&mux);
    if (how == 2) xSemaphoreGive(mutex);
  }
  xSemaphoreGive(done);
  vTaskDelete(NULL);
}
void setup() {
  Serial.begin(115200);
  done = xSemaphoreCreateCounting(2, 0), mutex = xSemaphoreCreateMutex();
  for (how = 0; how < 3; how++) {
    shared = 0;
    xTaskCreatePinnedToCore(adds, "a", 2048, NULL, 1, NULL, 0);
    xTaskCreatePinnedToCore(adds, "b", 2048, NULL, 1, NULL, 1);
    xSemaphoreTake(done, portMAX_DELAY), xSemaphoreTake(done, portMAX_DELAY);
    if (how == 0) Serial.println(shared < 2000 ? "some are lost" : "none is lost");
    else Serial.println(shared);
  }
}
void loop() { delay(1000); }
)cpp");
    n.go(3.0);
    n.says("ESP1", "on one core it takes 2.0 times as long\n");
    n.says("ESP2", "high stands still: 1, low goes on: 1\nlow stands still: 1, high goes on: 1\npriorities 5 3, states 3 1\nstates 4 4, I am loopTask on core 1\n");
    n.says("ESP3", "some are lost\n2000\n2000\n");
    n.tells("An ESP32's tasks on its two cores", "two sums on two cores take half the time, the more urgent goes first, and what two cores add to one number is right only with a lock");
}

void testQueues() {
    Neighbours n(nullptr);
    n.add(Is::Esp32, "ESP1", R"cpp(#include <Arduino.h>
struct Reading { int id; float value; char unit[8]; };
QueueHandle_t numbers, readings, words;
TaskHandle_t  maker = NULL;
void make(void* p) {
  int start = (int)p;
  for (int i = 0; i < 4; i++) {
    int v = start + i;
    xQueueSend(numbers, &v, portMAX_DELAY);
    Reading r = {i, 1.5f * i, "V"};
    if (i == 2) strcpy(r.unit, "mV");
    xQueueSend(readings, &r, portMAX_DELAY);
    r.id = 99;  // (the queue has a copy)
    char text[16];
    snprintf(text, sizeof(text), "word %d", i);
    xQueueSend(words, text, portMAX_DELAY);
    vTaskDelay(pdMS_TO_TICKS(20));
  }
  vTaskDelete(NULL);
}
void setup() {
  Serial.begin(115200);
  numbers = xQueueCreate(5, sizeof(int)), readings = xQueueCreate(5, sizeof(Reading)), words = xQueueCreate(5, sizeof(char[16]));
  xTaskCreatePinnedToCore(make, "maker", 4096, (void*)10, 2, &maker, 0);
}
void loop() {
  int     n;
  Reading r;
  char    w[16];
  if (xQueueReceive(numbers, &n, pdMS_TO_TICKS(100)) == pdPASS) {
    xQueueReceive(readings, &r, portMAX_DELAY), xQueueReceive(words, w, portMAX_DELAY);
    Serial.printf("%lu: %d, %d %.1f %s, %s\n", millis(), n, r.id, r.value, r.unit, w);
  } else {
    Serial.printf("%lu: nothing for 100 ms, state %d, %u waiting\n", millis(), (int)eTaskGetState(maker), (unsigned)uxQueueMessagesWaiting(numbers));
    vTaskDelete(NULL);
  }
}
)cpp");
    n.add(Is::Esp32, "ESP2", R"cpp(#include "freertos/event_groups.h"
#include "esp_timer.h"
#define WIFI_BIT BIT0
#define DATA_BIT BIT1
EventGroupHandle_t group;
TaskHandle_t       waiter, counter;
TimerHandle_t      once, again;
esp_timer_handle_t fine;
int ticks = 0, fineTicks = 0;
void waits(void*) {
  EventBits_t bits = xEventGroupWaitBits(group, WIFI_BIT | DATA_BIT, pdTRUE, pdTRUE, portMAX_DELAY);
  Serial.printf("%lu both bits: %u, now %u\n", millis(), (unsigned)bits, (unsigned)xEventGroupGetBits(group));
  bits = xEventGroupWaitBits(group, WIFI_BIT, pdTRUE, pdFALSE, pdMS_TO_TICKS(50));
  Serial.printf("%lu %s\n", millis(), bits & WIFI_BIT ? "bit" : "no bit in time");
  uint32_t value;
  if (xTaskNotifyWait(0, 0xffffffff, &value, portMAX_DELAY) == pdTRUE) Serial.printf("notified: 0x%x\n", (unsigned)value);
  vTaskDelete(NULL);
}
void counts(void*) {
  int all = 0;
  while (all < 2) all += ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  Serial.printf("%lu %d notifications\n", millis(), all);
  vTaskDelete(NULL);
}
void onTimer(TimerHandle_t t) {
  if (t == once) Serial.printf("%lu once: %s, id %d\n", millis(), pcTimerGetName(t), (int)pvTimerGetTimerID(t));
  else if (++ticks == 3) xTimerStop(t, 0), Serial.printf("%lu third time, stopped\n", millis());
}
void onFine(void* arg) { fineTicks++; }
void setup() {
  Serial.begin(115200);
  group = xEventGroupCreate();
  xTaskCreate(waits, "waits", 2048, NULL, 2, &waiter);
  xTaskCreate(counts, "counts", 2048, NULL, 2, &counter);
  once = xTimerCreate("one shot", pdMS_TO_TICKS(30), pdFALSE, (void*)7, onTimer);
  again = xTimerCreate("again", pdMS_TO_TICKS(25), pdTRUE, NULL, onTimer);
  xTimerStart(once, 0);
  xTimerStart(again, 0);
  esp_timer_create_args_t args = {.callback = &onFine, .arg = NULL, .name = "fine"};
  ESP_ERROR_CHECK(esp_timer_create(&args, &fine));
  ESP_ERROR_CHECK(esp_timer_start_periodic(fine, 500));
  delay(10);
  xEventGroupSetBits(group, WIFI_BIT);
  delay(10);
  xEventGroupSetBits(group, DATA_BIT);
  xTaskNotifyGive(counter);
  xTaskNotifyGive(counter);
  delay(100);
  xTaskNotify(waiter, 0x21, eSetValueWithOverwrite);
  esp_timer_stop(fine);
  delay(5);
  Serial.printf("every 500 us for 120 ms: %s, still at it: %d\n", abs(fineTicks - 240) < 3 ? "240 times" : "wrong", esp_timer_is_active(fine));
}
void loop() { vTaskDelay(1000); }
)cpp");
    n.add(Is::Esp32, "ESP3", R"cpp(#include <Ticker.h>
Ticker beats, once, both;
int    n = 0;
struct Lamp { int pin; bool on; } lamp = {5, false};
void beat() { n++; }
void flip(Lamp* l) { l->on = !l->on; }
void tell(const char* what) { Serial.printf("%lu %s\n", millis(), what); }
void whole(TimerHandle_t) { Serial.printf("%lu whole\n", millis()); }
void part() { Serial.printf("%lu part\n", millis()); }
void setup() {
  Serial.begin(115200);
  beats.attach_ms(10, beat);
  both.attach(0.05, flip, &lamp);
  once.once(0.12, tell, "the text it was given");
  TimerHandle_t a = xTimerCreate("a", pdMS_TO_TICKS(30), pdFALSE, NULL, whole);
  TimerHandle_t b = xTimerCreate("b", pdMS_TO_TICKS(40), pdFALSE, NULL, reinterpret_cast<TimerCallbackFunction_t>(part));  // it takes less than it is given
  xTimerStart(a, 0), xTimerStart(b, 0);
  delay(205);
  beats.detach();
  both.detach();
  delay(100);
  Serial.printf("%d beats, the lamp is %s\n", n, lamp.on ? "on" : "off");
}
void loop() { delay(1000); }
)cpp");
    n.go(2.0);
    n.says("ESP1", "0: 10, 0 0.0 V, word 0\n20: 11, 1 1.5 V, word 1\n40: 12, 2 3.0 mV, word 2\n60: 13, 3 4.5 V, word 3\n160: nothing for 100 ms, state 4, 0 waiting\n");
    n.says("ESP2", "20 both bits: 3, now 0\n20 2 notifications\n30 once: one shot, id 7\n70 no bit in time\n75 third time, stopped\nnotified: 0x21\nevery 500 us for 120 ms: 240 times, still at it: 0\n");
    n.says("ESP3", "30 whole\n40 part\n120 the text it was given\n20 beats, the lamp is off\n");
    n.tells("Queues, event groups, notifications and timers", "numbers, objects and texts go through queues, tasks wait for bits and for a notification, and eight timers of four kinds come in time");
}

// Interrupts over wires, on an ESP32 and on an Uno.
void testInterrupts() {
    std::string bad;
    {
        Wired w(Is::Esp32, R"cpp(// Pin 18 is joined to 19, 21 and 22.
#include "driver/gpio.h"
#define OUT GPIO_NUM_18
#define IN  GPIO_NUM_19
static QueueHandle_t events = NULL;
static void IRAM_ATTR onEdge(void* arg) {
  uint32_t pin = (uint32_t)arg;
  xQueueSendFromISR(events, &pin, NULL);
}
struct Button { const uint8_t pin; uint32_t presses; bool pressed; };
Button button = {21, 0, false};
void ARDUINO_ISR_ATTR isr(void* arg) {
  Button* b = static_cast<Button*>(arg);
  b->presses += 1;
  b->pressed = true;
}
SemaphoreHandle_t fell;
volatile uint32_t began = 0, took = 0, falls = 0;
void IRAM_ATTR onFall() {
  BaseType_t woken = pdFALSE;
  falls++;
  xSemaphoreGiveFromISR(fell, &woken);
  if (woken) portYIELD_FROM_ISR();
}
void waits(void*) {
  for (;;)
    if (xSemaphoreTake(fell, portMAX_DELAY) == pdTRUE) took = micros() - began;
}
void setup() {
  Serial.begin(115200);
  gpio_config_t io = {};
  io.intr_type = GPIO_INTR_DISABLE;
  io.mode = GPIO_MODE_OUTPUT;
  io.pin_bit_mask = 1ULL << OUT;
  io.pull_down_en = GPIO_PULLDOWN_DISABLE;
  io.pull_up_en = GPIO_PULLUP_DISABLE;
  esp_err_t e = gpio_config(&io);
  io.intr_type = GPIO_INTR_POSEDGE;
  io.pin_bit_mask = 1ULL << IN;
  io.mode = GPIO_MODE_INPUT;
  gpio_config(&io);
  events = xQueueCreate(10, sizeof(uint32_t)), fell = xSemaphoreCreateBinary();
  gpio_install_isr_service(0);
  gpio_isr_handler_add(IN, onEdge, (void*)IN);
  pinMode(button.pin, INPUT);
  attachInterruptArg(button.pin, isr, &button, RISING);
  pinMode(22, INPUT);
  attachInterrupt(digitalPinToInterrupt(22), onFall, FALLING);
  xTaskCreatePinnedToCore(waits, "waits", 2048, NULL, 5, NULL, 1);
  Serial.println(esp_err_to_name(e));
  for (int i = 1; i <= 6; i++) {
    began = micros();
    gpio_set_level(OUT, i % 2);
    delay(5);
  }
  uint32_t pin;
  int n = 0;
  while (xQueueReceive(events, &pin, 0)) n += pin;
  Serial.printf("%d x 19, %u times pressed, %u falls, the task woke at once: %d\n", n / 19, button.presses, falls, took > 0 && took < 60);
  gpio_isr_handler_remove(IN);
  detachInterrupt(22);
  uint32_t was = button.presses;
  noInterrupts();
  digitalWrite(18, HIGH);
  delayMicroseconds(20);
  uint32_t still = button.presses;
  interrupts();
  delayMicroseconds(20);
  Serial.printf("held back: %d, then it comes: %d, the others are quiet: %d %u\n", still == was, button.presses == was + 1, (int)uxQueueMessagesWaiting(events), falls);
}
void loop() { delay(1000); }
)cpp");
        w.r.join("PC1.D18", "A").join("PC1.D19", "A").join("PC1.D21", "A").join("PC1.D22", "A").join("PC1.D22", "SCL");
        w.begin(), w.go(0.2);
        w.says("ESP32", "ESP_OK\n3 x 19, 3 times pressed, 3 falls, the task woke at once: 1\nheld back: 1, then it comes: 1, the others are quiet: 0 3\n");
        bad += w.bad;
    }
    {
        Wired w(Is::Uno, R"cpp(// Pin 3 is joined to 2: a counter of 16 bits, which an interrupt changes, is read without being disturbed.
#include <util/atomic.h>
volatile unsigned int pulses = 0;
void count() { pulses++; }
void five() { for (int i = 0; i < 5; i++) { digitalWrite(3, HIGH); digitalWrite(3, LOW); } }
void setup() {
  Serial.begin(115200);
  pinMode(3, OUTPUT);
  attachInterrupt(digitalPinToInterrupt(2), count, RISING);
  five();
  unsigned int copy = 0;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { copy = pulses; pulses = 0; }
  Serial.println(copy);
  uint8_t old = SREG;
  cli();
  digitalWrite(3, HIGH);
  delayMicroseconds(20);
  copy = pulses;
  SREG = old;
  delayMicroseconds(20);
  Serial.print(copy), Serial.print(' '), Serial.println(pulses);
  noInterrupts();
  five();
  copy = pulses;
  interrupts();
  delayMicroseconds(20);
  Serial.print(copy), Serial.print(' '), Serial.println(pulses);  // (of five that come while they are held back one is remembered)
}
void loop() {}
)cpp");
        w.r.join("PC1.2", "A").join("PC1.~3", "A");
        w.begin(), w.go(0.1);
        w.says("Uno", "5\n0 1\n1 2\n");
        bad += w.bad;
    }
    result(bad.empty(), "Interrupts over wires", bad.empty() ? "with an argument, into a queue, and to a task that wakes within 60 us; held back by noInterrupts(), cli() and ATOMIC_BLOCK they come afterwards" : bad);
}

// What interrupts and timers call: one comes after the other, on every board.
void testOneAfterAnother() {
    std::string bad;
    auto        runs = [&](const char* what, Is board, const std::string& program, std::vector<std::array<const char*, 2>> nets, double seconds, const char* want) {
        Wired w(board, program);
        for (const auto& [pin, net] : nets) w.r.join(std::string("PC1.") + pin, net);
        w.begin(), w.go(seconds), w.says(what, want), bad += w.bad;
    };
    // The program stands still meanwhile, although one of them sleeps; and what schedule() asks for waits for its turn as well.
    runs("MicroPython", Is::Pico, R"py(import time, machine, micropython
from machine import Pin, Timer
out = Pin(2, Pin.OUT, value=0)
inside = most = 0
log = []
def work(who):
    global inside, most
    inside += 1
    most = max(most, inside)
    time.sleep_ms(3)
    log.append(who)
    inside -= 1
def a(pin):
    micropython.schedule(work, "later")
    work("a")
Pin(3, Pin.IN).irq(a, Pin.IRQ_RISING)
Pin(4, Pin.IN).irq(lambda pin: work("b"), Pin.IRQ_RISING)
start = time.ticks_us()
out(1)
time.sleep_us(100)
print(most, sorted(log), 9000 < time.ticks_diff(time.ticks_us(), start) < 9600)
out(0)
state = machine.disable_irq()
out(1)
time.sleep_ms(1)
print(len(log), end=" ")
machine.enable_irq(state)
time.sleep_us(100)
print(len(log), most)
ticks = []
t = Timer(-1, period=5, callback=lambda t: (ticks.append(time.ticks_ms()), time.sleep_ms(2)))
start, turns = time.ticks_ms(), 0
while time.ticks_diff(time.ticks_ms(), start) < 100:
    time.sleep_us(500)
    turns += 1
t.deinit()
print(18 <= len(ticks) <= 21, 100 < turns < 135)
)py",
         {{"GP2", "A"}, {"GP3", "A"}, {"GP4", "A"}}, 0.5, "1 ['a', 'b', 'later'] True\n3 6 1\nTrue True\n");
    // On a Raspberry Pi one thread calls them, and the program goes on beside it.
    const std::string counts = "import time\ninside = most = 0\nlog = []\ndef work(who):\n    global inside, most\n    inside += 1\n    most = max(most, inside)\n    time.sleep(0.01)\n    log.append(who)\n    inside -= 1\n";
    const std::string ends   = "time.sleep(0.005)\nprint(len(log), inside)\ntime.sleep(0.03)\nprint(most, sorted(log))\n";
    runs("RPi.GPIO", Is::Pi4, counts + "import RPi.GPIO as GPIO\nGPIO.setmode(GPIO.BCM)\nGPIO.setup(17, GPIO.OUT, initial=0)\nGPIO.setup([27, 22], GPIO.IN)\n"
                                       "for pin in (27, 22): GPIO.add_event_detect(pin, GPIO.RISING, callback=work)\nGPIO.output(17, 1)\n" + ends + "GPIO.cleanup()\n",
         {{"GPIO17", "A"}, {"GPIO27", "A"}, {"GPIO22", "A"}}, 0.2, "0 1\n1 [22, 27]\n");
    runs("gpiozero", Is::Pi5, counts + "from gpiozero import LED, Button\nout, a, b = LED(17), Button(27, pull_up=False), Button(22, pull_up=False)\n"
                                       "a.when_pressed = lambda: work('a')\nb.when_pressed = lambda: work('b')\nout.on()\n" + ends,
         {{"GPIO17", "A"}, {"GPIO27", "A"}, {"GPIO22", "A"}}, 0.2, "0 1\n1 ['a', 'b']\n*");
    // In a sketch as well, however long they take, and wherever the millisecond ends.
    const auto sketch = [](int a, int b, int out) {
        return "volatile int inside = 0, most = 0, times = 0;\nvoid work() { inside++; if (inside > most) most = inside; delayMicroseconds(300); times++; inside--; }\nvoid a() { work(); }\nvoid b() { work(); }\n" +
               say("void setup() {\n  Serial.begin(115200);\n  pinMode(%d, OUTPUT);\n  attachInterrupt(digitalPinToInterrupt(%d), a, RISING);\n  attachInterrupt(digitalPinToInterrupt(%d), b, RISING);\n"
                   "  for (int i = 0; i < 100; i++) { digitalWrite(%d, HIGH); delayMicroseconds(77); digitalWrite(%d, LOW); delayMicroseconds(130); }\n"
                   "  Serial.print(most); Serial.print(' '); Serial.println(times);\n}\nvoid loop() {}\n", out, a, b, out, out);
    };
    runs("Uno", Is::Uno, sketch(2, 3, 4), {{"2", "A"}, {"~3", "A"}, {"4", "A"}}, 0.2, "1 200\n");
    runs("ESP32", Is::Esp32, sketch(18, 19, 21), {{"D18", "A"}, {"D19", "A"}, {"D21", "A"}}, 0.2, "1 200\n");
    result(bad.empty(), "What interrupts call comes one after the other", bad.empty() ? "in MicroPython, where the program waits for them; from RPi.GPIO and gpiozero, where it goes on; on an Uno and an ESP32" : bad.substr(1, 900));
}

// Who does not report in time is started again, and the program can tell why.
void testWatchdogs() {
    Neighbours n(nullptr);
    n.add(Is::Esp32, "ESP1", R"cpp(#include <esp_task_wdt.h>
unsigned long last = 0;
int           i = 0;
void setup() {
  Serial.begin(115200);
  Serial.printf("reset reason %d\n", (int)esp_reset_reason());
  esp_task_wdt_config_t how = {
    .timeout_ms = 1000,
    .idle_core_mask = (1 << portNUM_PROCESSORS) - 1,
    .trigger_panic = true,
  };
  Serial.printf("%s, ", esp_err_to_name(esp_task_wdt_init(&how)));  // (it runs already)
  esp_task_wdt_deinit();
  Serial.printf("%s, ", esp_err_to_name(esp_task_wdt_init(&how)));
  Serial.printf("%d %d\n", (int)esp_task_wdt_add(NULL), (int)esp_task_wdt_status(NULL));
  last = millis();
}
void loop() {
  if (millis() - last >= 500 && i < 3) {
    esp_task_wdt_reset();
    last = millis();
    if (++i == 3) Serial.printf("the last time at %lu ms\n", millis());
  }
  delay(1);
}
)cpp");
    n.add(Is::Esp32, "ESP2", R"cpp(void greedy(void*) { for (;;) {} }
void setup() {
  Serial.begin(115200);
  Serial.printf("reset reason %d\n", (int)esp_reset_reason());
  if (esp_reset_reason() == ESP_RST_POWERON) xTaskCreatePinnedToCore(greedy, "greedy", 2048, NULL, 1, NULL, 0);
}
void loop() { delay(1000); }
)cpp");
    n.add(Is::Esp32, "ESP3", R"cpp(#include <esp_task_wdt.h>
void setup() {
  Serial.begin(115200);
  esp_task_wdt_init(1, false);  // it only tells
  esp_task_wdt_add(NULL);
  delay(1500);
  Serial.println("goes on");
  esp_task_wdt_delete(NULL);
}
void loop() { delay(1000); }
)cpp");
    n.add(Is::Esp32, "ESP4", R"py(import machine, time
print(machine.reset_cause() == machine.PWRON_RESET, machine.reset_cause() == machine.WDT_RESET)
if machine.reset_cause() == machine.PWRON_RESET:
    dog = machine.WDT(timeout=1000)
    for k in range(3):
        time.sleep(0.6)
        dog.feed()
    print("nobody feeds it any more")
    while True:
        pass
print("over")
)py");
    n.add(Is::Esp32, "ESP5", R"cpp(SemaphoreHandle_t never;
QueueHandle_t q;
void ends(void*) { Serial.println("a task that just ends"); }
void bad(void*) { double d = 1; xQueueSend(q, &d, 0); }
void nobody(void*) { xSemaphoreTake(never, portMAX_DELAY); }
void setup() {
  Serial.begin(115200);
  q = xQueueCreate(3, sizeof(int));
  xTaskCreate(ends, "ends", 2048, NULL, 1, NULL);
  delay(5);
  xTaskCreate(bad, "bad", 2048, NULL, 1, NULL);
  delay(5);
  xTaskCreate(nobody, "nobody", 2048, NULL, 1, NULL);
  delay(5);
  Serial.println("setup goes on");
}
void loop() { delay(1000); }
)cpp");
    n.go(7.0);
    const std::string once = "%d\nESP_ERR_INVALID_STATE, ESP_OK, 0 0\nthe last time at 1500 ms\n*the board starts again*\n";
    n.says("ESP1", "reset reason " + say(once.c_str(), 1) + "reset reason " + say(once.c_str(), 6) + "reset reason 6\nESP_ERR_INVALID_STATE, ESP_OK, 0 0\nthe last time at 1500 ms\n");
    n.says("ESP2", "reset reason 1\n*core 0*\nreset reason 6\n");
    n.says("ESP3", "task_wdt: Task watchdog got triggered.*\ngoes on\n");
    n.says("ESP4", "True False\nnobody feeds it any more\n*the board starts again*\nFalse True\nover\n");
    n.says("ESP5", "a task that just ends\n*'ends' has come to its end without vTaskDelete(NULL)*\n*'bad'*\n*this semaphore does not exist*\nsetup goes on\n");
    n.tells("Watchdogs of an ESP32", "a task that does not report, one that never lets core 0 rest, and MicroPython's: the board starts again and knows why; tasks that a real board would crash with are told");
}

// ---- Sleep -------------------------------------------------------------------------------------------------------------------------------
void testDeepSleep() {
    std::string bad;
    double      awake = 0.0, asleep = 0.0;
    {
        Wired w(Is::Esp32, R"cpp(#define uS_TO_S_FACTOR 1000000ULL
struct Sample { uint8_t kind; float value; uint32_t at; };
RTC_DATA_ATTR int bootCount = 0;
RTC_DATA_ATTR Sample samples[4];
RTC_DATA_ATTR char last[12] = "never";
RTC_NOINIT_ATTR uint32_t restarts;
void setup() {
  Serial.begin(115200);
  delay(100);
  if (esp_reset_reason() == ESP_RST_POWERON) restarts = 0;
  ++bootCount;
  Serial.println("Boot number: " + String(bootCount) + ", reset reason " + String((int)esp_reset_reason()) + ", millis " + String(millis()));
  switch (esp_sleep_get_wakeup_cause()) {
    case ESP_SLEEP_WAKEUP_TIMER: Serial.println("the timer"); break;
    default: Serial.println("no deep sleep before"); break;
  }
  for (int i = 0; i < bootCount - 1 && i < 4; i++) Serial.printf("  %u: %.2f at %u s\n", samples[i].kind, samples[i].value, samples[i].at);
  Serial.printf("%s, clock %ld s\n", last, (long)time(nullptr));
  samples[bootCount - 1] = {(uint8_t)(10 * bootCount), bootCount * 1.25f, (uint32_t)time(nullptr)};
  strcpy(last, "timer");
  if (bootCount == 3 && restarts == 0) {
    restarts++;
    ESP.restart();
  }
  esp_sleep_enable_timer_wakeup(2 * uS_TO_S_FACTOR);
  Serial.flush();
  esp_deep_sleep_start();
  Serial.println("This will never be printed");
}
void loop() {}
)cpp");
        w.measured().begin();
        w.go(0.09), awake = w.mean("AM1", 0.03);
        w.go(1.0), asleep = w.mean("AM1", 0.05);
        w.go(6.4);
        w.says("by the timer",
               "Boot number: 1, reset reason 1, millis 100\nno deep sleep before\nnever, clock 0 s\n(the board sleeps for 2 s)\n"
               "Boot number: 2, reset reason 8, millis 100\nthe timer\n  10: 1.25 at 0 s\ntimer, clock 2 s\n(the board sleeps for 2 s)\n"
               "Boot number: 3, reset reason 8, millis 100\nthe timer\n  10: 1.25 at 0 s\n  20: 2.50 at 2 s\ntimer, clock 4 s\n(the board starts again)\n"
               "Boot number: 1, reset reason 3, millis 100\nno deep sleep before\nnever, clock 4 s\n(the board sleeps for 2 s)\n"
               "Boot number: 2, reset reason 8, millis 100\nthe timer\n  10: 1.25 at 4 s\ntimer, clock 6 s\n(the board sleeps for 2 s)\n");
        w.is("awake, mA", 1e3 * awake, 65.0, 10.0), w.is("asleep, mA", 1e3 * asleep, 9.0, 1.0);
        bad += w.bad;
    }
    {   // the same in MicroPython; a Pico has no memory that stays, and starts again after its sleep as after a watchdog
        Neighbours n(nullptr);
        n.add(Is::Esp32, "ESP1", R"py(import machine, esp32, time
r = machine.RTC()
n = int(r.memory() or b"0") + 1
r.memory(str(n))
why = {machine.PWRON_RESET: "power", machine.HARD_RESET: "reset", machine.DEEPSLEEP_RESET: "deep sleep", machine.SOFT_RESET: "soft reset"}
print("start", n, why[machine.reset_cause()], machine.wake_reason() == machine.TIMER_WAKE)
if n == 1:
    t = time.ticks_ms()
    machine.lightsleep(300)
    print("a light sleep of", time.ticks_diff(time.ticks_ms(), t), "ms")
    machine.deepsleep(700)
elif n == 2: machine.reset()
elif n == 3: machine.soft_reset()
print("over")
)py");
        n.add(Is::Pico, "PICO1", R"py(import machine, time
print(machine.reset_cause() == machine.PWRON_RESET, machine.reset_cause() == machine.WDT_RESET)
if machine.reset_cause() == machine.PWRON_RESET:
    t = time.ticks_ms()
    machine.lightsleep(300)
    print("a light sleep of", time.ticks_diff(time.ticks_ms(), t), "ms")
    machine.deepsleep(500)
print("over")
)py");
        n.go(5.0);
        n.says("ESP1", "start 1 power False\na light sleep of 300 ms\n(the board sleeps for 0.7 s)\nstart 2 deep sleep True\n(the board starts again)\nstart 3 reset False\n(*starts again*)\nstart 4 soft reset False\nover\n");
        n.says("PICO1", "True False\na light sleep of 300 ms\n(the board starts again)\nFalse True\nover\n");
        bad += n.bad;
    }
    result(bad.empty(), "Deep sleep until a time",
           bad.empty() ? say("what is marked stays in the memory, the reasons and the clock are right; a DevKit takes %.0f mA awake and %.0f mA asleep, most of them for its regulator and the USB chip", 1e3 * awake, 1e3 * asleep) : bad);
}

// A button wakes it, several pins do, and a pin stays as it was.
void testWaking() {
    std::string bad;
    {
        Wired w(Is::Esp32, R"cpp(#include "driver/rtc_io.h"
#define BUTTON GPIO_NUM_33
RTC_DATA_ATTR int n = 0;
void setup() {
  Serial.begin(115200);
  Serial.printf("start %d, cause %d\n", ++n, (int)esp_sleep_get_wakeup_cause());
  if (n == 1) {
    pinMode(25, OUTPUT), digitalWrite(25, HIGH);
    pinMode(26, OUTPUT), digitalWrite(26, HIGH);
    gpio_hold_en(GPIO_NUM_25);
  } else {
    digitalWrite(25, LOW);  // (it is held: nothing changes)
    delay(50);
    gpio_hold_dis(GPIO_NUM_25);
    pinMode(25, OUTPUT), digitalWrite(25, LOW);
  }
  if (n <= 2) {
    esp_sleep_enable_ext0_wakeup(BUTTON, 0);
    rtc_gpio_pullup_en(BUTTON);
    rtc_gpio_pulldown_dis(BUTTON);
    delay(100);
    esp_deep_sleep_start();
  }
  pinMode(BUTTON, INPUT_PULLUP);
  while (digitalRead(BUTTON) == LOW) delay(1);
  Serial.printf("light: %d, ", (int)esp_sleep_enable_ext0_wakeup(BUTTON, 0));
  unsigned long t = millis();
  int r = esp_light_sleep_start();
  Serial.printf("%d after %lu ms, cause %d\n", r, (millis() - t) / 10 * 10, (int)esp_sleep_get_wakeup_cause());
}
void loop() { delay(1000); }
)cpp");
        w.r.join("PC1.D33", "BUTTON");
        w.button("S1", "BUTTON").probe("HELD", "PC1.D25").probe("FREE", "PC1.D26").begin();
        const auto click = [&](double wait) { w.go(wait), w.press("S1", true), w.go(0.03), w.press("S1", false); };
        w.go(0.09), w.is("V at the held pin, awake", w.volts("HELD"), 3.3, 0.1), w.is("V at the other one, awake", w.volts("FREE"), 3.3, 0.1);
        w.go(1.0), w.is("V at the held pin, asleep", w.volts("HELD"), 3.3, 0.1), w.is("V at the other one, asleep", w.volts("FREE"), 0.0, 0.1);
        if (w.l.computer(placeOf(w.s, "PC1"))->asleep() < kNever) w.bad += " it does not sleep until a pin wakes it;";
        click(0.0);
        w.go(0.01), w.is("V at the held pin after the start", w.volts("HELD"), 3.3, 0.1);
        w.go(0.08), w.is("V at the pin that was let go", w.volts("HELD"), 0.0, 0.1);
        click(1.0);
        click(0.5);
        w.go(0.1);
        w.says("by a button", "start 1, cause 0\n(the board sleeps until a pin wakes it)\nstart 2, cause 2\n(the board sleeps until a pin wakes it)\nstart 3, cause 2\nlight: 0, 0 after *0 ms, cause 2\n");
        bad += w.bad;
    }
    {
        Wired w(Is::Esp32, R"cpp(#define PINS ((1ULL << 32) | (1ULL << 4))
RTC_DATA_ATTR int n = 0;
void setup() {
  Serial.begin(115200);
  uint64_t status = esp_sleep_get_ext1_wakeup_status();
  Serial.printf("start %d, cause %d", ++n, (int)esp_sleep_get_wakeup_cause());
  if (status) Serial.printf(", GPIO %d", (int)(log(status) / log(2)));
  Serial.println();
  delay(50);  // (until the button is let go)
  esp_sleep_enable_ext1_wakeup(PINS, ESP_EXT1_WAKEUP_ANY_HIGH);
  esp_sleep_enable_timer_wakeup(5000000);
  esp_deep_sleep_start();
}
void loop() {}
)cpp");
        for (const char* pin : {"D32", "D4"}) {
            const std::string p = pin;
            w.r.join("PC1." + p, p).part(Is::Resistor, p == "D32" ? "R1" : "R2", {{"ohms", 10e3}}).part(Is::Button, p == "D32" ? "S1" : "S2");
            w.r.join(p == "D32" ? "R1.1" : "R2.1", p).join(p == "D32" ? "R1.2" : "R2.2", "GND").join(p == "D32" ? "S1.1" : "S2.1", p).join(p == "D32" ? "S1.2" : "S2.2", "VDD");
        }
        w.begin();
        for (const char* s : {"S2", "S1"}) w.go(0.5), w.press(s, true), w.go(0.01), w.press(s, false);
        w.go(5.5);
        w.says("by one of two pins", "start 1, cause 0\n(the board sleeps for at most 5 s)\nstart 2, cause 3, GPIO 4\n(the board sleeps for at most 5 s)\nstart 3, cause 3, GPIO 32\n(the board sleeps for at most 5 s)\nstart 4, cause 4\n(the board sleeps for at most 5 s)\n");
        bad += w.bad;
    }
    {
        Wired w(Is::Esp32, R"py(import machine, esp32
from machine import Pin
button = Pin(33, Pin.IN, Pin.PULL_UP)
print(machine.reset_cause() == machine.DEEPSLEEP_RESET, machine.wake_reason() == machine.EXT0_WAKE)
if machine.reset_cause() != machine.DEEPSLEEP_RESET:
    esp32.wake_on_ext0(pin=button, level=esp32.WAKEUP_ALL_LOW)
    machine.deepsleep()
)py");
        w.r.join("PC1.D33", "BUTTON");
        w.button("S1", "BUTTON").begin();
        w.go(1.0), w.press("S1", true), w.go(1.0);
        w.says("MicroPython", "False False\n(the board sleeps until a pin wakes it)\nTrue True\n");
        bad += w.bad;
    }
    result(bad.empty(), "Pins that wake a board", bad.empty() ? "a button (ext0) ends a deep and a light sleep, one of two pins (ext1) is told by its number, and a pin that is held keeps its 3.3 V meanwhile" : bad);
}

// The supply fails for a moment, and altogether.
void testBrownOut() {
    std::string bad;
    Wired       w(Is::Esp32, R"cpp(RTC_NOINIT_ATTR uint32_t kept;
RTC_DATA_ATTR uint32_t anew = 0;
void setup() {
  Serial.begin(115200);
  if (esp_reset_reason() == ESP_RST_POWERON) kept = 0;
  kept++, anew++;
  Serial.printf("reset reason %d, %u, %u\n", (int)esp_reset_reason(), kept, anew);
}
void loop() { delay(1000); }
)cpp");
    w.measured().begin();
    w.go(0.1);
    w.put("V1", "volts", 2.5), w.go(0.02), w.put("V1", "volts", 5.0), w.go(0.1);
    w.says("a weak supply", "reset reason 1, 1, 1\nreset reason 9, 2, 1\n");
    w.put("V1", "volts", 0.0), w.go(0.5), w.put("V1", "volts", 5.0), w.go(0.1);
    w.says("no supply", "reset reason 1, 1, 1\n");
    result(w.bad.empty(), "A supply that fails", w.bad.empty() ? "for a moment too low: the board starts again, knows why, and what stays in a sleep is still there; without electricity all of it is forgotten" : w.bad);
}

// A light sleep, a slower processor, and what both of them save.
void testSpeed() {
    Wired w(Is::Esp32, R"cpp(volatile int phase = 0;
void beat(void*) { for (;;) { Serial.printf("beat %lu\n", millis()); vTaskDelay(pdMS_TO_TICKS(100)); } }
float sums() {
  uint32_t t = micros();
  long s = 0;
  for (int i = 0; i < 1000; i++) s += i * i;
  return micros() - t;
}
void setup() {
  Serial.begin(115200);
  xTaskCreatePinnedToCore(beat, "beat", 2048, NULL, 1, NULL, 0);
  delay(250);
  esp_sleep_enable_timer_wakeup(300000);
  uint32_t t = millis();
  int r = esp_light_sleep_start();
  Serial.printf("slept %lu ms, result %d, cause %d\n", millis() - t, r, (int)esp_sleep_get_wakeup_cause());
  float fast = sums();
  Serial.printf("%u MHz", getCpuFrequencyMhz());
  setCpuFrequencyMhz(80);
  Serial.printf(" -> %u MHz, %.1f times slower, 100 MHz: %d\n", getCpuFrequencyMhz(), sums() / fast, setCpuFrequencyMhz(100));
}
void loop() { delay(1000); }
)cpp");
    w.measured().begin();
    w.go(0.24);
    const double usual = w.mean("AM1", 0.1);
    w.go(0.25);
    const double light = w.mean("AM1", 0.05);
    w.go(0.4);
    const double slow = w.mean("AM1", 0.1);
    w.says("a light sleep", "beat 0\nbeat 100\nbeat 200\nslept 300 ms, result 0, cause 4\nbeat 550\n240 MHz -> 80 MHz, 3.0 times slower, 100 MHz: 0\nbeat 650\nbeat 750\nbeat 850\n");
    if (!(light < 0.35 * usual && slow < 0.75 * usual && slow > light)) w.bad += say(" %.1f mA at 240 MHz, %.1f at 80 MHz, %.1f in a light sleep;", 1e3 * usual, 1e3 * slow, 1e3 * light);
    result(w.bad.empty(), "Light sleep and the processor's speed", w.bad.empty() ? say("%.0f mA at 240 MHz, %.0f mA at 80 MHz, where sums take three times as long, and %.0f mA in a light sleep, after which every task goes on", 1e3 * usual, 1e3 * slow, 1e3 * light) : w.bad);
}

// PWM that changes by itself, and one light of its own on a pin.
void testFades() {
    std::string bad;
    double      worst = 0.0;
    {
        Wired w(Is::Esp32, R"cpp(volatile bool ended = false;
struct Lamp { int pin; int ends; } lamp = {4, 0};
void ARDUINO_ISR_ATTR onEnd() { ended = true; }
void ARDUINO_ISR_ATTR onLamp(void* arg) { ((Lamp*)arg)->ends++, ended = true; }
void setup() {
  Serial.begin(115200);
  ledcAttach(4, 5000, 12);
  ledcFade(4, 0, 4095, 400);
  delay(200);
  Serial.printf("half way: %d\n", abs((int)ledcRead(4) - 2048) < 60);
  delay(250);
  Serial.printf("%u\n", ledcRead(4));
  ledcFadeWithInterrupt(4, 4095, 1024, 200, onEnd);
  while (!ended) delay(1);
  Serial.printf("%u at %lu ms\n", ledcRead(4), (millis() + 5) / 10 * 10);
  ended = false;
  ledcFadeWithInterruptArg(4, 1024, 0, 100, onLamp, &lamp);
  while (!ended) delay(1);
  Serial.printf("%u, %d time\n", ledcRead(4), lamp.ends);
}
void loop() { delay(100); }
)cpp");
        w.probe("OUT", "PC1.D4").begin(0.01);
        for (double t : {0.1, 0.2, 0.3}) {
            w.go(t + 0.005 - w.l.time());
            const double got = w.mean("V(OUT)", 0.01), want = 3.3 * t / 0.4;
            worst = std::max(worst, std::fabs(got - want));
            w.is("V, the mean of the PWM", got, want, 0.08);
        }
        w.go(0.6);
        w.says("a light that fades", "half way: 1\n4095\n1024 at 650 ms\n0, 1 time\n");
        bad += w.bad;
    }
    {
        Wired w(Is::Esp32, "void setup() { rgbLedWrite(15, 18, 52, 86); }\nvoid loop() { delay(100); }\n");
        kit(w.r.join("PC1.D15", "D"), Is::Strip, "U1", {{"count", 1.0}});
        w.begin(), w.go(0.02);
        const Screen* shown = w.l.device(placeOf(w.s, "U1"))->screen();
        if (!shown || shown->dots.empty() || shown->dots[0] != 0x123456) w.bad += say(" the light shows %06X;", shown && !shown->dots.empty() ? static_cast<unsigned>(shown->dots[0]) : 0u);
        bad += w.bad;
    }
    result(bad.empty(), "PWM that fades by itself", bad.empty() ? say("its mean voltage follows the time within %.0f mV, interrupts tell when it is over, and rgbLedWrite() gives one WS2812B its colour", 1e3 * worst) : bad);
}

// The sums over a text or over bytes that a sketch can ask for: numbers that everybody knows.
void testSketchSums() {
    Neighbours n(nullptr);
    n.add(Is::Esp32, "ESP1", R"cpp(#include <MD5Builder.h>
#include <SHA1Builder.h>
#include <HEXBuilder.h>
#include "mbedtls/md.h"
#include "mbedtls/sha256.h"
#include "mbedtls/base64.h"
#include <base64.h>
#include "esp_chip_info.h"
void hex(const uint8_t* b, size_t n) { for (size_t i = 0; i < n; i++) Serial.printf("%02x", b[i]); Serial.println(); }
void setup() {
  Serial.begin(115200);
  MD5Builder md5;
  md5.begin(), md5.add("abc"), md5.calculate();
  Serial.println(md5.toString());
  uint8_t raw[16];
  md5.getBytes(raw), hex(raw, 16);
  SHA1Builder sha;
  sha.begin(), sha.add(String("abc")), sha.calculate();
  Serial.println(sha.toString());
  uint8_t some[4];
  size_t n = HEXBuilder::hex2bytes(some, sizeof(some), "DeadBeef");
  Serial.printf("%u %s\n", n, HEXBuilder::bytes2hex(some, 4).c_str());
  const char *key = "Jefe", *text = "what do ya want for nothing?";  // RFC 4231, the second one
  byte sum[32];
  mbedtls_md_context_t ctx;
  mbedtls_md_init(&ctx);
  mbedtls_md_setup(&ctx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 1);
  mbedtls_md_hmac_starts(&ctx, (const unsigned char*)key, strlen(key));
  mbedtls_md_hmac_update(&ctx, (const unsigned char*)text, strlen(text));
  mbedtls_md_hmac_finish(&ctx, sum);
  mbedtls_md_free(&ctx);
  hex(sum, 32);
  mbedtls_sha256((const unsigned char*)"abc", 3, sum, 0);
  hex(sum, 32);
  unsigned char out[40];
  size_t len = 0;
  int r = mbedtls_base64_encode(out, sizeof(out), &len, (const unsigned char*)"user:password", 13);
  Serial.printf("%d %u %s %s\n", r, len, (char*)out, base64::encode("user:password").c_str());
  esp_chip_info_t info;
  esp_chip_info(&info);
  Serial.printf("%d cores, %s\n", info.cores, info.model == CHIP_ESP32 ? "an ESP32" : "another chip");
}
void loop() { delay(1000); }
)cpp");
    n.go(0.5);
    n.says("ESP1", "900150983cd24fb0d6963f7d28e17f72\n900150983cd24fb0d6963f7d28e17f72\na9993e364706816aba3e25717850c26c9cd0d89d\n4 deadbeef\n"
                   "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843\nba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\n"
                   "0 20 dXNlcjpwYXNzd29yZA== dXNlcjpwYXNzd29yZA==\n2 cores, an ESP32\n");
    n.tells("Checksums in a sketch", "MD5, SHA-1, SHA-256, HMAC and base64 of texts whose results are published");
}

}  // namespace
