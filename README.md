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
Its shared [physical memory manager](kernel/pmm.c) now allocates and
frees 4 KiB blocks of RAM without firmware calls.

## Quick start on Apple silicon

With Xcode Command Line Tools, Homebrew and Python 3 available, run
these commands from the repository root.

```sh
brew install lld mtools qemu
make test
```

This tests synthetic memory maps on the host, then boots each architecture
with 256 and 512 MiB in QEMU and checks rejection of a truncated kernel.
UTM is optional. Run `make run` or `make run-x86_64` to try it yourself.
Here is one ARM64 run with 512 MiB. Addresses and counts can vary.

```text
Hanza load.efi (ARM64)
hanza.kernel loaded
Hanza kernel entered
PMM usable_KiB=486840 ranges=4 reserved_ranges=57 block_bytes=4096 free=121710
PMM allocated=0x40000000 0x40001000 0x40002000 free=121707
PMM reused=0x40001000 unaligned=reject double_free=reject
PMM exhausted=reject reserved=ok restored=121710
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
5. [`kernel_entry`](kernel/main.c) initializes and tests the physical
   memory manager in both modes. In the terminal the kernel reports the
   results and polls the
   [virt PL011](kernel/platform/virt.c) or [q35 COM1](kernel/platform/q35.c)
   itself. For graphical guests it writes [pixels](kernel/display.c)
   directly into the framebuffer described by the loader.

## Physical memory experiment

The [loader](boot/uefi/memory_map.c) reads the version 1 prefix at each
[UEFI descriptor stride](https://uefi.org/specs/UEFI/2.10_A/07_Services_Boot_Services.html#efi-boot-services-getmemorymap).
It sorts physical ranges and rejects invalid lengths, misalignment,
overflow and overlaps. Only ordinary `EfiConventionalMemory` can be used.
It excludes runtime, persistent and special-purpose memory and any range
touching the framebuffer. Holes, unknown types, MMIO, firmware, Loader and
Boot Services memory stay unavailable. This keeps the inherited translation
tables in use, assuming the firmware correctly reports its own allocations.

Before exiting, the loader reserves space for the raw map, the [range
list](include/physical.h) and a bitmap. It verifies that loader memory
covers this storage, the kernel, boot data and stack. Growing the allocation
or retrying a stale key requires a fresh map and a new range list.

After exit, the [PMM](kernel/pmm.c) checks the ranges and clears one bit
per usable block. Only usable RAM contributes to `usable_KiB`. The first
allocation sets bit 0. The next two set bits 1 and 2. Freeing the middle
block clears bit 1 and moves the search back, so the next allocation gets
that address again. The self-test then allocates every block in order,
checks each address against the ranges, verifies refusal at exhaustion and
returns all blocks. Run `make test-memory` for [synthetic cases](tools/test_memory.c).

The experiment runs on one CPU with interrupts masked. The bitmap lives
in loader-provided writable memory under the inherited mappings. The PMM
returns physical numbers, including zero if available, with a separate
success flag. The test never reads or writes the blocks themselves.
The MMU translates virtual addresses and controls access. Its future page
size remains open. A 16 KiB ARM64 mapping could use four consecutive 4 KiB
blocks starting on a 16 KiB boundary. This allocator only hands out single
blocks today.

## Graphical VMs

For the graphical VMs, follow the [UTM guide](docs/utm.md). With both VMs
stopped, run `make test && make utm`. Press **Play** on **Hanza** (ARM64)
or **Hanza x86-64**, then press **Enter** at the loader prompt. The kernel
shows its message for eight seconds and powers off the guest. Each VM
keeps its own disk outside the repository.
`make clean` removes `build/` and leaves both VMs intact.
