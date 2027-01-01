CLANG ?= clang
LLD_LINK ?= lld-link
PYTHON ?= python3

ARCHES := arm64 x86_64
APP_ARM64 := build/arm64/esp/EFI/BOOT/BOOTAA64.EFI
APP_X86_64 := build/x86_64/esp/EFI/BOOT/BOOTX64.EFI
IMAGES := $(foreach arch,$(ARCHES),build/$(arch)/hanza.img)

# Keep the original QEMU and FIRMWARE overrides for ARM64.
QEMU ?= qemu-system-aarch64
FIRMWARE ?= edk2-aarch64-code.fd
ifeq ($(shell uname -sm),Darwin arm64)
ARM64_ACCEL ?= hvf
else
ARM64_ACCEL ?= tcg
endif
ARM64_CPU ?= $(if $(filter tcg,$(ARM64_ACCEL)),cortex-a72,host)
BOOT_arm64 = "$(QEMU)" -machine virt -accel $(ARM64_ACCEL) -cpu $(ARM64_CPU) \
	-bios "$(FIRMWARE)"

QEMU_X86_64 ?= qemu-system-x86_64
# Unlike -bios, a pflash drive needs a file path, not just a firmware name.
EDK2_X86_64 = $(firstword $(wildcard $(addsuffix /edk2-x86_64-code.fd,\
	$(shell "$(QEMU_X86_64)" -L help))))
FIRMWARE_X86_64 ?= $(or $(EDK2_X86_64),$(error Set FIRMWARE_X86_64 to the path of edk2-x86_64-code.fd))
BOOT_x86_64 = "$(QEMU_X86_64)" -machine q35 -accel tcg -cpu max \
	-drive if=pflash,unit=0,readonly=on,format=raw,file="$(FIRMWARE_X86_64)"

QEMU_BOOT = $(BOOT_$*) -m 512M -smp 1 -display none -net none \
	-drive if=virtio,readonly=on,format=raw,file=$<

.PHONY: all $(ARCHES) image run test utm clean \
	$(foreach action,image run test utm,$(addprefix $(action)-,$(ARCHES)))

all: $(ARCHES)
arm64: $(APP_ARM64)
x86_64: $(APP_X86_64)

build/arm64/boot/main.obj: TARGET_FLAGS := --target=aarch64-windows-msvc
build/x86_64/boot/main.obj: TARGET_FLAGS := --target=x86_64-windows-msvc -mno-red-zone
build/%/boot/main.obj: boot/uefi/main.c boot/uefi/efi.h Makefile
	mkdir -p $(@D)
	$(CLANG) $(TARGET_FLAGS) -std=c11 -ffreestanding -fno-stack-protector \
		-Wall -Wextra -O2 -c $< -o $@

$(APP_ARM64): MACHINE := arm64
$(APP_ARM64): build/arm64/boot/main.obj
$(APP_X86_64): MACHINE := x64
$(APP_X86_64): build/x86_64/boot/main.obj
$(APP_ARM64) $(APP_X86_64):
	mkdir -p $(@D)
	$(LLD_LINK) /machine:$(MACHINE) /subsystem:efi_application /entry:efi_main \
		/nodefaultlib /out:$@ $<

image: $(IMAGES)
image-arm64 image-x86_64: image-%: build/%/hanza.img

build/arm64/hanza.img: $(APP_ARM64) tools/image.sh
build/x86_64/hanza.img: $(APP_X86_64) tools/image.sh
$(IMAGES):
	sh tools/image.sh $< $@

run: run-arm64
run-arm64 run-x86_64: run-%: build/%/hanza.img
	$(QEMU_BOOT) \
		-chardev stdio,id=console,mux=on,logfile=build/$*/serial.log \
		-serial chardev:console -mon chardev=console,mode=readline

test: test-arm64 test-x86_64
test-arm64 test-x86_64: test-%: build/%/hanza.img
	$(PYTHON) tools/test_boot.py $* $(QEMU_BOOT) -serial stdio -monitor none

utm: $(IMAGES)
	$(PYTHON) tools/update_utm.py $(ARCHES)

utm-arm64 utm-x86_64: utm-%: build/%/hanza.img
	$(PYTHON) tools/update_utm.py $*

clean:
	rm -rf build
