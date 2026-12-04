/* irq.S - IRQ0 interrupt entry stub */

.section .text
.global irq0_stub
.extern clkhandler

irq0_stub:
    cld
    pushal
    push %ds
    push %es
    push %fs
    push %gs

    mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %fs
    mov %ax, %gs

    call clkhandler

    pop %gs
    pop %fs
    pop %es
    pop %ds
    popal
    iret
