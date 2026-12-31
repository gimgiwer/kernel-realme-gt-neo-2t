"""Host checks for the ColorOS 17 Binder and SchedAssist ABIs."""

import errno
import struct
import subprocess
from pathlib import Path

IOCTL = 0x407A6900
MAX_TID = 4194304  # PID_MAX_LIMIT on 64-bit Linux


def encode_write(tid: int, flag: int) -> bytes:
    if not -1 <= tid <= MAX_TID:
        raise OSError(errno.ESRCH, "invalid tid")
    if not 0 <= flag < 3:
        raise OSError(errno.EINVAL, "invalid flag")
    return f"p {tid} {flag}".encode("ascii")


def encode_ioctl(tid: int, flag: int) -> bytes:
    if not -1 <= tid <= MAX_TID:
        raise OSError(errno.ESRCH, "invalid tid")
    if not 0 <= flag < 3:
        raise OSError(errno.EINVAL, "invalid flag")
    return struct.pack("<ii", tid, flag)


def test_write_format() -> None:
    assert encode_write(42, 2) == b"p 42 2"
    assert encode_write(-1, 2) == b"p -1 2"
    assert encode_write(0, 1) == b"p 0 1"


def test_ioctl_layout() -> None:
    assert IOCTL == 0x407A6900
    assert encode_ioctl(42, 1) == b"*\x00\x00\x00\x01\x00\x00\x00"
    assert encode_ioctl(-1, 1) == struct.pack("<ii", -1, 1)


def test_accepts_tids_above_legacy_limit() -> None:
    for tid in (32769, MAX_TID):
        assert encode_write(tid, 2) == f"p {tid} 2".encode("ascii")
        assert encode_ioctl(tid, 1) == struct.pack("<ii", tid, 1)


def test_rejects_invalid_values() -> None:
    for tid in (-2, MAX_TID + 1):
        try:
            encode_write(tid, 0)
        except OSError as exc:
            assert exc.errno == errno.ESRCH
        else:
            raise AssertionError("invalid tid accepted")
    try:
        encode_ioctl(42, 3)
    except OSError as exc:
        assert exc.errno == errno.EINVAL
    else:
        raise AssertionError("invalid flag accepted")


PATCH = (
    Path(__file__).resolve().parents[3]
    / "scripts/build/patches/0010-vendor-sched-assist-ux-task-abi.patch"
)

# Compile the shipped handlers. Only the kernel services they call are mocked.
HOST = r"""
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <linux/types.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/types.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "line %d: %s\n", __LINE__, #expr); failures++; \
} } while (0)
#define BUILD_BUG_ON(x) _Static_assert(!(x), #x)
#define __user
#define THIS_MODULE NULL
#define PID_MAX_LIMIT 4194304
#define GLOBAL_ROOT_UID 0
#define KUIDT_INIT(x) (x)
#define uid_eq(a, b) ((a) == (b))
#define current_euid() caller_uid
#define same_thread_group(a, b) own
#define capable(cap) nice_cap
#define SA_OPT_CLEAR 0
#define SA_OPT_SET 128
#define SA_TYPE_LIGHT 1
#define SA_TYPE_HEAVY 2
#define SA_TYPE_ANIMATOR 4
#define SA_TYPE_LISTPICK 8
#define SA_TYPE_TURBO 16
#define SA_TYPE_LISTPICK_LOCK 32
#define SA_TYPE_ONCE_UX 512
typedef int kuid_t;
typedef unsigned int u32;
struct file;
struct file_operations {
    void *owner;
    ssize_t (*write)(struct file *, const char *, size_t, loff_t *);
    long (*unlocked_ioctl)(struct file *, unsigned int, unsigned long);
#ifdef CONFIG_COMPAT
    long (*compat_ioctl)(struct file *, unsigned int, unsigned long);
#endif
};

static int failures, caller_uid = 10001, refs, rcu, locked;
static size_t copied;
static bool own = true, nice_cap;
static struct task_struct {
    int pid, tgid, ux_state, on_rq, ux_entry;
    const int *sched_class;
    int ux_depth;
} target = {42, 10};
static int fair_sched_class;
struct rq_flags { int unused; };
static struct rq { int unused; } queue;
#define task_rq_lock(t, f) (locked++, &queue)
#define task_rq_unlock(q, t, f) (locked--)
#define IS_ERR(p) ((unsigned long)(p) >= (unsigned long)-4095)
#define ERR_PTR(x) ((void *)(long)(x))
#define PTR_ERR(p) ((long)(p))
static int concurrent_bits;
static int read_once(int *state) {
    int old = *state;
    if (concurrent_bits) {
        *state |= concurrent_bits;
        concurrent_bits = 0;
    }
    return old;
}
#define READ_ONCE(x) read_once(&(x))
#define WRITE_ONCE(x, v) ((x) = (v))
static int cmpxchg(int *state, int old, int new_state) {
    CHECK(locked == 1);
    return __sync_val_compare_and_swap(state, old, new_state);
}
#define task_on_rq_queued(t) ((t)->on_rq)
#ifdef CONFIG_KERNEL_LOCK_OPT
#define LOCK_PICK SA_TYPE_LISTPICK_LOCK
#else
#define LOCK_PICK 0
#endif
#define test_list_pick_ux(t) ((t)->ux_state & (SA_TYPE_LISTPICK | SA_TYPE_ONCE_UX | LOCK_PICK))
#define update_rq_clock(q) ((void)0)
#define enqueue_ux_thread(q, t) do { \
    CHECK(locked == 1); \
    if (!(t)->ux_entry) { (t)->ux_entry = 1; refs++; } \
} while (0)
#define dequeue_ux_thread(q, t) do { \
    CHECK(locked == 1 && (t)->ux_entry); \
    (t)->ux_entry = 0; refs--; \
} while (0)
#define list_empty(entry) (!*(entry))
#define rcu_read_lock() (rcu++)
#define rcu_read_unlock() (rcu--)
#define find_task_by_vpid(id) (rcu && (id) == target.pid ? &target : NULL)
#define get_task_struct(t) (refs++)
#define put_task_struct(t) (refs--)
#define task_tgid_vnr(t) ((t)->tgid)
#define sched_assist_systrace_pid(...) ((void)0)
#define copy_from_user(d, s, n) ((s) ? (memcpy(d, s, n), copied = (n), 0) : 1)
#ifdef CONFIG_COMPAT
static struct oplus_ux_task_write_req *compat_buffer;
static unsigned long compat_token;
#define compat_ptr(arg) ((arg) == compat_token ? compat_buffer : NULL)
#endif
static char *skip_spaces(char *s) { while (isspace(*s)) s++; return s; }
static char *strim(char *s) {
    size_t n = strlen(s);
    while (n && isspace(s[n - 1])) s[--n] = 0;
    return skip_spaces(s);
}
static int kstrtoint(const char *s, int base, int *v) {
    char *end;
    long x = strtol(s, &end, base);
    if (end == s || *end) return -EINVAL;
    if (x < INT_MIN || x > INT_MAX) return -ERANGE;
    *v = x;
    return 0;
}
"""

CASES = r"""
#define BINDER(s) binder_ux_flag_write(NULL, s, sizeof(s) - 1, NULL)
#define READ 0x80082700UL
#define WRITE 0x400c2701UL
#define TEXT(s) ops->write(NULL, s, sizeof(s) - 1, NULL)
static void check_node(const struct file_operations *ops, bool app)
{
    struct oplus_ux_task_write_req req = {10, 42, 130};
    unsigned long arg = (unsigned long)&req;
    target.ux_state = 0;
    req.pid = -1;
    CHECK(ops->unlocked_ioctl(NULL, READ, arg) == -ESRCH);
    CHECK(ops->unlocked_ioctl(NULL, WRITE, arg) == -ESRCH);
    CHECK(target.ux_state == 0);
    req.pid = 0;
    CHECK(ops->unlocked_ioctl(NULL, READ, arg) == -ESRCH);
    req.pid = 11;
    CHECK(ops->unlocked_ioctl(NULL, READ, arg) == -ESRCH);
    req.pid = 10;
    req.tid = 0;
    CHECK(ops->unlocked_ioctl(NULL, WRITE, arg) == -ESRCH);
    req.tid = target.pid = PID_MAX_LIMIT + 1;
    CHECK(ops->unlocked_ioctl(NULL, READ, arg) == -ESRCH);
    req.tid = target.pid = 42;
    CHECK(ops->unlocked_ioctl(NULL, READ, 0) == -EFAULT);
    CHECK(ops->unlocked_ioctl(NULL, 0, arg) == -ENOTTY);
#ifdef CONFIG_COMPAT
    /* Directly dereferencing the unconverted argument must fail validation. */
    struct oplus_ux_task_write_req invalid = {0};
    compat_buffer = &req;
    compat_token = (unsigned long)&invalid;
    CHECK(ops->compat_ioctl(NULL, WRITE, compat_token) == 0);
    CHECK(ops->compat_ioctl(NULL, READ, compat_token) == 2);
#endif
    target.ux_state = 0xf04;
    req.value = (5 << 24) | 0x300 | 130;
    CHECK(ops->unlocked_ioctl(NULL, WRITE, arg) == 0);
    CHECK(copied == 12);
    CHECK(ops->unlocked_ioctl(NULL, READ, arg) == 0xf06 && copied == 8);
    req.value = INT_MIN;
    CHECK(ops->unlocked_ioctl(NULL, WRITE, arg) == -EINVAL);
    CHECK(TEXT("p 42 117440512") == 14 && target.ux_state == 0xf06);
    CHECK(TEXT("p 42, 2 \t\n") == 10 && target.ux_state == 0xf04);
    CHECK(TEXT("p 42 129") == 8 && target.ux_state == 0xf05);
    CHECK(TEXT("p 42 0") == 6 && target.ux_state == 0xf04);
    CHECK(ops->write(NULL, "", 0, NULL) == -EINVAL);
    CHECK(ops->write(NULL, NULL, 48, NULL) == -EINVAL);
    CHECK(ops->write(NULL, NULL, 1, NULL) == -EFAULT);
    CHECK(TEXT("p 42 -1") == -EINVAL);
    CHECK(TEXT("p -1 129") == -ESRCH);
    CHECK(TEXT("p 42 0\0") == 7);
    CHECK(TEXT("p 42 2147483648") == -EINVAL);
    CHECK(TEXT("p 42 -4294967167") == -EINVAL);
    CHECK(TEXT("p 42 4294967425") == -EINVAL);
    CHECK(TEXT("p 4294967338 129") == -ESRCH);
    CHECK(TEXT("p 42 129\0extra") == -EINVAL);
    CHECK(TEXT("p 42 129 extra") == -EINVAL);
    CHECK(TEXT("p42 129") == -EINVAL);
    CHECK(target.ux_state == 0xf04);
    target.ux_state = 0;
    CHECK(TEXT("p 42 896") == 8 && target.ux_state == 0);
    CHECK(TEXT("p 42 176") == 8);
#ifdef CONFIG_UCLAMP_TASK
    CHECK(target.ux_state == 16);
#elif defined(CONFIG_KERNEL_LOCK_OPT)
    CHECK(target.ux_state == 32);
#else
    CHECK(target.ux_state == 0);
#endif
    target.ux_state = 0xf04;
    own = false;
    CHECK(ops->unlocked_ioctl(NULL, READ, arg) == -EPERM);
    CHECK(TEXT("p 42 129") == -EPERM);
    caller_uid = 1000;
    CHECK(ops->unlocked_ioctl(NULL, READ, arg) == 0xf04);
    caller_uid = 1013;
#ifdef CONFIG_COMPAT
    CHECK(ops->compat_ioctl(NULL, READ, compat_token) == (app ? -EPERM : 0xf04));
#endif
    CHECK(TEXT("p 42 129") == (app ? -EPERM : 8));
    caller_uid = 1041;
    CHECK(ops->unlocked_ioctl(NULL, READ, arg) == (app ? -EPERM : 0xf05));
    caller_uid = 10001;
    nice_cap = true;
    CHECK(TEXT("p 42 129") == 8);
    nice_cap = false;
    own = true;
    CHECK(refs == 0 && locked == 0 && rcu == 0);
}

int main(void)
{
    const struct file_operations *ops = &proc_ux_task_fops;
    CHECK(BINDER("p -1 2") == 6 && BINDER("p 0, 1\n") == 7);
    CHECK(BINDER("p 4294967338 1") == -ESRCH);
    CHECK(BINDER("p 42 4294967298") == -EINVAL);
    CHECK(BINDER("p 42 1\0extra") == -EINVAL);
    check_node(ops, false);
    check_node(&proc_ux_task_app_fops, true);
    target.ux_state = 0;
    concurrent_bits = SA_TYPE_ONCE_UX;
    CHECK(TEXT("p 42 129") == 8 && target.ux_state == 0x201);
    target.ux_state = SA_TYPE_ANIMATOR;
    concurrent_bits = SA_TYPE_LIGHT;
    sched_assist_add_binder_ux(&target, SA_TYPE_HEAVY);
    CHECK(target.ux_state == 7 && !locked && !refs);
    target.on_rq = 1;
    target.sched_class = &fair_sched_class;
    sched_assist_add_binder_ux(&target, SA_TYPE_ONCE_UX);
    CHECK(target.ux_state == 0x207 && refs == 1 && target.ux_entry);
    CHECK(TEXT("p 42 0") == 6 && target.ux_state == 0x204 && refs == 1);
    sched_assist_add_binder_ux(&target, SA_TYPE_ONCE_UX);
    CHECK(refs == 1 && !locked);
    CHECK(!sched_assist_apply_ux_value(&target, SA_TYPE_ONCE_UX, ~SA_OPT_SET));
    CHECK(!refs && !target.ux_entry && target.ux_state == SA_TYPE_ANIMATOR);
    target = (struct task_struct){42, 10, 0, 1, 0, &fair_sched_class};
    CHECK(TEXT("p 42 136") == 8 && target.ux_entry && refs == 1);
    CHECK(TEXT("p 42 8") == 6 && !target.ux_entry && refs == 0);
#ifdef CONFIG_KERNEL_LOCK_OPT
    CHECK(TEXT("p 42 160") == 8 && target.ux_entry && refs == 1);
    CHECK(TEXT("p 42 32") == 7 && !target.ux_entry && refs == 0);
#endif
    target.ux_state = 0x200;
    CHECK(TEXT("p 42 136") == 8 && refs == 1);
    CHECK(TEXT("p 42 0") == 6 && target.ux_state == 0x200 && refs == 1);
    sched_assist_set_binder_ux(&target, 1);
    CHECK(!target.ux_entry && !refs && !locked && target.ux_state == SA_TYPE_LIGHT);
    return failures != 0;
}
"""


def test_ux_task_handlers() -> None:
    def additions(patch: Path) -> str:
        return "\n".join(
            line[1:] for line in patch.read_text().splitlines() if line.startswith("+")
        )

    added = additions(PATCH)
    start = added.index("#define OPLUS_UX_TASK_IOCTL_READ")
    end = added.index(
        "\n};", added.index("struct file_operations proc_ux_task_app_fops")
    )
    code = added[start : end + 3]
    binder = (PATCH.parents[3] / "drivers/android/binder.c").read_text()
    vendor = additions(next(PATCH.parent.glob("0006-*.patch")))

    def function(text: str, signature: str) -> str:
        start = text.index(signature)
        return text[start : text.index("\n}", start) + 2] + "\n"

    source = (
        HOST
        + code
        + function(vendor, "\nvoid sched_assist_set_binder_ux(")
        + function(binder, "static int binder_ux_validate(")
        + "#define binder_ux_apply binder_ux_validate\n"
        + function(binder, "static ssize_t binder_ux_flag_write(")
        + CASES
    ).encode()
    for flags in (
        [],
        ["-DCONFIG_COMPAT", "-DCONFIG_UCLAMP_TASK"],
        ["-DCONFIG_KERNEL_LOCK_OPT"],
    ):
        module = subprocess.run(
            ["clang", *flags, "-x", "c", "-emit-llvm", "-c", "-o", "-", "-"],
            input=source,
            stdout=subprocess.PIPE,
            check=True,
        )
        subprocess.run(["lli", "-"], input=module.stdout, check=True)


if __name__ == "__main__":
    test_write_format()
    test_ioctl_layout()
    test_accepts_tids_above_legacy_limit()
    test_rejects_invalid_values()
    test_ux_task_handlers()
    print("OK")
