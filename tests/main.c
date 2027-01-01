#include <stdlib.h>
#include "test.h"
int g_ok, g_bad;
void edit_tests(void); void panel_tests(void); void files_tests(void);
int main(int argc, char **argv) {
  g_argv0 = argv[0];
  if (!getenv("SQUIRREL_PANEL_RES")) setenv("SQUIRREL_PANEL_RES", ".", 1);  // run from the repository
  edit_tests(); arena_reset(); panel_tests(); arena_reset(); files_tests(); arena_reset();
  printf("%d checks passed, %d failed\n", g_ok, g_bad);
  return g_bad != 0;
}
