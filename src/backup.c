#include "backup.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static bool skipped(const char *rel) {
  static const char *const dirs[] = {"backups", "build", "cn_dicts", "en_dicts", "opencc", "__pycache__", "sync"};
  static const char *const tails[] = {".bak", ".gram", ".userdb", ".dict.yaml", ".schema.yaml", ".bin", ".tmp"};
  const char *b = basename_of(rel);
  if (b[0] == '.') return true;
  for (size_t i = 0; i < sizeof dirs / sizeof *dirs; i++) if (EQ(b, dirs[i])) return true;
  for (size_t i = 0; i < sizeof tails / sizeof *tails; i++) if (ends(b, tails[i])) return true;
  return false;
}
static void walk(const char *root, const char *rel, bool all, Strs *out) {
  Strs l = list_dir(*rel ? join(root, rel) : root);
  for (int i = 0; i < l.n; i++) {
    char *r = *rel ? fmt("%s/%s", rel, l.v[i]) : l.v[i], *p = join(root, r);
    if (!all && skipped(r)) continue;
    if (is_dir(p)) { if (!is_link(p)) walk(root, r, all, out); }
    else if (all || file_size(p) < 20 << 20) spush(out, r);
  }
}
static char *root_of(const Env *e) { return user_path(e, "backups"); }
static char *dir_of(const Env *e, const char *name) {
  if (!safe_name(name)) return 0;
  char *d = join(root_of(e), name);
  return exists(join(d, "manifest.json")) ? d : 0;
}

const char *backup_make(const Env *e, const char *label, char **name) {
  if (!is_dir(e->user)) return "error.noUserDir";
  Strs files = {0}; walk(e->user, "", false, &files);
  char *stamp = timestamp(time(0), "%Y%m%d-%H%M%S"), *n = stamp;
  for (int i = 2; exists(join(root_of(e), n)); i++) n = fmt("%s-%d", stamp, i);
  char *dir = join(root_of(e), n); const char *err = mkdirs(dir);
  if (err) return err;
  int count = 0; Strs lost = {0};
  for (int i = 0; i < files.n; i++) {
    char *to = join(dir, files.v[i]);
    if (mkdirs(dirname_of(to)) || copy_file(user_path(e, files.v[i]), to)) spush(&lost, files.v[i]); else count++;
  }
  Val *m = vmap();
  put(m, "createdAt", vstr(timestamp(time(0), "%Y-%m-%dT%H:%M:%S%z")));
  put(m, "label", vstr(label ? label : "")); put(m, "fileCount", vint(count));
  if ((err = write_text(join(dir, "manifest.json"), json(m)))) return err;
  if (name) *name = n;
  // A snapshot that misses a file must not pass for a whole one.
  return lost.n ? fmt("error.backupIncomplete|%s", sjoin(&lost, ", ")) : 0;
}
Val *backup_list(const Env *e) {
  Val *r = vlist(); Strs l = list_dir(root_of(e));
  for (int i = l.n - 1; i >= 0; i--) {
    char *d = dir_of(e, l.v[i]), *t = d ? read_file(join(d, "manifest.json"), 0) : 0;
    Val *m = t ? json_parse(t, 0) : 0;
    if (!m) continue;
    Val *v = vmap();
    put(v, "name", vstr(l.v[i])); put(v, "createdAt", vstr(str(get(m, "createdAt"), ""))); put(v, "label", vstr(str(get(m, "label"), "")));
    put(v, "files", vint((long long)num(get(m, "fileCount"), 0))); put(v, "size", vint(tree_size(d)));
    push(r, v);
  }
  return r;
}
const char *backup_auto(const Env *e) {
  const char *err = backup_make(e, 0, 0);
  if (err) return err;
  Val *l = backup_list(e); int autos = 0;
  for (int i = 0; i < l->n; i++) {
    if (*str(get(l->v[i], "label"), "")) continue;
    if (++autos > AUTO_BACKUPS) backup_delete(e, str(get(l->v[i], "name"), ""));
  }
  return 0;
}
Val *backup_files(const Env *e, const char *name) {
  Strs f = {0}, r = {0}; char *d = dir_of(e, name);
  if (d) walk(d, "", true, &f);
  for (int i = 0; i < f.n; i++) if (!EQ(f.v[i], "manifest.json")) spush(&r, f.v[i]);
  return vstrs(&r);
}
const char *backup_restore(const Env *e, const char *name, const Strs *only) {
  char *d = dir_of(e, name);
  if (!d) return "error.noBackup";
  Strs f = only ? *only : strs(backup_files(e, name));
  for (int i = 0; i < f.n; i++) if (!safe_rel(f.v[i]) || EQ(f.v[i], "manifest.json") || !exists(join(d, f.v[i]))) return "error.badName";
  const char *err = backup_auto(e);  // so that a restore can be taken back as well
  for (int i = 0; i < f.n && !err; i++) {
    char *to = user_path(e, f.v[i]); size_t n; char *t = read_file(join(d, f.v[i]), &n);
    if (!t) return "error.unreadable";
    if (!(err = mkdirs(dirname_of(to)))) err = write_file(to, t, n);
  }
  return err;
}
const char *backup_delete(const Env *e, const char *name) {
  char *d = dir_of(e, name);
  return d ? remove_tree(d) : "error.noBackup";
}

static void row(Val *out, const char *kind, int a, int b, const char *l, const char *r) {
  Val *v = vlist(); push(v, vstr(kind)); push(v, vint(a)); push(v, vint(b)); push(v, vstr(l)); push(v, vstr(r)); push(out, v);
}
Val *diff_lines(const char *at, const char *bt) {
  Val *out = vlist(); Strs a = ssplit(at, '\n'), b = ssplit(bt, '\n');
  if (a.n && !*a.v[a.n - 1]) a.n--;
  if (b.n && !*b.v[b.n - 1]) b.n--;
  int s = 0, t = 0;
  while (s < a.n && s < b.n && EQ(a.v[s], b.v[s])) s++;
  while (t < a.n - s && t < b.n - s && EQ(a.v[a.n - 1 - t], b.v[b.n - 1 - t])) t++;
  int n = a.n - s - t, m = b.n - s - t;
  for (int i = 0; i < s; i++) row(out, "=", i + 1, i + 1, a.v[i], b.v[i]);
  int i = 0, j = 0;
  if ((long long)n * m <= 16000000) {
    int w = m + 1, *L = A(sizeof(int) * (size_t)(n + 1) * w);  // longest common tails
    for (int x = n - 1; x >= 0; x--) for (int y = m - 1; y >= 0; y--)
      L[x * w + y] = EQ(a.v[s + x], b.v[s + y]) ? L[(x + 1) * w + y + 1] + 1 : L[(x + 1) * w + y] >= L[x * w + y + 1] ? L[(x + 1) * w + y] : L[x * w + y + 1];
    while (i < n && j < m) {
      if (EQ(a.v[s + i], b.v[s + j])) { row(out, "=", s + i + 1, s + j + 1, a.v[s + i], b.v[s + j]); i++; j++; }
      else if (L[(i + 1) * w + j] >= L[i * w + j + 1]) { row(out, "-", s + i + 1, 0, a.v[s + i], ""); i++; }
      else { row(out, "+", 0, s + j + 1, "", b.v[s + j]); j++; }
    }
  }
  for (; i < n; i++) row(out, "-", s + i + 1, 0, a.v[s + i], "");
  for (; j < m; j++) row(out, "+", 0, s + j + 1, "", b.v[s + j]);
  for (int k = t; k > 0; k--) row(out, "=", a.n - k + 1, b.n - k + 1, a.v[a.n - k], b.v[b.n - k]);
  return out;
}
const char *backup_diff(const Env *e, const char *name, const char *file, Val **rows) {
  char *d = dir_of(e, name);
  if (!d || !safe_rel(file)) return "error.noBackup";
  char *a = read_file(join(d, file), 0), *b = read_file(user_path(e, file), 0);
  *rows = diff_lines(a ? a : "", b ? b : "");
  return 0;
}
