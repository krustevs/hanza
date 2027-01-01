<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/assets/hanza-header-dark.png">
  <source media="(prefers-color-scheme: light)" srcset="docs/assets/hanza-header-light.png">
  <img alt="Hanza kernel" src="docs/assets/hanza-header-light.png">
</picture>

🇺🇸 **English** / [🇷🇺 Русский](README.ru.md)

Hanza is one experimental [microkernel](docs/adr/0001-microkernel.md)
project for [ARM64 and x86-64](docs/adr/0003-parallel-architectures.md).
ARM64 is the primary development target. On both architectures the
[UEFI loader](boot/uefi/main.c) reads a separate `hanza.kernel`, exits
Boot Services and transfers control to [the kernel](kernel/main.c).

## Quick start on Apple silicon

With Xcode Command Line Tools, Homebrew and Python 3 available, run
these commands from the repository root.

```sh
brew install lld mtools qemu
make test
```

For each architecture QEMU boots the disk image, then checks that the
loader rejects a truncated kernel on a separate copy. UTM is optional. To follow the
successful path yourself, run `make run` or `make run-x86_64`. On ARM64
you should see the following lines.

```text
Hanza load.efi (ARM64)
hanza.kernel loaded
Hanza kernel entered
Press Enter to shut down.
```

Press **Enter** to shut down, or **Ctrl+A** then lowercase **x** to quit QEMU.

| Task | Both architectures | ARM64 | x86-64 |
| --- | --- | --- | --- |
| Build loaders and kernels | `make` | `make arm64` | `make x86_64` |
| Build boot disks | `make image` | `make image-arm64` | `make image-x86_64` |
| Boot in the terminal | — | `make run` or `make run-arm64` | `make run-x86_64` |
| Test in QEMU | `make test` | `make test-arm64` | `make test-x86_64` |
| Refresh stopped UTM VMs | `make utm` | `make utm-arm64` | `make utm-x86_64` |

## Boot targets

| Target | Output directory | UEFI fallback path | QEMU on Apple silicon |
| --- | --- | --- | --- |
| ARM64 | `build/arm64/` | `/EFI/BOOT/BOOTAA64.EFI` | `virt`, `host`, HVF |
| x86-64 | `build/x86_64/` | `/EFI/BOOT/BOOTX64.EFI` | `q35`, `max`, TCG |

Each build has its own `esp/` tree, `hanza.img` disk and serial logs.
Both guests use EDK II. These tests establish functional behavior in
QEMU. Physical hardware support and performance remain unverified.
See [hardware independence](docs/adr/0002-hardware-independence.md).

## From firmware to kernel

1. UEFI runs the fallback file above. It is a copy of `/EFI/HANZA/load.efi`.
   The old UEFI application has become the loader. There is only one EFI step.
2. [The loader](boot/uefi/image.c) opens `/EFI/HANZA/hanza.kernel` on the
   same volume. This build uses a [position-independent ELF64 file](kernel/kernel.ld)
   with one read/execute segment and no relocations. The loader checks the
   CPU, layout, size and entry offset, asks UEFI for free pages and reads the
   segment there. The entry address is the allocated base plus the ELF entry
   offset. These checks assume a trusted build and do not authenticate code.
3. [The loader](boot/uefi/main.c) reserves boot data and a 16 KiB stack,
   finishes file and console work, then calls `GetMemoryMap` followed by
   [`ExitBootServices`](https://uefi.org/specs/UEFI/2.10_A/07_Services_Boot_Services.html#efi-boot-services-exitbootservices).
   The key identifies that snapshot of memory. If it is stale, the loader
   gets a fresh map and tries again. Success ends access to Boot Services.
4. A short [ARM64](boot/uefi/arch/arm64.S) or [x86-64](boot/uefi/arch/x86_64.S)
   routine masks interrupts, switches stacks and passes [boot data](include/boot.h)
   in `x0` or `rdi`. ARM64 also synchronizes instruction and data caches.
   Both ports retain the existing mappings. The image layout and handoff
   are private to this experiment. No stable ABI or address model is set.
5. [`kernel_entry`](kernel/main.c) checks the map metadata and prints
   `Hanza kernel entered`. In the terminal the kernel polls the
   [virt PL011](kernel/platform/virt.c) or [q35 COM1](kernel/platform/q35.c)
   itself. For graphical guests it writes [pixels](kernel/display.c)
   directly into the framebuffer described by the loader.

## Graphical VMs

For the graphical VMs, follow the [UTM guide](docs/utm.md). With both VMs
stopped, run `make test && make utm`. Press **Play** on **Hanza** (ARM64)
or **Hanza x86-64**, then press **Enter** at the loader prompt. The kernel
shows its message for eight seconds and powers off the guest. Each VM
keeps its own disk outside the repository.
`make clean` removes `build/` and leaves both VMs intact.
