\
// D022: minimal fbdev + built-in text renderer for the ABL continuous-splash
// buffer (phys 0x9c000000, 1080x2340, stride 4352, XRGB8888).
//
// ioremap() refuses RAM (arch/arm64/mm/ioremap.c pfn_is_map_memory) and
// memremap() refuses RAM too (kernel/iomem.c:104), so the buffer is accessed
// through the linear map (__va) and the cache is cleaned after each update.
// fbcon does not manage to draw into this framebuffer, so we render text
// ourselves with the kernel VGA 8x16 font and expose /proc/d017fb_draw
// ("echo text > /proc/d017fb_draw" puts it on the phone screen).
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
#include <linux/sysinfo.h>
#include <linux/uaccess.h>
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
#define D023_Y0      0			/* D030: use the whole panel */
#define D022_COLS    (D022_WIDTH / D023_CW)	/* 67 */
#define D022_ROWS    61			/* D031: kernel band (61 rows) */
#define D022_LINES   D022_ROWS		/* ring holds exactly the kernel band */
/* D031: row D022_ROWS is the status line, the remaining rows are the user band */
#define D031_UROWS   ((D022_HEIGHT / D023_CH) - D022_ROWS - 1)	/* 11 */
#define D022_TOTAL_ROWS (D022_HEIGHT / D023_CH)	/* 73: band + status + user band */

static struct fb_info *d022_info;
static int d022_cursor;
static char d022_log[D022_LINES][80];
static DEFINE_MUTEX(d022_lock);

static inline u32 __iomem *d022_base(void)
{
	return (u32 __iomem *)__va(D022_PHYS);
}

static void d022_flush(unsigned int y0, unsigned int y1)
{
	unsigned long start = (unsigned long)d022_base() + (unsigned long)y0 * D022_STRIDE;
	unsigned long end = (unsigned long)d022_base() + (unsigned long)y1 * D022_STRIDE;

	if (end > start)
		dcache_clean_inval_poc(start, end);
}

static void d022_putpix(u32 __iomem *base, int x, int y, u32 color)
{
	if (x < 0 || x >= D022_WIDTH || y < 0 || y >= D022_HEIGHT)
		return;
	writel(color, base + (unsigned long)y * (D022_STRIDE / 4) + x);
}

/* draw one 8x16 glyph scaled by D023_SCALE into the band */
static void d022_glyph(u32 __iomem *base, int col, int row, unsigned char ch,
		       u32 fg, u32 bg)
{
	const unsigned char *glyph;
	int x, y, sx, sy;
	int x0 = col * D023_CW;
	int y0 = D023_Y0 + row * D023_CH;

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

			for (sy = 0; sy < D023_SCALE; sy++)
				for (sx = 0; sx < D023_SCALE; sx++)
					d022_putpix(base, x0 + x * D023_SCALE + sx,
						    y0 + y * D023_SCALE + sy, c);
		}
	}
}

/* paint the whole band black so text never mixes with the ABL logo */
static void d022_band_clear(void)
{
	u32 __iomem *base = d022_base();
	int y, x;

	for (y = 0; y < D022_HEIGHT; y++)
		for (x = 0; x < D022_WIDTH; x++)
			writel(0x00000000, base + (unsigned long)y * (D022_STRIDE / 4) + x);

	d022_flush(0, D022_HEIGHT);
}

static void d022_draw_row_c(int row, const char *text, u32 fg)
{
	u32 __iomem *base = d022_base();
	int col;

	if (row < 0 || row >= D022_TOTAL_ROWS)
		return;

	for (col = 0; col < D022_COLS; col++)
		d022_glyph(base, col, row, (unsigned char)(text && text[col] ? text[col] : ' '),
			   fg, 0x00000000);

	d022_flush(D023_Y0 + row * D023_CH,
		    D023_Y0 + (row + 1) * D023_CH);
}

static void d022_draw_row(int row, const char *text)
{
	d022_draw_row_c(row, text, 0xFFFFFFFF);
}

static void d022_redraw(void)
{
	int i;

	d022_band_clear();

	for (i = 0; i < D022_LINES; i++)
		d022_draw_row(i, d022_log[i]);

	pr_err("d024: flushed %d rows scale=%d band_y0=%d\n", D022_LINES,
	       D023_SCALE, D023_Y0);
}

static u32 d027_fg[D022_LINES];
static u32 d027_next_fg = 0xFFFFFFFF;
/* D028: only messages with printk level <= d028_max_level are drawn (8 = all) */
static int d028_max_level = 4;
/* D029: when set, the panel stops updating so the visible text can be read */
static int d029_paused;

static void d022_add_line(const char *line)
{
	if (d022_cursor >= D022_LINES) {
		memmove(d022_log[0], d022_log[1], (D022_LINES - 1) * sizeof(d022_log[0]));
		memmove(d027_fg, d027_fg + 1, (D022_LINES - 1) * sizeof(d027_fg[0]));
		d022_cursor = D022_LINES - 1;
	}
	strscpy(d022_log[d022_cursor], line, sizeof(d022_log[0]));
	d027_fg[d022_cursor] = d027_next_fg;
	d027_next_fg = 0xFFFFFFFF;
	d022_cursor++;
}

static ssize_t d022_proc_write(struct file *file, const char __user *ubuf,
			       size_t count, loff_t *ppos)
{
	char buf[1024];
	char *p, *nl;
	size_t n = min(count, sizeof(buf) - 1);

	if (copy_from_user(buf, ubuf, n))
		return -EFAULT;
	buf[n] = 0;

	mutex_lock(&d022_lock);
	p = buf;
	while (p && *p) {
		nl = strchr(p, '\n');
		if (nl)
			*nl++ = 0;
		if (*p) {
			d022_add_line(p);
			d022_draw_row(d022_cursor - 1, p);
		}
		p = nl;
	}
	pr_err("d022: proc write %zu bytes, cursor=%d\n", n, d022_cursor);
	mutex_unlock(&d022_lock);
	return count;
}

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
	pr_err("d028: max printk level = %d\n", d028_max_level);
	return count;
}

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
	pr_err("d029: panel %s\n", d029_paused ? "frozen" : "live");
	return count;
}

static const struct proc_ops d029_pause_ops = {
	.proc_write = d029_pause_write,
};

static const struct proc_ops d028_level_ops = {
	.proc_write = d028_level_write,
};

/* ---- D031: bottom band for user-space (hilog) text ---- */
static char d031_u[D031_UROWS][80];
static int d031_upos;
static DEFINE_SPINLOCK(d031_lock);

static void __maybe_unused d031_redraw_locked(void)
{
	int i;

	for (i = 0; i < D031_UROWS; i++)
		d022_draw_row_c(D022_ROWS + 1 + i, d031_u[i], 0xFF80D0FF);
}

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
	/* D034: repaint just this row; the band only shifts when it wraps */
	d022_draw_row_c(D022_ROWS + 1 + d031_upos, d031_u[d031_upos], 0xFF80D0FF);
	d031_upos = (d031_upos + 1) % D031_UROWS;
	spin_unlock_irqrestore(&d031_lock, flags);

	return count;
}

static const struct proc_ops d031_uline_ops = {
	.proc_write = d031_uline_write,
};

static const struct proc_ops d022_proc_ops = {
	.proc_write = d022_proc_write,
};

/* ------------------------------------------------------------------ */
/* D026: draw lock, scroll-aware rendering and a live status bar       */
/* ------------------------------------------------------------------ */
static DEFINE_SPINLOCK(d026_lock);

static void d026_draw_all_locked(void)
{
	int i;

	for (i = 0; i < D022_LINES; i++)
		d022_draw_row_c(i, d022_log[i], d027_fg[i] ? d027_fg[i] : 0xFFFFFFFF);
}

struct d026_status_work {
	struct delayed_work work;
};

static struct d026_status_work d026_sw;

static void d026_status_fn(struct work_struct *work)
{
	struct sysinfo si;
	char line[80];
	unsigned long up = jiffies_64 / HZ;
	u64 freemb, totmb;

	si_meminfo(&si);
	totmb = ((u64)si.totalram * PAGE_SIZE) >> 20;
	freemb = ((u64)si.freeram * PAGE_SIZE) >> 20;

	snprintf(line, sizeof(line), "up %lus  mem %llu/%lluMB  rows %d",
		 up, freemb, totmb, D022_LINES);

	spin_lock_bh(&d026_lock);
	/* D031: kernel band, one status row, then the user band */
	d022_draw_row_c(D022_ROWS, line, 0xFF40FF80);
	spin_unlock_bh(&d026_lock);

	schedule_delayed_work(&d026_sw.work, 5 * HZ);
}

/* ------------------------------------------------------------------ */
/* D025: a minimal printk console that draws straight into the splash  */
/* framebuffer, so kernel messages are visible on the panel without    */
/* fbcon (which never painted into this buffer).                       */
/* ------------------------------------------------------------------ */
static char d025_cur[80];
static int d025_pos;

static u32 d027_pick_colour(const char *s)
{
	/* printk passes "\001<level>" in front of the text */
	int level = -1;
	const char *t = s;

	if ((unsigned char)t[0] == 1 && t[1] >= '0' && t[1] <= '7') {
		level = t[1] - '0';
		t += 2;
	}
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

static void d025_emit_line(const char *text)
{
	int before = d022_cursor;
	const char *body = text;
	int level = -1;

	if ((unsigned char)body[0] == 1 && body[1] >= '0' && body[1] <= '7') {
		level = body[1] - '0';
		body += 2;
	}
	/* D028: drop chatty messages when a filter is set */
	if (level >= 0 && level > d028_max_level)
		return;
	/* D029: freeze the panel on request */
	if (d029_paused)
		return;

	d027_next_fg = d027_pick_colour(text);
	d022_add_line(body);
	if (before >= D022_LINES) {
		/* the ring scrolled: every row moved up by one */
		d026_draw_all_locked();
	} else {
		d022_draw_row_c(d022_cursor - 1, body, d027_next_fg ? d027_next_fg : 0xFFFFFFFF);
	}
}

static void d025_console_write(struct console *co, const char *s, unsigned int count)
{
	unsigned int i;
	unsigned long flags;

	spin_lock_irqsave(&d026_lock, flags);
	for (i = 0; i < count; i++) {
		char c = s[i];

		if (c == '\r')
			continue;
		if (c == '\n' || c == 0) {
			d025_cur[d025_pos] = 0;
			if (d025_pos)
				d025_emit_line(d025_cur);
			d025_pos = 0;
			continue;
		}
		if (d025_pos < (int)sizeof(d025_cur) - 1) {
			d025_cur[d025_pos++] = (c == '\t') ? ' ' : c;
		} else {
			d025_cur[d025_pos] = 0;
			d025_emit_line(d025_cur);
			d025_pos = 0;
		}
	}
	spin_unlock_irqrestore(&d026_lock, flags);
}

static struct console d025_console = {
	.name	= "d025fb",
	.write	= d025_console_write,
	.flags	= CON_PRINTBUFFER | CON_ENABLED,
};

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

static void d022_fillrect(struct fb_info *info, const struct fb_fillrect *rect)
{
	u32 __iomem *base = d022_base();
	u32 color = rect->color;
	unsigned int y, x;

	for (y = 0; y < rect->height; y++)
		for (x = 0; x < rect->width; x++)
			d022_putpix(base, rect->dx + x, rect->dy + y, color);

	d022_flush(rect->dy, rect->dy + rect->height);
}

static void d022_copyarea(struct fb_info *info, const struct fb_copyarea *area)
{
	u32 __iomem *base = d022_base();
	unsigned int y, x;

	for (y = 0; y < area->height; y++)
		for (x = 0; x < area->width; x++)
			d022_putpix(base, area->dx + x, area->dy + y,
				    readl(base + (unsigned long)(area->sy + y) * (D022_STRIDE / 4) +
					  area->sx + x));

	d022_flush(area->dy, area->dy + area->height);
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
	struct proc_dir_entry *pe;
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
	       D022_WIDTH, D022_HEIGHT, D022_STRIDE, (unsigned long)D022_PHYS, info->node);
	pr_err("d022fb: font %dx%d charcount %d\n", font_vga_8x16.width,
	       font_vga_8x16.height, font_vga_8x16.charcount);

	if (!proc_create("d017fb_level", 0200, NULL, &d028_level_ops))
		pr_err("d028: cannot create /proc/d017fb_level\n");
	if (!proc_create("d017fb_pause", 0200, NULL, &d029_pause_ops))
		pr_err("d029: cannot create /proc/d017fb_pause\n");
	if (!proc_create("d017fb_uline", 0200, NULL, &d031_uline_ops))
		pr_err("d031: cannot create /proc/d017fb_uline\n");

	INIT_DELAYED_WORK(&d026_sw.work, d026_status_fn);
	schedule_delayed_work(&d026_sw.work, 3 * HZ);

	register_console(&d025_console);
	pr_err("d025fb: console registered (dmesg on panel)\n");

	/* banner: proves we can render text into the scanned buffer */
	snprintf(line, sizeof(line), "OHOS on violet  kernel %s", UTS_RELEASE);
	d022_add_line(line);
	d022_add_line("ABL splash buffer 0x9c000000 1080x2340 stride 4320");
	d022_add_line("text renderer: kernel VGA 8x16 font, 2x scale (D025)");
	d022_add_line("write text:  echo hello > /proc/d017fb_draw");
	d022_redraw();

	pe = proc_create("d017fb_draw", 0200, NULL, &d022_proc_ops);
	pr_err("d022fb: /proc/d017fb_draw %s\n", pe ? "created" : "FAILED");
	return 0;
}

static void __exit d022fb_exit(void)
{
	remove_proc_entry("d017fb_draw", NULL);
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
MODULE_DESCRIPTION("D022: ABL splash framebuffer + built-in 8x16 text renderer");
