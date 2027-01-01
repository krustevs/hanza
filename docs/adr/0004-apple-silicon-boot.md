# ADR-0004: Apple silicon boot bridge and native Hanza loader

🇺🇸 **English** / [🇷🇺 Русский](0004-apple-silicon-boot.ru.md)

- Status: Accepted
- Date: 2027-01-02

## Context

The first physical target is a MacBook Air M3 (`Mac15,13`). Apple provides
a per-OS boot chain with iBoot. Hanza already has an ARM64 UEFI loader
and a separate kernel. A temporary UEFI environment lets us test that
boundary independently of native platform initialization.

## Decision

1. For initial experiments use Apple Boot ROM → LLB → iBoot → m1n1 →
   U-Boot (UEFI) → Hanza `load.efi` → `hanza.kernel`. The bridge supplies
   early platform setup and firmware services. Keep its dependencies out
   of the common kernel and its interfaces.
2. A **native Hanza loader and platform code are a required separate future
   milestone**. Start with the minimum needed to take control directly
   from iBoot and enter Hanza, then extend that implementation. This path
   must work without requiring m1n1, U-Boot or Linux.
3. Apple Boot ROM, LLB, iBoot and the required Apple firmware remain
   system components on both paths. Hanza does not replace them.

## Consequences

The bridge defines no permanent boot ABI or architectural dependency.
[ADR-0001](0001-microkernel.md), [ADR-0002](0002-hardware-independence.md)
and [ADR-0003](0003-parallel-architectures.md) remain in force. The two
QEMU reference targets continue in parallel. This decision sets no
delivery date and makes no claim of support for all Apple silicon Macs.
A physical trial requires a separately approved plan. See the
[offline experiment and prerequisites](../apple-silicon.md).
