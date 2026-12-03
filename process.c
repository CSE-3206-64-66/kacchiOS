/* process.c - Xinu-style Process Management for kacchiOS
 *
 * Implements the 3-state process model (PR_CURR, PR_READY, PR_FREE/PR_TERMINATED)
 * based on Operating System Design: The Xinu Approach (Chapters 4 & 5).
 *
 * Sections & corresponding Xinu source files:
 *   1. Global Data & Interrupt Control   (initialize.c, intr.S)
 *   2. Queue Management                  (queue.c: newqueue, insert, getfirst, getitem)
 *   3. Process Creation                  (create.c, newpid.c)
 *   4. State Transition & Scheduling     (ready.c, resched.c)
 *   5. Process Termination               (kill.c, userret.c)
 *   6. Utility Functions                 (getpid.c, getprio.c, chprio.c, etc.)
 */

#include "process.h"
#include "memory.h"
#include "string.h"

/*========================================================================
 * 1. Global Process Table, Queue Table & Interrupt Control
 *    (Xinu: initialize.c, intr.S)
 *========================================================================
 */

struct procent proctab[NPROC];  /* Process table                            */
int32_t prcount = 0;            /* Number of active processes               */
pid32   currpid = NULLPROC;     /* ID of currently executing process        */

struct qentry queuetab[NQENT];  /* Global queue table for ready list        */
qid16   readylist;              /* Queue ID of the ready list               */

static qid16 nextqid = NPROC;   /* Next available queue head/tail slot      */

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
    }

    /* Reset queue allocator and create the ready list */
    nextqid = NPROC;
    readylist = newqueue();
    if (readylist == SYSERR) {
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
 * 2. Queue Management (Xinu Chapter 5 - queue.c)
 *========================================================================
 */

/*------------------------------------------------------------------------
 * newqueue  -  Allocate and initialize a queue in the global queue table
 *------------------------------------------------------------------------
 */
qid16 newqueue(void)
{
    qid16 q;

    if (nextqid + 1 >= NQENT) {
        return SYSERR;
    }

    q = nextqid;
    nextqid += 2;

    /* Initialize head and tail nodes to point to each other */
    queuetab[queuehead(q)].qnext = queuetail(q);
    queuetab[queuehead(q)].qprev = EMPTY;
    queuetab[queuehead(q)].qkey  = MAXKEY;

    queuetab[queuetail(q)].qnext = EMPTY;
    queuetab[queuetail(q)].qprev = queuehead(q);
    queuetab[queuetail(q)].qkey  = MINKEY;

    return q;
}

/*------------------------------------------------------------------------
 * insert  -  Insert a process into a queue in descending key order
 *------------------------------------------------------------------------
 */
status insert(pid32 pid, qid16 q, int32_t key)
{
    qid16 curr;                 /* Runs through items in a queue            */
    qid16 prev;                 /* Holds previous node index                */

    if (isbadqid(q) || isbadpid(pid)) {
        return SYSERR;
    }

    curr = firstid(q);
    while (queuetab[curr].qkey >= key) {
        curr = queuetab[curr].qnext;
    }

    /* Insert process between prev node and curr node */
    prev = queuetab[curr].qprev;
    queuetab[pid].qnext = curr;
    queuetab[pid].qprev = prev;
    queuetab[pid].qkey  = key;
    queuetab[prev].qnext = pid;
    queuetab[curr].qprev = pid;

    return OK;
}

/*------------------------------------------------------------------------
 * getfirst  -  Remove and return the first process from a queue
 *------------------------------------------------------------------------
 */
pid32 getfirst(qid16 q)
{
    pid32 head;
    pid32 pid;

    if (isbadqid(q)) {
        return SYSERR;
    }

    if (isempty(q)) {
        return EMPTY;
    }

    head = queuehead(q);
    pid  = queuetab[head].qnext;

    /* Unlink pid from the queue */
    queuetab[head].qnext = queuetab[pid].qnext;
    queuetab[queuetab[pid].qnext].qprev = head;
    queuetab[pid].qnext = EMPTY;
    queuetab[pid].qprev = EMPTY;

    return pid;
}

/*------------------------------------------------------------------------
 * getitem  -  Remove an arbitrary process from a queue
 *------------------------------------------------------------------------
 */
pid32 getitem(pid32 pid)
{
    qid16 prev, next;

    if (isbadpid(pid)) {
        return SYSERR;
    }

    prev = queuetab[pid].qprev;
    next = queuetab[pid].qnext;

    if (prev == EMPTY || next == EMPTY) {
        return SYSERR;
    }

    queuetab[prev].qnext = next;
    queuetab[next].qprev = prev;
    queuetab[pid].qnext = EMPTY;
    queuetab[pid].qprev = EMPTY;

    return pid;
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
    *--saddr = 0x00000002;      /* EFLAGS (bit 1 reserved=1, IF=0)          */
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
 * 4. State Transition & Scheduling (Xinu Chapter 5 - ready.c, resched.c)
 *========================================================================
 */

/*------------------------------------------------------------------------
 * ready  -  Make a process eligible for CPU service
 *------------------------------------------------------------------------
 */
status ready(pid32 pid)
{
    register struct procent *prptr;
    intmask mask;

    mask = disable();
    if (isbadpid(pid)) {
        restore(mask);
        return SYSERR;
    }

    prptr = &proctab[pid];
    if (prptr->prstate == PR_FREE) {
        restore(mask);
        return SYSERR;
    }

    /* Set process state to PR_READY and insert into ready list */
    prptr->prstate = PR_READY;
    insert(pid, readylist, prptr->prprio);
    resched();

    restore(mask);
    return OK;
}

/*------------------------------------------------------------------------
 * resched  -  Reschedule processor to highest priority eligible process
 *------------------------------------------------------------------------
 */
void resched(void)
{
    struct procent *ptold;      /* Ptr to table entry for old process       */
    struct procent *ptnew;      /* Ptr to table entry for new process       */
    intmask mask;

    mask = disable();
    ptold = &proctab[currpid];

    if (ptold->prstate == PR_CURR) {
        /* If current process still has highest priority, keep running it */
        if (isempty(readylist) || ptold->prprio > firstkey(readylist)) {
            restore(mask);
            return;
        }

        /* Old process will no longer remain current: move to PR_READY */
        ptold->prstate = PR_READY;
        insert(currpid, readylist, ptold->prprio);
    }

    /* Force context switch to highest priority ready process */
    if (isempty(readylist)) {
        restore(mask);
        return;
    }

    currpid = getfirst(readylist);
    ptnew = &proctab[currpid];
    ptnew->prstate = PR_CURR;

    ctxsw(&ptold->prstkptr, &ptnew->prstkptr);

    /* Old process resumes here when scheduled again */
    restore(mask);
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

