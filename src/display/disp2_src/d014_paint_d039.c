// D035: log panel for the ABL continuous-splash buffer (phys 0x9c000000,
// 1080x2340, stride 4320, XRGB8888) -- reworked so that the printk console
// path never touches pixels.
//
// D034 drew up to 61 rows inside the console write callback with IRQs off
// (2.09M stores + 8.4MB cache clean per line once the ring was full).  That
// storm can starve dwc3 and has been suspected in USB enumeration failures,
// so D035:
//   * keeps a 244-line history ring (text + colour) and only appends there,
//   * renders the visible 61-line window from a delayed workqueue, coalescing
//     bursts (one snapshot + one band repaint per wake, self-limiting),
//   * adds /proc/d017fb_page for scrolling (-N older, +N newer, 0 = live),
//   * extends the status line (uptime, mem, loadavg, procs, host heartbeat),
//   * paints a full red panic screen from the atomic panic notifier (no locks:
//     panic_other_cpus_shutdown() runs before the notifier chain),
//   * turns the band red on oops/panic keywords,
//   * exports /proc/d017fb_hilog (read/write, default "W,E,F") for the feeder
//     script and /proc/d017fb_hb (host heartbeat for the status line).
//
// ioremap()/memremap() refuse this RAM, so the buffer is reached through the
// linear map (__va) and the cache is cleaned after every update.
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/errno.h>
#include <linux/fb.h>
#include <linux/font.h>
#include <linux/io.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/delay.h>
#include <linux/proc_fs.h>
#include <linux/console.h>
#include <linux/mm.h>
#include <linux/workqueue.h>
#include <linux/jiffies.h>
#include <linux/sched.h>
#include <linux/sched/signal.h>
#include <linux/rcupdate.h>
#include <linux/sysinfo.h>
#include <linux/uaccess.h>
#include <linux/notifier.h>
#include <linux/panic_notifier.h>
#include <linux/fs.h>
#include <linux/minmax.h>
#include <generated/utsrelease.h>
#include <asm/cacheflush.h>

#define D022_NAME    "d017fb"
#define D022_PHYS    0x9c000000UL
#define D022_WIDTH   1080
#define D022_HEIGHT  2340
#define D022_STRIDE  4320	/* exactly 1080 px, no padding */
#define D022_BPP     32
#define D022_SIZE    ((unsigned long)D022_STRIDE * D022_HEIGHT)

#define D023_SCALE   2			/* glyph pixel magnification */
#define D023_CW      (8 * D023_SCALE)	/* cell width  = 16 */
#define D023_CH      (16 * D023_SCALE)	/* cell height = 32 */
#define D023_Y0      0			/* use the whole panel */
#define D022_COLS    (D022_WIDTH / D023_CW)	/* 67 */
#define D022_ROWS    61			/* kernel band (61 rows) */
#define D022_LINES   D022_ROWS		/* visible kernel window */
#define D031_UROWS   ((D022_HEIGHT / D023_CH) - D022_ROWS - 1)	/* 11 */
#define D022_TOTAL_ROWS (D022_HEIGHT / D023_CH)	/* 73: band + status + user band */

#define D035_HIST    244		/* history ring (4 pages of 61) */

static struct fb_info *d022_info;

/* ------------------------------------------------------------------ */
/* framebuffer helpers                                                 */
/* ------------------------------------------------------------------ */
static inline u32 *d035_panel(void)
{
	return (u32 *)__va(D022_PHYS);
}

static void d035_flush(unsigned int y0, unsigned int y1)
{
	unsigned long start, end;

	/* keep the stores above ordered before the cache maintenance */
	barrier();
	y0 = clamp_t(unsigned int, y0, 0, D022_HEIGHT);
	y1 = clamp_t(unsigned int, y1, 0, D022_HEIGHT);
	start = (unsigned long)d035_panel() + (unsigned long)y0 * D022_STRIDE;
	end = (unsigned long)d035_panel() + (unsigned long)y1 * D022_STRIDE;
	if (end > start)
		dcache_clean_inval_poc(start, end);
}

static void d035_fill_rows(int r0, int r1, u32 color)
{
	u32 *base = d035_panel();
	int y, x;

	r0 = clamp_t(int, r0, 0, D022_TOTAL_ROWS);
	r1 = clamp_t(int, r1, 0, D022_TOTAL_ROWS);
	for (y = r0 * D023_CH; y < r1 * D023_CH; y++) {
		u32 *line = base + (unsigned long)y * (D022_STRIDE / 4);

		for (x = 0; x < D022_WIDTH; x++)
			line[x] = color;
	}
}

/* draw one 8x16 glyph scaled by D023_SCALE */
static void d035_glyph(int col, int row, unsigned char ch, u32 fg, u32 bg)
{
	const unsigned char *glyph;
	u32 *base = d035_panel();
	unsigned long x0 = (unsigned long)col * D023_CW;
	unsigned long y0 = (unsigned long)(D023_Y0 + row * D023_CH);
	int x, y, sx, sy;

	if (!font_vga_8x16.data)
		return;
	if (ch < font_vga_8x16.charcount)
		glyph = font_vga_8x16.data + (unsigned long)ch * font_vga_8x16.height;
	else
		glyph = font_vga_8x16.data;

	for (y = 0; y < font_vga_8x16.height; y++) {
		unsigned char bits = glyph[y];

		for (x = 0; x < font_vga_8x16.width; x++) {
			u32 c = (bits & (0x80 >> x)) ? fg : bg;

			for (sy = 0; sy < D023_SCALE; sy++) {
				u32 *line = base +
					(y0 + (unsigned long)(y * D023_SCALE + sy)) *
					(D022_STRIDE / 4);

				for (sx = 0; sx < D023_SCALE; sx++)
					line[x0 + x * D023_SCALE + sx] = c;
			}
		}
	}
}

/* draw one text row (67 cells); caller flushes */
static void d035_row(int row, const char *text, u32 fg, u32 bg)
{
	int col;

	if (row < 0 || row >= D022_TOTAL_ROWS)
		return;

	for (col = 0; col < D022_COLS; col++) {
		unsigned char ch = (text && text[col]) ? (unsigned char)text[col] : ' ';

		d035_glyph(col, row, ch, fg, bg);
	}
}

/* ------------------------------------------------------------------ */
/* history ring: appended from console write / proc write only         */
/* ------------------------------------------------------------------ */
static char d035_text[D035_HIST][80];
static u32 d035_fg[D035_HIST];
static unsigned long d035_next;		/* seq of next line to append */
static unsigned long d035_view_top;	/* first visible seq while paging */
static DEFINE_SPINLOCK(d035_data_lock);
static int d035_paging;
static int d035_red;

static DEFINE_MUTEX(d035_draw_lock);

/* what is currently on screen */
static unsigned long d035_drawn_top = ULONG_MAX;
static unsigned long d035_drawn_next = ULONG_MAX;
static int d035_drawn_red = -1;

static char d035_snap_text[D022_LINES][80];
static u32 d035_snap_fg[D022_LINES];

/* D028: only messages with printk level <= d028_max_level are drawn (8 = all) */
static int d028_max_level = 4;
/* D029: when set, the panel stops updating so the visible text can be read;
 * the ring keeps filling, so unpausing shows the latest lines again. */
static int d029_paused;

static struct delayed_work d035_render;
static struct delayed_work d035_status;

/* host heartbeat (written by the hdc feeder script) */
static unsigned long d035_hb_jiffies;

static unsigned long d035_live_top_locked(void)
{
	return (d035_next > D022_LINES) ? d035_next - D022_LINES : 0;
}

static unsigned long d035_oldest_locked(void)
{
	return (d035_next > D035_HIST) ? d035_next - D035_HIST : 0;
}

static void d035_render_fn(struct work_struct *work);

static void d035_kick(void)
{
	if (!delayed_work_pending(&d035_render))
		schedule_delayed_work(&d035_render, msecs_to_jiffies(30));
}

static int d035_is_crash(const char *s)
{
	return strstr(s, "Kernel panic") || strstr(s, "panic - not syncing") ||
	       strstr(s, "BUG:") || strstr(s, "Oops") ||
	       strstr(s, "Unable to handle kernel") ||
	       strstr(s, "Internal error");
}

static void d035_push(const char *text, u32 fg)
{
	unsigned long flags, idx;

	spin_lock_irqsave(&d035_data_lock, flags);
	idx = d035_next % D035_HIST;
	strscpy(d035_text[idx], text, sizeof(d035_text[0]));
	d035_fg[idx] = fg;
	d035_next++;
	if (!d035_paging)
		d035_view_top = d035_live_top_locked();
	if (d035_is_crash(text))
		d035_red = 1;
	spin_unlock_irqrestore(&d035_data_lock, flags);

	d035_kick();
}

static void d035_snapshot_locked(unsigned long *top, unsigned long *next, int *red)
{
	unsigned long n = d035_next;
	unsigned long oldest = d035_oldest_locked();
	unsigned long live = d035_live_top_locked();
	unsigned long t = d035_paging ? d035_view_top : live;
	int i;

	if (t < oldest)
		t = oldest;
	if (t > live)
		t = live;
	*top = t;
	*next = n;
	*red = d035_red;

	for (i = 0; i < D022_LINES; i++) {
		unsigned long seq = t + (unsigned long)i;

		if (seq < n && seq >= oldest) {
			unsigned long idx = seq % D035_HIST;

			memcpy(d035_snap_text[i], d035_text[idx],
			       sizeof(d035_snap_text[0]));
			d035_snap_fg[i] = d035_fg[idx];
		} else {
			memset(d035_snap_text[i], 0, sizeof(d035_snap_text[0]));
			d035_snap_fg[i] = 0xFFFFFFFF;
		}
	}
}

static void d035_render_fn(struct work_struct *work)
{
	unsigned long top, next;
	int red, i, changed;

	/* the whole band repaint is serialised here; console writers never wait */
	mutex_lock(&d035_draw_lock);

	if (d029_paused) {
		mutex_unlock(&d035_draw_lock);
		return;
	}

	spin_lock_irq(&d035_data_lock);
	d035_snapshot_locked(&top, &next, &red);
	spin_unlock_irq(&d035_data_lock);

	changed = (top != d035_drawn_top) || (next != d035_drawn_next) ||
		  (red != d035_drawn_red);
	if (changed) {
		u32 bg = red ? 0xFF400000 : 0x00000000;

		for (i = 0; i < D022_LINES; i++)
			d035_row(i, d035_snap_text[i], d035_snap_fg[i], bg);
		d035_flush(0, D022_LINES * D023_CH);
		d035_drawn_top = top;
		d035_drawn_next = next;
		d035_drawn_red = red;
	}
	mutex_unlock(&d035_draw_lock);

	/* a writer may have raced with the snapshot */
	spin_lock_irq(&d035_data_lock);
	next = d035_next;
	spin_unlock_irq(&d035_data_lock);
	if (!d029_paused && next != d035_drawn_next)
		schedule_delayed_work(&d035_render, msecs_to_jiffies(30));
}

/* ------------------------------------------------------------------ */
/* status line (row 61)                                                */
/* ------------------------------------------------------------------ */
static void d035_status_fn(struct work_struct *work)
{
	struct sysinfo si;
	struct task_struct *p;
	char line[80];
	char pg[24] = "";
	/* D036: jiffies_64 starts at INITIAL_JIFFIES (-300*HZ), so it is a
	 * bogus uptime base; use the boottime clock instead. */
	unsigned long up = (unsigned long)ktime_get_boottime_seconds();
	unsigned long ld;
	u64 freemb, totmb;
	unsigned int ps = 0;
	long hb = -1;
	int n, red;

	si_meminfo(&si);
	totmb = ((u64)si.totalram * PAGE_SIZE) >> 20;
	freemb = ((u64)si.freeram * PAGE_SIZE) >> 20;
	ld = si.loads[0];

	rcu_read_lock();
	for_each_process(p)
		ps++;
	rcu_read_unlock();

	if (d035_hb_jiffies && !time_before(jiffies, d035_hb_jiffies))
		hb = (long)((jiffies - d035_hb_jiffies) / HZ);

	spin_lock_irq(&d035_data_lock);
	red = d035_red;
	if (d035_paging) {
		unsigned long live = d035_live_top_locked();

		if (d035_view_top < live)
			snprintf(pg, sizeof(pg), " pg -%lu", live - d035_view_top);
	}
	spin_unlock_irq(&d035_data_lock);

	n = snprintf(line, sizeof(line),
		     "up %lus mem %llu/%lluM ld %lu.%02lu ps %u",
		     up, freemb, totmb, ld >> 16,
		     ((ld & 0xffff) * 100) >> 16, ps);
	if (n >= (int)sizeof(line))
		n = sizeof(line) - 1;
	n += snprintf(line + n, sizeof(line) - n, hb >= 0 ? " hb %lds" : " hb -", hb);
	if (n >= (int)sizeof(line))
		n = sizeof(line) - 1;
	if (pg[0])
		snprintf(line + n, sizeof(line) - n, "%s", pg);

	if (!red) {
		d035_row(D022_ROWS, line, 0xFF40FF80, 0x00000000);
		d035_flush(D022_ROWS * D023_CH, (D022_ROWS + 1) * D023_CH);
	}

	schedule_delayed_work(&d035_status, 5 * HZ);
}

/* ------------------------------------------------------------------ */
/* user band (rows 62..72), fed by /proc/d017fb_uline                  */
/* ------------------------------------------------------------------ */
static char d031_u[D031_UROWS][80];
static int d031_upos;
static DEFINE_SPINLOCK(d031_lock);

static ssize_t d031_uline_write(struct file *file, const char __user *ubuf,
				size_t count, loff_t *ppos)
{
	char buf[96];
	size_t n;
	unsigned long flags;

	if (count >= sizeof(buf))
		count = sizeof(buf) - 1;
	if (copy_from_user(buf, ubuf, count))
		return -EFAULT;
	buf[count] = 0;
	n = strcspn(buf, "\r\n");
	buf[n] = 0;

	spin_lock_irqsave(&d031_lock, flags);
	memcpy(d031_u[d031_upos], buf, n + 1);
	memset(d031_u[d031_upos] + n, ' ', 79 - n);
	d031_u[d031_upos][79] = 0;
	/* repaint just this row; the band only shifts when it wraps */
	d035_row(D022_ROWS + 1 + d031_upos, d031_u[d031_upos], 0xFF80D0FF, 0);
	d035_flush((D022_ROWS + 1 + d031_upos) * D023_CH,
		   (D022_ROWS + 2 + d031_upos) * D023_CH);
	d031_upos = (d031_upos + 1) % D031_UROWS;
	spin_unlock_irqrestore(&d031_lock, flags);

	return count;
}

/* D039: touch coordinates from the built-in NT36xxx driver, drawn into the
 * user band (rows 62..72) exactly like /proc/d017fb_uline. Called from the
 * touch workqueue at <=10 Hz; one row draw + one band flush per call.
 */
void d014_paint_touch(int x, int y, int down)
{
	char b[64];
	unsigned long flags;
	int n;

	if (x < 0 || x > 9999 || y < 0 || y > 9999)
		return;
	n = scnprintf(b, sizeof(b), "tp %4d,%4d %s", x, y, down ? "DOWN" : "up");
	spin_lock_irqsave(&d031_lock, flags);
	memcpy(d031_u[d031_upos], b, n);
	memset(d031_u[d031_upos] + n, ' ', 79 - n);
	d031_u[d031_upos][79] = 0;
	d035_row(D022_ROWS + 1 + d031_upos, d031_u[d031_upos], 0xFF80D0FF, 0);
	d035_flush((D022_ROWS + 1 + d031_upos) * D023_CH,
		   (D022_ROWS + 2 + d031_upos) * D023_CH);
	d031_upos = (d031_upos + 1) % D031_UROWS;
	spin_unlock_irqrestore(&d031_lock, flags);
}
EXPORT_SYMBOL(d014_paint_touch);

static const struct proc_ops d031_uline_ops = {
	.proc_write = d031_uline_write,
};

/* ------------------------------------------------------------------ */
/* proc knobs                                                          */
/* ------------------------------------------------------------------ */
static ssize_t d022_proc_write(struct file *file, const char __user *ubuf,
			       size_t count, loff_t *ppos)
{
	char buf[1024];
	char *p, *nl;
	size_t n = min(count, sizeof(buf) - 1);

	if (copy_from_user(buf, ubuf, n))
		return -EFAULT;
	buf[n] = 0;

	p = buf;
	while (p && *p) {
		nl = strchr(p, '\n');
		if (nl)
			*nl++ = 0;
		if (*p)
			d035_push(p, 0xFFFFFFFF);
		p = nl;
	}
	return count;
}

static const struct proc_ops d022_proc_ops = {
	.proc_write = d022_proc_write,
};

static ssize_t d028_level_write(struct file *file, const char __user *ubuf,
			       size_t count, loff_t *ppos)
{
	char buf[16];
	int v;

	if (count >= sizeof(buf))
		return -EINVAL;
	if (copy_from_user(buf, ubuf, count))
		return -EFAULT;
	buf[count] = 0;
	if (kstrtoint(buf, 10, &v))
		return -EINVAL;
	if (v < 0)
		v = 0;
	if (v > 8)
		v = 8;
	d028_max_level = v;
	return count;
}

static const struct proc_ops d028_level_ops = {
	.proc_write = d028_level_write,
};

static ssize_t d029_pause_write(struct file *file, const char __user *ubuf,
			      size_t count, loff_t *ppos)
{
	char buf[16];
	int v;

	if (count >= sizeof(buf))
		return -EINVAL;
	if (copy_from_user(buf, ubuf, count))
		return -EFAULT;
	buf[count] = 0;
	if (kstrtoint(buf, 10, &v))
		return -EINVAL;
	d029_paused = v ? 1 : 0;
	if (!d029_paused)
		d035_kick();
	return count;
}

static const struct proc_ops d029_pause_ops = {
	.proc_write = d029_pause_write,
};

static void d035_set_page_locked(int v)
{
	unsigned long oldest = d035_oldest_locked();
	unsigned long live = d035_live_top_locked();
	long top = d035_paging ? (long)d035_view_top : (long)live;

	if (v == 0) {
		d035_paging = 0;
		d035_view_top = live;
		return;
	}
	top += (long)v * D022_LINES;
	if (top > (long)live)
		top = (long)live;
	if (top < (long)oldest)
		top = (long)oldest;
	if (top >= (long)live) {
		d035_paging = 0;
		d035_view_top = live;
	} else {
		d035_paging = 1;
		d035_view_top = (unsigned long)top;
	}
}

static ssize_t d035_page_write(struct file *file, const char __user *ubuf,
			       size_t count, loff_t *ppos)
{
	char buf[16];
	int v;
	unsigned long flags;

	if (count >= sizeof(buf))
		return -EINVAL;
	if (copy_from_user(buf, ubuf, count))
		return -EFAULT;
	buf[count] = 0;
	if (kstrtoint(buf, 10, &v))
		return -EINVAL;

	spin_lock_irqsave(&d035_data_lock, flags);
	d035_set_page_locked(v);
	spin_unlock_irqrestore(&d035_data_lock, flags);
	d035_kick();
	return count;
}

static ssize_t d035_page_read(struct file *file, char __user *ubuf,
			      size_t count, loff_t *ppos)
{
	char buf[64];
	unsigned long flags;
	int n;

	spin_lock_irqsave(&d035_data_lock, flags);
	n = snprintf(buf, sizeof(buf), "%d %lu %lu %lu %lu\n", d035_paging,
		     d035_view_top, d035_live_top_locked(), d035_next,
		     d035_drawn_top);
	spin_unlock_irqrestore(&d035_data_lock, flags);
	return simple_read_from_buffer(ubuf, count, ppos, buf, n);
}

static const struct proc_ops d035_page_ops = {
	.proc_read = d035_page_read,
	.proc_write = d035_page_write,
};

static char d035_hilog[32] = "W,E,F";

static ssize_t d035_hilog_read(struct file *file, char __user *ubuf,
			       size_t count, loff_t *ppos)
{
	return simple_read_from_buffer(ubuf, count, ppos, d035_hilog,
				       strlen(d035_hilog));
}

static ssize_t d035_hilog_write(struct file *file, const char __user *ubuf,
				size_t count, loff_t *ppos)
{
	char buf[32];
	size_t n = min(count, sizeof(buf) - 1);

	if (copy_from_user(buf, ubuf, n))
		return -EFAULT;
	buf[n] = 0;
	buf[strcspn(buf, "\r\n")] = 0;
	if (buf[0])
		strscpy(d035_hilog, buf, sizeof(d035_hilog));
	return count;
}

static const struct proc_ops d035_hilog_ops = {
	.proc_read = d035_hilog_read,
	.proc_write = d035_hilog_write,
};

static ssize_t d035_hb_write(struct file *file, const char __user *ubuf,
			     size_t count, loff_t *ppos)
{
	char buf[8];

	if (count >= sizeof(buf))
		count = sizeof(buf) - 1;
	if (copy_from_user(buf, ubuf, count))
		return -EFAULT;
	d035_hb_jiffies = jiffies;
	return count;
}

static const struct proc_ops d035_hb_ops = {
	.proc_write = d035_hb_write,
};

/* ------------------------------------------------------------------ */
/* D025: minimal printk console (append only; drawing is deferred)     */
/* ------------------------------------------------------------------ */
static char d025_cur[80];
static int d025_pos;

static u32 d035_pick_colour(int level, const char *s)
{
	if (level >= 0 && level <= 3)
		return 0xFFFF5050;	/* err  : red   */
	if (level == 4)
		return 0xFFFFE040;	/* warn : amber */
	if (level == 5 || level == 6)
		return 0xFFE0E0E0;	/* info : grey  */
	if (strstr(s, "ERROR") || strstr(s, "error") || strstr(s, "panic"))
		return 0xFFFF5050;
	if (strstr(s, "WARNING") || strstr(s, "warn"))
		return 0xFFFFE040;
	return 0xFFFFFFFF;
}

static void d035_emit_line(const char *text)
{
	const char *body = text;
	int level = -1;

	if ((unsigned char)body[0] == 1 && body[1] >= '0' && body[1] <= '7') {
		level = body[1] - '0';
		body += 2;
	}
	if (level >= 0 && level > d028_max_level)
		return;

	d035_push(body, d035_pick_colour(level, body));
}

static void d025_console_write(struct console *co, const char *s, unsigned int count)
{
	unsigned int i;

	for (i = 0; i < count; i++) {
		char c = s[i];

		if (c == '\r')
			continue;
		if (c == '\n' || c == 0) {
			d025_cur[d025_pos] = 0;
			if (d025_pos)
				d035_emit_line(d025_cur);
			d025_pos = 0;
			continue;
		}
		if (d025_pos < (int)sizeof(d025_cur) - 1) {
			d025_cur[d025_pos++] = (c == '\t') ? ' ' : c;
		} else {
			d025_cur[d025_pos] = 0;
			d035_emit_line(d025_cur);
			d025_pos = 0;
		}
	}
}

static struct console d025_console = {
	.name	= "d025fb",
	.write	= d025_console_write,
	.flags	= CON_PRINTBUFFER | CON_ENABLED,
};

/* ------------------------------------------------------------------ */
/* panic screen                                                        */
/* ------------------------------------------------------------------ */
static void d035_panic_paint(const char *msg)
{
	char buf[256];
	unsigned long n;
	int row, i, len;

	/* Other CPUs are stopped before the notifier chain runs, so any lock
	 * could already be held by a dead CPU: paint without locking.
	 */
	d035_fill_rows(0, D022_TOTAL_ROWS, 0xFF300000);
	d035_flush(0, D022_HEIGHT);

	d035_row(1, "*** KERNEL PANIC ***", 0xFFFFFFFF, 0xFF300000);

	strscpy(buf, msg ? msg : "panic", sizeof(buf));
	len = strlen(buf);
	row = 3;
	for (i = 0; i < len && row < 8; i += D022_COLS) {
		char chunk[80];
		int clen = min_t(int, D022_COLS, len - i);

		memcpy(chunk, buf + i, clen);
		chunk[clen] = 0;
		d035_row(row++, chunk, 0xFFFFFF00, 0xFF300000);
	}

	d035_row(9, "--- last console lines ---", 0xFFFFFFFF, 0xFF300000);

	n = d035_next;
	row = 10;
	for (i = 0; i < 58 && row < D022_TOTAL_ROWS - 1; i++) {
		unsigned long seq = (n > 58) ? n - 58 + (unsigned long)i : (unsigned long)i;

		if (seq >= n)
			break;
		d035_row(row++, d035_text[seq % D035_HIST], 0xFFFFFFFF, 0xFF300000);
	}

	d035_flush(0, D022_HEIGHT);
}

static int d035_panic_notify(struct notifier_block *nb, unsigned long event,
			     void *data)
{
	d035_panic_paint((const char *)data);
	return NOTIFY_DONE;
}

static struct notifier_block d035_panic_nb = {
	.notifier_call = d035_panic_notify,
};

/* ------------------------------------------------------------------ */
/* framebuffer device                                                  */
/* ------------------------------------------------------------------ */
static const struct fb_fix_screeninfo d022_fix = {
	.id		= D022_NAME,
	.type		= FB_TYPE_PACKED_PIXELS,
	.visual		= FB_VISUAL_TRUECOLOR,
	.xpanstep	= 0,
	.ypanstep	= 0,
	.ywrapstep	= 0,
	.line_length	= D022_STRIDE,
	.accel		= FB_ACCEL_NONE,
};

static const struct fb_var_screeninfo d022_var = {
	.xres		= D022_WIDTH,
	.yres		= D022_HEIGHT,
	.xres_virtual	= D022_STRIDE / 4,
	.yres_virtual	= D022_HEIGHT,
	.bits_per_pixel	= D022_BPP,
	.red		= { .offset = 16, .length = 8 },
	.green		= { .offset = 8,  .length = 8 },
	.blue		= { .offset = 0,  .length = 8 },
	.transp		= { .offset = 24, .length = 8 },
	.activate	= FB_ACTIVATE_NOW,
	.vmode		= FB_VMODE_NONINTERLACED,
};

static int d022_check_var(struct fb_var_screeninfo *var, struct fb_info *info)
{
	return 0;
}

static int d022_set_par(struct fb_info *info)
{
	return 0;
}

static void d022_putpix(u32 *base, int x, int y, u32 color)
{
	if (x < 0 || x >= D022_WIDTH || y < 0 || y >= D022_HEIGHT)
		return;
	base[(unsigned long)y * (D022_STRIDE / 4) + x] = color;
}

static void d022_fillrect(struct fb_info *info, const struct fb_fillrect *rect)
{
	u32 *base = d035_panel();
	unsigned int y, x;

	for (y = 0; y < rect->height; y++)
		for (x = 0; x < rect->width; x++)
			d022_putpix(base, rect->dx + x, rect->dy + y, rect->color);

	d035_flush(rect->dy, rect->dy + rect->height);
}

static void d022_copyarea(struct fb_info *info, const struct fb_copyarea *area)
{
	u32 *base = d035_panel();
	unsigned int y, x;

	for (y = 0; y < area->height; y++)
		for (x = 0; x < area->width; x++)
			d022_putpix(base, area->dx + x, area->dy + y,
				    base[(unsigned long)(area->sy + y) * (D022_STRIDE / 4) +
					 area->sx + x]);

	d035_flush(area->dy, area->dy + area->height);
}

static void d022_imageblit(struct fb_info *info, const struct fb_image *image)
{
	/* fbcon is not used for this framebuffer; keep a stub for completeness */
}

static const struct fb_ops d022_ops = {
	.owner		= THIS_MODULE,
	.fb_fillrect	= d022_fillrect,
	.fb_copyarea	= d022_copyarea,
	.fb_imageblit	= d022_imageblit,
	.fb_check_var	= d022_check_var,
	.fb_set_par	= d022_set_par,
};

static int __init d022fb_init(void)
{
	struct fb_info *info;
	char line[80];
	int ret;

	info = framebuffer_alloc(0, NULL);
	if (!info)
		return -ENOMEM;

	info->screen_base = (void __iomem *)__va(D022_PHYS);
	info->screen_buffer = (char *)info->screen_base;
	info->screen_size = D022_SIZE;
	info->fbops = &d022_ops;
	info->fix = d022_fix;
	info->fix.smem_start = D022_PHYS;
	info->fix.smem_len = D022_SIZE;
	info->var = d022_var;
	info->pseudo_palette = kmalloc(16 * sizeof(u32), GFP_KERNEL);
	if (!info->pseudo_palette) {
		framebuffer_release(info);
		return -ENOMEM;
	}

	ret = register_framebuffer(info);
	if (ret) {
		pr_err("d022fb: register_framebuffer failed %d\n", ret);
		kfree(info->pseudo_palette);
		framebuffer_release(info);
		return ret;
	}
	d022_info = info;
	pr_err("d022fb: registered %dx%d stride %d phys 0x%lx as fb%d\n",
	       D022_WIDTH, D022_HEIGHT, D022_STRIDE, (unsigned long)D022_PHYS,
	       info->node);

	if (!proc_create("d017fb_level", 0200, NULL, &d028_level_ops))
		pr_err("d028: cannot create /proc/d017fb_level\n");
	if (!proc_create("d017fb_pause", 0200, NULL, &d029_pause_ops))
		pr_err("d029: cannot create /proc/d017fb_pause\n");
	if (!proc_create("d017fb_uline", 0200, NULL, &d031_uline_ops))
		pr_err("d031: cannot create /proc/d017fb_uline\n");
	if (!proc_create("d017fb_draw", 0200, NULL, &d022_proc_ops))
		pr_err("d022: cannot create /proc/d017fb_draw\n");
	if (!proc_create("d017fb_page", 0600, NULL, &d035_page_ops))
		pr_err("d035: cannot create /proc/d017fb_page\n");
	if (!proc_create("d017fb_hilog", 0600, NULL, &d035_hilog_ops))
		pr_err("d035: cannot create /proc/d017fb_hilog\n");
	if (!proc_create("d017fb_hb", 0200, NULL, &d035_hb_ops))
		pr_err("d035: cannot create /proc/d017fb_hb\n");

	INIT_DELAYED_WORK(&d035_render, d035_render_fn);
	INIT_DELAYED_WORK(&d035_status, d035_status_fn);
	atomic_notifier_chain_register(&panic_notifier_list, &d035_panic_nb);
	schedule_delayed_work(&d035_status, 3 * HZ);

	register_console(&d025_console);
	pr_err("d025fb: console registered (deferred render, D035)\n");

	/* banner: proves we can render text into the scanned buffer */
	snprintf(line, sizeof(line), "OHOS on violet  kernel %s  D035", UTS_RELEASE);
	d035_push(line, 0xFFFFFFFF);
	d035_push("ABL splash buffer 0x9c000000 1080x2340 stride 4320", 0xFFFFFFFF);
	d035_push("history 244 lines; page: echo -1 > /proc/d017fb_page", 0xFFE0E0E0);
	d035_push("write text: echo hello > /proc/d017fb_draw", 0xFFE0E0E0);
	d035_kick();
	return 0;
}

static void __exit d022fb_exit(void)
{
	remove_proc_entry("d017fb_draw", NULL);
	remove_proc_entry("d017fb_level", NULL);
	remove_proc_entry("d017fb_pause", NULL);
	remove_proc_entry("d017fb_uline", NULL);
	remove_proc_entry("d017fb_page", NULL);
	remove_proc_entry("d017fb_hilog", NULL);
	remove_proc_entry("d017fb_hb", NULL);
	atomic_notifier_chain_unregister(&panic_notifier_list, &d035_panic_nb);
	cancel_delayed_work_sync(&d035_render);
	cancel_delayed_work_sync(&d035_status);
	if (!d022_info)
		return;
	unregister_framebuffer(d022_info);
	kfree(d022_info->pseudo_palette);
	framebuffer_release(d022_info);
	d022_info = NULL;
}

module_init(d022fb_init);
module_exit(d022fb_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("D035: ABL splash framebuffer + deferred-render log panel");
