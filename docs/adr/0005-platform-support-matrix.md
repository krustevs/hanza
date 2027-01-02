# ADR-0005: Platform support matrix and regression policy

🇺🇸 **English** / [🇷🇺 Русский](0005-platform-support-matrix.ru.md)

- Status: Accepted
- Date: 2027-01-02

## Context

Hanza targets two CPU architectures but must run in several different
hardware and virtual environments. Equal feature readiness on all physical
machines after every milestone would make progress dependent on access to
hardware and on unrelated platform-specific work.

## Decision

Maintain one Hanza kernel project, following
[ADR-0002](0002-hardware-independence.md),
[ADR-0003](0003-parallel-architectures.md) and
[ADR-0004](0004-apple-silicon-boot.md). The following environments are explicit
support goals, not claims of present compatibility.

| Environment | Architecture and boot path | Verification |
| --- | --- | --- |
| Virtual machine on Apple silicon | ARM64, reference QEMU/UTM UEFI | Automated reference tests; UTM updates |
| Physical MacBook Air M3 | ARM64, Apple silicon boot path | Dedicated synthetic tests; separately approved physical trials |
| Physical modern Intel/AMD PC | x86-64, UEFI | Separately planned trials on representative hardware |
| Virtual machine on an x86-64 PC | x86-64, UEFI | Automated QEMU PC reference tests; verify actual hypervisors separately |

Generic ARM64 hardware remains a future support goal, independent of Apple
silicon. Apple silicon is a hardware platform, not a third CPU architecture.
Existing reference targets (ARM64 virt and x86-64 q35) remain mandatory,
including local x86-64 emulation on Apple silicon.

### Regression policy

- Implement common mechanisms once and supply the necessary architecture-specific
  and platform-specific implementations behind shared interfaces.
- After each kernel or loader development milestone, run `make test` and
  `make test-apple-silicon` before `make utm`. Extend applicable tests when
  adding mechanisms. Keep all existing supported behavior working; report
  blocked targets explicitly rather than silently skipping or weakening tests.
- The Apple silicon synthetic suite checks the implemented boot/diagnostic
  behavior and its safety guards. It does not establish physical hardware
  compatibility or imply feature parity with the reference kernels.
- Conduct physical trials at meaningful milestones when hardware and a
  separately approved safe test plan are available. Record the exact target,
  build, results and limitations. Never regard emulator success as evidence
  that a physical target works; do not bypass boot guards to meet a milestone.
- New hardware-specific mechanisms may have different readiness across
  platforms. Keep platform-specific additions isolated; do not require every
  physical machine to support every feature before common work proceeds.

## Consequences

The reference suites provide continuous regression coverage without requiring
a physical reboot on every change. Physical compatibility and performance
still need hardware verification. The native Apple silicon loader remains
mandatory as a future milestone under ADR-0004. This decision sets no
delivery date and does not guarantee support for every PC, Mac or hypervisor.
