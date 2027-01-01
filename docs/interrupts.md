# Hardware timer interrupts

🇺🇸 **English** / [🇷🇺 Русский](interrupts.ru.md)

A timer raises a request when its deadline arrives. The interrupt
controller selects an enabled request and signals the CPU. The CPU saves
a return address and flags, then enters Hanza between instructions.
The kernel saves the remaining registers, identifies the request,
services the timer and tells the controller that handling is complete.
The interrupted loop can now continue with its original registers.

## Follow one boot

Run `make run` or `make run-x86_64`. Look for `SYNC continued`, the HVMM
report, eight `IRQ tick=` lines and the shutdown prompt. Press **Enter**.
In [UTM](utm.md) the same check finishes before the eight-second screen.
The screen still uses its own delay and adds no IRQ text.

1. PMM, HVMM, seven memory faults and BRK or INT3 run with interrupts
   masked. The [accident images](exceptions.md) take their fatal path
   here, before the timer starts. No recovery request remains armed.
2. After vector and controller setup, the [test](../kernel/irq.c) runs
   short assembly loops with CPU interrupts enabled. First the timer
   expires with its output masked. The kernel checks expiration and zero
   deliveries over at least two periods.
3. With the timer unmasked, only the IRQ entry can record a tick. Each
   sample contains the controller ID or vector, interrupted PC, SP,
   status and a live loop counter (`progress`). The PC must be inside
   `irq_begin`–`irq_end`. Progress must increase between ticks. Each loop
   checks its arithmetic, other integer registers, stack and flags after
   returning. The clock limits the wait and never calls the handler.
4. The eighth handler stops the timer. The kernel checks for pending or
   active requests and opens more CPU interrupt windows for at least
   two periods. The count must stay at eight. It closes the windows
   before reporting or drawing. There is no printing inside a timer IRQ.

Divide `elapsed` by `reference_hz` for seconds since the active test
started. At 100 Hz, eight ticks nominally take 80 ms. Each cumulative
time must reach at least 75% of its nominal value. The whole series has
a one-second budget. QEMU can delay, merge or bunch deliveries when
the host deschedules the guest. These bounds check function and catch
storms. They do not measure real-time accuracy or hardware performance.

## How the signal reaches the CPU

### ARM64

The [virt port](../kernel/platform/virt.c) uses the
[Generic Timer](https://developer.arm.com/-/media/Arm%20Developer%20Community/PDF/Learn%20the%20Architecture/Generic%20Timer.pdf)
virtual comparator. It reads `CNTFRQ_EL0` and sets `CNTV_TVAL_EL0` to
one hundredth of that frequency. On the tested [virt](https://www.qemu.org/docs/master/system/arm/virt.html)
machines, HVF exposes GICv3 and default TCG exposes GICv2. The CPU's
GIC system-register feature selects the interface. This is a single-CPU
virt configuration check, with fixed platform addresses and timer PPI 27.

HVMM adds only 4 KiB Device-nGnRnE, non-executable pages for the
distributor and either the v2 CPU interface or the v3 redistributor
control and private interrupt registers. The v3 path requires single
security state, affinity routing and system register access. It wakes
the redistributor and uses Group 1. Shared inputs are disabled, stale
requests cleared and private priorities filtered. Only the timer passes.

The [EL1h IRQ vector](../kernel/arch/arm64.S) at offset `0x280` saves
the same integer context as the synchronous path. The handler reads
IAR, verifies the active ID and timer condition, then moves the deadline
forward from now or stops the source. This lowers the level before
combined EOI and deactivation. Special IDs 1020–1023 get no EOI.
`ERET` restores the unchanged ELR and SPSR.

### x86-64

The [q35 port](../kernel/platform/q35.c) requires enabled MMIO xAPIC
at the expected MSR base. HVMM adds one uncached, non-executable page
each for the local APIC and I/O APIC. Both legacy PICs, all 24 I/O APIC
inputs and unused local sources stay masked. Pending or in-service
vectors at setup fail the test. All 256 IDT gates are installed.

The [local APIC](https://www.intel.com/content/www/us/en/developer/articles/technical/intel-sdm.html)
timer runs with a divisor of 16. Three masked countdowns are measured
against the low 24 bits of the [ACPI PM timer](https://uefi.org/specs/ACPI/6.5/04_ACPI_Hardware_Specification.html)
at 3,579,545 Hz, allowing for wrap. Each estimate uses the actual elapsed
PM ticks. The median supplies the reload for periodic vector `0x40`.
The PM counter generates no test interrupts.

The [interrupt gate](../kernel/arch/x86_64.S) clears IF. Entry clears
DF before calling C on an aligned stack. The probe deliberately sets DF
and carry. The handler checks the APIC in-service bit and writes EOI
after service. Spurious vector `0xff` without that bit needs no EOI.
`IRETQ` restores the interrupted RIP, RSP and flags.

## Evidence and limits

`make test` checks both RAM sizes, compares PCs with linker symbols and
walks the live page tables through QEMU. See `test-serial-256.log` and
`test-serial.log` under each architecture's build directory. TCG also
writes `test-serial.int.log` for 512 MiB. Run
`make test-arm64 ARM64_ACCEL=tcg` for the ARM trace. Near the end,
compare the IRQ return addresses or hardware vector and PCs with the
guest log. Earlier firmware interrupts are unrelated.

Both paths keep nested IRQs masked. Unexpected real IRQs go to
**HANZA ACCIDENT**. Repeated spurious entries are bounded by a masked
halt. This is a private single-CPU boot check with no stable context ABI,
scheduler, user mode, IPC, firmware runtime dependency or physical board
support.
