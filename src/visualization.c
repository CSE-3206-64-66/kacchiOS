/* ============================================================================
 * visualization.c - Memory Manager, Process Manager & Scheduler Visualizer
 * ============================================================================
 *
 * Creates multiple processes with different priorities and memory allocations,
 * then prints live snapshots of:
 *   1. Memory Manager  (heap size, free/used bytes, free-list blocks)
 *   2. Process Manager (process table: PID, name, state, priority, stack)
 *   3. Scheduler       (tick count, quantum/preempt, current PID, ready queue)
 *
 * Triggered from the kacchiOS shell via the "visualize" command.
 * ============================================================================
 */

#include "visualization.h"
#include "process.h"
#include "scheduler.h"
#include "memory.h"
#include "clock.h"
#include "serial.h"
#include "string.h"

/*------------------------------------------------------------------------
 * Interrupt guard for clean, non-interleaved serial snapshots
 *------------------------------------------------------------------------
 */
static inline intmask viz_disable(void)
{
    intmask mask;
    __asm__ volatile ("pushfl; popl %0; cli" : "=r"(mask) :: "memory");
    return mask;
}

static inline void viz_restore(intmask mask)
{
    __asm__ volatile ("pushl %0; popfl" :: "r"(mask) : "memory", "cc");
}

/*------------------------------------------------------------------------
 * Serial formatting helpers (freestanding, no stdio)
 *------------------------------------------------------------------------
 */
static void viz_put_uint(uint32_t val)
{
    char buf[12];
    int i = 0;

    if (val == 0) {
        serial_putc('0');
        return;
    }
    while (val > 0) {
        buf[i++] = (char)('0' + (val % 10U));
        val /= 10U;
    }
    while (i > 0) {
        serial_putc(buf[--i]);
    }
}

static void viz_put_hex(uint32_t val)
{
    const char *hex = "0123456789ABCDEF";
    int shift;

    serial_puts("0x");
    for (shift = 28; shift >= 0; shift -= 4) {
        serial_putc(hex[(val >> shift) & 0xFU]);
    }
}

static void viz_put_padded(const char *s, int width)
{
    int len = 0;
    while (s[len] != '\0') {
        serial_putc(s[len]);
        len++;
    }
    while (len < width) {
        serial_putc(' ');
        len++;
    }
}

static const char *viz_state_str(uint16_t state)
{
    switch (state) {
    case PR_CURR: return "CURR ";
    case PR_READY: return "READY";
    case PR_SUSP: return "SUSP ";
    case PR_RECV: return "RECV ";
    case PR_FREE:
    default:      return "TERM ";
    }
}

/*------------------------------------------------------------------------
 * viz_print_snapshot - Print Memory, Process Table, and Scheduler state
 *------------------------------------------------------------------------
 */
static void viz_print_snapshot(const char *title)
{
    intmask mask = viz_disable();
    uint32_t heap_total = get_heap_size();
    uint32_t mem_free = get_free_memory();
    uint32_t mem_used = (heap_total >= mem_free) ? (heap_total - mem_free) : 0U;
    memblk *blk;
    int blk_count = 0;
    int32_t pid;
    qid16 qcurr;

    serial_puts("\n+--------------------------------------------------------------+\n");
    serial_puts("| VISUALIZATION: ");
    viz_put_padded(title, 46);
    serial_puts("|\n");
    serial_puts("+--------------------------------------------------------------+\n");

    /* 1. Memory Manager */
    serial_puts("[Memory Manager]\n");
    serial_puts("  Heap Total: ");
    viz_put_uint(heap_total);
    serial_puts(" B | Used: ");
    viz_put_uint(mem_used);
    serial_puts(" B | Free: ");
    viz_put_uint(mem_free);
    serial_puts(" B\n  Free List : ");

    blk = memlist.mnext;
    if (blk == NULL) {
        serial_puts("(empty)");
    } else {
        while (blk != NULL && blk_count < 6) {
            if (blk_count > 0) {
                serial_puts(" -> ");
            }
            serial_putc('[');
            viz_put_hex((uint32_t)blk);
            serial_puts(" | ");
            viz_put_uint(blk->mlength);
            serial_puts(" B]");
            blk = blk->mnext;
            blk_count++;
        }
        if (blk != NULL) {
            serial_puts(" -> ...");
        }
    }
    serial_puts("\n");

    /* 2. Process Manager */
    serial_puts("[Process Manager] active=");
    viz_put_uint((uint32_t)prcount);
    serial_puts(" | currpid=");
    viz_put_uint((uint32_t)currpid);
    serial_puts("\n");
    serial_puts("  PID  NAME            STATE  PRIO  STACK_LEN\n");
    for (pid = 0; pid < NPROC; pid++) {
        struct procent *p = &proctab[pid];
        if (p->prstate == PR_FREE) {
            continue;
        }
        serial_puts("  ");
        viz_put_uint((uint32_t)pid);
        serial_puts(pid < 10 ? "    " : "   ");
        viz_put_padded(p->prname[0] ? p->prname : "(noname)", 16);
        serial_puts(viz_state_str(p->prstate));
        serial_puts("  ");
        viz_put_uint((uint32_t)p->prprio);
        serial_puts(p->prprio < 10 ? "     " : "    ");
        viz_put_uint(p->prstklen);
        serial_puts(" B\n");
    }

    /* 3. Scheduler */
    serial_puts("[Scheduler] ticks=");
    viz_put_uint(clock_ticks);
    serial_puts(" ms | quantum=");
    viz_put_uint(quantum);
    serial_puts(" | preempt=");
    viz_put_uint(preempt);
    serial_puts("\n  Ready Queue: ");
    if (isempty(readylist)) {
        serial_puts("(empty)");
    } else {
        qcurr = firstid(readylist);
        while (qcurr < NPROC) {
            serial_putc('[');
            viz_put_uint((uint32_t)qcurr);
            serial_putc(':');
            serial_puts(proctab[qcurr].prname);
            serial_puts("(p");
            viz_put_uint((uint32_t)proctab[qcurr].prprio);
            serial_puts(")]");
            qcurr = queuetab[qcurr].qnext;
            if (qcurr < NPROC) {
                serial_puts(" -> ");
            }
        }
    }
    serial_puts("\n+--------------------------------------------------------------+\n");

    viz_restore(mask);
}

/*------------------------------------------------------------------------
 * Visualization worker processes
 *------------------------------------------------------------------------
 */
static volatile int viz_gamma_done = 0;
static volatile int viz_alpha_done = 0;
static volatile int viz_beta_done = 0;
static volatile int viz_logger_done = 0;
static volatile uint32_t viz_alpha_loops = 0;
static volatile uint32_t viz_beta_loops = 0;

static void viz_proc_gamma(void)
{
    char *temp_buf;

    serial_puts("[t=");
    viz_put_uint(clock_ticks);
    serial_puts("ms] viz_gamma (prio 30) started -> allocating 1024 B heap block\n");

    temp_buf = getmem(1024);
    viz_print_snapshot("During viz_gamma (prio 30, 1024 B allocated)");

    if (temp_buf != NULL) {
        freemem(temp_buf, 1024);
    }

    serial_puts("[t=");
    viz_put_uint(clock_ticks);
    serial_puts("ms] viz_gamma finished -> terminating via userret()\n");
    viz_gamma_done = 1;
}

static void viz_proc_alpha(void)
{
    char *work_buf;
    uint32_t start = clock_ticks;

    work_buf = getmem(512);
    serial_puts("[t=");
    viz_put_uint(clock_ticks);
    serial_puts("ms] viz_alpha (prio 20) started with 512 B heap block\n");

    /* Busy-wait ~6 ms so quantum preemption alternates with viz_beta (prio 20) */
    while ((uint32_t)(clock_ticks - start) < 6U) {
        viz_alpha_loops++;
    }

    viz_print_snapshot("Mid-run viz_alpha (prio 20, sharing CPU w/ viz_beta)");

    if (work_buf != NULL) {
        freemem(work_buf, 512);
    }

    serial_puts("[t=");
    viz_put_uint(clock_ticks);
    serial_puts("ms] viz_alpha finished\n");
    viz_alpha_done = 1;
}

static void viz_proc_beta(void)
{
    uint32_t start = clock_ticks;

    serial_puts("[t=");
    viz_put_uint(clock_ticks);
    serial_puts("ms] viz_beta (prio 20) started\n");

    while ((uint32_t)(clock_ticks - start) < 6U) {
        viz_beta_loops++;
    }

    serial_puts("[t=");
    viz_put_uint(clock_ticks);
    serial_puts("ms] viz_beta finished\n");
    viz_beta_done = 1;
}

static void viz_proc_logger(void)
{
    serial_puts("[t=");
    viz_put_uint(clock_ticks);
    serial_puts("ms] viz_logger (prio 15) running after higher-prio processes\n");
    viz_print_snapshot("During viz_logger (prio 15, others terminated)");
    viz_logger_done = 1;
}

/*------------------------------------------------------------------------
 * visualize - Entry point for the "visualize" shell command
 *------------------------------------------------------------------------
 */
void visualize(void)
{
    uint32_t mem_before = get_free_memory();
    uint32_t mem_after;
    pid32 p_alpha, p_beta, p_gamma, p_logger;

    viz_gamma_done = 0;
    viz_alpha_done = 0;
    viz_beta_done = 0;
    viz_logger_done = 0;
    viz_alpha_loops = 0;
    viz_beta_loops = 0;

    serial_puts("\n=== Starting kacchiOS Multi-Process Visualization ===\n");
    viz_print_snapshot("1. Initial State (before creating processes)");

    /* Create 4 processes with varied priorities */
    p_alpha  = create((void *)viz_proc_alpha,  INITSTK, 20, "viz_alpha",  0);
    p_beta   = create((void *)viz_proc_beta,   INITSTK, 20, "viz_beta",   0);
    p_gamma  = create((void *)viz_proc_gamma,  INITSTK, 30, "viz_gamma",  0);
    p_logger = create((void *)viz_proc_logger, INITSTK, 15, "viz_logger", 0);

    if (p_alpha == SYSERR || p_beta == SYSERR ||
        p_gamma == SYSERR || p_logger == SYSERR) {
        serial_puts("[ERROR] Failed to create visualization processes.\n");
        if (p_alpha  != SYSERR) kill(p_alpha);
        if (p_beta   != SYSERR) kill(p_beta);
        if (p_gamma  != SYSERR) kill(p_gamma);
        if (p_logger != SYSERR) kill(p_logger);
        return;
    }

    viz_print_snapshot("2. After create() (4 processes READY in queue)");

    /* Dispatch highest-priority ready process */
    resched();

    /* Back in NULLPROC after all 4 processes have finished */
    mem_after = get_free_memory();
    viz_print_snapshot("3. Final State (all workers terminated)");

    serial_puts("Summary: alpha_loops=");
    viz_put_uint(viz_alpha_loops);
    serial_puts(", beta_loops=");
    viz_put_uint(viz_beta_loops);
    serial_puts(", memory_restored=");
    serial_puts(mem_before == mem_after ? "YES\n" : "NO\n");
    serial_puts("=== Visualization Complete ===\n\n");
}
