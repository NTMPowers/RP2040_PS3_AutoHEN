#include "bsp/board_api.h"
#include "tusb.h"
#include <string.h>
#include "hardware/pio.h"
#include "hardware/clocks.h"
#include "app.h"

// ====================================================================
// WS2812 (NeoPixel) Inline PIO Driver for RP2040 Zero (GPIO 16)
// ====================================================================
#define WS2812_PIN 16
#define LED_INTENSITY 5

static const uint16_t ws2812_program_instructions[] = {
    0x6221, //  0: out    x, 1            side 0 [2]
    0x1123, //  1: jmp    !x, 3           side 1 [1]
    0x1400, //  2: jmp    0               side 1 [4]
    0xa442, //  3: nop                    side 0 [4]
};
static const struct pio_program ws2812_program = {
    .instructions = ws2812_program_instructions,
    .length = 4,
    .origin = -1,
};

static inline pio_sm_config ws2812_program_get_default_config(uint offset) {
    pio_sm_config c = pio_get_default_sm_config();
    sm_config_set_wrap(&c, offset, offset + 3);
    sm_config_set_sideset(&c, 1, false, false);
    return c;
}

static void ws2812_init(void) {
    PIO pio = pio0;
    uint offset = pio_add_program(pio, &ws2812_program);
    pio_sm_config c = ws2812_program_get_default_config(offset);
    sm_config_set_sideset_pins(&c, WS2812_PIN);
    pio_gpio_init(pio, WS2812_PIN);
    pio_sm_set_consecutive_pindirs(pio, 0, WS2812_PIN, 1, true);
    sm_config_set_out_shift(&c, false, true, 24);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    float div = clock_get_hz(clk_sys) / (800000.0f * 10.0f);
    sm_config_set_clkdiv(&c, div);
    pio_sm_init(pio, 0, offset, &c);
    pio_sm_set_enabled(pio, 0, true);
}

static void ws2812_set_color(uint8_t r, uint8_t g, uint8_t b) {
    static uint32_t shown = UINT32_MAX;
    uint32_t color = ((uint32_t)(g) << 16) | ((uint32_t)(r) << 8) | b;
    if (color == shown) return;
    shown = color;
    pio_sm_put_blocking(pio0, 0, color << 8);
}

// ====================================================================
// Settings
// ====================================================================
#define MENU_SETTLE_MS     3000   // From external.xml being read to the first HEN button press
#define STICK_RELEASE_MS   500    // Lets the PS3 finish reading before the stick is removed
#define USB_OFF_MS         500    // Time off USB between being a stick and a controller
#define PAD_READY_MS       2000   // From the PS3 accepting the controller to the first button press
#define CONNECT_TIMEOUT_MS 10000  // Give up if the PS3 does not accept the controller
#define DONE_LED_MS        3000
#define BUTTON_POLL_MS     20

// ====================================================================
// Button Sequences
// ====================================================================
// Buttons 1-13 of the wired pad, one bit each
#define BTN_CROSS  (1u << 1)
#define BTN_L1     (1u << 4)
#define BTN_R1     (1u << 5)
#define BTN_SELECT (1u << 8)
#define BTN_L3     (1u << 10)

#define HAT_LEFT   6
#define HAT_NONE   8

typedef struct {
    uint16_t buttons;
    uint8_t hat;
    uint16_t duration;
} step_t;

// Left, Left, X: from where the XMB starts to Enable HEN
static const step_t HEN_STEPS[] = {
    { 0,         HAT_LEFT, 150 },
    { 0,         HAT_NONE, 100 },
    { 0,         HAT_LEFT, 150 },
    { 0,         HAT_NONE, 100 },
    { BTN_CROSS, HAT_NONE, 150 },
    { 0,         HAT_NONE, 200 },
};

// SELECT + L3 + L1 + R1: Refresh XML + Reload XMB in webMAN MOD
static const step_t REFRESH_STEPS[] = {
    { BTN_SELECT | BTN_L3 | BTN_L1 | BTN_R1, HAT_NONE, 1500 },
    { 0,                                     HAT_NONE, 200 },
};

// ====================================================================
// USB State
// ====================================================================
volatile usb_role_t usb_role = USB_AS_STICK;
static volatile bool usb_mounted = false;
static volatile bool usb_attached = false;

static void usb_attach(usb_role_t role) {
    usb_role = role;
    usb_mounted = false;
    usb_attached = true;
    boot_log_add(LOG_USB_CONNECT, role, 0, 0);
    tud_connect();
}

static void usb_detach(void) {
    usb_attached = false;
    usb_mounted = false;
    tud_disconnect();
    boot_log_add(LOG_USB_DISCONNECT, usb_role, 0, 0);
}

// ====================================================================
// Main State Machine
// ====================================================================
typedef enum {
    STATE_WAIT_XMB,       // USB stick, waiting for the PS3 to read external.xml
    STATE_RELEASE_STICK,  // external.xml was read, let the PS3 finish
    STATE_USB_OFF,        // Off USB before connecting as a controller
    STATE_CONNECTING,     // Controller, waiting for the PS3 to be ready
    STATE_PRESSING,
    STATE_DONE,           // Off USB, green LED
    STATE_IDLE,           // Off USB, LED off
    STATE_FAILED,         // Off USB, the PS3 did not accept the controller
} state_t;

static state_t state = STATE_WAIT_XMB;
static uint32_t state_since = 0;
static uint32_t xml_read_at = 0;
static uint32_t mounted_at = 0;

static const step_t* steps = HEN_STEPS;
static unsigned step_count = 0;
static unsigned step_index = 0;
static uint32_t step_since = 0;

static void set_state(state_t next) {
    state = next;
    state_since = board_millis();
}

static void start_step(unsigned index) {
    step_index = index;
    step_since = board_millis();
    if (index < step_count) boot_log_add(LOG_PRESS, (uint8_t)index, steps[index].buttons, steps[index].hat);
}

static void start_refresh(void) {
    steps = REFRESH_STEPS;
    step_count = TU_ARRAY_SIZE(REFRESH_STEPS);
    if (usb_attached) usb_detach();
    set_state(STATE_USB_OFF);
}

static void state_task(void) {
    uint32_t now = board_millis();
    uint32_t elapsed = now - state_since;

    switch (state) {
        case STATE_WAIT_XMB:
            // No timeout: a disk check can take as long as it needs
            if (stick_xml_was_read) {
                xml_read_at = now;
                steps = HEN_STEPS;
                step_count = TU_ARRAY_SIZE(HEN_STEPS);
                set_state(STATE_RELEASE_STICK);
            }
            break;

        case STATE_RELEASE_STICK:
            if (elapsed >= STICK_RELEASE_MS) {
                usb_detach();
                set_state(STATE_USB_OFF);
            }
            break;

        case STATE_USB_OFF:
            if (elapsed >= USB_OFF_MS) {
                mounted_at = 0;
                usb_attach(USB_AS_CONTROLLER);
                set_state(STATE_CONNECTING);
            }
            break;

        case STATE_CONNECTING: {
            if (!usb_mounted) {
                mounted_at = 0;
                if (elapsed >= CONNECT_TIMEOUT_MS) {
                    boot_log_add(LOG_TIMEOUT, 0, 0, 0);
                    usb_detach();
                    set_state(STATE_FAILED);
                }
                break;
            }
            if (!mounted_at) mounted_at = now;
            bool menu_ready = steps != HEN_STEPS || now - xml_read_at >= MENU_SETTLE_MS;
            if (menu_ready && now - mounted_at >= PAD_READY_MS) {
                set_state(STATE_PRESSING);
                start_step(0);
            }
            break;
        }

        case STATE_PRESSING:
            if (now - step_since >= steps[step_index].duration) start_step(step_index + 1);
            if (step_index >= step_count) {
                usb_detach();
                boot_log_add(LOG_DONE, 0, 0, 0);
                set_state(STATE_DONE);
            }
            break;

        case STATE_DONE:
            if (elapsed >= DONE_LED_MS) set_state(STATE_IDLE);
            break;

        case STATE_IDLE:
        case STATE_FAILED:
            break;
    }
}

// ====================================================================
// BOOT Button
// ====================================================================
static void button_task(void) {
    static uint32_t last_poll = 0;
    static uint8_t history = 0;     // One bit per reading, 1 = pressed
    static bool pressed = false;

    if (board_millis() - last_poll < BUTTON_POLL_MS) return;
    last_poll = board_millis();

    history = (uint8_t)((history << 1) | (board_button_read() ? 1 : 0));
    if ((history & 0x03) == 0x00) pressed = false;
    if ((history & 0x03) != 0x03 || pressed) return;
    pressed = true;

    // Ignored while the controller is already in use. If HEN was not started
    // automatically, the board is still waiting and the button works right away.
    if (state == STATE_WAIT_XMB || state == STATE_DONE || state == STATE_IDLE || state == STATE_FAILED) {
        boot_log_add(LOG_BUTTON, 0, 0, 0);
        start_refresh();
    }
}

// ====================================================================
// Controller Report
// ====================================================================
// A plain wired pad. Unlike a DualShock 3 it has no wireless side, so the PS3
// has no reason to keep it as a connected controller after it leaves USB.
typedef struct TU_ATTR_PACKED {
    uint16_t buttons;
    uint8_t  hat;
    uint8_t  sticks[4];
    uint8_t  pressure[12];  // Right, Left, Up, Down, Triangle, Circle, Cross, Square, shoulders
    uint16_t motion[4];
} pad_report_t;
_Static_assert(sizeof(pad_report_t) == 27, "pad report must be 27 bytes");

static void make_report(pad_report_t* r) {
    static bool nudge = false;

    memset(r, 0, sizeof(*r));
    r->hat = HAT_NONE;
    memset(r->sticks, 0x80, sizeof(r->sticks));
    for (int i = 0; i < 4; i++) r->motion[i] = 0x0200;

    // One step of stick movement, far inside the dead zone, makes every report count
    // as new. Without it, webMAN may not look at this controller.
    nudge = !nudge;
    if (nudge) r->sticks[0] = 0x7F;

    if (state == STATE_PRESSING && step_index < step_count) {
        r->buttons = steps[step_index].buttons;
        r->hat = steps[step_index].hat;
        if (r->hat == HAT_LEFT)      r->pressure[1] = 0xFF;
        if (r->buttons & BTN_CROSS)  r->pressure[6] = 0xFF;
    }
}

static void report_task(void) {
    if (usb_role != USB_AS_CONTROLLER || !usb_mounted || !tud_hid_n_ready(0)) return;
    pad_report_t report;
    make_report(&report);
    tud_hid_n_report(0, 0, &report, sizeof(report));
}

// ====================================================================
// LED
// ====================================================================
static void led_task(void) {
    switch (state) {
        case STATE_WAIT_XMB:      ws2812_set_color(LED_INTENSITY, LED_INTENSITY - 2, 0); break; // Yellow
        case STATE_RELEASE_STICK:
        case STATE_USB_OFF:
        case STATE_CONNECTING:
        case STATE_PRESSING:      ws2812_set_color(0, 0, LED_INTENSITY); break;                 // Blue
        case STATE_DONE:          ws2812_set_color(0, LED_INTENSITY - 2, 0); break;             // Green
        case STATE_FAILED:        ws2812_set_color(LED_INTENSITY, 0, 0); break;                 // Red
        case STATE_IDLE:          ws2812_set_color(0, 0, 0); break;
    }
}

int main(void) {
    board_init();
    ws2812_init();
    boot_log_init();

    usb_attached = true;
    boot_log_add(LOG_USB_CONNECT, USB_AS_STICK, 0, 0);
    tusb_init();                // Connects as the USB stick

    while (1) {
        tud_task();
        button_task();
        state_task();
        report_task();
        led_task();
        boot_log_task();
    }
    return 0;
}

// ====================================================================
// TinyUSB Callbacks
// ====================================================================
static void log_request(bool set, uint8_t report_id, hid_report_type_t type, uint16_t len) {
    static uint8_t count = 0;
    if (count < 20) { count++; boot_log_add(LOG_PAD_REQUEST, report_id, len, (set ? 0x100u : 0u) | type); }
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type, uint8_t* buffer, uint16_t reqlen) {
    (void) instance;
    log_request(false, report_id, report_type, reqlen);
    if (report_type == HID_REPORT_TYPE_INPUT) {
        pad_report_t report;
        make_report(&report);
        uint16_t len = TU_MIN(reqlen, sizeof(report));
        memcpy(buffer, &report, len);
        return len;
    }
    if (report_type == HID_REPORT_TYPE_FEATURE) {
        // Tells the PS3 that the pad has a full set of PS3 buttons
        static const uint8_t reply[8] = { 0x21, 0x26, 0x01, 0x07, 0x00, 0x00, 0x00, 0x00 };
        uint16_t len = TU_MIN(reqlen, sizeof(reply));
        memcpy(buffer, reply, len);
        return len;
    }
    return 0;
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type, uint8_t const* buffer, uint16_t bufsize) {
    (void) instance; (void) buffer;
    log_request(true, report_id, report_type, bufsize);
}

void tud_mount_cb(void) {
    usb_mounted = true;
    boot_log_add(LOG_USB_MOUNTED, usb_role, 0, 0);
}
void tud_umount_cb(void) {
    usb_mounted = false;
    if (usb_attached) boot_log_add(LOG_USB_UNMOUNTED, usb_role, 0, 0);
}
void tud_suspend_cb(bool remote_wakeup_en) {
    (void) remote_wakeup_en;
    if (usb_attached) boot_log_add(LOG_USB_SUSPEND, usb_role, 0, 0);
}
void tud_resume_cb(void) {
    if (usb_attached) boot_log_add(LOG_USB_RESUME, usb_role, 0, 0);
}
