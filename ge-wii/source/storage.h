/* storage.h: saved games and log on the SD card or USB drive. */
#ifndef STORAGE_H
#define STORAGE_H

#include <stdbool.h>
#include <stdint.h>

#define EEPROM_SIZE 512
#define RECENT_LINES  9
#define RECENT_LENGTH 78

/* pi.c: the cartridge's save memory; changes counts every time the game writes. */
extern uint8_t eeprom[EEPROM_SIZE];
extern volatile uint32_t eeprom_changes;

void storage_init(const char *device);
void storage_update(bool now);
/* Writes the latest messages to log.txt. Gives false if nothing reached the card. */
bool storage_write_log(void);

/* What went wrong last while writing, or an empty text. */
const char *storage_problem(void);

/* The latest messages, from old (0) to new (RECENT_LINES - 1). */
const char *storage_recent_line(int number);

#endif
