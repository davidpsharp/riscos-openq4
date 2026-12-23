/* RISC OS port, copyright David Sharp 2026.
   libbench: times the C library calls openQ4's level loading leans on, to compare two UnixLib
   versions (built once with each toolchain, run on the same machine).
   Usage: libbench [file to read [mwc [swi]]]   (a big file, e.g. a pak; reads are skipped without one) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>
#include <kernel.h>
extern int pthread_attr_setmwc_np(pthread_attr_t *, int) __attribute__((weak));

static double now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec * 1e-9;
}

static unsigned rnd = 12345;
static unsigned next(void) { rnd = rnd * 1103515245u + 12345u; return rnd >> 8; }

static void *ptrs[4096];
static char buf[65536], buf2[65536];

static void report(const char *what, double t, long n)
{
	printf("%-36s %8.1f ms  %7.1f ns each\n", what, t * 1e3, t * 1e9 / n);
	fflush(stdout);
}

static int worker_swi;	/* the worker makes a SWI (forwarded to core 0 under MWC) each wake */
static void *idle_thread(void *arg)
{
	(void)arg;
	for (;;) {
		struct timespec t = { 0, 4000000 };
		nanosleep(&t, NULL);
		if (worker_swi) {
			char v[16];
			_kernel_swi_regs r;
			r.r[0] = (int)"Sys$Year"; r.r[1] = (int)v; r.r[2] = sizeof v; r.r[3] = 0; r.r[4] = 0;
			_kernel_swi(0x23 /* OS_ReadVarVal */, &r, &r);
		}
	}
	return NULL;
}

static void run(const char *file)
{
	double t;
	long i, n;

	n = 50000000; t = now();
	{ volatile unsigned h = 1; for (i = 0; i < n; i++) h = h * 2654435761u + (unsigned)i; }
	report("pure computation (hash step)", now() - t, n);

	n = 2000000; t = now();
	for (i = 0; i < n; i++) { int k = next() & 4095; free(ptrs[k]); ptrs[k] = malloc(16 + (next() & 1023)); }
	report("malloc+free 16-1040 B, 4096 live", now() - t, n);

	n = 200000; t = now();
	for (i = 0; i < n; i++) { int k = next() & 4095; free(ptrs[k]); ptrs[k] = malloc(4096 + (next() & 65535)); }
	report("malloc+free 4-68 KB, 4096 live", now() - t, n);
	for (i = 0; i < 4096; i++) { free(ptrs[i]); ptrs[i] = NULL; }

	n = 20000000; t = now();
	for (i = 0; i < n; i++) { memcpy(buf2 + (i & 255), buf + (i & 127), 48); }
	report("memcpy 48 B", now() - t, n);

	n = 20000; t = now();
	for (i = 0; i < n; i++) { memcpy(buf2, buf, 65536); }
	report("memcpy 64 KB", now() - t, n);

	n = 20000; t = now();
	for (i = 0; i < n; i++) { memset(buf2, i, 65536); }
	report("memset 64 KB", now() - t, n);

	n = 2000000; t = now();
	for (i = 0; i < n; i++) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); }
	report("clock_gettime", now() - t, n);

	n = 2000000; t = now();
	{ volatile int s = 0; buf[200] = 0; buf2[200] = 0; for (i = 0; i < n; i++) s += strlen(buf + (i & 63)) + strcmp(buf, buf2); }
	report("strlen+strcmp", now() - t, n);

	n = 2000; t = now();
	for (i = 0; i < n; i++) { FILE *g = fopen("/no/such/dir/file.txt", "rb"); if (g) fclose(g); }
	report("fopen of a missing file", now() - t, n);

	if (file) {
		n = 2000; t = now();
		for (i = 0; i < n; i++) { FILE *g = fopen(file, "rb"); if (g) fclose(g); }
		report("fopen+fclose", now() - t, n);
	}
	if (file) {
		FILE *f = fopen(file, "rb");
		long size;
		if (!f) { printf("can't open %s\n", file); return; }
		fseek(f, 0, SEEK_END); size = ftell(f);
		n = 20000; t = now();
		for (i = 0; i < n; i++) { fseek(f, (long)(next() % (unsigned)(size - 4096)), SEEK_SET); fread(buf, 1, 4096, f); }
		report("fseek+fread 4 KB, random", now() - t, n);
		fseek(f, 0, SEEK_SET);
		n = 200000; t = now();
		for (i = 0; i < n; i++) { if (fread(buf, 1, 512, f) != 512) fseek(f, 0, SEEK_SET); }
		report("fread 512 B, in order", now() - t, n);
		n = 2000; t = now();
		for (i = 0; i < n; i++) { fseek(f, (long)(next() % (unsigned)(size - 65536)), SEEK_SET); fread(buf, 1, 65536, f); }
		report("fseek+fread 64 KB, random", now() - t, n);
		fclose(f);
	}
}

int main(int argc, char **argv)
{
	pthread_t th;
	memset(buf, 'x', sizeof buf - 1);
	memset(buf2, 'x', sizeof buf2 - 1); buf2[100] = 'y';
	printf("libbench: one thread\n");
	run(argc > 1 ? argv[1] : NULL);
	{
		pthread_attr_t a;
		const char *lvl = getenv("MWC$Level");
		int aux = 0;
		pthread_attr_init(&a);
		worker_swi = argc > 3;
		if (argc > 2 && lvl && *lvl && pthread_attr_setmwc_np && pthread_attr_setmwc_np(&a, 1) == 0)
			aux = 1;
		pthread_create(&th, &a, idle_thread, NULL);
		printf("libbench: with a second thread waking every 4 ms (like a sound mixer)%s, %s\n", worker_swi ? " making a SWI each time" : "",
		       aux ? "on an MWC worker core" : "on this core");
	}
	run(argc > 1 ? argv[1] : NULL);
	return 0;
}
