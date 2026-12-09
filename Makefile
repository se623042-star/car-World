TARGET = isodrive
OBJS = src/main.o
CFLAGS = -O2 -G0 -Wall
LIBS = -lpspgum -lpspgu -lpspvram -lm
EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = ISO Drive
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak