
all:
	$(MAKE) -C src all

run:
	$(MAKE) -C src run

run-vga:
	$(MAKE) -C src run-vga

debug:
	$(MAKE) -C src debug

clean:
	$(MAKE) -C src clean

.PHONY: all run run-vga debug clean
