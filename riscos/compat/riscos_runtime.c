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

/* UnixLib's start-up asks ARMEABISupport for a main stack of 256 pages (1 MB) whatever
   __stack_size says, and openQ4 needs more: RB_TestGamma's 1 MB image, Mesa's v3d compiler on
   a Pi 4 (_mesa_reallocate_registers alone takes 135 KB) on top of the engine's deep calls.
   Overflowing it shows as "EMT trap", "Unixlib detected stack overflow" or a SIGSEGV inside
   ARMEABISupport. So main() runs the program on a stack of its own from the same SWI
   (ARMEABISupport_StackOp 0: R1 = pages, R2 = guard pages, R3 = name; out R2 = its top). */
#define RISCOS_MAIN_STACK_PAGES 4096 /* 16 MB, mapped as it's used */
int riscos_call_on_big_stack(int (*fn)(int, const char **), int argc, const char **argv)
{
  register int r0 __asm__("r0") = 0;
  register int r1 __asm__("r1") = RISCOS_MAIN_STACK_PAGES;
  register int r2 __asm__("r2") = 1;
  register const char *r3 __asm__("r3") = "openQ4 main stack";
  __asm__ volatile("swi 0x79D02" /* XARMEABISupport_StackOp */
                   : "+r"(r0), "+r"(r1), "+r"(r2) : "r"(r3) : "r14", "cc", "memory");
  if (r2 == 0)
    return fn(argc, argv);
  {
    register int (*f)(int, const char **) __asm__("r4") = fn;
    register int a __asm__("r5") = argc;
    register const char **v __asm__("r6") = argv;
    register int top __asm__("r7") = r2;
    register int result __asm__("r0");
    __asm__ volatile(
      "mov r8, sp\n\t"
      "mov sp, r7\n\t"
      "push {r8, r9}\n\t"          /* the old sp, keeping 8-byte alignment */
      "mov r0, r5\n\t"
      "mov r1, r6\n\t"
      "blx r4\n\t"
      "pop {r8, r9}\n\t"
      "mov sp, r8"
      : "=r"(result)
      : "r"(f), "r"(a), "r"(v), "r"(top)
      : "r1", "r2", "r3", "r8", "r9", "r12", "r14", "cc", "memory");
    return result;
  }
}
