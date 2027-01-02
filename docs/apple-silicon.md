# Apple silicon ARM64 diagnostics and handoff experiment

🇺🇸 **English** / [🇷🇺 Русский](apple-silicon.ru.md)

**Physical boot is NO-GO.** This is an offline experiment for a future
[15-inch MacBook Air M3](https://support.apple.com/en-us/102869) trial.
The planning snapshot identified Mac15,13 / J615AP / T8122, macOS 27.3.1
and mBoot-20457.61.4. No Hanza EFI application has run on that machine.
[ADR-0004](adr/0004-apple-silicon-boot.md) keeps m1n1 and U-Boot as a
temporary bridge. A future native Hanza loader must take control directly
from iBoot.

## Build without a device

Use the [reference tools](../README.md), Python 3 and an ARM64-capable
`llvm-objdump` or `objdump`. From the repository root run

```sh
make apple-silicon
make test-apple-silicon
```

The first command produces a matched set under `build/apple-silicon/esp/`.

| Path | Role |
| --- | --- |
| `/EFI/BOOT/BOOTAA64.EFI` | Automatic fallback, byte-for-byte copy of **diagnose.efi** |
| `/EFI/HANZA/diagnose.efi` | Standalone EFI report that always returns to its caller |
| `/EFI/HANZA/load.efi` | Explicit smoke test with a separate confirmation and final checks |
| `/EFI/HANZA/hanza.kernel` | ELF64 payload read by both applications |

The second command builds a local FAT32 image with [mtools](../tools/image.sh)
and runs the tests below. Neither command installs software, mounts a
volume, updates UTM or writes to a physical device. Keep reference disks
and the test parent away from hardware. Keep images, screenshots and
kernels with [local artwork](utm.md#optional-local-artwork) private.

## Reading the diagnostic

[diagnose.efi](../boot/uefi/diagnose.c) has no exit-from-Boot-Services
code or kernel trampoline in its link. It uses the EFI text console,
including with no graphics protocol. It requires no Apple serial driver.
**Enter** advances a page or finishes. **Esc** returns early. It has no
automatic handoff. A completed virtual PASS returns EFI_SUCCESS, a
NO-GO returns EFI_UNSUPPORTED and cancellation returns EFI_ABORTED.
Firmware or cleanup faults can return another error. The caller controls
what happens next and may retry the fallback.

- The [reader](../boot/uefi/image.c) opens the kernel read-only on the
  application's own volume. EI magic, class, data, version and machine
  identify the ELF header when available. Expect 7f454c46, 2, 1, 1 and
  183 (AArch64). The bounded single RX segment and its CRC32 must match
  the build. CRC32 catches mix-ups and provides no authentication.
- Record EL, MMU, active TTBR0 granule, all GOP fields, the relevant EFI
  descriptors and the tree summary. GOP stride counts pixels. DT stride
  counts bytes. Bases, apertures, masks, descriptor page counts, attributes
  and DT region sizes are hexadecimal. An EFI page is 4096 bytes. Type 0
  is reserved. The report limits unrelated reserved descriptors to 12
  and shows any omission count. A failed prerequisite can leave subsequent
  checks marked FAIL without probing the resource.
- The [preflight](../boot/uefi/preflight.c) uses EFI allocations and
  disables the boot watchdog while waiting. It closes file handles and
  explicit protocol opens and releases its buffers before returning.
  It does not write the framebuffer directly, follow addresses from DT
  nodes, probe MMIO, save logs, set variables or change boot policy.
  Firmware still implements console output and file access.

## Conditions for a virtual handoff

All checks must agree. No single reservation or descriptor proves that
a device owns a particular range. This build has **no physical profile**.

1. The [CPU check](../boot/uefi/apple.c) accepts an
   [AArch64 EFI](https://uefi.org/specs/UEFI/2.11/02_Overview.html#aarch64-platforms)
   EL1 or EL2 subset with the current stack selection, little endian
   operation, MMU and caches enabled and 4 KiB TTBR0 translation.
   The host page size says nothing about this granule.
2. [EFI descriptors](../boot/uefi/memory_map.c) must be bounded and
   disjoint. Require loader ownership of the image, boot record, stack,
   table pool and map storage, executable loader code without reported
   XP and writable data. Every byte of the GOP aperture must still be
   covered by EfiReservedMemoryType. Reject gaps, conflicting types,
   protected or runtime overlaps. ARM AT checks identity and normal memory
   access, including writes to the stack and video. It cannot prove
   instruction fetch permission or that scanout persists.
3. [GOP](https://uefi.org/specs/UEFI/2.11/12_Protocols_Console_Support.html)
   must describe linear RGBx or BGRx, at least 320 × 200 and at most
   64 MiB. Check address addition, alignment, pitch and row extent before
   use. Blt-only and all mask formats are NO-GO. Exact X2R10G10B10 is
   identified in the report. Supporting it requires a separately reviewed
   pixel format and renderer change. The [boot record](../include/boot.h)
   is unchanged.
4. The [UEFI DTB table](https://uefi.org/specs/UEFI/2.11/04_EFI_System_Table.html#devicetree-tables)
   must be unique. Before reading the configuration array, header or
   whole blob, require a suitable EFI RAM descriptor covering that span
   and check readable normal identity mappings page by page. EFI service
   interfaces and the system table are trusted. The [parser](../boot/uefi/fdt.c)
   handles canonical v17/16 blobs up to 2 MiB, 32 levels and 64 reported
   ranges. It checks block order, offsets, tokens, strings, cells, extent
   arithmetic and termination. It reports supported root memory,
   reservation map, reserved-memory and simple framebuffer data.
   Unreadable, missing, malformed, unsupported or ambiguous evidence blocks
   handoff. DT never supplies allocatable memory.
5. The [virtual profile](../boot/uefi/layout.c) requires
   `linux,dummy-virt`, one covering RAM range, one exact memreserve and
   one active simple framebuffer. Base, aperture, dimensions, byte stride
   and format must match GOP. Extra ranges are outside this profile.
   Width and aperture alone cannot determine pitch.

Only **load.efi** can request handoff. On a passing preflight **Esc**
cancels and only **Enter** continues. There is no timeout. The loader
checks GOP again and repeats validation against the final map before
[ExitBootServices](https://uefi.org/specs/UEFI/2.11/07_Services_Boot_Services.html).
A stale key requires a fresh map and checks. After an exit attempt the
loader never returns to firmware. After successful exit it masks DAIF,
sets [stop-only vectors](../boot/uefi/arch/arm64.S), rechecks mappings,
synchronizes caches and switches stacks. Only the [kernel](../kernel/platform/apple.c)
draws `Hanza kernel entered / Apple Silicon` in monochrome and waits
in masked WFI. No automatic restart or poweroff is available. This path
does not initialize PMM, HVMM, IRQs, AIC or storage drivers.

## What the automated checks establish

[Host checks](../tools/test_apple.c) cover CPU, translation, descriptor
coverage, masks, geometry, truncated and mutated trees and conflicting
reservations. The [QEMU test](../tools/test_apple.py) checks FAT and PE
contents, diagnostic linkage, ELF layout and isolated kernel code. It
boots the actual fallback first. The stock EDK II setup lacks corroborating
evidence and should return NO-GO.

A [test parent](../tools/apple_parent.c) on a disposable read-only copy
starts the same PE files through EFI LoadImage and StartImage. It supplies
a private system table with a [synthetic DT](../tools/test_tree.h) for
800 × 600 ramfb, 3200 bytes per row and a 3 MiB aperture at the guest GOP
base. These are test inputs. They provide no independent hardware evidence.
QMP reads return statuses, intercepted exit counts, page, pool and protocol
balances and a successful post-return allocation from guest RAM. Checks
include PASS, cancellation, bad ELF and CRC, no GOP, invalid tables,
overflow, 10-bit masks, uncertain ownership and a pitch change after Enter.
For the final EL1 and EL2 boots the parent leaves Boot Services intact.
The test verifies the ELF in RAM, every pixel including optional artwork,
and the masked halt twice. EL1 uses the usual ARM64 accelerator and EL2
uses TCG. Inspect `display-*.png`, `el2-*.png` and logs under
`build/apple-silicon/`. Both runs test virtual firmware only.

## Before any physical diagnostic

1. Stop until a separate plan is approved. Recheck available and shrinkable
   space, backup and recovery, exact firmware and bridge compatibility,
   [per-OS policy](https://support.apple.com/en-euro/guide/security/sec7d92dc49f/web)
   and the [UEFI-only layout](https://asahilinux.org/docs/platform/open-os-interop/).
   Earlier planning found no Asahi installation and no permitted APFS shrink.
   External media alone do not establish the internal boot chain.
2. Treat the [m1n1 T8122 path](https://github.com/AsahiLinux/m1n1/blob/809541515659bf4e504807fd72bc0a539be5eee7/src/kboot.c#L1986-L2073),
   J615 tree and [U-Boot](https://asahilinux.org/docs/sw/u-boot/) as
   open questions. A dedicated framebuffer reservation may be absent,
   reported pitch may equal width despite padding, and pixels may be
   10-bit. Actual M3 values and console behavior are unknown.
3. Only during an approved diagnostic trial, use the agreed external
   read-only test volume with **diagnose.efi and its matching kernel only**.
   Select the diagnostic explicitly from a verified U-Boot session with a
   known return path. Leave the internal ESP and bridge files untouched.
   Photograph each page locally, record component versions, return to the
   caller and confirm that its console still responds. Stop on any
   discrepancy. Even a PASS gives no permission to start load.efi.
   Review evidence, ownership and recovery separately before proposing
   any physical kernel trial.
