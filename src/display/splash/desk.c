// desk.c — user-space "desktop" for OHOS-on-violet (multi-page, touch driven).
// Draws into the ABL splash framebuffer (/dev/fb0, 1080x2340 XRGB8888,
// stride 4320) and reads touch (MT-B) from /dev/input/event0.
// Kernel console rendering is expected to be paused:
//   echo 1 > /proc/d017fb_pause ; echo 0 > /sys/class/vtconsole/vtcon1/bind
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/statvfs.h>

#include "font8x16.h"

#define SCR_W       1080
#define SCR_H       2340
#define SCR_STRIDE  4320
#define SCR_PIX     (SCR_STRIDE / 4)
#define FB_BYTES    ((size_t)SCR_STRIDE * SCR_H)

#define TOP_H       96
#define NAV_H       132
#define NAV_Y       (SCR_H - NAV_H)
#define CONTENT_Y   (TOP_H + 4)
#define CONTENT_H   (NAV_Y - CONTENT_Y)

#define PAGE_HOME   0
#define PAGE_LOG    1
#define PAGE_SYS    2
#define PAGE_APPS   3
#define PAGE_COUNT  4

#define LOG_MAX     200
#define LOG_LEN     100

/* apps page */
#define APP_MAX     220
#define APP_NAME    32
#define APP_ROWS    14

/* palette */
#define C_BG        0x0A0F1A
#define C_GRID      0x121C2E
#define C_BAR       0x14213A
#define C_ACCENT    0x2E6DF6
#define C_PANEL     0x101A2E
#define C_BORDER    0x24365A
#define C_TEXT      0xE6EDF7
#define C_DIM       0x7C8CA6
#define C_OK        0x3FBF6F
#define C_WARN      0xE3B341
#define C_HOT       0xFF5C5C

static uint32_t *fb;
static uint32_t *buf;
static int fb_fd = -1;

/* touch state */
static int last_x = -1, last_y = -1;
static int down;
static int have_touch;
static int touches;
static int down_x, down_y, dragging;
static int gesture_started, scroll_start;
static int page = PAGE_HOME;

/* log ring */
static char log_text[LOG_MAX][LOG_LEN];
static unsigned char log_lvl[LOG_MAX];
static int log_head;     /* next write slot */
static int log_count;    /* total stored (<= LOG_MAX) */
static int log_scroll;   /* lines scrolled up from bottom */
static int kmsg_fd = -1;
static char kmsg_acc[4096];
static int kmsg_acc_len;

/* apps page: cached process list (refreshed every 2s while visible) */
static struct app_ent {
    char name[APP_NAME];
    int pid;
} apps[APP_MAX];
static int app_count;
static time_t app_scan_time;

/* ---------------- drawing primitives (into buf) ---------------- */

static inline void put(int x, int y, uint32_t c)
{
    if (x < 0 || x >= SCR_W || y < 0 || y >= SCR_H)
        return;
    buf[(size_t)y * SCR_PIX + x] = c;
}

static void fill_rect(int x, int y, int w, int h, uint32_t c)
{
    int i, j;
    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++)
            put(i, j, c);
}

static void frame_rect(int x, int y, int w, int h, uint32_t c)
{
    int i;
    for (i = x; i < x + w; i++) { put(i, y, c); put(i, y + h - 1, c); }
    for (i = y; i < y + h; i++) { put(x, i, c); put(x + w - 1, i, c); }
}

static void hline(int x0, int x1, int y, uint32_t c)
{
    int i;
    if (y < 0 || y >= SCR_H) return;
    if (x0 < 0) x0 = 0;
    if (x1 >= SCR_W) x1 = SCR_W - 1;
    for (i = x0; i <= x1; i++) buf[(size_t)y * SCR_PIX + i] = c;
}

static void vline(int x, int y0, int y1, uint32_t c)
{
    int i;
    if (x < 0 || x >= SCR_W) return;
    if (y0 < 0) y0 = 0;
    if (y1 >= SCR_H) y1 = SCR_H - 1;
    for (i = y0; i <= y1; i++) buf[(size_t)i * SCR_PIX + x] = c;
}

static void disc(int cx, int cy, int r, uint32_t c)
{
    int y, x;
    for (y = -r; y <= r; y++)
        for (x = -r; x <= r; x++)
            if (x * x + y * y <= r * r)
                put(cx + x, cy + y, c);
}

static void ring(int cx, int cy, int r, uint32_t c)
{
    int y, x, r2 = r * r, ri = (r - 3) * (r - 3);
    for (y = -r; y <= r; y++)
        for (x = -r; x <= r; x++) {
            int d = x * x + y * y;
            if (d <= r2 && d >= ri)
                put(cx + x, cy + y, c);
        }
}

static void glyph(int x, int y, int scale, unsigned char ch, uint32_t fg)
{
    const unsigned char *g = font8x16 + (size_t)ch * 16;
    int row, col, sy, sx;
    for (row = 0; row < 16; row++) {
        unsigned char bits = g[row];
        if (!bits)
            continue;
        for (col = 0; col < 8; col++) {
            if (!(bits & (0x80 >> col)))
                continue;
            for (sy = 0; sy < scale; sy++)
                for (sx = 0; sx < scale; sx++)
                    put(x + col * scale + sx, y + row * scale + sy, fg);
        }
    }
}

static int text(int x, int y, int scale, const char *s, uint32_t fg)
{
    int w = 0;
    for (; *s; s++) {
        glyph(x + w, y, scale, (unsigned char)*s, fg);
        w += 8 * scale;
    }
    return w;
}

static int text_w(int scale, const char *s)
{
    return (int)strlen(s) * 8 * scale;
}

static void text_c(int y, int scale, const char *s, uint32_t fg)
{
    text((SCR_W - text_w(scale, s)) / 2, y, scale, s, fg);
}

/* ---------------- small helpers ---------------- */

static void read_file(const char *path, char *out, int n)
{
    int fd = open(path, O_RDONLY);
    int r;
    out[0] = 0;
    if (fd < 0)
        return;
    r = read(fd, out, n - 1);
    close(fd);
    if (r > 0)
        out[r] = 0;
}

static void flush_fb(void)
{
    int y;
    for (y = 0; y < SCR_H; y++)
        memcpy((char *)fb + (size_t)y * SCR_STRIDE,
               buf + (size_t)y * SCR_PIX, SCR_W * 4);
}

/* debug/test: dump the framebuffer to a raw BGRX file */
static void dump_fb(const char *path)
{
    int fd, y;
    size_t n = 0;

    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        fprintf(stderr, "dump open %s: %s\n", path, strerror(errno));
        return;
    }
    for (y = 0; y < SCR_H; y++)
        n += (size_t)write(fd, (char *)fb + (size_t)y * SCR_STRIDE, SCR_W * 4);
    close(fd);
    printf("dumped %s %zu bytes\n", path, n);
}

static void fmt_uptime(char *out, int n)
{
    char tmp[128];
    double up = 0;
    read_file("/proc/uptime", tmp, sizeof(tmp));
    sscanf(tmp, "%lf", &up);
    snprintf(out, n, "%02d:%02d:%02d", (int)up / 3600, ((int)up % 3600) / 60, (int)up % 60);
}

static void fmt_load(char *out, int n)
{
    char tmp[128];
    double a = 0, b = 0, c = 0;
    read_file("/proc/loadavg", tmp, sizeof(tmp));
    sscanf(tmp, "%lf %lf %lf", &a, &b, &c);
    snprintf(out, n, "%.2f %.2f %.2f", a, b, c);
}

static void fmt_mem(char *out, int n)
{
    char tmp[1024];
    long total = 0, avail = 0;
    char *p;
    read_file("/proc/meminfo", tmp, sizeof(tmp));
    p = strstr(tmp, "MemTotal:");
    if (p) total = atol(p + 9);
    p = strstr(tmp, "MemAvailable:");
    if (p) avail = atol(p + 13);
    snprintf(out, n, "%ldM free / %ldM", avail / 1024, total / 1024);
}

/* used/total of a filesystem (statvfs) */
static void fmt_storage(char *out, int n, const char *path)
{
    struct statvfs v;
    unsigned long long total, freeb, used;
    int pct;

    if (statvfs(path, &v) != 0 || v.f_frsize == 0) {
        snprintf(out, n, "n/a");
        return;
    }
    total = (unsigned long long)v.f_blocks * v.f_frsize;
    freeb = (unsigned long long)v.f_bfree * v.f_frsize;
    used = total > freeb ? total - freeb : 0;
    pct = total ? (int)(used * 100 / total) : 0;
    snprintf(out, n, "%lluM / %lluM  %d%%", used >> 20, total >> 20, pct);
}

/* pull a "build" descriptor out of /proc/version: "#381 SMP PREEMPT Sat ..." -> "#381 Sat ..." */
static void fmt_build(char *out, int n)
{
    static char ver[1024];
    char *p;
    int num = 0;
    char d1[16] = "", d2[16] = "", dd[16] = "", tt[16] = "", tz[16] = "", yr[16] = "";

    read_file("/proc/version", ver, sizeof(ver));
    p = strchr(ver, '#');
    if (p && sscanf(p, "#%d %*s %*s %15s %15s %15s %15s %15s %15s",
                    &num, d1, d2, dd, tt, tz, yr) >= 7) {
        snprintf(out, n, "build     #%d %s %s %s %s %s %s",
                 num, d1, d2, dd, tt, tz, yr);
        return;
    }
    if (p) {
        char tmp[96];
        snprintf(tmp, sizeof(tmp), "%s", p);
        tmp[strcspn(tmp, "\n")] = 0;
        if (strlen(tmp) > 56)
            tmp[56] = 0;
        snprintf(out, n, "build     %s", tmp);
        return;
    }
    snprintf(out, n, "build     (unknown)");
}

/* count /proc/<pid> entries (running tasks) */
static int count_procs(void)
{
    DIR *d = opendir("/proc");
    struct dirent *de;
    int n = 0;

    if (!d)
        return 0;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] >= '0' && de->d_name[0] <= '9')
            n++;
    }
    closedir(d);
    return n;
}

static int app_cmp(const void *pa, const void *pb)
{
    const struct app_ent *a = pa;
    const struct app_ent *b = pb;
    int c = strcmp(a->name, b->name);
    return c ? c : (a->pid - b->pid);
}

/* scan /proc/<pid>/comm into apps[], sorted by name */
static void app_scan(void)
{
    DIR *d = opendir("/proc");
    struct dirent *de;

    app_count = 0;
    if (!d)
        return;
    while ((de = readdir(d)) != NULL && app_count < APP_MAX) {
        char path[300], buf[APP_NAME + 32];
        int fd, r;

        if (de->d_name[0] < '0' || de->d_name[0] > '9')
            continue;
        snprintf(path, sizeof(path), "/proc/%s/comm", de->d_name);
        fd = open(path, O_RDONLY);
        if (fd < 0)
            continue;
        r = read(fd, buf, sizeof(buf) - 1);
        close(fd);
        if (r <= 0)
            continue;
        buf[r] = 0;
        while (r > 0 && (buf[r - 1] == '\n' || buf[r - 1] == '\r'))
            buf[--r] = 0;
        if (r <= 0)
            continue;
        if (r > APP_NAME - 1) {
            r = APP_NAME - 1;
            buf[r] = 0;
        }
        memcpy(apps[app_count].name, buf, r + 1);
        apps[app_count].pid = atoi(de->d_name);
        app_count++;
    }
    closedir(d);
    qsort(apps, app_count, sizeof(apps[0]), app_cmp);
    app_scan_time = time(NULL);
}

/* ---------------- kernel log via /dev/kmsg ---------------- */

static void log_push(int lvl, const char *msg, int len)
{
    int slot = log_head;
    while (len > 0 && (msg[len - 1] == '\n' || msg[len - 1] == '\r'))
        len--;
    if (len <= 0)
        return;
    if (len > LOG_LEN - 1)
        len = LOG_LEN - 1;
    memcpy(log_text[slot], msg, len);
    log_text[slot][len] = 0;
    log_lvl[slot] = (unsigned char)lvl;
    log_head = (log_head + 1) % LOG_MAX;
    if (log_count < LOG_MAX)
        log_count++;
}

static void kmsg_poll(void)
{
    char tmp[1024];
    int n, i;

    if (kmsg_fd < 0) {
        kmsg_fd = open("/dev/kmsg", O_RDONLY | O_NONBLOCK);
        if (kmsg_fd < 0)
            return;
    }
    for (;;) {
        n = read(kmsg_fd, tmp, sizeof(tmp));
        if (n <= 0)
            break;
        if (kmsg_acc_len + n > (int)sizeof(kmsg_acc) - 1)
            kmsg_acc_len = 0;
        memcpy(kmsg_acc + kmsg_acc_len, tmp, n);
        kmsg_acc_len += n;
        kmsg_acc[kmsg_acc_len] = 0;
        /* process complete records */
        for (i = 0; i < kmsg_acc_len; i++) {
            if (kmsg_acc[i] == '\n') {
                char *semi = memchr(kmsg_acc, ';', i);
                if (semi) {
                    int prio = atoi(kmsg_acc);
                    log_push(prio & 7, semi + 1, (int)(kmsg_acc + i - (semi + 1)));
                }
                memmove(kmsg_acc, kmsg_acc + i + 1, kmsg_acc_len - i - 1);
                kmsg_acc_len -= i + 1;
                kmsg_acc[kmsg_acc_len] = 0;
                i = -1;
                if (kmsg_acc_len == 0)
                    break;
            }
        }
    }
}

static uint32_t lvl_color(int lvl)
{
    if (lvl <= 3)
        return C_HOT;
    if (lvl == 4)
        return C_WARN;
    if (lvl == 7)
        return C_DIM;
    return C_TEXT;
}

/* ---------------- pages ---------------- */

static void draw_top(void)
{
    char clock_s[16], up[16];
    struct timespec ts;
    struct tm tm;

    fill_rect(0, 0, SCR_W, TOP_H, C_BAR);
    fill_rect(0, TOP_H, SCR_W, 4, C_ACCENT);
    clock_gettime(CLOCK_REALTIME, &ts);
    localtime_r(&ts.tv_sec, &tm);
    snprintf(clock_s, sizeof(clock_s), "%02d:%02d", tm.tm_hour, tm.tm_min);
    text(28, 30, 2, "OpenHarmony 5.0.3  ·  violet", C_TEXT);
    text(SCR_W - 28 - text_w(2, clock_s), 30, 2, clock_s, C_DIM);
    fmt_uptime(up, sizeof(up));
    text(SCR_W - 28 - text_w(2, up) - 190, 30, 2, "up", C_DIM);
}

static void draw_nav(void)
{
    static const char *names[PAGE_COUNT] = {"HOME", "LOG", "SYS", "APPS"};
    int i, w = SCR_W / PAGE_COUNT;
    fill_rect(0, NAV_Y, SCR_W, NAV_H, C_PANEL);
    hline(0, SCR_W - 1, NAV_Y, C_BORDER);
    for (i = 0; i < PAGE_COUNT; i++) {
        int x = i * w;
        uint32_t c = (page == i) ? C_ACCENT : C_DIM;
        if (page == i)
            fill_rect(x + 30, NAV_Y + NAV_H - 10, w - 60, 6, C_ACCENT);
        text(x + (w - text_w(3, names[i])) / 2, NAV_Y + 40, 3, names[i], c);
    }
}

static void tile(int x, int y, int w, int h, const char *title, const char *l1,
                 const char *l2, uint32_t accent)
{
    fill_rect(x, y, w, h, C_PANEL);
    frame_rect(x, y, w, h, C_BORDER);
    fill_rect(x, y, 8, h, accent);
    text(x + 36, y + 34, 3, title, C_TEXT);
    text(x + 36, y + 110, 2, l1, C_DIM);
    if (l2)
        text(x + 36, y + 156, 2, l2, C_DIM);
}

static void page_home(void)
{
    char clock_s[16], up[16], ld[64], mem[64], line[128];
    struct timespec ts;
    struct tm tm;
    static const char *wd[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    char date_s[64];

    clock_gettime(CLOCK_REALTIME, &ts);
    localtime_r(&ts.tv_sec, &tm);
    snprintf(clock_s, sizeof(clock_s), "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
    text((SCR_W - text_w(8, clock_s)) / 2, 150, 8, clock_s, C_TEXT);
    snprintf(date_s, sizeof(date_s), "%04d-%02d-%02d  %s", tm.tm_year + 1900,
             tm.tm_mon + 1, tm.tm_mday, wd[tm.tm_wday]);
    text_c(340, 3, date_s, C_DIM);

    fmt_uptime(up, sizeof(up));
    fmt_load(ld, sizeof(ld));
    fmt_mem(mem, sizeof(mem));

    tile(40, 430, 480, 300, "LOGS", "kernel ring", "/dev/kmsg", C_ACCENT);
    tile(560, 430, 480, 300, "SYSTEM", "uptime / load", "partitions", C_OK);

    fill_rect(40, 780, SCR_W - 80, 300, C_PANEL);
    frame_rect(40, 780, SCR_W - 80, 300, C_BORDER);
    text(76, 810, 2, "SYSTEM STATUS", C_ACCENT);
    snprintf(line, sizeof(line), "uptime    %s", up);
    text(76, 860, 2, line, C_TEXT);
    snprintf(line, sizeof(line), "loadavg   %s", ld);
    text(76, 906, 2, line, C_TEXT);
    snprintf(line, sizeof(line), "memory    %s", mem);
    text(76, 952, 2, line, C_TEXT);

    fill_rect(40, 1120, SCR_W - 80, 300, C_PANEL);
    frame_rect(40, 1120, SCR_W - 80, 300, C_BORDER);
    text(76, 1150, 2, "TOUCH", C_ACCENT);
    snprintf(line, sizeof(line), "events    %d", touches);
    text(76, 1200, 2, line, C_TEXT);
    if (have_touch) {
        snprintf(line, sizeof(line), "last      %d, %d  %s", last_x, last_y,
                 down ? "DOWN" : "UP");
        text(76, 1246, 2, line, down ? C_OK : C_WARN);
    } else {
        text(76, 1246, 2, "last      (touch the screen)", C_DIM);
    }
    text(76, 1292, 2, "panel     NT36672A  MT-B  event0", C_DIM);
    text(76, 1338, 2, "screen    1080x2340  splash fb 0x9c000000", C_DIM);

    text_c(1500, 2, "tap LOGS or SYSTEM to open a page", C_DIM);
}

static void page_log(void)
{
    char line[160];
    int y, lines, max_lines, idx, first, i;

    text(40, 130, 2, "KERNEL LOG", C_ACCENT);
    snprintf(line, sizeof(line), "%d msgs   scroll %d   drag up/down", log_count, log_scroll);
    text(40, 170, 2, line, C_DIM);

    lines = CONTENT_H - 120;              /* px available */
    max_lines = lines / 32;
    if (max_lines > LOG_MAX)
        max_lines = LOG_MAX;

    /* number of lines visible (bottom-anchored) */
    int vis = log_count < max_lines ? log_count : max_lines;
    if (log_scroll > log_count - vis)
        log_scroll = log_count - vis;
    if (log_scroll < 0)
        log_scroll = 0;
    first = log_count - vis - log_scroll;
    if (first < 0) {
        first = 0;
        vis = log_count < max_lines ? log_count : max_lines;
    }

    y = 220;
    for (i = 0; i < vis; i++) {
        idx = (log_head - log_count + first + i) % LOG_MAX;
        if (idx < 0)
            idx += LOG_MAX;
        fill_rect(40, y - 2, SCR_W - 80, 32, C_PANEL);
        text(48, y, 2, log_text[idx], lvl_color(log_lvl[idx]));
        y += 32;
    }
    if (log_count == 0)
        text_c(600, 3, "no kernel log yet", C_DIM);
}

static void page_sys(void)
{
    char line[192], tmp[1024];
    char up[16], ld[64], mem[64], st_root[64], st_data[64], build[80];
    int y = 130;
    FILE *f;

    fmt_uptime(up, sizeof(up));
    fmt_load(ld, sizeof(ld));
    fmt_mem(mem, sizeof(mem));
    fmt_storage(st_root, sizeof(st_root), "/");
    fmt_storage(st_data, sizeof(st_data), "/data");
    fmt_build(build, sizeof(build));

    text(40, y, 2, "SYSTEM", C_ACCENT);
    y += 60;
    snprintf(line, sizeof(line), "uptime    %s", up);
    text(40, y, 2, line, C_TEXT);
    y += 44;
    snprintf(line, sizeof(line), "loadavg   %s", ld);
    text(40, y, 2, line, C_TEXT);
    y += 44;
    snprintf(line, sizeof(line), "memory    %s", mem);
    text(40, y, 2, line, C_TEXT);
    y += 44;
    snprintf(line, sizeof(line), "storage   %s  /", st_root);
    text(40, y, 2, line, C_TEXT);
    y += 44;
    snprintf(line, sizeof(line), "data      %s  /data", st_data);
    text(40, y, 2, line, C_TEXT);
    y += 44;
    snprintf(line, sizeof(line), "procs     %d", count_procs());
    text(40, y, 2, line, C_TEXT);
    y += 70;

    read_file("/proc/version", tmp, sizeof(tmp));
    text(40, y, 2, "kernel", C_ACCENT);
    y += 44;
    {
        char *nl = strchr(tmp, '\n');
        if (nl) *nl = 0;
        /* clip to width */
        while (text_w(2, tmp) > SCR_W - 80 && strlen(tmp) > 4)
            tmp[strlen(tmp) - 1] = 0;
        text(40, y, 2, tmp, C_DIM);
    }
    y += 40;
    text(40, y, 2, build, C_DIM);
    y += 70;

    text(40, y, 2, "PARTITIONS", C_ACCENT);
    y += 40;
    f = fopen("/proc/partitions", "r");
    if (f) {
        int first = 1;
        while (fgets(line, sizeof(line), f) && y < NAV_Y - 60) {
            if (first) { first = 0; continue; }
            if (!strstr(line, "mmcblk")) continue;
            while (strlen(line) > 1 && (line[strlen(line) - 1] == '\n' || line[strlen(line) - 1] == '\r'))
                line[strlen(line) - 1] = 0;
            text(40, y, 2, line, C_DIM);
            y += 34;
        }
        fclose(f);
    }
}

static void page_apps(void)
{
    char line[256];
    int i, shown, y;

    text(40, 130, 2, "APPS", C_ACCENT);
    snprintf(line, sizeof(line), "%d processes   /proc/*/comm   sorted by name", app_count);
    text(40, 170, 2, line, C_DIM);

    shown = app_count < APP_ROWS ? app_count : APP_ROWS;
    y = 220;
    for (i = 0; i < shown; i++) {
        snprintf(line, sizeof(line), "%5d  %s", apps[i].pid, apps[i].name);
        text(40, y, 2, line, strcmp(apps[i].name, "desk") == 0 ? C_OK : C_TEXT);
        y += 34;
    }
    if (app_count == 0)
        text_c(600, 3, "no processes", C_DIM);

    snprintf(line, sizeof(line), "showing %d of %d   tap row: (no action)", shown, app_count);
    text(40, y + 30, 2, line, C_DIM);
    text(40, y + 70, 2, "source: /proc/<pid>/comm", C_DIM);
}

/* ---------------- input ---------------- */

static int nav_index(int x, int y)
{
    if (y < NAV_Y || y >= SCR_H)
        return -1;
    return x / (SCR_W / PAGE_COUNT);
}

static void on_tap(int x, int y)
{
    int nav = nav_index(x, y);

    fprintf(stderr, "tap x=%d y=%d page=%d nav=%d\n", x, y, page, nav);
    if (nav >= 0) {
        page = nav;
        log_scroll = 0;
        return;
    }
    if (page == PAGE_HOME) {
        if (x >= 40 && x < 520 && y >= 430 && y < 730)
            page = PAGE_LOG;
        else if (x >= 560 && x < 1040 && y >= 430 && y < 730)
            page = PAGE_SYS;
    }
    /* PAGE_APPS rows are informational only: taps do nothing. */
}

static void handle_event(const struct input_event *ev)
{
    if (ev->type == EV_ABS) {
        if (ev->code == ABS_MT_POSITION_X) {
            last_x = ev->value;
            have_touch = 1;
        } else if (ev->code == ABS_MT_POSITION_Y) {
            last_y = ev->value;
            have_touch = 1;
        } else if (ev->code == ABS_MT_TRACKING_ID) {
            if (ev->value >= 0) {
                down = 1;
                gesture_started = 0;
                dragging = 0;
            }
        }
    } else if (ev->type == EV_KEY && ev->code == BTN_TOUCH) {
        if (ev->value) {
            down = 1;
            gesture_started = 0;
            dragging = 0;
        } else if (down) {
            down = 0;
            if (!dragging && have_touch)
                on_tap(last_x, last_y);
            dragging = 0;
            gesture_started = 0;
        }
    } else if (ev->type == EV_SYN && ev->code == SYN_REPORT) {
        touches++;
        if (down && !gesture_started) {
            down_x = last_x;
            down_y = last_y;
            scroll_start = log_scroll;
            gesture_started = 1;
        } else if (down && gesture_started) {
            if (page == PAGE_LOG && abs(last_y - down_y) > 40) {
                int v = scroll_start + (down_y - last_y) / 40;
                if (v < 0)
                    v = 0;
                if (v > log_count - 1)
                    v = log_count - 1;
                log_scroll = v;
                dragging = 1;
            }
        }
    }
}

int main(int argc, char **argv)
{
    int fd, i;
    struct pollfd pfds[2];
    int nfds;
    int one_shot = 0, start_page = PAGE_HOME;
    const char *dump_path = NULL;

    /* test hooks: --once  draw one frame then exit;  --page N  start on page N;
       --dump PATH  write the frame to PATH as raw BGRX (with --once) */
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--once") == 0)
            one_shot = 1;
        else if (strcmp(argv[i], "--page") == 0 && i + 1 < argc)
            start_page = atoi(argv[++i]);
        else if (strcmp(argv[i], "--dump") == 0 && i + 1 < argc)
            dump_path = argv[++i];
    }
    if (start_page < 0 || start_page >= PAGE_COUNT)
        start_page = PAGE_HOME;
    page = start_page;

    setenv("TZ", "CST-8", 1);
    tzset();

    fb_fd = open("/dev/fb0", O_RDWR);
    if (fb_fd < 0) {
        fprintf(stderr, "open /dev/fb0: %s\n", strerror(errno));
        return 1;
    }
    fb = mmap(NULL, FB_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if (fb == MAP_FAILED) {
        fprintf(stderr, "mmap fb: %s\n", strerror(errno));
        return 1;
    }
    buf = malloc((size_t)SCR_PIX * SCR_H * 4);
    if (!buf)
        return 1;
    printf("fb mapped %zu bytes\n", FB_BYTES);

    fd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK);
    if (fd < 0)
        fprintf(stderr, "open event0: %s (no touch)\n", strerror(errno));

    fflush(stdout);
    for (;;) {
        struct input_event evs[64];

        /* collect log first so the page shows fresh data */
        kmsg_poll();
        if (page == PAGE_APPS &&
            (app_scan_time == 0 || time(NULL) - app_scan_time >= 2))
            app_scan();

        fill_rect(0, 0, SCR_W, SCR_H, C_BG);

        draw_top();

        switch (page) {
        case PAGE_LOG:
            page_log();
            break;
        case PAGE_SYS:
            page_sys();
            break;
        case PAGE_APPS:
            page_apps();
            break;
        default:
            page_home();
            break;
        }

        draw_nav();

        /* crosshair */
        if (have_touch && last_x >= 0 && last_y >= 0) {
            hline(0, SCR_W - 1, last_y, C_ACCENT);
            vline(last_x, CONTENT_Y, NAV_Y - 1, C_ACCENT);
            ring(last_x, last_y, 46, C_ACCENT);
            disc(last_x, last_y, 10, down ? C_HOT : C_OK);
        }

        flush_fb();
        if (one_shot) {
            if (dump_path)
                dump_fb(dump_path);
            printf("drawn once, exiting\n");
            return 0;
        }

        nfds = 0;
        if (fd >= 0) {
            pfds[nfds].fd = fd;
            pfds[nfds].events = POLLIN;
            nfds++;
        }
        if (kmsg_fd >= 0) {
            pfds[nfds].fd = kmsg_fd;
            pfds[nfds].events = POLLIN;
            nfds++;
        }
        if (poll(pfds, nfds, 250) > 0) {
            if (fd >= 0 && (pfds[0].revents & POLLIN)) {
                int got = read(fd, evs, sizeof(evs));
                if (got > 0) {
                    int n = got / (int)sizeof(struct input_event);
                    for (i = 0; i < n; i++)
                        handle_event(&evs[i]);
                }
            }
            if (nfds == 2 && (pfds[1].revents & POLLIN))
                kmsg_poll();
        }
    }
}
