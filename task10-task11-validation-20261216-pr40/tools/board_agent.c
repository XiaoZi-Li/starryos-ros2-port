/* Tiny status HTTP server for ROCK 4D bring-up: GET /status -> JSON. */
#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <glob.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/utsname.h>
#include <unistd.h>

static int read_text(const char *path, char *buf, size_t cap) {
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    size_t n = fread(buf, 1, cap - 1, f);
    fclose(f);
    buf[n] = 0;
    return (int)n;
}

static long long read_num(const char *path) {
    char buf[128];
    if (read_text(path, buf, sizeof(buf)) < 0) return -1;
    return strtoll(buf, NULL, 10);
}

static long long mem_key(const char *key) {
    char buf[4096];
    if (read_text("/proc/meminfo", buf, sizeof(buf)) < 0) return -1;
    char *p = strstr(buf, key);
    if (!p) return -1;
    p += strlen(key);
    while (*p == ' ' || *p == '\t' || *p == ':') p++;
    return strtoll(p, NULL, 10);
}

struct netstat {
    long long rx_bytes, rx_packets, rx_errs, rx_drop;
    long long tx_bytes, tx_packets, tx_errs, tx_drop;
};

static void read_netdev(struct netstat *s) {
    memset(s, 0, sizeof(*s));
    char buf[4096];
    if (read_text("/proc/net/dev", buf, sizeof(buf)) < 0) return;
    char *line = strstr(buf, "eth0:");
    if (line) {
        long long a[16] = {0};
        int n = sscanf(line, "eth0: %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld %lld",
                       &a[0], &a[1], &a[2], &a[3], &a[4], &a[5], &a[6], &a[7],
                       &a[8], &a[9], &a[10], &a[11], &a[12], &a[13], &a[14], &a[15]);
        if (n >= 12) {
            s->rx_bytes = a[0]; s->rx_packets = a[1]; s->rx_errs = a[2]; s->rx_drop = a[3];
            s->tx_bytes = a[8]; s->tx_packets = a[9]; s->tx_errs = a[10]; s->tx_drop = a[11];
        }
    }
}

static int cmp_str(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static void list_usb_names(char *out, size_t cap) {
    out[0] = 0;
    DIR *d = opendir("/sys/bus/usb/devices");
    if (!d) return;
    const char *names[64];
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) && n < 64) {
        if (e->d_name[0] == '.') continue;
        names[n++] = strdup(e->d_name);
    }
    closedir(d);
    qsort(names, (size_t)n, sizeof(names[0]), cmp_str);
    size_t used = 0;
    for (int i = 0; i < n; ++i) {
        int w = snprintf(out + used, cap - used, "%s%s", i ? "," : "", names[i]);
        if (w > 0 && (size_t)w < cap - used) used += (size_t)w;
        free((void *)names[i]);
    }
}

static void list_usb_ids(char *out, size_t cap) {
    out[0] = 0;
    glob_t g = {0};
    if (glob("/dev/bus/usb/[0-9][0-9][0-9]/[0-9][0-9][0-9]", 0, NULL, &g)) return;
    size_t used = 0;
    for (size_t i = 0; i < g.gl_pathc; ++i) {
        unsigned char d[18];
        FILE *f = fopen(g.gl_pathv[i], "rb");
        if (!f) continue;
        size_t n = fread(d, 1, sizeof(d), f);
        fclose(f);
        if (n < 18) continue;
        const char *p = g.gl_pathv[i] + strlen("/dev/bus/usb/");
        char entry[64];
        snprintf(entry, sizeof(entry), "%s=%02x%02x:%02x%02x", p, d[9], d[8], d[11], d[10]);
        int w = snprintf(out + used, cap - used, "%s%s", used ? "," : "", entry);
        if (w > 0 && (size_t)w < cap - used) used += (size_t)w;
    }
    globfree(&g);
}

static void ip_show_eth0(char *out, size_t cap) {
    out[0] = 0;
    FILE *p = popen("ip a show dev eth0 2>&1", "r");
    if (!p) return;
    size_t n = fread(out, 1, cap - 1, p);
    pclose(p);
    out[n] = 0;
}

static size_t json_escape(char *dst, size_t cap, const char *src) {
    size_t used = 0;
    for (; *src && used + 6 < cap; ++src) {
        unsigned char c = (unsigned char)*src;
        if (c == '"' || c == '\\') {
            dst[used++] = '\\';
            dst[used++] = (char)c;
        } else if (c == '\n') {
            dst[used++] = '\\'; dst[used++] = 'n';
        } else if (c == '\r') {
            dst[used++] = '\\'; dst[used++] = 'r';
        } else if (c == '\t') {
            dst[used++] = '\\'; dst[used++] = 't';
        } else if (c < 0x20) {
            dst[used++] = ' ';
        } else {
            dst[used++] = (char)c;
        }
    }
    dst[used] = 0;
    return used;
}

static int build_json(char *json, size_t cap) {
    double uptime = 0, l1 = 0, l2 = 0, l3 = 0;
    char tmp[2048], loadbuf[256], tempbuf[128];
    FILE *f = fopen("/proc/uptime", "r");
    if (f) { fscanf(f, "%lf", &uptime); fclose(f); }
    if (read_text("/proc/loadavg", loadbuf, sizeof(loadbuf)) >= 0)
        sscanf(loadbuf, "%lf %lf %lf", &l1, &l2, &l3);
    struct netstat ns;
    read_netdev(&ns);
    long long temp_mc = read_num("/sys/class/thermal/thermal_zone0/temp");
    double temp_c = temp_mc > 0 ? temp_mc / 1000.0 : 0.0;
    char usb_names[512], usb_ids[1024], ipout[2048];
    list_usb_names(usb_names, sizeof(usb_names));
    list_usb_ids(usb_ids, sizeof(usb_ids));
    ip_show_eth0(ipout, sizeof(ipout));
    struct utsname u;
    memset(&u, 0, sizeof(u));
    uname(&u);
    char unamebuf[512];
    snprintf(unamebuf, sizeof(unamebuf), "%s %s %s %s", u.sysname, u.release, u.version, u.machine);
    char e_uname[1024], e_usb[256], e_ids[2048], e_ip[4096];
    json_escape(e_uname, sizeof(e_uname), unamebuf);
    json_escape(e_usb, sizeof(e_usb), usb_names);
    json_escape(e_ids, sizeof(e_ids), usb_ids);
    json_escape(e_ip, sizeof(e_ip), ipout);
    long long total = mem_key("MemTotal");
    long long avail = mem_key("MemAvailable");
    long long free_kb = mem_key("MemFree");
    int n = snprintf(json, cap,
        "{\"uptime\":%.2f,\"loadavg\":[%.2f,%.2f,%.2f],"
        "\"mem_total_kb\":%lld,\"mem_available_kb\":%lld,\"mem_free_kb\":%lld,"
        "\"temp_c\":%.3f,\"kernel\":\"%s\","
        "\"net\":{\"rx_bytes\":%lld,\"rx_packets\":%lld,\"rx_errs\":%lld,\"rx_drop\":%lld,"
        "\"tx_bytes\":%lld,\"tx_packets\":%lld,\"tx_errs\":%lld,\"tx_drop\":%lld},"
        "\"usb_devices\":\"%s\",\"usb_ids\":\"%s\",\"ip_output\":\"%s\"}\n",
        uptime, l1, l2, l3, total, avail, free_kb, temp_c, e_uname,
        ns.rx_bytes, ns.rx_packets, ns.rx_errs, ns.rx_drop,
        ns.tx_bytes, ns.tx_packets, ns.tx_errs, ns.tx_drop,
        e_usb, e_ids, e_ip);
    return n;
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, NULL, _IONBF, 0);
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) { perror("socket"); return 1; }
    int one = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(8081);
    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) < 0) { perror("bind"); return 1; }
    if (listen(srv, 4) < 0) { perror("listen"); return 1; }
    puts("AGENT_LISTEN port=8081");
    char *json = malloc(16384);
    if (!json) return 1;
    for (;;) {
        int c = accept(srv, NULL, NULL);
        if (c < 0) continue;
        char req[1024];
        recv(c, req, sizeof(req), 0);
        int n = build_json(json, 16384);
        char hdr[256];
        int hl = snprintf(hdr, sizeof(hdr),
            "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
            "Content-Length: %d\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n", n);
        send(c, hdr, (size_t)hl, MSG_NOSIGNAL);
        send(c, json, (size_t)n, MSG_NOSIGNAL);
        close(c);
    }
}
