// =============================================================================
//  circuit/books_esp.cpp  -  the ESP32's own functions: sleep, pins, watchdog, sums
// =============================================================================
//  What Espressif's system gives a sketch besides Arduino's words and FreeRTOS (books_tasks.cpp):
//  light and deep sleep and what ends them, why the board has started, GPIO_NUM_x with their
//  functions, the watchdog for tasks, PWM that fades by itself, and what the chip can tell
//  about itself. Most of them come by themselves (Reader::read in sketch.cpp), as there.
// =============================================================================
#include "machine.hpp"

namespace ckt {

namespace {

constexpr int           kHere = Book::Sketch;
const std::vector<Book> kBooks = {
    // ---- Pins, with the words of Espressif's own system
    {"_gpio", kHere, R"py(
import _esp, _wires
_mode, _pull, _edge, _fn = {}, {}, {}, {}
_deep = [False]
AWAKE = (0, 2, 4, 12, 13, 14, 15, 25, 26, 27, 32, 33, 34, 35, 36, 37, 38, 39)  # what a deep sleep leaves on
def _bad(pin, out=False): return not 0 <= pin <= 39 or pin in (20, 24, 28, 29, 30, 31) or out and pin > 33
def _set(pin):
    m = _mode.get(pin, 0)
    if m & 2:
        if m & 4: _wires.drain(pin, _wires.level(pin))
        else: _wires.output(pin, _state.get(pin, 0))
    else: _wires.input(pin, _pull.get(pin, 0))
_state = {}
def gpio_reset_pin(pin):
    if _bad(pin): return 0x102
    _mode[pin], _pull[pin], _state[pin] = 0, 1, 0
    _set(pin)
    return 0
def gpio_pad_select_gpio(pin): pass
def gpio_set_direction(pin, mode):
    if _bad(pin, mode & 2): return 0x102
    _mode[pin] = mode
    _set(pin)
    return 0
def gpio_set_level(pin, level):
    if _bad(pin, True): return 0x102
    _state[pin] = 1 if level else 0
    if _mode.get(pin, 0) & 4 and level: _wires.input(pin, _pull.get(pin, 0))
    elif _mode.get(pin, 0) & 4 or _esp.drives(pin): _wires.output(pin, _state[pin])  # (pinMode() may have made it an output)
    return 0
def gpio_get_level(pin): return 0 if _bad(pin) or not _mode.get(pin, 1) & 1 else _wires.level(pin)  # (what is only an output reads 0)
def gpio_set_pull_mode(pin, mode):  # 0 up, 1 down, 2 both, 3 floating
    if _bad(pin, mode != 3): return 0x102
    _pull[pin] = (1, 2, 1, 0)[mode]
    if not _esp.drives(pin): _wires.input(pin, _pull[pin])
    return 0
def gpio_pullup_en(pin): return gpio_set_pull_mode(pin, 0)
def gpio_pulldown_en(pin): return gpio_set_pull_mode(pin, 1)
def gpio_pullup_dis(pin): return gpio_set_pull_mode(pin, 1 if _pull.get(pin, 0) == 2 else 3)
def gpio_pulldown_dis(pin): return gpio_set_pull_mode(pin, 0 if _pull.get(pin, 0) == 1 else 3)
def gpio_config(c):
    if not c.pin_bit_mask or c.pin_bit_mask >> 40: return 0x102
    for pin in range(40):
        if not c.pin_bit_mask >> pin & 1: continue
        if _bad(pin, c.mode & 2): return 0x102
        _mode[pin], _pull[pin] = c.mode, 1 if c.pull_up_en else 2 if c.pull_down_en else 0
        _set(pin)
        gpio_set_intr_type(pin, c.intr_type)
    return 0
# ---- Interrupts: 1 rising, 2 falling, 3 both
_on = [False]
def gpio_install_isr_service(flags):
    if _on[0]: return 0x103
    _on[0] = True
    return 0
def gpio_uninstall_isr_service(): _on[0] = False
def _watch(pin):
    how = _edge.get(pin, 0)
    if pin in _fn and how in (1, 2, 3): _esp.watch(pin, _fn[pin][0], _fn[pin][1], (0, 3, 2, 1)[how])  # (as Arduino counts them)
def gpio_set_intr_type(pin, how):
    if _bad(pin): return 0x102
    if how > 3: raise NotImplementedError("interrupts by a level are not simulated: GPIO_INTR_POSEDGE and GPIO_INTR_NEGEDGE come at an edge")
    _edge[pin] = how
    _watch(pin)
    return 0
def gpio_isr_handler_add(pin, fn, arg):
    if not _on[0]: return 0x103
    _fn[pin] = (fn, arg)
    _watch(pin)
    return 0
def gpio_isr_handler_remove(pin):
    _fn.pop(pin, None)
    _esp.watch(pin, None, None, 0)
    return 0
def gpio_intr_enable(pin):
    _watch(pin)
    return 0
def gpio_intr_disable(pin):
    _esp.watch(pin, None, None, 0)
    return 0
def attachInterruptArg(pin, fn, arg, how): _esp.watch(pin, fn, arg, how)
# ---- Pins that stay as they are, in a deep sleep, too
_held = set()
def gpio_hold_en(pin):
    if _bad(pin, True): return 0x102
    _held.add(pin)
    _esp.hold(pin, 1)
    return 0
def gpio_hold_dis(pin):
    if _bad(pin, True): return 0x102
    _held.discard(pin)
    _esp.hold(pin, 0)
    return 0
def gpio_deep_sleep_hold_en(): _deep[0] = True
def gpio_deep_sleep_hold_dis(): _deep[0] = False
# ---- The pins that a deep sleep leaves on
_up, _down = set(), set()
def rtc_gpio_is_valid_gpio(pin): return pin in AWAKE
def rtc_gpio_init(pin): return 0 if pin in AWAKE else 0x102
rtc_gpio_deinit = rtc_gpio_init
def _pulls(all, pin, on):
    if pin not in AWAKE or pin > 33: return 0x102
    if on: all.add(pin)
    else: all.discard(pin)
    if not _esp.drives(pin): _wires.input(pin, 1 if pin in _up else 2 if pin in _down else 0)
    return 0
def rtc_gpio_pullup_en(pin): return _pulls(_up, pin, True)
def rtc_gpio_pullup_dis(pin): return _pulls(_up, pin, False)
def rtc_gpio_pulldown_en(pin): return _pulls(_down, pin, True)
def rtc_gpio_pulldown_dis(pin): return _pulls(_down, pin, False)
def rtc_gpio_set_direction(pin, mode): return gpio_set_direction(pin, (1, 2, 3, 0, 6, 7)[mode] if 0 <= mode < 6 else 0)
def rtc_gpio_set_level(pin, level): return gpio_set_level(pin, level)
def rtc_gpio_get_level(pin): return gpio_get_level(pin)
rtc_gpio_hold_en, rtc_gpio_hold_dis = gpio_hold_en, gpio_hold_dis
def asleep():  # what is held and pulled in a deep sleep
    for pin in list(_held):
        if pin not in AWAKE and not _deep[0]: _esp.hold(pin, 0)
    return sum([1 << p for p in _up]), sum([1 << p for p in _down if p not in _up])
)py", nullptr},
    {"driver/gpio.h", kHere, "from _gpio import *\n", R"h(
#include <esp_err.h>
#define GPIO_NUM_0 0
#define GPIO_NUM_1 1
#define GPIO_NUM_2 2
#define GPIO_NUM_3 3
#define GPIO_NUM_4 4
#define GPIO_NUM_5 5
#define GPIO_NUM_6 6
#define GPIO_NUM_7 7
#define GPIO_NUM_8 8
#define GPIO_NUM_9 9
#define GPIO_NUM_10 10
#define GPIO_NUM_11 11
#define GPIO_NUM_12 12
#define GPIO_NUM_13 13
#define GPIO_NUM_14 14
#define GPIO_NUM_15 15
#define GPIO_NUM_16 16
#define GPIO_NUM_17 17
#define GPIO_NUM_18 18
#define GPIO_NUM_19 19
#define GPIO_NUM_21 21
#define GPIO_NUM_22 22
#define GPIO_NUM_23 23
#define GPIO_NUM_25 25
#define GPIO_NUM_26 26
#define GPIO_NUM_27 27
#define GPIO_NUM_32 32
#define GPIO_NUM_33 33
#define GPIO_NUM_34 34
#define GPIO_NUM_35 35
#define GPIO_NUM_36 36
#define GPIO_NUM_37 37
#define GPIO_NUM_38 38
#define GPIO_NUM_39 39
#define GPIO_NUM_NC -1
#define GPIO_NUM_MAX 40
#define GPIO_IS_VALID_GPIO(p) ((p) >= 0 && (p) < 40)
#define GPIO_IS_VALID_OUTPUT_GPIO(p) ((p) >= 0 && (p) < 34)
#define GPIO_INTR_DISABLE 0
#define GPIO_INTR_POSEDGE 1
#define GPIO_INTR_NEGEDGE 2
#define GPIO_INTR_ANYEDGE 3
#define GPIO_INTR_LOW_LEVEL 4
#define GPIO_INTR_HIGH_LEVEL 5
#define GPIO_MODE_DISABLE 0
#define GPIO_MODE_INPUT 1
#define GPIO_MODE_OUTPUT 2
#define GPIO_MODE_INPUT_OUTPUT 3
#define GPIO_MODE_OUTPUT_OD 6
#define GPIO_MODE_INPUT_OUTPUT_OD 7
#define GPIO_PULLUP_DISABLE 0
#define GPIO_PULLUP_ENABLE 1
#define GPIO_PULLDOWN_DISABLE 0
#define GPIO_PULLDOWN_ENABLE 1
#define GPIO_PULLUP_ONLY 0
#define GPIO_PULLDOWN_ONLY 1
#define GPIO_PULLUP_PULLDOWN 2
#define GPIO_FLOATING 3
#define RTC_GPIO_MODE_INPUT_ONLY 0
#define RTC_GPIO_MODE_OUTPUT_ONLY 1
#define RTC_GPIO_MODE_INPUT_OUTPUT 2
#define RTC_GPIO_MODE_DISABLED 3
#define ESP_INTR_FLAG_DEFAULT 0
typedef int gpio_num_t;
typedef int gpio_mode_t;
typedef int gpio_int_type_t;
typedef int gpio_pull_mode_t;
typedef int gpio_pullup_t;
typedef int gpio_pulldown_t;
typedef void (*gpio_isr_t)(void*);
struct gpio_config_t {
  uint64_t pin_bit_mask;
  gpio_mode_t mode;
  gpio_pullup_t pull_up_en;
  gpio_pulldown_t pull_down_en;
  gpio_int_type_t intr_type;
};
esp_err_t gpio_config(const gpio_config_t* config);
esp_err_t gpio_reset_pin(gpio_num_t pin);
void gpio_pad_select_gpio(uint32_t pin);
esp_err_t gpio_set_direction(gpio_num_t pin, gpio_mode_t mode);
esp_err_t gpio_set_level(gpio_num_t pin, uint32_t level);
int gpio_get_level(gpio_num_t pin);
esp_err_t gpio_set_pull_mode(gpio_num_t pin, gpio_pull_mode_t mode);
esp_err_t gpio_pullup_en(gpio_num_t pin);
esp_err_t gpio_pullup_dis(gpio_num_t pin);
esp_err_t gpio_pulldown_en(gpio_num_t pin);
esp_err_t gpio_pulldown_dis(gpio_num_t pin);
esp_err_t gpio_install_isr_service(int flags);
void gpio_uninstall_isr_service();
esp_err_t gpio_set_intr_type(gpio_num_t pin, gpio_int_type_t type);
esp_err_t gpio_isr_handler_add(gpio_num_t pin, void (*fn)(void*), void* arg);
esp_err_t gpio_isr_handler_remove(gpio_num_t pin);
esp_err_t gpio_intr_enable(gpio_num_t pin);
esp_err_t gpio_intr_disable(gpio_num_t pin);
void attachInterruptArg(uint8_t pin, void (*fn)(void*), void* arg, int mode);
esp_err_t gpio_hold_en(gpio_num_t pin);
esp_err_t gpio_hold_dis(gpio_num_t pin);
void gpio_deep_sleep_hold_en();
void gpio_deep_sleep_hold_dis();
bool rtc_gpio_is_valid_gpio(gpio_num_t pin);
esp_err_t rtc_gpio_init(gpio_num_t pin);
esp_err_t rtc_gpio_deinit(gpio_num_t pin);
esp_err_t rtc_gpio_pullup_en(gpio_num_t pin);
esp_err_t rtc_gpio_pullup_dis(gpio_num_t pin);
esp_err_t rtc_gpio_pulldown_en(gpio_num_t pin);
esp_err_t rtc_gpio_pulldown_dis(gpio_num_t pin);
esp_err_t rtc_gpio_set_direction(gpio_num_t pin, int mode);
esp_err_t rtc_gpio_set_level(gpio_num_t pin, uint32_t level);
uint32_t rtc_gpio_get_level(gpio_num_t pin);
esp_err_t rtc_gpio_hold_en(gpio_num_t pin);
esp_err_t rtc_gpio_hold_dis(gpio_num_t pin);
)h"},

    // ---- Sleep, and why the board has started
    {"esp_sleep.h", kHere, R"py(
import _esp, _gpio
_plan = {}
def esp_sleep_enable_timer_wakeup(us):
    _plan["time"] = us / 1000000
    return 0
def esp_sleep_enable_ext0_wakeup(pin, level):
    if pin not in _gpio.AWAKE or level not in (0, 1): return 0x102
    _plan["pin"] = (pin, level)
    return 0
def esp_sleep_enable_ext1_wakeup(mask, mode):
    if mask <= 0 or mask >> 40 or mode not in (0, 1): return 0x102
    for pin in range(40):
        if mask >> pin & 1 and pin not in _gpio.AWAKE: return 0x102
    _plan["pins"] = (mask, mode)
    return 0
def esp_sleep_disable_wakeup_source(source):
    for k, name in ((2, "pin"), (3, "pins"), (4, "time")):
        if source == k or source == 1: _plan.pop(name, None)
    return 0
def esp_sleep_pd_config(domain, option): return 0
def _how():
    pin, level = _plan.get("pin", (-1, 1))
    pins, any = _plan.get("pins", (0, 0))
    return (_plan.get("time", -1), pin, level, pins, any) + _gpio.asleep()
def esp_deep_sleep_start(): _esp.sleep(*_how())
def esp_deep_sleep(us):
    _plan["time"] = us / 1000000
    esp_deep_sleep_start()
def esp_light_sleep_start():
    if not _plan: return 0x103
    _esp.rest(*_how()[:5])
    return 0
def esp_sleep_get_wakeup_cause(): return _esp.origin()[1]
def esp_sleep_get_wakeup_causes(): return 1 << _esp.origin()[1]
def esp_sleep_get_ext1_wakeup_status():
    o = _esp.origin()
    return o[2] if o[1] == 3 else 0
def esp_reset_reason():
    cause = _esp.origin()[0]
    return cause if cause else 3
def rtc_get_reset_reason(core):  # as the chip itself counts them
    cause = _esp.origin()[0]
    if cause == 1: return 14 if core else 1
    if cause == 8: return 14 if core else 5
    if cause == 9: return 14 if core else 15
    return 12
)py", R"h(
#include <esp_err.h>
#include <driver/gpio.h>
enum esp_sleep_source_t { ESP_SLEEP_WAKEUP_UNDEFINED, ESP_SLEEP_WAKEUP_ALL, ESP_SLEEP_WAKEUP_EXT0, ESP_SLEEP_WAKEUP_EXT1, ESP_SLEEP_WAKEUP_TIMER, ESP_SLEEP_WAKEUP_TOUCHPAD, ESP_SLEEP_WAKEUP_ULP,
  ESP_SLEEP_WAKEUP_GPIO, ESP_SLEEP_WAKEUP_UART, ESP_SLEEP_WAKEUP_WIFI, ESP_SLEEP_WAKEUP_COCPU, ESP_SLEEP_WAKEUP_COCPU_TRAP_TRIG, ESP_SLEEP_WAKEUP_BT };
typedef int esp_sleep_wakeup_cause_t;
enum esp_sleep_ext1_wakeup_mode_t { ESP_EXT1_WAKEUP_ALL_LOW, ESP_EXT1_WAKEUP_ANY_HIGH };
enum esp_sleep_pd_domain_t { ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_DOMAIN_RTC_SLOW_MEM, ESP_PD_DOMAIN_RTC_FAST_MEM, ESP_PD_DOMAIN_XTAL, ESP_PD_DOMAIN_RTC8M, ESP_PD_DOMAIN_VDDSDIO, ESP_PD_DOMAIN_MAX };
enum esp_sleep_pd_option_t { ESP_PD_OPTION_OFF, ESP_PD_OPTION_ON, ESP_PD_OPTION_AUTO };
enum esp_reset_reason_t { ESP_RST_UNKNOWN, ESP_RST_POWERON, ESP_RST_EXT, ESP_RST_SW, ESP_RST_PANIC, ESP_RST_INT_WDT, ESP_RST_TASK_WDT, ESP_RST_WDT, ESP_RST_DEEPSLEEP, ESP_RST_BROWNOUT, ESP_RST_SDIO };
enum RESET_REASON { NO_MEAN = 0, POWERON_RESET = 1, SW_RESET = 3, OWDT_RESET = 4, DEEPSLEEP_RESET = 5, SDIO_RESET = 6, TG0WDT_SYS_RESET = 7, TG1WDT_SYS_RESET = 8, RTCWDT_SYS_RESET = 9,
  INTRUSION_RESET = 10, TGWDT_CPU_RESET = 11, SW_CPU_RESET = 12, RTCWDT_CPU_RESET = 13, EXT_CPU_RESET = 14, RTCWDT_BROWN_OUT_RESET = 15, RTCWDT_RTC_RESET = 16 };
esp_err_t esp_sleep_enable_timer_wakeup(uint64_t us);
esp_err_t esp_sleep_enable_ext0_wakeup(gpio_num_t pin, int level);
esp_err_t esp_sleep_enable_ext1_wakeup(uint64_t mask, esp_sleep_ext1_wakeup_mode_t mode);
esp_err_t esp_sleep_disable_wakeup_source(esp_sleep_source_t source);
esp_err_t esp_sleep_pd_config(esp_sleep_pd_domain_t domain, esp_sleep_pd_option_t option);
void esp_deep_sleep_start();
void esp_deep_sleep(uint64_t us);
esp_err_t esp_light_sleep_start();
esp_sleep_wakeup_cause_t esp_sleep_get_wakeup_cause();
uint32_t esp_sleep_get_wakeup_causes();
uint64_t esp_sleep_get_ext1_wakeup_status();
esp_reset_reason_t esp_reset_reason();
RESET_REASON rtc_get_reset_reason(int core);
)h"},

    // ---- The watchdog of the tasks: whoever is on its list has to report in time
    {"esp_task_wdt.h", kHere, R"py(
import _esp, _tasks, _thread
from _machine import Timer
_dogs, _now = {}, [5000, True, True]  # ms, does it start the board again, does it run
def esp_task_wdt_init(how, panic=None):
    if panic is None:
        if _now[2]: return 0x103  # (it runs from the start: esp_task_wdt_deinit() comes first)
        return esp_task_wdt_reconfigure(how)
    _now[:] = [how * 1000, bool(panic), True]
    return 0
def esp_task_wdt_reconfigure(how):
    _now[:] = [how.timeout_ms, bool(how.trigger_panic), True]
    for n in list(_dogs): _start(n)
    return 0
def esp_task_wdt_deinit():
    if _dogs: return 0x103
    _now[2] = False
    return 0
def _start(n):
    _stop(n)
    if _now[1]: _dogs[n] = _esp.guard(None, _now[0] / 1000)
    else:
        _dogs[n] = Timer()
        _dogs[n].init(period=_now[0], callback=lambda t: print("task_wdt: Task watchdog got triggered. A task has not reset it in time: number", n))
def _stop(n):
    dog = _dogs.pop(n, None)
    if dog is None: return
    if isinstance(dog, Timer): dog.deinit()
    else: _esp.guard(dog, -1)
def esp_task_wdt_add(task):
    if not _now[2]: return 0x103
    n = task or _thread.get_ident()
    if n in _dogs: return 0x102
    _start(n)
    return 0
def esp_task_wdt_reset():
    n = _thread.get_ident()
    if n not in _dogs: return 0x105
    dog = _dogs[n]
    if isinstance(dog, Timer): _start(n)
    else: _esp.guard(dog, _now[0] / 1000)
    return 0
def esp_task_wdt_delete(task):
    n = task or _thread.get_ident()
    if n not in _dogs: return 0x102
    _stop(n)
    return 0
def esp_task_wdt_status(task): return 0 if (task or _thread.get_ident()) in _dogs else 0x105
)py", R"h(
#include <esp_err.h>
#include <Esp.h>
struct esp_task_wdt_config_t {
  uint32_t timeout_ms;
  uint32_t idle_core_mask;
  bool trigger_panic;
};
esp_err_t esp_task_wdt_init(const esp_task_wdt_config_t* config);
esp_err_t esp_task_wdt_init(uint32_t seconds, bool panic);
esp_err_t esp_task_wdt_reconfigure(const esp_task_wdt_config_t* config);
esp_err_t esp_task_wdt_deinit();
esp_err_t esp_task_wdt_add(TaskHandle_t task);
esp_err_t esp_task_wdt_reset();
esp_err_t esp_task_wdt_delete(TaskHandle_t task);
esp_err_t esp_task_wdt_status(TaskHandle_t task);
)h"},

    // ---- PWM that changes by itself, a light on one pin, the processor's speed
    {"esp32-hal-ledc.h", kHere, R"py(
import _esp
def ledcFade(pin, first, last, ms): return _esp.fade(pin, first, last, ms)
def ledcFadeWithInterrupt(pin, first, last, ms, fn): return _esp.fade(pin, first, last, ms, fn)
def ledcFadeWithInterruptArg(pin, first, last, ms, fn, arg): return _esp.fade(pin, first, last, ms, fn, arg)
)py", R"h(
bool ledcFade(uint8_t pin, uint32_t start, uint32_t target, int ms);
bool ledcFadeWithInterrupt(uint8_t pin, uint32_t start, uint32_t target, int ms, void (*fn)());
bool ledcFadeWithInterruptArg(uint8_t pin, uint32_t start, uint32_t target, int ms, void (*fn)(void*), void* arg);
)h"},
    {"esp32-hal-rgb-led.h", kHere, R"py(
import _wires
def rgbLedWrite(pin, r, g, b): _wires.lights(pin, bytes((g, r, b)), 400, 850, 800, 450)
neopixelWrite = rgbLedWrite
)py", R"h(
void rgbLedWrite(uint8_t pin, uint8_t red, uint8_t green, uint8_t blue);
void neopixelWrite(uint8_t pin, uint8_t red, uint8_t green, uint8_t blue);
)h"},
    {"esp32-hal-cpu.h", kHere, R"py(
import _esp
def getCpuFrequencyMhz(): return _esp.speed()
def setCpuFrequencyMhz(mhz):
    if mhz not in (240, 160, 80, 40, 20, 10): return False
    _esp.speed(mhz)
    return True
def getXtalFrequencyMhz(): return 40
def getApbFrequency(): return min(80, _esp.speed()) * 1000000
)py", R"h(
bool setCpuFrequencyMhz(uint32_t mhz);
uint32_t getCpuFrequencyMhz();
uint32_t getXtalFrequencyMhz();
uint32_t getApbFrequency();
)h"},

    // ---- What the chip tells about itself
    {"esp_chip_info.h", kHere, R"py(
import random
def esp_chip_info(o): o.model, o.features, o.revision, o.cores = 1, 50, 301, 2
def esp_get_free_heap_size(): return 291000
def esp_get_minimum_free_heap_size(): return 285000
def esp_get_idf_version(): return "v5.1.4"
def esp_fill_random(to, n): to[0:n] = bytes([random.getrandbits(8) for k in range(n)])
def nvs_flash_init(): return 0
def nvs_flash_erase(): return 0
def esp_flash_get_size(chip, to):
    to[0] = 4194304
    return 0
def spi_flash_get_chip_size(): return 4194304
)py", R"h(
#include <esp_err.h>
enum esp_chip_model_t { CHIP_ESP32 = 1, CHIP_ESP32S2 = 2, CHIP_ESP32C3 = 5, CHIP_ESP32S3 = 9, CHIP_ESP32C6 = 13, CHIP_ESP32H2 = 16 };
#define CHIP_FEATURE_EMB_FLASH 1
#define CHIP_FEATURE_WIFI_BGN 2
#define CHIP_FEATURE_BLE 16
#define CHIP_FEATURE_BT 32
#define ESP_ERR_NVS_NO_FREE_PAGES 0x110d
#define ESP_ERR_NVS_NEW_VERSION_FOUND 0x1110
struct esp_chip_info_t {
  esp_chip_model_t model;
  uint32_t features;
  uint16_t revision;
  uint8_t cores;
};
void esp_chip_info(esp_chip_info_t* info);
uint32_t esp_get_free_heap_size();
uint32_t esp_get_minimum_free_heap_size();
const char* esp_get_idf_version();
void esp_fill_random(void* buffer, size_t len);
esp_err_t nvs_flash_init();
esp_err_t nvs_flash_erase();
esp_err_t esp_flash_get_size(void* chip, uint32_t* size);
size_t spi_flash_get_chip_size();
)h"},

    // ---- Sums over a text or over bytes
    {"HashBuilder.h", kHere, R"py(
import hashlib
from binascii import unhexlify
class HashBuilder:
    KIND = "md5"
    def __init__(self): self.begin()
    def begin(self): self._h, self._r = hashlib.new(self.KIND), b""
    def add(self, x, n=None): self._h.update(x.encode() if isinstance(x, str) else bytes(x) if n is None else bytes(x[0:n]))
    def addHexString(self, x): self._h.update(unhexlify(x))
    def addStream(self, s, most):
        while most > 0:
            b = s.read()
            if b < 0: break
            self._h.update(bytes((b,)))
            most -= 1
        return True
    def calculate(self): self._r = self._h.digest()
    def getBytes(self, to): to[0:len(self._r)] = list(self._r)
    def getChars(self, to):
        s = self.toString()
        to[0:len(s) + 1] = list(s.encode()) + [0]
    def toString(self): return self._r.hex()
class MD5Builder(HashBuilder): pass
class SHA1Builder(HashBuilder): KIND = "sha1"
class SHA2Builder(HashBuilder):
    def __init__(self, size=32):
        self.KIND = "sha%d" % (size * 8)
        self.begin()
class HEXBuilder:
    @staticmethod
    def hex2bytes(to, most, text):
        b = unhexlify(text)[0:most]
        to[0:len(b)] = list(b)
        return len(b)
    @staticmethod
    def bytes2hex(b, n): return bytes(b[0:n]).hex()
)py", R"h(
#include <Stream.h>
class HashBuilder {
public:
  void begin();
  void add(const uint8_t* data, size_t len);
  void add(const char* data);
  void addHexString(const char* data);
  bool addStream(Stream& stream, size_t maxLen);
  void calculate();
  void getBytes(uint8_t* output);
  void getChars(char* output);
  String toString();
};
class MD5Builder : public HashBuilder {
public:
  MD5Builder();
};
class SHA1Builder : public HashBuilder {
public:
  SHA1Builder();
};
class SHA2Builder : public HashBuilder {
public:
  SHA2Builder(size_t size = 32);
};
class HEXBuilder {
public:
  static size_t hex2bytes(uint8_t* out, size_t maxlen, const char* in);
  static String bytes2hex(const uint8_t* in, size_t len);
};
)h"},
    {"mbedtls/md.h", kHere, R"py(
import hashlib, hmac
from binascii import b2a_base64, a2b_base64
_KINDS = {1: "md5", 2: "sha1", 3: "sha224", 4: "sha256", 5: "sha384", 6: "sha512"}
def mbedtls_md_info_from_type(kind): return kind
def mbedtls_md_get_size(kind): return hashlib.new(_KINDS[kind]).digest_size
def _put(to, b):
    to[0:len(b)] = list(b)
    return 0
def mbedtls_md_init(c): c.h = None
def mbedtls_md_setup(c, kind, keyed):
    c.kind = _KINDS[kind]
    return 0
def mbedtls_md_starts(c):
    c.h = hashlib.new(c.kind)
    return 0
def mbedtls_md_update(c, b, n):
    c.h.update(bytes(b[0:n]))
    return 0
def mbedtls_md_finish(c, to): return _put(to, c.h.digest())
def mbedtls_md_free(c): c.h = None
def mbedtls_md_hmac_starts(c, key, n):
    c.h = hmac.new(bytes(key[0:n]), b"", c.kind)
    return 0
mbedtls_md_hmac_update, mbedtls_md_hmac_finish = mbedtls_md_update, mbedtls_md_finish
def mbedtls_md(kind, b, n, to): return _put(to, hashlib.new(_KINDS[kind], bytes(b[0:n])).digest())
def mbedtls_md_hmac(kind, key, k, b, n, to): return _put(to, hmac.new(bytes(key[0:k]), bytes(b[0:n]), _KINDS[kind]).digest())
class mbedtls_md_context_t:
    def __init__(self): self.h = None
class mbedtls_sha256_context(mbedtls_md_context_t): pass
def mbedtls_sha256_init(c): c.h = None
def mbedtls_sha256_starts(c, short):
    c.h = hashlib.new("sha224" if short else "sha256")
    return 0
mbedtls_sha256_update, mbedtls_sha256_finish, mbedtls_sha256_free = mbedtls_md_update, mbedtls_md_finish, mbedtls_md_free
def mbedtls_sha256(b, n, to, short): return _put(to, hashlib.new("sha224" if short else "sha256", bytes(b[0:n])).digest())
def mbedtls_base64_encode(to, room, size, b, n):
    s = b2a_base64(bytes(b[0:n]))[:-1]
    size[0] = len(s) if len(s) < room else len(s) + 1
    if len(s) >= room: return -0x2A
    return _put(to, s + b"\0")
def mbedtls_base64_decode(to, room, size, b, n):
    try: s = a2b_base64(bytes(b[0:n]))
    except ValueError: return -0x2C
    size[0] = len(s)
    return -0x2A if len(s) > room else _put(to, s)
class base64:
    @staticmethod
    def encode(b, n=None): return b2a_base64(b.encode() if isinstance(b, str) else bytes(b[0:n]))[:-1].decode()
)py", R"h(
enum mbedtls_md_type_t { MBEDTLS_MD_NONE, MBEDTLS_MD_MD5, MBEDTLS_MD_SHA1, MBEDTLS_MD_SHA224, MBEDTLS_MD_SHA256, MBEDTLS_MD_SHA384, MBEDTLS_MD_SHA512 };
typedef int mbedtls_md_info_t;
class mbedtls_md_context_t {
public:
  mbedtls_md_context_t();
};
class mbedtls_sha256_context {
public:
  mbedtls_sha256_context();
};
int mbedtls_md_info_from_type(mbedtls_md_type_t type);
uint8_t mbedtls_md_get_size(int info);
void mbedtls_md_init(mbedtls_md_context_t* ctx);
int mbedtls_md_setup(mbedtls_md_context_t* ctx, int info, int hmac);
int mbedtls_md_starts(mbedtls_md_context_t* ctx);
int mbedtls_md_update(mbedtls_md_context_t* ctx, const uint8_t* input, size_t len);
int mbedtls_md_finish(mbedtls_md_context_t* ctx, uint8_t* output);
void mbedtls_md_free(mbedtls_md_context_t* ctx);
int mbedtls_md_hmac_starts(mbedtls_md_context_t* ctx, const uint8_t* key, size_t len);
int mbedtls_md_hmac_update(mbedtls_md_context_t* ctx, const uint8_t* input, size_t len);
int mbedtls_md_hmac_finish(mbedtls_md_context_t* ctx, uint8_t* output);
int mbedtls_md(int info, const uint8_t* input, size_t len, uint8_t* output);
int mbedtls_md_hmac(int info, const uint8_t* key, size_t keylen, const uint8_t* input, size_t len, uint8_t* output);
void mbedtls_sha256_init(mbedtls_sha256_context* ctx);
int mbedtls_sha256_starts(mbedtls_sha256_context* ctx, int is224);
int mbedtls_sha256_update(mbedtls_sha256_context* ctx, const uint8_t* input, size_t len);
int mbedtls_sha256_finish(mbedtls_sha256_context* ctx, uint8_t* output);
void mbedtls_sha256_free(mbedtls_sha256_context* ctx);
int mbedtls_sha256(const uint8_t* input, size_t len, uint8_t* output, int is224);
int mbedtls_base64_encode(uint8_t* dst, size_t dlen, size_t* olen, const uint8_t* src, size_t slen);
int mbedtls_base64_decode(uint8_t* dst, size_t dlen, size_t* olen, const uint8_t* src, size_t slen);
class base64 {
public:
  static String encode(const uint8_t* data, size_t len);
  static String encode(const char* text);
};
)h"},
};

}  // namespace

const std::vector<Book>& espBooks() { return kBooks; }

}  // namespace ckt
