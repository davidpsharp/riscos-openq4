/* RISC OS port, copyright David Sharp 2026.
   OpenAL's sound written by a thread that sleeps, on an MWC worker core when there is one.

   Normally OpenAL mixes inside SDL's audio thread, which writes to UnixLib's /dev/dsp. A write
   with no room waits in UnixLib by polling DigitalRenderer (or SharedSoundBuffer) and yielding,
   again and again. With UnixLib 5.0.3.15's fair one-core switching that loop took about a third
   of core 0 in a big fight, and on an MWC worker every poll is a SWI sent back to core 0 (28
   million in one run). So here one thread does it all and never waits inside a write:
   - it asks /dev/dsp how much room there is (SNDCTL_DSP_GETOSPACE);
   - while there's room for a fragment it renders that much from OpenAL's loopback device
     (alcRenderSamplesSOFT) and writes it, which can't block;
   - otherwise it sleeps (a timed wait) for RISCOS_MIX_SLEEP_MS.
   With MWC the thread asks for a worker core; so the mixing leaves core 0 too, and only the
   few SWIs (about 150 a second) go back to it. Used by default, with MWC or without;
   openQ4$Mixer 0: OpenAL plays through SDL as before. */
#define _GNU_SOURCE /* CLOCK_REALTIME and PTHREAD_COND_INITIALIZER under -std=c11 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/soundcard.h>
#include <time.h>
#include <unistd.h>

extern int riscos_mwc_workers(void);
extern int pthread_attr_setmwc_np(pthread_attr_t *attr, int on) __attribute__((weak));

typedef void (*riscos_mix_render_t)(void *device, void *buffer, int frames);

/* 4 KB fragments: SharedSoundBuffer (RISC OS on Linux, RoMac) queues only two blocks of a stream
   opened with 2 KB ones, while UnixLib's /dev/dsp counts room for all it asked for, so with
   (8 << 16) | 11 every write found no room and polled: ~17,000 SWIs a second, on an MWC worker
   each a trip to core 0 (q4bench 47 -> 21 fps; found by rol-run, 0.1.43). */
#define RISCOS_MIX_FRAMES 1024   /* frames a fragment: 4096 bytes */
#define RISCOS_MIX_FRAGMENTS 4   /* fragments queued: 93 ms at 44.1 kHz */
#define RISCOS_MIX_FRAG_LOG2 12  /* log2 of a fragment's bytes */
#define RISCOS_MIX_SLEEP_MS 4

static int dsp = -1;
static riscos_mix_render_t render;
static void *renderDevice;
static pthread_t mixer;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake = PTHREAD_COND_INITIALIZER;
static volatile int stopping, running, onWorker;
static unsigned long written, sleeps, shortWrites;

static void *mixer_main(void *arg)
{
	int16_t chunk[RISCOS_MIX_FRAMES * 2];
	(void)arg;
	while (!stopping) {
		audio_buf_info info;
		if (ioctl(dsp, SNDCTL_DSP_GETOSPACE, &info) == 0 && info.bytes >= (int)sizeof chunk) {
			ssize_t n;
			render(renderDevice, chunk, RISCOS_MIX_FRAMES);
			n = write(dsp, chunk, sizeof chunk);
			if (n != (ssize_t)sizeof chunk)
				shortWrites++;
			written += RISCOS_MIX_FRAMES;
			continue;
		}
		{
			struct timespec until;
			clock_gettime(CLOCK_REALTIME, &until);
			until.tv_nsec += RISCOS_MIX_SLEEP_MS * 1000000L;
			if (until.tv_nsec >= 1000000000L) {
				until.tv_sec++;
				until.tv_nsec -= 1000000000L;
			}
			pthread_mutex_lock(&lock);
			if (!stopping)
				pthread_cond_timedwait(&wake, &lock, &until);
			pthread_mutex_unlock(&lock);
			sleeps++;
		}
	}
	return NULL;
}

/* Whether to use the mixer: by default, with MWC or without (on one core the thread sleeps where
   SDL's polled, which with UnixLib 5.0.3.15 and later cost a third of core 0 in a fight).
   openQ4$Mixer 0: OpenAL plays through SDL as before. */
int riscos_mixer_wanted(void)
{
	const char *v = getenv("openQ4$Mixer");
	return !(v && strcmp(v, "0") == 0);
}

/* Opens /dev/dsp for 16-bit stereo; *rate is what to make the loopback device at. 0 on success. */
int riscos_mixer_open_output(int *rate)
{
	int fmt = AFMT_S16_LE, ch = 2, speed = *rate;
	int frag = (RISCOS_MIX_FRAGMENTS << 16) | RISCOS_MIX_FRAG_LOG2; /* fragments of 4096 bytes = 1024 frames */
	dsp = open("/dev/dsp", O_WRONLY);
	if (dsp < 0)
		return -1;
	if (ioctl(dsp, SNDCTL_DSP_SETFRAGMENT, &frag) != 0 || ioctl(dsp, SNDCTL_DSP_SETFMT, &fmt) != 0 ||
	    fmt != AFMT_S16_LE || ioctl(dsp, SNDCTL_DSP_CHANNELS, &ch) != 0 || ch != 2 ||
	    ioctl(dsp, SNDCTL_DSP_SPEED, &speed) != 0 || speed <= 0) {
		close(dsp);
		dsp = -1;
		return -1;
	}
	*rate = speed;
	return 0;
}

/* Starts the thread (on a worker core with MWC). 0 on success; on failure /dev/dsp is closed and
   the caller plays through OpenAL's own device. */
int riscos_mixer_start(riscos_mix_render_t fn, void *device)
{
	pthread_attr_t attr;
	int made;
	render = fn;
	renderDevice = device;
	stopping = 0;
	written = sleeps = shortWrites = 0;
	pthread_attr_init(&attr);
	{
		/* on a worker core unless openQ4$MWCMixer is 0: its DigitalRenderer SWIs go back to core 0
		   (and wait there behind it, up to 1.7 s while loading, harmlessly with 4 fragments
		   queued), but on core 0 the fight was ~1 fps slower */
		const char *v = getenv("openQ4$MWCMixer");
		int want = !(v && strcmp(v, "0") == 0);
		onWorker = want && riscos_mwc_workers() > 0 && pthread_attr_setmwc_np != NULL && pthread_attr_setmwc_np(&attr, 1) == 0;
	}
	made = pthread_create(&mixer, &attr, mixer_main, NULL) == 0;
	pthread_attr_destroy(&attr);
	if (!made) {
		close(dsp);
		dsp = -1;
		return -1;
	}
	running = 1;
	printf("riscos mixer: /dev/dsp, %d fragments of %d frames, thread %s\n", RISCOS_MIX_FRAGMENTS, RISCOS_MIX_FRAMES,
	       onWorker ? "asking for an MWC worker core" : "on core 0");
	return 0;
}

void riscos_mixer_stop(void)
{
	if (running) {
		pthread_mutex_lock(&lock);
		stopping = 1;
		pthread_cond_signal(&wake);
		pthread_mutex_unlock(&lock);
		pthread_join(mixer, NULL);
		running = 0;
		printf("riscos mixer: %lu frames written, %lu sleeps, %lu short writes\n", written, sleeps, shortWrites);
	}
	if (dsp >= 0) {
		close(dsp);
		dsp = -1;
	}
}
