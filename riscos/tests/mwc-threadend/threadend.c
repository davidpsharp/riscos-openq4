/* RISC OS port, copyright David Sharp 2026.
   threadend: tries to reproduce, outside openQ4, a UnixLib crash seen with MWC on a Pi 4.

   openQ4 with MWC had, on another core: Mesa's GL thread (fed through a mutex and condition
   variable, many hand-offs a frame) and a sound thread (4 ms timed condition waits, a few SWIs
   that go back to core 0). On core 0, while those ran, a short-lived joinable thread was made
   and ended (an image-prefetch worker). About 1 run in 6 crashed: signal 11 with the PC in
   __pthread_yield_return, popping {fp, pc} from a stack that was no longer mapped (the same SP
   both times), i.e. a thread was switched back in after its stack had gone.

   This does the same, over and over:
     - feeder: a thread on a worker core that waits on a condition variable for "batches"
       the main thread posts, as Mesa's GL thread does;
     - sleeper: a thread on a worker core doing 4 ms pthread_cond_timedwaits and an
       OS_ReadVarVal (forwarded to core 0) each time;
     - main (core 0): posts batches to the feeder, and every few posts makes a core-0 thread
       that mallocs, does a few cond waits on the main thread, and ends; main joins it.
     - watchdog: on a worker core; after 5 s with no progress it prints where each thread
       waits (STALL), broadcasts both condition variables once (NUDGE), and if that doesn't free
       them, exits after 30 s (STUCK).
   Usage: threadend [seconds] [churn threads at once]. Prints a line a second; "PASS" at the end.
   Without MWC everything is on core 0 (the control). */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <kernel.h>
#include <swis.h>

extern int pthread_attr_setmwc_np(pthread_attr_t *attr, int on) __attribute__((weak));

static pthread_mutex_t qlock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t qwork = PTHREAD_COND_INITIALIZER, qdone = PTHREAD_COND_INITIALIZER;
static volatile int posted, done, stopping;
static volatile unsigned long feeds, sleeps, churned;
/* where each thread is, for the watchdog: 0 running, 1 waiting for work/qdone, 2 in a timed wait */
static volatile int feederAt, mainAt, churnAt[16];
static volatile unsigned long nudged;

static void *feeder(void *arg)
{
	(void)arg;
	pthread_mutex_lock(&qlock);
	while (!stopping) {
		while (done == posted && !stopping) {
			feederAt = 1;
			pthread_cond_wait(&qwork, &qlock);
			feederAt = 0;
		}
		while (done < posted) {
			volatile unsigned x = 0;
			pthread_mutex_unlock(&qlock);
			for (int i = 0; i < 2000; i++)
				x += i;
			pthread_mutex_lock(&qlock);
			done++;
			feeds++;
		}
		pthread_cond_broadcast(&qdone);
	}
	pthread_mutex_unlock(&qlock);
	return NULL;
}

static pthread_mutex_t slock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t swake = PTHREAD_COND_INITIALIZER;
static void *sleeper(void *arg)
{
	(void)arg;
	while (!stopping) {
		struct timespec until;
		char v[16];
		_kernel_swi_regs r;
		clock_gettime(CLOCK_REALTIME, &until);
		until.tv_nsec += 4000000;
		if (until.tv_nsec >= 1000000000L) { until.tv_sec++; until.tv_nsec -= 1000000000L; }
		pthread_mutex_lock(&slock);
		if (!stopping)
			pthread_cond_timedwait(&swake, &slock, &until);
		pthread_mutex_unlock(&slock);
		r.r[0] = (int)"Sys$Year"; r.r[1] = (int)v; r.r[2] = sizeof v; r.r[3] = 0; r.r[4] = 0;
		_kernel_swi(OS_ReadVarVal, &r, &r);
		sleeps++;
	}
	return NULL;
}

static void post_and_wait(volatile int *at)
{
	pthread_mutex_lock(&qlock);
	posted++;
	pthread_cond_signal(&qwork);
	if ((posted & 7) == 0)
		while (done < posted) {
			*at = 1;
			pthread_cond_wait(&qdone, &qlock);
			*at = 0;
		}
	pthread_mutex_unlock(&qlock);
}

/* On a worker core: when nothing moves for 5 s, print where everyone is, then nudge every
   condition variable once (a broadcast) to tell a lost wake-up from a thread that's gone. */
static int churnAtOnce;
static void *watchdog(void *arg)
{
	unsigned long last = 0, still = 0;
	(void)arg;
	while (!stopping) {
		struct timespec t = { 1, 0 };
		nanosleep(&t, NULL);
		if (feeds + churned != last) { last = feeds + churned; still = 0; continue; }
		if (++still == 5 || still == 15) {
			printf("STALL %lus: posted %d done %d; feeder %s, main %s, churn",
			       still, posted, done, feederAt ? "waits for work" : "running/blocked",
			       mainAt ? "waits for qdone" : "running/blocked");
			for (int i = 0; i < churnAtOnce; i++)
				printf(" %d:%s", i, churnAt[i] == 1 ? "waits-qdone" : churnAt[i] == 3 ? "ended" : churnAt[i] == 2 ? "starting" : "running/blocked");
			printf("\n");
			fflush(stdout);
			if (still == 5) {
				pthread_mutex_lock(&qlock);
				pthread_cond_broadcast(&qwork);
				pthread_cond_broadcast(&qdone);
				pthread_mutex_unlock(&qlock);
				nudged++;
				printf("NUDGE: broadcast qwork and qdone\n");
				fflush(stdout);
			}
		}
		if (still == 30) {
			printf("STUCK: no progress for 30 s after a nudge\n");
			fflush(stdout);
			_kernel_swi_regs r;
			r.r[0] = 0; _kernel_swi(0x11 /* OS_Exit */, &r, &r);
		}
	}
	return NULL;
}

static void *churn(void *arg)
{
	int k = (int)(long)arg & 15;
	char *p = malloc(4096 + (((int)(long)arg >> 4) & 4095));
	churnAt[k] = 0;
	memset(p, 1, 4096);
	for (int i = 0; i < 3; i++)
		post_and_wait(&churnAt[k]);
	free(p);
	churned++;
	churnAt[k] = 3;
	return NULL;
}

int main(int argc, char **argv)
{
	int secs = argc > 1 ? atoi(argv[1]) : 60, at = argc > 2 ? atoi(argv[2]) : 1;
	pthread_attr_t aux;
	pthread_t f, s, w, c[16];
	const char *lvl = getenv("MWC$Level");
	int onAux = 0;
	time_t start = time(NULL), last = start;
	unsigned long loops = 0;
	if (at < 1) at = 1;
	if (at > 16) at = 16;
	pthread_attr_init(&aux);
	if (lvl && *lvl && pthread_attr_setmwc_np && pthread_attr_setmwc_np(&aux, 1) == 0)
		onAux = 1;
	printf("threadend: %d s, %d churn thread(s) at once, feeder and sleeper %s\n", secs, at,
	       onAux ? "asking for MWC worker cores" : "on core 0 (no MWC)");
	pthread_create(&f, &aux, feeder, NULL);
	pthread_create(&s, &aux, sleeper, NULL);
	churnAtOnce = at;
	pthread_create(&w, &aux, watchdog, NULL);
	while (time(NULL) - start < secs) {
		for (int i = 0; i < 6; i++)
			post_and_wait(&mainAt);
		for (int i = 0; i < at; i++) {
			churnAt[i] = 2;
			pthread_create(&c[i], NULL, churn, (void *)(long)((loops << 4) | i));
		}
		post_and_wait(&mainAt);
		for (int i = 0; i < at; i++)
			pthread_join(c[i], NULL);
		loops++;
		if (time(NULL) != last) {
			last = time(NULL);
			printf("%ld s: %lu threads made and ended, %lu batches fed, %lu sleeps\n",
			       (long)(last - start), churned, feeds, sleeps);
			fflush(stdout);
		}
	}
	pthread_mutex_lock(&qlock); stopping = 1; pthread_cond_broadcast(&qwork); pthread_mutex_unlock(&qlock);
	pthread_mutex_lock(&slock); pthread_cond_broadcast(&swake); pthread_mutex_unlock(&slock);
	pthread_join(f, NULL);
	pthread_join(s, NULL);
	pthread_join(w, NULL);
	if (nudged)
		printf("RECOVERED after %lu nudge(s): a lost wake-up\n", nudged);
	printf("PASS: %lu threads made and ended, %lu batches, %lu sleeps\n", churned, feeds, sleeps);
	return 0;
}
