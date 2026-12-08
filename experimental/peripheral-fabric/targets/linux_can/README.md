# Independent kernel ISO-TP interoperability check

This optional Linux check places the VHRC C transport on a CAN_RAW socket and
an independent Linux kernel CAN_ISOTP implementation at the other end. It checks
complete PDUs of 1, 7, 8, 62, 63, 125, 126 and 1500 bytes in both directions,
including short/escaped single frames, fragmentation, BS/STmin and final tails.
The kernel peer uses normal 11-bit physical addressing, CANFD_MTU, TX_DL=64,
padding 0xcc and payload padding checks. The C side advertises BS=2/STmin=100 us;
the kernel side advertises BS=3/STmin=100 us.

An **existing, isolated vcan interface** must be supplied by the environment.
The harness checks its actual netlink kind and FD MTU before binding: a physical
CAN device with a convenient name is rejected. It does not create/modify an
interface, require a target board, or change the protected TC18 SDK.

```sh
python3 targets/linux_can/check_host.py --interface vcan0
```

Use an available Linux C99 GCC/Clang toolchain and kernel ISO-TP/vcan support.
The environment owner/CI provisions the interface and required permissions.
The runner honors `CC`/`--cc` and records compiler identity, exact commands,
stdout/stderr, kernel version, source hashes and the observed outcomes.

Exit 0/PASS requires all 16 exact comparisons. Exit 1 means a compile or exchange
failure. Exit 77/BLOCKED means the Linux/vcan prerequisites were unavailable;
it is not compatibility evidence. A sandbox without CAN_RAW permission cannot
produce an interoperability result; use the public hosted CI or an authorized
local vcan environment.

vcan does not reproduce controller completion, arbitration, physical errors,
bitrate or real STmin timing. The harness reports local completion after a raw
socket accepts a frame, outside the send callback. That **vcan completion model**
is sufficient for the byte-level independent comparison but is not a production
driver contract or a hardware timing measurement. The portable unit tests cover
driver completion delay/failure and early FC separately.

The implementation profile and primary references are in
[CAN_TRANSPORT.md](../../docs/CAN_TRANSPORT.md).
