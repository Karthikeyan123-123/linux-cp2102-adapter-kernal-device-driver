
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>
#include <errno.h>

int main(void)
{
    int fd;
    struct termios tty;

    const char tx[] = "HELLO CP2102";
    char rx[sizeof(tx)] = {0};

    size_t sent = 0;
    size_t received = 0;
    ssize_t n;

    /* 1. Open serial device */

    fd = open("/dev/ttyUSB0", O_RDWR | O_NOCTTY);

    if (fd < 0) {
        perror("open");
        return 1;
    }

    /* 2. Get current configuration */

    if (tcgetattr(fd, &tty) < 0) {
        perror("tcgetattr");
        goto fail;
    }

    /* 3. Configure raw serial mode */

    cfmakeraw(&tty);

    cfsetispeed(&tty, B115200);
    cfsetospeed(&tty, B115200);

    tty.c_cflag &= ~CSIZE;
    tty.c_cflag |= CS8;

    tty.c_cflag &= ~PARENB;
    tty.c_cflag &= ~CSTOPB;
    tty.c_cflag &= ~CRTSCTS;

    tty.c_cflag |= CLOCAL | CREAD;

    tty.c_iflag &= ~(IXON | IXOFF | IXANY);

    tty.c_cc[VMIN] = 0;
    tty.c_cc[VTIME] = 10;

    /* 4. Apply configuration */

    if (tcsetattr(fd, TCSANOW, &tty) < 0) {
        perror("tcsetattr");
        goto fail;
    }

    tcflush(fd, TCIOFLUSH);

    /* 5. Transmit all bytes */

    while (sent < strlen(tx)) {

        n = write(fd, tx + sent,
                  strlen(tx) - sent);

        if (n < 0 && errno == EINTR)
            continue;

        if (n <= 0) {
            perror("write");
            goto fail;
        }

        sent += n;
    }

    printf("TX: %s\n", tx);
    printf("Bytes sent: %zu\n", sent);

    /* 6. Receive loopback data */

    while (received < strlen(tx)) {

        n = read(fd, rx + received,
                 strlen(tx) - received);

        if (n < 0 && errno == EINTR)
            continue;

        if (n < 0) {
            perror("read");
            goto fail;
        }

        if (n == 0)
            break;

        received += n;
    }

    rx[received] = '\0';

    printf("RX: %s\n", rx);
    printf("Bytes received: %zu\n", received);

    /* 7. Compare TX and RX */

    if (received == strlen(tx) &&
        memcmp(tx, rx, received) == 0) {

        printf("LOOPBACK TEST PASSED\n");

        close(fd);
        return 0;
    }

    printf("LOOPBACK TEST FAILED\n");

fail:
    close(fd);
    return 1;
}
