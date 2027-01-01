# Synchronous exceptions and HANZA ACCIDENT

🇺🇸 **English** / [🇷🇺 Русский](exceptions.ru.md)

A synchronous exception comes from the current instruction. A store to a
read-only page is one example. An external interrupt can arrive between
instructions when a device needs attention. This experiment handles the
first case on one CPU, with external interrupts masked.

## See the accident screen safely

1. Open Terminal in the repository root. Use the [quick start](../README.md#quick-start-on-apple-silicon)
   tools. UTM can stay closed.
2. Run either pair of commands below on macOS. The first command builds
   a separate kernel and disk in the selected architecture's `accident/`
   directory. Wait for both tests to pass. The second opens the captured
   screen. QEMU runs without a desktop window.

```sh
make accident-arm64
open build/arm64/accident/accident.png
```

```sh
make accident-x86_64
open build/x86_64/accident/accident.png
```

3. Look for **HANZA ACCIDENT**, the reason, architecture, code, saved PC,
   address `0x4000000000` and **System halted.** ARM64 reports a data abort
   (`0x25`), x86-64 a page fault (`0xe`). The PC can change with the build
   and load address. It identifies the load instruction. The address below
   it identifies the page that instruction tried to read.
4. In the same directory, compare `display.log` with `serial.log`. Both
   runs first pass the normal probes. The first guest, with serial only,
   then repeats the breakpoint without permission to return. It has no
   memory fault address. The second guest has ramfb on ARM64 or VGA on
   x86-64. The [test](../tools/test_accident.py) sends Enter to the loader
   and the kernel repeats an unmapped read without permission to return.
   The PNG comes directly from this virtual screen.
5. The test compares the reported PCs to the kernel load base plus linker
   map offsets. It samples CPU state twice in the halt loop, checks that
   output stays unchanged and quits each disposable QEMU through its
   monitor. See `serial-registers.log` and `display-registers.log`.
   The halted kernel never needs keyboard input.

Only the separate `main.o` built with `HANZA_ACCIDENT_TEST` injects these
failures. Both boots use the test disk read-only. The commands above
leave the regular `hanza.img` and UTM disks alone. Do not import the
accident disk into UTM. To check normal operation, run `make test`, then
follow the [UTM guide](utm.md). The green screen still shuts down after
eight seconds. Nothing here changes the host's boot settings.

## Follow a successful return

Run `make run` or `make run-x86_64` and read the `SYNC` lines. Press
**Enter** at the final prompt to power off. Six absent reads and one
denied write exercise HVMM. A breakpoint then checks the return itself.

| Target | What the CPU and entry code save | Where the probe resumes |
| --- | --- | --- |
| [ARM64](../kernel/arch/arm64.S) | The EL1h synchronous vector saves x0–x30, the original SP, ELR, SPSR, ESR and FAR. | ELR points at [BRK](https://support.arm.com/documentation/ddi0602/2023-12/Base-Instructions/BRK--Breakpoint-instruction-). Only the expected `BRK #9` at the exact site returns via `ERET` to the label four bytes later. |
| [x86-64](../kernel/arch/x86_64.S) | A gate saves RIP, CS, RFLAGS, RSP and SS. Entry normalizes the optional error word, saves the vector and 15 other integer registers and captures CR2. It clears DF for C. | [INT3](https://www.intel.com/content/www/us/en/developer/articles/technical/intel-sdm.html) already saved the following RIP. The handler verifies it and leaves it unchanged for `IRETQ`. |

The [common handler](../kernel/exception.c) requires a matching, single-use
probe request. The architecture must also match the saved instruction
address, cause and processor state. For a memory probe, the operand,
requested address and fault address must agree. Only the designated load and
store can return to a success label. ARM64 keeps the independent
`AT` permission checks. No handler maps a missing page or relaxes protection.

In the log, `code` is the ARM exception class or x86 vector. `detail` is
the ARM syndrome or an actual x86 error word. Only precise translation
and permission aborts with valid FAR, or x86 page faults with CR2, report
`address`. The saved SP and status come from the interrupted code.
`SYNC continued` appears after the test checks integer registers, SP,
stack sentinels, flags and interrupt masks. Both C calls use 16-byte stack
alignment. The kernel uses integer registers only and x86-64 has no red zone.

## Limits

The private frames apply to the current kernel and one stack after the
HVMM handoff. The [timer IRQ test](interrupts.md) runs separately after
the probes, only on normal boots. There is no stable context ABI,
scheduler, user mode, IPC or debugger here.

An unexpected synchronous fault takes a one-way path. Serial output has
bounded waits. The kernel checks the read-only boot record, a second
display description and the pinned mappings before [drawing](../kernel/display.c)
pixels without firmware services. Suspect video is skipped. A second
fault during reporting goes straight to a masked halt via a fallback
vector table on ARM64 or a distinct handler code selector on x86-64.
A broken stack, missing code or unusable translation tables can still
prevent diagnosis. NMI, double faults and machine checks have no recovery.
These are functional tests in virtual machines.
