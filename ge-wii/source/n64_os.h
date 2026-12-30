/*
 * n64_os.h: the N64 structures our system layer needs.
 *
 * The Wii side cannot use the N64 headers, because the names clash with libogc.
 * game_glue.c does know the original headers and checks that the layout is the same.
 */
#ifndef N64_OS_H
#define N64_OS_H

#include <stdint.h>

typedef struct {
    void *unused[2];
    int32_t valid_count, first, capacity;
    void **messages;
} N64MesgQueue;

typedef struct {
    uint16_t button;
    int8_t stick_x, stick_y;
    uint8_t error;
} N64ContPad;

typedef struct {
    uint16_t type;
    uint8_t status, error;
} N64ContStatus;

/* The start of OSTask; we need no more than this. */
typedef struct {
    uint32_t type, flags;
    void *ucode_boot;
    uint32_t ucode_boot_size;
    void *ucode;
    uint32_t ucode_size;
    void *ucode_data;
    uint32_t ucode_data_size;
    void *dram_stack;
    uint32_t dram_stack_size;
    void *output_buff, *output_buff_size;
    void *data_ptr;
    uint32_t data_size;
} N64Task;

#define N64_TASK_GFX 1
#define N64_CART     0x10000000u

enum { N64_EVENT_SP = 4, N64_EVENT_SI = 5, N64_EVENT_DP = 9, N64_EVENT_COUNT = 24 };

/* os.c */
void os_send_event(int event);
void os_on_retrace(void);
void os_show_threads(void);
/* pi.c */
void rom_set(const uint8_t *data, uint32_t size);

#endif
