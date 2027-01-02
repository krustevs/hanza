CLANG ?= clang
LLD_LINK ?= lld-link
LD_LLD ?= ld.lld
PYTHON ?= python3

ARCHES := arm64 x86_64
APPLE := build/apple-silicon
APP_apple-silicon := $(APPLE)/esp/EFI/BOOT/BOOTAA64.EFI
APPLE_KERNEL := $(APPLE)/esp/EFI/HANZA/hanza.kernel
APP_arm64 := build/arm64/esp/EFI/BOOT/BOOTAA64.EFI
APP_x86_64 := build/x86_64/esp/EFI/BOOT/BOOTX64.EFI
LOADERS := $(foreach arch,$(ARCHES),build/$(arch)/esp/EFI/HANZA/load.efi)
SMOKE := $(APPLE)/esp/EFI/HANZA/load.efi
DIAG := $(APPLE)/esp/EFI/HANZA/diagnose.efi
ACCIDENTS := $(foreach arch,$(ARCHES),build/$(arch)/accident/hanza.kernel)
ACCIDENT_IMAGES := $(foreach arch,$(ARCHES),build/$(arch)/accident/hanza.img)
CONTEXT_FAULTS := $(foreach arch,$(ARCHES),build/$(arch)/context-fault/hanza.kernel)
KERNELS := $(foreach arch,$(ARCHES),build/$(arch)/esp/EFI/HANZA/hanza.kernel)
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
BOOT_x86_64 = "$(QEMU_X86_64)" -machine q35 -accel tcg -cpu max -vga none \
	-drive if=pflash,unit=0,readonly=on,format=raw,file="$(FIRMWARE_X86_64)"

QEMU_BOOT = $(BOOT_$*) -smp 1 -display none -net none

.PHONY: all $(ARCHES) image run test test-memory utm clean \
	$(foreach action,image run test utm accident,$(addprefix $(action)-,$(ARCHES)))

all: $(ARCHES)
$(ARCHES): %: build/%/esp/EFI/HANZA/hanza.kernel
arm64: $(APP_arm64)
x86_64: $(APP_x86_64)

CFLAGS := -Iinclude -std=c11 -ffreestanding -fno-stack-protector -Wall -Wextra -O2
EFI_arm64 := --target=aarch64-windows-msvc
MACHINE_arm64 := arm64
KERNEL_arm64 := --target=aarch64-none-elf -mgeneral-regs-only
EFI_x86_64 := --target=x86_64-windows-msvc -mno-red-zone
MACHINE_x86_64 := x64
KERNEL_x86_64 := --target=x86_64-none-elf -mgeneral-regs-only -mno-red-zone
EFI_apple-silicon := $(EFI_arm64) -mgeneral-regs-only -DHANZA_APPLE_SMOKE
MACHINE_apple-silicon := arm64

# Use the diagnostic as the Apple fallback. Reference guests start their loaders.
$(APP_arm64): build/arm64/esp/EFI/HANZA/load.efi
$(APP_x86_64): build/x86_64/esp/EFI/HANZA/load.efi
$(APP_apple-silicon): $(DIAG)
$(APP_arm64) $(APP_x86_64) $(APP_apple-silicon):
	mkdir -p $(@D)
	cp $< $@

LOADER_DEPS := boot/uefi/efi.h boot/uefi/loader.h boot/uefi/memory_map.h \
	include/boot.h include/physical.h Makefile
build/%/boot/main.obj: boot/uefi/main.c $(LOADER_DEPS)
	mkdir -p $(@D)
	$(CLANG) $(EFI_$*) $(CFLAGS) -c $< -o $@

build/%/boot/image.obj: boot/uefi/image.c $(LOADER_DEPS)
	mkdir -p $(@D)
	$(CLANG) $(EFI_$*) $(CFLAGS) -c $< -o $@

build/%/boot/display.obj: boot/uefi/display.c $(LOADER_DEPS)
	mkdir -p $(@D)
	$(CLANG) $(EFI_$*) $(CFLAGS) -c $< -o $@

build/%/boot/memory_map.obj: boot/uefi/memory_map.c $(LOADER_DEPS)
	mkdir -p $(@D)
	$(CLANG) $(EFI_$*) $(CFLAGS) -c $< -o $@

build/%/boot/enter.obj: boot/uefi/arch/%.S Makefile
	mkdir -p $(@D)
	$(CLANG) $(EFI_$*) -c $< -o $@

$(LOADERS): build/%/esp/EFI/HANZA/load.efi: \
		$(addprefix build/%/boot/,main.obj image.obj display.obj memory_map.obj enter.obj)
	mkdir -p $(@D)
	$(LLD_LINK) /machine:$(MACHINE_$*) /subsystem:efi_application /entry:efi_main \
		/nodefaultlib /timestamp:0 /out:$@ $^

KERNEL_DEPS := include/boot.h include/physical.h kernel/platform.h kernel/pmm.h \
	kernel/hvmm.h kernel/mmu.h kernel/exception.h kernel/irq.h kernel/display.h kernel/context.h Makefile
build/%/kernel/main.o: kernel/main.c $(KERNEL_DEPS)
	mkdir -p $(@D)
	$(CLANG) $(KERNEL_$*) $(CFLAGS) -fpie -c $< -o $@

build/%/accident/main.o: kernel/main.c $(KERNEL_DEPS)
	mkdir -p $(@D)
	$(CLANG) $(KERNEL_$*) $(CFLAGS) -fpie -DHANZA_ACCIDENT_TEST -c $< -o $@

build/%/kernel/irq.o: kernel/irq.c $(KERNEL_DEPS)
	mkdir -p $(@D)
	$(CLANG) $(KERNEL_$*) $(CFLAGS) -fpie -c $< -o $@

build/%/kernel/context.o: kernel/context.c $(KERNEL_DEPS)
	mkdir -p $(@D)
	$(CLANG) $(KERNEL_$*) $(CFLAGS) -fpie -c $< -o $@

build/%/context-fault/context.o: kernel/context.c $(KERNEL_DEPS)
	mkdir -p $(@D)
	$(CLANG) $(KERNEL_$*) $(CFLAGS) -fpie -DHANZA_CONTEXT_FAULT -c $< -o $@

build/%/kernel/context_switch.o: kernel/arch/%_context.S Makefile
	mkdir -p $(@D)
	$(CLANG) $(KERNEL_$*) -c $< -o $@

build/%/kernel/exception.o: kernel/exception.c $(KERNEL_DEPS)
	mkdir -p $(@D)
	$(CLANG) $(KERNEL_$*) $(CFLAGS) -fpie -c $< -o $@

# Refresh on addition, replacement or removal of the ignored local input.
# macOS Make 3.81 compares timestamps in whole seconds. Cross that boundary
# only on a change to an existing grid, so rapid removal cannot leave stale art.
.PHONY: check-sprite
build/sprite.h: check-sprite tools/sprite.awk
	@mkdir -p $(@D)
	@set -e; tmp=$$(mktemp "$@.XXXXXX"); trap 'rm -f "$$tmp"' EXIT; \
	if test -f local-display/sprite.txt; then \
		awk -f tools/sprite.awk local-display/sprite.txt > "$$tmp"; \
	fi; \
	if ! cmp -s "$$tmp" "$@"; then \
		if test -e "$@"; then sleep 1; touch "$$tmp"; fi; \
		mv "$$tmp" "$@"; \
	fi

build/%/kernel/display.o: kernel/display.c $(KERNEL_DEPS) build/sprite.h
	mkdir -p $(@D)
	$(CLANG) $(KERNEL_$*) $(CFLAGS) -Ibuild -fpie -c $< -o $@

build/%/kernel/pmm.o: kernel/pmm.c $(KERNEL_DEPS)
	mkdir -p $(@D)
	$(CLANG) $(KERNEL_$*) $(CFLAGS) -fpie -c $< -o $@

build/%/kernel/hvmm.o: kernel/hvmm.c $(KERNEL_DEPS)
	mkdir -p $(@D)
	$(CLANG) $(KERNEL_$*) $(CFLAGS) -fpie -c $< -o $@

build/%/kernel/mmu.o: kernel/arch/%.c $(KERNEL_DEPS)
	mkdir -p $(@D)
	$(CLANG) $(KERNEL_$*) $(CFLAGS) -Ikernel -fpie -c $< -o $@

build/%/kernel/switch.o: kernel/arch/%.S Makefile
	mkdir -p $(@D)
	$(CLANG) $(KERNEL_$*) -c $< -o $@

build/arm64/kernel/platform.o: kernel/platform/virt.c
build/x86_64/kernel/platform.o: kernel/platform/q35.c
build/arm64/kernel/platform.o build/x86_64/kernel/platform.o: build/%/kernel/platform.o: $(KERNEL_DEPS)
	mkdir -p $(@D)
	$(CLANG) $(KERNEL_$*) $(CFLAGS) -Ikernel -fpie -c $(filter %.c,$^) -o $@

COMMON_KERNEL := display.o pmm.o hvmm.o mmu.o switch.o platform.o exception.o irq.o \
	context.o context_switch.o
$(ACCIDENTS): build/%/accident/hanza.kernel: build/%/accident/main.o \
		$(addprefix build/%/kernel/,$(COMMON_KERNEL)) kernel/kernel.ld
$(KERNELS): build/%/esp/EFI/HANZA/hanza.kernel: build/%/kernel/main.o \
		$(addprefix build/%/kernel/,$(COMMON_KERNEL)) kernel/kernel.ld
$(CONTEXT_FAULTS): build/%/context-fault/hanza.kernel: build/%/kernel/main.o \
		$(addprefix build/%/kernel/,$(filter-out context.o,$(COMMON_KERNEL))) \
		build/%/context-fault/context.o kernel/kernel.ld
$(KERNELS) $(ACCIDENTS) $(CONTEXT_FAULTS):
	mkdir -p $(@D)
	$(LD_LLD) -pie --no-dynamic-linker -z max-page-size=4096 -T kernel/kernel.ld -Map=$@.map -o $@ $(filter %.o,$^)

# Standalone EFI payload. Never part of the reference disks or UTM updates.
.PHONY: apple-silicon test-apple-silicon
apple-silicon: $(APP_apple-silicon) $(SMOKE) $(APPLE_KERNEL)

$(APPLE)/kernel/apple.o: kernel/platform/apple.c $(KERNEL_DEPS)
	mkdir -p $(@D)
	$(CLANG) $(KERNEL_arm64) $(CFLAGS) -Ikernel -fpie -c $< -o $@

$(APPLE)/kernel/display.o: kernel/display.c $(KERNEL_DEPS) build/sprite.h
	mkdir -p $(@D)
	$(CLANG) $(KERNEL_arm64) $(CFLAGS) -Ibuild -DHANZA_APPLE_SMOKE -fpie -c $< -o $@

$(APPLE_KERNEL): $(APPLE)/kernel/apple.o $(APPLE)/kernel/display.o kernel/kernel.ld
	mkdir -p $(@D)
	$(LD_LLD) -pie --no-dynamic-linker -z max-page-size=4096 -T kernel/kernel.ld \
		-Map=$(APPLE)/kernel.map -o $@ $(filter %.o,$^)

$(APPLE)/boot/enter.obj: boot/uefi/arch/arm64.S Makefile
	mkdir -p $(@D)
	$(CLANG) $(EFI_apple-silicon) -c $< -o $@

APPLE_HEADERS := boot/uefi/apple.h boot/uefi/preflight.h boot/uefi/fdt.h
APPLE_SHARED := $(addprefix $(APPLE)/boot/,image.obj memory_map.obj apple.obj fdt.obj \
		layout.obj preflight.obj report.obj)
$(APPLE)/boot/main.obj $(APPLE)/boot/memory_map.obj: $(APPLE_HEADERS)
$(APPLE)/boot/%.obj: boot/uefi/%.c $(APPLE_HEADERS) $(LOADER_DEPS)
	mkdir -p $(@D)
	$(CLANG) $(EFI_apple-silicon) $(CFLAGS) -c $< -o $@

$(DIAG): $(APPLE)/boot/diagnose.obj $(APPLE_SHARED)
$(SMOKE): $(APPLE)/boot/main.obj $(APPLE)/boot/enter.obj $(APPLE_SHARED)
$(DIAG) $(SMOKE):
	mkdir -p $(@D)
	$(LLD_LINK) /machine:arm64 /subsystem:efi_application /entry:efi_main \
		/nodefaultlib /timestamp:0 /map:$(APPLE)/$(@F).map /out:$@ $^

# Pair the loader with this exact PT_LOAD, including the ELF entry offset.
$(APPLE)/boot/image.obj: $(APPLE_KERNEL)
$(APPLE)/boot/image.obj: EFI_apple-silicon += -DSMOKE_CRC=$$($(PYTHON) -c \
	'import sys,zlib; k=open(sys.argv[1],"rb").read(); size=int.from_bytes(k[96:104],"little"); print(hex(zlib.crc32(k[:size])))' $(APPLE_KERNEL))

$(APPLE)/hanza.img: $(APP_apple-silicon) $(SMOKE) $(APPLE_KERNEL) tools/image.sh
	sh tools/image.sh $< $@ $(APPLE_KERNEL) $(DIAG)

$(APPLE)/parent.efi: tools/apple_parent.c tools/test_tree.h $(LOADER_DEPS)
	mkdir -p $(@D)
	$(CLANG) $(EFI_arm64) $(CFLAGS) -Iboot/uefi -c $< -o $(APPLE)/parent.obj
	$(LLD_LINK) /machine:arm64 /subsystem:efi_application /entry:efi_main \
		/nodefaultlib /timestamp:0 /out:$@ $(APPLE)/parent.obj

$(APPLE)/test-guards: tools/test_apple.c tools/test_tree.h $(APPLE_HEADERS) boot/uefi/memory_map.c \
		boot/uefi/fdt.c boot/uefi/layout.c $(LOADER_DEPS)
	mkdir -p $(@D)
	$(CLANG) -std=c11 -O2 -Wall -Wextra -DHANZA_APPLE_SMOKE -Iinclude -Iboot/uefi $(filter %.c,$^) -o $@

test-apple-silicon: apple-silicon $(APPLE)/hanza.img $(APPLE)/test-guards $(APPLE)/parent.efi
	$(APPLE)/test-guards
	$(PYTHON) -B tools/test_apple.py $(BOOT_arm64) -smp 1 -display none -net none

image: $(IMAGES)
image-arm64 image-x86_64: image-%: build/%/hanza.img

build/arm64/hanza.img: $(APP_arm64)
build/x86_64/hanza.img: $(APP_x86_64)
$(IMAGES): build/%/hanza.img: build/%/esp/EFI/HANZA/hanza.kernel tools/image.sh
	sh tools/image.sh $(APP_$*) $@

build/arm64/accident/hanza.img: $(APP_arm64)
build/x86_64/accident/hanza.img: $(APP_x86_64)
$(ACCIDENT_IMAGES): build/%/accident/hanza.img: build/%/accident/hanza.kernel tools/image.sh
	sh tools/image.sh $(APP_$*) $@ build/$*/accident/hanza.kernel

accident-arm64 accident-x86_64: accident-%: build/%/accident/hanza.img
	$(PYTHON) -B tools/test_accident.py $* $(QEMU_BOOT)

run: run-arm64
run-arm64 run-x86_64: run-%: build/%/hanza.img
	$(QEMU_BOOT) -m 512M -drive if=virtio,readonly=on,format=raw,file=$< \
		-chardev stdio,id=console,mux=on,logfile=build/$*/serial.log \
		-serial chardev:console -monitor chardev:console

test-memory: build/test-memory
	./$<

build/test-memory: tools/test_memory.c boot/uefi/memory_map.c kernel/pmm.c \
		boot/uefi/memory_map.h include/boot.h include/physical.h kernel/pmm.h Makefile
	mkdir -p $(@D)
	$(CLANG) -std=c11 -O2 -Wall -Wextra -Iinclude -Iboot/uefi -Ikernel $(filter %.c,$^) -o $@

test: test-arm64 test-x86_64
test-arm64 test-x86_64: test-%: build/%/hanza.img build/%/accident/hanza.img \
		build/%/context-fault/hanza.kernel test-memory
	$(PYTHON) tools/test_boot.py $* $(QEMU_BOOT)
	$(PYTHON) -B tools/test_accident.py $* $(QEMU_BOOT)

utm: $(IMAGES)
	$(PYTHON) tools/update_utm.py $(ARCHES)

utm-arm64 utm-x86_64: utm-%: build/%/hanza.img
	$(PYTHON) tools/update_utm.py $*

clean:
	rm -rf build
