/* RISC OS port, copyright David Sharp 2026 */
#define _GNU_SOURCE /* CLOCK_MONOTONIC under -std=c11 */
/* UnixLib settings and a fine clock for openQ4 (after riscos-doom3's main.cpp/posix_main.cpp). */
#include <time.h>
#include <unixlib/local.h>
#include <kernel.h>
#include <swis.h>

/* The heap in a dynamic area of its own (up to 1 GB; !MesaLibs' DAClamp lifts RISC OS 5's
   128 MB limit), so the WimpSlot only holds the program; a 16 MB stack (idTech 4 uses alloca
   a lot, and openQ4 has 1 MB stack frames); file names left as they are (no "foo.c" to "c.foo" swapping). */
const char *const __dynamic_da_name = "openQ4 heap";
int __dynamic_da_max_size = 1024 * 1024 * 1024;
int __stack_size = 16 * 1024 * 1024;
int __riscosify_control = __RISCOSIFY_NO_SUFFIX;

/* UnixLib's clock_gettime counts in centiseconds. The HAL's counter 0 counts down from its
   period to 0 once a centisecond, so the monotonic centisecond count plus how far the counter
   has got gives microseconds. Where there's no counter (OS_Hardware fails), centiseconds.
   riscos_compat.h sends C++'s clock_gettime calls here. */
static unsigned int counterRate, counterPeriod;

int riscos_clock_gettime(clockid_t clk, struct timespec *ts)
{
	unsigned int cs1, cs2, count;
	unsigned long long us;
	if (clk != CLOCK_MONOTONIC)
		return clock_gettime(clk, ts);
	if (!counterRate) {
		if (_swix(OS_Hardware, _IN(0)|_INR(8,9)|_OUT(0), 0, 0, 19, &counterRate) ||
		    _swix(OS_Hardware, _IN(0)|_INR(8,9)|_OUT(0), 0, 0, 20, &counterPeriod) ||
		    !counterRate || !counterPeriod) {
			counterRate = 1;
			counterPeriod = 0;
		}
	}
	do {
		_swix(OS_ReadMonotonicTime, _OUT(0), &cs1);
		count = 0;
		if (counterPeriod)
			_swix(OS_Hardware, _IN(0)|_INR(8,9)|_OUT(0), 0, 0, 21, &count);
		_swix(OS_ReadMonotonicTime, _OUT(0), &cs2);
	} while (cs1 != cs2);
	us = (unsigned long long)cs1 * 10000;
	if (counterPeriod && count <= counterPeriod)
		us += (unsigned long long)(counterPeriod - count) * 1000000 / counterRate;
	ts->tv_sec = (time_t)(us / 1000000);
	ts->tv_nsec = (long)(us % 1000000) * 1000;
	return 0;
}

/* UnixLib declares flock but has none. One program owns its files here, so a lock always
   succeeds (openQ4 uses it for its durable-file lease). */
int flock(int fd, int operation)
{
	(void)fd; (void)operation;
	return 0;
}

/* std::thread::hardware_concurrency(), linked in its place (-Wl,--wrap): RISC OS runs programs on
   one core, and UnixLib's answer started 32 job threads plus image and font workers, which
   corrupted memory at random. */
unsigned int __wrap__ZNSt6thread20hardware_concurrencyEv(void) { return 1; }
