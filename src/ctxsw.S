/* ctxsw.S - Context switch between two processes (Xinu Chapter 5)
 *
 * Adapted from: Operating System Design: The Xinu Approach (Chapter 5, ctxsw.S)
 * Calling convention (32-bit x86 cdecl):
 *   void ctxsw(char **old_sp, char **new_sp);
 *
 * Stack on entry:
 *   (%esp + 0)  = return address (in resched)
 *   (%esp + 4)  = &ptold->prstkptr
 *   (%esp + 8)  = &ptnew->prstkptr
 */

.section .text
.global ctxsw

ctxsw:
    pushl   %ebp                /* Save old process base pointer            */
    movl    %esp, %ebp          /* Set frame pointer to access arguments    */
    pushfl                      /* Save old process EFLAGS (incl. IF)       */
    pushl   %ebx                /* Save callee-saved registers              */
    pushl   %esi
    pushl   %edi

    /* Save old process stack pointer into ptold->prstkptr */
    movl    8(%ebp), %eax       /* %eax = &ptold->prstkptr                  */
    movl    %esp, (%eax)        /* *old_sp = %esp                           */

    /* Load new process stack pointer from ptnew->prstkptr */
    movl    12(%ebp), %eax      /* %eax = &ptnew->prstkptr                  */
    movl    (%eax), %esp        /* %esp = *new_sp                           */

    /* Restore new process callee-saved registers and EFLAGS */
    popl    %edi
    popl    %esi
    popl    %ebx
    popfl
    popl    %ebp

    ret                         /* Pop return address & jump to new process */

