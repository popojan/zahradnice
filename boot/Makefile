# make -C boot        builds build/esp, which is what belongs on the stick
# make -C boot run    boots it in QEMU (run-text: in this terminal, leave with Ctrl-a x)
# make -C boot image  the stick as a file to be written to one, release/zahradnice-os.img.gz
# make -C boot test   the engine without a system against the one on Linux
# make -C boot probe  the same as plain, and it begins with a report to probe-*.txt
# make -C boot hello  what the firmware has to offer, in the place of zahradnice
QEMU ?= qemu-system-x86_64
OVMF ?= /usr/share/edk2/ovmf
UNIFONT = https://unifoundry.com/pub/unifont/unifont-16.0.04/font-builds/unifont-16.0.04.hex.gz

# UEFI programs are Windows executables. Cygwin is the target that has their format
# and calling convention, and yet the sizes of types of Linux; so the engine compiles
# as it is, against the headers of glibc and libstdc++, and boot/ brings what is behind.
GCC := $(shell g++ -dumpversion)
TRIPLET := $(shell g++ -dumpmachine)
TARGET = -target x86_64-pc-cygwin -Os -Wall -fno-short-wchar \
	-mno-red-zone -mno-stack-arg-probe -fno-stack-protector -ffunction-sections -fdata-sections
HEADERS = -nostdinc -isystem include -isystem /usr/include/c++/$(GCC) -isystem /usr/include/c++/$(GCC)/$(TRIPLET) \
	-isystem $(shell clang -print-resource-dir)/include -isystem /usr/include
CXXFLAGS = $(TARGET) $(HEADERS) -std=c++20 -fno-exceptions -fno-rtti -fno-threadsafe-statics -D_GNU_SOURCE
LINK = ld.lld -m i386pep --subsystem=efi_application -e efi_main --gc-sections -s --disable-auto-import

# The one path that firmware tries on a stick it knows nothing about.
BOOT = build/esp/EFI/BOOT/BOOTX64.EFI
ENGINE = synth grammar picture display_headless status headless_runner
RUNTIME = build/start.o build/libc.o build/libcxx.o
SCREEN = build/sound.o build/mixer.o build/framebuffer.o build/probe.o build/native.o build/terminal.o

all: build/zahradnice.efi files
	@mkdir -p $(dir $(BOOT))
	cp $< $(BOOT)

build/zahradnice.efi: $(RUNTIME) $(SCREEN) $(ENGINE:%=build/src/%.o) build/src/cells.o build/src/sample.o build/src/zahradnice.o
	$(LINK) -o $@ $^
build/headless.efi: $(RUNTIME) $(SCREEN) $(ENGINE:%=build/src/%.o) build/src/cells.o build/src/headless_main.o
	$(LINK) -o $@ $^
build/hello.efi: build/hello.o
	$(LINK) -o $@ $^

build/src/%.o: ../src/%.cpp $(wildcard ../src/*.h) Makefile
	@mkdir -p $(@D)
	clang++ $(CXXFLAGS) -w -c $< -o $@
# Parts of it are called from timers, in the middle of anything: no registers but the plain.
build/sound.o: CXXFLAGS += -mgeneral-regs-only
# No builtins: memcpy() must not be made of calls of memcpy().
build/%.o: %.cpp firmware.h efi.h Makefile
	@mkdir -p $(@D)
	clang++ $(CXXFLAGS) -fno-builtin -Ibuild -c $< -o $@
build/hello.o: hello.c efi.h Makefile
	@mkdir -p $(@D)
	clang $(TARGET) -ffreestanding -std=c11 -c $< -o $@
build/libc.o: build/widths.inc
build/libcxx.o: build/primes.inc
build/terminal.o: build/font.inc ../src/terminal.h
build/native.o: ../src/terminal.h

build/tables: tables.cpp
	@mkdir -p $(@D)
	g++ -std=c++20 $< -o $@
build/primes.inc build/widths.inc: build/%.inc: build/tables
	$< $* > $@
build/font.inc: font.py build/unifont.hex
	python3 font.py build/unifont.hex ../programs ../demos ../experiments > $@
build/unifont.hex:
	@mkdir -p $(@D)
	curl -sSfL $(UNIFONT) | gzip -dc > $@

build/font.bin: font.py build/unifont.hex
	python3 font.py build/unifont.hex --all > $@

files: build/font.bin
	@mkdir -p build/esp
	cp build/font.bin build/esp/
	@cd .. && git ls-files -o --exclude-standard -- 'programs/*.cfg' 'demos/*.cfg' | sed 's/^/NOT ON THE STICK, unknown to git: /'
	cd .. && git ls-files -z -- 'programs/*.cfg' 'demos/*.cfg' 'experiments/*.cfg' | \
		grep -zv archived | xargs -0 cp --parents -t boot/build/esp
	cp -r stick/. build/esp/
	@rm -f build/esp/boot.args

# A whole stick in a file: one partition that is the stick above.
IMAGE = ../release/zahradnice-os.img
image: all
	@mkdir -p ../release
	rm -f $(IMAGE) $(IMAGE).gz
	truncate -s 64M $(IMAGE)
	echo 'start=2048, type=ef, bootable' | sfdisk -q $(IMAGE)
	mformat -i $(IMAGE)@@1M -F -v ZAHRADNICE -T 129024 -h 255 -s 63 ::
	mcopy -s -Q -i $(IMAGE)@@1M build/esp/* ::/
	gzip -9 $(IMAGE)

# The report goes to the stick, then the menu starts.
probe: all
	printf 'native\nprobe\nprograms/index.cfg\n' > build/esp/boot.args

hello: build/hello.efi files
	@mkdir -p $(dir $(BOOT))
	cp $< $(BOOT)

# The variables of the firmware (boot order, keys), a copy of our own to write to.
build/vars.fd:
	@mkdir -p build
	cp $(OVMF)/OVMF_VARS.fd $@

# Without `split` one start in ten gets stuck in the firmware, before anything of ours.
MACHINE = -machine q35 -cpu max -accel kvm,kernel-irqchip=split -accel tcg -m 256 -nic none \
	-drive if=pflash,format=raw,readonly=on,file=$(OVMF)/OVMF_CODE.fd \
	-drive if=pflash,format=raw,file=build/vars.fd \
	-drive format=raw,file=fat:rw:build/esp

# For sound in `run`: qemu-audio-pipewire, and SPEAKERS='-audiodev pipewire,id=a -device intel-hda -device hda-output,audiodev=a'
run: all build/vars.fd
	$(QEMU) $(MACHINE) $(SPEAKERS)
run-text: all build/vars.fd
	$(QEMU) $(MACHINE) -nographic

test: build/headless.efi
	python3 test.py

clean:
	rm -rf build

.PHONY: all image files hello probe run run-text test clean
.DELETE_ON_ERROR:
