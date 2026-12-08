IOP_BIN = xboxusb.irx
IOP_OBJS = xboxusb.o hid_gamepad.o imports.o

IOP_INCS += -I../../../include/

VPATH = .:../../pademu

include $(PS2SDK)/Defs.make
include ../../Rules.bin.make
include $(PS2SDK)/samples/Makefile.iopglobal
