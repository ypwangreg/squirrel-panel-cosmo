#pragma once
#include <stdlib.h>
#include <unistd.h>
#include "../src/panel.h"
#include "test.h"
// A new empty Rime folder, and optionally the Rime Ice files in it.
static inline Env new_env(const char *front, bool ice) {
  char *d = fmt("%s/sp-test-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
  OK(mkdtemp(d));
  static char dir[512]; snprintf(dir, sizeof dir, "%s", d);
  g_envopts = (EnvOpts){.frontend = front, .user = dir, .shared = "/nonexistent", .no_deploy = true};
  Env e = env_pick(0);
  if (ice) { OK(!copy_file("tests/ice/default.yaml", user_path(&e, "default.yaml"))); OK(!copy_file("tests/ice/rime_ice.schema.yaml", user_path(&e, "rime_ice.schema.yaml"))); }
  return e;
}
static inline void end_env(const Env *e) { OK(strstr(e->user, "sp-test-") && !remove_tree(e->user)); }
static inline char *file(const Env *e, const char *n) { char *t = read_file(user_path(e, n), 0); return t ? t : "(no file)"; }
static inline void writef(const Env *e, const char *n, const char *t) { const char *r = write_text(user_path(e, n), t); OK(!r, "%s", r ? r : ""); }
#define GOOD(x) do { const char *r_ = (x); OK(!r_, "-- %s", r_ ? r_ : ""); } while (0)
