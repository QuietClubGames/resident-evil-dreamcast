// Dreamcast backend for the PC game's cooperative task scheduler.
// Replaces src/game/TaskScheduler.cpp only in a future shared-engine KOS build.
// The PC entry points and task order remain the same; KOS threads supply the
// missing saved stacks, and semaphores allow only one game task at a time.
// Original scheduler: 0x004200e0, yield helpers: 0x00475740..0x004757a8.
#include "../../src/Globals.h"
#include "../../src/platform/platform.h"
#include <kos.h>
#include <malloc.h>
#include <stdint.h>
#include <string.h>

enum {
    TASK_MAX = 3,
    TASK_DEAD = 0,
    TASK_SLEEPING = 1,
    TASK_START = 2,
    TASK_YIELD = 4,
    TASK_SUSPENDED = 0x40,
    TASK_ACTIVE = 0x7f,
    TASK_STACK_SIZE = 262144
};

static semaphore_t s_run[TASK_MAX];
static semaphore_t s_yielded;
static kthread_t *s_thread[TASK_MAX];
static int s_initialized;

// Each slot's stack is one block, taken the first time the slot is used and
// kept for good; every thread the slot ever runs is given that block.
// Until 26 Nov 2026 KOS allocated a fresh 256 KB stack for every thread: one
// for each door (DoorAnimTask), each status screen and options screen (slot
// 1), and one for each Task_chain of the game task while the old one was still
// allocated. REBIRTH MODE leaves a few hundred KB of heap in its heavier
// rooms, and no free piece of 256 KB in some: the room sweep stopped at
// "Failed to create Dreamcast game task" on leaving a dozen of them (a real
// door in courtyard 300 did the same, 109 KB free). Now a door or a menu
// allocates nothing.
// s_stackSize: the game task keeps the PC's 256 KB. Slot 1 (doors, the status
// and options screens, the loading message) and the unused slot 2 have 96 KB:
// measured in the emulator on 26 Nov 2026 with g_Re1DcTaskStackUsed below,
// slot 1 went 2,932 bytes deep for a door and 15,140 for the status screen
// (the game task 16,424 through a new game and a room). The room sweep's
// report prints the deepest of its whole run.
enum { TASK_SMALL_STACK = 98304 };
static const size_t s_stackSize[TASK_MAX] = { TASK_STACK_SIZE, TASK_SMALL_STACK, TASK_SMALL_STACK };
static uint8_t *s_stack[TASK_MAX];
// A thread that left by itself (Task_chain, Task_exit) is still on its stack
// until thd_exit has switched away; it is waited for (thd_join) before the
// slot's next thread takes the same block.
static kthread_t *s_leaving[TASK_MAX];

// The deepest each slot's stack has been, in bytes, since the game started.
// A stack is filled with TASK_FILL before its thread starts; the first byte
// from the bottom that is no longer TASK_FILL marks the deepest use. Measured
// when a slot's thread is replaced and whenever g_Re1DcTaskStackProbe is set
// (the emulator harness sets it; nothing in the game does).
enum { TASK_FILL = 0xA5 };
unsigned int g_Re1DcTaskStackUsed[TASK_MAX];
volatile unsigned char g_Re1DcTaskStackProbe;

static void task_measure(int id) {
    const uint8_t *stack = s_stack[id];
    if(!stack) return;
    const size_t size = s_stackSize[id];
    size_t at = 0;
    while(at + 4 <= size && *(const uint32_t *)(stack + at) == 0xA5A5A5A5u) at += 4;
    const unsigned int used = (unsigned int)(size - at);
    if(used > g_Re1DcTaskStackUsed[id]) g_Re1DcTaskStackUsed[id] = used;
    // Within 2 KB of the block's end: said plainly, rather than whatever a
    // stack run into its neighbour would do later.
    if(used + 2048 > size) plat_fatal("A Dreamcast game task's stack is full");
}

void Task_exit(void);

static void *task_entry(void *param) {
    int id = (int)(intptr_t)param;
    if(sem_wait(&s_run[id]) != 0) return NULL;
    void (*fn)(void) = (void (*)(void))g_TasksEIP[id];
    fn();
    Task_exit();
    return NULL;
}

static void task_yield(void) {
    int id = g_CurrentTaskID;
    sem_signal(&s_yielded);
    sem_wait(&s_run[id]);
}

static void task_start(int id) {
    // Task_execute can replace a sleeping slot, just as the PC discards its
    // saved stack when TASK_START is written over a suspended context.
    if(s_thread[id]) {
        thd_destroy(s_thread[id]);
        s_thread[id] = NULL;
    }
    if(s_leaving[id]) {
        thd_join(s_leaving[id], NULL);
        s_leaving[id] = NULL;
    }
    task_measure(id);
    if(!s_stack[id]) {
        s_stack[id] = (uint8_t *)memalign(32, s_stackSize[id]);
        if(!s_stack[id]) plat_fatal("No memory for a Dreamcast game task stack");
    }
    memset(s_stack[id], TASK_FILL, s_stackSize[id]);
    kthread_attr_t attr;
    memset(&attr, 0, sizeof(attr));
    attr.create_detached = false;       // joined above before its stack is used again
    attr.stack_size = s_stackSize[id];
    attr.stack_ptr = s_stack[id];
    // Zero is KOS's highest priority, not its default. Keep the game task at
    // normal priority so the persistent audio-refill worker can run.
    attr.prio = PRIO_DEFAULT;
    attr.label = "re1-game-task";
    s_thread[id] = thd_create_ex(&attr, task_entry,
                                (void *)(intptr_t)id);
    if(!s_thread[id]) plat_fatal("Failed to create Dreamcast game task");
    sem_signal(&s_run[id]);
    sem_wait(&s_yielded);
}

static void task_resume(int id) {
    if(!s_thread[id]) plat_fatal("Resuming an absent Dreamcast game task");
    const uint64_t started = timer_us_gettime64();
    sem_signal(&s_run[id]);
    sem_wait(&s_yielded);
    if(id >= 0 && id < 3)
        RE1DC_COUNT(RE1DC_COUNTER_TASK0_US + id, timer_us_gettime64() - started);
}

// The game task the scheduler is waiting on, for the stall report.
kthread_t *Re1DcRunningTaskThread(void) {
    return g_SchedulerRunningFlag ? s_thread[g_CurrentTaskID] : NULL;
}

// TaskScheduler_Update (0x004200e0). The slot walk and async callback point
// are intentionally the same as the PC source, not KOS priority scheduling.
void TaskScheduler_Update(void) {
    if(g_Re1DcTaskStackProbe) {
        for(int i = 0; i < TASK_MAX; ++i) task_measure(i);
        g_Re1DcTaskStackProbe = 0;
    }
    g_CurrentTask = g_TasksTable;
    g_CurrentTaskPtr = g_TasksTable;
    g_CurrentTaskID = 0;
    g_SchedulerRunningFlag = 1;
    TaskControlBlock *end = &g_TasksTable[TASK_MAX];
    for(;;) {
        int state = g_CurrentTask->state;
        if(state == TASK_SLEEPING) {
            g_CurrentTask->sleepCounter -= 1;
            if(g_CurrentTask->sleepCounter == 0) {
                g_CurrentTask->state = TASK_ACTIVE;
                task_resume(g_CurrentTaskID);
            }
        }
        else if(state == TASK_START) {
            task_start(g_CurrentTaskID);
        }
        else if(state == TASK_YIELD) {
            g_CurrentTask->state = TASK_ACTIVE;
            task_resume(g_CurrentTaskID);
        }
        if(g_AsyncRpcCallback == NULL) {
            ++g_CurrentTaskID;
            ++g_CurrentTask;
            if(g_CurrentTask >= end) {
                g_SchedulerRunningFlag = 0;
                return;
            }
        }
        else {
            void (*callback)(void) = (void (*)(void))g_AsyncRpcCallback;
            g_AsyncRpcCallback = NULL;
            callback();
        }
    }
}

// Task_execute (0x004201c0).
void Task_execute(int id, void *func) {
    if(id < 0 || id >= TASK_MAX || !func) return;
    g_TasksEIP[id] = func;
    g_TasksTable[id].state = TASK_START;
    g_TasksTable[id].sleepCounter = 0;
}

// Task_sleep (0x004201e0).
void Task_sleep(int frames) {
    int id = g_CurrentTaskID;
    if(id < 0 || id >= TASK_MAX) return;
    g_TasksTable[id].sleepCounter = (short)frames;
    g_TasksTable[id].state = TASK_SLEEPING;
    task_yield();
}

// Task_chain (0x00420230). A new KOS thread is created for the replacement
// function on its next scheduled update, so the old C++ stack cannot resume.
void Task_chain(void *func) {
    int id = g_CurrentTaskID;
    if(id < 0 || id >= TASK_MAX || !func) return;
    g_TasksEIP[id] = func;
    g_TasksTable[id].state = TASK_START;
    g_TasksTable[id].sleepCounter = 0;
    s_leaving[id] = s_thread[id];
    s_thread[id] = NULL;
    sem_signal(&s_yielded);
    thd_exit(NULL);
}

// Task_exit (0x00420210).
void Task_exit(void) {
    int id = g_CurrentTaskID;
    if(id < 0 || id >= TASK_MAX) thd_exit(NULL);
    g_TasksTable[id].state = TASK_DEAD;
    g_TasksTable[id].sleepCounter = 0;
    s_leaving[id] = s_thread[id];
    s_thread[id] = NULL;
    sem_signal(&s_yielded);
    thd_exit(NULL);
}

// Task_suspend (0x00420260), Task_Resume (0x00420270).
void Task_suspend(int id) {
    if(id >= 0 && id < TASK_MAX)
        g_TasksTable[id].state = (short)(g_TasksTable[id].state |
                                         TASK_SUSPENDED);
}

void Task_Resume(int id) {
    if(id >= 0 && id < TASK_MAX)
        g_TasksTable[id].state = (short)(g_TasksTable[id].state &
                                         ~TASK_SUSPENDED);
}

// ExecAsync (0x004202a0).
//
// On PC a task posts the callback and sleeps one frame-count; the scheduler
// runs the callback on its own stack and, finding the task's sleep counter
// already due, resumes it at once - all within the same update and before
// any other task runs (TaskScheduler_Update above). Running the callback
// right here, on the task's own stack, therefore happens at the same point
// in the same update with the same globals. The PC way costs two KOS thread
// switches through semaphores per call, and the game makes such calls for
// every body part of every character every frame (AsyncCreateTmdObject):
// about 60 a frame, 1.9 ms in Flycast, with three zombies on screen. The
// callbacks are ordinary synchronous work - none yields or waits - and a
// task's stack (256 KB) is larger than the scheduler thread's.
void ExecAsync(void *callback) {
    if(!g_SchedulerRunningFlag) {
        ((void (*)(void))callback)();
        return;
    }
    const uint64_t started = timer_us_gettime64();
    ((void (*)(void))callback)();
    RE1DC_COUNT(RE1DC_COUNTER_ASYNC_CALLS, 1);
    RE1DC_COUNT(RE1DC_COUNTER_ASYNC_US, timer_us_gettime64() - started);
}

// TaskScheduler_Reset (0x004200a0).
void TaskScheduler_Reset(void) {
    if(s_initialized) {
        for(int i = 0; i < TASK_MAX; ++i) {
            if(s_thread[i]) {
                thd_destroy(s_thread[i]);
                s_thread[i] = NULL;
            }
            if(s_leaving[i]) {
                if(s_leaving[i] != thd_get_current()) thd_join(s_leaving[i], NULL);
                s_leaving[i] = NULL;
            }
            sem_destroy(&s_run[i]);
            sem_init(&s_run[i], 0);
        }
        sem_destroy(&s_yielded);
        sem_init(&s_yielded, 0);
    }
    for(int i = 0; i < TASK_MAX; ++i) {
        g_TasksTable[i].state = TASK_DEAD;
        g_TasksTable[i].sleepCounter = 0;
        g_TasksESP[i] = 0;
        g_TasksEIP[i] = NULL;
    }
    g_CurrentTaskID = 0;
    g_SchedulerESP = 0;
    g_SchedulerRunningFlag = 0;
    g_AsyncRpcCallback = NULL;
    g_CurrentTask = NULL;
    g_CurrentTaskPtr = NULL;
}

void TaskScheduler_Init(void) {
    if(!s_initialized) {
        for(int i = 0; i < TASK_MAX; ++i) sem_init(&s_run[i], 0);
        sem_init(&s_yielded, 0);
        s_initialized = 1;
    }
    g_StackPointer = NULL; // the task stacks are s_stack, above
    TaskScheduler_Reset();
}
