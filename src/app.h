#ifndef APP_H_
#define APP_H_

#include <stdbool.h>
#include <stdint.h>

// What the board currently looks like to the PS3
typedef enum { USB_AS_STICK, USB_AS_CONTROLLER } usb_role_t;
extern volatile usb_role_t usb_role;

// ---- usb_stick.c: tiny read-only USB stick holding external.xml ----
// Set once the PS3 has read the contents of external.xml
extern volatile bool stick_xml_was_read;

// ---- boot_log.c: USB events of the last boots, kept in flash ----
typedef enum {
    LOG_BOOT = 1,       // a = reset reason (1 = power-on), c = boot number
    LOG_USB_CONNECT,    // a = role
    LOG_USB_MOUNTED,    // a = role
    LOG_USB_UNMOUNTED,  // a = role
    LOG_USB_SUSPEND,    // a = role
    LOG_USB_RESUME,     // a = role
    LOG_STICK_READ,     // a = area (stick_area_t), c = sector. First read of each area
    LOG_STICK_XML,      // external.xml was read: the Game menu is loading
    LOG_STICK_WRITE,    // the PS3 tried to write, c = sector
    LOG_PAD_REQUEST,    // a = report ID, b = length, c = report type, plus 0x100 if the PS3 sent it
    LOG_PRESS = 12,     // a = step, b = buttons, c = D-pad
    LOG_USB_DISCONNECT, // a = role
    LOG_DONE,
    LOG_BUTTON,         // BOOT was pressed
    LOG_TIMEOUT,        // the PS3 did not accept the controller
} log_type_t;

void boot_log_init(void);   // Call before USB starts
void boot_log_add(log_type_t type, uint8_t a, uint16_t b, uint32_t c);
void boot_log_task(void);   // Writes new events to flash
#define BOOT_LOG_SIZE (64u * 1024u)
const uint8_t* boot_log_data(void);

#endif
