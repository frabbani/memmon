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

  printf("STATUS:\n");
  MM_log_stats();
  printf("END STATUS\n");

  // Log memory stats after all blocks have been freed (should show no allocated
  // blocks)
  mmfree(leaked);
  printf("STATUS:\n");
  MM_log_stats();
  printf("END STATUS\n");
}

void loop_test() {
  int K = 10;

  void* ptr_list = mmnew(K * sizeof(void*));
  for (int i = 0; i < K; ++i) {
    ((void**)ptr_list)[i] = mmnew(128);
  }
  for (int i = 0; i < K; ++i) {
    mmfree(((void**)ptr_list)[i]);
  }
  printf("STATUS:\n");
  MM_log_stats();
  printf("END STATUS\n");

  mmfree(ptr_list);

  printf("STATUS:\n");
  MM_log_stats();
  printf("END STATUS\n");
}

int main(int argc, char* argv[]) {
  printf("hello %s!\n", argv[0]);

  // Initialize monitor with trace enabled
  MM_init(print_func, 1);

  printf("simple test:\n");
  simple_test();
  printf("end simple test\n");

  printf("loop test:\n");
  loop_test();
  printf("end loop test\n");

  // Terminate monitor
  MM_term();
  printf("goodbye %s!\n", argv[0]);
  return 0;
}