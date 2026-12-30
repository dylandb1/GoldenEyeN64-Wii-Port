/*
 * usb_n64.c: the Nintendo 64 controller for the Switch, on a USB port of the Wii.
 *
 * USB does not answer at fixed times. So a thread of its own talks to the controller, and the
 * game only reads the last known state.
 */
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/machine/processor.h>
#include <ogc/usb.h>
#include <string.h>
#include <unistd.h>

#include "device.h"
#include "switch_pad.h"

#define NINTENDO       0x057E
#define N64_CONTROLLER 0x2019
#define MAX_DEVICES    16
#define PRIORITY       110  /* above the game: it costs next to nothing and this way a button press gets through at once */
#define SILENCE        8    /* no message this many times in a row: start again */
#define RUMBLE_EVERY   50   /* milliseconds; the controller stops by itself if we do not repeat it */

static Device state;
static volatile bool rumble_wanted;
static volatile bool started;

static s32 file = -1;
static uint8_t in_end = 0x81, out_end = 0x01;
static uint8_t in_buffer[SWITCH_PACKET] ATTRIBUTE_ALIGN(32);
static uint8_t out_buffer[SWITCH_PACKET] ATTRIBUTE_ALIGN(32);
static volatile bool reading;
static bool asked;
static volatile s32 read_result;

static s32 on_read(s32 result, void *data)
{
    (void)data;
    read_result = result;
    reading = false;
    return 0;
}

int switch_send(const uint8_t packet[SWITCH_PACKET])
{
    memcpy(out_buffer, packet, SWITCH_PACKET);
    return USB_WriteIntrMsg(file, out_end, SWITCH_PACKET, out_buffer);
}

/* A read request cannot be cancelled: after a timeout the next call goes on waiting. */
int switch_receive(uint8_t packet[SWITCH_PACKET], int milliseconds)
{
    u64 end = gettime() + millisecs_to_ticks(milliseconds);

    if (!asked) {
        reading = true;
        if (USB_ReadIntrMsgAsync(file, in_end, SWITCH_PACKET, in_buffer, on_read, NULL) < 0) {
            reading = false;
            return -1;
        }
        asked = true;
    }
    while (reading) {
        if (gettime() > end)
            return 0;
        usleep(1000);
    }
    asked = false;
    if (read_result > 0)
        memcpy(packet, in_buffer, SWITCH_PACKET);
    return read_result > 0 ? read_result : -1;
}

static bool find_endpoints(void)
{
    usb_devdesc device;
    bool found = false;

    if (USB_GetDescriptors(file, &device) < 0)
        return true; /* then use the usual numbers */
    for (int c = 0; c < device.bNumConfigurations && !found; c++) {
        const usb_configurationdesc *config = &device.configurations[c];

        for (int i = 0; i < config->bNumInterfaces && !found; i++) {
            const usb_interfacedesc *face = &config->interfaces[i];
            uint8_t in = 0, out = 0;

            for (int e = 0; e < face->bNumEndpoints; e++) {
                const usb_endpointdesc *end = &face->endpoints[e];

                if ((end->bmAttributes & 3) != USB_ENDPOINT_INTERRUPT)
                    continue;
                if (end->bEndpointAddress & USB_ENDPOINT_IN)
                    in = end->bEndpointAddress;
                else
                    out = end->bEndpointAddress;
            }
            if (in && out) {
                in_end = in;
                out_end = out;
                found = true;
            }
        }
    }
    USB_FreeDescriptors(&device);
    return found;
}

static bool open_controller(void)
{
    static usb_device_entry devices[MAX_DEVICES] ATTRIBUTE_ALIGN(32);
    u8 count = 0;

    if (USB_GetDeviceList(devices, MAX_DEVICES, USB_CLASS_HID, &count) < 0)
        return false;
    for (int i = 0; i < count && i < MAX_DEVICES; i++) {
        if (devices[i].vid != NINTENDO || devices[i].pid != N64_CONTROLLER)
            continue;
        if (USB_OpenDevice(devices[i].device_id, NINTENDO, N64_CONTROLLER, &file) < 0) {
            SYS_Report("USB: N64 controller seen, but it cannot be opened\n");
            return false;
        }
        if (find_endpoints())
            return true;
        SYS_Report("USB: N64 controller does not have the expected connections\n");
        USB_CloseDevice(&file);
        return false;
    }
    return false;
}

static void publish(const SwitchPad *pad)
{
    u32 level = IRQ_Disable();

    state.present = true;
    state.buttons = pad->buttons;
    state.stick_x = pad->stick_x;
    state.stick_y = pad->stick_y;
    IRQ_Restore(level);
}

/* Talks to the controller until it is unplugged or stays silent. */
static void use_controller(void)
{
    SwitchPad pad;
    uint8_t packet[SWITCH_PACKET];
    int silent = 0;
    bool rumbling = false;
    u64 next_rumble = 0;

    if (!switch_pad_start(&pad)) {
        SYS_Report("USB: N64 controller does not answer\n");
        return;
    }
    SYS_Report("USB: N64 controller ready, stick x %d %d %d, y %d %d %d\n", pad.x.low, pad.x.center,
               pad.x.high, pad.y.low, pad.y.center, pad.y.high);
    while (silent < SILENCE) {
        int length = switch_receive(packet, 100);
        bool wanted = rumble_wanted;

        if (length < 0)
            break;
        silent = length ? 0 : silent + 1;
        if (switch_pad_parse(&pad, packet, length))
            publish(&pad);
        if ((wanted && gettime() > next_rumble) || wanted != rumbling) {
            if (switch_pad_rumble(&pad, wanted) < 0)
                break;
            rumbling = wanted;
            next_rumble = gettime() + millisecs_to_ticks(RUMBLE_EVERY);
        }
    }
    SYS_Report("USB: N64 controller gone\n");
}

static void *run(void *argument)
{
    (void)argument;
    if (USB_Initialize() < 0)
        return NULL;
    for (;;) {
        if (open_controller()) {
            use_controller();
            memset(&state, 0, sizeof(state));
            USB_CloseDevice(&file);
            file = -1;
            while (reading) /* the last read request comes back with an error */
                usleep(10000);
            asked = false;
        }
        sleep(1);
    }
    return NULL;
}

void usb_n64_read(Device *out)
{
    static uint8_t stack[16 * 1024] ATTRIBUTE_ALIGN(32);
    static lwp_t thread;

    if (!started) {
        started = true;
        LWP_CreateThread(&thread, run, NULL, stack, sizeof(stack), PRIORITY);
    }
    *out = state;
}

void usb_n64_rumble(bool on)
{
    rumble_wanted = on;
}
