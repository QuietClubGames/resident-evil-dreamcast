TARGET = re1dc.elf
OBJS = src/main.o src/scene_preview.o src/roq_movie_player.o src/audio_mixer.o third_party/libdreamroq/dreamroqlib.o

all: $(TARGET)

include $(KOS_BASE)/Makefile.rules

KOS_CFLAGS += -std=gnu11 -Wall -Wextra -Werror

$(TARGET): $(OBJS)
	$(KOS_CC) $(KOS_CFLAGS) -o $@ $(OBJS) $(KOS_LDFLAGS) $(KOS_LIBS)

clean:
	-rm -f $(TARGET) $(OBJS) re1dc.bin 1ST_READ.BIN IP.BIN re1dc.iso re1dc.cdi

prepare:
	python3 tools/prepare_assets.py

1ST_READ.BIN: $(TARGET)
	$(KOS_OBJCOPY) -R .stack -O binary $(TARGET) re1dc.bin
	$(KOS_BASE)/utils/scramble/scramble re1dc.bin 1ST_READ.BIN
	cp 1ST_READ.BIN disc/1ST_READ.BIN

IP.BIN: ip.txt
	$(KOS_BASE)/utils/makeip/makeip -f ip.txt IP.BIN

cdi: prepare 1ST_READ.BIN IP.BIN
	mkisofs -C 0,11702 -V RE1_DREAMCAST -G IP.BIN -joliet -rock -l -m '*.mpg' -m '*.yuv' -m 'capcom.pcm' -m 'ou.pcm' -m 'pu_*.pcm' -m 'opening_*_trace.csv' -m 'opening_*_poses.bin' -m 'opening_*_status.txt' -m '*.revt' -o re1dc.iso disc
	/home/user/img4dc/build/cdi4dc/cdi4dc re1dc.iso re1dc.cdi

run: $(TARGET)
	$(KOS_LOADER) $(TARGET)

.PHONY: all clean prepare cdi run
