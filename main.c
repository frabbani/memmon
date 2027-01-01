#include <stdio.h>

#define MEMMON
#include "memmon.h"

static void pr(const char* line) { printf("%s\n", line); }

int main(int argc, char* argv[]) {
  printf("hello %s!\n", argv[0]);

  MM_init(pr, 1);

  void* freed = mmnew(128);
  void* leaked = mmnew(256);

  mmfree(freed);
  MM_log_stats();

  mmfree(leaked);
  MM_log_stats();

  MM_term();
  printf("goodbye %s!\n", argv[0]);
  return 0;
}