/* RISC OS port, copyright David Sharp 2026.
   MWC (Andy Youll's MultiWorkerCores, github.com/adyoull/riscos-mwc): threads on a Pi's other
   cores. openQ4 doesn't need it: without MWC every thread runs on core 0, as before.
   Threads ask for a worker core only when MWC is loaded (it sets MWC$Level and MWC$Cores),
   openQ4$MWC isn't 0, and the program's UnixLib (5.0.3.13 or later, linked in) has
   pthread_mwc_default_np. Only threads that compute (the job system's workers) ask: one that
   makes SWIs all the time would only send them back to core 0. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <kernel.h>

/* weak: an older UnixLib still links, and then every thread stays on core 0 */
extern int pthread_mwc_default_np(int on) __attribute__((weak));

static int mwcWorkers = -1;
static char mwcWhy[160];

/* UnixLib's getenv of a RISC OS variable returns a buffer the next getenv reuses, so each
   value is copied (into one of a few buffers) before the next is read. */
static const char *var(const char *name)
{
	static char buf[4][64];
	static int next;
	const char *v = getenv(name);
	char *b;
	if (!v || !*v)
		return NULL;
	b = buf[next++ & 3];
	snprintf(b, sizeof buf[0], "%s", v);
	return b;
}

/* Worker cores threads may use (0: none), decided once. */
int riscos_mwc_workers(void)
{
	if (mwcWorkers < 0) {
		const char *level = var("MWC$Level"), *cores = var("MWC$Cores"), *version = var("MWC$Version");
		const char *off = var("openQ4$MWC");
		int n = cores ? atoi(cores) - 1 : 0;
		mwcWorkers = 0;
		if (!level)
			snprintf(mwcWhy, sizeof mwcWhy, "MWC not loaded: one core");
		else if (off && strcmp(off, "0") == 0)
			snprintf(mwcWhy, sizeof mwcWhy, "MWC %s loaded, but openQ4$MWC is 0: one core", version ? version : "");
		else if (!pthread_mwc_default_np)
			snprintf(mwcWhy, sizeof mwcWhy, "MWC %s loaded, but this UnixLib can't use it: one core", version ? version : "");
		else if (n < 1)
			snprintf(mwcWhy, sizeof mwcWhy, "MWC %s loaded with no worker cores: one core", version ? version : "");
		else {
			mwcWorkers = n;
			snprintf(mwcWhy, sizeof mwcWhy, "MWC %s: %d worker core%s", version ? version : "", n, n == 1 ? "" : "s");
		}
	}
	return mwcWorkers;
}

const char *riscos_mwc_description(void)
{
	riscos_mwc_workers();
	return mwcWhy;
}

/* Threads made while on ask for a worker core (UnixLib's process default; a refusal leaves
   them on core 0). Turn it on just around making them. Returns 0 if it took. */
int riscos_mwc_threads(int on)
{
	if (riscos_mwc_workers() < 1)
		return -1;
	return pthread_mwc_default_np(on);
}

/* Mesa's GL thread (riscos-mesa's V3DM$GLThread, read when a GPU context is made): with MWC its
   thread runs the GL calls on a worker core while the game's thread goes on with the next ones
   (a Pi 4 fight 23 -> 32 fps). openQ4 sets V3DM$GLThread 1 just for the making of its context,
   unless it's set already (that value is used) or openQ4$MWCGL is 0, and removes it straight
   after, so other programs are as they were. riscos_mwc_gl_thread() says whether the context
   has it, for the renderer's choices that depend on it. */
static int glThread;
static int glThreadSet;
static void set_var(const char *name, const char *value)
{
	_kernel_swi_regs r;
	r.r[0] = (int)name; r.r[1] = (int)value; r.r[2] = value ? (int)strlen(value) : -1; r.r[3] = 0; r.r[4] = 0;
	_kernel_swi(0x24 /* OS_SetVarVal */, &r, &r);
}
void riscos_mwc_gl_begin(void)
{
	const char *v = var("V3DM$GLThread"), *off = var("openQ4$MWCGL");
	if (v) {
		glThread = strcmp(v, "0") != 0;
		return;
	}
	if (riscos_mwc_workers() < 1 || (off && strcmp(off, "0") == 0))
		return;
	set_var("V3DM$GLThread", "1");
	glThreadSet = 1;
	glThread = 1;
	{
		static int told;
		if (!told++)
			printf("MWC: Mesa's GL thread on (openQ4$MWCGL 0 turns it off)\n");
	}
}
void riscos_mwc_gl_end(void)
{
	if (glThreadSet) {
		glThreadSet = 0;
		set_var("V3DM$GLThread", NULL);
	}
}
int riscos_mwc_gl_thread(void)
{
	return glThread;
}
