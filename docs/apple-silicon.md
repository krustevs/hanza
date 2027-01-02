# Apple silicon ARM64 diagnostics and handoff experiment

🇺🇸 **English** / [🇷🇺 Русский](apple-silicon.ru.md)

**The first physical diagnostic ran. Physical kernel entry remains NO-GO.**
On 2 January 2027 at 16:03 MSK, `diagnose.efi` ran on a
[15-inch MacBook Air M3](https://support.apple.com/en-us/102869).
Only the diagnostic ran. [ADR-0004](adr/0004-apple-silicon-boot.md)
keeps m1n1 and U-Boot temporary. The future native loader must take
control directly from iBoot. [ADR-0005](adr/0005-platform-support-matrix.md)
requires separate hardware verification.

## What the first run established

The two local console photographs and the operator's return check cover
Mac15,13 / J615AP / T8122, macOS 27.3.1 (26C91), mBoot-20457.61.4,
Asahi installer 0.9.2 UEFI-only and U-Boot 2026.07-asahi-v2026.07-3.
The trial used an existing separate 2.5 GB APFS allocation and 500 MB ESP.
The operator loaded `/EFI/HANZA/diagnose.efi` with `fatload` and used
`bootefi` without a DT argument. These are observations from one boot.
Addresses may move.

| Evidence | Observed value |
| --- | --- |
| CPU | EL2, MMU on, 4 KiB TTBR0, CPU PASS |
| Kernel file | ELF magic 7f454c46, class 2, data 1, version 1, machine 183, ELF and CRC PASS |
| GOP | 2880 × 1800, reported 2880 pixels per row, base `0x103e0c70000`, aperture `0x13c6800`, bounds PASS |
| Pixel format | 2, X2R10G10B10, R/G/B/X masks `3ff00000/ffc00/3ff/c0000000` in hex, unsupported |
| EFI | Map PASS, v1, 31 entries of 40 bytes. Data type 2, ELF type 1, GOP interface type 3. No pixel overlap line in the transcript |
| DTB | `invalid`, 114688 bytes at `0x103d81a2000`, type 9, `0x1f` EFI pages, attribute `0x8` |
| Return | NO-GO. After Esc the operator saw U-Boot status 3 and a responsive prompt. macOS booted normally and was again the default |

In the [first build](https://github.com/krustevs/hanza/blob/3d1694f40969c3c9c6c3fbc6dea69070c8cbcbe8/boot/uefi/preflight.c),
the failed mode check short-circuited EFI ownership, mappings and the
virtual layout check. Their old FAIL labels mean **untested** here.
The interface descriptor describes metadata. The missing GOP overlap
line suggests a gap if the transcript is complete. In that build,
`invalid` with a nonzero DTB size implies that the header and whole-span
access checks passed and the parser rejected the blob. The transcript
cannot identify the field or establish tree corruption. The recorded
status 3 means EFI_UNSUPPORTED. The explicit cancellation branch returns
21 (EFI_ABORTED). How the physical console delivered Esc remains open.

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
  and shows any omission count. FAIL means a check ran and rejected the
  input. SKIPPED means a prerequisite was missing. Neither permits entry.
- `GOP-if` is the protocol object. `GOP` marks pixel aperture overlaps.
  For a bounded nonempty span, even with an unsupported format, `hits`
  counts intersecting descriptors, `overlap` counts all covered bytes,
  `eligible` counts type 0 bytes passing the attribute filter and `gap` counts uncovered bytes.
  These byte counts are hex. With zero hits, look for the closest map
  boundaries. Loader checks and AT probes retain their prerequisites.
  DT/GOP comparisons only compare reported values.
- `stage` identifies a missing or unsafe EFI input. `EFI-RAM` means the
  single-descriptor test failed and `AT-read` means the subsequent
  translation check failed. After a readable header, record version,
  last compatible version, total bytes (decimal), reserve offset and
  structure/strings offset+length (hex). A parser `code` includes the
  blob-relative hex byte offset of the failing field, token or checked
  boundary and the nesting depth. A reservation list without a terminator
  points to the header offset field. No property text, arbitrary bytes
  or partial ranges are printed on rejection.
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
   access, including write permission for stack and video. AT issues
   translation queries without storing to the tested pages. It cannot
   prove instruction fetch permission or that scanout persists.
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
   limits input to 2 MiB, 32 levels, 127-byte property names and 64 reported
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

## Bridge source audit

The [installer catalog](https://github.com/AsahiLinux/asahi-installer-data/blob/1a484549e1f2b74796ddeb86351d02a7a7762ec3/data/installer_data.json)
and [build recipe](https://github.com/AsahiLinux/asahi-installer/blob/v0.9.2/.github/workflows/uefi-only-build.yaml)
identify a [public UEFI-only archive](https://cdn.asahilinux.org/os/uefi-only-20261002-asahi-7.1.13-2.zip).
Its stage-two marker is `8095415` (m1n1 v1.9.9) and its U-Boot banner
matches the run. The installed stage-two binary and live DT were not
read for this audit. The source paths below describe a candidate chain.

1. [J615](https://github.com/AsahiLinux/linux/blob/asahi-7.1.13-2/arch/arm64/boot/dts/apple/t8122-j615.dts#L12-L19)
   lists the board, SoC and ARM platform. The [shared tree](https://github.com/AsahiLinux/linux/blob/asahi-7.1.13-2/arch/arm64/boot/dts/apple/t8122-jxxx.dtsi#L21-L49)
   has two address and two size cells under chosen and a disabled
   framebuffer with `apple,simple-framebuffer` followed by `simple-framebuffer`.
   The public 63584-byte J615 blob still has zero-sized placeholders.
   Local libfdt accepts its structure. Hanza stops at `range.empty`.
   It is an input to firmware, distinct from the EFI copy.
2. [m1n1](https://github.com/AsahiLinux/m1n1/blob/809541515659bf4e504807fd72bc0a539be5eee7/src/kboot.c#L69-L106)
   can shift the base and reduce height for an obscured display.
   [dt_set_fb](https://github.com/AsahiLinux/m1n1/blob/809541515659bf4e504807fd72bc0a539be5eee7/src/kboot.c#L180-L243)
   sets reg size to byte stride times adjusted height, supplies dimensions
   and format (depth 30 gives x2r10g10b10) and removes status. It expects
   the display outside [usable RAM](https://github.com/AsahiLinux/m1n1/blob/809541515659bf4e504807fd72bc0a539be5eee7/src/kboot.c#L379-L481).
   The [display carveout path](https://github.com/AsahiLinux/m1n1/blob/809541515659bf4e504807fd72bc0a539be5eee7/src/kboot.c#L1986-L2073)
   has no T8122 match and returns before the VRAM helper. Reservations for
   [m1n1 and the tree](https://github.com/AsahiLinux/m1n1/blob/809541515659bf4e504807fd72bc0a539be5eee7/src/kboot.c#L2820-L2834)
   give no evidence of display ownership.
3. [U-Boot simplefb](https://github.com/AsahiLinux/u-boot/blob/asahi-v2026.07-3/drivers/video/simplefb.c#L20-L85)
   reads reg, geometry, byte stride and format. [GOP](https://github.com/AsahiLinux/u-boot/blob/asahi-v2026.07-3/lib/efi_loader/efi_gop.c#L480-L558)
   takes the platform size, uses the platform base or configured copy
   base, publishes the observed masks for X2R10G10B10 and sets pixels per
   scanline to **width**. The observed 20736000 bytes equal 2880 × 1800 × 4.
   This is consistent with 11520 bytes per row. The actual pitch and
   persistence of scanout remain unverified.
4. [T8122 page tables](https://github.com/AsahiLinux/u-boot/blob/asahi-v2026.07-3/arch/arm/mach-apple/board.c#L738-L751)
   describe normal non-cacheable, execute-never display memory. The
   [mapping code](https://github.com/AsahiLinux/u-boot/blob/asahi-v2026.07-3/arch/arm/mach-apple/board.c#L1020-L1064)
   rounds the chosen range to 4 KiB and identity maps it. EFI accounting
   is separate. [DT reservations](https://github.com/AsahiLinux/u-boot/blob/asahi-v2026.07-3/lib/efi_loader/efi_dt_fixup.c#L26-L130)
   request type 0 for memreserve and enabled no-map children, type 4 for
   other enabled children with reg (first tuple). [EFI rounds to pages](https://github.com/AsahiLinux/u-boot/blob/asahi-v2026.07-3/lib/efi_loader/efi_memory.c#L373-L393).
   Failures can be logged and skipped. A GOP mapping alone establishes
   neither type 0 coverage nor safe use.
5. Without an explicit tree [bootefi](https://github.com/AsahiLinux/u-boot/blob/asahi-v2026.07-3/cmd/bootefi.c#L165-L174)
   requests the internal source. [EFI preparation](https://github.com/AsahiLinux/u-boot/blob/asahi-v2026.07-3/lib/efi_loader/efi_helper.c#L483-L618)
   tries `fdt_addr` then `fdtcontroladdr`, copies into padded ACPI reclaim
   pages, applies fixups and installs the configuration table. The
   [size adjustment](https://github.com/AsahiLinux/u-boot/blob/asahi-v2026.07-3/boot/fdt_support.c#L747-L793)
   can leave the total smaller than the allocation. The 28-page DTB
   inside 31 pages is plausible. Its contents remain unknown.

## Parser evidence and reproduction

[DTSpec 0.4 §2.3.1](https://github.com/devicetree-org/devicetree-specification/blob/v0.4/source/chapter2-devicetree-basics.rst)
defines compatible as a string list. The original equality test missed
the fallback entry. The corrected parser checks bounded, nonempty list
members. This fixes identification and does not explain `invalid`.

[Chapter 5](https://github.com/devicetree-org/devicetree-specification/blob/v0.4/source/chapter5-flattened-format.rst)
recommends block order, allows free space and requires a final END exactly
at the structure boundary. Diagnostics also handle disjoint reordered
blocks and later versions declaring compatibility 16 or 17. The virtual
gate still requires canonical 17/16 and the original single strings.
Alignment is 8 for reservations, 4 for structure and unrestricted for
strings. Reservation pairs are big-endian u64, disjoint, terminated by
two zeros. Tokens 1, 2, 3, 4 and 9 mean begin, end node, property, NOP
and END. Properties precede children. Empty properties are allowed.
Only one or two cells per address and size are decoded for reported
ranges. Missing, translated or ambiguous evidence cannot admit a boot.

A host comparison with libfdt 1.8.1 and ASan/UBSan accepted gaps, lists,
NOPs and reordered disjoint blocks in both readers. Both rejected
truncation and a missing END. `fdt_check_full` also accepted some bad
inputs, including nonzero token padding, overlapping strings and an
early END. Hanza keeps rejecting those. The [libfdt setters](https://github.com/AsahiLinux/u-boot/blob/asahi-v2026.07-3/scripts/dtc/libfdt/fdt_rw.c#L235-L289)
copy the value or name without necessarily clearing its rounded tail.
The same applies to [m1n1's copy](https://github.com/AsahiLinux/m1n1/blob/809541515659bf4e504807fd72bc0a539be5eee7/src/libfdt/fdt_rw.c#L235-L289).
Padding is one hypothesis to test on the Mac. No libfdt code enters EFI.

The [test parent](../tools/apple_parent.c) restricts file access on
return paths to one read-only kernel open and checks both closes. Each
EL exercises 38 returns including a simulated 10-bit GOP outside guest
RAM, a short EFI span, duplicate DTB, future version and bad padding.
The [optional U-Boot test](../tools/test_apple_uboot.py) runs the real
diagnostic with `fatload nvme 0:4` and `bootefi` on a disposable read-only
image with only the diagnostic and kernel. Debian QEMU ARM64 U-Boot
2026.10-rc5-1 on TCG EL2 reported no GOP and `prop.padding` at 0x83.
Enter returned 3 and Esc 21. Both prompts responded. This firmware tried
and failed to persist its own EFI variables before starting the app.
The diagnostic makes no such request. This is separate from Asahi.

To repeat the extra checks after `make test-apple-silicon`, supply host
libfdt and a QEMU ARM64 firmware image with NVMe and bootefi support.

```sh
clang -std=c11 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all \
  -DHANZA_APPLE_SMOKE -DCOMPARE_LIBFDT -Iinclude -Iboot/uefi \
  tools/test_apple.c boot/uefi/memory_map.c boot/uefi/fdt.c boot/uefi/layout.c \
  -L/opt/homebrew/lib -lfdt -o build/apple-silicon/compare
build/apple-silicon/compare
python3 -B tools/test_apple_uboot.py /path/to/qemu_arm64/u-boot.bin
```

## Proposed repeat diagnostic

Local build fingerprints (SHA-256). Toolchains and local artwork can
change them. The last two rows form the original pair.

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| Stage 14 diagnose.efi | 23552 | `0cb8e660aeaba0d712529bb6fc312aa7d273a8e2f4e988eb2a074b008fbcbb29` |
| First diagnose.efi | 17920 | `735a5cc2c7d7465eee82f9a2fd6b1e62e998de5b91b0268f443ff391ad6d0e7e` |
| Unchanged hanza.kernel | 4128 | `a6df3b9ce7bf719784bf517fafcddd787cd8918262b49ce0bfd45ac2bb82ab51` |

1. Wait for independent review and separate explicit approval for any
   physical copy or run. Verify the existing kernel, old diagnostic, new
   diagnostic, backup, return path and macOS default. Stop on a mismatch.
2. The proposed change is **only diagnose.efi** at the existing manual
   path. Preserve a rollback copy. Leave load.efi, fallback, partitions,
   bridge and policy untouched. Confirm the volume independently before
   using the previously verified manual entry. Never assume device numbers
   or addresses persist.
3. Record every page privately, including the first error code, offset,
   DTB header, DT/GOP comparisons where available, descriptor intersections
   and skip reasons. Finish with Enter or cancel with Esc. Record the
   actual return, confirm the prompt and normal macOS default boot.
   Stop here even if every comparison passes. No physical handoff is approved.
