/* Listen on candidate ROCK 4D UART ttys for ESP32 AA 55 frames (115200 8N1 raw). */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define MAX_PORTS 8
static const char *ports[] = {
    "/dev/ttyS2", "/dev/ttyS3", "/dev/ttyS4", "/dev/ttyS7", "/dev/ttyS10",
};

static long long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}

int main(int argc, char **argv) {
    int seconds = 10;
    if (argc >= 2) seconds = atoi(argv[1]);
    if (seconds <= 0) seconds = 10;
    int fds[MAX_PORTS];
    int total[MAX_PORTS];
    int frames[MAX_PORTS];
    unsigned char acc[MAX_PORTS][32];
    int acclen[MAX_PORTS];
    struct pollfd pfds[MAX_PORTS];
    int nports = (int)(sizeof(ports) / sizeof(ports[0]));
    memset(fds, -1, sizeof(fds));
    memset(total, 0, sizeof(total));
    memset(frames, 0, sizeof(frames));
    memset(acclen, 0, sizeof(acclen));
    for (int i = 0; i < nports; ++i) {
        int fd = open(ports[i], O_RDWR | O_NONBLOCK | O_NOCTTY);
        if (fd < 0) {
            printf("OPEN %s FAIL errno=%d (%s)\n", ports[i], errno, strerror(errno));
            continue;
        }
        struct termios tio;
        memset(&tio, 0, sizeof(tio));
        if (tcgetattr(fd, &tio) == 0) {
            cfmakeraw(&tio);
            tio.c_cflag |= CLOCAL | CREAD;
            tio.c_cflag &= ~(CSTOPB | PARENB | CRTSCTS);
            tio.c_cc[VMIN] = 0;
            tio.c_cc[VTIME] = 0;
            cfsetispeed(&tio, B115200);
            cfsetospeed(&tio, B115200);
            if (tcsetattr(fd, TCSANOW, &tio) != 0)
                printf("TERMIOS %s FAIL errno=%d\n", ports[i], errno);
        } else {
            printf("TCGETATTR %s FAIL errno=%d\n", ports[i], errno);
        }
        tcflush(fd, TCIFLUSH);
        fds[i] = fd;
        printf("OPEN %s OK\n", ports[i]);
    }

    long long end = now_ms() + seconds * 1000LL;
    while (now_ms() < end) {
        int nf = 0;
        for (int i = 0; i < nports; ++i) {
            if (fds[i] < 0) continue;
            pfds[nf].fd = fds[i];
            pfds[nf].events = POLLIN;
            pfds[nf].revents = 0;
            ++nf;
        }
        if (!nf) break;
        int pr = poll(pfds, (nfds_t)nf, 200);
        if (pr <= 0) continue;
        int k = 0;
        for (int i = 0; i < nports; ++i) {
            if (fds[i] < 0) continue;
            short re = pfds[k++].revents;
            if (!(re & (POLLIN | POLLHUP | POLLERR))) continue;
            unsigned char buf[128];
            ssize_t n = read(fds[i], buf, sizeof(buf));
            if (n <= 0) continue;
            total[i] += (int)n;
            printf("RX %s %zd bytes:", ports[i], n);
            for (ssize_t j = 0; j < n; ++j) printf(" %02x", buf[j]);
            printf("\n");
            for (ssize_t j = 0; j < n; ++j) {
                if (acclen[i] < 32) acc[i][acclen[i]++] = buf[j];
                if (acclen[i] >= 5 && acc[i][0] == 0xAA && acc[i][1] == 0x55) {
                    int len = acc[i][3];
                    int total_len = 5 + len;
                    if (acclen[i] >= total_len) {
                        unsigned char chk = 0;
                        for (int q = 2; q < total_len - 1; ++q) chk ^= acc[i][q];
                        printf("FRAME %s cmd=0x%02x len=%d xor=%s\n",
                               ports[i], acc[i][2], len,
                               chk == acc[i][total_len - 1] ? "OK" : "BAD");
                        if (chk == acc[i][total_len - 1]) frames[i]++;
                        int rem = acclen[i] - total_len;
                        memmove(acc[i], acc[i] + total_len, (size_t)rem);
                        acclen[i] = rem;
                    }
                } else if (acclen[i] >= 2 &&
                           !(acc[i][0] == 0xAA && acc[i][1] == 0x55)) {
                    memmove(acc[i], acc[i] + 1, (size_t)(acclen[i] - 1));
                    acclen[i]--;
                }
            }
        }
    }
    printf("SUMMARY seconds=%d\n", seconds);
    for (int i = 0; i < nports; ++i) {
        printf("PORT %s bytes=%d frames=%d\n", ports[i], total[i], frames[i]);
        if (fds[i] >= 0) close(fds[i]);
    }
    return 0;
}
