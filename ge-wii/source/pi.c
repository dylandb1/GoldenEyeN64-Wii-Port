/* pi.c: reading from the cartridge and from the storage for saved games. */
#include <gccore.h>
#include <string.h>

#include "n64_os.h"
#include "storage.h"

#define EEPROM_BLOCK 8

int32_t osSendMesg(N64MesgQueue *queue, void *message, int32_t flag);

static const uint8_t *rom;
static uint32_t rom_size;
uint8_t eeprom[SAVE_SIZE]; /* storage.c keeps this on the card */
volatile uint32_t eeprom_changes;
#ifdef COOP
int eeprom_part;
#define EEPROM (eeprom + eeprom_part * EEPROM_SIZE)
#else
#define EEPROM eeprom
#endif

void rom_set(const uint8_t *data, uint32_t size)
{
    rom = data;
    rom_size = size;
}

int32_t osPiStartDma(void *request, int32_t priority, int32_t direction, uint32_t address,
                     void *memory, uint32_t size, N64MesgQueue *queue)
{
    uint32_t offset = address - N64_CART;

    (void)priority;
    if (direction != 0)
        SYS_Report("pi: skipped writing to the cartridge\n");
    else if (offset < rom_size && size <= rom_size - offset)
        memcpy(memory, rom + offset, size);
    else
        SYS_Report("pi: read outside the ROM: %08x, %u bytes\n", (unsigned)address, (unsigned)size);
    return osSendMesg(queue, request, 0);
}

int32_t osPiReadIo(uint32_t address, uint32_t *data)
{
    (void)address;
    *data = 0;
    return 0;
}

int32_t osEepromProbe(N64MesgQueue *queue)
{
    (void)queue;
    return 1; /* 4 kilobit, as in the GoldenEye cartridge */
}

int32_t osEepromLongRead(N64MesgQueue *queue, uint8_t block, uint8_t *data, int size)
{
    uint32_t offset = block * EEPROM_BLOCK;

    (void)queue;
    if (offset + size > EEPROM_SIZE)
        return -1;
    memcpy(data, EEPROM + offset, size);
    return 0;
}

int32_t osEepromLongWrite(N64MesgQueue *queue, uint8_t block, const uint8_t *data, int size)
{
    uint32_t offset = block * EEPROM_BLOCK;

    (void)queue;
    if (offset + size > EEPROM_SIZE)
        return -1;
    if (memcmp(EEPROM + offset, data, size) != 0) {
        memcpy(EEPROM + offset, data, size);
        eeprom_changes++;
    }
    return 0;
}

int32_t osEepromRead(N64MesgQueue *queue, uint8_t block, uint8_t *data)
{
    return osEepromLongRead(queue, block, data, EEPROM_BLOCK);
}

int32_t osEepromWrite(N64MesgQueue *queue, uint8_t block, const uint8_t *data)
{
    return osEepromLongWrite(queue, block, data, EEPROM_BLOCK);
}
