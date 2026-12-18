/*
 * kgsl_selftest - userspace smoke test for the ported kgsl driver.
 *
 * Flow: open /dev/kgsl-3d0 -> allocate a 4K write-combine GPU buffer ->
 * mmap it -> build a tiny CP IB (NOP / CP_MEM_WRITE / CP_WAIT_MEM_WRITES) ->
 * create a draw context -> submit via IOCTL_KGSL_GPU_COMMAND -> wait for the
 * retired timestamp -> verify the CP wrote the expected value into the
 * buffer.  Iterations rotate through three known-good packet variants
 * (A/C/E) that document the CP encoding rules for this chip.
 *
 * Modes:
 *   -q            quick: one submit in one session (default)
 *   -n <N>        N submits inside a single open/close session
 *   -c <N>        N open/close cycles, one submit per cycle
 *                 (exercises the close/open path of the driver)
 *   -j            machine readable JSON summary on the last line
 *   -d <path>     device node (default /dev/kgsl-3d0)
 *   -h            help
 *
 * Exit codes:
 *   0  pass
 *   1  usage error
 *   3  test failure
 *
 * Build:
 *   aarch64-linux-gnu-gcc -static -O2 -o kgsl_selftest kgsl_selftest.c
 *
 * Notes:
 *   - needs the kgsl_port module loaded and read/write access to the node
 *     (current OHOS build creates it as 0600 root:root; run as root, or
 *     chmod 0666 while testing, SELinux is permissive on this device).
 *   - this validates the *kernel* submission path only; it does not need
 *     (and does not use) a GLES/Vulkan driver.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

/* ---- kgsl uapi (subset needed by this test) ---------------------------- */

#define KGSL_IOC_TYPE 0x09

struct kgsl_gpumem_alloc_id {
	unsigned int id;
	unsigned int flags;
	size_t size;
	size_t mmapsize;
	unsigned long gpuaddr;
	unsigned long __pad[2];
};
#define IOCTL_KGSL_GPUMEM_ALLOC_ID \
	_IOWR(KGSL_IOC_TYPE, 0x34, struct kgsl_gpumem_alloc_id)

struct kgsl_gpumem_free_id {
	unsigned int id;
	unsigned int __pad;
};
#define IOCTL_KGSL_GPUMEM_FREE_ID \
	_IOWR(KGSL_IOC_TYPE, 0x35, struct kgsl_gpumem_free_id)

struct kgsl_gpumem_sync_cache {
	unsigned long gpuaddr;
	unsigned int id;
	unsigned int op;
	size_t offset;
	size_t length;
};
#define IOCTL_KGSL_GPUMEM_SYNC_CACHE \
	_IOW(KGSL_IOC_TYPE, 0x37, struct kgsl_gpumem_sync_cache)
#define KGSL_GPUMEM_CACHE_CLEAN (1u << 0)
#define KGSL_GPUMEM_CACHE_INV   (1u << 1)

struct kgsl_drawctxt_create {
	unsigned int flags;
	unsigned int drawctxt_id;
};
#define IOCTL_KGSL_DRAWCTXT_CREATE \
	_IOWR(KGSL_IOC_TYPE, 0x13, struct kgsl_drawctxt_create)

struct kgsl_drawctxt_destroy {
	unsigned int drawctxt_id;
};
#define IOCTL_KGSL_DRAWCTXT_DESTROY \
	_IOW(KGSL_IOC_TYPE, 0x14, struct kgsl_drawctxt_destroy)

struct kgsl_cmdstream_readtimestamp_ctxtid {
	unsigned int context_id;
	unsigned int type;
	unsigned int timestamp;
};
#define IOCTL_KGSL_CMDSTREAM_READTIMESTAMP_CTXTID \
	_IOWR(KGSL_IOC_TYPE, 0x16, struct kgsl_cmdstream_readtimestamp_ctxtid)
#define KGSL_TIMESTAMP_RETIRED 0x00000002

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
#define IOCTL_KGSL_GPU_COMMAND \
	_IOWR(KGSL_IOC_TYPE, 0x4A, struct kgsl_gpu_command)

/* ---- test ------------------------------------------------------------- */

#define PAGE_SIZE_ 4096
#define ALLOC_SIZE 4096
#define OUT_OFF 2048
#define VAL 0x5a5a0001u

static const char *dev_path = "/dev/kgsl-3d0";
static int json_out;

static void print_device(void)
{
	char buf[128] = {0};
	int fd = open("/sys/class/kgsl/kgsl-3d0/gpu_model", O_RDONLY);
	int n;

	if (fd < 0)
		return;
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n <= 0)
		return;
	if (buf[n - 1] == '\n')
		buf[n - 1] = 0;
	printf("gpu_model: %s\n", buf);
}

static int fail(const char *what)
{
	printf("FAIL %s errno=%d (%s)\n", what, errno, strerror(errno));
	return 3;
}

static int session(int loops, int verbose)
{
	struct kgsl_gpumem_alloc_id alloc;
	struct kgsl_drawctxt_create ctxt;
	struct kgsl_command_object cmd, obj;
	struct kgsl_gpu_command gc;
	uint32_t *base;
	uint64_t out_gpu, lo, hi;
	int fd, i;

	fd = open(dev_path, O_RDWR);
	if (fd < 0)
		return fail("open");

	memset(&alloc, 0, sizeof(alloc));
	alloc.size = ALLOC_SIZE;
	if (ioctl(fd, IOCTL_KGSL_GPUMEM_ALLOC_ID, &alloc)) {
		close(fd);
		return fail("GPUMEM_ALLOC_ID");
	}

	base = mmap(NULL, alloc.mmapsize, PROT_READ | PROT_WRITE, MAP_SHARED,
		    fd, (off_t)alloc.id * PAGE_SIZE_);
	if (base == MAP_FAILED) {
		close(fd);
		return fail("mmap");
	}

	out_gpu = (uint64_t)alloc.gpuaddr + OUT_OFF;
	lo = out_gpu & 0xffffffffULL;
	hi = out_gpu >> 32;

	memset(&ctxt, 0, sizeof(ctxt));
	ctxt.flags = 0x10 | 0x02 | 0x40;
	if (ioctl(fd, IOCTL_KGSL_DRAWCTXT_CREATE, &ctxt)) {
		munmap(base, alloc.mmapsize);
		close(fd);
		return fail("DRAWCTXT_CREATE");
	}

	memset(&cmd, 0, sizeof(cmd));
	cmd.flags = 0x1;		/* CMDLIST_IB */
	cmd.id = alloc.id;
	cmd.size = 4 * 4;
	memset(&obj, 0, sizeof(obj));
	obj.flags = 0x8;		/* MEMOBJ */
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

	for (i = 0; i < loops; i++) {
		unsigned int val = VAL + i;
		struct kgsl_gpumem_sync_cache sc;
		struct kgsl_cmdstream_readtimestamp_ctxtid rts;
		int tries;

		switch (i % 3) {
		case 0:	/* A: CP_MEM_WRITE only (4 dwords) */
			base[0] = 0x703d8003;
			base[1] = (uint32_t)lo;
			base[2] = (uint32_t)hi;
			base[3] = val;
			cmd.size = 4 * 4;
			break;
		case 1:	/* C: NOP + CP_MEM_WRITE (6 dwords, size must match) */
			base[0] = 0x70100001;
			base[1] = 0;
			base[2] = 0x703d8003;
			base[3] = (uint32_t)lo;
			base[4] = (uint32_t)hi;
			base[5] = val;
			cmd.size = 6 * 4;
			break;
		default:	/* E: NOP + CP_MEM_WRITE + CP_WAIT_MEM_WRITES(cnt=0) */
			base[0] = 0x70100001;
			base[1] = 0;
			base[2] = 0x703d8003;
			base[3] = (uint32_t)lo;
			base[4] = (uint32_t)hi;
			base[5] = val;
			base[6] = 0x70928000;
			cmd.size = 7 * 4;
			break;
		}
		cmd.gpuaddr = (uint64_t)alloc.gpuaddr;
		*(volatile uint32_t *)((char *)base + OUT_OFF) = 0xaaaaaaaa;
		__sync_synchronize();

		memset(&sc, 0, sizeof(sc));
		sc.id = alloc.id;
		sc.op = KGSL_GPUMEM_CACHE_CLEAN;
		sc.offset = 0;
		sc.length = ALLOC_SIZE;
		if (ioctl(fd, IOCTL_KGSL_GPUMEM_SYNC_CACHE, &sc)) {
			printf("iter %d: cache clean failed\n", i);
			goto out_fail;
		}

		gc.timestamp = 0;
		if (ioctl(fd, IOCTL_KGSL_GPU_COMMAND, &gc)) {
			printf("iter %d: submit failed\n", i);
			goto out_fail;
		}

		for (tries = 0; tries < 2000; tries++) {
			memset(&rts, 0, sizeof(rts));
			rts.context_id = ctxt.drawctxt_id;
			rts.type = KGSL_TIMESTAMP_RETIRED;
			if (ioctl(fd, IOCTL_KGSL_CMDSTREAM_READTIMESTAMP_CTXTID,
				  &rts)) {
				printf("iter %d: readtimestamp failed\n", i);
				goto out_fail;
			}
			if (rts.timestamp >= gc.timestamp)
				break;
			usleep(1000);
		}
		if (rts.timestamp < gc.timestamp) {
			printf("iter %d: retired timeout want=%u got=%u\n",
			       i, gc.timestamp, rts.timestamp);
			goto out_fail;
		}

		memset(&sc, 0, sizeof(sc));
		sc.id = alloc.id;
		sc.op = KGSL_GPUMEM_CACHE_INV;
		sc.offset = OUT_OFF;
		sc.length = 4;
		if (ioctl(fd, IOCTL_KGSL_GPUMEM_SYNC_CACHE, &sc)) {
			printf("iter %d: cache inv failed\n", i);
			goto out_fail;
		}
		__sync_synchronize();
		if (*(volatile uint32_t *)((char *)base + OUT_OFF) != val) {
			printf("iter %d: mem=0x%08x expect=0x%08x\n", i,
			       *(volatile uint32_t *)((char *)base + OUT_OFF),
			       val);
			goto out_fail;
		}
		if (verbose)
			printf("iter %d variant %c ok val=0x%08x\n", i,
			       "ACE"[i % 3], val);
	}

	{
		struct kgsl_drawctxt_destroy dd;

		memset(&dd, 0, sizeof(dd));
		dd.drawctxt_id = ctxt.drawctxt_id;
		ioctl(fd, IOCTL_KGSL_DRAWCTXT_DESTROY, &dd);
	}
	{
		struct kgsl_gpumem_free_id fr;

		memset(&fr, 0, sizeof(fr));
		fr.id = alloc.id;
		ioctl(fd, IOCTL_KGSL_GPUMEM_FREE_ID, &fr);
	}
	munmap(base, alloc.mmapsize);
	close(fd);
	return 0;

out_fail:
	munmap(base, alloc.mmapsize);
	close(fd);
	return 3;
}

static void usage(void)
{
	printf("usage: kgsl_selftest [-q] [-n N] [-c N] [-j] [-d /dev/kgsl-3d0]\n"
	       "  -q      quick: one submit (default)\n"
	       "  -n N    N submits in one session\n"
	       "  -c N    N open/close cycles (1 submit each)\n"
	       "  -j      JSON summary line\n"
	       "  -d DEV  device node path\n");
}

int main(int argc, char **argv)
{
	int loop_mode = 0, loops = 1, cycles = 0, verbose = 1, i, ret;
	int ok = 0, bad = 0;

	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
			usage();
			return 0;
		} else if (!strcmp(argv[i], "-q")) {
			loops = 1;
			cycles = 0;
		} else if (!strcmp(argv[i], "-n") && i + 1 < argc) {
			loops = atoi(argv[++i]);
			cycles = 0;
			loop_mode = 1;
		} else if (!strcmp(argv[i], "-c") && i + 1 < argc) {
			cycles = atoi(argv[++i]);
			loop_mode = 1;
		} else if (!strcmp(argv[i], "-j")) {
			json_out = 1;
			verbose = 0;
		} else if (!strcmp(argv[i], "-d") && i + 1 < argc) {
			dev_path = argv[++i];
		} else {
			usage();
			return 1;
		}
	}

	if (loops <= 0)
		loops = 1;
	if (cycles < 0)
		cycles = 0;
	if (loop_mode)
		print_device();

	if (cycles > 0) {
		for (i = 0; i < cycles; i++) {
			ret = session(1, 0);
			if (ret) {
				bad++;
				printf("cycle %d failed\n", i);
				break;
			}
			ok++;
		}
	} else {
		ret = session(loops, verbose);
		if (ret)
			bad = loops;
		else
			ok = loops;
	}

	if (json_out)
		printf("{\"result\":\"%s\",\"ok\":%d,\"bad\":%d}\n",
		       bad ? "fail" : "pass", ok, bad);
	else
		printf("RESULT: %s ok=%d bad=%d\n", bad ? "FAIL" : "PASS",
		       ok, bad);
	return bad ? 3 : 0;
}
