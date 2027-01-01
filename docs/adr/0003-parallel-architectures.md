# ADR-0003: Parallel ARM64 and x86-64 development

🇺🇸 **English** / [🇷🇺 Русский](0003-parallel-architectures.ru.md)

- Status: Accepted
- Date: 2027-01-01

## Context

Hanza currently begins development on ARM64 using QEMU and an Apple Silicon host. The project aims to work on real ARM64 computers and on contemporary computers based on Intel and AMD x86-64 processors. Waiting until the ARM64 implementation is mature before starting an x86-64 port would allow architecture-specific assumptions to accumulate in the shared kernel.

The development host is ARM64, so native x86-64 hardware is not available for routine local testing.

## Decision

Hanza will be one microkernel project with two target CPU architectures: ARM64 (AArch64) and x86-64. ARM64 remains the primary development target; x86-64 is the second target to be developed in parallel. This decision does not claim that x86-64 support is already implemented, and it does not include legacy 32-bit x86.

- Implement platform-independent kernel logic once. Keep CPU-specific and platform-specific implementation details behind shared interfaces, in accordance with [ADR-0002](0002-hardware-independence.md).
- Develop both architecture ports incrementally. The normal workflow is to establish a fundamental mechanism on ARM64 and then implement the corresponding architecture-specific parts on x86-64 before considering that shared milestone complete.
- Use separate architecture-specific builds, boot artifacts and automated test configurations. Preserve reusable source code, including UEFI code where its interfaces and calling conventions permit.
- Validate both relevant target builds and behavior when completing shared development milestones. Report blocked or unverified ports explicitly; do not claim parity without evidence.
- Retain QEMU ARM64 `virt` as the primary reference environment. Use a UEFI-capable PC-style QEMU machine as the initial x86-64 reference environment, documenting its specific machine, CPU and firmware choices during implementation.
- Use hardware acceleration for ARM64 where available, and QEMU TCG for local x86-64 emulation on Apple Silicon. Emulator tests establish functional behavior, not real-hardware compatibility or representative performance.

## Rationale

- Early support for two instruction sets helps expose accidental assumptions about CPU registers, privilege levels, memory translation and hardware platforms.
- Shared architecture-independent code avoids maintaining two separate operating systems.
- A second target broadens the range of potential users and future supported computers.
- Emulation allows both architectures to be developed and functionally tested on the existing development host.

## Consequences

- Architecture-specific mechanisms require separate implementations and tests, increasing development and maintenance effort.
- The two architecture ports must be kept in step without duplicating shared kernel logic.
- Real-machine support and performance validation still require testing on representative physical ARM64 and x86-64 hardware.
- Additional CPU architectures are outside the scope of this decision.
