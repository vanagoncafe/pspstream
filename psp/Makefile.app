# The real app, built as a module that the small loader (EBOOT.PBP) starts
# after the PSP's network modules are loaded.
TARGET = pspstream_app
OBJS = main.o jpeg.o stream.o sha256.o

INCDIR =
CFLAGS = -O2 -G0 -Wall -DPSP_BUILD
CXXFLAGS = $(CFLAGS) -fno-exceptions -fno-rtti
ASFLAGS = $(CFLAGS)

BUILD_PRX = 1
PSP_FW_VERSION = 660

LIBDIR =
LDFLAGS =
LIBS = -lpspnet_apctl -lpspnet_inet -lpspnet -lpsputility -lpsppower

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
