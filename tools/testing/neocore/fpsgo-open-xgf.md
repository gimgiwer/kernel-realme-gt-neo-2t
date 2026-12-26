# NeoCore open XGF

The open implementation is linked into `fpsgo_v3_topology` with `obj-y`. It is
part of the kernel image and does not create a module or a `modules.load` entry.

`open_xgf.c` binds the existing XGF function-pointer ABI during `init_xgf()`. It
allocates the bounded trace buffers, supplies runtime estimation from
`task_sched_runtime()`, tracks render parent and special-thread dependencies, provides the recovered bounded EMA2 predictor,
calculates a bounded target FPS, and resets one render safely during recycle.

The EMA2 path preserves the stock initialization constants and eight-sample
history. It handles invalid and zero samples, updates the bounded RMSProp
gradient state, accumulates a 200-sample correlation window, runs a fixed-point
eight-tap Levinson-style fit, refreshes valid coefficients, and falls back to
the last non-negative prediction. `coeff_shift=12` uses the stock fixed-point
direction, so the weighted sum is divided by `2^12`. All intermediate
arithmetic is saturating to keep kernel execution defined.

The built-in glue now retains logical-render runtime and timestamp metadata,
adds logical render PIDs to the dependency tree, stores timer metadata, and
records hrtimer entry and exit events in the existing XGF trace buffer.

The display-rate context comes from the existing MediaTek DRM FPS callback in
`fpsgo_main.c`. A missing callback leaves the safe 60 Hz default. Process lookup
uses the task's TGID, and the SurfaceFlinger check requires the task command to
be `surfaceflinger`.

FSTB now records the composer dequeue-start and queue-end timestamps. Its
existing queue-FPS result is passed through the open XGF target callback when
the timestamps form a valid interval. XGF can lower the target within the
configured FSTB range, while the existing FSTB policy remains the upper bound.
The open target path keeps up to 50 queue-end timestamps per render, maps the
observed mode to the configured FPS table, and requires stable observations
before changing the target.

The FSTB-to-XGF timestamp handoff uses a four-entry FIFO per render. It keeps
multiple in-flight dequeue operations, drops non-monotonic dequeue timestamps,
discards reversed completion timestamps without removing a valid FIFO head,
and consumes only the oldest completed pair. Overflow evicts the oldest
pending entry so the queue remains bounded.

Composer reports enqueue end before the next dequeue start. Therefore the
first completion can arrive before a pending dequeue exists and is ignored.
Subsequent events form the same q2q-style cross-frame pairing already used by
the topology callback, with the queue preserving the pending dequeue order.

`xgf_check_specific_pid()` preserves the stock special-client classes used by
the target path. `UnityMain` returns class 2. `Thread-` and `RenderThread`
return class 1. Missing tasks return class 0.

The C host tests cover runtime bounds, q2q window selection, EMA helper
behavior, overflow-safe arithmetic, target-FPS bounds, and the FSTB timestamp
queue invariants. The Rust reference
model covers EMA2 initialization, invalid input handling, history warm-up, and
long-run bounded prediction. The tests can be run with

```sh
cc -std=c99 -Wall -Wextra -Werror \
  tools/testing/neocore/fpsgo_open_math_test.c -o /tmp/fpsgo_open_math_test
/tmp/fpsgo_open_math_test

cc -std=c11 -Wall -Wextra -Werror \
  tools/testing/neocore/fstb_xgf_queue_test.c -o /tmp/fstb_xgf_queue_test
/tmp/fstb_xgf_queue_test

cargo test --manifest-path tools/testing/neocore/open_xgf_reference/Cargo.toml
```

The implementation intentionally leaves CPU/GPU boost policy in the existing
FBT/FSTB code. XGF only supplies measured runtime, dependencies, target FPS, and
margin data.

The remaining stock-specific uncertainty is limited to scheduler-event
correlation, hrtimer candidate ranking, and uncommon adaptive target branches.
Those paths have bounded, fail-closed open equivalents, but exact parity needs
runtime vectors from a matching kernel.

## Runtime validation plan

Build a kernel with the open implementation, keep the donor `fpsgo.ko` out of
the boot module list, and compare the following against the current boot.

1. Confirm `/proc/kallsyms` contains the open ABI symbols and no standalone
   `fpsgo` module is loaded.
2. Confirm `/sys/kernel/fpsgo/xgf/deplist` and FPSGO trace events remain
   available.
3. Capture `dumpsys SurfaceFlinger`, `dumpsys gfxinfo`, frame timeline data,
   SystemUI jank, and schedutil policy state at 60 and 120 Hz.
4. Repeat with XGF disabled through the existing FPSGO switch and verify that
   every XGF tracepoint is unregistered and the device remains responsive.

No device changes are part of the source implementation or host tests.
