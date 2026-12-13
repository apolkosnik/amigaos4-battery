# Battery for AmigaOS 4.1 (PowerBook G4 battery state in the title bar)
#   make CC=/path/to/ppc-amigaos-gcc
CC      ?= ppc-amigaos-gcc
Battery: battery.c pmuio.h
	$(CC) -O2 -Wall -std=gnu99 -Wno-deprecated-declarations -o $@ $<
clean:
	rm -f Battery
.PHONY: clean
