/* kernel.c - Main kernel with null process */
#include "types.h"
#include "serial.h"
#include "string.h"
#include "Kacchi.h"
#include "memory.h"
#include "memory_test.h"
#include "proc_test.h"
#include "process.h"
#include "scheduler.h"
#include "clock.h"
#include "visualization.h"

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

    if (strcmp(input, "memory_test") == 0) {
        test_memory();
        return 1;
    }

    if (strcmp(input, "process_test") == 0) {
        test_process();
        return 1;
    }

    if (strcmp(input, "visualize") == 0) {
        visualize();
        return 1;
    }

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