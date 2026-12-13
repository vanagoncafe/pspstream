# The real app, built as a module that the small loader (EBOOT.PBP) starts
# after the PSP's network modules are loaded.
TARGET = pspstream_app
OBJS = main.o jpeg.o stream.o sha256.o scale.o ui.o screens.o font_data.o

INCDIR =
CFLAGS = -O2 -G0 -Wall -DPSP_BUILD
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

BUILD_PRX = 1
PSP_FW_VERSION = 660

LIBDIR =
LDFLAGS =
LIBS = -lpspjpeg -lpspnet_apctl -lpspnet_inet -lpspnet -lpsputility -lpsppower -lm

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
