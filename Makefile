EE_BIN = mouse-virtual.elf

EE_OBJS = main.o

EE_INCS += -I$(PS2SDK)/ee/include

EE_LIBS = -lpad -lgraph -ldraw -lpacket -ldma -lpatches -lc -lkernel

all: $(EE_BIN)

clean:
	rm -f $(EE_BIN) $(EE_OBJS)

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal

.PHONY: all clean
