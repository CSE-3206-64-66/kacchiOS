/* memory_test.c - Memory manager test suite */

#include "memory_test.h"
#include "Kacchi.h"
#include "memory.h"
#include "serial.h"

void test_memory(void)
{
    uint32_t initial;
    uint32_t after_alloc;
    uint32_t after_free;

    char *ptr1;
    char *ptr2;

    serial_puts("\n--- Memory Manager Test ---\n");

    initial = get_free_memory();

    serial_puts("Initial free memory: ");
    /* We'll print the actual value in the next step. */

    ptr1 = getmem(100);
    ptr2 = getmem(200);

    if (ptr1 != NULL && ptr2 != NULL) {
        serial_puts("\n[PASS] Two allocations successful\n");
    } else {
        serial_puts("\n[FAIL] Allocation failed\n");
        return;
    }

    after_alloc = get_free_memory();

    if (initial - after_alloc == 304) {
        serial_puts("[PASS] Free memory decreased correctly\n");
    } else {
        serial_puts("[FAIL] Incorrect free memory count\n");
    }

    if (freemem(ptr1, 100) == OK) {
        serial_puts("[PASS] First deallocation successful\n");
    }

    if (freemem(ptr2, 200) == OK) {
        serial_puts("[PASS] Second deallocation successful\n");
    }

    /* Test double-free protection */
    if (freemem(ptr1, 100) == SYSERR) {
        serial_puts("[PASS] Double-free prevented\n");
    } else {
        serial_puts("[FAIL] Double-free protection failed\n");
    }

    after_free = get_free_memory();

    if (after_free == initial) {
        serial_puts("[PASS] Free memory restored\n");
    } else {
        serial_puts("[FAIL] Free memory not restored\n");
    }

    serial_puts("--- Test Finished ---\n");

    char *a = getmem(100);
    char *b = getmem(100);
    char *c = getmem(100);

    freemem(a, 100);
    freemem(c, 100);
    freemem(b, 100);

    char *merged = getmem(304);

    if (merged != NULL) {
        serial_puts("[PASS] Memory coalescing works\n");
    } else {
        serial_puts("[FAIL] Memory coalescing failed\n");
    }

    if (merged != NULL) {
        freemem(merged, 304);
    }

    uint32_t before_stack;
    uint32_t after_stack;
    char *stack;

    before_stack = get_free_memory();

    stack = getstk(1024);

    after_stack = get_free_memory();

    if (stack != NULL) {
        serial_puts("[PASS] Stack allocation successful\n");
    } else {
        serial_puts("[FAIL] Stack allocation failed\n");
    }

    if (before_stack - after_stack == 1024) {
        serial_puts("[PASS] Stack memory accounting correct\n");
    } else {
        serial_puts("[FAIL] Stack memory accounting incorrect\n");
    }

    if (stack != NULL) {
        if (freemem(stack - 1020, 1024) == OK) {
            serial_puts("[PASS] Stack memory deallocation successful\n");
        } else {
            serial_puts("[FAIL] Stack memory deallocation failed\n");
        }
    }
}
