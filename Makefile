CLANG ?= clang
LLD_LINK ?= lld-link
QEMU ?= qemu-system-aarch64
FIRMWARE ?= edk2-aarch64-code.fd
PYTHON ?= python3

ESP := build/esp
APP := $(ESP)/EFI/BOOT/BOOTAA64.EFI
IMAGE := build/hanza.img
QEMU_BOOT = $(QEMU) -machine virt -cpu cortex-a72 -m 512M -display none \
	-net none -bios "$(FIRMWARE)" -drive if=virtio,readonly=on,format=raw,file=$(IMAGE)

.PHONY: all image utm run test clean
all: $(APP)

build/boot/main.obj: boot/uefi/main.c boot/uefi/efi.h
	mkdir -p $(@D)
	$(CLANG) --target=aarch64-windows-msvc -std=c11 -ffreestanding \
		-fno-stack-protector -Wall -Wextra -O2 -c $< -o $@

$(APP): build/boot/main.obj
	mkdir -p $(@D)
	$(LLD_LINK) /machine:arm64 /subsystem:efi_application /entry:efi_main \
		/nodefaultlib /out:$@ $<

image: $(IMAGE)

$(IMAGE): $(APP) tools/image.sh
	sh tools/image.sh $< $@

utm: $(IMAGE)
	$(PYTHON) tools/update_utm.py $(IMAGE)

run: $(IMAGE)
	$(QEMU_BOOT) \
		-chardev stdio,id=console,mux=on,logfile=build/serial.log \
		-serial chardev:console -mon chardev=console,mode=readline

test: $(IMAGE)
	$(PYTHON) tools/test_boot.py $(QEMU_BOOT) -serial stdio -monitor none

clean:
	rm -rf build
