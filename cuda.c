#include <linux/module.h>
#include <linux/kernel.h>

/* TTY headers must come before USB Serial */
#include <linux/tty.h>
#include <linux/tty_port.h>

/* USB headers */
#include <linux/usb.h>
#include <linux/usb/serial.h>
/*
 * Temporary test USB ID.
 *
 * IMPORTANT:
 * This is NOT your real CP2102 ID.
 * It prevents our experimental driver from
 * binding to your existing CP2102 adapter.
 */
#define TEST_VENDOR_ID  0x1234
#define TEST_PRODUCT_ID 0x5678

/* USB device ID table */
static const struct usb_device_id custom_id_table[] = {
    { USB_DEVICE(TEST_VENDOR_ID, TEST_PRODUCT_ID) },
    { }
};

MODULE_DEVICE_TABLE(usb, custom_id_table);

/* Our USB Serial driver description */
static struct usb_serial_driver custom_device = {
    .description = "Custom USB Serial Driver",

    .id_table = custom_id_table,

    .num_ports = 1,

    .driver = {
        .name = "cp2102_custom",
    },
};

/* List of USB Serial drivers */
static struct usb_serial_driver * const serial_drivers[] = {
    &custom_device,
    NULL
};

/* Register with USB Serial core */
module_usb_serial_driver(serial_drivers, custom_id_table);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Custom USB Serial Driver");
MODULE_DESCRIPTION("Experimental USB Serial driver skeleton");
