#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define TOPIC_PORT 7400
#define TOPIC_NAME "/demo/chatter"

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

    struct sockaddr_in dest;
    memset(&dest, 0, sizeof(dest));
    dest.sin_family = AF_INET;
    dest.sin_port = htons(TOPIC_PORT);
    dest.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    for (unsigned int i = 1; i <= 5; i++) {
        struct msg_header hdr;
        memset(&hdr, 0, sizeof(hdr));
        strncpy(hdr.topic, TOPIC_NAME, sizeof(hdr.topic) - 1);
        hdr.seq = i;

        char payload[64];
        int len = snprintf(payload, sizeof(payload), "hello ros2 %u", i);

        char packet[96];
        memcpy(packet, &hdr, sizeof(hdr));
        memcpy(packet + sizeof(hdr), payload, (size_t)len);

        ssize_t sent = sendto(fd, packet, sizeof(hdr) + (size_t)len, 0,
                              (struct sockaddr *)&dest, sizeof(dest));
        if (sent < 0) {
            perror("sendto");
            return 1;
        }
        printf("starry-talker: publish topic=%s seq=%u\n", TOPIC_NAME, i);
        sleep(1);
    }

    close(fd);
    puts("starry-talker: done");
    return 0;
}
