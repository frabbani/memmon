#ifndef MEMMON_H
#define MEMMON_H

#include <stddef.h>
#include <stdlib.h>

/*
 * The monitor is not thread-safe. Serialize all monitor calls, including
 * initialization, allocation, freeing, statistics, and termination.
 *
 * A logging callback must not call the monitor, directly or indirectly. Its
 * message is only valid during the callback; copy it to retain it. A NULL
 * callback disables all logging, including warnings and leak reports.
 *
 * When MEMMON is enabled, pair newmem with freemem. Do not pass tracked
 * pointers to free or realloc directly. Check newmem for NULL: allocation or
 * tracking can fail.
 *
 * Call MM_log_stats before MM_term to report outstanding allocations.
 * MM_term discards tracking records but does not free user allocations.
 */

typedef void (*MM_log_cb)(const char*);

void MM_init(MM_log_cb log_cb, int enable_trace);
void* MM_new(size_t size, const char* file, const char* func, int line);
void MM_free(void* ptr, const char* file, const char* func, int line);
void MM_log_stats(void);
void MM_term(void);

#ifdef MEMMON
#define mmnew(size) MM_new(size, __FILE__, __func__, __LINE__)
#define mmfree(ptr) MM_free(ptr, __FILE__, __func__, __LINE__)
#else
#define mmnew(size) malloc(size)
#define mmfree(ptr) free(ptr)
#endif  // MEMMON

#endif  // MEMMON_H
