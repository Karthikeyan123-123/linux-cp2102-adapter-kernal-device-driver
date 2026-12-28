
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/usb.h>
#include <linux/tty.h>
#include <linux/usb/serial.h>
#include <linux/tty_flip.h>
#define CP210X_SET_FLOW 0x13
#define CP210X_SET_LINE_CTL 0x03
#define CP210X_SET_BAUDRATE 0x1E
/* Temporary IDs for safe registration testing */
#define TEST_VENDOR_ID  0x10C4
#define TEST_PRODUCT_ID 0xEA60
/* CP2102 commands */
#define CP210X_IFC_ENABLE  0x00

#define UART_ENABLE        0x0001
#define UART_DISABLE       0x0000


struct custom_flow_ctl {
    __le32 control_handshake;
    __le32 flow_replace;
    __le32 xon_limit;
    __le32 xoff_limit;
};

static int custom_disable_flow_control(
    struct usb_serial_port *port)
{
    struct usb_device *udev;
    struct custom_flow_ctl flow;
    u16 interface_number;

    udev = port->serial->dev;

    interface_number =
        port->serial->interface
        ->cur_altsetting->desc.bInterfaceNumber;

    flow.control_handshake = cpu_to_le32(0x01);
    flow.flow_replace = cpu_to_le32(0x40);
    flow.xon_limit = cpu_to_le32(0);
    flow.xoff_limit = cpu_to_le32(0);

    return usb_control_msg_send(
        udev,
        0,
        CP210X_SET_FLOW,
        USB_DIR_OUT |
        USB_TYPE_VENDOR |
        USB_RECIP_INTERFACE,
        0,
        interface_number,
        &flow,
        sizeof(flow),
        1000,
        GFP_KERNEL
    );
}

static void custom_process_read_urb(struct urb *urb)
{
    struct usb_serial_port *port;
    int copied;

    port = urb->context;

    if (!urb->actual_length)
        return;

    dev_info_ratelimited(
        &port->dev,
        "USB RX: %u bytes\n",
        urb->actual_length
    );

    copied = tty_insert_flip_string(
        &port->port,
        urb->transfer_buffer,
        urb->actual_length
    );

    if (copied < urb->actual_length) {
        dev_warn_ratelimited(
            &port->dev,
            "TTY buffer dropped %u bytes\n",
            urb->actual_length - copied
        );
    }

    tty_flip_buffer_push(&port->port);
}


/* USB ID table */
static const struct usb_device_id custom_id_table[] = {

    { USB_DEVICE(0x10C4, 0xEA60) },

    { }
};

MODULE_DEVICE_TABLE(usb, custom_id_table);


/* Enable or disable CP2102 UART */
static int custom_uart_enable(
    struct usb_serial_port *port,
    u16 value)
{
    struct usb_device *udev;
    struct usb_interface *interface;
    u16 interface_number;
    int ret;

    udev = port->serial->dev;

    interface = port->serial->interface;

    interface_number =
        interface->cur_altsetting->desc.bInterfaceNumber;

    ret = usb_control_msg(
        udev,
        usb_sndctrlpipe(udev, 0),
        CP210X_IFC_ENABLE,
        USB_DIR_OUT |
        USB_TYPE_VENDOR |
        USB_RECIP_INTERFACE,
        value,
        interface_number,
        NULL,
        0,
        1000
    );

    if (ret < 0) {
        dev_err(&port->dev,
                "UART control request failed: %d\n",
                ret);
        return ret;
    }

    return 0;
}


static int custom_set_baudrate(
    struct usb_serial_port *port,
    unsigned int baud)
{
    struct usb_device *udev;
    u16 interface_number;
    __le32 baud_le;

    udev = port->serial->dev;

    interface_number =
        port->serial->interface->
        cur_altsetting->desc.bInterfaceNumber;

    baud_le = cpu_to_le32(baud);

    return usb_control_msg_send(
        udev,
        0,
        CP210X_SET_BAUDRATE,
        USB_DIR_OUT |
        USB_TYPE_VENDOR |
        USB_RECIP_INTERFACE,
        0,
        interface_number,
        &baud_le,
        sizeof(baud_le),
        1000,
        GFP_KERNEL
    );
}
/* new set ctl func */

static int custom_set_line_ctl(
    struct usb_serial_port *port,
    u16 line_ctl)
{
    struct usb_device *udev;
    u16 interface_number;

    udev = port->serial->dev;

    interface_number =
        port->serial->interface->
        cur_altsetting->desc.bInterfaceNumber;

    return usb_control_msg(
        udev,
        usb_sndctrlpipe(udev, 0),
        CP210X_SET_LINE_CTL,
        USB_DIR_OUT |
        USB_TYPE_VENDOR |
        USB_RECIP_INTERFACE,
        line_ctl,
        interface_number,
        NULL,
        0,
        1000
    );
}

/* call from termios callback function */


static int custom_apply_termios(
    struct tty_struct *tty,
    struct usb_serial_port *port)
{
    unsigned int baud;
    tcflag_t cflag;
    u16 line_ctl;
    int ret;

    baud = tty_get_baud_rate(tty);
    cflag = tty->termios.c_cflag;

    /* Educational driver: common baud rates only */
    switch (baud) {
    case 9600:
    case 19200:
    case 38400:
    case 57600:
    case 115200:
        break;
    default:
        return -EINVAL;
    }

    /* Unsupported flow control and special parity */
if(cflag & (CRTSCTS | CMSPAR)){

    return -EINVAL;}

    /* Configure data bits */
    switch(cflag & CSIZE) {

    case CS7:
        line_ctl = 0x0700;
        break;

    case CS8:
        line_ctl = 0x0800;
        break;

    default:
        return -EINVAL;
    }

    /* Configure parity */
    if (cflag & PARENB) {

        if (cflag & PARODD)
            line_ctl |= 0x0010;
        else
            line_ctl |= 0x0020;
    }

    /* Configure stop bits */
    if (cflag & CSTOPB)
        line_ctl |= 0x0002;

    /* Send baud rate to CP2102 */
    ret = custom_set_baudrate(port, baud);

    if (ret < 0)
        return ret;

    /* Send line configuration */
    ret = custom_set_line_ctl(port, line_ctl);

    if (ret < 0)
        return ret;

    dev_info(&port->dev,
             "Baud=%u, Line control=0x%04x\n",
             baud, line_ctl);

    return 0;
}


/* termios callback */

static void custom_set_termios(
    struct tty_struct *tty,
    struct usb_serial_port *port,
    const struct ktermios *old_termios)
{
    int ret;

    ret = custom_apply_termios(tty, port);

    if (ret < 0)
        dev_err(&port->dev,
                "UART configuration failed: %d\n",
                ret);
}


/* Open callback */

static int custom_open(
    struct tty_struct *tty,
    struct usb_serial_port *port)
{
    int ret;

    dev_info(&port->dev, "Custom UART opening\n");

    /* Step 1: Enable CP2102 UART */

    ret = custom_uart_enable(port, UART_ENABLE);

    if (ret < 0)
        return ret;

    /* Step 2: Disable hardware flow control */

    ret = custom_disable_flow_control(port);

    if (ret < 0)
        goto err_disable;

    /* Step 3: Apply UART configuration */

    if (tty) {

        ret = custom_apply_termios(tty, port);

        if (ret < 0)
            goto err_disable;
    }

    /* Step 4: Submit receive URBs */

    ret = usb_serial_generic_open(tty, port);

    if (ret < 0)
        goto err_disable;

    dev_info(&port->dev,
             "Custom UART opened successfully\n");

    return 0;

err_disable:

    custom_uart_enable(port, UART_DISABLE);

    return ret;
}



/* Close callback */
static void custom_close(
    struct usb_serial_port *port)
{
    usb_serial_generic_close(port);

    custom_uart_enable(port, UART_DISABLE);

    dev_info(&port->dev, "UART closed\n");
}


/* USB Serial driver */
static struct usb_serial_driver custom_device = {

    .driver = {
        .name = "cp2102_custom",
    },

    .description = "Custom CP2102 USB Serial Driver",

    .id_table = custom_id_table,

    .num_ports = 1,

    .num_bulk_in = 1,
    .num_bulk_out = 1,

    .bulk_in_size = 256,
    .bulk_out_size = 256,

    .open = custom_open,
    .close = custom_close,
    .set_termios = custom_set_termios,
    .process_read_urb = custom_process_read_urb,
};


/* Driver list */
static struct usb_serial_driver * const serial_drivers[] = {
    &custom_device,
    NULL
};


/* Module registration */
module_usb_serial_driver(
    serial_drivers,
    custom_id_table
);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Karthikeyan");
MODULE_DESCRIPTION("Experimental CP2102 USB Serial Driver");
