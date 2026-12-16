/* Minimal libuvc MJPEG TCP stream server for ROCK 4D bring-up. */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include <libuvc/libuvc.h>

static int arg(const char *s, int base, int max) {
    char *end;
    long n = strtol(s, &end, base);
    if (*end || n <= 0 || n > max) {
        fprintf(stderr, "Invalid argument %s\n", s);
        exit(2);
    }
    return (int)n;
}

static int send_all(int fd, const void *buf, size_t len) {
    const uint8_t *p = buf;
    while (len > 0) {
        ssize_t n = send(fd, p, len, MSG_NOSIGNAL);
        if (n <= 0) return -1;
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc != 7) {
        fprintf(stderr, "usage: %s VID PID WIDTH HEIGHT FPS PORT\n", argv[0]);
        return 2;
    }
    int vid = arg(argv[1], 16, 65535), pid = arg(argv[2], 16, 65535);
    int w = arg(argv[3], 10, 8192), h = arg(argv[4], 10, 8192);
    int fps = arg(argv[5], 10, 240), port = arg(argv[6], 10, 65535);

    uvc_context_t *ctx = NULL;
    uvc_device_t *dev = NULL;
    uvc_device_handle_t *handle = NULL;
    uvc_stream_handle_t *stream = NULL;
    uvc_stream_ctrl_t ctrl = {0};
    int active = 0, srv = -1;
    int result = 1;
    setvbuf(stdout, NULL, _IONBF, 0);
    signal(SIGPIPE, SIG_IGN);

    uvc_error_t ret = uvc_init(&ctx, NULL);
    if (ret != UVC_SUCCESS) { uvc_perror(ret, "init"); goto cleanup; }
    ret = uvc_find_device(ctx, &dev, vid, pid, NULL);
    if (ret != UVC_SUCCESS) { uvc_perror(ret, "find"); goto cleanup; }
    ret = uvc_open(dev, &handle);
    if (ret != UVC_SUCCESS) { uvc_perror(ret, "open"); goto cleanup; }
    ret = uvc_get_stream_ctrl_format_size(handle, &ctrl, UVC_FRAME_FORMAT_MJPEG, w, h, fps);
    if (ret != UVC_SUCCESS) { uvc_perror(ret, "probe"); goto cleanup; }
    ret = uvc_stream_open_ctrl(handle, &stream, &ctrl);
    if (ret != UVC_SUCCESS) { uvc_perror(ret, "commit"); goto cleanup; }
    ret = uvc_stream_start(stream, NULL, NULL, 0);
    if (ret != UVC_SUCCESS) { uvc_perror(ret, "start"); goto cleanup; }
    active = 1;

    srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) { perror("socket"); goto cleanup; }
    int one = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);
    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        goto cleanup;
    }
    if (listen(srv, 1) < 0) { perror("listen"); goto cleanup; }
    printf("STREAM_LISTEN port=%d format=MJPEG size=%dx%d fps=%d\n", port, w, h, fps);

    for (;;) {
        int client = accept(srv, NULL, NULL);
        if (client < 0) {
            if (errno == EINTR) continue;
            perror("accept");
            break;
        }
        printf("CLIENT_CONNECTED\n");
        for (;;) {
            uvc_frame_t *f = NULL;
            ret = uvc_stream_get_frame(stream, &f, 2000000);
            if (ret == UVC_ERROR_TIMEOUT) continue;
            if (ret != UVC_SUCCESS) {
                uvc_perror(ret, "get-frame");
                close(client);
                goto cleanup;
            }
            if (!f || !f->data) continue;
            const uint8_t *p = f->data;
            size_t n = f->data_bytes;
            if ((int)f->width != w || (int)f->height != h ||
                f->frame_format != UVC_FRAME_FORMAT_MJPEG || n < 4 ||
                p[0] != 0xff || p[1] != 0xd8) {
                continue;
            }
            while (n > 3 && (p[n - 2] != 0xff || p[n - 1] != 0xd9)) --n;
            if (n < 4 || p[n - 2] != 0xff || p[n - 1] != 0xd9) continue;
            uint32_t len = (uint32_t)n;
            uint8_t hdr[4] = {
                (uint8_t)(len >> 24), (uint8_t)(len >> 16),
                (uint8_t)(len >> 8), (uint8_t)len
            };
            if (send_all(client, hdr, sizeof(hdr)) != 0 ||
                send_all(client, p, n) != 0) {
                printf("CLIENT_DISCONNECTED\n");
                close(client);
                break;
            }
            uint8_t ctrl_buf[64];
            ssize_t got = recv(client, ctrl_buf, sizeof(ctrl_buf), MSG_DONTWAIT);
            if (got > 0) {
                printf("CTRL");
                for (ssize_t i = 0; i < got; ++i) {
                    printf(" %02x", ctrl_buf[i]);
                }
                printf("\n");
            }
        }
    }
    result = 0;

cleanup:
    if (srv >= 0) close(srv);
    if (active) uvc_stream_stop(stream);
    if (stream) uvc_stream_close(stream);
    if (handle) uvc_close(handle);
    if (dev) uvc_unref_device(dev);
    if (ctx) uvc_exit(ctx);
    printf(result == 0 ? "STREAM_STOP_OK\n" : "STREAM_FAIL\n");
    return result;
}
