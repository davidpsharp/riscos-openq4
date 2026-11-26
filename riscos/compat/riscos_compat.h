/* RISC OS port, copyright David Sharp 2026 */
/* Force-included in every C++ file (riscos/clang++): fills gaps in GCCSDK GCC 10's libstdc++
   and UnixLib that openQ4's C++20 runs into. */
#ifndef RISCOS_COMPAT_H
#define RISCOS_COMPAT_H
#ifdef __cplusplus
/* UnixLib's ctype.h defines the classification functions as macros too, which breaks C++'s
   ::toupper(c) and std::isdigit(c). The functions are there; drop the macros (riscos-doom3). */
#include <ctype.h>
#undef isalnum
#undef isalpha
#undef iscntrl
#undef isdigit
#undef isgraph
#undef islower
#undef isprint
#undef ispunct
#undef isspace
#undef isupper
#undef isxdigit
#undef isblank
#undef isascii
#undef toupper
#undef tolower
#undef toascii

/* std::bit_cast is C++20 but arrived in libstdc++ 11; clang has the builtin. */
#include <type_traits>
#include <bit>
#if !defined(__cpp_lib_bit_cast)
namespace std {
template <class To, class From>
constexpr To bit_cast(const From &from) noexcept { return __builtin_bit_cast(To, from); }
}
#endif

/* UnixLib's netdb.h has no AI_ADDRCONFIG; without it getaddrinfo returns every family. */
#include <netdb.h>
#ifndef AI_ADDRCONFIG
#define AI_ADDRCONFIG 0
#endif
/* No mlock/munlock: RISC OS doesn't page memory out, so locking always "succeeds". */
#include <sys/mman.h>
static inline int mlock(const void *, size_t) { return 0; }
static inline int munlock(const void *, size_t) { return 0; }

/* A microsecond monotonic clock (riscos/compat/riscos_runtime.c); UnixLib's steps 10 ms. */
#include <time.h>
extern "C" int riscos_clock_gettime(clockid_t clk, struct timespec *ts);
#define clock_gettime riscos_clock_gettime
#endif
#endif
