/* process.h - Xinu-style process management definitions for kacchiOS
 *
 * Adapted from: Operating System Design: The Xinu Approach (Chapters 4 & 5)
 * Integrates with kacchiOS types (types.h, Kacchi.h) and memory manager (memory.h).
 */

#ifndef PROCESS_H
#define PROCESS_H

#include "types.h"
#include "Kacchi.h"

/*------------------------------------------------------------------------
 * Xinu Basic Type Aliases (adapted to kacchiOS types.h)
 *------------------------------------------------------------------------
 */
typedef int32_t  pid32;     /* Process ID                               */
typedef int16_t  pri16;     /* Process priority                         */
typedef int16_t  qid16;     /* Queue ID                                 */
typedef int32_t  status;    /* Return status (OK or SYSERR)             */
typedef uint32_t intmask;   /* Saved interrupt mask (x86 EFLAGS)        */

/*------------------------------------------------------------------------
 * Process Table & System Constants (Xinu Chapter 4)
 *------------------------------------------------------------------------
 */
#ifndef NPROC
#define NPROC       30      /* Maximum number of processes              */
#endif

#define PNMLEN      16      /* Length of process "name"                 */
#define NULLPROC    0       /* ID of the null process                   */

#define INITSTK     4096    /* Initial process stack size (bytes)       */
#define INITPRIO    20      /* Initial process priority                 */
#define INITRET     userret /* Address to which process returns         */
#define MINSTK      400     /* Minimum process stack size (bytes)       */

/*------------------------------------------------------------------------
 * Process State Constants (3-State Model: CURRENT, READY, TERMINATED)
 *------------------------------------------------------------------------
 * In Xinu, PR_FREE represents an unused/terminated process table slot.
 * PR_TERMINATED / PR_TERM are provided as aliases for clarity.
 */
#define PR_FREE         0   /* Process table entry is unused/terminated */
#define PR_TERMINATED   PR_FREE
#define PR_TERM         PR_FREE
#define PR_CURR         1   /* Process is currently running             */
#define PR_READY        2   /* Process is on ready queue                */

/*------------------------------------------------------------------------
 * Queue Constants & Structures (Xinu Chapter 5 - queue.h)
 *------------------------------------------------------------------------
 */
#ifndef NQENT
#define NQENT   (NPROC + 4) /* 1 entry per process + 2 for readylist    */
#endif

#define EMPTY   (-1)        /* Null value for qnext or qprev index      */
#define MAXKEY  0x7FFFFFFF  /* Max key that can be stored in queue      */
#define MINKEY  0x80000000  /* Min key that can be stored in queue      */

struct qentry {             /* One per process plus two per list        */
    int32_t qkey;           /* Key on which the queue is ordered        */
    qid16   qnext;          /* Index of next process or tail            */
    qid16   qprev;          /* Index of previous process or head        */
};

extern struct qentry queuetab[];
extern qid16 readylist;     /* Index of the ready list                  */

/* Inline queue manipulation macros (Xinu queue.h) */
#define queuehead(q)    (q)
#define queuetail(q)    ((q) + 1)
#define isempty(q)      (queuetab[queuehead(q)].qnext >= NPROC)
#define nonempty(q)     (queuetab[queuehead(q)].qnext < NPROC)
#define firstkey(q)     (queuetab[queuetab[queuehead(q)].qnext].qkey)
#define lastkey(q)      (queuetab[queuetab[queuetail(q)].qprev].qkey)
#define firstid(q)      (queuetab[queuehead(q)].qnext)
#define lastid(q)       (queuetab[queuetail(q)].qprev)

/*------------------------------------------------------------------------
 * Process Control Block / Process Table Entry (Xinu Chapter 4)
 *------------------------------------------------------------------------
 */
struct procent {            /* Entry in the process table               */
    uint16_t prstate;       /* Process state: PR_CURR, PR_READY, PR_FREE*/
    pri16    prprio;        /* Process priority                         */
    char     *prstkptr;     /* Saved stack pointer                      */
    char     *prstkbase;    /* Base of run time stack                   */
    uint32_t prstklen;      /* Stack length in bytes                    */
    char     prname[PNMLEN];/* Process name                             */
    pid32    prparent;      /* ID of the creating process               */
};

/* Global process table & state variables */
extern struct procent proctab[];
extern int32_t prcount;     /* Currently active processes               */
extern pid32   currpid;     /* Currently executing process              */

/*------------------------------------------------------------------------
 * Inline Validation & Stack Deallocation Macros
 *------------------------------------------------------------------------
 */
/* Check for invalid process ID */
#define isbadpid(x)     (((pid32)(x) < 0) || ((pid32)(x) >= NPROC))

/* Check for invalid queue ID */
#define isbadqid(x)     (((int32_t)(x) < 0) || ((int32_t)(x) >= NQENT - 1))

/* Free stack allocated by kacchiOS getstk() (which returns top - 4 bytes) */
#define freestk(paddr, len) \
    freemem((char *)((uint32_t)(paddr) - (uint32_t)(len) + sizeof(uint32_t)), (uint32_t)(len))

/*------------------------------------------------------------------------
 * Process Management Function Prototypes (Chapters 4 & 5)
 *------------------------------------------------------------------------
 */

/* Initialization */
status  proc_init(void);

/* Process Creation & Termination (Chapter 4) */
pid32   create(void *funcaddr, uint32_t ssize, pri16 priority,
               const char *name, uint32_t nargs, ...);
status  kill(pid32 pid);
void    userret(void);

/* State Transition & Scheduling (Chapter 5) */
status  ready(pid32 pid);
void    resched(void);
void    ctxsw(char **old_sp, char **new_sp);

/* Queue Management (Chapter 5) */
qid16   newqueue(void);
status  insert(pid32 pid, qid16 q, int32_t key);
pid32   getfirst(qid16 q);
pid32   getitem(pid32 pid);

/* Utility Functions for Process-Specific Information */
pid32   getpid(void);
pri16   getprio(pid32 pid);
pri16   chprio(pid32 pid, pri16 newprio);
int32_t getstate(pid32 pid);
const char *getpname(pid32 pid);
int32_t getprcount(void);

#endif /* PROCESS_H */

