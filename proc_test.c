/* ============================================================================
 * proc_test.c - Separate Process Management Test Suite for kacchiOS
 * ============================================================================
 *
 * [TEST CODE - KEPT SEPARATE FROM kernel.c TO KEEP KERNEL CLEAN]
 *
 * Invoked from kmain() via test_process() declared in proc_test.h.
 * ============================================================================
 */

#include "proc_test.h"
#include "process.h"
#include "memory.h"
#include "serial.h"

static volatile int proc_test_step = 0;
static volatile pid32 test_pid_a = -1;
static volatile pid32 test_pid_b = -1;
static volatile pid32 test_pid_c = -1;

static void test_proc_b(int32_t val)
{
    if (getpid() == test_pid_b && getstate(test_pid_b) == PR_CURR &&
        getstate(test_pid_a) == PR_READY && val == 42 && proc_test_step == 0) {
        serial_puts("[PASS] High-priority process B ran first with arg 42\n");
    } else {
        serial_puts("[FAIL] Process B scheduling or argument check failed\n");
    }
    proc_test_step = 1;
    /* Returning triggers userret() -> kill(getpid()) -> resched() */
}

static void test_proc_c(void)
{
    if (getpid() == test_pid_c && getstate(test_pid_a) == PR_READY && proc_test_step == 2) {
        serial_puts("[PASS] Process C preempted Process A\n");
    } else {
        serial_puts("[FAIL] Process C preemption check failed\n");
    }
    proc_test_step = 3;
    chprio(getpid(), 5); /* Drop priority below Process A (10) -> yields to A */
}

static void test_proc_a(int32_t a1, int32_t a2)
{
    if (getpid() == test_pid_a && getstate(test_pid_b) == PR_TERMINATED &&
        a1 == 100 && a2 == 200 && proc_test_step == 1) {
        serial_puts("[PASS] Process A ran after B terminated via userret()\n");
    } else {
        serial_puts("[FAIL] Process A state or arguments check failed\n");
    }

    proc_test_step = 2;
    test_pid_c = create((void *)test_proc_c, INITSTK, 15, "proc_c", 0);
    if (test_pid_c != SYSERR) {
        resched();
    }

    if (proc_test_step == 3 && getstate(test_pid_c) == PR_READY) {
        serial_puts("[PASS] Process A resumed after Process C lowered priority\n");
    } else {
        serial_puts("[FAIL] Process A resume after chprio() failed\n");
    }

    if (kill(test_pid_c) == OK && getstate(test_pid_c) == PR_TERMINATED &&
        kill(test_pid_c) == SYSERR && kill(NULLPROC) == SYSERR) {
        serial_puts("[PASS] Explicit kill() and NULLPROC protection work\n");
    } else {
        serial_puts("[FAIL] Explicit kill() check failed\n");
    }

    proc_test_step = 4;
}

void test_process(void)
{
    uint32_t mem_before = get_free_memory();
    uint32_t mem_after;

    serial_puts("\n--- Process Manager Test ---\n");

    if (proc_init() == OK && getpid() == NULLPROC && getprcount() == 1 &&
        getstate(NULLPROC) == PR_CURR) {
        serial_puts("[PASS] Process table & NULLPROC initialized\n");
    } else {
        serial_puts("[FAIL] Process manager initialization failed\n");
        return;
    }

    test_pid_a = create((void *)test_proc_a, INITSTK, 10, "proc_a", 2, 100, 200);
    test_pid_b = create((void *)test_proc_b, INITSTK, 30, "proc_b", 1, 42);

    if (test_pid_a != SYSERR && test_pid_b != SYSERR && getprcount() == 3 &&
        getstate(test_pid_a) == PR_READY && getstate(test_pid_b) == PR_READY) {
        serial_puts("[PASS] Process creation & READY state verified\n");
    } else {
        serial_puts("[FAIL] Process creation failed\n");
        return;
    }

    resched();

    mem_after = get_free_memory();
    if (getpid() == NULLPROC && getprcount() == 1 && proc_test_step == 4 &&
        mem_before == mem_after) {
        serial_puts("[PASS] Returned to NULLPROC with zero memory leak\n");
    } else {
        serial_puts("[FAIL] Final state or memory reclamation check failed\n");
    }

    serial_puts("--- Process Test Finished ---\n");
}

