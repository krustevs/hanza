# Cooperative kernel context switch

🇺🇸 **English** / [🇷🇺 Русский](context.ru.md)

Run `make run` or `make run-x86_64`. After the [eighth timer IRQ](interrupts.md)
and the quiet window, the kernel checks that the timer is stopped and
interrupts are masked. The [C test](../kernel/context.c) runs on one CPU
in the kernel's existing address space. The serial report shows three
saved contexts and `CTX order=ABABABAB boot=returned`.

Boot calls A. A hands control to B, which hands it back to A. Each task
enters C once and resumes three times inside the loop. On its fourth
turn B returns control directly to boot. A stays suspended. Boot checks
both final frames and retires them without restarting either task.
The fixed order belongs to this test. Scheduling policy, preemption,
IPC, user mode, system calls and SMP remain separate work.

## What survives a call

| Port | Saved integer state | First entry |
| --- | --- | --- |
| [ARM64](../kernel/arch/arm64_context.S), [AAPCS64](https://github.com/ARM-software/abi-aa/blob/main/aapcs64/aapcs64.rst#general-purpose-registers) | x19–x29, 16-byte aligned SP and x30 as the continuation PC | The trampoline passes x19/x20 in x0/x1 and calls C with BL. |
| [x86-64](../kernel/arch/x86_64_context.S), [System V](https://www.ucw.cz/~hubicka/papers/abi/node10.html) | RBX, RBP, R12–R15, post-return RSP and RIP | The switch rebuilds the return slot. The trampoline passes RBX/RBP in RDI/RSI. RSP is aligned to 16 before CALL and 8 modulo 16 on entry to C. |

The initial PC is `context_start`. Its two arguments identify the test
and task. An unexpected return from C or restart after the final handoff
halts the CPU. Each later PC comes from a real call to `context_switch`.
This private calling convention excludes volatile registers, arithmetic
flags, FP/SIMD state and address-space changes. Both reference kernels
use `-mgeneral-regs-only`, x86-64 also uses `-mno-red-zone` and keeps DF
clear. Assembly must observe the same restrictions. Revisit the save set
before permitting FP/SIMD or switching at arbitrary instructions. The
[interrupt frame](interrupts.md) has a different purpose.

## Storage and evidence

[HVMM](../kernel/hvmm.c) reserves two consecutive 4 KiB pages after the
tables in its existing 128 KiB loader allocation. It checks capacity and
identity mappings with RW/NX permissions. Both pages remain reserved
until poweroff, including on failure. They never enter PMM or reuse the
two temporary HVMM mappings. The three records live on the boot stack.
The single RX image needs no writable globals. Each task starts 16 bytes
below the end of its page. Distinct canaries at both ends detect damage
but provide no guard-page isolation.

Each turn advances a volatile stack local. The assembly probe keeps the C
caller's registers on that stack and loads a different 64-bit sentinel
into every saved register. Before transfer C validates the target frame
or initial entry. On resumption assembly checks the actual return site,
SP and registers. A bad register returns a failure to boot. An unusable
boot continuation or failed SP check halts instead of attempting a return.

`make test` checks the trace on both RAM sizes. While the guest waits for
Enter, [QMP checks](../tools/test_boot.py) compare the three PCs with the
linker map and read the records, both suspended frames, locals, canaries,
page tables, image and PMM bitmap from guest RAM. The original boot probe
has already returned. A disposable build flips bit 63 of A's saved x24
or R15 after B's second validation. The guest must report failure at
four steps and power off. See `context-fault/serial.log` in each build.
The [Apple silicon smoke test](apple-silicon.md) remains boot-only.
