# MemMon
Simple Memory Allocation Monitor for C. (Not thread safe!)

## Usage Information

### Setup
First up, define "MEMMON" to use monitoring allocator/deallocator MM_new/MM_free
```
#define MEMMON
#include "memmon.h"

// Callback function for printing memory monitor log messages
static void print_func(const char* line) {
#ifdef MEMMON
  printf(" %s\n", line);
#endif
}
```
If "MEMMON" is not defined before the header include, then allocator/deallocator defaults to malloc/free,
'memmon.h' has the following define
```
#ifdef MEMMON
#define mmnew(size) MM_new(size, __FILE__, __func__, __LINE__)
#define mmfree(ptr) MM_free(ptr, __FILE__, __func__, __LINE__)
#else
#define mmnew(size) malloc(size)
#define mmfree(ptr) free(ptr)
#endif  // MEMMON
```

### Initialize & Monitor
Allocations and deallocations are tagged. Following example to log status
```
  // Initialize monitor with trace enabled
  MM_init(print_func, 1);

  // Two allocations
  void* p = mmnew(100);
  void* p2 = mmnew(5000);

  // Log status
  MM_log_stats();

  // Free and log status again
  mmfree(p);
  mmfree(p2);
  MM_log_stats();

  // Terminate monitor
  MM_term();
```

### Expected output
Monitor initalization
```
[MEMMON][INFO] (MM_init) Memory monitor initialized
```

If trace is enabled then the allocations and deallocations will be logged
```
 [MEMMON][TRCE] (main.c:main:63) 100 bytes allocated
 [MEMMON][TRCE] (main.c:main:64) 5000 bytes allocated
```

The first log status will show where and how much 
```
 [MEMMON][INFO] (MM_log_stats) 5100 total bytes still in use:
 [MEMMON][INFO] (MM_log_stats)  1) 100 bytes (alloc main.c:main:63)
 [MEMMON][INFO] (MM_log_stats)  2) 5000 bytes (alloc main.c:main:64)
```

If trace is enabled
```
 [MEMMON][TRCE] (main.c:main:70) 100 bytes freed (alloc call main.c:main:63)
 [MEMMON][TRCE] (main.c:main:71) 5000 bytes freed (alloc call main.c:main:64)
```

The second log status will now show
```
[MEMMON][INFO] (MM_log_stats) No memory allocations to report
```

And finally, monitor termination
```
[MEMMON][INFO] (MM_term) Memory monitor terminated
```

