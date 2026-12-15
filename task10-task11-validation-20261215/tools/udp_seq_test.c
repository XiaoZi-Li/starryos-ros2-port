#include <arpa/inet.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define PKT_SIZE 512
#define NUM_PKTS 100

static void make_payload(uint8_t *buf, uint32_t seq) {
    buf[0] = (uint8_t)(seq >> 24);
    buf[1] = (uint8_t)(seq >> 16);
    buf[2] = (uint8_t)(seq >> 8);
    buf[3] = (uint8_t)(seq);
    for (int i = 4; i < PKT_SIZE; i++) {
        buf[i] = (uint8_t)((seq * 31u + (uint32_t)i * 17u) & 0xffu);
    }
}

static int verify_payload(const uint8_t *buf, uint32_t *seq_out) {
    uint32_t seq = ((uint32_t)buf[0] << 24) | ((uint32_t)buf[1] << 16) |
                   ((uint32_t)buf[2] << 8) | (uint32_t)buf[3];
    if (seq >= NUM_PKTS) return -1;
    uint8_t expected[PKT_SIZE];
    make_payload(expected, seq);
    if (memcmp(buf, expected, PKT_SIZE) != 0) return -2;
    *seq_out = seq;
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage:\n  %s recv <port> [timeout_s]\n  %s send <dst_ip> <port> [delay_us]\n", argv[0], argv[0]);
        return 2;
    }
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) { perror("socket"); return 1; }

    if (strcmp(argv[1], "recv") == 0) {
        int port = atoi(argv[2]);
        int timeout_s = argc >= 4 ? atoi(argv[3]) : 10;
        struct timeval tv = { .tv_sec = timeout_s, .tv_usec = 0 };
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        int rcvbuf = 256 * 1024;
        setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));

        struct sockaddr_in addr = {0};
        addr.sin_family = AF_INET;
        addr.sin_port = htons((uint16_t)port);
        addr.sin_addr.s_addr = INADDR_ANY;
        if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
            perror("bind");
            return 1;
        }
        uint8_t seen[NUM_PKTS] = {0};
        int count = 0, dup = 0, bad_len = 0, bad_data = 0;
        uint8_t buf[1024];
        while (count < NUM_PKTS) {
            ssize_t n = recvfrom(fd, buf, sizeof(buf), 0, NULL, NULL);
            if (n < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                perror("recvfrom");
                break;
            }
            if (n != PKT_SIZE) { bad_len++; continue; }
            uint32_t seq = 0;
            if (verify_payload(buf, &seq) != 0) { bad_data++; continue; }
            if (seen[seq]) dup++;
            else { seen[seq] = 1; count++; }
        }
        printf("RECV distinct=%d/%d dup=%d bad_len=%d bad_data=%d\n",
               count, NUM_PKTS, dup, bad_len, bad_data);
        close(fd);
        return (count == NUM_PKTS && bad_len == 0 && bad_data == 0) ? 0 : 1;
    } else if (strcmp(argv[1], "send") == 0 && argc >= 4) {
        const char *dst_ip = argv[2];
        int port = atoi(argv[3]);
        int delay_us = argc >= 5 ? atoi(argv[4]) : 1000;
        struct sockaddr_in dst = {0};
        dst.sin_family = AF_INET;
        dst.sin_port = htons((uint16_t)port);
        if (inet_pton(AF_INET, dst_ip, &dst.sin_addr) != 1) {
            fprintf(stderr, "invalid IP: %s\n", dst_ip);
            return 1;
        }
        uint8_t buf[PKT_SIZE];
        int sent = 0;
        for (uint32_t seq = 0; seq < NUM_PKTS; seq++) {
            make_payload(buf, seq);
            if (sendto(fd, buf, PKT_SIZE, 0, (struct sockaddr *)&dst, sizeof(dst)) != PKT_SIZE) {
                perror("sendto");
                return 1;
            }
            sent++;
            if (delay_us > 0) usleep((useconds_t)delay_us);
        }
        printf("SENT %d packets (%dB each) to %s:%d\n", sent, PKT_SIZE, dst_ip, port);
        close(fd);
        return 0;
    }
    return 2;
}
