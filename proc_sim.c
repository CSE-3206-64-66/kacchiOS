/* ============================================================================
 * proc_sim.c - STANDALONE SIMULATION & VERIFICATION HARNESS
 * ============================================================================
 *
 * [SIMULATION CODE - NOT PART OF CORE OS]
 *
 * This file is an independent simulation testbench to verify kacchiOS process
 * management (process.h, process.c, scheduler.c, clock.c, and ctxsw.S).
 *
 * How it works:
 *   Instead of linking kernel.o, this file provides kmain() and is linked
 * with boot.o, serial.o, string.o, memory.o, process.o, scheduler.o,
 * clock.o, irq.o, and ctxsw.o to
 *   boot directly in QEMU and exercise real x86 context switches.
 * ============================================================================
 */

#include "types.h"
#include "Kacchi.h"
#include "serial.h"
#include "string.h"
#include "memory.h"
#include "process.h"
#include "scheduler.h"
#include "clock.h"

/*------------------------------------------------------------------------
 * [SIMULATION HELPER] Print a signed 32-bit integer over serial
 *------------------------------------------------------------------------
 */
static void sim_print_int(int32_t val)
{
    char buf[16];
    int idx = 0;
    uint32_t uval;

    if (val < 0) {
        serial_putc('-');
        uval = (uint32_t)(-val);
    } else {
        uval = (uint32_t)val;
    }

    if (uval == 0) {
        serial_putc('0');
        return;
    }

    while (uval > 0) {
        buf[idx++] = (char)('0' + (uval % 10));
        uval /= 10;
    }

    while (idx > 0) {
        serial_putc(buf[--idx]);
    }
}

/*------------------------------------------------------------------------
 * [SIMULATION HELPER] Assertion tracker
 *------------------------------------------------------------------------
 */
static int sim_pass_count = 0;
static int sim_fail_count = 0;

static void sim_check(int condition, const char *label)
{
    if (condition) {
        serial_puts("  [PASS] ");
        sim_pass_count++;
    } else {
        serial_puts("  [FAIL] ");
        sim_fail_count++;
    }
    serial_puts(label);
    serial_puts("\n");
}

/*------------------------------------------------------------------------
 * [SIMULATION STATE] Shared trace flags to verify execution order
 *------------------------------------------------------------------------
 */
static volatile int trace_step = 0;
static volatile pid32 pid_a = -1;
static volatile pid32 pid_b = -1;
static volatile pid32 pid_c = -1;

/*------------------------------------------------------------------------
 * [SIMULATION PROCESS B] High-priority process (prio 30, 1 argument)
 *------------------------------------------------------------------------
 */
static void sim_worker_b(int32_t magic_arg)
{
    serial_puts("\n[SIM: worker_b] Entered! pid=");
    sim_print_int(getpid());
    serial_puts(", arg=");
    sim_print_int(magic_arg);
    serial_puts("\n");

    sim_check(getpid() == pid_b, "worker_b is currently executing (currpid == pid_b)");
    sim_check(getstate(pid_b) == PR_CURR, "worker_b state is PR_CURR");
    sim_check(getstate(pid_a) == PR_READY, "worker_a state is PR_READY while worker_b runs");
    sim_check(getstate(NULLPROC) == PR_READY, "NULLPROC state is PR_READY while worker_b runs");
    sim_check(magic_arg == 42, "worker_b received argument (42) on x86 stack");
    sim_check(trace_step == 0, "worker_b (prio 30) ran before worker_a (prio 10)");

    trace_step = 1;
    serial_puts("[SIM: worker_b] Returning from function -> testing userret() auto-kill...\n");
    /* Returning here invokes userret() -> kill(getpid()) -> resched() */
}

/*------------------------------------------------------------------------
 * [SIMULATION PROCESS C] Medium-priority process (prio 15, tests chprio)
 *------------------------------------------------------------------------
 */
static void sim_worker_c(void)
{
    pri16 old_prio;

    serial_puts("\n[SIM: worker_c] Entered! pid=");
    sim_print_int(getpid());
    serial_puts(", prio=");
    sim_print_int(getprio(getpid()));
    serial_puts("\n");

    sim_check(getpid() == pid_c, "worker_c is currently executing");
    sim_check(getstate(pid_a) == PR_READY, "worker_a was preempted to PR_READY");
    sim_check(trace_step == 2, "worker_c ran immediately after resched() from worker_a");

    trace_step = 3;

    /* Lower own priority below worker_a (10) -> should yield back to worker_a */
    serial_puts("[SIM: worker_c] Lowering priority from 15 to 5 via chprio()...\n");
    old_prio = chprio(getpid(), 5);
    sim_check(old_prio == 15, "chprio() returned previous priority 15");

    /* If worker_a hasn't killed us, we shouldn't reach here before worker_a finishes */
    serial_puts("[SIM: worker_c] Resumed after worker_a!\n");
}

/*------------------------------------------------------------------------
 * [SIMULATION PROCESS A] Normal-priority process (prio 10, 2 arguments)
 *------------------------------------------------------------------------
 */
static void sim_worker_a(int32_t arg1, int32_t arg2)
{
    serial_puts("\n[SIM: worker_a] Entered! pid=");
    sim_print_int(getpid());
    serial_puts(", arg1=");
    sim_print_int(arg1);
    serial_puts(", arg2=");
    sim_print_int(arg2);
    serial_puts("\n");

    sim_check(getpid() == pid_a, "worker_a is currently executing");
    sim_check(getstate(pid_b) == PR_TERMINATED, "worker_b transitioned to PR_TERMINATED via userret()");
    sim_check(arg1 == 100 && arg2 == 200, "worker_a received both arguments (100, 200) on stack");
    sim_check(trace_step == 1, "worker_a ran after worker_b terminated");

    trace_step = 2;

    /* Create worker_c (prio 15 > 10) and trigger resched() */
    pid_c = create((void *)sim_worker_c, INITSTK, 15, "worker_c", 0);
    sim_check(pid_c != SYSERR, "Created worker_c (prio 15) from inside worker_a");

    resched();

    /* Resumed here after worker_c lowered its priority to 5 */
    serial_puts("\n[SIM: worker_a] Resumed after worker_c lowered priority!\n");
    sim_check(trace_step == 3, "worker_a resumed when worker_c dropped priority below 10");
    sim_check(getstate(pid_c) == PR_READY, "worker_c is currently PR_READY");

    /* Explicitly kill worker_c while it is in PR_READY state */
    serial_puts("[SIM: worker_a] Explicitly killing ready process worker_c...\n");
    sim_check(kill(pid_c) == OK, "kill(pid_c) succeeded on PR_READY process");
    sim_check(getstate(pid_c) == PR_TERMINATED, "worker_c state is now PR_TERMINATED");
    sim_check(kill(pid_c) == SYSERR, "Double kill(pid_c) rejected with SYSERR");
    sim_check(kill(NULLPROC) == SYSERR, "kill(NULLPROC) protected and returns SYSERR");

    trace_step = 4;
    serial_puts("[SIM: worker_a] Returning -> userret() will switch back to NULLPROC...\n");
}

/*------------------------------------------------------------------------
 * [SIMULATION ENTRY] Replaces kernel.c's kmain() when building simulation
 *------------------------------------------------------------------------
 */
void kmain(void)
{
    uint32_t mem_before;
    uint32_t mem_after;
    uint32_t flags;

    serial_init();
    serial_puts("\n====================================================\n");
    serial_puts("  kacchiOS Process Management Simulation (Xinu Ch 4-5)\n");
    serial_puts("====================================================\n");

    if (memory_init() != OK) {
        serial_puts("[FATAL] memory_init() failed!\n");
        for (;;) { __asm__ volatile ("cli; hlt"); }
    }

    mem_before = get_free_memory();

    /* --- Phase 1: Initialization --- */
    serial_puts("\n[Phase 1] Testing proc_init()...\n");
    sim_check(proc_init() == OK, "proc_init() returned OK");
    sim_check(clock_init() == OK, "clock_init() installed the 1 ms timer");
    sim_check(getpid() == NULLPROC, "Initial currpid is NULLPROC (0)");
    sim_check(getprcount() == 1, "Initial prcount is 1");
    sim_check(getstate(NULLPROC) == PR_CURR, "NULLPROC state is PR_CURR");
    sim_check(getprio(NULLPROC) == 0, "NULLPROC priority is 0");
    sim_check(strcmp(getpname(NULLPROC), "prnull") == 0, "NULLPROC name is 'prnull'");
    sim_check(getstate(1) == PR_FREE, "Unused slot PID 1 is PR_FREE (PR_TERMINATED)");

    /* --- Phase 2: Process Creation & Validation --- */
    serial_puts("\n[Phase 2] Testing create() & utility functions...\n");
    sim_check(create(NULL, INITSTK, 10, "bad", 0) == SYSERR, "create(NULL) returns SYSERR");
    sim_check(create((void *)sim_worker_a, INITSTK, 0, "bad", 0) == SYSERR, "create(prio=0) returns SYSERR");

    __asm__ volatile ("pushfl; popl %0; cli" : "=r"(flags) :: "memory");
    pid_a = create((void *)sim_worker_a, INITSTK, 10, "worker_a", 2, 100, 200);
    pid_b = create((void *)sim_worker_b, INITSTK, 30, "worker_b", 1, 42);

    sim_check(pid_a != SYSERR && pid_b != SYSERR, "Created worker_a (prio 10) and worker_b (prio 30)");
    sim_check(getprcount() == 3, "prcount is now 3");
    sim_check(getstate(pid_a) == PR_READY, "worker_a initial state is PR_READY");
    sim_check(getstate(pid_b) == PR_READY, "worker_b initial state is PR_READY");
    sim_check(getprio(pid_a) == 10 && getprio(pid_b) == 30, "getprio() returns expected priorities");
    sim_check(strcmp(getpname(pid_a), "worker_a") == 0, "getpname(pid_a) == 'worker_a'");

    __asm__ volatile ("pushl %0; popfl" :: "r"(flags) : "memory", "cc");

    /* --- Phase 3: Scheduling, Context Switch, userret, chprio, kill --- */
    serial_puts("\n[Phase 3] Calling resched() to start process execution...\n");
    resched();

    /* --- Phase 4: Verification after all user processes terminate --- */
    serial_puts("\n[Phase 4] Back in NULLPROC after all workers terminated...\n");
    mem_after = get_free_memory();

    sim_check(getpid() == NULLPROC, "Returned to NULLPROC (currpid == 0)");
    sim_check(getstate(NULLPROC) == PR_CURR, "NULLPROC state restored to PR_CURR");
    sim_check(getprcount() == 1, "prcount restored to 1");
    sim_check(trace_step == 4, "All simulation trace steps completed in order");
    sim_check(mem_before == mem_after, "Zero memory leak: all process stacks reclaimed");

    serial_puts("\n====================================================\n");
    serial_puts("  Simulation Summary: ");
    sim_print_int(sim_pass_count);
    serial_puts(" PASSED, ");
    sim_print_int(sim_fail_count);
    serial_puts(" FAILED\n");
    serial_puts("====================================================\n");

    for (;;) {
        __asm__ volatile ("cli; hlt");
    }
}

