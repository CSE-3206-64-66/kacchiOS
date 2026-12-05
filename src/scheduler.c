/* scheduler.c - Ready queue and priority scheduler for kacchiOS */

#include "scheduler.h"

struct qentry queuetab[NQENT];
qid16 readylist;

static qid16 nextqid = NPROC;

volatile uint32_t quantum = QUANTUM;
volatile uint32_t preempt = QUANTUM;

static inline intmask disable(void)
{
    intmask mask;
    __asm__ volatile ("pushfl; popl %0; cli" : "=r"(mask) :: "memory");
    return mask;
}

static inline void restore(intmask mask)
{
    __asm__ volatile ("pushl %0; popfl" :: "r"(mask) : "memory", "cc");
}

status scheduler_init(void)
{
    nextqid = NPROC;
    quantum = QUANTUM;
    preempt = QUANTUM;
    readylist = newqueue();
    if (readylist == SYSERR) {
        return SYSERR;
    }
    return OK;
}

qid16 newqueue(void)
{
    qid16 q;

    if (nextqid + 1 >= NQENT) {
        return SYSERR;
    }

    q = nextqid;
    nextqid += 2;

    queuetab[queuehead(q)].qnext = queuetail(q);
    queuetab[queuehead(q)].qprev = EMPTY;
    queuetab[queuehead(q)].qkey = MAXKEY;

    queuetab[queuetail(q)].qnext = EMPTY;
    queuetab[queuetail(q)].qprev = queuehead(q);
    queuetab[queuetail(q)].qkey = MINKEY;

    return q;
}

status insert(pid32 pid, qid16 q, int32_t key)
{
    qid16 curr;
    qid16 prev;

    if (isbadqid(q) || isbadpid(pid)) {
        return SYSERR;
    }

    curr = firstid(q);
    while (queuetab[curr].qkey >= key) {
        curr = queuetab[curr].qnext;
    }

    prev = queuetab[curr].qprev;
    queuetab[pid].qnext = curr;
    queuetab[pid].qprev = prev;
    queuetab[pid].qkey = key;
    queuetab[prev].qnext = pid;
    queuetab[curr].qprev = pid;

    return OK;
}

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
    pid = queuetab[head].qnext;

    queuetab[head].qnext = queuetab[pid].qnext;
    queuetab[queuetab[pid].qnext].qprev = head;
    queuetab[pid].qnext = EMPTY;
    queuetab[pid].qprev = EMPTY;

    return pid;
}

pid32 getitem(pid32 pid)
{
    qid16 prev;
    qid16 next;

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

status ready(pid32 pid)
{
    struct procent *prptr;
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

    prptr->prstate = PR_READY;
    insert(pid, readylist, prptr->prprio);
    resched();

    restore(mask);
    return OK;
}

void resched(void)
{
    struct procent *ptold;
    struct procent *ptnew;
    intmask mask;

    mask = disable();
    ptold = &proctab[currpid];

    if (ptold->prstate == PR_CURR) {
        if (isempty(readylist) || ptold->prprio > firstkey(readylist)) {
            restore(mask);
            return;
        }

        ptold->prstate = PR_READY;
        insert(currpid, readylist, ptold->prprio);
    }

    if (isempty(readylist)) {
        restore(mask);
        return;
    }

    currpid = getfirst(readylist);
    ptnew = &proctab[currpid];
    ptnew->prstate = PR_CURR;
    preempt = quantum;

    ctxsw(&ptold->prstkptr, &ptnew->prstkptr);

    restore(mask);
}

status set_quantum(uint32_t ticks)
{
    intmask mask;

    if (ticks == 0) {
        return SYSERR;
    }

    mask = disable();
    quantum = ticks;
    preempt = ticks;
    restore(mask);
    return OK;
}

void scheduler_yield(void)
{
    intmask mask;
    struct procent *prptr;

    mask = disable();
    prptr = &proctab[currpid];

    if (currpid != NULLPROC && prptr->prstate == PR_CURR) {
        prptr->prstate = PR_READY;
        insert(currpid, readylist, prptr->prprio);
        resched();
    }

    restore(mask);
}
