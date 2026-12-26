# RMX3357 vendor modules: offline build and CRC audit

This recipe is specific to the NeoCore 4.19.191+ ARM64 ColorOS 17 profile. It does not generate a flashable ROM, load a module, or edit the kernel's module checks. It is not part of the default kernel build.

## What you can run without private inputs

From this directory on Linux with Python 3.10+:

```sh
python3 -B -m unittest -v test_lane.Synthetic
python3 -B lane.py --help
```

The tests use temporary text fixtures and simulated ELF metadata. They exercise both an exact match and failures for kernel and peer CRCs, missing providers, unversioned imports, duplicate records, changed files, missing manifests and unsafe staging paths. They do **not** validate any real boot image, module, hardware or toolchain.

## Historical result, not a release

The original private build-04 replay reproduced eight external modules and reused the matching kernel build's `trace_mmstat.ko`. All nine staged files matched their references byte for byte. The ten-module gate still failed: stock `fpsgo.ko` disagreed on `kmalloc_caches`, `kmem_cache_alloc_trace` and `module_layout`. The external modules are unsigned, and the test boot payload separately failed an AVB hash check. Do not install them.

This source-only adaptation has synthetic test coverage. The private lock also pins script bytes, so it cannot be reused unchanged after a script edit. A historical replay result does not certify this version. No vendor inputs, private manifests, paths, binaries, or reference checksums are distributed here.

## Private verification

Use only reviewed, trusted source trees and tools. Kbuild executes the Makefiles in those trees; a manifest is data, not a signature or a sandbox. The verifier never creates, refreshes or accepts a lock automatically. Keep private inputs and outputs outside the repository. Required inputs:

- `--lock`: an independently reviewed JSON manifest for the exact scripts, source trees, tools, modules and outputs.
- `--out`: a completed matching ARM64 build with `source` pointing to its clean kernel checkout, generated headers and tools, `Module.symvers`, `System.map`, boot payloads, archives and checksums. The kernel checkout must have a sibling `vendor/mediatek/kernel_modules` source tree.
- `--native`: ten untouched stock modules including the proprietary FPSGO extension.
- `--reference`: reviewed staging root containing nine replacement files in `modules/`.
- `--clang`: Android Clang r416183b (12.0.5) bin directory. The Linux host must also provide GNU make, Git, readelf, kmod and the expected cross tools.

The manifest has three keys: `inputs` is the complete mapping defined by `inputs()` in `lane.py`; `modules` maps each of the nine reference filenames to its lowercase SHA-256; `native_set_sha256` hashes the filename-sorted native checksum lines with two spaces before each filename and LF endings. The source inventory hashes sorted JSON records of kind, path and digest or internal relative link target. Do not substitute unreviewed hashes to make a run pass.

Example with caller-supplied paths (Bash):

```bash
args=(--lock "$LOCK" --out "$OUT" --native "$NATIVE" --reference "$REFERENCE" --clang "$CLANG_BIN")
python3 -B lane.py verify "${args[@]}"
```

For the historical negative test only, explicitly set `RMX3357_VENDOR_FIXTURE` to a private JSON file mapping `lock`, `out`, `native`, `reference` and `clang` to matching paths. Run `python3 -B -m unittest -v test_lane.PrivateFixture`. This checks for the three expected FPSGO failures; a successful **test** does not mean a clean ABI.

## Optional rebuild

Supply an existing, separate `--work` directory outside the reviewed trees. Each run creates and prints a fresh staging directory there. Do not run builds concurrently or change inputs during a run.

```bash
python3 -B lane.py rebuild "${args[@]}" --work "$WORK" --jobs 4
# Set REPLAY_DIR to the printed staging directory before running:
python3 -B lane.py verify "${args[@]}" --stage "$REPLAY_DIR"
(cd "$REPLAY_DIR" && sha256sum -c SHA256SUMS)
```

The rebuild uses up to four workers at nice 17 or lower priority, leaving at least four logical CPUs in the incoming affinity set unused. The guard checks free space on the work, native and temporary filesystems (more than 22, 23 and 3 GiB respectively), more than 4 GiB available memory and one-minute load below 12. It interrupts only the Kbuild process group it started if the guard trips. A replay used about 400 MiB in the original environment. Previous staging is not purged.

`targets.json` lists the eight external modules in dependency order, their source subtrees, peer providers and Kbuild arguments. Only C sources, headers, Kbuild/Makefile, .mk and .inc files and internal relative links are staged. Peer dependencies use freshly produced symbol tables. Clang maps the temporary prefix to the reference prefix when generating debug paths and source filenames. Resulting files are compared by raw SHA-256, with no ELF or CRC rewriting. The original inputs and references are checked again after the build.

## Interpreting the result

- **0:** all ten modules passed the offline checks. This is not a hardware, signature, trust, runtime ABI or boot test.
- **1:** strict check failed. A byte-exact replay can still fail.
- **2:** input, checksum, guard, build or verification error.

Use `lane.py` as the entry point; `strict.py` is its lower-level import audit, not a replacement for the manifest checks. The audit compares the packaged ARM64 kernel with its embedded configuration and BPF map slots, the PREL32 export and CRC tables with `Module.symvers`, and the modules' architecture, vermagic, peer exports and versioned imports. The two `modprobe` calls only display ELF metadata. No module is signed, installed or loaded.
