// =============================================================================
//  circuit/books_tasks.cpp  -  FreeRTOS's words for the sketches of an ESP32
// =============================================================================
//  Queues, semaphores, mutexes, event groups, the notifications of tasks, software timers
//  and Espressif's esp_timer. It is one library here, which comes by itself as soon as a
//  sketch uses one of its words (Reader::read in sketch.cpp), whichever of the headers it
//  includes; the tasks themselves stand in Esp.h (books_board.cpp). A handle is a number.
//  What 'const void* item' leads to arrives as a copy, with its size behind it, and
//  what a queue gives back is put into a list: the translator does the rest.
// =============================================================================
#include "machine.hpp"

namespace ckt {

namespace {

const std::vector<Book> kBooks = {
    {"freertos/queue.h", Book::Sketch, R"py(
import _core, _tasks, _thread, time
posts, sizes = [None], {}                      # what the handles stand for; how many bytes an item of a queue has
def new(post):
    posts.append(post)
    return len(posts) - 1
def of(handle, what):
    if not handle or handle >= len(posts) or posts[handle] is None:
        raise RuntimeError("this " + what + " does not exist: it has to be created first (a real board would crash here)")
    return posts[handle]
def span(ticks):
    return -1 if ticks >= 0xffffffff else ticks / 1000
def tells(woken, is_so):
    if woken is not None and is_so:
        woken[0] = 1
    return 1 if is_so else 0
# ---- Queues
def xQueueCreate(length, size):
    handle = new(_tasks.queue(length))
    sizes[handle] = size
    return handle
def vQueueDelete(handle):
    of(handle, "queue")
    posts[handle] = None
def fits(handle, size):
    queue = of(handle, "queue")
    if size and sizes.get(handle, size) != size:
        raise RuntimeError("an item of this queue has " + str(sizes[handle]) + " bytes, as xQueueCreate() was told, but what stands here has " + str(size))
    return queue
def xQueueSend(handle, item, size, ticks):
    return 1 if _tasks.put(fits(handle, size), item, span(ticks), 0) else 0
xQueueSendToBack = xQueueSend
def xQueueSendToFront(handle, item, size, ticks):
    return 1 if _tasks.put(fits(handle, size), item, span(ticks), 1) else 0
def xQueueOverwrite(handle, item, size):
    return 1 if _tasks.put(fits(handle, size), item, 0, 2) else 0
def xQueueReceive(handle, item, size, ticks):
    return 1 if _tasks.take(fits(handle, size), item, span(ticks), False) else 0
def xQueuePeek(handle, item, size, ticks):
    return 1 if _tasks.take(fits(handle, size), item, span(ticks), True) else 0
def xQueueSendFromISR(handle, item, size, woken):
    return tells(woken, _tasks.put(fits(handle, size), item, 0, 0))
xQueueSendToBackFromISR = xQueueSendFromISR
def xQueueSendToFrontFromISR(handle, item, size, woken):
    return tells(woken, _tasks.put(fits(handle, size), item, 0, 1))
def xQueueOverwriteFromISR(handle, item, size, woken):
    return tells(woken, _tasks.put(fits(handle, size), item, 0, 2))
def xQueueReceiveFromISR(handle, item, size, woken):
    return tells(woken, _tasks.take(fits(handle, size), item, 0, False))
def uxQueueMessagesWaiting(handle):
    return _tasks.count(of(handle, "queue"))[0]
uxQueueMessagesWaitingFromISR = uxQueueMessagesWaiting
def uxQueueSpacesAvailable(handle):
    n = _tasks.count(of(handle, "queue"))
    return n[1] - n[0]
def xQueueIsQueueEmptyFromISR(handle):
    return 0 if _tasks.count(of(handle, "queue"))[0] else 1
def xQueueIsQueueFullFromISR(handle):
    n = _tasks.count(of(handle, "queue"))
    return 1 if n[0] == n[1] else 0
def xQueueReset(handle):
    _tasks.empty(of(handle, "queue"))
    return 1
# ---- Semaphores
def xSemaphoreCreateBinary():
    return new(_tasks.queue(1, 0))
def xSemaphoreCreateCounting(most, first):
    return new(_tasks.queue(most, first))
def xSemaphoreCreateMutex():
    return new(_tasks.queue(1, 1, 1))
def xSemaphoreCreateRecursiveMutex():
    return new(_tasks.queue(1, 1, 2))
def vSemaphoreDelete(handle):
    of(handle, "semaphore")
    posts[handle] = None
def xSemaphoreTake(handle, ticks):
    return 1 if _tasks.take(of(handle, "semaphore"), None, span(ticks), False) else 0
xSemaphoreTakeRecursive = xSemaphoreTake
def xSemaphoreGive(handle):
    return 1 if _tasks.put(of(handle, "semaphore"), None, 0, 0) else 0
xSemaphoreGiveRecursive = xSemaphoreGive
def xSemaphoreGiveFromISR(handle, woken):
    return tells(woken, _tasks.put(of(handle, "semaphore"), None, 0, 0))
def xSemaphoreTakeFromISR(handle, woken):
    return tells(woken, _tasks.take(of(handle, "semaphore"), None, 0, False))
def uxSemaphoreGetCount(handle):
    return _tasks.count(of(handle, "semaphore"))[0]
def xSemaphoreGetMutexHolder(handle):
    return _tasks.count(of(handle, "semaphore"))[2]
# ---- Groups of bits
def xEventGroupCreate():
    return new(_tasks.group())
def vEventGroupDelete(handle):
    of(handle, "event group")
    posts[handle] = None
def xEventGroupSetBits(handle, bits):
    return _tasks.bits(of(handle, "event group"), bits, 0)
def xEventGroupSetBitsFromISR(handle, bits, woken):
    _tasks.bits(of(handle, "event group"), bits, 0)
    return tells(woken, True)
def xEventGroupClearBits(handle, bits):
    group = of(handle, "event group")
    was = _tasks.bits(group, 0, 0)
    _tasks.bits(group, 0, bits)
    return was
xEventGroupClearBitsFromISR = xEventGroupClearBits
def xEventGroupGetBits(handle):
    return _tasks.bits(of(handle, "event group"), 0, 0)
xEventGroupGetBitsFromISR = xEventGroupGetBits
def xEventGroupWaitBits(handle, bits, clear, all, ticks):
    return _tasks.wait(of(handle, "event group"), bits, clear != 0, all != 0, span(ticks))
def xEventGroupSync(handle, mine, bits, ticks):
    group = of(handle, "event group")
    _tasks.bits(group, mine, 0)
    return _tasks.wait(group, bits, True, True, span(ticks))
# ---- The note that every task can be sent
notes = {}
def note(task):
    if not task:
        raise RuntimeError("this task does not exist: its handle is NULL (a real board would crash here)")
    return notes.setdefault(task, _tasks.note()) if task not in notes else notes[task]
def xTaskNotify(task, value, how):
    return 1 if _tasks.tell(note(task), value, how) else 0
def xTaskNotifyFromISR(task, value, how, woken):
    return tells(woken, _tasks.tell(note(task), value, how))
def xTaskNotifyGive(task):
    return 1 if _tasks.tell(note(task), 0, 2) else 0
def vTaskNotifyGiveFromISR(task, woken):
    tells(woken, _tasks.tell(note(task), 0, 2))
def ulTaskNotifyTake(clear, ticks):
    return _tasks.heard(note(_thread.get_ident()), clear != 0, span(ticks))
def xTaskNotifyWait(before, after, value, ticks):
    came, what = _tasks.told(note(_thread.get_ident()), before, after, span(ticks))
    if value is not None:
        value[0] = what
    return 1 if came else 0
def xTaskNotifyStateClear(task):
    return 1 if _tasks.told(note(task or _thread.get_ident()), 0, 0, 0)[0] else 0
# ---- Timers: a task calls what is due, one function after the other
class Clock:
    def __init__(self, priority):
        self.priority, self.news, self.all, self.runs = priority, _tasks.queue(1), [], False
    def plan(self, timer, at):                  # s since the board began; None: not any more
        timer.at = at
        if at is None:
            if timer in self.all:
                self.all.remove(timer)
        elif timer not in self.all:
            self.all.append(timer)
        if self.runs:
            _tasks.put(self.news, None, 0, 2)
        elif at is not None:
            self.runs = True
            _tasks.start(self.work, (), 0, self.priority)
    def work(self):
        while True:
            first = None
            for timer in self.all:
                if timer.at is not None and (first is None or timer.at < first.at):
                    first = timer
            left = -1 if first is None else first.at - time.ticks_us() / 1000000
            if first is None or left > 0.0000005:
                _tasks.take(self.news, None, left, False)
                continue
            if first.period > 0:
                first.at += first.period
            else:
                self.plan(first, None)
            first.call()
class Alarm:
    def __init__(self, name, period, fn, arg):
        self.name, self.period, self.fn, self.arg, self.at, self.every = name, period, fn, arg, None, 0
    def call(self):
        self.fn(self.arg)
class Bell(Alarm):                              # one of FreeRTOS: its function gets its handle, and it keeps something for it
    def call(self):
        if _core.takes(self.fn) == 0:
            self.fn()
        else:
            self.fn(self.handle)
fast, slow = Clock(22), Clock(1)
def xTimerCreate(name, ticks, again, keeps, fn):
    if ticks <= 0:
        raise RuntimeError("a timer needs a period of at least one tick")
    t = Bell(name, 0, fn, keeps)
    t.every, t.again = ticks / 1000, again != 0
    t.handle = new(t)
    return t.handle
def rings(t):
    t.period = t.every if t.again else 0
    slow.plan(t, time.ticks_ms() / 1000 + t.every)
    return 1
def xTimerStart(handle, ticks):
    return rings(of(handle, "timer"))
xTimerReset = xTimerStart
def xTimerStartFromISR(handle, woken):
    return rings(of(handle, "timer"))
xTimerResetFromISR = xTimerStartFromISR
def xTimerStop(handle, ticks):
    slow.plan(of(handle, "timer"), None)
    return 1
def xTimerStopFromISR(handle, woken):
    return xTimerStop(handle, 0)
def xTimerChangePeriod(handle, period, ticks):
    t = of(handle, "timer")
    t.every = period / 1000
    return rings(t)
def xTimerChangePeriodFromISR(handle, period, woken):
    return xTimerChangePeriod(handle, period, 0)
def xTimerDelete(handle, ticks):
    slow.plan(of(handle, "timer"), None)
    posts[handle] = None
    return 1
def xTimerIsTimerActive(handle):
    return 1 if of(handle, "timer").at is not None else 0
def pvTimerGetTimerID(handle):
    return of(handle, "timer").arg
def vTimerSetTimerID(handle, keeps):
    of(handle, "timer").arg = keeps
def pcTimerGetName(handle):
    return of(handle, "timer").name
pcTimerGetTimerName = pcTimerGetName
def xTimerGetPeriod(handle):
    return int(of(handle, "timer").every * 1000 + 0.5)
def xTimerGetExpiryTime(handle):
    return int((of(handle, "timer").at or 0) * 1000 + 0.5)
def vTimerSetReloadMode(handle, again):
    t = of(handle, "timer")
    t.again = again != 0
    t.period = t.every if t.again and t.at is not None else 0
# ---- esp_timer
def esp_timer_create(args, handle):
    if not args.callback:
        return 0x102
    handle[0] = new(Alarm(args.name, 0, args.callback, args.arg))
    return 0
def goes(handle, us, again):
    t = of(handle, "timer")
    if t.at is not None:
        return 0x103
    t.every, t.period = us / 1000000, max(us, 50) / 1000000 if again else 0
    fast.plan(t, (time.ticks_us() + max(us, 50 if again else 0)) / 1000000)
    return 0
def esp_timer_start_once(handle, us):
    return goes(handle, us, False)
def esp_timer_start_periodic(handle, us):
    return goes(handle, us, True)
def esp_timer_restart(handle, us):
    t = of(handle, "timer")
    if t.at is None:
        return 0x103
    again = t.period > 0
    fast.plan(t, None)
    return goes(handle, us, again)
def esp_timer_stop(handle):
    t = of(handle, "timer")
    if t.at is None:
        return 0x103
    fast.plan(t, None)
    return 0
def esp_timer_delete(handle):
    if of(handle, "timer").at is not None:
        return 0x103
    posts[handle] = None
    return 0
def esp_timer_is_active(handle):
    return of(handle, "timer").at is not None
)py", R"h(
#include <Esp.h>
#define errQUEUE_FULL 0
#define errQUEUE_EMPTY 0
#define queueSEND_TO_BACK 0
#define queueSEND_TO_FRONT 1
#define semGIVE_BLOCK_TIME 0
#define BIT(n) (1UL << (n))
#define BIT0 0x1
#define BIT1 0x2
#define BIT2 0x4
#define BIT3 0x8
#define BIT4 0x10
#define BIT5 0x20
#define BIT6 0x40
#define BIT7 0x80
#define BIT8 0x100
#define BIT9 0x200
#define BIT10 0x400
#define BIT11 0x800
#define BIT12 0x1000
#define BIT13 0x2000
#define BIT14 0x4000
#define BIT15 0x8000
#define BIT16 0x10000
#define BIT17 0x20000
#define BIT18 0x40000
#define BIT19 0x80000
#define BIT20 0x100000
#define BIT21 0x200000
#define BIT22 0x400000
#define BIT23 0x800000
typedef uint32_t QueueHandle_t;
typedef uint32_t SemaphoreHandle_t;
typedef uint32_t EventGroupHandle_t;
typedef uint32_t TimerHandle_t;
typedef uint32_t esp_timer_handle_t;
typedef uint32_t xQueueHandle;
typedef uint32_t xSemaphoreHandle;
typedef uint32_t EventBits_t;
QueueHandle_t xQueueCreate(UBaseType_t length, UBaseType_t bytes);
void vQueueDelete(QueueHandle_t queue);
BaseType_t xQueueSend(QueueHandle_t queue, const void* item, TickType_t ticks);
BaseType_t xQueueSendToBack(QueueHandle_t queue, const void* item, TickType_t ticks);
BaseType_t xQueueSendToFront(QueueHandle_t queue, const void* item, TickType_t ticks);
BaseType_t xQueueOverwrite(QueueHandle_t queue, const void* item);
BaseType_t xQueueReceive(QueueHandle_t queue, void* item, TickType_t ticks);
BaseType_t xQueuePeek(QueueHandle_t queue, void* item, TickType_t ticks);
BaseType_t xQueueSendFromISR(QueueHandle_t queue, const void* item, BaseType_t* woken);
BaseType_t xQueueSendToBackFromISR(QueueHandle_t queue, const void* item, BaseType_t* woken);
BaseType_t xQueueSendToFrontFromISR(QueueHandle_t queue, const void* item, BaseType_t* woken);
BaseType_t xQueueOverwriteFromISR(QueueHandle_t queue, const void* item, BaseType_t* woken);
BaseType_t xQueueReceiveFromISR(QueueHandle_t queue, void* item, BaseType_t* woken);
UBaseType_t uxQueueMessagesWaiting(QueueHandle_t queue);
UBaseType_t uxQueueMessagesWaitingFromISR(QueueHandle_t queue);
UBaseType_t uxQueueSpacesAvailable(QueueHandle_t queue);
BaseType_t xQueueIsQueueEmptyFromISR(QueueHandle_t queue);
BaseType_t xQueueIsQueueFullFromISR(QueueHandle_t queue);
BaseType_t xQueueReset(QueueHandle_t queue);
SemaphoreHandle_t xSemaphoreCreateBinary();
SemaphoreHandle_t xSemaphoreCreateCounting(UBaseType_t most, UBaseType_t first);
SemaphoreHandle_t xSemaphoreCreateMutex();
SemaphoreHandle_t xSemaphoreCreateRecursiveMutex();
void vSemaphoreDelete(SemaphoreHandle_t semaphore);
BaseType_t xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t ticks);
BaseType_t xSemaphoreTakeRecursive(SemaphoreHandle_t semaphore, TickType_t ticks);
BaseType_t xSemaphoreGive(SemaphoreHandle_t semaphore);
BaseType_t xSemaphoreGiveRecursive(SemaphoreHandle_t semaphore);
BaseType_t xSemaphoreGiveFromISR(SemaphoreHandle_t semaphore, BaseType_t* woken);
BaseType_t xSemaphoreTakeFromISR(SemaphoreHandle_t semaphore, BaseType_t* woken);
UBaseType_t uxSemaphoreGetCount(SemaphoreHandle_t semaphore);
TaskHandle_t xSemaphoreGetMutexHolder(SemaphoreHandle_t semaphore);
EventGroupHandle_t xEventGroupCreate();
void vEventGroupDelete(EventGroupHandle_t group);
EventBits_t xEventGroupSetBits(EventGroupHandle_t group, EventBits_t bits);
BaseType_t xEventGroupSetBitsFromISR(EventGroupHandle_t group, EventBits_t bits, BaseType_t* woken);
EventBits_t xEventGroupClearBits(EventGroupHandle_t group, EventBits_t bits);
EventBits_t xEventGroupClearBitsFromISR(EventGroupHandle_t group, EventBits_t bits);
EventBits_t xEventGroupGetBits(EventGroupHandle_t group);
EventBits_t xEventGroupGetBitsFromISR(EventGroupHandle_t group);
EventBits_t xEventGroupWaitBits(EventGroupHandle_t group, EventBits_t bits, BaseType_t clear, BaseType_t all, TickType_t ticks);
EventBits_t xEventGroupSync(EventGroupHandle_t group, EventBits_t mine, EventBits_t bits, TickType_t ticks);
enum eNotifyAction { eNoAction, eSetBits, eIncrement, eSetValueWithOverwrite, eSetValueWithoutOverwrite };
BaseType_t xTaskNotify(TaskHandle_t task, uint32_t value, eNotifyAction how);
BaseType_t xTaskNotifyFromISR(TaskHandle_t task, uint32_t value, eNotifyAction how, BaseType_t* woken);
BaseType_t xTaskNotifyGive(TaskHandle_t task);
void vTaskNotifyGiveFromISR(TaskHandle_t task, BaseType_t* woken);
uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t ticks);
BaseType_t xTaskNotifyWait(uint32_t before, uint32_t after, uint32_t* value, TickType_t ticks);
BaseType_t xTaskNotifyStateClear(TaskHandle_t task);
typedef void (*TimerCallbackFunction_t)(TimerHandle_t timer);
TimerHandle_t xTimerCreate(const char* name, TickType_t ticks, UBaseType_t again, void* keeps, TimerCallbackFunction_t fn);
BaseType_t xTimerStart(TimerHandle_t timer, TickType_t ticks);
BaseType_t xTimerReset(TimerHandle_t timer, TickType_t ticks);
BaseType_t xTimerStop(TimerHandle_t timer, TickType_t ticks);
BaseType_t xTimerChangePeriod(TimerHandle_t timer, TickType_t period, TickType_t ticks);
BaseType_t xTimerDelete(TimerHandle_t timer, TickType_t ticks);
BaseType_t xTimerStartFromISR(TimerHandle_t timer, BaseType_t* woken);
BaseType_t xTimerResetFromISR(TimerHandle_t timer, BaseType_t* woken);
BaseType_t xTimerStopFromISR(TimerHandle_t timer, BaseType_t* woken);
BaseType_t xTimerChangePeriodFromISR(TimerHandle_t timer, TickType_t period, BaseType_t* woken);
BaseType_t xTimerIsTimerActive(TimerHandle_t timer);
void* pvTimerGetTimerID(TimerHandle_t timer);
void vTimerSetTimerID(TimerHandle_t timer, void* keeps);
const char* pcTimerGetName(TimerHandle_t timer);
const char* pcTimerGetTimerName(TimerHandle_t timer);
TickType_t xTimerGetPeriod(TimerHandle_t timer);
TickType_t xTimerGetExpiryTime(TimerHandle_t timer);
void vTimerSetReloadMode(TimerHandle_t timer, UBaseType_t again);
enum esp_timer_dispatch_t { ESP_TIMER_TASK, ESP_TIMER_ISR };
typedef void (*esp_timer_cb_t)(void* arg);
struct esp_timer_create_args_t {
  esp_timer_cb_t callback;
  void* arg;
  esp_timer_dispatch_t dispatch_method;
  const char* name;
  bool skip_unhandled_events;
};
esp_err_t esp_timer_create(const esp_timer_create_args_t* args, esp_timer_handle_t* handle);
esp_err_t esp_timer_start_once(esp_timer_handle_t timer, uint64_t us);
esp_err_t esp_timer_start_periodic(esp_timer_handle_t timer, uint64_t us);
esp_err_t esp_timer_restart(esp_timer_handle_t timer, uint64_t us);
esp_err_t esp_timer_stop(esp_timer_handle_t timer);
esp_err_t esp_timer_delete(esp_timer_handle_t timer);
bool esp_timer_is_active(esp_timer_handle_t timer);
)h"},
};

}  // namespace

const std::vector<Book>& taskBooks() { return kBooks; }

}  // namespace ckt
