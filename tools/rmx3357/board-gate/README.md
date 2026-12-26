# RMX3357 boot-v2 board subset check

Before testing a new kernel, check whether it still ships the **exact packed
ramdisk and whole embedded DT table** of a specific trusted RMX3357 build.
A kernel change alone may pass. A recompressed ramdisk may not.

Supply two distinct, stable local regular files (32 MiB each, not symlinks).
Choose a known-good reference for this device and obtain its **full image**
SHA-256 independently from a trusted record. The checker cannot decide whether
the reference is trustworthy. Do not derive the pin from the candidate or just
hash whatever file was supplied as the reference. Review a new baseline before
changing the pin.

Python 3.10+ standard library. Run from this directory:

```sh
python3 -IB board_gate.py --baseline "$reference" --baseline-sha256 "$trusted_sha256" -- "$candidate"
python3 -B -m unittest -v test_board_gate.py
```

The check is read-only. Except for standalone help, stdout is one JSON object.
Reports include digests on successful comparisons, never file paths. Check the
exit code **and** `board_subset`:

- **0 / MATCH**: both files fit the profile and both subset hashes match.
- **1 / MISMATCH**: inspect `differences` for the changed component(s).
- **2 / INVALID**: bad arguments, unavailable or unsupported input, same file,
  or wrong baseline pin. See `source` and `reason`.

## Scope and provenance

This project-specific Python comparison adapts the project's original offline
board checker. Load addresses and section constraints reflect the RMX3357
profile, not universal Android requirements. It accepts a 2048-byte page,
[Android boot header v2](https://source.android.com/docs/core/architecture/bootloader/boot-image-header),
no second stage or recovery DTBO, and a single-entry
[Android DT table v0](https://source.android.com/docs/core/architecture/dto/partitions).
It checks the [FDT v17](https://devicetree-specification.readthedocs.io/en/stable/flattened-format.html)
block bounds, reservation terminator, canonical root framing and nonempty
strings block, not all tokens or property semantics. Other layouts can be
valid elsewhere. Fixtures are synthetic. No proprietary code, firmware,
reference digests or device logs are included.

A match does **not** authenticate either image or verify kernel contents,
command line, padding, overlays, AVB, SELinux, userspace or runtime. A DT
difference, including a DFD diagnostic property, does not establish a boot
failure. This utility neither modifies images nor interacts with a phone.
