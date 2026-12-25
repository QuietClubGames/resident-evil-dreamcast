TARGET = task_scheduler_smoke.elf
OBJS = task_scheduler_smoke.o ../TaskScheduler_KOS.o
GRAPHICS_OBJS = graphics_smoke.o ../MarniDX_KOS.o ../texture_convert.o

all: $(TARGET) graphics_smoke.elf

include $(KOS_BASE)/Makefile.rules

$(TARGET): $(OBJS)
	kos-c++ -o $@ $(OBJS)

graphics_smoke.elf: $(GRAPHICS_OBJS)
	kos-c++ -o $@ $(GRAPHICS_OBJS)

clean:
	-rm -f $(TARGET) $(OBJS) graphics_smoke.elf $(GRAPHICS_OBJS)

.PHONY: all clean
