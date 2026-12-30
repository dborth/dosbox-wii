.PHONY = all wii wii-clean wii-run wiiu wiiu-clean wiiu-run

all: wii wiiu

run: wii-run wiiu-run

clean: wii-clean wiiu-clean

wii:
	$(MAKE) -f make/wii.mk

wii-clean:
	$(MAKE) -f make/wii.mk clean

wii-run: wii
	$(MAKE) -f make/wii.mk run

wiiu:
	$(MAKE) -f make/wiiu.mk

wiiu-clean:
	$(MAKE) -f make/wiiu.mk clean

wiiu-run: wiiu
	$(MAKE) -f make/wiiu.mk run
