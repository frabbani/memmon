
#include "memmon.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "thirdparty/hashtable/hashtable.h"

#define FNV_64_OFFSET_BASIS 0xcbf29ce484222325ULL
#define FNV_64_PRIME 0x100000001b3ULL

// 64-bit FNV-1a for raw byte buffers
uint64_t fnv1a(void* data, size_t len) {
  const uint8_t* bytes = (const uint8_t*)data;
  uint64_t hash = FNV_64_OFFSET_BASIS;

  for (size_t i = 0; i < len; ++i) {
    hash ^= bytes[i];
    hash *= FNV_64_PRIME;
  }

  return hash;
}

struct record_s {
  void* addr;
  size_t size;
  uint64_t hash;
  char tag[256];
  int line;
};

void set_tag(char* tag, const char* file, const char* func, int line) {
  snprintf(tag, 256, "%.96s:%.128s:%d", file, func, line);
}

static HashTable allocs = HT_INITIALIZER;
static int inited = 0;
static int trace_enabled = 0;

static MM_log_cb log = NULL;

enum log_level_e { log_info = 0, log_warn, log_error, log_trace, log_status };

const char* log_level_str(enum log_level_e level) {
  static const char* const level_strs[] = {"[MEMMON][INFO]", "[MEMMON][WARN]",
                                           "[MEMMON][ERRO]", "[MEMMON][TRCE]",
                                           "[MEMMON][STATUS]"};
  return level_strs[level];
}

static void log_msg(enum log_level_e level, const char* tag, const char* fmt,
                    ...) {
  if (!log) return;
  if (level == log_trace && !trace_enabled) return;

  const char* level_str = log_level_str(level);

  char str[1024];

  // 1. Write the prefix first
  int prefix_len = snprintf(str, sizeof(str), "%s (%s) ", level_str, tag);
  if (prefix_len < 0) return;

  // 2. Append the formatted message if space remains in the buffer
  if ((size_t)prefix_len < sizeof(str)) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(str + prefix_len, sizeof(str) - (size_t)prefix_len - 1, fmt,
              args);
    str[sizeof(str) - 1] = '\0';
    va_end(args);
  }

  log(str);
}

static void destroy_record(struct record_s* record) {
  if (record == NULL) return;
  memset(record->tag, 0, sizeof(record->tag));
  record->addr = NULL;
  record->size = 0;
  record->hash = FNV_64_OFFSET_BASIS;  // Initialize hash with default value for
                                       // empty record
  record->line = 0;
}

void MM_init(MM_log_cb log_cb, int enable_trace) {
  log = log_cb;
  trace_enabled = enable_trace > 0 ? 1 : 0;
  if (inited) {
    log_msg(log_warn, __func__, "Memory monitor already initialized%s",
            trace_enabled ? " (trace enabled)" : "");
  }
  if (ht_setup(&allocs, sizeof(void*), sizeof(struct record_s),
               HT_MINIMUM_CAPACITY) == HT_SUCCESS) {
    allocs.hash = fnv1a;
    inited = 1;
    log_msg(log_info, __func__, "Memory monitor initialized");
  }
  if (!inited) {
    log_msg(log_error, __func__, "Memory monitor initialization failed");
  }
}

void* MM_new(size_t size, const char* file, const char* func, int line) {
  char caller_tag[256];
  set_tag(caller_tag, file, func, line);
  if (!inited) {
    log_msg(log_error, caller_tag,
            "Memory monitor not initialized, fallback to standard malloc");
    return malloc(size);
  }

  void* ptr = malloc(size);
  if (ptr == NULL) {
    log_msg(log_error, caller_tag, "Failed to allocate memory");
    return NULL;
  }

  struct record_s rec;
  rec.addr = ptr;
  rec.size = size;
  rec.hash = fnv1a(&ptr, sizeof(ptr));
  set_tag(rec.tag, file, func, line);

  struct record_s* existing = ht_lookup(&allocs, &ptr);
  if (existing != NULL) {
    log_msg(log_info, rec.tag,
            "Pointer %p is already used? Double allocation to same pointer "
            "means you probably used free() somewhere dude...",
            ptr);
    destroy_record(existing);
  }

  int insert_result = inited ? ht_insert(&allocs, &ptr, &rec) : HT_ERROR;
  if (insert_result != HT_INSERTED && insert_result != HT_UPDATED) {
    log_msg(log_error, rec.tag, "Failed to record allocation at %p", ptr);
    destroy_record(&rec);
    free(ptr);
    return NULL;
  }

  if (trace_enabled) {
    log_msg(log_trace, rec.tag, "%zu bytes allocated", size);
  }
  return ptr;
}

void MM_free(void* ptr, const char* file, const char* func, int line) {
  if (ptr == NULL) return;
  char caller_tag[256];
  set_tag(caller_tag, file, func, line);
  if (!inited) {
    log_msg(log_error, caller_tag,
            "Memory monitor not initialized, fallback to standard free");
    if (ptr) free(ptr);
    return;
  }

  struct record_s* record = ht_lookup(&allocs, &ptr);
  if (record == NULL) {
    log_msg(log_warn, caller_tag, "Attempted to free untracked pointer %p",
            ptr);
  } else {
    size_t size = record->size;
    char alloc_tag[256];

    memcpy(alloc_tag, record->tag, sizeof(alloc_tag));
    destroy_record(record);
    ht_erase(&allocs, &ptr);
    log_msg(log_trace, caller_tag, "%zu bytes freed (alloc call %s)", size,
            alloc_tag);
    free(ptr);
  }
}

void MM_log_stats() {
  if (!inited) {
    log_msg(log_error, __func__, "Memory monitor not initialized");
    return;
  }
  if (!inited || ht_is_empty(&allocs)) {
    log_msg(log_info, __func__, "No memory allocations to report");
    return;
  }

  size_t used = 0;
  for (size_t chain = 0; chain < allocs.capacity; ++chain) {
    for (HTNode* node = allocs.nodes[chain]; node; node = node->next) {
      struct record_s* rec = (struct record_s*)node->value;
      used += rec->size;
    }
  }
  if (used > 0) {
    int c = 1;
    log_msg(log_info, __func__, "%zu total bytes still in use:", used);
    for (size_t chain = 0; chain < allocs.capacity; ++chain) {
      for (HTNode* node = allocs.nodes[chain]; node; node = node->next) {
        struct record_s* rec = (struct record_s*)node->value;
        log_msg(log_info, __func__, " %zu) %zu bytes (alloc %s)", c++,
                rec->size, rec->tag);
      }
    }
  } else
    log_msg(log_error, __func__,
            "Memory allocations reported but no used memory, wtf?");
}

void MM_term(void) {
  if (!inited) return;
  for (size_t chain = 0; chain < allocs.capacity; ++chain) {
    for (HTNode* node = allocs.nodes[chain]; node; node = node->next) {
      destroy_record((struct record_s*)node->value);
    }
  }
  ht_destroy(&allocs);
  inited = 0;
  log_msg(log_info, __func__, "Memory monitor terminated");
}
