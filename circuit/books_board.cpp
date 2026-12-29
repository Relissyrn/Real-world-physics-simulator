// =============================================================================
//  circuit/books_board.cpp  -  what a sketch finds in its board itself
// =============================================================================
//  The ESP32's second core with FreeRTOS's tasks, its hardware timers and its object
//  ESP, the object rp2040 of a Raspberry Pi Pico, and the libraries that call a
//  function again and again: Ticker, TimerOne and MsTimer2. The first two come by
//  themselves as soon as a sketch uses one of their words (Reader::read in sketch.cpp).
// =============================================================================
#include "machine.hpp"

namespace ckt {

namespace {

constexpr int           kHere = Book::Sketch;
const std::vector<Book> kBooks = {
    {"Esp.h", kHere, R"py(
import _esp, _tasks, _thread, _wires, time
from _machine import Timer
# ---- Tasks: each is a program of its own beside the others
names = {1: "loopTask"}
def begin(task, name, param):
    task(param)
    raise RuntimeError("the task '" + name + "' has come to its end without vTaskDelete(NULL): a real board would start again here")
def xTaskCreatePinnedToCore(task, name, stack, param, priority, handle, core):
    number = _tasks.start(begin, (task, name, param), core, priority)
    if not number:
        return -1
    names[number] = name
    if handle is not None:
        handle[0] = number
    return 1
def xTaskCreate(task, name, stack, param, priority, handle):
    return xTaskCreatePinnedToCore(task, name, stack, param, priority, handle, 2)
def _of(handle):
    return handle if handle else _thread.get_ident()
def vTaskDelete(handle):
    _tasks.task(_of(handle), _tasks.END)
def vTaskSuspend(handle):
    _tasks.task(_of(handle), _tasks.STOP)
def vTaskResume(handle):
    _tasks.task(handle, _tasks.GO)
def xTaskResumeFromISR(handle):
    return _tasks.task(handle, _tasks.GO)
def vTaskPrioritySet(handle, priority):
    _tasks.task(_of(handle), _tasks.URGE, priority)
def uxTaskPriorityGet(handle):
    return _tasks.task(_of(handle), _tasks.PRIORITY)
def eTaskGetState(handle):
    return _tasks.task(handle, _tasks.STATE)
def uxTaskGetNumberOfTasks():
    return _tasks.task(0, _tasks.HOW_MANY) + 6
def pcTaskGetName(handle):
    return names.get(_of(handle), "a task")
pcTaskGetTaskName = pcTaskGetName
def xTaskGetHandle(name):
    for number in names:
        if names[number] == name and _tasks.task(number, _tasks.STATE) != 4:
            return number
    return 0
def xTaskGetCurrentTaskHandle():
    return _thread.get_ident()
def xTaskGetCoreID(handle):
    return _tasks.task(_of(handle), _tasks.CORE)
def vTaskDelay(ticks):
    _tasks.nap(ticks)
def xTaskDelayUntil(last, ticks):
    last[0] += ticks
    left = last[0] - time.ticks_ms()
    if left > 0:
        _tasks.nap(left)
        return 1
    return 0
def vTaskDelayUntil(last, ticks):
    xTaskDelayUntil(last, ticks)
def xTaskGetTickCount():
    return time.ticks_ms()
xTaskGetTickCountFromISR = xTaskGetTickCount
def uxTaskGetStackHighWaterMark(handle):
    return 1500
def getArduinoLoopTaskStackSize():
    return 8192
def digitalPinToAnalogChannel(pin):
    return {36: 0, 37: 1, 38: 2, 39: 3, 32: 4, 33: 5, 34: 6, 35: 7, 4: 10, 0: 11, 2: 12, 15: 13, 13: 14, 12: 15, 14: 16, 27: 17, 25: 18, 26: 19}.get(pin, -1)
def xPortGetCoreID():
    return _tasks.task(_thread.get_ident(), _tasks.CORE)
def vPortYield():
    _tasks.give_way()
def vPortEnterCritical():
    _tasks.enter()
def vPortExitCritical():
    _tasks.leave()
def esp_timer_get_time():
    return time.ticks_us()
# ---- Hardware timers
class hw_timer_t:
    def __init__(self, hertz=1000000):
        self.hertz, self.timer = hertz, Timer()
        self.fn, self.ticks, self.again = None, 0, False
        self.since = time.ticks_us()
    def start(self):
        if self.fn is not None and self.ticks > 0:
            self.timer.init(period=max(1000 * self.ticks / self.hertz, 0.002), mode=1 if self.again else 0, callback=self.fn)
def timerBegin(a, divider=None, up=True):
    return hw_timer_t(a if divider is None else 80000000 / divider)
def timerAttachInterrupt(t, fn, edge=True):
    t.fn = fn
def timerDetachInterrupt(t):
    t.fn = None
    t.timer.deinit()
def timerAlarm(t, ticks, again, count=0):
    t.ticks, t.again = ticks, again
    t.start()
def timerAlarmWrite(t, ticks, again):
    t.ticks, t.again = ticks, again
def timerAlarmEnable(t):
    t.start()
def timerAlarmDisable(t):
    t.timer.deinit()
def timerStart(t):
    t.start()
def timerStop(t):
    t.timer.deinit()
def timerEnd(t):
    t.timer.deinit()
def timerWrite(t, n):
    t.since = time.ticks_us() - int(n * 1000000 / t.hertz)
def timerRestart(t):
    timerWrite(t, 0)
def timerRead(t):
    return int((time.ticks_us() - t.since) * t.hertz / 1000000)
# ---- The chip
class EspClass:
    def restart(self):
        _wires.anew()
    def deepSleep(self, us):
        _esp.sleep(us / 1000000)
    def getFreeHeap(self):
        return 291000
    def getMinFreeHeap(self):
        return 285000
    def getHeapSize(self):
        return 327680
    def getCpuFreqMHz(self):
        return _esp.speed()
    def getChipCores(self):
        return 2
    def getChipRevision(self):
        return 301
    def getChipModel(self):
        return "ESP32-D0WD-V3"
    def getSdkVersion(self):
        return "v5.1"
    def getFlashChipSize(self):
        return 4194304
    def getPsramSize(self):
        return _wires.extra()
    def getFreePsram(self):
        return max(0, _wires.extra() - 36000)
    def getMinFreePsram(self):
        return self.getFreePsram()
    def getMaxAllocPsram(self):
        return max(0, _wires.extra() - 98000)
    def getMaxAllocHeap(self):
        return 110580
    def getSketchSize(self):
        return 290000
    def getEfuseMac(self):
        import _net
        if _net.there():
            return sum([b << 8 * k for k, b in enumerate(_net.mac())])
        return 0x24A16057B4E0
    def getCycleCount(self):
        return time.ticks_us() * _esp.speed() & 0xffffffff
ESP = EspClass()
def esp_restart():
    _wires.anew()
def psramFound():
    return _wires.extra() > 0
def psramInit():
    return _wires.extra() > 0
def heap_caps_get_free_size(caps):
    return ESP.getFreePsram() if caps & 1024 else 291000
def heap_caps_get_largest_free_block(caps):
    return ESP.getMaxAllocPsram() if caps & 1024 else 110580
def temperatureRead():
    return 53.33
def touchRead(pin):
    raise NotImplementedError("the ESP32's pads that feel a finger are not simulated: a push button does the same")
)py", R"h(
#include <esp_err.h>
#define MALLOC_CAP_EXEC 1
#define MALLOC_CAP_32BIT 2
#define MALLOC_CAP_8BIT 4
#define MALLOC_CAP_DMA 8
#define MALLOC_CAP_SPIRAM 1024
#define MALLOC_CAP_INTERNAL 2048
#define MALLOC_CAP_DEFAULT 4096
#define log_e(...) do {} while (0)
#define log_w(...) do {} while (0)
#define log_i(...) do {} while (0)
#define log_d(...) do {} while (0)
#define log_v(...) do {} while (0)
#define ESP_LOGE(tag, ...) do {} while (0)
#define ESP_LOGW(tag, ...) do {} while (0)
#define ESP_LOGI(tag, ...) do {} while (0)
#define ESP_LOGD(tag, ...) do {} while (0)
#define ESP_LOGV(tag, ...) do {} while (0)
#define portTICK_PERIOD_MS 1
#define portTICK_RATE_MS 1
#define pdMS_TO_TICKS(ms) (ms)
#define portMAX_DELAY 4294967295UL
#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define pdFAIL 0
#define tskNO_AFFINITY 2147483647
#define tskIDLE_PRIORITY 0
#define configMAX_PRIORITIES 25
#define CONFIG_ARDUINO_RUNNING_CORE 1
#define ARDUINO_RUNNING_CORE 1
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(m) vPortEnterCritical()
#define portEXIT_CRITICAL(m) vPortExitCritical()
#define portENTER_CRITICAL_ISR(m) vPortEnterCritical()
#define portEXIT_CRITICAL_ISR(m) vPortExitCritical()
#define portENTER_CRITICAL_SAFE(m) vPortEnterCritical()
#define portEXIT_CRITICAL_SAFE(m) vPortExitCritical()
#define taskENTER_CRITICAL(m) vPortEnterCritical()
#define taskEXIT_CRITICAL(m) vPortExitCritical()
#define taskENTER_CRITICAL_ISR(m) vPortEnterCritical()
#define taskEXIT_CRITICAL_ISR(m) vPortExitCritical()
#define spinlock_initialize(m) do {} while (0)
#define portMUX_INITIALIZE(m) do {} while (0)
#define taskYIELD() vPortYield()
#define portYIELD() vPortYield()
#define portYIELD_FROM_ISR(...) do {} while (0)
#define portEND_SWITCHING_ISR(...) do {} while (0)
#define errCOULD_NOT_ALLOCATE_REQUIRED_MEMORY -1
#define configTICK_RATE_HZ 1000
#define portNUM_PROCESSORS 2
#define configNUM_CORES 2
#define SOC_CPU_CORES_NUM 2
#define configMINIMAL_STACK_SIZE 768
#define SET_LOOP_TASK_STACK_SIZE(n) enum { kStackOfLoop = 0 }
enum eTaskState { eRunning, eReady, eBlocked, eSuspended, eDeleted, eInvalid };
typedef int portMUX_TYPE;
typedef int BaseType_t;
typedef unsigned int UBaseType_t;
typedef uint32_t TickType_t;
typedef uint32_t TaskHandle_t;
BaseType_t xTaskCreatePinnedToCore(void (*task)(void*), const char* name, uint32_t stack, void* param, uint32_t priority, TaskHandle_t* handle, int core);
BaseType_t xTaskCreate(void (*task)(void*), const char* name, uint32_t stack, void* param, uint32_t priority, TaskHandle_t* handle);
typedef void (*TaskFunction_t)(void*);
void vTaskDelete(TaskHandle_t handle);
void vTaskSuspend(TaskHandle_t handle);
void vTaskResume(TaskHandle_t handle);
BaseType_t xTaskResumeFromISR(TaskHandle_t handle);
void vTaskPrioritySet(TaskHandle_t handle, UBaseType_t priority);
UBaseType_t uxTaskPriorityGet(TaskHandle_t handle);
eTaskState eTaskGetState(TaskHandle_t handle);
UBaseType_t uxTaskGetNumberOfTasks();
const char* pcTaskGetName(TaskHandle_t handle);
const char* pcTaskGetTaskName(TaskHandle_t handle);
TaskHandle_t xTaskGetHandle(const char* name);
TaskHandle_t xTaskGetCurrentTaskHandle();
BaseType_t xTaskGetCoreID(TaskHandle_t handle);
void vTaskDelay(TickType_t ticks);
void vTaskDelayUntil(TickType_t* last, TickType_t ticks);
BaseType_t xTaskDelayUntil(TickType_t* last, TickType_t ticks);
TickType_t xTaskGetTickCount();
TickType_t xTaskGetTickCountFromISR();
void vPortYield();
void vPortEnterCritical();
void vPortExitCritical();
UBaseType_t uxTaskGetStackHighWaterMark(TaskHandle_t handle);
size_t getArduinoLoopTaskStackSize();
int8_t digitalPinToAnalogChannel(uint8_t pin);
int xPortGetCoreID();
int64_t esp_timer_get_time();
class hw_timer_t {
private:
  int id();
};
hw_timer_t* timerBegin(uint32_t frequency);
hw_timer_t* timerBegin(uint8_t number, uint16_t divider, bool up);
void timerAttachInterrupt(hw_timer_t* timer, void (*fn)());
void timerAttachInterrupt(hw_timer_t* timer, void (*fn)(), bool edge);
void timerDetachInterrupt(hw_timer_t* timer);
void timerAlarm(hw_timer_t* timer, uint64_t ticks, bool again, uint64_t count = 0);
void timerAlarmWrite(hw_timer_t* timer, uint64_t ticks, bool again);
void timerAlarmEnable(hw_timer_t* timer);
void timerAlarmDisable(hw_timer_t* timer);
void timerStart(hw_timer_t* timer);
void timerStop(hw_timer_t* timer);
void timerEnd(hw_timer_t* timer);
void timerWrite(hw_timer_t* timer, uint64_t ticks);
void timerRestart(hw_timer_t* timer);
uint64_t timerRead(hw_timer_t* timer);
class EspClass {
public:
  void restart();
  void deepSleep(uint64_t us);
  uint32_t getFreeHeap();
  uint32_t getMinFreeHeap();
  uint32_t getHeapSize();
  uint32_t getCpuFreqMHz();
  uint8_t getChipCores();
  uint16_t getChipRevision();
  const char* getChipModel();
  const char* getSdkVersion();
  uint32_t getFlashChipSize();
  uint32_t getSketchSize();
  uint32_t getPsramSize();
  uint32_t getFreePsram();
  uint32_t getMinFreePsram();
  uint32_t getMaxAllocPsram();
  uint32_t getMaxAllocHeap();
  uint64_t getEfuseMac();
  uint32_t getCycleCount();
};
extern EspClass ESP;
void esp_restart();
bool psramFound();
bool psramInit();
size_t heap_caps_get_free_size(uint32_t caps);
size_t heap_caps_get_largest_free_block(uint32_t caps);
float temperatureRead();
uint16_t touchRead(uint8_t pin);
)h"},
    {"RP2040Support.h", kHere, R"py(
import _wires, time
from _machine import ADC
class RP2040:
    def restart(self):
        _wires.anew()
    def reboot(self):
        _wires.anew()
    def getFreeHeap(self):
        return 187000
    def getTotalHeap(self):
        return 193000
    def getUsedHeap(self):
        return 6000
    def f_cpu(self):
        return 133000000
    def cpuid(self):
        return 0
    def getCycleCount(self):
        return time.ticks_us() * 133 & 0xffffffff
    def idleOtherCore(self):
        raise NotImplementedError("one core cannot stop the other one here")
    def resumeOtherCore(self):
        pass
rp2040 = RP2040()
def analogReadTemp(vref=3.3):
    return 27.0 - (ADC(4).read_u16() / 65535 * vref - 0.706) / 0.001721
)py", R"h(
class RP2040 {
public:
  void restart();
  void reboot();
  int getFreeHeap();
  int getTotalHeap();
  int getUsedHeap();
  int f_cpu();
  int cpuid();
  uint32_t getCycleCount();
  void idleOtherCore();
  void resumeOtherCore();
};
extern RP2040 rp2040;
float analogReadTemp(float vref = 3.3f);
)h"},

    {"util/atomic.h", kHere, "", R"h(
#define ATOMIC_RESTORESTATE 0
#define ATOMIC_FORCEON 1
#define ATOMIC_BLOCK(how) for (uint8_t atomicOnce = (noInterrupts(), 1); atomicOnce; atomicOnce = (interrupts(), 0))
)h"},

    // ---- Again and again
    {"Ticker.h", kHere, R"py(
from _machine import Timer
class Ticker:
    def __init__(self):
        self.timer, self.runs = Timer(), False
    def starts(self, ms, fn, again, arg):
        self.runs = again
        self.timer.init(period=ms if ms > 0.02 else 0.02, mode=1 if again else 0, callback=(lambda: fn(*arg)) if arg else fn)
    def attach(self, s, fn, *arg):
        self.starts(s * 1000, fn, True, arg)
    def attach_ms(self, ms, fn, *arg):
        self.starts(ms, fn, True, arg)
    def attach_us(self, us, fn, *arg):
        self.starts(us / 1000, fn, True, arg)
    def once(self, s, fn, *arg):
        self.starts(s * 1000, fn, False, arg)
    def once_ms(self, ms, fn, *arg):
        self.starts(ms, fn, False, arg)
    def once_us(self, us, fn, *arg):
        self.starts(us / 1000, fn, False, arg)
    def detach(self):
        self.runs = False
        self.timer.deinit()
    def active(self):
        return self.runs
)py", R"h(
class Ticker {
public:
  Ticker();
  void attach(float seconds, void (*fn)());
  void attach(float seconds, void (*fn)(auto), auto arg);
  void attach_ms(uint32_t ms, void (*fn)());
  void attach_ms(uint32_t ms, void (*fn)(auto), auto arg);
  void attach_us(uint64_t us, void (*fn)());
  void attach_us(uint64_t us, void (*fn)(auto), auto arg);
  void once(float seconds, void (*fn)());
  void once(float seconds, void (*fn)(auto), auto arg);
  void once_ms(uint32_t ms, void (*fn)());
  void once_ms(uint32_t ms, void (*fn)(auto), auto arg);
  void once_us(uint64_t us, void (*fn)());
  void once_us(uint64_t us, void (*fn)(auto), auto arg);
  void detach();
  bool active();
};
)h"},
    {"TimerOne.h", kHere, R"py(
import _wires
from _machine import Timer
class TimerOne:
    def __init__(self):
        self.timer, self.us, self.fn, self.duty = Timer(), 1000000, None, {}
    def starts(self):
        if self.fn is not None:
            self.timer.init(period=self.us / 1000, callback=self.fn)
    def initialize(self, us=1000000):
        self.setPeriod(us)
    def setPeriod(self, us):
        self.us = max(us, 1)
        self.starts()
        for pin in self.duty:
            self.setPwmDuty(pin, self.duty[pin])
    def attachInterrupt(self, fn, us=0):
        self.fn = fn
        if us > 0:
            self.us = us
        self.starts()
    def detachInterrupt(self):
        self.fn = None
        self.timer.deinit()
    def pwm(self, pin, duty, us=0):
        if us > 0:
            self.setPeriod(us)
        self.setPwmDuty(pin, duty)
    def setPwmDuty(self, pin, duty):
        if pin != 9 and pin != 10:
            raise ValueError("Timer1 has only the pins 9 and 10")
        self.duty[pin] = duty
        _wires.pwm(pin, 1000000 / self.us, min(duty, 1023) / 1023)
    def disablePwm(self, pin):
        self.duty.pop(pin, None)
        _wires.output(pin, 0)
    def start(self):
        self.starts()
    def restart(self):
        self.starts()
    def resume(self):
        self.starts()
    def stop(self):
        self.timer.deinit()
Timer1 = TimerOne()
)py", R"h(
class TimerOne {
public:
  void initialize(unsigned long microseconds = 1000000);
  void setPeriod(unsigned long microseconds);
  void attachInterrupt(void (*isr)());
  void attachInterrupt(void (*isr)(), unsigned long microseconds);
  void detachInterrupt();
  void pwm(uint8_t pin, unsigned int duty);
  void pwm(uint8_t pin, unsigned int duty, unsigned long microseconds);
  void setPwmDuty(uint8_t pin, unsigned int duty);
  void disablePwm(uint8_t pin);
  void start();
  void restart();
  void resume();
  void stop();
};
extern TimerOne Timer1;
)h"},
    {"MsTimer2.h", kHere, R"py(
from _machine import Timer
timer = Timer()
plan = [0, None]
class MsTimer2:
    @staticmethod
    def set(ms, fn):
        plan[0], plan[1] = ms, fn
    @staticmethod
    def start():
        if plan[1] is None:
            raise RuntimeError("MsTimer2::set(milliseconds, function) must come first")
        timer.init(period=max(plan[0], 1), callback=plan[1])
    @staticmethod
    def stop():
        timer.deinit()
)py", R"h(
class MsTimer2 {
public:
  static void set(unsigned long ms, void (*fn)());
  static void start();
  static void stop();
};
)h"},
};

}  // namespace

const std::vector<Book>& boardBooks() { return kBooks; }

}  // namespace ckt
