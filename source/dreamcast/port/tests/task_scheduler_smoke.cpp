// Isolated KOS runtime check for the original PC task-scheduler contract.
// This supplies only scheduler globals; no game functions are stubbed into a
// production binary. Run the ELF in a Dreamcast emulator or on hardware and
// look for "RE1 scheduler smoke PASS" on the debug console.
#include "../../../src/Globals.h"
#include <kos.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

void *g_StackPointer = NULL;
TaskControlBlock g_TasksTable[3] = {};
TaskControlBlock *g_CurrentTask = NULL;
TaskControlBlock *g_CurrentTaskPtr = NULL;
uintptr_t g_TasksESP[3] = {};
void *g_TasksEIP[3] = {};
DWORD g_CurrentTaskID = 0;
uintptr_t g_SchedulerESP = 0;
DWORD g_SchedulerRunningFlag = 0;
void *g_AsyncRpcCallback = NULL;

void plat_fatal(const char *message) {
    printf("RE1 scheduler smoke FATAL: %s\n", message);
    exit(2);
}

static char order[24];
static unsigned int length;

static void append(char event) {
    if(length >= sizeof(order) - 1) plat_fatal("event log full");
    order[length++] = event;
    order[length] = '\0';
}

static void chained(void) {
    append('C');
    Task_exit();
}

static void first(void) {
    append('A');
    Task_sleep(2);
    append('B');
    Task_chain((void *)chained);
    plat_fatal("old stack resumed after Task_chain");
}

static void second(void) {
    append('X');
    Task_sleep(1);
    append('Y');
    Task_exit();
}

static void callback(void) { append('F'); }

static void async_task(void) {
    append('D');
    ExecAsync((void *)callback);
    append('E');
    Task_exit();
}

int main(void) {
    TaskScheduler_Init();
    Task_execute(0, (void *)first);
    Task_execute(1, (void *)second);
    for(int i = 0; i < 4; ++i) TaskScheduler_Update();
    if(strcmp(order, "AXYBC") != 0) {
        printf("RE1 scheduler smoke FAIL: order %s != AXYBC\n", order);
        return 1;
    }

    TaskScheduler_Reset();
    length = 0;
    order[0] = '\0';
    Task_execute(0, (void *)async_task);
    TaskScheduler_Update();
    TaskScheduler_Update();
    if(strcmp(order, "DFE") != 0) {
        printf("RE1 scheduler smoke FAIL: async %s != DFE\n", order);
        return 1;
    }
    printf("RE1 scheduler smoke PASS\n");
    TaskScheduler_Reset();
    return 0;
}
