# Custom CP2102 USB Serial Linux Kernel Driver

An educational Linux kernel driver for the Silicon Labs CP2102 USB-to-UART bridge, developed on Raspberry Pi 5 using the Linux USB Serial framework and TTY subsystem.

## 1. Project objectives

- Understand USB enumeration, device matching and driver registration.
- Develop a hardware-specific USB Serial kernel module.
- Configure UART using vendor-specific USB control transfers.
- Understand asynchronous USB Request Blocks (URBs), TX/RX buffering and TTY callbacks.
- Temporarily replace the standard CP210x driver and test UART loopback.

## 2. Hardware and software

| Component | Configuration |
|---|---|
| Host | Raspberry Pi 5, Raspberry Pi OS |
| Adapter | Silicon Labs CP2102 USB-to-UART |
| VID / PID | `10c4:ea60` |
| USB speed | Full speed, 12 Mbps |
| Kernel module | `cuda2.ko` |
| USB Serial driver | `cp2102_custom` |
| Device node | `/dev/ttyUSB0` (minor may vary) |
| Language | C (kernel and userspace) |
| Test application | `usbapp` |
| UART test | 115200 baud, 8N1, no flow control |

## 3. System architecture

```text
Userspace application (open, read, write, ioctl, close)
                         |
                         V
                 VFS / TTY subsystem
                         |
                         V
              USB Serial framework (usbserial)
                  |                  |
                  V                  V
         Custom CP2102 driver    Generic TX/RX
                  |                  |
                  +--------+---------+
                           V
                       USB core
                           |
                       xHCI host
                           |
                       USB cable
                           |
                        CP2102
                           |
                       UART TX/RX
```

The custom driver implements chip-specific UART configuration. The USB Serial framework handles common serial-port registration, TX/RX URBs, buffering and TTY integration. The USB host controller handles physical USB transactions.

## 4. USB endpoints

| Endpoint | Transfer type | Purpose |
|---|---|---|
| EP0 | Control | UART enable, baud rate, line and flow configuration |
| `0x01` | Bulk OUT | Host to CP2102 UART transmitter |
| `0x81` | Bulk IN | CP2102 UART receiver to host |

The observed CP2102 bulk endpoints have a maximum packet size of 64 bytes. Our driver requests 256-byte bulk buffers; an URB may therefore contain multiple USB packets.

## 5. Kernel structures and registration

| Structure | Responsibility |
|---|---|
| `usb_device_id` | VID/PID matching table |
| `usb_serial_driver` | Hardware-specific callback table |
| `usb_device` | Enumerated USB device |
| `usb_interface` | USB interface bound to a driver |
| `usb_serial` | Runtime USB Serial adapter object |
| `usb_serial_port` | Individual serial port, buffers and URBs |
| `tty_port` | TTY port lifecycle and receive buffering |
| `tty_struct` | Active TTY instance and termios configuration |
| `urb` | Asynchronous USB transfer request |

```c
static const struct usb_device_id custom_id_table[] = {
    { USB_DEVICE(0x10C4, 0xEA60) },
    { }
};
MODULE_DEVICE_TABLE(usb, custom_id_table);

static struct usb_serial_driver custom_device = {
    .driver = { .name = "cp2102_custom" },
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
static struct usb_serial_driver * const serial_drivers[] = {
    &custom_device, NULL
};
module_usb_serial_driver(serial_drivers, custom_id_table);
```

The registration macro generates module initialization and exit functions. The framework registers a USB interface driver and a USB Serial bus driver. Registration alone does not mean a device is bound.

### Enumeration and binding

```text
USB connection -> enumeration -> VID/PID match
 -> usb_serial_probe() -> select usb_serial_driver
 -> allocate serial object, ports, buffers and URBs
 -> USB Serial port registration -> TTY device registration
 -> /dev/ttyUSB0
```

The optional `.attach` and `.port_probe` callbacks are not implemented in this educational driver. The framework handles the common probe operations.

## 6. UART control transfers

The CP2102 uses vendor-specific control requests on endpoint zero. The request type is `USB_DIR_OUT | USB_TYPE_VENDOR | USB_RECIP_INTERFACE`, or `0x41`.

| Command | Request | Value / payload |
|---|---|---|
| UART enable | `0x00` | wValue = `0x0001` |
| UART disable | `0x00` | wValue = `0x0000` |
| Set baud rate | `0x1E` | 32-bit little-endian baud rate |
| Set line control | `0x03` | wValue = `0x0800` for 8N1 |
| Set flow control | `0x13` | 16-byte flow-control structure |

### UART enable

```c
ret = usb_control_msg(udev, usb_sndctrlpipe(udev, 0),
                      0x00, 0x41, 0x0001,
                      interface_number, NULL, 0, 1000);
```

`udev` identifies the USB device; the pipe identifies endpoint zero and the OUT direction. `interface_number` is obtained from the interface descriptor. The request has no data stage and a timeout of 1000 ms.

For interface zero, the eight-byte setup payload is:

```text
41 00 01 00 00 00 00 00
```

The control transfer consists of a setup stage and an IN status stage. The USB core and host controller handle packet construction and scheduling.

### Baud rate and line control

`custom_set_baudrate()` converts the baud rate with `cpu_to_le32()` and sends it using `usb_control_msg_send()`. For 115200 baud, the data payload is `00 C2 01 00`.

`custom_set_line_ctl()` encodes data bits, parity and stop bits into wValue. For example, `0x0800` means eight data bits, no parity and one stop bit.

### Flow control

`custom_disable_flow_control()` sends four little-endian 32-bit fields: control handshake (`0x01`), flow replace (`0x40`), XON limit (`0`) and XOFF limit (`0`). This selects fixed active DTR/RTS without automatic hardware or software handshaking in the bridge. The userspace application also disables TTY software flow control.

## 7. Driver callbacks

| Function | Purpose |
|---|---|
| `custom_uart_enable()` | Enable or disable UART via EP0 |
| `custom_disable_flow_control()` | Configure fixed flow-control settings |
| `custom_set_baudrate()` | Set UART speed |
| `custom_set_line_ctl()` | Configure frame format |
| `custom_apply_termios()` | Translate TTY settings into CP2102 commands |
| `custom_open()` | Enable UART, configure it, submit RX URBs |
| `custom_set_termios()` | Apply changed userspace serial settings |
| `custom_process_read_urb()` | Deliver received USB data to TTY |
| `custom_close()` | Stop generic transfers and disable UART |

### Open and configuration path

```text
open() -> tty_open() -> serial_open() -> tty_port_open()
 -> serial_port_activate() -> custom_open()
 -> UART enable -> flow configuration -> apply termios
 -> usb_serial_generic_open() -> submit RX URBs
```

`tcsetattr()` updates kernel TTY settings and invokes the USB Serial `set_termios` path, which calls our `custom_set_termios()` callback. The driver currently supports common baud rates (9600, 19200, 38400, 57600, 115200), seven/eight data bits, normal parity and one/two stop bits. Unsupported configurations are rejected or logged; full termios error reporting is not implemented.

## 8. URBs and data transmission

An URB is a kernel software object describing a USB transfer, not a physical USB packet. Important fields include `dev`, `pipe`, `transfer_buffer`, `transfer_buffer_length`, `actual_length`, `status`, `context` and `complete`.

`usb_submit_urb()` submits an asynchronous request. A zero return means submission succeeded, not that the transfer or UART transmission has finished. The completion callback runs later.

```text
write(fd, data, length)
 -> VFS / TTY line discipline -> serial_write()
 -> usb_serial_generic_write() -> TX FIFO
 -> bulk OUT URB -> USB core / xHCI -> EP 0x01
 -> CP2102 UART TX
```

The generic framework manages TX buffer availability and completion callbacks. A successful userspace write means bytes were accepted, not necessarily transmitted on the UART wire yet.

## 9. Receive path and TTY flip buffer

```text
UART RX -> CP2102 -> EP 0x81 -> bulk IN URB
 -> generic read completion callback
 -> custom_process_read_urb()
 -> TTY flip buffer -> line discipline -> read()
```

Required header:

```c
#include <linux/tty_flip.h>
```

```c
static void custom_process_read_urb(struct urb *urb)
{
    struct usb_serial_port *port = urb->context;
    int copied;

    if (!urb->actual_length)
        return;

    dev_info_ratelimited(&port->dev, "USB RX: %u bytes\n",
                         urb->actual_length);
    copied = tty_insert_flip_string(&port->port,
                                    urb->transfer_buffer,
                                    urb->actual_length);
    if (copied < urb->actual_length)
        dev_warn_ratelimited(&port->dev, "TTY buffer dropped %u bytes\n",
                             urb->actual_length - copied);
    tty_flip_buffer_push(&port->port);
}
```

- `urb->context` retrieves the associated USB Serial port.
- `actual_length` is the number of bytes received.
- `tty_insert_flip_string()` copies the data into the TTY flip buffer and returns the number accepted.
- `tty_flip_buffer_push()` schedules delivery to the line discipline.
- The generic completion callback manages URB resubmission; this custom processing callback must not submit the same URB again.

The host initiates USB IN transactions. If no data is available, the device may respond with NAK; this is normal and does not itself indicate a transfer failure.

## 10. Build the kernel module

Required kernel headers must match the running kernel.

Example Makefile (recipe lines must begin with a tab):

```makefile
obj-m += cuda2.o
KDIR := /lib/modules/$(shell uname -r)/build
PWD := $(shell pwd)

all:
	$(MAKE) -C $(KDIR) M=$(PWD) modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
```

```bash
cd ~/usbdir
make clean
make
modinfo cuda2.ko
sudo modprobe usbserial
sudo insmod cuda2.ko
lsmod | grep -E 'cuda2|usbserial|cp210x'
```

`modprobe` searches installed modules and resolves dependencies. `insmod` loads the specified file and does not automatically load dependencies. Missing `usbserial` can cause unresolved symbols such as `usb_serial_generic_open`.

## 11. Controlled driver binding

Close serial applications first. Keep the standard driver available for recovery. Do not permanently blacklist it.

```bash
lsusb -t
ls /sys/bus/usb/drivers/cp210x/
ls /sys/bus/usb/drivers/
ls /sys/bus/usb-serial/drivers/
```

Set the actual interface and USB interface driver names (examples only):

```bash
IFACE=3-1:1.0
CUSTOM_USB_DRIVER=cuda2
readlink -f /sys/bus/usb/drivers/$CUSTOM_USB_DRIVER/module
```

Verify that the custom driver belongs to `/sys/module/cuda2` before continuing. If the adapter is currently bound to `cp210x`, unbind it and bind the custom driver if the interface remains unbound:

```bash
echo "$IFACE" | sudo tee /sys/bus/usb/drivers/cp210x/unbind
echo "$IFACE" | sudo tee /sys/bus/usb/drivers/$CUSTOM_USB_DRIVER/bind
```

```bash
lsusb -t
ls -l /dev/ttyUSB*
readlink -f /sys/class/tty/ttyUSB0/device/driver
sudo dmesg | tail -30
```

Expected custom USB Serial binding: `/sys/bus/usb-serial/drivers/cp2102_custom`. The USB interface driver name and USB Serial driver name may differ. Use the actual TTY minor allocated by Linux.

## 12. UART loopback test

Disconnect external UART hardware. Connect only the adapter's TXD and RXD pins together; do not connect VCC or GND to these pins.

```text
Raspberry Pi -- USB -- CP2102
                       TXD ---+
                              |
                       RXD ---+
```

The userspace application opens the TTY in read/write mode, retrieves termios settings, configures raw mode and 115200 8N1, disables flow control, and applies the settings using `tcsetattr()`. It writes the test string, reads the returned bytes with a timeout and compares the buffers using `memcmp()`.

```bash
# If the application source is named usbapp.c:
gcc -Wall -Wextra usbapp.c -o usbapp
sudo ./usbapp
```

### Observed result

```text
TX: HELLO CP2102
Bytes sent: 12
RX: HELLO CP2102
Bytes received: 12
LOOPBACK TEST PASSED
```

Two successful runs were reported. This verifies the hardware, loopback connection and userspace application during those runs. The active driver was not confirmed in the successful output, so custom-driver loopback success is not yet established.

## 13. Debugging USB protocol error -71

Earlier custom-driver logs:

```text
cp2102_custom ttyUSB0: Custom UART opening
cp2102_custom ttyUSB0: UART control request failed: -71
```

The userspace application reported `open: Input/output error`. The custom driver reached its open callback but failed during the first UART-enable control transfer. Error `-71` is `-EPROTO`, a USB protocol error. Flow configuration, baud configuration and RX URB submission had not executed at that point.

The UART-enable request parameters appear correct on inspection. The root cause remains unconfirmed. Compare the standard driver with the custom driver after fresh USB enumeration, and inspect runtime request parameters and USBMON traces.

```bash
sudo modprobe usbmon
ls /sys/kernel/debug/usb/usbmon/
# Example: bus 3; confirm with lsusb first.
sudo cat /sys/kernel/debug/usb/usbmon/3u
```

Illustrative USBMON trace (not an actual capture):

```text
S Co:3:002:0 s 41 00 0001 0000 0000 0
C Co:3:002:0 -71 0
```

USBMON captures URB submissions and completions, not physical D+/D- waveforms.

## 14. Restore the original driver

Close the test application, unbind the custom driver if bound, unload the module, and restore the standard driver:

```bash
echo "$IFACE" | sudo tee /sys/bus/usb/drivers/$CUSTOM_USB_DRIVER/unbind
sudo rmmod cuda2
sudo modprobe cp210x
```

Unplug and reconnect the adapter, then verify:

```bash
lsusb -t
readlink -f /sys/class/tty/ttyUSB0/device/driver
```

Expected: `/sys/bus/usb-serial/drivers/cp210x` (adjust the minor if necessary).

## 15. Project status and limitations

- Custom driver registration, binding and entry into the open callback: observed.
- Physical UART loopback and exact 12-byte comparison: observed.
- Successful loopback specifically under the custom driver: pending binding confirmation.
- Root cause of earlier `-EPROTO`: unresolved.
- Production features such as complete modem control, device quirks, all baud rates, robust termios handling, power management and comprehensive error recovery are outside the current implementation.

Next milestone: verify custom-driver loopback, then connect a compatible 3.3 V UART STM32 with crossed TX/RX and common ground for bidirectional communication.

## 16. References

- [Linux USB Serial framework](https://github.com/torvalds/linux/blob/master/drivers/usb/serial/usb-serial.c)
- [Generic USB Serial implementation](https://github.com/torvalds/linux/blob/master/drivers/usb/serial/generic.c)
- [Standard CP210x driver](https://github.com/torvalds/linux/blob/master/drivers/usb/serial/cp210x.c)
- [USB Serial kernel structures](https://github.com/torvalds/linux/blob/master/include/linux/usb/serial.h)
- [Linux USB documentation](https://docs.kernel.org/driver-api/usb/usb.html)

These are upstream reference links; implementation details can vary with the running Raspberry Pi kernel version.

## Author

Karthikeyan — Embedded Linux and firmware development learning project.

The experimental kernel module declares `MODULE_LICENSE("GPL")`.
