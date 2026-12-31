# SPDX-License-Identifier: GPL-3.0-or-later
"""Replay FPSGO frame decisions with mocked scheduler and device callbacks."""

import subprocess
from pathlib import Path

FPSGO = Path(__file__).resolve().parents[3] / (
    "drivers/misc/mediatek/performance/fpsgo_v3_topology"
)


def function(file: str, signature: str) -> str:
    source = (FPSGO / file).read_text()
    start = source.index(signature)
    return source[start : source.index("\n}", start) + 2]


def replay(code: str) -> None:
    module = subprocess.run(
        ["clang", "-Werror", "-ftrapv", "-x", "c", "-emit-llvm", "-c", "-o", "-", "-"],
        input=code.encode(),
        stdout=subprocess.PIPE,
        check=True,
    )
    subprocess.run(["lli", "-"], input=module.stdout, check=True)


def test_reset_preserves_another_buffers_rescue() -> None:
    replay(
        """
#include <string.h>
#define WINDOW 1
#define FPSGO_JERK_INACTIVE 0
#define mutex_lock(m)
#define mutex_unlock(m)
#define fpsgo_systrace_c_fbt(...)
struct fbt_frame_info { int running_time; };
struct fbt_boost_info {
    int last_blc, target_time, target_fps, cur_stage;
    int f_iter, floor_count, floor, reset_floor_bound;
    struct fbt_frame_info frame_info[WINDOW];
};
struct render_info {
    int pid, buffer_id;
    struct fbt_boost_info boost_info;
    struct blc { int blc; } *p_blc;
};
static int boost_ta, max_blc_pid = 42, max_blc_buffer_id = 1;
static int max_blc_stage = 1, capped = 1;
#define fbt_set_min_cap_locked(t, value, rescue) (capped = (value))
#define fbt_check_max_blc_locked() (max_blc_stage = 0)
#define fbt_clear_state(t) ((void)0)
"""
        + function("fbt/src/fbt_cpu.c", "static void fbt_reset_boost(")
        + """
int main(void)
{
    struct blc b = {20};
    struct render_info t = {42, 2, {.last_blc = 20}, &b};

    fbt_reset_boost(&t);
    if (!max_blc_stage || b.blc || t.boost_info.last_blc || capped)
        return 1;
    t.buffer_id = max_blc_buffer_id;
    t.boost_info.last_blc = b.blc = 60;
    fbt_reset_boost(&t);
    return max_blc_stage || b.blc || t.boost_info.last_blc;
}
"""
    )


def test_soft_limit_rejects_invalid_writes() -> None:
    replay(
        """
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
struct kobject;
struct kobj_attribute;
struct fps_level { int start, end; };
static struct fps_level fps_levels[1];
static int nr_fps_levels, dfps_ceiling = 120, max_fps_limit, min_fps_limit;
#define CFG_MIN_FPS_LIMIT 10
#define CFG_MAX_FPS_LIMIT 240
#define FPSGO_SYSFS_MAX_BUFF_SIZE 1024
#define mutex_lock(m)
#define mutex_unlock(m)
#define min(a,b) ((a) < (b) ? (a) : (b))
static char *strim(char *s) {
    size_t n = strlen(s);
    while (n && strchr(" \\t\\n", s[n-1])) s[--n] = 0;
    return s + strspn(s, " \\t\\n");
}
static int kstrtoint(const char *s, int base, int *out) {
    char *end;
    long n = strtol(s, &end, base);
    if (end == s || *end || n < INT_MIN || n > INT_MAX) return -EINVAL;
    *out = n;
    return 0;
}
"""
        + function("fstb/fstb.c", "static int set_soft_fps_level(int nr_level, struct")
        + function("fstb/fstb.c", "static ssize_t fstb_soft_level_store(")
        + """
#define WRITE(s) fstb_soft_level_store(NULL, NULL, s, sizeof(s) - 1)
int main(void)
{
    if (WRITE("1 120-30") != 8 || max_fps_limit != 120 || min_fps_limit != 30)
        return 1;
    if (WRITE("1 60-0") != -EINVAL || WRITE("1 60-90") != -EINVAL ||
        WRITE("1 4294967356-30") != -EINVAL || WRITE("1 90-30x") != -EINVAL)
        return 2;
    if (max_fps_limit != 120 || min_fps_limit != 30)
        return 3;
    return WRITE("1 60\\n") != 5 || max_fps_limit != 60 || min_fps_limit != 60;
}
"""
    )


def test_ema_uses_one_weight_per_frame() -> None:
    replay(
        """
#include <limits.h>
#define EMA_DIVISOR 10
#define EMA_DIVIDEND 7
static int *weight(void)
{
    static int value = 7, reads;
    if (++reads == 3)
        value = 0;
    return &value;
}
#define xgf_ema_dividend (*weight())
#define READ_ONCE(x) (x)
#define div_u64(n, d) ((n) / (d))
"""
        + function("fbt/src/xgf.c", "static inline int xgf_ull_multi_overflow(")
        + function(
            "fbt/src/xgf.c", "static inline unsigned long long xgf_runtime_pro_rata("
        )
        + function("fbt/src/xgf.c", "static inline unsigned long long xgf_ema_cal(")
        + """
int main(void)
{
    return xgf_ema_cal(200, 100) != 170;
}
"""
    )


def test_dependency_window_publishes_the_validated_value() -> None:
    replay(
        """
#define READ_ONCE(x) (x)
#define NSEC_PER_SEC 1000000000
#define XGF_DEP_FRAMES_MIN 2
#define XGF_DEP_FRAMES_MAX 20
#define xgf_get_time() 100
#define xgf_trace(...)
#define xgf_lock(...)
#define xgf_unlock(...)
#define xgf_reset_renders()
#define xgf_free_render(...)
#define xgf_free(...)
#define hlist_del(...)
#define hlist_for_each_entry_safe(...) while (0)
struct xgf_render { struct { long long end_ts; } queue; };
struct xgf_hw_event { long long head_ts; };
static long long last_check2recycle_ts;
static int xgf_prev_dep_frames = 2;
static int *changing_frames(void)
{
    static int value = 4, reads;
    if (++reads == 4)
        value = 1;
    return &value;
}
#define xgf_dep_frames (*changing_frames())
"""
        + function("fbt/src/xgf.c", "void fpsgo_fstb2xgf_do_recycle(")
        + """
int main(void)
{
    fpsgo_fstb2xgf_do_recycle(1);
    return xgf_prev_dep_frames != 4;
}
"""
    )


def test_uboost_handles_long_frame_variance() -> None:
    replay(
        """
#include <limits.h>
#define XGF_MAX_UFRMAES 200
#define check_mul_overflow __builtin_mul_overflow
#define check_add_overflow __builtin_add_overflow
#define __fls(x) (63 - __builtin_clzll(x))
#define div_u64(n, d) ((n) / (unsigned)(d))
struct xgf_render {
    int frame_count;
    unsigned long long u_runtime[200], u_avg_runtime, u_runtime_sd;
};
"""
        + function("fbt/src/xgf.c", "static unsigned long long xgf_sqrt(")
        + function("fbt/src/xgf.c", "static void xgf_calculate_u_avg2sd(")
        + """
int main(void)
{
    struct xgf_render wide = {3, {0, 4400000000ULL}};
    struct xgf_render sum = {7, {0, 4000000000ULL, 0, 4000000000ULL, 0, 4000000000ULL}};
    struct xgf_render square = {3, {0, 8589934592ULL}};

    xgf_calculate_u_avg2sd(&wide);
    xgf_calculate_u_avg2sd(&sum);
    xgf_calculate_u_avg2sd(&square);
    return wide.u_runtime_sd != 2200000000ULL ||
        sum.u_runtime_sd != xgf_sqrt(ULLONG_MAX / 6) ||
        square.u_runtime_sd != xgf_sqrt(ULLONG_MAX / 2);
}
"""
    )
