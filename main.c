#include <stdio.h>

// Select monitor allocator instead of standard malloc/free
#define MEMMON
#include "memmon.h"

// Callback function for printing memory monitor log messages
static void print_func(const char* line) {
#ifdef MEMMON
  printf(" %s\n", line);
#endif
}

void simple_test() {
  void* freed = mmnew(128);
  void* leaked = mmnew(256);
  printf("---------------\n");

  // Log memory stats after freeing one block (report leaked block is still
  // allocated)
  mmfree(freed);
  MM_log_stats();
  printf("---------------\n");

  // Log memory stats after all blocks have been freed (should show no allocated
  // blocks)
  mmfree(leaked);
  MM_log_stats();
}

void loop_test() {
  int K = 10;

  void* ptr_list = mmnew(K * sizeof(void*));
  printf("---------------\n");
  for (int i = 0; i < K; ++i) {
    ((void**)ptr_list)[i] = mmnew(128);
  }
  printf("---------------\n");

  for (int i = 0; i < K; ++i) {
    mmfree(((void**)ptr_list)[i]);
  }
  printf("---------------\n");

  MM_log_stats();
  printf("---------------\n");
  mmfree(ptr_list);
  MM_log_stats();
}

int main(int argc, char* argv[]) {
  printf("hello %s!\n", argv[0]);

  // Initialize monitor with trace enabled
  MM_init(print_func, 1);

  // Test and log memory usage
  printf("+++++++++++++++\n");
  simple_test();
  printf("+++++++++++++++\n");
  printf("+++++++++++++++\n");
  loop_test();
  printf("+++++++++++++++\n");

  // Terminate monitor
  MM_term();
  printf("goodbye %s!\n", argv[0]);
  return 0;
}