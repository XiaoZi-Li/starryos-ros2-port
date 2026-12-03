#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <arpa/inet.h>
#include <netinet/in.h>

int main(void) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        perror("socket");
        return 1;
    }

    struct sockaddr_in local;
    memset(&local, 0, sizeof(local));
    local.sin_family = AF_INET;
    local.sin_port = htons(5599);
    local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(fd, (struct sockaddr *)&local, sizeof(local)) < 0) {
        perror("bind");
        return 1;
    }

    struct timeval tv;
    tv.tv_sec = 2;
    tv.tv_usec = 0;
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) < 0) {
        perror("setsockopt");
        return 1;
    }

    struct timeval start;
    struct timeval now;
    gettimeofday(&start, NULL);

    char buf[16];
    struct sockaddr_in peer;
    socklen_t peer_len = sizeof(peer);
    ssize_t n = recvfrom(fd, buf, sizeof(buf), 0,
                         (struct sockaddr *)&peer, &peer_len);

    gettimeofday(&now, NULL);
    long elapsed_ms = (now.tv_sec - start.tv_sec) * 1000L +
                      (now.tv_usec - start.tv_usec) / 1000L;

    if (n < 0) {
        printf("starry-probe: recvfrom-errno=%d elapsed_ms=%ld\n", errno, elapsed_ms);
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            if (elapsed_ms >= 1800 && elapsed_ms <= 2600) {
                puts("starry-probe: rcvtimeo-ok");
            } else {
                puts("starry-probe: rcvtimeo-wrong-elapsed");
            }
        } else if (errno == ETIMEDOUT) {
            if (elapsed_ms >= 1800 && elapsed_ms <= 2600) {
                puts("starry-probe: rcvtimeo-timeout-etimedout (Linux returns EAGAIN)");
            } else {
                puts("starry-probe: rcvtimeo-timeout-wrong-elapsed");
            }
        } else {
            puts("starry-probe: rcvtimeo-unexpected-errno");
        }
        close(fd);
        return 0;
    }

    printf("starry-probe: rcvtimeo-unexpected-data len=%zd\n", n);
    close(fd);
    return 0;
}
