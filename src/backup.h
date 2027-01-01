// Snapshots of the files a user edits, in <user folder>/backups/<time>/.
#pragma once
#include "rime.h"
enum { AUTO_BACKUPS = 20 };
const char *backup_make(const Env *e, const char *label, char **name);
const char *backup_auto(const Env *e);          // no label; only the newest AUTO_BACKUPS of these stay
Val *backup_list(const Env *e);                 // newest first
Val *backup_files(const Env *e, const char *name);
const char *backup_restore(const Env *e, const char *name, const Strs *only);  // only NULL: all
const char *backup_delete(const Env *e, const char *name);
const char *backup_diff(const Env *e, const char *name, const char *file, Val **rows);
Val *diff_lines(const char *a, const char *b);  // [[kind, left no, right no, left, right]]
