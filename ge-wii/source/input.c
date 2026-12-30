/*
 * input.c: divides all controllers over the game's four N64 ports.
 *
 * In the menu and in a level for one player every controller controls player 1; the one used last
 * counts. With more players each controller gets its own player: first GameCube, then the
 * N64 controller on USB, then Wii Remotes. A Wii Remote only counts as a player once a button on
 * it has been pressed: it is often still on from the Homebrew Channel.
 * If a player's controller drops out during a game, the next controller on which someone presses a
 * button takes over that player.
 */
#include <gccore.h>
#include <string.h>

#include "device.h"
#include "n64_os.h"
#include "test_script.h"
#include "wii_controls.h"

#define CONTROLLERS 4
#define TYPE_NORMAL 0x0005
#define CARD_ON     0x01
#define NO_RESPONSE 0x8
#define C_THRESHOLD 50
#define STICK_REST  6    /* play around the centre */
#define TRIGGER_ON  90   /* from this far (out of about 200) a shoulder button counts as pressed, */
#define TRIGGER_OFF 60   /* and below this as released; so the click at the bottom is not needed */

/* The right shoulder button shoots and the left one aims, as in later shooters. */
static const struct { uint16_t gamecube, n64; } buttons[] = {
    {PAD_BUTTON_A, N64_A},       {PAD_BUTTON_B, N64_B},         {PAD_TRIGGER_R, N64_Z},
    {PAD_TRIGGER_L, N64_R},      {PAD_TRIGGER_Z, N64_L},        {PAD_BUTTON_START, N64_START},
    {PAD_BUTTON_UP, N64_UP},     {PAD_BUTTON_DOWN, N64_DOWN},   {PAD_BUTTON_LEFT, N64_LEFT},
    {PAD_BUTTON_RIGHT, N64_RIGHT},
};

static uint32_t connected; /* GameCube ports */
static PADStatus pads[CONTROLLERS];

static void press_trigger(int channel, uint16_t button, int depth)
{
    static uint16_t held[CONTROLLERS];

    if (depth >= TRIGGER_ON)
        held[channel] |= button;
    else if (depth < TRIGGER_OFF)
        held[channel] &= ~button;
    pads[channel].button |= held[channel] & button;
}

/*
 * Reads all controllers. libogc's PAD_ScanPads does this too, but looks for empty ports
 * again every time, which disturbs controllers signing on. We look once per second.
 */
static void scan(void)
{
    static int reads;
    PADStatus fresh[CONTROLLERS];
    uint32_t missing = 0;

    PAD_Read(fresh);
    for (int i = 0; i < CONTROLLERS; i++) {
        if (fresh[i].err == PAD_ERR_NONE) {
            connected |= 1 << i;
            pads[i] = fresh[i];
            press_trigger(i, PAD_TRIGGER_L, fresh[i].triggerL);
            press_trigger(i, PAD_TRIGGER_R, fresh[i].triggerR);
        } else if (fresh[i].err == PAD_ERR_NO_CONTROLLER) {
            connected &= ~(1 << i);
            missing |= PAD_CHAN0_BIT >> i;
        }
        /* Otherwise there is no new answer yet (and everything is zero): the previous state still holds. */
    }
    if (++reads % 60 == 0 && missing)
        PAD_Reset(missing);
}

/* A GameCube stick reaches about 100 and diagonally 72; on the N64 that is 80 and 60 to 70. */
static int8_t stick(int value)
{
    value = value > STICK_REST ? value - STICK_REST : value < -STICK_REST ? value + STICK_REST : 0;
    value = value * 9 / 10;
    return value > 80 ? 80 : value < -80 ? -80 : value;
}

static uint16_t read_buttons(const PADStatus *pad)
{
    uint16_t held = pad->button, result = 0;

    for (size_t i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++)
        if (held & buttons[i].gamecube)
            result |= buttons[i].n64;
    if (pad->substickY > C_THRESHOLD)  result |= N64_C_UP;
    if (pad->substickY < -C_THRESHOLD) result |= N64_C_DOWN;
    if (pad->substickX < -C_THRESHOLD) result |= N64_C_LEFT;
    if (pad->substickX > C_THRESHOLD)  result |= N64_C_RIGHT;
    return result;
}

/* ---- Dividing over the players ---- */

enum { GAMECUBE = 0, USB_N64 = CONTROLLERS, REMOTE, DEVICES = REMOTE + REMOTES };
#define NOBODY -1
#define STICK_USED 30

static Device devices[DEVICES];
static bool joined[DEVICES];
static int8_t player_of[DEVICES] = {[0 ... DEVICES - 1] = NOBODY};
static int last_used;           /* player 1's device while everyone is player 1 */
static bool everyone_is_first = true;
static bool rumble[CONTROLLERS];

static void read_gamecube(void)
{
    scan();
    for (int i = 0; i < CONTROLLERS; i++) {
        Device *d = &devices[GAMECUBE + i];

        *d = (Device){.present = connected & (1 << i)};
        if (!d->present)
            continue;
        d->buttons = read_buttons(&pads[i]);
        d->stick_x = stick(pads[i].stickX);
        d->stick_y = stick(pads[i].stickY);
        test_script_input(i, &d->buttons, &d->stick_x, &d->stick_y);
    }
}

/* Gives this device the first player whose own controller is gone. */
static bool take_over(int device)
{
    int from = NOBODY;

    for (int i = 0; i < DEVICES; i++)
        if (player_of[i] != NOBODY && player_of[i] < game_player_count() && !devices[i].present &&
            (from == NOBODY || player_of[i] < player_of[from]))
            from = i;
    if (from == NOBODY)
        return false;
    player_of[device] = player_of[from];
    player_of[from] = NOBODY;
    return true;
}

/* While everyone controls player 1 the list closes up; not during a game with more players. */
static void assign_players(void)
{
    uint32_t taken = 0;

    for (int i = 0; i < DEVICES; i++) {
        if (everyone_is_first)
            player_of[i] = NOBODY;
        else if (player_of[i] != NOBODY)
            taken |= 1 << player_of[i];
    }
    for (int i = 0; i < DEVICES; i++) {
        if (!devices[i].present)
            joined[i] = false;
        else if (devices[i].buttons || (i < REMOTE && everyone_is_first))
            joined[i] = true;
        if (player_of[i] >= game_player_count() && devices[i].buttons && take_over(i))
            continue; /* was spare */
        if (!joined[i] || player_of[i] != NOBODY || take_over(i))
            continue;
        for (int p = 0; p < CONTROLLERS; p++) {
            if (!(taken & (1 << p))) {
                taken |= 1 << p;
                player_of[i] = p;
                break;
            }
        }
    }
}

static bool in_use(const Device *d)
{
    return d->buttons || d->stick_x > STICK_USED || d->stick_x < -STICK_USED ||
           d->stick_y > STICK_USED || d->stick_y < -STICK_USED;
}

static void find_last_used(void)
{
    if (devices[last_used].present && in_use(&devices[last_used]))
        return;
    for (int i = 0; i < DEVICES; i++)
        if (devices[i].present && (in_use(&devices[i]) || !devices[last_used].present)) {
            last_used = i;
            return;
        }
}

/* Which device controls this player? */
static const Device *device_of(int player)
{
    static const Device none;

    if (player == 0 && everyone_is_first)
        return &devices[last_used];
    for (int i = 0; i < DEVICES; i++)
        if (player_of[i] == player)
            return &devices[i];
    return &none;
}

/*
 * Port 1 always appears occupied. A Wii Remote may take seconds to sign on, and without a controller
 * at startup the game tells you to switch off the console.
 */
static bool port_in_use(int player)
{
    return player == 0 || device_of(player)->present;
}

static void drive_rumble(void)
{
    static bool running[DEVICES];

    for (int i = 0; i < DEVICES; i++) {
        bool first = everyone_is_first && i == last_used;
        int player = first ? 0 : everyone_is_first && player_of[i] == 0 ? NOBODY : player_of[i];
        bool on = devices[i].present && player != NOBODY && rumble[player];

        if (on == running[i])
            continue;
        running[i] = on;
        if (i < USB_N64)
            PAD_ControlMotor(i, on ? PAD_MOTOR_RUMBLE : PAD_MOTOR_STOP);
        else if (i == USB_N64)
            usb_n64_rumble(on);
        else
            remote_rumble(i - REMOTE, on);
    }
}

static void read_all(void)
{
    bool in_menu[REMOTES];

    everyone_is_first = game_everyone_is_first();
    for (int i = 0; i < REMOTES; i++)
        in_menu[i] = game_in_menu(everyone_is_first || player_of[REMOTE + i] == NOBODY
                                      ? 0 : player_of[REMOTE + i]);
    read_gamecube();
    usb_n64_read(&devices[USB_N64]);
    remote_read(&devices[REMOTE], in_menu);
    assign_players();
    find_last_used();
    drive_rumble();
}

void osContGetQuery(N64ContStatus *status)
{
    read_all();
    for (int i = 0; i < CONTROLLERS; i++) {
        bool present = port_in_use(i);

        status[i].type = present ? TYPE_NORMAL : 0;
        status[i].status = present ? CARD_ON : 0; /* rumble is built in */
        status[i].error = present ? 0 : NO_RESPONSE;
    }
}

int32_t osContInit(N64MesgQueue *queue, uint8_t *pattern, N64ContStatus *status)
{
    (void)queue;
    /* Controllers only sign on a few frames after power-on; the game asks once. */
    for (int i = 0; i < 30 && !device_of(0)->present; i++) {
        VIDEO_WaitVSync();
        read_all();
    }
    osContGetQuery(status);
    *pattern = 0;
    for (int i = 0; i < CONTROLLERS; i++)
        *pattern |= port_in_use(i) << i;
    SYS_Report("controllers: %x\n", *pattern);
    return 0;
}

/* On the N64 the answer comes later; here it is there at once. */
int32_t osContStartQuery(N64MesgQueue *queue)
{
    (void)queue;
    os_send_event(N64_EVENT_SI);
    return 0;
}

int32_t osContStartReadData(N64MesgQueue *queue)
{
    return osContStartQuery(queue);
}

void osContGetReadData(N64ContPad *out)
{
    read_all();
    memset(out, 0, CONTROLLERS * sizeof(*out));
    for (int i = 0; i < CONTROLLERS; i++) {
        const Device *d = device_of(i);

        if (!port_in_use(i)) {
            out[i].error = NO_RESPONSE;
            continue;
        }
        out[i].button = d->buttons;
        out[i].stick_x = d->stick_x;
        out[i].stick_y = d->stick_y;
    }
}

void input_rumble(int channel, bool on)
{
    rumble[channel] = on;
}

/* After the game or after a crash; also allowed when the game itself has stopped. */
void input_stop_rumble(void)
{
    for (int i = 0; i < CONTROLLERS; i++) {
        PAD_ControlMotor(i, PAD_MOTOR_STOP_HARD);
        remote_rumble(i, false);
    }
    usb_n64_rumble(false);
}

/* ---- The extras the game asks for; see wii_controls.h ---- */

bool input_wii_controls(int player, WiiControls *out)
{
    const Device *d = device_of(player);

    if (!d->present || !d->remote)
        return false;
    *out = (WiiControls){d->pointing, d->point_x, d->point_y, d->stick_x, d->stick_y,
                         d->crouch, d->previous_weapon, d->detonate};
    return true;
}
