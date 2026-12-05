/* memory.h - Memory manager interface */
#ifndef MEMORY_H
#define MEMORY_H

#include "Kacchi.h"

typedef struct memblk {
    struct memblk *mnext;
    uint32_t mlength;
} memblk;

/* Free-list sentinel. Mainly exposed for kernel-level inspection/debugging. */
extern memblk memlist;

/* Initialize the free-memory region after the loaded kernel. */
int memory_init(void);

/* Allocate heap memory; returns NULL if allocation fails. */
char *getmem(uint32_t nbytes);

/* Return a previously allocated block. The caller must provide its size. */
int freemem(char *blkaddr, uint32_t nbytes);

/* Allocate stack space and return the initial top-of-stack address. */
char *getstk(uint32_t nbytes);

/* Memory statistics. */
uint32_t get_free_memory(void);
uint32_t get_heap_size(void);

#endif
