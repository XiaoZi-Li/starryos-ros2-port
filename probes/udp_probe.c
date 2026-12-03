#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

static void *server_thread(void *arg) {
    int fd = *(int *)arg;
    struct sockaddr_in addr;
    char buf[64];
    socklen_t addrlen = sizeof(addr);

    int n = recvfrom(fd, buf, sizeof(buf) - 1, 0,
                     (struct sockaddr *)&addr, &addrlen);
    if (n < 0) {
        perror("recvfrom");
        return NULL;
    }

    buf[n] = '\0';
    printf("starry-probe: udp-recv=%s from=%s:%u\n", buf,
           inet_ntoa(addr.sin_addr), ntohs(addr.sin_port));
    if (sendto(fd, "pong", 4, 0, (struct sockaddr *)&addr, addrlen) < 0) {
        perror("sendto server");
    } else {
        puts("starry-probe: udp-send=pong");
    }
    return NULL;
}

int main(void) {
    int server_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (server_fd < 0) {
        perror("socket server");
        return 1;
    }

    struct sockaddr_in local_addr;
    memset(&local_addr, 0, sizeof(local_addr));
    local_addr.sin_family = AF_INET;
    local_addr.sin_port = htons(5555);
    local_addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(server_fd, (struct sockaddr *)&local_addr, sizeof(local_addr)) < 0) {
        perror("bind");
        return 1;
    }

    pthread_t server;
    if (pthread_create(&server, NULL, server_thread, &server_fd) != 0) {
        puts("starry-probe: pthread-create-failed");
        return 1;
    }

    int client_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (client_fd < 0) {
        perror("socket client");
        return 1;
    }

    struct sockaddr_in client_addr;
    memset(&client_addr, 0, sizeof(client_addr));
    client_addr.sin_family = AF_INET;
    client_addr.sin_port = htons(5556);
    client_addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(client_fd, (struct sockaddr *)&client_addr, sizeof(client_addr)) < 0) {
        perror("bind client");
        return 1;
    }

    struct timeval timeout;
    timeout.tv_sec = 3;
    timeout.tv_usec = 0;
    setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

    usleep(100000);

    struct sockaddr_in remote_addr;
    memset(&remote_addr, 0, sizeof(remote_addr));
    remote_addr.sin_family = AF_INET;
    remote_addr.sin_port = htons(5555);
    remote_addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (sendto(client_fd, "ping", 4, 0,
               (struct sockaddr *)&remote_addr, sizeof(remote_addr)) < 0) {
        perror("sendto");
        return 1;
    }

    char buf[64];
    struct sockaddr_in reply_addr;
    socklen_t reply_len = sizeof(reply_addr);
    int n = recvfrom(client_fd, buf, sizeof(buf) - 1, 0,
                     (struct sockaddr *)&reply_addr, &reply_len);
    if (n < 0) {
        perror("recvfrom");
        return 1;
    }

    buf[n] = '\0';
    printf("starry-probe: udp-reply=%s\n", buf);
    pthread_join(server, NULL);
    close(client_fd);
    close(server_fd);
    return 0;
}
