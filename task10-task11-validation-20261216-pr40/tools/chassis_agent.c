/* ROCK 4D chassis control agent: ESP32-C3 USB CDC via USBFS on port 8082.
 * Protocol mirrors chenlongos/esp32_base_control PROTOCOL.md.
 * Safety: drive commands expire after 500 ms; any failure triggers reset/coast. */
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include "esp_cdc.h"

#define PORT 8082
#define PPR_VAL 4680
#define PWM_FREQ_VAL 200
#define DEADMAN_MS 500

static int cfd = -1;
static struct endpoints cep;
static int connected = 0;
static int armed = 0;
static int drive_active = 0;
static long long last_drive_ms = 0;
static int st_state = 0, st_rpm0 = 0, st_rpm1 = 0;
static int st_dist_active = 0, st_dist_result = 0;
static int st_enc0 = 0, st_enc1 = 0;
static long long st_time_ms = 0;
static char errbuf[256] = "";
static volatile sig_atomic_t stop_requested = 0;

static void set_error(const char *msg) {
    snprintf(errbuf, sizeof(errbuf), "%s", msg ? msg : "");
}

static uint8_t frame_xor(const uint8_t *p, int n) {
    uint8_t v = 0;
    for (int i = 2; i < n - 1; ++i) v ^= p[i];
    return v;
}

static void build_frame(uint8_t *out, uint8_t cmd, const uint8_t *payload, int plen) {
    int i = 0;
    out[i++] = 0xAA;
    out[i++] = 0x55;
    out[i++] = cmd;
    out[i++] = (uint8_t)plen;
    for (int j = 0; j < plen; ++j) out[i++] = payload[j];
    out[i] = frame_xor(out, i + 1);
}

static void usb_close(const char *why) {
    if (cfd >= 0) close(cfd);
    cfd = -1;
    connected = 0;
    drive_active = 0;
    armed = 0;
    if (why && why[0]) set_error(why);
}

static int usb_open(void) {
    if (cfd >= 0) return 0;
    char path[PATH_MAX];
    if (lookup(path, sizeof(path)) != 1) {
        set_error("ESP32-C3 303a:1001 not found");
        return -1;
    }
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        char b[200];
        snprintf(b, sizeof(b), "open %s: %s", path, strerror(errno));
        set_error(b);
        return -1;
    }
    struct endpoints e;
    if (claim_data(fd, &e)) {
        close(fd);
        set_error("claim CDC data interface failed");
        return -1;
    }
    cfd = fd;
    cep = e;
    connected = 1;
    errbuf[0] = 0;
    fprintf(stderr, "USB_CONNECTED %s data=%u tx=%02x rx=%02x\n", path, e.data, e.tx, e.rx);
    return 0;
}

static int send_frame_raw(const uint8_t *tx, int n, int timeout_ms) {
    if (cfd < 0) {
        set_error("USB not connected");
        return -1;
    }
    long long deadline = now_ms() + timeout_ms;
    int w = transfer(cfd, cep.tx, (byte *)tx, n, deadline);
    if (w != n) {
        char b[128];
        snprintf(b, sizeof(b), "bulk out failed (%d, errno=%d)", w, errno);
        usb_close(b);
        return -1;
    }
    return 0;
}

/* Read frames until any/expected cmd arrives, or deadline expires.
 * expect_cmd == 0 accepts the first valid frame. */
static int recv_frame(uint8_t *cmd_out, uint8_t expect_cmd, uint8_t *payload, int *plen, int timeout_ms) {
    byte buf[512];
    int used = 0;
    long long deadline = now_ms() + timeout_ms;
    if (cfd < 0) {
        set_error("USB not connected");
        return -1;
    }
    while (now_ms() < deadline) {
        int room = (int)sizeof(buf) - used;
        if (room < 64) {
            usb_close("response overflow");
            return -1;
        }
        int got = transfer(cfd, cep.rx, buf + used, 64, deadline);
        if (got < 0) {
            char b[128];
            snprintf(b, sizeof(b), "bulk in failed (errno=%d)", errno);
            usb_close(b);
            return -1;
        }
        if (got == 0) continue;
        used += got;

        int pos = 0;
        while (used - pos >= 5) {
            if (buf[pos] != 0xAA || buf[pos + 1] != 0x55) {
                pos++;
                continue;
            }
            int cmd = buf[pos + 2];
            int len = buf[pos + 3];
            int total = 5 + len;
            if (used - pos < total) break;
            uint8_t chk = 0;
            for (int i = pos + 2; i < pos + total - 1; ++i) chk ^= buf[i];
            if (chk != buf[pos + total - 1]) {
                pos++;
                continue;
            }
            if (expect_cmd == 0 || cmd == expect_cmd) {
                int copy = len < *plen ? len : *plen;
                memcpy(payload, buf + pos + 4, (size_t)copy);
                *plen = copy;
                if (cmd_out) *cmd_out = (uint8_t)cmd;
                return 0;
            }
            pos += total;
        }
        if (pos > 0) {
            memmove(buf, buf + pos, (size_t)(used - pos));
            used -= pos;
        }
    }
    set_error("response timeout");
    return -1;
}

/* Send a command and expect ACK; NACK payload is [cmd, err]. */
static int send_ack_cmd(uint8_t cmd, const uint8_t *payload, int plen) {
    uint8_t tx[32];
    build_frame(tx, cmd, payload, plen);
    if (send_frame_raw(tx, 5 + plen, 200)) return -1;
    uint8_t rsp[8];
    int rlen = sizeof(rsp);
    uint8_t rcmd = 0;
    if (recv_frame(&rcmd, 0, rsp, &rlen, 200)) return -1;
    if (rcmd == 0x81) {
        char b[128];
        snprintf(b, sizeof(b), "NACK cmd=0x%02x err=0x%02x",
                 rlen >= 1 ? rsp[0] : 0, rlen >= 2 ? rsp[1] : 0);
        set_error(b);
        return -1;
    }
    if (rcmd != 0x80 || rlen < 1 || rsp[0] != cmd) {
        set_error("ACK mismatch");
        return -1;
    }
    return 0;
}

static int query_status(void) {
    if (usb_open()) return -1;
    uint8_t tx[5] = {0xAA, 0x55, 0x21, 0x00, 0x21};
    if (send_frame_raw(tx, (int)sizeof(tx), 200)) return -1;
    uint8_t p[16];
    int plen = sizeof(p);
    uint8_t rcmd = 0;
    if (recv_frame(&rcmd, 0x91, p, &plen, 200)) return -1;
    if (plen < 7) {
        set_error("short STATUS payload");
        return -1;
    }
    st_state = p[0];
    st_rpm0 = (int16_t)((p[1] << 8) | p[2]);
    st_rpm1 = (int16_t)((p[3] << 8) | p[4]);
    st_dist_active = p[5];
    st_dist_result = p[6];
    st_time_ms = now_ms();
    return 0;
}

static int query_encoder(void) {
    if (usb_open()) return -1;
    uint8_t tx[5] = {0xAA, 0x55, 0x22, 0x00, 0x22};
    if (send_frame_raw(tx, (int)sizeof(tx), 200)) return -1;
    uint8_t p[16];
    int plen = sizeof(p);
    uint8_t rcmd = 0;
    if (recv_frame(&rcmd, 0x22, p, &plen, 200)) return -1;
    if (plen < 8) return -1;
    st_enc0 = (int32_t)(((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]);
    st_enc1 = (int32_t)(((uint32_t)p[4] << 24) | ((uint32_t)p[5] << 16) | ((uint32_t)p[6] << 8) | p[7]);
    return 0;
}

static int send_stop_cmd(void) {
    if (cfd < 0) return -1;
    int rc = send_ack_cmd(0x11, (const uint8_t *)"\x02", 1);
    drive_active = 0;
    return rc;
}

/* Best-effort stop after a USB failure: reopen and issue RESET (coasts both motors). */
static void recover_and_stop(void) {
    int was_active = drive_active || armed;
    usb_close(NULL);
    drive_active = 0;
    if (!was_active) return;
    if (usb_open()) return;
    uint8_t tx[5] = {0xAA, 0x55, 0xFF, 0x00, 0xFF};
    (void)send_frame_raw(tx, (int)sizeof(tx), 120);
    uint8_t rsp[8];
    int rlen = sizeof(rsp);
    uint8_t rcmd = 0;
    (void)recv_frame(&rcmd, 0x80, rsp, &rlen, 120);
    armed = 0;
    drive_active = 0;
}

static int init_chassis(void) {
    if (usb_open()) return -1;
    if (send_ack_cmd(0x01, NULL, 0)) return -1;  /* INIT */
    uint8_t cfg[4] = {
        (uint8_t)(PPR_VAL >> 8), (uint8_t)(PPR_VAL & 0xFF),
        (uint8_t)(PWM_FREQ_VAL >> 8), (uint8_t)(PWM_FREQ_VAL & 0xFF)
    };
    if (send_ack_cmd(0x02, cfg, 4)) return -1;  /* CONFIG */
    if (query_status()) return -1;
    if (st_state != 2) {
        char b[64];
        snprintf(b, sizeof(b), "unexpected state %d after CONFIG", st_state);
        set_error(b);
        return -1;
    }
    armed = 1;
    drive_active = 0;
    fprintf(stderr, "CHASSIS_READY ppr=%d pwm_freq=%d\n", PPR_VAL, PWM_FREQ_VAL);
    return 0;
}

static int stop_chassis(void) {
    if (cfd < 0) {
        drive_active = 0;
        if (armed) {
            /* Device isn't open yet; status will report not armed anyway. */
            armed = 0;
        }
        return 0;
    }
    if (send_stop_cmd()) {
        recover_and_stop();
        return -1;
    }
    if (armed) (void)query_status();
    return 0;
}

static void check_deadman(void) {
    if (drive_active && now_ms() - last_drive_ms >= DEADMAN_MS) {
        fprintf(stderr, "DEADMAN_STOP gap=%lldms\n", now_ms() - last_drive_ms);
        if (stop_chassis()) {
            recover_and_stop();
        } else {
            fprintf(stderr, "DEADMAN_STOP_SENT\n");
        }
    }
}

static int drive_chassis(int left, int right) {
    if (left < -100) left = -100;
    if (left > 100) left = 100;
    if (right < -100) right = -100;
    if (right > 100) right = 100;
    if (left == 0 && right == 0) return stop_chassis();
    if (!armed) {
        set_error("chassis not initialized");
        return -1;
    }
    if (usb_open()) return -1;
    uint8_t p[4] = {
        (uint8_t)((left >> 8) & 0xFF), (uint8_t)(left & 0xFF),
        (uint8_t)((right >> 8) & 0xFF), (uint8_t)(right & 0xFF)
    };
    if (send_ack_cmd(0x13, p, 4)) {
        recover_and_stop();
        return -1;
    }
    drive_active = 1;
    last_drive_ms = now_ms();
    return 0;
}

static const char *state_name(int s) {
    switch (s) {
        case 0: return "UNINIT";
        case 1: return "IDLE";
        case 2: return "READY";
        case 3: return "RUNNING";
        case 4: return "SYS_ERROR";
        case 5: return "AUTO_TUNE";
        default: return "UNKNOWN";
    }
}

static int build_status_json(char *out, size_t cap) {
    int ok = 1;
    if (usb_open() == 0) {
        if (query_status()) ok = 0;
        else if (query_encoder()) { /* encoder failure is non-fatal for telemetry */ }
    } else {
        ok = 0;
    }
    char esc[512];
    size_t u = 0;
    for (const char *s = errbuf; *s && u + 2 < sizeof(esc); ++s) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') esc[u++] = '\\';
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        if (c >= 0x20) esc[u++] = (char)c;
    }
    esc[u] = 0;
    return snprintf(out, cap,
        "{\"ok\":%s,\"connected\":%s,\"armed\":%s,\"state\":%d,\"state_name\":\"%s\","
        "\"rpm0\":%d,\"rpm1\":%d,\"enc0\":%d,\"enc1\":%d,"
        "\"dist_active\":%d,\"dist_result\":%d,\"drive_active\":%s,"
        "\"age_ms\":%lld,\"last_error\":\"%s\"}\n",
        ok ? "true" : "false", connected ? "true" : "false", armed ? "true" : "false",
        st_state, state_name(st_state), st_rpm0, st_rpm1, st_enc0, st_enc1,
        st_dist_active, st_dist_result, drive_active ? "true" : "false",
        st_time_ms ? now_ms() - st_time_ms : -1LL, esc);
}

static int build_action_json(char *out, size_t cap, int ok) {
    char esc[512];
    size_t u = 0;
    for (const char *s = errbuf; *s && u + 2 < sizeof(esc); ++s) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') esc[u++] = '\\';
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        if (c >= 0x20) esc[u++] = (char)c;
    }
    esc[u] = 0;
    return snprintf(out, cap,
        "{\"ok\":%s,\"connected\":%s,\"armed\":%s,\"drive_active\":%s,"
        "\"state\":%d,\"state_name\":\"%s\",\"rpm0\":%d,\"rpm1\":%d,"
        "\"enc0\":%d,\"enc1\":%d,\"last_error\":\"%s\"}\n",
        ok ? "true" : "false", connected ? "true" : "false", armed ? "true" : "false",
        drive_active ? "true" : "false", st_state, state_name(st_state),
        st_rpm0, st_rpm1, st_enc0, st_enc1, esc);
}

static void send_json(int c, const char *body) {
    char hdr[256];
    int n = (int)strlen(body);
    int hl = snprintf(hdr, sizeof(hdr),
        "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
        "Content-Length: %d\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n", n);
    ssize_t r1 = send(c, hdr, (size_t)hl, MSG_NOSIGNAL);
    ssize_t r2 = send(c, body, (size_t)n, MSG_NOSIGNAL);
    (void)r1; (void)r2;
}

static int query_int(const char *qs, const char *key, int *out) {
    if (!qs) return 0;
    char pat[32];
    snprintf(pat, sizeof(pat), "%s=", key);
    const char *p = strstr(qs, pat);
    if (!p) return 0;
    char *end = NULL;
    long v = strtol(p + strlen(pat), &end, 10);
    if (end == p + strlen(pat)) return 0;
    *out = (int)v;
    return 1;
}

static void handle_client(int c) {
    char req[2048];
    ssize_t n = recv(c, req, sizeof(req) - 1, 0);
    if (n <= 0) { close(c); return; }
    req[n] = 0;
    char method[16] = {0}, target[512] = {0};
    if (sscanf(req, "%15s %511s", method, target) != 2) { close(c); return; }
    char *qs = strchr(target, '?');
    if (qs) { *qs = 0; qs++; }

    char body[1024];
    int ok = 0;
    errbuf[0] = 0;
    if (!strcmp(target, "/status") || !strcmp(target, "/")) {
        build_status_json(body, sizeof(body));
    } else if (!strcmp(target, "/init") && !strcmp(method, "POST")) {
        ok = init_chassis() == 0;
        build_action_json(body, sizeof(body), ok);
    } else if (!strcmp(target, "/stop") && !strcmp(method, "POST")) {
        ok = stop_chassis() == 0;
        build_action_json(body, sizeof(body), ok);
    } else if (!strcmp(target, "/drive") && !strcmp(method, "POST")) {
        int left = 0, right = 0;
        int hl = query_int(qs, "left", &left);
        int hr = query_int(qs, "right", &right);
        if (!hl || !hr) {
            set_error("missing left/right");
            build_action_json(body, sizeof(body), 0);
        } else {
            ok = drive_chassis(left, right) == 0;
            printf("DRIVE left=%d right=%d ok=%d\n", left, right, ok);
            build_action_json(body, sizeof(body), ok);
        }
    } else {
        set_error("not found");
        build_action_json(body, sizeof(body), 0);
    }
    send_json(c, body);
    close(c);
}

static void on_signal(int sig) {
    (void)sig;
    stop_requested = 1;
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);

    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) { perror("socket"); return 1; }
    int one = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(PORT);
    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) < 0) { perror("bind"); return 1; }
    if (listen(srv, 8) < 0) { perror("listen"); return 1; }
    puts("CHASSIS_AGENT_LISTEN port=8082");
    fprintf(stderr, "CHASSIS_AGENT_LISTEN port=8082\n");

    while (!stop_requested) {
        struct pollfd pfd = {.fd = srv, .events = POLLIN};
        int pr = poll(&pfd, 1, 50);
        if (pr > 0 && (pfd.revents & POLLIN)) {
            int c = accept(srv, NULL, NULL);
            if (c >= 0) {
                struct timeval tv = {.tv_sec = 0, .tv_usec = 200000};
                setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
                handle_client(c);
            }
        }
        check_deadman();
    }
    if (cfd >= 0) {
        fprintf(stderr, "SHUTDOWN stopping chassis\n");
        (void)stop_chassis();
    }
    close(srv);
    return 0;
}
