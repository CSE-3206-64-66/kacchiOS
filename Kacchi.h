/* Kacchi.h - Common kernel definitions for kacchiOS */
#ifndef KACCHI_H
#define KACCHI_H

#include "types.h"

#define OK      1
#define SYSERR  (-1)

#define MEM_ALIGNMENT 8U

/*
 * The current Makefile runs QEMU with -m 64M.
 * This is a temporary upper bound until kacchiOS reads the
 * memory map supplied by a bootloader.
 */
#ifndef KACCHI_MEMORY_END
#define KACCHI_MEMORY_END 0x04000000U
#endif

#endif
