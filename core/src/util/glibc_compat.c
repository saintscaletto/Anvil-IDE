/* Compatibility shim for the portable (Astra) build.
 *
 * libstdc++ from GCC 10 implements std::condition_variable::wait_until with a
 * steady clock through pthread_cond_clockwait, which glibc exported only in
 * 2.30. The portable binaries are built on Ubuntu 20.04 (glibc 2.31) but must
 * run on Astra Linux 2.12 (glibc 2.24), so the reference is undefined there
 * and the dynamic linker refuses to start anvil-core.
 *
 * This file provides the function, implemented on top of the portable
 * pthread_cond_timedwait. It is compiled only into ANVIL_PORTABLE_COMPAT
 * builds, so normal packages keep binding to the system implementation.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <time.h>

int pthread_cond_clockwait(pthread_cond_t *cond, pthread_mutex_t *mutex, clockid_t clock_id,
                           const struct timespec *abstime) {
    /* The declared parameters are nonnull; the compiler enforces that, so no
     * NULL checks are possible here. */
    struct timespec now;
    if (clock_gettime(clock_id, &now) != 0) return errno;

    /* Remaining time on the requested clock. */
    struct timespec remaining;
    remaining.tv_sec = abstime->tv_sec - now.tv_sec;
    remaining.tv_nsec = abstime->tv_nsec - now.tv_nsec;
    if (remaining.tv_nsec < 0) {
        remaining.tv_sec -= 1;
        remaining.tv_nsec += 1000000000L;
    }
    if (remaining.tv_sec < 0) {
        /* Deadline already passed; a zero timeout still releases the mutex and
         * re-acquires it, matching the spec's immediate-timeout behaviour. */
        remaining.tv_sec = 0;
        remaining.tv_nsec = 0;
    }

    /* pthread_cond_timedwait takes an absolute CLOCK_REALTIME deadline. */
    struct timespec realtime_now;
    if (clock_gettime(CLOCK_REALTIME, &realtime_now) != 0) return errno;
    struct timespec deadline;
    deadline.tv_sec = realtime_now.tv_sec + remaining.tv_sec;
    deadline.tv_nsec = realtime_now.tv_nsec + remaining.tv_nsec;
    if (deadline.tv_nsec >= 1000000000L) {
        deadline.tv_sec += 1;
        deadline.tv_nsec -= 1000000000L;
    }
    return pthread_cond_timedwait(cond, mutex, &deadline);
}
