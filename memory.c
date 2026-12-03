/* memory.c - Simple free-list memory manager for kacchiOS */

#include "memory.h"

/* Set by link.ld to the first address after the kernel image and BSS. */
extern char __kernel_end;

memblk memlist = { NULL, 0 };

static uint32_t heap_start = 0;
static uint32_t heap_end = 0;
static int initialized = 0;

static int align_size(uint32_t nbytes, uint32_t *aligned)
{
    if (nbytes == 0 || nbytes > 0xFFFFFFFFU - (MEM_ALIGNMENT - 1U)) {
        return SYSERR;
    }

    *aligned = (nbytes + MEM_ALIGNMENT - 1U) & ~(MEM_ALIGNMENT - 1U);
    return OK;
}

int memory_init(void)
{
    uint32_t start;
    uint32_t end;
    memblk *first;

    if (initialized) {
        return SYSERR;
    }

    /* Keep the heap start page-aligned and beyond all kernel sections. */
    start = (uint32_t)&__kernel_end;
    start = (start + 0xFFFU) & ~0xFFFU;
    end = KACCHI_MEMORY_END & ~(MEM_ALIGNMENT - 1U);

    if (start >= end || end - start < sizeof(memblk)) {
        return SYSERR;
    }

    heap_start = start;
    heap_end = end;

    first = (memblk *)heap_start;
    first->mnext = NULL;
    first->mlength = heap_end - heap_start;

    memlist.mnext = first;
    memlist.mlength = first->mlength;
    initialized = 1;

    return OK;
}

char *getmem(uint32_t nbytes)
{
    memblk *prev;
    memblk *curr;
    memblk *leftover;
    uint32_t size;

    if (!initialized || align_size(nbytes, &size) == SYSERR) {
        return NULL;
    }

    if (size > memlist.mlength) {
        return NULL;
    }

    prev = &memlist;
    curr = memlist.mnext;

    /* First-fit search: use the first free block large enough. */
    while (curr != NULL) {
        if (curr->mlength >= size) {
            if (curr->mlength == size) {
                prev->mnext = curr->mnext;
            } else {
                leftover = (memblk *)((uint32_t)curr + size);
                leftover->mnext = curr->mnext;
                leftover->mlength = curr->mlength - size;
                prev->mnext = leftover;
            }

            memlist.mlength -= size;
            return (char *)curr;
        }

        prev = curr;
        curr = curr->mnext;
    }

    return NULL;
}

int freemem(char *blkaddr, uint32_t nbytes)
{
    memblk *block;
    memblk *prev;
    memblk *next;
    uint32_t addr;
    uint32_t size;
    uint32_t prev_end;

    if (!initialized || blkaddr == NULL ||
        align_size(nbytes, &size) == SYSERR) {
        return SYSERR;
    }

    addr = (uint32_t)blkaddr;

    if ((addr & (MEM_ALIGNMENT - 1U)) != 0 ||
        addr < heap_start || addr >= heap_end ||
        size > heap_end - addr ||
        size > (heap_end - heap_start) - memlist.mlength) {
        return SYSERR;
    }

    block = (memblk *)addr;
    prev = &memlist;
    next = memlist.mnext;

    /* Find the insertion point; the free list stays address-sorted. */
    while (next != NULL && (uint32_t)next < addr) {
        prev = next;
        next = next->mnext;
    }

    if (prev == &memlist) {
        prev_end = 0;
    } else {
        prev_end = (uint32_t)prev + prev->mlength;
    }

    /* Reject overlap with either neighboring free block (double-free too). */
    if ((prev != &memlist && addr < prev_end) ||
        (next != NULL && addr + size > (uint32_t)next)) {
        return SYSERR;
    }

    memlist.mlength += size;

    /* Merge with the previous block when the ranges are adjacent. */
    if (prev != &memlist && prev_end == addr) {
        prev->mlength += size;
        block = prev;
    } else {
        block->mnext = next;
        block->mlength = size;
        prev->mnext = block;
    }

    /* Then merge the resulting block with the next block if adjacent. */
    if (next != NULL &&
        (uint32_t)block + block->mlength == (uint32_t)next) {
        block->mlength += next->mlength;
        block->mnext = next->mnext;
    }

    return OK;
}

char *getstk(uint32_t nbytes)
{
    memblk *prev;
    memblk *curr;
    memblk *fits;
    memblk *fitsprev;
    uint32_t size;
    uint32_t stack_start;
    uint32_t stack_top;

    if (!initialized || align_size(nbytes, &size) == SYSERR) {
        return NULL;
    }

    if (size > memlist.mlength) {
        return NULL;
    }

    prev = &memlist;
    curr = memlist.mnext;
    fits = NULL;
    fitsprev = NULL;

    /* Keep the last fitting block, i.e. allocate from the highest address. */
    while (curr != NULL) {
        if (curr->mlength >= size) {
            fits = curr;
            fitsprev = prev;
        }
        prev = curr;
        curr = curr->mnext;
    }

    if (fits == NULL) {
        return NULL;
    }

    if (fits->mlength == size) {
        fitsprev->mnext = fits->mnext;
        stack_start = (uint32_t)fits;
    } else {
        fits->mlength -= size;
        stack_start = (uint32_t)fits + fits->mlength;
    }

    memlist.mlength -= size;
    stack_top = stack_start + size;

    /* XINU-style initial stack pointer: leave one word below the block end. */
    return (char *)(stack_top - sizeof(uint32_t));
}

uint32_t get_free_memory(void)
{
    return initialized ? memlist.mlength : 0;
}

uint32_t get_heap_size(void)
{
    return initialized ? heap_end - heap_start : 0;
}
