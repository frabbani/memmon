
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

struct S {
  void* addr;
  size_t size;
  uint64_t hash;
  char* func;
  int line;
};

static HashTable allocs = HT_INITIALIZER;
static int inited = 0;
static int trace_enabled = 0;

static void ensure_allocator(void) {
  if (inited) return;
  if (ht_setup(&allocs, sizeof(void*), sizeof(struct S), HT_MINIMUM_CAPACITY) ==
      HT_SUCCESS) {
    allocs.hash = fnv1a;
    inited = 1;
  }
}

static char* copy_str(const char* source) {
  if (source == NULL) return NULL;

  int i = 0;
  for (int i = 0; source[i] != '\0'; ++i) {
    if (i > 1024) return NULL;  // Prevent excessively long strings
  };

  size_t len = strlen(source);
  char* copy = malloc(len + 1);
  if (copy == NULL) return NULL;

  memcpy(copy, source, len);
  copy[len] = '\0';
  return copy;
}

static void destroy_record(struct S* record) {
  if (record == NULL) return;
  free(record->func);
  record->func = NULL;
}

static MM_log_cb log = NULL;

enum log_level_e { log_info = 0, log_warn, log_error, log_trace };

static void log_msg(enum log_level_e level, const char* file, int line,
                    const char* fmt, ...) {
  if (!log) return;
  if (level == log_trace && !trace_enabled) return;

  static const char* const level_strs[] = {
      "[MEMMON][INFO]", "[MEMMON][WARN]", "[MEMMON][ERROR]", "[MEMMON][TRACE]"};

  char str[1024];

  // 1. Write the prefix first
  int prefix_len =
      snprintf(str, sizeof(str), "%s %s:%d: ", level_strs[level], file, line);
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

void MM_init(MM_log_cb log_cb, int enable_trace) {
  log = log_cb;
  trace_enabled = enable_trace > 0 ? 1 : 0;
  ensure_allocator();
}

void* MM_new(size_t size, const char* func, int line) {
  ensure_allocator();

  void* ptr = malloc(size);
  if (ptr == NULL) {
    log_msg(log_error, __FILE__, __LINE__, "Failed to allocate memory");
    return NULL;
  }

  char* func_copy = copy_str(func);
  if (func_copy == NULL) {
    log_msg(log_error, __FILE__, __LINE__,
            "Failed to record function name at %p", ptr);
    free(ptr);
    return NULL;
  }

  struct S record = {ptr, size, fnv1a(&ptr, sizeof(ptr)), func_copy, line};

  struct S* existing = ht_lookup(&allocs, &ptr);
  if (existing != NULL) {
    destroy_record(existing);
  }

  int insert_result = inited ? ht_insert(&allocs, &ptr, &record) : HT_ERROR;
  if (insert_result != HT_INSERTED && insert_result != HT_UPDATED) {
    log_msg(log_error, __FILE__, __LINE__, "Failed to record allocation at %p",
            ptr);
    destroy_record(&record);
    free(ptr);
    return NULL;
  }

  if (trace_enabled) {
    log_msg(log_trace, func, line, "%zu bytes allocated successfully", size);
  }
  return ptr;
}

void MM_free(void* ptr, const char* func, int line) {
  if (ptr == NULL) return;
  ensure_allocator();

  struct S* record = ht_lookup(&allocs, &ptr);
  if (record == NULL) {
    log_msg(log_warn, func, line, "Attempted to free untracked pointer %p",
            ptr);
  } else {
    size_t size = record->size;
    destroy_record(record);
    ht_erase(&allocs, &ptr);
    log_msg(log_trace, func, line, "%zu bytes freed successfully", size);
    free(ptr);
  }
}

void MM_log_stats() {
  if (!inited || ht_is_empty(&allocs)) {
    log_msg(log_info, __FILE__, __LINE__, "No memory leaks detected");
    return;
  }

  size_t total_leaked = 0;
  for (size_t chain = 0; chain < allocs.capacity; ++chain) {
    for (HTNode* node = allocs.nodes[chain]; node; node = node->next) {
      struct S* record = (struct S*)node->value;
      log_msg(log_warn, record->func, record->line, "Memory leak: %zu bytes",
              record->size);
      total_leaked += record->size;
    }
  }
  log_msg(log_info, __FILE__, __LINE__, "Total leaked memory: %zu bytes",
          total_leaked);
}

void MM_term(void) {
  if (!inited) return;
  for (size_t chain = 0; chain < allocs.capacity; ++chain) {
    for (HTNode* node = allocs.nodes[chain]; node; node = node->next) {
      destroy_record((struct S*)node->value);
    }
  }
  ht_destroy(&allocs);
  inited = 0;
}
