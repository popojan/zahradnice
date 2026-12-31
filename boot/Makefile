# make -C boot        builds build/esp, which is what belongs on the stick
# make -C boot run    boots it in QEMU (run-text: in this terminal, leave with Ctrl-a x)
QEMU ?= qemu-system-x86_64
OVMF ?= /usr/share/edk2/ovmf

# UEFI programs are Windows executables, with the calling convention of Windows.
CFLAGS = -target x86_64-unknown-windows -std=c11 -Os -Wall -Wextra \
	-ffreestanding -fno-short-wchar -mno-red-zone -mno-stack-arg-probe -fno-stack-protector

APP = build/esp/EFI/BOOT/BOOTX64.EFI

all: $(APP) files

# Something to list: stick/ and the first programs.
files:
	@mkdir -p build/esp
	cp -r stick/. ../demos/hello.cfg ../demos/nihao.cfg build/esp/

# The one path that firmware tries on a stick it knows nothing about.
$(APP): build/hello.obj
	@mkdir -p $(@D)
	lld-link /nologo /subsystem:efi_application /entry:efi_main /out:$@ $<

build/hello.obj: hello.c efi.h Makefile
	@mkdir -p build
	clang $(CFLAGS) -c $< -o $@

# The variables of the firmware (boot order, keys), a copy of our own to write to.
build/vars.fd:
	@mkdir -p build
	cp $(OVMF)/OVMF_VARS.fd $@

MACHINE = -machine q35 -m 256 -nic none \
	-drive if=pflash,format=raw,readonly=on,file=$(OVMF)/OVMF_CODE.fd \
	-drive if=pflash,format=raw,file=build/vars.fd \
	-drive format=raw,file=fat:rw:build/esp

run: all build/vars.fd
	$(QEMU) $(MACHINE)

run-text: all build/vars.fd
	$(QEMU) $(MACHINE) -nographic

clean:
	rm -rf build

.PHONY: all files run run-text clean
