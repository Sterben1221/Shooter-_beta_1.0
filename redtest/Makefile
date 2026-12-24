# Prueba de red (paso 1 del online). Genera redtest.elf
EE_BIN  = redtest.elf
EE_OBJS = main.o DEV9_irx.o NETMAN_irx.o SMAP_irx.o
EE_LIBS = -lnetman -lps2ip -lpad -ldebug -lpatches -lc -lkernel

all: $(EE_BIN)

DEV9_irx.c: $(PS2SDK)/iop/irx/ps2dev9.irx
	$(PS2SDK)/bin/bin2c $< $@ DEV9_irx

NETMAN_irx.c: $(PS2SDK)/iop/irx/netman.irx
	$(PS2SDK)/bin/bin2c $< $@ NETMAN_irx

SMAP_irx.c: $(PS2SDK)/iop/irx/smap.irx
	$(PS2SDK)/bin/bin2c $< $@ SMAP_irx

clean:
	rm -f $(EE_BIN) $(EE_OBJS) DEV9_irx.c NETMAN_irx.c SMAP_irx.c

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
