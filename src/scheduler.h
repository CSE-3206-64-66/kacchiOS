#ifndef SCHEDULER_H
#define SCHEDULER_H

#include "process.h"

#define QUANTUM 2U

typedef int16_t qid16;

#ifndef NQENT
#define NQENT (NPROC + 4)
#endif

#define EMPTY (-1)
#define MAXKEY 0x7FFFFFFF
#define MINKEY 0x80000000
#define isbadqid(x) (((int32_t)(x) < 0) || ((int32_t)(x) >= NQENT - 1))

struct qentry {
    int32_t qkey;
    qid16 qnext;
    qid16 qprev;
};

extern struct qentry queuetab[];
extern qid16 readylist;
extern volatile uint32_t quantum;
extern volatile uint32_t preempt;

#define queuehead(q) (q)
#define queuetail(q) ((q) + 1)
#define isempty(q) (queuetab[queuehead(q)].qnext >= NPROC)
#define nonempty(q) (queuetab[queuehead(q)].qnext < NPROC)
#define firstkey(q) (queuetab[queuetab[queuehead(q)].qnext].qkey)
#define lastkey(q) (queuetab[queuetab[queuetail(q)].qprev].qkey)
#define firstid(q) (queuetab[queuehead(q)].qnext)
#define lastid(q) (queuetab[queuetail(q)].qprev)

/* Scheduler/ready-list initialization */
status scheduler_init(void);

/* Queue management */
qid16 newqueue(void);
status insert(pid32 pid, qid16 q, int32_t key);
pid32 getfirst(qid16 q);
pid32 getitem(pid32 pid);

/* State transitions and scheduling */
status ready(pid32 pid);
void resched(void);
void scheduler_yield(void);
status set_quantum(uint32_t ticks);

#endif
