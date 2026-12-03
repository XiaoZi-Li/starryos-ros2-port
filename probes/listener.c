#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define TOPIC_PORT 7400

struct msg_header {
    char topic[32];
    unsigned int seq;
};

int main(void) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        perror("socket");
        return 1;
    }

    struct sockaddr_in local;
    memset(&local, 0, sizeof(local));
    local.sin_family = AF_INET;
    local.sin_port = htons(TOPIC_PORT);
    local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(fd, (struct sockaddr *)&local, sizeof(local)) < 0) {
        perror("bind");
        return 1;
    }

    printf("starry-listener: subscribing topic=%d\n", TOPIC_PORT);
    fflush(stdout);

    int received = 0;
    for (int i = 0; i < 5; i++) {
        char packet[128];
        struct sockaddr_in peer;
        socklen_t peer_len = sizeof(peer);
        ssize_t n = recvfrom(fd, packet, sizeof(packet), 0,
                             (struct sockaddr *)&peer, &peer_len);
        if (n < 0) {
            printf("starry-listener: recv-error after %d\n", received);
            break;
        }
        if ((size_t)n < sizeof(struct msg_header)) {
            continue;
        }
        struct msg_header hdr;
        memcpy(&hdr, packet, sizeof(hdr));
        size_t payload_len = (size_t)n - sizeof(hdr);
        printf("starry-listener: recv topic=%.*s seq=%u payload=%.*s\n",
               (int)sizeof(hdr.topic), hdr.topic, hdr.seq,
               (int)payload_len, packet + sizeof(hdr));
        received++;
    }

    printf("starry-listener: total=%d\n", received);
    close(fd);
    return 0;
}
