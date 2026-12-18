/*
 * kgsl_burn - GPU load generator for the ported kgsl driver (userspace).
 *
 * Purpose: produce *sustained* GPU work (large CP_NOP runs followed by a
 * CP_MEM_WRITE verification) so kgsl active-window statistics show a high
 * busy percentage and devfreq governors (simple_ondemand) can ramp the GPU
 * frequency.  The tiny IB used by kgsl_selftest / gputest is too short to
 * register as busy.
 *
 * Usage:
 *   kgsl_burn [-n NOP_DWORDS] [-t SECONDS] [-w] [-q] [-d DEV]
 *     -n  NOP payload dwords per IB (default 32768; IB dwords = n + 6)
 *     -t  Seconds to keep submitting (default 3)
 *     -w  Warmup only: one submit, report GPU time, exit
 *     -q  Quiet (no per-submit lines)
 *     -d  Device node (default /dev/kgsl-3d0)
 *
 * Exit: 0 ok, 1 usage/device error, 3 GPU/IB failure.
 *
 * Build (WSL cross):
 *   aarch64-linux-gnu-gcc -static -O2 -Wall -o kgsl_burn kgsl_burn.c
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

#define KGSL_IOC_TYPE 0x09

struct kgsl_gpumem_alloc_id {
	unsigned int id;
	unsigned int flags;
	size_t size;
	size_t mmapsize;
	unsigned long gpuaddr;
	unsigned long __pad[2];
};

struct kgsl_gpumem_free_id {
	unsigned int id;
	unsigned int __pad;
};

struct kgsl_gpumem_sync_cache {
	unsigned long gpuaddr;
	unsigned int id;
	unsigned int op;
	size_t offset;
	size_t length;
};

struct kgsl_drawctxt_create {
	unsigned int flags;
	unsigned int drawctxt_id;
};

struct kgsl_drawctxt_destroy {
	unsigned int drawctxt_id;
};

struct kgsl_cmdstream_readtimestamp_ctxtid {
	unsigned int context_id;
	unsigned int type;
	unsigned int timestamp;
};

struct kgsl_command_object {
	uint64_t offset;
	uint64_t gpuaddr;
	uint64_t size;
	unsigned int flags;
	unsigned int id;
};

struct kgsl_gpu_command {
	uint64_t flags;
	uint64_t cmdlist;
	unsigned int cmdsize;
	unsigned int numcmds;
	uint64_t objlist;
	unsigned int objsize;
	unsigned int numobjs;
	uint64_t synclist;
	unsigned int syncsize;
	unsigned int numsyncs;
	unsigned int context_id;
	unsigned int timestamp;
};

#define IOCTL_KGSL_GPUMEM_ALLOC_ID          _IOWR(KGSL_IOC_TYPE, 0x34, struct kgsl_gpumem_alloc_id)
#define IOCTL_KGSL_GPUMEM_FREE_ID           _IOWR(KGSL_IOC_TYPE, 0x35, struct kgsl_gpumem_free_id)
#define IOCTL_KGSL_GPUMEM_SYNC_CACHE        _IOW(KGSL_IOC_TYPE, 0x37, struct kgsl_gpumem_sync_cache)
#define IOCTL_KGSL_DRAWCTXT_CREATE          _IOWR(KGSL_IOC_TYPE, 0x13, struct kgsl_drawctxt_create)
#define IOCTL_KGSL_DRAWCTXT_DESTROY         _IOW(KGSL_IOC_TYPE, 0x14, struct kgsl_drawctxt_destroy)
#define IOCTL_KGSL_CMDSTREAM_READTIMESTAMP_CTXTID \
	_IOWR(KGSL_IOC_TYPE, 0x16, struct kgsl_cmdstream_readtimestamp_ctxtid)
#define IOCTL_KGSL_GPU_COMMAND              _IOWR(KGSL_IOC_TYPE, 0x4A, struct kgsl_gpu_command)

#define KGSL_TIMESTAMP_RETIRED 0x00000002
#define KGSL_GPUMEM_CACHE_CLEAN (1u << 0)
#define KGSL_GPUMEM_CACHE_INV  (1u << 1)

#define PAGE_SZ 4096
#define ALLOC_SIZE (2 * 1024 * 1024)
#define OUT_OFF (1024 * 1024)

static long long now_us(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long)ts.tv_sec * 1000000LL + ts.tv_nsec / 1000;
}

static unsigned int odd_parity(unsigned int v)
{
	v ^= v >> 16;
	v ^= v >> 8;
	v ^= v >> 4;
	v &= 0xfu;
	/* pm4 odd parity: the returned bit makes (value + bit) have odd popcount */
	return ((0x6996u >> v) & 1u) ^ 1u;
}

/* type-7 packet header: 7<<28 | cnt | parity(cnt)<<15 | opcode<<16 | parity(opcode)<<23 */
static unsigned int type7(unsigned int opcode, unsigned int cnt)
{
	cnt &= 0x3fffu;
	return (7u << 28) | cnt | (odd_parity(cnt) << 15) |
	       ((opcode & 0x7fu) << 16) | (odd_parity(opcode & 0x7fu) << 23);
}

static int fail(const char *what, int ret)
{
	printf("FAIL %s ret=%d errno=%d (%s)\n", what, ret, errno, strerror(errno));
	return 1;
}

static void show_busy(void)
{
	FILE *f;
	char buf[64];
	unsigned long mhz = 0, busy = 0;

	f = fopen("/sys/class/kgsl/kgsl-3d0/clock_mhz", "r");
	if (f) {
		if (fgets(buf, sizeof(buf), f))
			mhz = strtoul(buf, NULL, 10);
		fclose(f);
	}
	f = fopen("/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage", "r");
	if (f) {
		if (fgets(buf, sizeof(buf), f))
			busy = strtoul(buf, NULL, 10);
		fclose(f);
	}
	printf("BUSY mhz=%lu busy=%lu%%\n", mhz, busy);
	fflush(stdout);
}

static int wait_retired(int fd, unsigned int ctxt_id, unsigned int ts, int timeout_us)
{
	struct kgsl_cmdstream_readtimestamp_ctxtid rts;
	long long t0 = now_us();

	memset(&rts, 0, sizeof(rts));
	rts.context_id = ctxt_id;
	rts.type = KGSL_TIMESTAMP_RETIRED;
	for (;;) {
		if (!ioctl(fd, IOCTL_KGSL_CMDSTREAM_READTIMESTAMP_CTXTID, &rts) &&
		    rts.timestamp >= ts)
			return (int)(now_us() - t0);
		if (now_us() - t0 > timeout_us) {
			printf("FAIL retire timeout want=%u got=%u\n", ts, rts.timestamp);
			return -1;
		}
		usleep(10);
	}
}

int main(int argc, char **argv)
{
	const char *dev = "/dev/kgsl-3d0";
	int fd, ret, opt, i, bad = 0, ok = 0, quiet = 0, warmup = 0, seconds = 3;
	unsigned int nop_dwords = 32768;
	struct kgsl_gpumem_alloc_id alloc;
	struct kgsl_drawctxt_create ctxt;
	struct kgsl_command_object cmd, obj;
	struct kgsl_gpu_command gc;
	struct kgsl_gpumem_sync_cache sc;
	uint32_t *ib;
	unsigned long lo, hi;
	unsigned int ib_dwords, val = 0x5a5a0001u;
	long long t0, t1;

	while ((opt = getopt(argc, argv, "n:t:wqd:h")) != -1) {
		switch (opt) {
		case 'n':
			nop_dwords = (unsigned int)strtoul(optarg, NULL, 0);
			break;
		case 't':
			seconds = atoi(optarg);
			break;
		case 'w':
			warmup = 1;
			break;
		case 'q':
			quiet = 1;
			break;
		case 'd':
			dev = optarg;
			break;
		default:
			printf("usage: kgsl_burn [-n NOP_DWORDS] [-t SECONDS] [-w] [-q] [-d DEV]\n");
			return 1;
		}
	}
	if (nop_dwords < 8)
		nop_dwords = 8;
	if (nop_dwords > 65000)
		nop_dwords = 65000;

	fd = open(dev, O_RDWR);
	if (fd < 0)
		return fail("open", -1);

	memset(&alloc, 0, sizeof(alloc));
	alloc.size = ALLOC_SIZE;
	alloc.flags = 0;
	ret = ioctl(fd, IOCTL_KGSL_GPUMEM_ALLOC_ID, &alloc);
	if (ret)
		return fail("GPUMEM_ALLOC_ID", ret);

	ib = mmap(NULL, alloc.mmapsize, PROT_READ | PROT_WRITE, MAP_SHARED,
		  fd, (off_t)alloc.id * PAGE_SZ);
	if (ib == MAP_FAILED)
		return fail("mmap", -1);

	memset(&ctxt, 0, sizeof(ctxt));
	ctxt.flags = 0x10 | 0x02 | 0x40;
	ret = ioctl(fd, IOCTL_KGSL_DRAWCTXT_CREATE, &ctxt);
	if (ret)
		return fail("DRAWCTXT_CREATE", ret);

	lo = (alloc.gpuaddr + OUT_OFF) & 0xffffffffULL;
	hi = ((uint64_t)alloc.gpuaddr + OUT_OFF) >> 32;

	/* IB: [CP_NOP hdr + payload][CP_MEM_WRITE hdr, lo, hi, val][CP_WAIT_MEM_WRITES cnt=0] */
	/* CP_NOP count field is 14 bits: chain packets of at most 16383 dwords. */
	{
		unsigned int pos = 0, remain = nop_dwords;

		while (remain) {
			unsigned int chunk = remain > 16383 ? 16383 : remain;

			ib[pos++] = type7(0x10, chunk);
			for (i = 0; i < (int)chunk; i++)
				ib[pos++] = 0;
			remain -= chunk;
		}
		ib[pos++] = type7(0x3d, 3);
		ib[pos++] = (uint32_t)lo;
		ib[pos++] = (uint32_t)hi;
		ib[pos++] = val;
		ib[pos++] = type7(0x12, 0);
		ib_dwords = pos;
	}

	memset(&cmd, 0, sizeof(cmd));
	cmd.flags = 0x1;	/* CMDLIST_IB */
	cmd.id = alloc.id;
	cmd.offset = 0;
	cmd.size = (uint64_t)ib_dwords * 4;
	cmd.gpuaddr = alloc.gpuaddr;

	memset(&obj, 0, sizeof(obj));
	obj.flags = 0x8;
	obj.id = alloc.id;
	obj.offset = OUT_OFF;
	obj.size = 4;

	memset(&gc, 0, sizeof(gc));
	gc.cmdlist = (uint64_t)(uintptr_t)&cmd;
	gc.cmdsize = sizeof(cmd);
	gc.numcmds = 1;
	gc.objlist = (uint64_t)(uintptr_t)&obj;
	gc.objsize = sizeof(obj);
	gc.numobjs = 1;
	gc.context_id = ctxt.drawctxt_id;

	printf("kgsl_burn: ib_dwords=%u (%.1f KB) seconds=%d\n",
	       ib_dwords, ib_dwords * 4.0 / 1024.0, seconds);
	fflush(stdout);

	if (warmup) {
		memset(&sc, 0, sizeof(sc));
		sc.id = alloc.id;
		sc.op = KGSL_GPUMEM_CACHE_CLEAN;
		sc.offset = 0;
		sc.length = ib_dwords * 4;
		ioctl(fd, IOCTL_KGSL_GPUMEM_SYNC_CACHE, &sc);
		if (ioctl(fd, IOCTL_KGSL_GPU_COMMAND, &gc)) {
			printf("FAIL warmup submit errno=%d\n", errno);
			return 3;
		}
		i = wait_retired(fd, ctxt.drawctxt_id, gc.timestamp, 2000000);
		printf("warmup gpu_us=%d ts=%u\n", i, gc.timestamp);
		show_busy();
		close(fd);
		return i < 0 ? 3 : 0;
	}

	t0 = now_us();
	while (now_us() - t0 < (long long)seconds * 1000000LL) {
		int gpu_us;
		struct kgsl_cmdstream_readtimestamp_ctxtid rts = {
			.context_id = ctxt.drawctxt_id,
			.type = KGSL_TIMESTAMP_RETIRED,
		};

		*(volatile uint32_t *)((char *)ib + OUT_OFF) = 0xaaaaaaaa;
		__sync_synchronize();
		memset(&sc, 0, sizeof(sc));
		sc.id = alloc.id;
		sc.op = KGSL_GPUMEM_CACHE_CLEAN;
		sc.offset = 0;
		sc.length = ib_dwords * 4;
		ioctl(fd, IOCTL_KGSL_GPUMEM_SYNC_CACHE, &sc);

		if (ioctl(fd, IOCTL_KGSL_GPU_COMMAND, &gc)) {
			printf("FAIL submit errno=%d (%s)\n", errno, strerror(errno));
			bad++;
			break;
		}
		gpu_us = wait_retired(fd, ctxt.drawctxt_id, gc.timestamp, 2000000);
		if (gpu_us < 0) {
			bad++;
			break;
		}

		memset(&sc, 0, sizeof(sc));
		sc.id = alloc.id;
		sc.op = KGSL_GPUMEM_CACHE_INV;
		sc.offset = OUT_OFF;
		sc.length = 4;
		ioctl(fd, IOCTL_KGSL_GPUMEM_SYNC_CACHE, &sc);
		__sync_synchronize();
		if (*(volatile uint32_t *)((char *)ib + OUT_OFF) != val) {
			printf("FAIL verify got=0x%08x want=0x%08x\n",
			       *(volatile uint32_t *)((char *)ib + OUT_OFF), val);
			bad++;
			break;
		}
		ok++;
		if (!quiet && (ok % 50) == 1) {
			printf("submit %u gpu_us=%d elapsed_ms=%lld\n", ok, gpu_us,
			       (now_us() - t0) / 1000);
			fflush(stdout);
		}
	}
	t1 = now_us();
	show_busy();
	printf("{\"result\":\"%s\",\"ok\":%u,\"bad\":%d,\"elapsed_ms\":%lld}\n",
	       bad ? "fail" : "pass", ok, bad, (t1 - t0) / 1000);

	{
		struct kgsl_drawctxt_destroy dd = { .drawctxt_id = ctxt.drawctxt_id };

		ioctl(fd, IOCTL_KGSL_DRAWCTXT_DESTROY, &dd);
	}
	{
		struct kgsl_gpumem_free_id fr = { .id = alloc.id };

		ioctl(fd, IOCTL_KGSL_GPUMEM_FREE_ID, &fr);
	}
	munmap(ib, alloc.mmapsize);
	close(fd);
	return bad ? 3 : 0;
}
