# Apple silicon ARM64 handoff experiment

🇺🇸 **English** / [🇷🇺 Русский](apple-silicon.ru.md)

**Offline preparation only.** The first intended machine is the
[15-inch MacBook Air M3, Mac15,13](https://support.apple.com/en-us/102869).
Neither the physical Mac nor its m1n1/U-Boot stack has been tested with
this payload. [ADR-0004](adr/0004-apple-silicon-boot.md) requires a
separate future native Hanza loader that takes control directly from iBoot.

## Build and test without a device

Use the [reference build tools](../README.md) including Python 3 and an
ARM64-capable `llvm-objdump` or `objdump`. From the repository root run

```sh
make apple-silicon
make test-apple-silicon
```

The first command builds the reproducible file tree under
`build/apple-silicon/esp/`. Its three files belong together.

| Path on a future FAT32 EFI System Partition | Contents |
| --- | --- |
| `/EFI/BOOT/BOOTAA64.EFI` | AArch64 fallback copy of the Hanza loader |
| `/EFI/HANZA/load.efi` | Same PE32+ EFI application |
| `/EFI/HANZA/hanza.kernel` | Separate Hanza ELF64 kernel for this experiment |

Keep the reference ARM64 disk and its kernel away from physical hardware.
The [loader](../boot/uefi/image.c) opens the kernel read-only on its own
volume. It checks the ELF layout and the build-time CRC32 of the loadable
segment to catch accidental mixing. Use trusted files. CRC32 does not
authenticate them.

The second command packs a disposable local `build/apple-silicon/hanza.img`
with [mtools](../tools/image.sh). FAT timestamps and volume IDs may vary.
Neither command installs anything, mounts a volume, writes a physical
device or updates UTM. The [host tests](../tools/test_apple.c) exercise
unsupported CPU states, translations, pixel masks, geometry and memory
reservations. The [QEMU test](../tools/test_apple.py) checks the FAT
contents, PE and ELF entries, linked objects and disassembly for known
virtual device and power paths. It boots the actual read-only files
under EDK II on `virt` with no network.

- The first display run uses the usual ARM64 accelerator (HVF on Apple
  silicon). The second uses TCG with virtualization enabled to exercise
  EL2. The harness sends Enter, compares the kernel segment in guest RAM
  and every pixel of the screen, including any local artwork, then checks
  the masked halt loop twice.
  See `display-efi.png`, `display-kernel.png` and the corresponding
  `el2-*.png` files in `build/apple-silicon/`.
- Two further boots must fail before handoff, one without GOP and one with
  a modified kernel on a temporary copy. QMP closes these disposable guests.
  The results cover only the tested EFI environments.

The [optional local grid](utm.md#optional-local-artwork) appears above the
message at integer scale on black, without animation or a countdown.
Without `local-display/sprite.txt` the message stays centered. Keep local
kernels, images and captures containing private artwork out of Git.

## What the screens mean

1. **Still in firmware.** Look for `Apple Silicon EFI preflight` with EL and
   granule, `hanza.kernel loaded` and the GOP prompt. The keyboard still
   belongs to UEFI. Enter requests final validation and exit.
2. **Kernel execution.** Only after a successful `ExitBootServices` (EBS),
   cache synchronization and a private stack switch can the
   [kernel entry](../kernel/platform/apple.c) draw
   `Hanza kernel entered / Apple Silicon` on black. It cleans the buffer
   to the point of coherency and waits in a masked WFI loop. The label
   identifies this build. It does not detect hardware or certify M3 support.

A preflight message alone, a blank screen or a firmware error is a failed
trial. Before the first EBS attempt the loader can return an error. A stale
key requires a new map and new checks. After an exit attempt the loader
never returns to the console. On successful exit it masks DAIF and sets
[stop-only vectors](../boot/uefi/arch/arm64.S) before rechecking translation.
An unsupported post-exit state or fault stops without a success message.

## Assumptions and limits

- [Apple's boot sequence](https://support.apple.com/en-euro/guide/security/secac71d5623/web)
  and [per-OS policy](https://support.apple.com/en-euro/guide/security/sec7d92dc49f/web)
  remain in place. In the temporary [Asahi boot chain](https://asahilinux.org/docs/alt/boot-process-guide/)
  m1n1 handles early initialization and derives a flattened device tree
  (FDT) using Apple's device tree. [U-Boot](https://asahilinux.org/docs/sw/u-boot/)
  supplies UEFI and forwards the FDT. Hanza uses UEFI services for files,
  the console, GOP and allocations. It does not consume the
  [DTB configuration table](https://uefi.org/specs/UEFI/2.11/04_EFI_System_Table.html#devicetree-tables),
  infer free memory from the tree or probe devices. No third-party code,
  firmware or device trees are bundled.
- [AArch64 UEFI](https://uefi.org/specs/UEFI/2.11/02_Overview.html#aarch64-platforms)
  can enter at EL1 or EL2. The [preflight](../boot/uefi/apple.c) checks
  the current level, SP selection, MMU, caches, little endian operation
  and active TTBR0 granule. It accepts only the checked 4 KiB subset.
  EFI allocation units and the host OS page size cannot establish the
  active translation granule. No EL change or page table replacement occurs.
- The shared [map checks](../boot/uefi/memory_map.c) retain all loader
  allocations, including the map, bitmap and table workspace. Only the
  image, boot record, stack and framebuffer are needed by this kernel.
  [Boot Services](https://uefi.org/specs/UEFI/2.11/07_Services_Boot_Services.html)
  must accurately describe and reserve live memory. Require loader code
  without reported XP, loader data and complete reserved coverage of GOP
  (`EfiReservedMemoryType`). Reject holes under GOP, other owners and
  runtime overlap. AT checks identity translations and normal RAM access
  before and after EBS, including writes to the stack and framebuffer.
  AT cannot prove instruction fetch permission. The experiment depends on
  executable loader code and firmware preserving live mappings and scanout.
- [GOP](https://uefi.org/specs/UEFI/2.11/12_Protocols_Console_Support.html)
  must expose a linear, writable buffer of at most 64 MiB, at least
  320 × 200, with a valid stride and extent. Accept RGBx/BGRx or the exact
  X2R10G10B10 bit mask. The boot record does not distinguish BGRx from
  the 10-bit layout. Drawing uses only the low 24 bits to keep reserved
  bits clear. Grays and white on RGBx/BGRx can look cyan on X2R10G10B10.
  Blt-only output, unknown masks and Device mappings fail. The actual
  U-Boot descriptors, pixel layout and display persistence remain unknown.
- The [private boot record](../include/boot.h) retains its layout. This
  optional entry links only the early kernel and shared drawing code.
  PMM, HVMM, exception probes, IRQ tests and the countdown remain
  on the [reference targets](../README.md). No GIC, PL011, PSCI, AIC,
  timer, USB, GPU, PCIe, NVMe, poweroff or restart driver runs in this kernel.

## Before any physical trial

1. Stop at the current storage blocker. At planning time there was no
   Asahi installation, about 15.5 GB free and no permitted APFS shrink.
   Make and verify an independent backup and recovery plan. Free space,
   then recheck actual shrinkable space, current installer requirements
   and the recommended macOS reserve. Leave the machine unchanged if any
   prerequisite fails.
2. Recheck [M3 support](https://asahilinux.org/2026/09/m2-episode-1/),
   the exact firmware and [UEFI-only layout](https://asahilinux.org/docs/platform/open-os-interop/).
   The bridge needs internal per-OS boot components and a paired internal
   ESP. External media alone cannot provide them. Agree explicitly on a
   separate installation, boot, halt recovery and return-to-macOS plan
   before any partition, policy, media or startup changes.
3. Only in that approved trial, verify the bridge and the external test
   medium separately. Use the complete EFI directory on a dedicated
   external FAT32 ESP selected through U-Boot. Keep the internal ESP and
   the bridge files intact. Record both screens and the exact versions.
   Stop on any mismatch and follow the agreed recovery plan. No automatic
   shutdown or reboot is available.
