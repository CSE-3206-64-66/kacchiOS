/* process.c - Xinu-style Process Management for kacchiOS
 *
 * Implements the process states PR_CURR, PR_READY, PR_SUSP, PR_RECV, and PR_FREE
 * based on Operating System Design: The Xinu Approach (Chapters 4 & 5).
 *
 * Sections & corresponding Xinu source files:
 *   1. Global Data & Interrupt Control   (initialize.c, intr.S)
 *   2. Process Creation                  (create.c, newpid.c)
 *   3. Process Termination               (kill.c, userret.c)
 *   4. Utility Functions                 (getpid.c, getprio.c, chprio.c, etc.)
 */

#include "process.h"
#include "memory.h"
#include "string.h"
#include "scheduler.h"

/*========================================================================
 * 1. Global Process Table, Queue Table & Interrupt Control
 *    (Xinu: initialize.c, intr.S)
 *========================================================================
 */

struct procent proctab[NPROC];  /* Process table                            */
int32_t prcount = 0;            /* Number of active processes               */
pid32   currpid = NULLPROC;     /* ID of currently executing process        */

/*------------------------------------------------------------------------
 * disable  -  Save EFLAGS and disable maskable interrupts
 *------------------------------------------------------------------------
 */
static inline intmask disable(void)
{
    intmask mask;
    __asm__ volatile ("pushfl; popl %0; cli" : "=r"(mask) :: "memory");
    return mask;
}

/*------------------------------------------------------------------------
 * restore  -  Restore saved EFLAGS (re-enabling interrupts if previously on)
 *------------------------------------------------------------------------
 */
static inline void restore(intmask mask)
{
    __asm__ volatile ("pushl %0; popfl" :: "r"(mask) : "memory", "cc");
}

/*------------------------------------------------------------------------
 * proc_init  -  Initialize process table, ready queue, and null process
 *               (Adapted from Xinu initialize.c / sysinit)
 *------------------------------------------------------------------------
 */
status proc_init(void)
{
    int32_t i;
    struct procent *prptr;

    /* Initialize all process table entries as free/terminated */
    for (i = 0; i < NPROC; i++) {
        prptr = &proctab[i];
        prptr->prstate = PR_FREE;
        prptr->prprio = 0;
        prptr->prstkptr = NULL;
        prptr->prstkbase = NULL;
        prptr->prstklen = 0;
        prptr->prname[0] = '\0';
        prptr->prparent = 0;
        prptr->prmsg = 0;
        prptr->prhasmsg = 0;
    }

    /* Initialize the scheduler and its ready list */
    if (scheduler_init() != OK) {
        return SYSERR;
    }

    /* Initialize the null process (PID 0) as the initial running process */
    prptr = &proctab[NULLPROC];
    prptr->prstate = PR_CURR;
    prptr->prprio = 0;          /* Lowest priority: runs only when nothing else is ready */
    strcpy(prptr->prname, "prnull");
    prptr->prstkbase = NULL;    /* Uses the bootloader stack from boot.S */
    prptr->prstklen = 0;
    prptr->prparent = NULLPROC;

    currpid = NULLPROC;
    prcount = 1;

    return OK;
}

/*========================================================================
 * 3. Process Creation (Xinu Chapter 4 - newpid.c, create.c)
 *========================================================================
 */

/*------------------------------------------------------------------------
 * newpid  -  Obtain a new (free) process ID
 *------------------------------------------------------------------------
 */
static pid32 newpid(void)
{
    uint32_t i;                 /* Iterate through all NPROC slots          */
    static pid32 nextpid = 1;   /* Position in table to try next            */

    for (i = 0; i < NPROC; i++) {
        nextpid %= NPROC;       /* Wrap around to beginning                 */
        if (proctab[nextpid].prstate == PR_FREE) {
            return nextpid++;
        } else {
            nextpid++;
        }
    }
    return (pid32)SYSERR;
}

/*------------------------------------------------------------------------
 * create  -  Create a process to start running a function on x86
 *------------------------------------------------------------------------
 */
pid32 create(
    void        *funcaddr,      /* Address of the function to run           */
    uint32_t    ssize,          /* Stack size in bytes                      */
    pri16       priority,       /* Process priority > 0                     */
    const char  *name,          /* Name (for debugging)                     */
    uint32_t    nargs,          /* Number of arguments that follow          */
    ...
)
{
    uint32_t    savsp;          /* Saved stack pointer for ctxsw            */
    uint32_t    *saddr;         /* Stack address (top word from getstk)     */
    pid32       pid;            /* Stores new process ID                    */
    struct procent *prptr;      /* Pointer to proc. table entry             */
    int32_t     i;
    uint32_t    *pushargs;      /* Array to hold variadic arguments         */
    __builtin_va_list ap;
    intmask     mask;           /* Interrupt mask                           */

    mask = disable();

    if (ssize < MINSTK) {
        ssize = MINSTK;
    }

    /* Round stack size up to MEM_ALIGNMENT (8 bytes) to match memory.c */
    ssize = (ssize + MEM_ALIGNMENT - 1U) & ~(MEM_ALIGNMENT - 1U);

    if (priority < 1 || funcaddr == NULL || (pid = newpid()) == (pid32)SYSERR) {
        restore(mask);
        return (pid32)SYSERR;
    }

    saddr = (uint32_t *)getstk(ssize);
    if (saddr == NULL) {
        restore(mask);
        return (pid32)SYSERR;
    }

    prcount++;
    prptr = &proctab[pid];

    /* Initialize process table entry for new process */
    prptr->prstate   = PR_READY;/* Initialized before being placed in queue */
    prptr->prprio    = priority;
    prptr->prstkbase = (char *)saddr;
    prptr->prstklen  = ssize;
    prptr->prparent  = (pid32)getpid();
    prptr->prmsg     = 0;
    prptr->prhasmsg  = 0;

    /* Safely copy process name */
    if (name != NULL) {
        for (i = 0; i < PNMLEN - 1 && name[i] != '\0'; i++) {
            prptr->prname[i] = name[i];
        }
        prptr->prname[i] = '\0';
    } else {
        prptr->prname[0] = '\0';
    }

    /*
     * Build the initial stack frame so ctxsw() can switch to this process.
     * Note: saddr points to the top-most 32-bit word of the allocated stack.
     * On x86, the stack grows downward toward lower memory addresses.
     */
    *saddr = 0xDEADBEEF;        /* Stack canary / magic sentinel at top     */
    savsp = (uint32_t)saddr;

    /* Push arguments onto the stack in reverse order (cdecl) */
    if (nargs > 0) {
        pushargs = (uint32_t *)getmem(nargs * sizeof(uint32_t));
        if (pushargs == NULL) {
            freestk(prptr->prstkbase, prptr->prstklen);
            prptr->prstate = PR_FREE;
            prcount--;
            restore(mask);
            return (pid32)SYSERR;
        }

        __builtin_va_start(ap, nargs);
        for (i = 0; i < (int32_t)nargs; i++) {
            pushargs[i] = __builtin_va_arg(ap, uint32_t);
        }
        __builtin_va_end(ap);

        for (i = (int32_t)nargs - 1; i >= 0; i--) {
            *--saddr = pushargs[i];
        }
        freemem((char *)pushargs, nargs * sizeof(uint32_t));
    }

    /* Push return address when funcaddr returns -> userret() */
    *--saddr = (uint32_t)INITRET;

    /* Push entry point address -> ctxsw's 'ret' will jump here */
    *--saddr = (uint32_t)funcaddr;

    /* Push initial register context matching ctxsw.S pop order:
     *   ebp, EFLAGS, ebx, esi, edi
     */
    *--saddr = savsp;           /* %ebp                                     */
    *--saddr = 0x00000202;      /* EFLAGS (reserved bit and IF enabled)     */
    *--saddr = 0;               /* %ebx                                     */
    *--saddr = 0;               /* %esi                                     */
    *--saddr = 0;               /* %edi                                     */

    prptr->prstkptr = (char *)saddr;

    /* Place newly created process on the ready list */
    insert(pid, readylist, prptr->prprio);

    restore(mask);
    return pid;
}

/*========================================================================
 * 5. Process Termination (Xinu Chapter 4 - kill.c, userret.c)
 *========================================================================
 */

/*------------------------------------------------------------------------
 * kill  -  Kill a process and remove it from the system
 *------------------------------------------------------------------------
 */
status kill(pid32 pid)
{
    intmask mask;               /* Saved interrupt mask                     */
    struct procent *prptr;      /* Ptr to process's table entry             */

    mask = disable();
    if (isbadpid(pid) || (pid == NULLPROC) ||
        ((prptr = &proctab[pid])->prstate == PR_FREE)) {
        restore(mask);
        return SYSERR;
    }

    /* Decrement active process count */
    if (--prcount <= 1) {
        /* Only null process remains */
    }

    /* Free the process's allocated stack */
    if (prptr->prstkbase != NULL && prptr->prstklen > 0) {
        freestk(prptr->prstkbase, prptr->prstklen);
    }

    /* Transition based on current process state */
    switch (prptr->prstate) {
    case PR_CURR:
        prptr->prstate = PR_FREE;   /* Mark slot as terminated/free */
        resched();                  /* Must never return to this process */
        break;

    case PR_READY:
        getitem(pid);               /* Remove from ready list */
        prptr->prstate = PR_FREE;   /* Mark slot as terminated/free */
        break;

    default:
        prptr->prstate = PR_FREE;
        break;
    }

    prptr->prstkptr  = NULL;
    prptr->prstkbase = NULL;
    prptr->prstklen  = 0;
    prptr->prmsg     = 0;
    prptr->prhasmsg  = 0;

    restore(mask);
    return OK;
}

/*------------------------------------------------------------------------
 * userret  -  Called when a process returns from its top-level function
 *------------------------------------------------------------------------
 */
void userret(void)
{
    kill(getpid());             /* Terminate the currently running process  */
}

/*------------------------------------------------------------------------
 * suspend - Suspend a current or ready process
 *------------------------------------------------------------------------
 */
pri16 suspend(pid32 pid)
{
    intmask mask;
    struct procent *prptr;
    pri16 oldprio;
    uint16_t oldstate;

    mask = disable();
    if (isbadpid(pid) || pid == NULLPROC) {
        restore(mask);
        return (pri16)SYSERR;
    }

    prptr = &proctab[pid];
    oldstate = prptr->prstate;
    if (oldstate != PR_CURR && oldstate != PR_READY) {
        restore(mask);
        return (pri16)SYSERR;
    }

    oldprio = prptr->prprio;
    if (oldstate == PR_READY && getitem(pid) == SYSERR) {
        restore(mask);
        return (pri16)SYSERR;
    }

    prptr->prstate = PR_SUSP;
    if (oldstate == PR_CURR) {
        resched();
    }

    restore(mask);
    return oldprio;
}

/*------------------------------------------------------------------------
 * resume - Make a suspended process ready to run
 *------------------------------------------------------------------------
 */
status resume(pid32 pid)
{
    intmask mask;

    mask = disable();
    if (isbadpid(pid) || proctab[pid].prstate != PR_SUSP) {
        restore(mask);
        return SYSERR;
    }

    if (ready(pid) == SYSERR) {
        restore(mask);
        return SYSERR;
    }

    restore(mask);
    return OK;
}

/*------------------------------------------------------------------------
 * receive - Receive one message, blocking until one is available
 *------------------------------------------------------------------------
 */
int32_t receive(void)
{
    intmask mask;
    struct procent *prptr;
    int32_t msg;

    mask = disable();
    prptr = &proctab[currpid];

    while (!prptr->prhasmsg) {
        prptr->prstate = PR_RECV;
        resched();
    }

    msg = prptr->prmsg;
    prptr->prhasmsg = 0;
    restore(mask);
    return msg;
}

/*------------------------------------------------------------------------
 * send - Send one message to a process
 *------------------------------------------------------------------------
 */
status send(pid32 pid, int32_t msg)
{
    intmask mask;
    struct procent *prptr;

    mask = disable();
    if (isbadpid(pid) || proctab[pid].prstate == PR_FREE) {
        restore(mask);
        return SYSERR;
    }

    prptr = &proctab[pid];
    if (prptr->prhasmsg) {
        restore(mask);
        return SYSERR;
    }

    prptr->prmsg = msg;
    prptr->prhasmsg = 1;

    if (prptr->prstate == PR_RECV && ready(pid) == SYSERR) {
        prptr->prhasmsg = 0;
        restore(mask);
        return SYSERR;
    }

    restore(mask);
    return OK;
}

/*========================================================================
 * 6. Utility Functions (Xinu Chapter 4 - getpid.c, getprio.c, chprio.c)
 *========================================================================
 */

/*------------------------------------------------------------------------
 * getpid  -  Return the ID of the currently executing process
 *------------------------------------------------------------------------
 */
pid32 getpid(void)
{
    return currpid;
}

/*------------------------------------------------------------------------
 * getprio  -  Return the scheduling priority of a process
 *------------------------------------------------------------------------
 */
pri16 getprio(pid32 pid)
{
    intmask mask;
    pri16 prio;

    mask = disable();
    if (isbadpid(pid) || proctab[pid].prstate == PR_FREE) {
        restore(mask);
        return (pri16)SYSERR;
    }
    prio = proctab[pid].prprio;
    restore(mask);
    return prio;
}

/*------------------------------------------------------------------------
 * chprio  -  Change the scheduling priority of a process
 *------------------------------------------------------------------------
 */
pri16 chprio(pid32 pid, pri16 newprio)
{
    intmask mask;
    struct procent *prptr;
    pri16 oldprio;

    mask = disable();
    if (isbadpid(pid) || newprio < 1) {
        restore(mask);
        return (pri16)SYSERR;
    }

    prptr = &proctab[pid];
    if (prptr->prstate == PR_FREE) {
        restore(mask);
        return (pri16)SYSERR;
    }

    oldprio = prptr->prprio;
    prptr->prprio = newprio;

    /* If process is on readylist, re-insert with new priority */
    if (prptr->prstate == PR_READY) {
        getitem(pid);
        insert(pid, readylist, newprio);
    }

    resched();
    restore(mask);
    return oldprio;
}

/*------------------------------------------------------------------------
 * getstate  -  Return the current state of a process
 *------------------------------------------------------------------------
 */
int32_t getstate(pid32 pid)
{
    intmask mask;
    int32_t state;

    mask = disable();
    if (isbadpid(pid)) {
        restore(mask);
        return SYSERR;
    }
    state = (int32_t)proctab[pid].prstate;
    restore(mask);
    return state;
}

/*------------------------------------------------------------------------
 * getpname  -  Return the name string of a process
 *------------------------------------------------------------------------
 */
const char *getpname(pid32 pid)
{
    if (isbadpid(pid) || proctab[pid].prstate == PR_FREE) {
        return NULL;
    }
    return proctab[pid].prname;
}

/*------------------------------------------------------------------------
 * getprcount  -  Return the number of active processes in the system
 *------------------------------------------------------------------------
 */
int32_t getprcount(void)
{
    return prcount;
}

