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
The [physical memory manager](kernel/pmm.c) supplies 4 KiB blocks.
[HVMM](kernel/hvmm.c), the Hanza Virtual Memory Manager (VMM), installs
the kernel's own translation tables and tests two virtual addresses.
The [synchronous exception handler](docs/exceptions.md) returns only from
expected probes. Unexpected faults halt the kernel with **HANZA ACCIDENT**.
A [hardware timer](docs/interrupts.md) then interrupts a running loop
eight times. The kernel checks each return and stops the timer.
Two [kernel tasks](docs/context.md) then take turns on separate stacks
and return control to the original boot context.

Hanza is developed with the assistance of AI coding agents, primarily
OpenAI Codex. The project maintainer determines its direction and approves
major architectural decisions.

## Apple silicon boot experiment

Run `make apple-silicon` for a separate ARM64 EFI directory or
`make test-apple-silicon` for host checks and QEMU. The [M3 experiment](docs/apple-silicon.md)
defaults to `diagnose.efi`, which returns to firmware even on PASS.
Only the virtual smoke profile can reach the kernel through `load.efi`.
Physical boot remains NO-GO. [ADR-0004](docs/adr/0004-apple-silicon-boot.md)
requires a future native Hanza loader taking control directly from iBoot.
The remaining sections describe the two QEMU reference builds.

## Quick start in QEMU on Apple silicon

With Xcode Command Line Tools, Homebrew and Python 3 available, run
these commands from the repository root.

```sh
brew install lld mtools qemu
make test
```

This tests synthetic memory maps on the host, then boots each architecture
with 256 and 512 MiB in QEMU. Separate boots check rejection of a
truncated kernel and detection of a corrupted saved register.
Two extra boots per architecture check the serial and graphical fatal paths.
UTM is optional. Run `make run` or `make run-x86_64` to try it yourself.
Here is one ARM64 run with 512 MiB, omitting seven memory probes
and six intermediate ticks.
Addresses and counts can vary.

```text
Hanza load.efi (ARM64)
hanza.kernel loaded
Hanza kernel entered
PMM usable_KiB=486680 ranges=5 reserved_ranges=57 block_bytes=4096 free=121670
PMM allocated=0x40000000 0x40001000 0x40002000 free=121667
PMM reused=0x40001000 unaligned=reject double_free=reject
PMM exhausted=reject reserved=ok restored=121670
...
SYNC ARM64 BRK code=0x3c detail=0xf2000009 pc=0x45b94ad4 sp=0x45b6dd00 status=0x600003c5
SYNC continued registers=ok stack=ok flags=ok masked=ok
HVMM previous=0x47fff000 root=0x45b6e000 active=0x45b6e000 image=0x45b8e000 bitmap=0x45b64b18
HVMM va=0x4000000000 alias=0x4000001000 pa=0x40000000 read=0x48414e5a41303031
HVMM remap_pa=0x40001000 read=0x48414e5a41303032 original=intact readonly=ok unmap=absent restored=121670
IRQ source=GICv3/CNTV reference_hz=24000000 reload=240000 masked_ticks=480312 masked_irqs=0
IRQ tick=1 id=27 elapsed=240135 progress=33348655 pc=0x45b949dc sp=0x45b6dcb0 status=0x60000345
...
IRQ tick=8 id=27 elapsed=1920836 progress=303038777 pc=0x45b949dc sp=0x45b6dcb0 status=0x60000345
IRQ stopped_ticks=480489 stopped_irqs=0 spurious=0 registers=ok stack=ok flags=ok masked=ok
CTX boot record=0x45b6ddb8 pc=0x45b9694c sp=0x45b6dd00 local=0x45b6dd78 seed=0xace0000000000000
CTX A record=0x45b6de20 pc=0x45b96958 sp=0x45b7af00 local=0x45b7af88 seed=0xace1000400000001
CTX B record=0x45b6de88 pc=0x45b96940 sp=0x45b7bf00 local=0x45b7bf88 seed=0xace2000400000002
CTX order=ABABABAB boot=returned registers=ok canaries=ok masked=ok timer=off free=121670
Press Enter to shut down.
```

Press **Enter** to shut down, or **Ctrl+A** then lowercase **x** to quit QEMU.

| Task | Both architectures | ARM64 | x86-64 |
| --- | --- | --- | --- |
| Build loaders and kernels | `make` | `make arm64` | `make x86_64` |
| Build boot disks | `make image` | `make image-arm64` | `make image-x86_64` |
| Boot in the terminal | — | `make run` or `make run-arm64` | `make run-x86_64` |
| Test in QEMU | `make test` | `make test-arm64` | `make test-x86_64` |
| Capture [HANZA ACCIDENT](docs/exceptions.md) | — | `make accident-arm64` | `make accident-x86_64` |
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
   Both ports initially use the firmware mappings. The image layout and handoff
   are private to this experiment. No stable ABI or address model is set.
5. [`kernel_entry`](kernel/main.c) initializes and tests the physical
   memory manager, then runs HVMM, the breakpoint probe, the timer test and
   the cooperative context switch. In the terminal it reports the results
   and polls the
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
Boot Services memory stay unavailable. Assuming accurate firmware descriptors,
this protects the inherited tables even after the switch.

Before exiting, the loader reserves space for the raw map, the [range
list](include/physical.h) and a bitmap. It verifies that loader memory
covers this storage, the kernel, boot data, stack and HVMM workspace.
Growing the allocation or retrying a stale key requires a fresh map and a new range list.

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
success flag. The PMM self-test leaves block contents untouched.
The MMU translates virtual addresses and controls access. Its future page
size remains open. A 16 KiB ARM64 mapping could use four consecutive 4 KiB
blocks starting on a 16 KiB boundary. This allocator only hands out single
blocks today.

## HVMM virtual memory experiment

The loader reserves 128 KiB for tables, exception data and two task stacks.
Under the [UEFI handoff](https://uefi.org/specs/UEFI/2.10/02_Overview.html), loader
allocations are accessible at their physical addresses. [HVMM](kernel/hvmm.c)
keeps that correspondence for the image (RX), boot data (read-only,
non-executable), stack, range list, bitmap and workspace (RW, non-executable).
It also maps the framebuffer when present, the UART page on virt and the
[interrupt controller pages](docs/interrupts.md). It never casts a PMM
block to a pointer. The old tables and all loader allocations stay reserved.

| Target | Switch and translation checks |
| --- | --- |
| [ARM64](kernel/arch/arm64.c) | Check EL1, then probe inherited translations with `AT`. An [identity-mapped routine](kernel/arch/arm64.S) briefly disables stage 1, sets MAIR, TCR and TTBR0_EL1, disables TTBR1 walks and invalidates cached translations. RAM and ramfb use write-back caching, PL011 uses Device-nGnRnE. |
| [x86-64](kernel/arch/x86_64.c) | Check four-level paging, physical width, NX support and PAT. [Load](kernel/arch/x86_64.S) private exception tables and CR3 with global pages disabled. Enable supervisor write protection and NX. Use write-back PAT for RAM and uncached PAT for VGA, retaining MTRRs. Serial and power management use I/O ports. |

1. In `make run` or `make run-x86_64`, check that `active` (read back
   from the CPU) equals `root` and differs from `previous`.
2. Two virtual pages, `va` and read-only `alias`, initially point to
   `pa`. A store at `va + 0x800` is visible at `alias + 0x800`. HVMM
   removes the first mapping, maps the same VA to `remap_pa` and writes
   a different value. The alias still reads the first value until moved
   to the second block.
3. Each edit invalidates the cached translation via [TLBI](https://documentation-service.arm.com/static/670e4dc89fbc7343d3e4cee1#page=29) or [INVLPG](https://cdrdv2-public.intel.com/782157/325384-sdm-vol-3abcd.pdf#page=156). ARM64 checks access
   with `AT` and `PAR_EL1` first. Both architectures then exercise actual
   memory faults at the two [probe instructions](docs/exceptions.md).
   Both slots must be absent before the blocks are returned. [Automated tests](tools/test_boot.py)
   independently read guest physical memory through QEMU.

HVMM runs on one CPU in one address space with IRQs masked. The two slots, four
levels and 4 KiB pages are temporary. Other ARM64 granules, a permanent
address layout, a user ABI and process isolation remain open.

## Graphical VMs

For the graphical VMs, follow the [UTM guide](docs/utm.md). With both VMs
stopped, run `make test && make test-apple-silicon && make utm`. Press **Play** on **Hanza** (ARM64)
or **Hanza x86-64**, then press **Enter** at the loader prompt. The kernel
shows `Hanza HVMM ready` for eight seconds and powers off the guest. Each VM
keeps its own disk outside the repository.
`make clean` removes `build/` and leaves both VMs intact.
