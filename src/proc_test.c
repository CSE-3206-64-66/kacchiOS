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
#include "scheduler.h"
#include "memory.h"
#include "serial.h"
#include "scheduler.h"
#include "clock.h"

static volatile int proc_test_step = 0;
static volatile pid32 test_pid_a = -1;
static volatile pid32 test_pid_b = -1;
static volatile pid32 test_pid_c = -1;
static volatile pid32 test_pid_susp = -1;
static volatile pid32 test_pid_receiver = -1;
static volatile pid32 test_pid_sender = -1;
static volatile pid32 test_pid_mailbox = -1;
static volatile pid32 test_pid_mail_sender = -1;
static volatile int suspend_returned = 0;
static volatile int receiver_got_message = 0;
static volatile int sender_slot_check = 0;
static volatile int mailbox_got_message = 0;
static volatile int mailbox_slot_check = 0;
static volatile uint32_t quantum_worker_a_runs = 0;
static volatile uint32_t quantum_worker_b_runs = 0;

#define TEST_MESSAGE 0x13572468

static void test_proc_suspends_self(void)
{
    pri16 oldprio = suspend(getpid());

    if (oldprio == 15 && getstate(getpid()) == PR_CURR) {
        suspend_returned = 1;
    }
}

static void test_quantum_worker_a(void)
{
    uint32_t start = clock_ticks;

    while ((uint32_t)(clock_ticks - start) < 8U) {
        quantum_worker_a_runs++;
    }
}

static void test_quantum_worker_b(void)
{
    uint32_t start = clock_ticks;

    while ((uint32_t)(clock_ticks - start) < 8U) {
        quantum_worker_b_runs++;
    }
}

static void test_proc_receiver(void)
{
    int32_t msg = receive();

    if (getpid() == test_pid_receiver && msg == TEST_MESSAGE &&
        proctab[getpid()].prhasmsg == 0) {
        receiver_got_message = 1;
    }
}

static void test_proc_sender(void)
{
    if (send(test_pid_receiver, TEST_MESSAGE) == OK &&
        send(test_pid_receiver, TEST_MESSAGE) == SYSERR) {
        sender_slot_check = 1;
    }
}

static void test_proc_mailbox(void)
{
    if (receive() == TEST_MESSAGE) {
        mailbox_got_message = 1;
    }
}

static void test_proc_mail_sender(void)
{
    if (send(test_pid_mailbox, TEST_MESSAGE) == OK &&
        send(test_pid_mailbox, TEST_MESSAGE) == SYSERR) {
        mailbox_slot_check = 1;
    }
}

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

    if (suspend(test_pid_c) == 5 && getstate(test_pid_c) == PR_SUSP &&
        resume(test_pid_c) == OK && getstate(test_pid_c) == PR_READY) {
        serial_puts("[PASS] READY process suspend and resume work\n");
    } else {
        serial_puts("[FAIL] READY process suspend or resume failed\n");
    }

    if (suspend(NULLPROC) == SYSERR && suspend(-1) == SYSERR &&
        resume(test_pid_a) == SYSERR) {
        serial_puts("[PASS] Invalid and unsupported suspend/resume requests rejected\n");
    } else {
        serial_puts("[FAIL] Invalid suspend/resume request accepted\n");
    }

    if (kill(test_pid_c) == OK && getstate(test_pid_c) == PR_TERMINATED &&
        kill(test_pid_c) == SYSERR && kill(NULLPROC) == SYSERR) {
        serial_puts("[PASS] Explicit kill() and NULLPROC protection work\n");
    } else {
        serial_puts("[FAIL] Explicit kill() check failed\n");
    }

    test_pid_susp = create((void *)test_proc_suspends_self, INITSTK, 15,
                           "suspend_self", 0);
    if (test_pid_susp != SYSERR) {
        resched();
    }
    if (getstate(test_pid_susp) == PR_SUSP && resume(test_pid_susp) == OK &&
        suspend_returned && getstate(test_pid_susp) == PR_TERMINATED) {
        serial_puts("[PASS] Current process suspends, resumes, and continues\n");
    } else {
        serial_puts("[FAIL] Current process suspend/resume failed\n");
    }

    test_pid_receiver = create((void *)test_proc_receiver, INITSTK, 15,
                               "receiver", 0);
    if (test_pid_receiver != SYSERR) {
        resched();
    }
    if (getstate(test_pid_receiver) == PR_RECV) {
        serial_puts("[PASS] Receiver blocks in PR_RECV without a message\n");
    } else {
        serial_puts("[FAIL] Receiver did not block in PR_RECV\n");
    }

    test_pid_sender = create((void *)test_proc_sender, INITSTK, 20,
                             "sender", 0);
    if (test_pid_sender != SYSERR) {
        resched();
    }
    if (sender_slot_check && receiver_got_message &&
        getstate(test_pid_receiver) == PR_TERMINATED &&
        send(test_pid_receiver, TEST_MESSAGE) == SYSERR) {
        serial_puts("[PASS] IPC wakeup, delivery, and one-message limit work\n");
    } else {
        serial_puts("[FAIL] IPC send/receive behavior failed\n");
    }

    test_pid_mailbox = create((void *)test_proc_mailbox, INITSTK, 20,
                              "mailbox", 0);
    test_pid_mail_sender = create((void *)test_proc_mail_sender, INITSTK, 25,
                                  "mail_sender", 0);
    if (test_pid_mailbox != SYSERR && test_pid_mail_sender != SYSERR) {
        resched();
    }
    if (mailbox_slot_check && mailbox_got_message &&
        getstate(test_pid_mailbox) == PR_TERMINATED) {
        serial_puts("[PASS] Receive consumes a message already in its slot\n");
    } else {
        serial_puts("[FAIL] Receive did not consume the pending message\n");
    }

    if (set_quantum(1) == OK) {
        pid32 quantum_pid_a;
        pid32 quantum_pid_b;
        uint32_t flags;

        quantum_worker_a_runs = 0;
        quantum_worker_b_runs = 0;
        __asm__ volatile ("pushfl; popl %0; cli" : "=r"(flags) :: "memory");
        quantum_pid_a = create((void *)test_quantum_worker_a, INITSTK, 10,
                               "quantum_a", 0);
        quantum_pid_b = create((void *)test_quantum_worker_b, INITSTK, 10,
                               "quantum_b", 0);
        if (quantum_pid_a != SYSERR && quantum_pid_b != SYSERR) {
            resched();
            while (getstate(quantum_pid_a) != PR_TERMINATED ||
                   getstate(quantum_pid_b) != PR_TERMINATED) {
                scheduler_yield();
            }
        } else {
            serial_puts("[FAIL] Could not create equal-priority test processes\n");
        }
        __asm__ volatile ("pushl %0; popfl" :: "r"(flags) : "memory", "cc");

        if (quantum == 1 && quantum_worker_a_runs > 0 &&
            quantum_worker_b_runs > 0 &&
            getstate(quantum_pid_a) == PR_TERMINATED &&
            getstate(quantum_pid_b) == PR_TERMINATED) {
            serial_puts("[PASS] Equal-priority processes time-slice at quantum 1\n");
        } else {
            serial_puts("[FAIL] Equal-priority quantum scheduling failed: ");
            if (quantum != 1) {
                serial_puts("quantum value\n");
            } else if (quantum_worker_a_runs == 0) {
                serial_puts("worker A did not run\n");
            } else if (quantum_worker_b_runs == 0) {
                serial_puts("worker B did not run\n");
            } else if (getstate(quantum_pid_a) != PR_TERMINATED) {
                serial_puts("worker A state ");
                serial_putc((char)('0' + getstate(quantum_pid_a)));
                serial_puts("\n");
            } else {
                serial_puts("worker B did not terminate\n");
            }
        }
        set_quantum(QUANTUM);
    } else {
        serial_puts("[FAIL] Runtime quantum configuration failed\n");
    }

    proc_test_step = 4;
}

void test_process(void)
{
    uint32_t mem_before = get_free_memory();
    uint32_t mem_after;
    uint32_t flags;

    proc_test_step = 0;
    test_pid_a = -1;
    test_pid_b = -1;
    test_pid_c = -1;
    test_pid_susp = -1;
    test_pid_receiver = -1;
    test_pid_sender = -1;
    test_pid_mailbox = -1;
    test_pid_mail_sender = -1;
    suspend_returned = 0;
    receiver_got_message = 0;
    sender_slot_check = 0;
    mailbox_got_message = 0;
    mailbox_slot_check = 0;
    quantum_worker_a_runs = 0;
    quantum_worker_b_runs = 0;

    serial_puts("\n--- Process Manager Test ---\n");

    if (getpid() == NULLPROC && getprcount() == 1 &&
        getstate(NULLPROC) == PR_CURR) {
        serial_puts("[PASS] Process table & NULLPROC initialized\n");
    } else {
        serial_puts("[FAIL] Process manager was not initialized\n");
        return;
    }

    __asm__ volatile ("pushfl; popl %0; cli" : "=r"(flags) :: "memory");
    test_pid_a = create((void *)test_proc_a, INITSTK, 10, "proc_a", 2, 100, 200);
    test_pid_b = create((void *)test_proc_b, INITSTK, 30, "proc_b", 1, 42);

    if (test_pid_a != SYSERR && test_pid_b != SYSERR && getprcount() == 3 &&
        getstate(test_pid_a) == PR_READY && getstate(test_pid_b) == PR_READY) {
        serial_puts("[PASS] Process creation & READY state verified\n");
    } else {
        serial_puts("[FAIL] Process creation failed\n");
        __asm__ volatile ("pushl %0; popfl" :: "r"(flags) : "memory", "cc");
        return;
    }

    serial_puts("--- Process Manager Test Finished ---\n");
    serial_puts("\n--- Scheduler Manager Test ---\n");

    __asm__ volatile ("pushl %0; popfl" :: "r"(flags) : "memory", "cc");
    resched();

    mem_after = get_free_memory();
    if (getpid() == NULLPROC && getprcount() == 1 && proc_test_step == 4 &&
        mem_before == mem_after) {
        serial_puts("[PASS] Returned to NULLPROC with zero memory leak\n");
    } else {
        serial_puts("[FAIL] Final state or memory reclamation check failed\n");
    }

    serial_puts("--- Scheduler Test Finished ---\n");
}

