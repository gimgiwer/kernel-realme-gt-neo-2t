# ColorOS 17 connectivity bring-up

This branch carries a first in-tree harvest of the MT6893 connectivity sources used by the RMX3357 ColorOS 17 build experiment. The tree includes the MediaTek common, conninfra, connfem, WLAN gen4m, Bluetooth, GPS and FM sources, plus the board configuration that selects the built-in path.

The change is an integration checkpoint. It does not claim that every radio function is ready. The debug boot assembled from the corresponding working tree contained the connectivity symbols, but the physical runtime still reported `module_layout` mismatches for vendor connectivity modules and did not create `/dev/conninfra_dev`. Wi-Fi reached `wlan0` and passed DHCP and network validation in the flashed ColorOS 17 userspace, while Bluetooth, GPS, FM, modem and Dual STA remain separate tests.

The branch deliberately keeps NeoCore Linux 4.19.191+ as the hardware kernel. Android 17 userspace compatibility must be solved through explicit kernel interfaces and verified services. A fake `uname` release was not part of the initial staging checkpoint described here; later `coloros-17` commits added `5.10.246` `uname` compatibility in `kernel/sys.c` (`override_release()` and `coloros17_bpf_service()` gated by `neocore.coloros17_bpf`) solely for Android 17 BPF userspace compatibility, and must not be treated as evidence that the kernel is 5.10.

The selected sources are adapted into the NeoCore tree. They are not a copy of an unofficial ROM or a claim that one donor is the project baseline. Donor code is used as a component source and remains subject to its original license notices.

## Verification status

- The source tree is present in Git and the ARM64 configuration enables the MT6893 built-in connectivity path.
- A prior debug image was built from the corresponding working tree and booted to the ColorOS 17 desktop on RMX3357.
- The image was permissive and the connectivity bring-up was incomplete, so this commit is not a release and does not establish a stable radio stack.
- Subsequent commits on `coloros-17` hardened MT66xx BTIF (`internal_trx` power transitions, sequence-keyed wait queue, bounded drain), GPS platform, and gen4m regulatory paths. The next gate remains a clean build from this branch followed by device checks for conninfra, Wi-Fi, Bluetooth, GPS, FM, and module ABI compatibility.
