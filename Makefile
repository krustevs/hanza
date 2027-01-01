CLANG ?= clang
LLD_LINK ?= lld-link
QEMU ?= qemu-system-aarch64
FIRMWARE ?= edk2-aarch64-code.fd

ESP := build/esp
APP := $(ESP)/EFI/BOOT/BOOTAA64.EFI

.PHONY: all run clean
all: $(APP)

build/boot/main.obj: boot/uefi/main.c boot/uefi/efi.h
	mkdir -p $(@D)
	$(CLANG) --target=aarch64-windows-msvc -std=c11 -ffreestanding \
		-fno-stack-protector -Wall -Wextra -O2 -c $< -o $@

$(APP): build/boot/main.obj
	mkdir -p $(@D)
	$(LLD_LINK) /machine:arm64 /subsystem:efi_application /entry:efi_main \
		/nodefaultlib /out:$@ $<

run: $(APP)
	$(QEMU) -machine virt -cpu cortex-a72 -m 512M -display none \
		-chardev stdio,id=console,mux=on,logfile=build/serial.log \
		-serial chardev:console -mon chardev=console,mode=readline \
		-bios "$(FIRMWARE)" -drive if=virtio,readonly=on,format=raw,file=fat:ro:$(ESP)

clean:
	rm -rf build
