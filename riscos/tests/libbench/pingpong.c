/* RISC OS port, copyright David Sharp 2026.
   pingpong: how long a core-0 thread takes to get an answer from another thread (on an MWC worker
   core if "mwc" is given and MWC is loaded), through a condition variable, and how a mutex both
   use costs when the other thread holds it for 1 ms at a time (as a sound mixer holds OpenAL's).
   Usage: pingpong [mwc] */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sched.h>
#include <unistd.h>

extern int pthread_attr_setmwc_np(pthread_attr_t *, int) __attribute__((weak));

static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ask = PTHREAD_COND_INITIALIZER, answer = PTHREAD_COND_INITIALIZER;
static volatile int asked, answered, phase, stop;

static double now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec * 1e-9;
}

static void spin_us(int us)
{
	double end = now() + us * 1e-6;
	while (now() < end)
		;
}

static void *other(void *arg)
{
	(void)arg;
	while (!stop) {
		if (phase == 0) {	/* answer each question */
			pthread_mutex_lock(&m);
			while (asked == answered && !stop && phase == 0)
				pthread_cond_wait(&ask, &m);
			if (asked != answered) {
				answered = asked;
				pthread_cond_signal(&answer);
			}
			pthread_mutex_unlock(&m);
		} else if (phase == 2) {
			struct timespec t = { 0, 4000000 };
			nanosleep(&t, NULL);
		} else {		/* hold the mutex 1 ms in every 4 */
			pthread_mutex_lock(&m);
			spin_us(1000);
			pthread_mutex_unlock(&m);
			struct timespec t = { 0, 3000000 };
			nanosleep(&t, NULL);
		}
	}
	return NULL;
}

int main(int argc, char **argv)
{
	pthread_attr_t a;
	pthread_t th;
	const char *lvl = getenv("MWC$Level");
	int aux = 0, n, i;
	double t, worst = 0;

	pthread_attr_init(&a);
	if (argc > 1 && lvl && *lvl && pthread_attr_setmwc_np && pthread_attr_setmwc_np(&a, 1) == 0)
		aux = 1;
	printf("pingpong: the other thread %s\n", aux ? "on an MWC worker core" : "on this core");
	pthread_create(&th, &a, other, NULL);

	n = 2000;
	t = now();
	for (i = 0; i < n; i++) {
		double q = now();
		pthread_mutex_lock(&m);
		asked++;
		pthread_cond_signal(&ask);
		while (answered != asked)
			pthread_cond_wait(&answer, &m);
		pthread_mutex_unlock(&m);
		q = now() - q;
		if (q > worst)
			worst = q;
	}
	t = now() - t;
	printf("question and answer: %.1f us each, worst %.1f ms\n", t * 1e6 / n, worst * 1e3);

	pthread_mutex_lock(&m);
	phase = 1;
	pthread_cond_signal(&ask);
	pthread_mutex_unlock(&m);
	n = 20000; worst = 0;
	{
		double waited = 0;
		t = now();
		for (i = 0; i < n; i++) {
			double q = now();
			pthread_mutex_lock(&m);
			q = now() - q;
			waited += q;
			if (q > worst)
				worst = q;
			pthread_mutex_unlock(&m);
			spin_us(50);	/* the main thread's own work between calls */
		}
		t = now() - t;
		printf("mutex shared with a 1-in-4 ms holder: %d locks + 50 us work each took %.0f ms "
		       "(%.0f ms of it waiting for the lock; ideal about %.0f ms), worst wait %.1f ms\n",
		       n, t * 1e3, waited * 1e3, n * 50e-6 * 1e3 * 4 / 3, worst * 1e3);
	}
	pthread_mutex_lock(&m);
	phase = 2;	/* the other thread just sleeps now */
	pthread_mutex_unlock(&m);
	{
		static const long ns[] = { 0, 100000, 1000000, 2000000, 5000000 };
		for (unsigned k = 0; k < sizeof ns / sizeof ns[0]; k++) {
			double w = 0;
			n = 200; worst = 0; t = now();
			for (i = 0; i < n; i++) {
				double q = now();
				struct timespec d = { 0, ns[k] };
				if (ns[k] == 0) sched_yield(); else nanosleep(&d, NULL);
				q = now() - q; w += q;
				if (q > worst) worst = q;
			}
			printf("%s %.1f ms: took %.2f ms on average, worst %.1f ms\n",
			       ns[k] ? "nanosleep" : "sched_yield, as", ns[k] / 1e6, w * 1e3 / n, worst * 1e3);
		}
		double q = now();
		for (i = 0; i < 100; i++) usleep(1000);
		printf("usleep(1000) x100: %.1f ms\n", (now() - q) * 1e3);
	}
	stop = 1;
	pthread_cond_signal(&ask);
	pthread_join(th, NULL);
	return 0;
}
