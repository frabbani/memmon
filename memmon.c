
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

static void log_internal(const char* fmt, ...) {
  if (!log) return;

  const char* level_str = log_level_str(log_status);

  char str[1024];

  // 1. Write the prefix first
  int prefix_len = snprintf(str, sizeof(str), "%s ", level_str);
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

static void ensure_allocator(void) {
  if (inited) return;
  log_internal("Memory monitor initialized");
  if (ht_setup(&allocs, sizeof(void*), sizeof(struct record_s),
               HT_MINIMUM_CAPACITY) == HT_SUCCESS) {
    allocs.hash = fnv1a;
    inited = 1;
  }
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
  ensure_allocator();
}

void* MM_new(size_t size, const char* file, const char* func, int line) {
  ensure_allocator();

  void* ptr = malloc(size);
  if (ptr == NULL) {
    log_msg(log_error, file, func, line, "Failed to allocate memory");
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
            "means you probablyused free() somewhere dude...",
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
  ensure_allocator();

  char fromtag[256], tag[256];
  set_tag(tag, file, func, line);
  struct record_s* record = ht_lookup(&allocs, &ptr);
  if (record == NULL) {
    log_msg(log_warn, tag, "Attempted to free untracked pointer %p", ptr);
  } else {
    size_t size = record->size;
    memcpy(fromtag, record->tag, sizeof(fromtag));
    destroy_record(record);
    ht_erase(&allocs, &ptr);
    log_msg(log_trace, tag, "%zu bytes freed (alloc call %s)", size, fromtag);
    free(ptr);
  }
}

void MM_log_stats() {
  if (!inited || ht_is_empty(&allocs)) {
    log_internal("All memory freed");
    return;
  }

  size_t total_leaked = 0;
  for (size_t chain = 0; chain < allocs.capacity; ++chain) {
    for (HTNode* node = allocs.nodes[chain]; node; node = node->next) {
      struct record_s* rec = (struct record_s*)node->value;
      log_msg(log_info, rec->tag, "%zu bytes still in use", rec->size);
      total_leaked += rec->size;
    }
  }
  log_internal("%zu total bytes still in use", total_leaked);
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
  log_internal("Memory monitor terminated");
}
