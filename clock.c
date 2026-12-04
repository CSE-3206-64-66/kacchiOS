/* clock.c - PIC, IDT, and PIT clock interrupt support for kacchiOS */

#include "clock.h"
#include "io.h"
#include "scheduler.h"

#define IDT_ENTRIES 256
#define IRQ0_VECTOR 32
#define PIT_COMMAND 0x43
#define PIT_CHANNEL0 0x40
#define PIT_DIVISOR 1193

struct idt_entry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t zero;
    uint8_t flags;
    uint16_t offset_high;
} __attribute__((packed));

struct idt_pointer {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed));

static struct idt_entry idt[IDT_ENTRIES];
volatile uint32_t clock_ticks;

extern void irq0_stub(void);

static void idt_set_gate(uint8_t vector, uint32_t handler)
{
    idt[vector].offset_low = (uint16_t)(handler & 0xFFFFU);
    idt[vector].selector = 0x08;
    idt[vector].zero = 0;
    idt[vector].flags = 0x8E;
    idt[vector].offset_high = (uint16_t)((handler >> 16) & 0xFFFFU);
}

static void pic_remap(void)
{
    outb(0x20, 0x11);
    outb(0xA0, 0x11);
    outb(0x21, 0x20);
    outb(0xA1, 0x28);
    outb(0x21, 0x04);
    outb(0xA1, 0x02);
    outb(0x21, 0x01);
    outb(0xA1, 0x01);

    /* Enable IRQ0 only; all other hardware IRQs remain masked. */
    outb(0x21, 0xFE);
    outb(0xA1, 0xFF);
}

int clock_init(void)
{
    struct idt_pointer idtp;
    uint32_t i;

    __asm__ volatile ("cli");

    for (i = 0; i < IDT_ENTRIES; i++) {
        idt[i].offset_low = 0;
        idt[i].selector = 0;
        idt[i].zero = 0;
        idt[i].flags = 0;
        idt[i].offset_high = 0;
    }

    idt_set_gate(IRQ0_VECTOR, (uint32_t)irq0_stub);
    idtp.limit = sizeof(idt) - 1U;
    idtp.base = (uint32_t)idt;
    __asm__ volatile ("lidt %0" : : "m"(idtp));

    pic_remap();

    outb(PIT_COMMAND, 0x36);
    outb(PIT_CHANNEL0, (uint8_t)(PIT_DIVISOR & 0xFF));
    outb(PIT_CHANNEL0, (uint8_t)((PIT_DIVISOR >> 8) & 0xFF));

    clock_ticks = 0;
    preempt = quantum;
    __asm__ volatile ("sti");
    return OK;
}

void clkhandler(void)
{
    outb(0x20, 0x20);
    clock_ticks++;

    if (preempt > 0) {
        preempt--;
    }

    if (preempt == 0) {
        preempt = quantum;
        resched();
    }
}
