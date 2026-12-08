/*
 * so_linger_probe.c - SO_LINGER behavior probe for Linux / StarryOS parity.
 *
 * One CASE line per check so the Linux baseline and the board log can be
 * diffed directly. Only POSIX sockets are used; no glibc extensions.
 *
 * Build (host):  gcc -O2 -Wall -Wextra -o so_linger_probe so_linger_probe.c
 * Build (board): aarch64-linux-musl-gcc -static -O2 -o so_linger_probe_aarch64 so_linger_probe.c
 */
#define _GNU_SOURCE

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/* Creates one connected TCP pair over loopback. Returns 0 on success. */
static int tcp_pair(int *cli, int *srv)
{
    int lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0)
        return -1;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (bind(lfd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(lfd);
        return -1;
    }
    if (listen(lfd, 1) < 0) {
        close(lfd);
        return -1;
    }

    socklen_t alen = sizeof(addr);
    if (getsockname(lfd, (struct sockaddr *)&addr, &alen) < 0) {
        close(lfd);
        return -1;
    }

    int c = socket(AF_INET, SOCK_STREAM, 0);
    if (c < 0) {
        close(lfd);
        return -1;
    }
    if (connect(c, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(c);
        close(lfd);
        return -1;
    }

    int s = accept(lfd, NULL, NULL);
    close(lfd);
    if (s < 0) {
        close(c);
        return -1;
    }

    int one = 1;
    setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));

    *cli = c;
    *srv = s;
    return 0;
}

/* Reads back SO_LINGER and prints it. 0 on success, -1 on error, -2 on bad len. */
static int get_linger(int fd, struct linger *out)
{
    socklen_t len = sizeof(*out);
    memset(out, 0, sizeof(*out));
    if (getsockopt(fd, SOL_SOCKET, SO_LINGER, out, &len) < 0)
        return -1;
    if (len != sizeof(*out))
        return -2;
    return 0;
}

static void report_linger(const char *name, int fd)
{
    struct linger lg;
    int rc = get_linger(fd, &lg);
    if (rc == -1)
        printf("CASE %s get=fail errno=%d (%s)\n", name, errno, strerror(errno));
    else if (rc == -2)
        printf("CASE %s get=ok len_mismatch\n", name);
    else
        printf("CASE %s get=ok onoff=%d linger=%d\n", name, lg.l_onoff, lg.l_linger);
}

static void set_linger(const char *name, int fd, int onoff, int linger)
{
    struct linger lg;
    lg.l_onoff = onoff;
    lg.l_linger = linger;
    if (setsockopt(fd, SOL_SOCKET, SO_LINGER, &lg, sizeof(lg)) < 0)
        printf("CASE %s set=fail errno=%d (%s)\n", name, errno, strerror(errno));
    else
        printf("CASE %s set=ok\n", name);
    report_linger(name, fd);
}

/* Nonblocking send until the socket refuses more. Returns bytes accepted. */
static long fill_pending(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0)
        return -1;
    if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0)
        return -1;

    static char buf[4096];
    memset(buf, 0x5a, sizeof(buf));

    long total = 0;
    for (;;) {
        ssize_t n = send(fd, buf, sizeof(buf), MSG_NOSIGNAL);
        if (n > 0) {
            total += n;
            continue;
        }
        break;
    }

    fcntl(fd, F_SETFL, flags);
    return total;
}

/* Reads the peer side until EOF or error, then prints bytes and last errno. */
static void drain_peer(const char *name, int fd)
{
    static char buf[65536];
    long total = 0;
    int last = 0;

    for (;;) {
        ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n > 0) {
            total += n;
            continue;
        }
        if (n < 0)
            last = errno; /* 0 means clean EOF */
        break;
    }

    if (last == 0)
        printf("CASE %s peer_bytes=%ld peer_eof=1\n", name, total);
    else
        printf("CASE %s peer_bytes=%ld peer_errno=%d (%s)\n", name, total, last,
               strerror(last));
}

/* Small buffers make "pending data" easy to construct deterministically. */
static void shrink_buffers(int cli, int srv)
{
    int sbuf = 4096;
    int rbuf = 2304;
    setsockopt(cli, SOL_SOCKET, SO_SNDBUF, &sbuf, sizeof(sbuf));
    setsockopt(srv, SOL_SOCKET, SO_RCVBUF, &rbuf, sizeof(rbuf));
}

int main(void)
{
    int c;
    int s;

    /* 1. Default value on a freshly connected socket. */
    if (tcp_pair(&c, &s) < 0) {
        perror("tcp_pair(default)");
        return 1;
    }
    report_linger("default", c);
    close(c);
    close(s);

    /* 2. Enable with a 5 s wait, read back. */
    if (tcp_pair(&c, &s) < 0) {
        perror("tcp_pair(set_1_5)");
        return 1;
    }
    set_linger("set_1_5", c, 1, 5);
    close(c);
    close(s);

    /* 3. Enable with zero wait, read back. */
    if (tcp_pair(&c, &s) < 0) {
        perror("tcp_pair(set_1_0)");
        return 1;
    }
    set_linger("set_1_0", c, 1, 0);
    close(c);
    close(s);

    /* 4. Explicitly disable. */
    if (tcp_pair(&c, &s) < 0) {
        perror("tcp_pair(set_0_0)");
        return 1;
    }
    set_linger("set_0_0", c, 0, 0);
    close(c);
    close(s);

    /* 5. Negative wait: record what the kernel does, good or bad. */
    if (tcp_pair(&c, &s) < 0) {
        perror("tcp_pair(set_1_neg1)");
        return 1;
    }
    set_linger("set_1_neg1", c, 1, -1);
    close(c);
    close(s);

    /* 6. Zero-linger close with unsent data queued: peer should see RST. */
    if (tcp_pair(&c, &s) < 0) {
        perror("tcp_pair(zero_close_pending)");
        return 1;
    }
    shrink_buffers(c, s);
    printf("CASE zero_close_pending sent=%ld\n", fill_pending(c));
    set_linger("zero_close_pending", c, 1, 0);
    close(c);
    drain_peer("zero_close_pending", s);
    close(s);

    /* 7. Zero-linger close with nothing queued: peer may still see EOF. */
    if (tcp_pair(&c, &s) < 0) {
        perror("tcp_pair(zero_close_clean)");
        return 1;
    }
    set_linger("zero_close_clean", c, 1, 0);
    close(c);
    drain_peer("zero_close_clean", s);
    close(s);

    /* 8. Ordinary close with data: peer reads bytes then EOF. */
    if (tcp_pair(&c, &s) < 0) {
        perror("tcp_pair(normal_close)");
        return 1;
    }
    if (send(c, "hello", 5, MSG_NOSIGNAL) != 5)
        printf("CASE normal_close send=fail errno=%d\n", errno);
    close(c);
    drain_peer("normal_close", s);
    close(s);

    return 0;
}
