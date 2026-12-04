/* kernel.c - Main kernel with null process */
#include "types.h"
#include "serial.h"
#include "string.h"
#include "Kacchi.h"
#include "memory.h"
#include "proc_test.h"
#include "process.h"
#include "scheduler.h"
#include "clock.h"

#define MAX_INPUT 128

static void serial_put_uint(uint32_t value)
{
    char digits[10];
    int count = 0;

    if (value == 0) {
        serial_putc('0');
        return;
    }

    while (value > 0) {
        digits[count++] = (char)('0' + value % 10U);
        value /= 10U;
    }

    while (count > 0) {
        serial_putc(digits[--count]);
    }
}

static int handle_shell_command(const char *input)
{
    uint32_t value = 0;
    uint32_t digit;
    int i;

    if (strcmp(input, "quantum") == 0) {
        serial_puts("Current quantum: ");
        serial_put_uint(quantum);
        serial_puts(" ticks\n");
        return 1;
    }

    if (input[0] != 'q' || input[1] != 'u' || input[2] != 'a' ||
        input[3] != 'n' || input[4] != 't' || input[5] != 'u' ||
        input[6] != 'm' || input[7] != ' ') {
        return 0;
    }

    i = 8;
    if (input[i] < '0' || input[i] > '9') {
        serial_puts("Usage: quantum <positive tick count>\n");
        return 1;
    }

    while (input[i] >= '0' && input[i] <= '9') {
        digit = (uint32_t)(input[i] - '0');
        if (value > (0xFFFFFFFFU - digit) / 10U) {
            serial_puts("Quantum is too large\n");
            return 1;
        }
        value = value * 10U + digit;
        i++;
    }

    if (input[i] != '\0' || value == 0) {
        serial_puts("Usage: quantum <positive tick count>\n");
    } else if (set_quantum(value) == OK) {
        serial_puts("Quantum set to ");
        serial_put_uint(quantum);
        serial_puts(" ticks\n");
    } else {
        serial_puts("Unable to set quantum\n");
    }

    return 1;
}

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


void kmain(void) {
    char input[MAX_INPUT];
    int pos = 0;
    
    /* Initialize hardware */
    serial_init();

    //For memory manager
    if (memory_init() != OK) {
    serial_puts("Memory manager initialization failed!\n");

        for (;;) {
        __asm__ volatile ("cli; hlt");
        }
    }

    test_memory();

    serial_puts("Memory manager initialized.\n");

    if (proc_init() != OK) {
        serial_puts("Process manager initialization failed!\n");
        for (;;) {
            __asm__ volatile ("cli; hlt");
        }
    }

    if (clock_init() != OK) {
        serial_puts("Clock initialization failed!\n");
        for (;;) {
            __asm__ volatile ("cli; hlt");
        }
    }

    serial_puts("Process manager and 1 ms clock initialized.\n");
    test_process();
    
    /* Print welcome message */
    serial_puts("\n");
    serial_puts("========================================\n");
    serial_puts("    kacchiOS - Minimal Baremetal OS\n");
    serial_puts("========================================\n");
    serial_puts("Hello from kacchiOS!\n");
    serial_puts("Running null process...\n\n");
    
    /* Main loop - the "null process" */
    while (1) {
        serial_puts("kacchiOS> ");
        pos = 0;
        
        /* Read input line */
        while (1) {
            char c = serial_getc();
            
            /* Handle Enter key */
            if (c == '\r' || c == '\n') {
                input[pos] = '\0';
                serial_puts("\n");
                break;
            }
            /* Handle Backspace */
            else if ((c == '\b' || c == 0x7F) && pos > 0) {
                pos--;
                serial_puts("\b \b");  /* Erase character on screen */
            }
            /* Handle normal characters */
            else if (c >= 32 && c < 127 && pos < MAX_INPUT - 1) {
                input[pos++] = c;
                serial_putc(c);  /* Echo character */
            }
        }
        
        if (pos > 0 && !handle_shell_command(input)) {
            serial_puts("You typed: ");
            serial_puts(input);
            serial_puts("\n");
        }
    }
    
    /* Should never reach here */
    for (;;) {
        __asm__ volatile ("hlt");
    }
}