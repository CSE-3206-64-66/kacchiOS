

#ifndef PROCESS_H
#define PROCESS_H

#include "types.h"
#include "Kacchi.h"

typedef int32_t  pid32;     /* Process ID                               */
typedef int16_t  pri16;     /* Process priority                         */
typedef int32_t  status;    /* Return status (OK or SYSERR)             */
typedef uint32_t intmask;   /* Saved interrupt mask (x86 EFLAGS)        */


#ifndef NPROC
#define NPROC       30      /* Maximum number of processes              */
#endif

#define PNMLEN      16      /* Length of process "name"                 */
#define NULLPROC    0       /* ID of the null process                   */

#define INITSTK     4096    /* Initial process stack size (bytes)       */
#define INITPRIO    20      /* Initial process priority                 */
#define INITRET     userret /* Address to which process returns         */
#define MINSTK      400     /* Minimum process stack size (bytes)       */


#define PR_FREE         0   
#define PR_TERMINATED   PR_FREE
#define PR_TERM         PR_FREE
#define PR_CURR         1   
#define PR_READY        2   
#define PR_SUSP         3   
#define PR_RECV         4  

/* Entry in the process table               */
struct procent {            
    uint16_t prstate;       
    pri16    prprio;       
    char     *prstkptr;     
    char     *prstkbase;   
    uint32_t prstklen;      
    char     prname[PNMLEN];
    pid32    prparent;     
    int32_t  prmsg;        
    uint8_t  prhasmsg;      
};

/* Global process table & state variables */
extern struct procent proctab[];
extern int32_t prcount;     
extern pid32   currpid;     


/* Check for invalid process ID */
#define isbadpid(x)     (((pid32)(x) < 0) || ((pid32)(x) >= NPROC))

/* Free stack allocated by kacchiOS getstk() (which returns top - 4 bytes) */
#define freestk(paddr, len) \
    freemem((char *)((uint32_t)(paddr) - (uint32_t)(len) + sizeof(uint32_t)), (uint32_t)(len))



/* Initialization */
status  proc_init(void);

/* Process Creation & Termination (Chapter 4) */
pid32   create(void *funcaddr, uint32_t ssize, pri16 priority,
               const char *name, uint32_t nargs, ...);
status  kill(pid32 pid);
void    userret(void);
pri16   suspend(pid32 pid);
status  resume(pid32 pid);
int32_t receive(void);
status  send(pid32 pid, int32_t msg);


void    ctxsw(char **old_sp, char **new_sp);

/* Utility Functions for Process-Specific Information */
pid32   getpid(void);
pri16   getprio(pid32 pid);
pri16   chprio(pid32 pid, pri16 newprio);
int32_t getstate(pid32 pid);
const char *getpname(pid32 pid);
int32_t getprcount(void);

#endif /* PROCESS_H */

