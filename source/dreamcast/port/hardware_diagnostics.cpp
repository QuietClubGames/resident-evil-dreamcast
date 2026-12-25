// Hardware-only stop report for the isolated live opening test. Flycast may
// continue past a real SH-4 fault or GD/PVR wait; the retail console has no
// serial debugger attached. This draws only after a fault or a 12-second
// stalled update, directly to the VGA framebuffer without PVR/store queues.
#include "../../src/Globals.h"
#include <arch/arch.h>
#include <arch/irq.h>
#include <arch/stack.h>
#include <assert.h>
#include <dc/biosfont.h>
#include <dc/memory.h>
#include <dc/video.h>
#include <kos/mm.h>
#include <malloc.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

volatile uint32_t g_Re1DcPvrPhase = 0;
// Main-RAM heap state. g_Re1DcHeapTail below is only the part of RAM malloc
// has never asked for: it reaches zero once the heap has peaked and says
// nothing about what is free inside it. These two are what a failed
// allocation actually depends on.
volatile uint32_t g_Re1DcHeapFree = 0;     // free bytes, inside the heap + tail
volatile uint32_t g_Re1DcHeapLargest = 0;  // largest block malloc could return
volatile uint32_t g_Re1DcAudioPhase = 0;
volatile uint32_t g_Re1DcUpdate = 0;
volatile uint32_t g_Re1DcHeapTail = 0;
volatile uint32_t g_Re1DcTextureFailCount = 0;
volatile uint32_t g_Re1DcLastVramFree = 0;
// What the stop screen shows, kept in memory so a test harness can read it:
// reason + 1, code, PC, PR, fault address, SP, message, last step, which, tick.
volatile uintptr_t g_Re1DcStopInfo[10] = {};

namespace {
constexpr int kWidth = 640;
constexpr int kHeight = 480;
const uint8_t *s_fontBang = nullptr;
volatile bool s_reported = false;
const char *s_stopMessage = nullptr;

void hex8(char *out, uint32_t value) {
    static const char digits[] = "0123456789ABCDEF";
    for(int i = 7; i >= 0; --i) {
        out[i] = digits[value & 15];
        value >>= 4;
    }
}

// The BIOS's 12x24 ASCII glyphs are packed two rows per three bytes. Cache
// their ROM base while the game is healthy; no BIOS call or font lock is made
// from the exception handler.
void draw_text_at(volatile uint16_t *fb, int x, int y, const char *text) {
    if(!s_fontBang) return;
    for(const unsigned char *p = (const unsigned char *)text;
        *p && x <= kWidth - 48; ++p, x += 12) {
        if(*p < 33 || *p > 126) continue;
        const uint8_t *glyph = s_fontBang + (*p - 33) * 36;
        for(int row = 0; row < 24; ++row) {
            const uint8_t *packed = glyph + (row / 2) * 3;
            const uint16_t bits = (row & 1)
                ? (uint16_t)(((packed[1] & 15) << 8) | packed[2])
                : (uint16_t)((packed[0] << 4) | (packed[1] >> 4));
            for(int column = 0; column < 12; ++column)
                if(bits & (1u << (11 - column)))
                    fb[(y + row) * kWidth + x + column] = 0xffff;
        }
    }
}

void draw_text(volatile uint16_t *fb, int y, const char *text) {
    draw_text_at(fb, 36, y, text);
}

// The stack pointer at the fault and the first words above it that point
// into the program: the callers still on the stack, newest first, to be
// looked up in the ELF the disc was made from (sh-elf-addr2line -f). When
// PC and PR are both garbage - a return address overwritten - these are
// what still say where it happened.
void draw_stack(volatile uint16_t *fb, uint32_t sp) {
    char line[24] = "SP ";
    hex8(line + 3, sp);
    draw_text_at(fb, 340, 58, line);
    if(sp < 0x8c010000u || sp >= 0x8d000000u - 1024 || (sp & 3) != 0) return;
    const uint32_t *word = (const uint32_t *)sp;
    int shown = 0;
    for(int i = 0; i < 256 && shown < 11; ++i) {   // 11: the two lines in words go under them
        const uint32_t value = word[i];
        if(!arch_valid_text_address(value) || (value & 1) != 0) continue;
        hex8(line, value);
        line[8] = 0;
        draw_text_at(fb, 340, 86 + shown * 30, line);
        ++shown;
    }
}

void draw_value(volatile uint16_t *fb, int y, const char *label,
                uint32_t value) {
    char line[40] = {};
    int n = 0;
    while(label[n] && n < 20) { line[n] = label[n]; ++n; }
    line[n++] = ' ';
    hex8(line + n, value);
    draw_text(fb, y, line);
}

void draw_texture_status(volatile uint16_t *fb, int y) {
    char line[40] = "TEX FAIL ";
    hex8(line + 9, g_Re1DcTextureFailCount);
    line[17] = ' ';
    line[18] = 'V'; line[19] = 'R'; line[20] = 'A'; line[21] = 'M';
    line[22] = ' ';
    hex8(line + 23, g_Re1DcLastVramFree);
    draw_text(fb, y, line);
}

enum StopReason { STOP_STALLED, STOP_FAULT, STOP_OUT_OF_MEMORY, STOP_FATAL };

[[noreturn]] void report_stop(StopReason reason, uint32_t code,
                              uint32_t pc, uint32_t pr,
                              uint32_t address, uint32_t r4,
                              uint32_t sp = 0) {
    const bool fault = reason != STOP_STALLED;
    s_reported = true;
    g_Re1DcStopInfo[1] = code;
    g_Re1DcStopInfo[2] = pc;
    g_Re1DcStopInfo[3] = pr;
    g_Re1DcStopInfo[4] = address;
    g_Re1DcStopInfo[5] = sp;
    g_Re1DcStopInfo[6] = (uintptr_t)s_stopMessage;
    g_Re1DcStopInfo[7] = (uintptr_t)g_Re1DcDoing;
    g_Re1DcStopInfo[8] = (uintptr_t)g_Re1DcDoingWhich;
    g_Re1DcStopInfo[9] = g_Re1DcUpdate;
    g_Re1DcStopInfo[0] = (uintptr_t)reason + 1;
    const uintptr_t rdt = (uintptr_t)g_RdtPointer;
    const uintptr_t script = (uintptr_t)g_ScdEventTable[0].scriptPtr;
    const uint32_t event = rdt && script ? (uint32_t)(script - rdt) : 0;
    // Stage / room / camera in low three bytes, even if the normal HUD has
    // already been replaced by the fault screen.
    const uint32_t room = ((uint32_t)(uint8_t)g_stageId << 16) |
                          ((uint32_t)(uint8_t)g_roomId << 8) |
                          (uint32_t)(uint8_t)g_roomCameraId;
    // KOS initially reserves framebuffer zero for 640x480 RGB565. Select it
    // explicitly: the PVR may otherwise be scanning out its other buffer.
    vid_set_start(0);
    for(;;) {
        volatile uint16_t *fb = (volatile uint16_t *)vram_s;
        if(fb) {
            const uint16_t background = fault ? 0x6000 : 0x0010;
            for(int i = 0; i < kWidth * kHeight; ++i) fb[i] = background;
            draw_text(fb, 34, reason == STOP_FAULT ? "RE1DC HARDWARE FAULT"
                            : reason == STOP_OUT_OF_MEMORY
                                  ? "RE1DC OUT OF MEMORY"
                            : reason == STOP_FATAL
                                  ? s_stopMessage
                                  : "RE1DC UPDATE STALLED");
            draw_value(fb, 58, "ROOM", room);
            draw_value(fb, 86, "CODE", code);
            draw_value(fb, 118, "PC", pc);
            draw_value(fb, 150, "PR", pr);
            draw_value(fb, 182, "TICK", g_Re1DcUpdate);
            draw_value(fb, 214, "EVENT", event);
            draw_value(fb, 246, "PVR", g_Re1DcPvrPhase);
            draw_value(fb, 278, "AUDIO", g_Re1DcAudioPhase);
            draw_value(fb, 310, reason == STOP_OUT_OF_MEMORY ? "HEAP FREE"
                                                             : "HEAP TAIL",
                       reason == STOP_OUT_OF_MEMORY ? g_Re1DcHeapFree
                                                    : g_Re1DcHeapTail);
            draw_value(fb, 342, reason == STOP_OUT_OF_MEMORY ? "LARGEST BLOCK"
                                                             : "FAULT ADDR",
                       reason == STOP_OUT_OF_MEMORY ? g_Re1DcHeapLargest
                                                    : address);
            draw_value(fb, 374, "R4", r4);
            if(reason == STOP_FAULT) draw_stack(fb, sp);
            draw_texture_status(fb, 406);
            // In words: the last thing the game noted it was doing
            // (g_Re1DcDoing, Globals.h) and which file or script step.
            char line[52];
            snprintf(line, sizeof(line), "LAST STEP: %s", g_Re1DcDoing ? g_Re1DcDoing : "?");
            draw_text(fb, 432, line);
            snprintf(line, sizeof(line), "  %s", g_Re1DcDoingWhich ? g_Re1DcDoingWhich : "");
            for(char *c = line; *c; ++c)
                if(*c >= 'a' && *c <= 'z') *c = (char)(*c - 32);
            draw_text(fb, 456, line);
        }
        // Repaint if a previously queued PVR frame finishes after this fault.
        for(volatile int pause = 0; pause < 2000000; ++pause) {}
    }
}

void unhandled_fault(irq_t code, irq_context_t *context, void *) {
    const uint32_t address = *(volatile uint32_t *)SH4_REG_MMU_TEA;
    report_stop(STOP_FAULT, (uint32_t)code, context ? context->pc : 0,
                context ? context->pr : 0, address,
                context ? context->r[4] : 0, context ? context->r[15] : 0);
}

// Largest size class malloc can satisfy right now, found by trial. Each trial
// is released immediately; only called at room transitions and on failure.
uint32_t probe_largest_block() {
    for(uint32_t size = 4u * 1024 * 1024; size >= 16u * 1024; size >>= 1) {
        void *block = malloc(size);
        if(block) {
            free(block);
            return size;
        }
    }
    return 0;
}

// Nothing on a console should end the program: without this it drops to the
// system menu with nothing to say why.
void report_program_end() {
    if(s_reported) return;
    s_stopMessage = "RE1DC PROGRAM ENDED";
    report_stop(STOP_FATAL, g_bQuitFlag ? 1 : 0, 0, 0, 0, 0);
}

uint32_t heap_free_bytes() {
    const struct mallinfo info = mallinfo();
    const uintptr_t current = (uintptr_t)mm_sbrk(0);
    const uintptr_t limit = (uintptr_t)_arch_mem_top - THD_KERNEL_STACK_SIZE;
    const uint32_t tail = current < limit ? (uint32_t)(limit - current) : 0;
    return (uint32_t)info.fordblks + tail;
}
}

// A failed KOS assert puts its file and line on the stop screen.
static void assert_to_stop(const char *file, int line, const char *expr,
                           const char *msg, const char *func) {
    static char text[96];
    const char *name = file ? strrchr(file, '/') : nullptr;
    snprintf(text, sizeof(text), "%s:%d %s", name ? name + 1 : (file ? file : "?"),
             line, msg ? msg : (expr ? expr : ""));
    (void)func;
    s_stopMessage = text;
    report_stop(STOP_FATAL, 0, 0, (uint32_t)(uintptr_t)__builtin_return_address(0), 0, 0,
                (uint32_t)(uintptr_t)__builtin_frame_address(0));
}

void Re1DcInstallHardwareDiagnostics(void) {
    assert_set_handler(assert_to_stop);
    s_fontBang = bfont_find_char('!');
    arch_irq_set_handler(EXC_UNHANDLED_EXC, unhandled_fault, nullptr);
    atexit(report_program_end);
}

void Re1DcSampleHardwareMemory(uint32_t update) {
    g_Re1DcUpdate = update;
    const uintptr_t current = (uintptr_t)mm_sbrk(0);
    const uintptr_t limit = (uintptr_t)_arch_mem_top - THD_KERNEL_STACK_SIZE;
    g_Re1DcHeapTail = current < limit ? (uint32_t)(limit - current) : 0;
    // mallinfo() walks the allocator's bins; once a second is plenty.
    if((update % 30) == 1) g_Re1DcHeapFree = heap_free_bytes();
}

// Room transitions are where the heap is under most pressure and where a
// one-off probe cannot disturb frame pacing.
// The heap's free bytes now (mallinfo, no probe allocation).
uint32_t Re1DcHeapFreeNow(void) { return heap_free_bytes(); }

void Re1DcSampleHeapAtRoomChange(void) {
    g_Re1DcHeapFree = heap_free_bytes();
    g_Re1DcHeapLargest = probe_largest_block();
}

[[noreturn]] void Re1DcReportStalledUpdate(uint32_t pc, uint32_t pr, uint32_t sp) {
    report_stop(STOP_STALLED, 0, pc, pr, 0, 0, sp);
}

// Installed as the C++ new-handler. An exhausted heap otherwise surfaces as
// an uncaught std::bad_alloc: abort(), and a console with no serial cable
// simply stops. This names the cause and shows what the heap had left.
[[noreturn]] void Re1DcReportOutOfMemory(void) {
    g_Re1DcHeapFree = heap_free_bytes();
    g_Re1DcHeapLargest = probe_largest_block();
    report_stop(STOP_OUT_OF_MEMORY, 0, 0, 0, 0, 0);
}

// The game's own `new`: malloc, and when that fails the stop screen with the
// size asked for (CODE) and who asked (PC, the caller's return address) - the
// new-handler alone cannot say either.
[[noreturn]] static void out_of_memory_for(size_t size, void *caller) {
    g_Re1DcHeapFree = heap_free_bytes();
    g_Re1DcHeapLargest = probe_largest_block();
    report_stop(STOP_OUT_OF_MEMORY, (uint32_t)size, (uint32_t)(uintptr_t)caller, 0, 0, 0);
}

void *operator new(size_t size) {
    void *p = malloc(size ? size : 1);
    if(!p) out_of_memory_for(size, __builtin_return_address(0));
    return p;
}
void *operator new[](size_t size) {
    void *p = malloc(size ? size : 1);
    if(!p) out_of_memory_for(size, __builtin_return_address(0));
    return p;
}
void operator delete(void *p) noexcept { free(p); }
void operator delete[](void *p) noexcept { free(p); }
void operator delete(void *p, size_t) noexcept { free(p); }
void operator delete[](void *p, size_t) noexcept { free(p); }

// plat_fatal's way out: the message on the stop screen instead of a silent
// drop to the system menu.
[[noreturn]] void Re1DcReportFatal(const char *message) {
    s_stopMessage = message ? message : "RE1DC FATAL";
    report_stop(STOP_FATAL, 0, 0, (uint32_t)(uintptr_t)__builtin_return_address(0), 0, 0);
}

// Replaces KOS's abort so an uncaught C++ error or failed assert stops here too.
extern "C" [[noreturn]] void abort(void) {
    s_stopMessage = "RE1DC ABORT";
    report_stop(STOP_FATAL, 0, 0, (uint32_t)(uintptr_t)__builtin_return_address(0), 0, 0);
}
