#include "api.h"
#include "backup.h"
#include "dict.h"
#include "pack.h"
#include "panel.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char kVersion[] = "2.0.5-cosmo.1";
bool g_quit;

// ---- the one long task that may run beside the page

static pthread_mutex_t s_mu = PTHREAD_MUTEX_INITIALIZER;
static struct {
  bool running; int id; char kind[32], arg[64], front[16];
  char *log[64]; int n; char *err, *result;  // malloc'ed: read by the other thread
  long long want; char file[1024];
} J;

static void say(const char *line) {
  pthread_mutex_lock(&s_mu);
  if (J.n == 64) { free(J.log[0]); memmove(J.log, J.log + 1, 63 * sizeof *J.log); J.n--; }
  J.log[J.n++] = strdup(line);
  pthread_mutex_unlock(&s_mu);
}
static Val *deploy_result(const Deploy *d) {
  Val *r = vmap(); size_t n = strlen(d->log);
  put(r, "ok", vbool(d->ok)); put(r, "skipped", vbool(d->skipped)); put(r, "error", d->err ? vstr(d->err) : vnull());
  put(r, "issues", d->issues ? d->issues : vlist()); put(r, "failed", vstrs(&d->failed));
  const char *t = d->log + (n > 20000 ? n - 20000 : 0);
  while ((*t & 0xC0) == 0x80) t++;
  put(r, "log", vstr(t));
  return r;
}
static void *work(void *u) {
  Env e = env_pick(J.front); const char *err = 0; Val *r = vmap();
  if (EQ(J.kind, "install")) err = pack_install(&e, J.arg, say);
  else if (EQ(J.kind, "remove")) err = pack_remove(&e, J.arg);
  if (!err) { Deploy d = env_deploy(&e, say); r = deploy_result(&d); }
  pthread_mutex_lock(&s_mu);
  J.err = err ? strdup(err) : 0; J.result = strdup(json(r)); J.running = false;
  pthread_mutex_unlock(&s_mu);
  arena_reset();
  return 0;
}
bool api_busy(void) { pthread_mutex_lock(&s_mu); bool b = J.running; pthread_mutex_unlock(&s_mu); return b; }
static const char *start(const Env *e, const char *kind, const char *arg) {
  if (api_busy()) return "error.busy";
  for (int i = 0; i < J.n; i++) free(J.log[i]);
  free(J.err); free(J.result); J.err = J.result = 0; J.n = 0; J.id++;
  snprintf(J.kind, sizeof J.kind, "%s", kind); snprintf(J.arg, sizeof J.arg, "%s", arg); snprintf(J.front, sizeof J.front, "%s", e->id);
  snprintf(J.file, sizeof J.file, "%s", pack_download_path(e));
  J.running = true;
  pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 1 << 20);
  int rc = pthread_create(&t, &a, work, 0);
  pthread_attr_destroy(&a);
  if (rc) { J.running = false; return "error.thread"; }
  return 0;
}
static Val *job(void) {
  Val *r = vmap(), *l = vlist();
  pthread_mutex_lock(&s_mu);
  put(r, "id", vint(J.id)); put(r, "running", vbool(J.running)); put(r, "kind", vstr(J.kind)); put(r, "arg", vstr(J.arg));
  for (int i = 0; i < J.n; i++) push(l, vstr(dups(J.log[i])));
  put(r, "error", J.err ? vstr(dups(J.err)) : vnull());
  Val *v = J.result ? json_parse(J.result, 0) : 0;
  long long got = J.running ? file_size(J.file) : -1;
  pthread_mutex_unlock(&s_mu);
  put(r, "log", l); put(r, "result", v ? v : vnull()); put(r, "bytes", vint(got));
  return r;
}

// ---- small things

static int cmp(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
static Val *fonts(void) {
  Strs r = {0}; char *out = "";
  if (host_os() == OS_WINDOWS) {
    const char *keys[] = {"HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts", "HKCU\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts"};
    for (int k = 0; k < 2; k++) {
      if (run((char *[]){"reg", "query", (char *)keys[k], 0}, &out, 10)) continue;
      Strs l = ssplit(out, '\n');
      for (int i = 0; i < l.n; i++) { char *p = strstr(l.v[i], "    REG_SZ"); if (!p) continue; char *n = trim(dupn(l.v[i], p - l.v[i])), *q = strstr(n, " ("); if (q) *q = 0; spush(&r, n); }
    }
  } else if (find_program("fc-list") && !run((char *[]){"fc-list", "--format", "%{family[0]}\n", 0}, &out, 15)) {
    Strs l = ssplit(out, '\n');
    for (int i = 0; i < l.n; i++) if (*trim(l.v[i])) spush(&r, trim(l.v[i]));
  }
  if (r.n) qsort(r.v, r.n, sizeof *r.v, cmp);
  Strs u = {0}; for (int i = 0; i < r.n; i++) if (!u.n || !EQ(u.v[u.n - 1], r.v[i])) spush(&u, r.v[i]);
  return vstrs(&u);
}
static const char *open_dir(const Env *e) {
  if (!is_dir(e->user)) return "error.noUserDir";
  Os os = host_os();
  const char *prog = os == OS_MAC ? "open" : os == OS_WINDOWS ? "explorer.exe" : "xdg-open";
  const char *p = os == OS_WINDOWS ? replace_all(e->user, "/", "\\") : e->user;
  return run_detached((char *[]){(char *)prog, (char *)p, 0}) ? fmt("error.commandFailed|%s|-1", prog) : 0;
}
static Val *custom_files(const Env *e) {  // every patch file, and whether Rime can read it
  Val *r = vlist(); Strs l = list_dir(e->user);
  for (int i = 0; i < l.n; i++) {
    if (!ends(l.v[i], ".custom.yaml")) continue;
    Custom c = custom_load(user_path(e, l.v[i])); char *t = read_file(c.path, 0); int spaces = 0;
    if (t) fix_indent_spaces(t, &spaces);
    Val *v = vmap(); put(v, "file", vstr(l.v[i])); put(v, "text", vstr(t ? t : "")); put(v, "error", c.err ? vstr(c.err) : vnull()); put(v, "badSpaces", vint(spaces));
    push(r, v);
  }
  return r;
}
static const char *raw_write(const Env *e, const char *file, const char *text) {
  if (!safe_name(file) || !ends(file, ".custom.yaml")) return "error.badName";
  const char *err; Val *v = yaml_load(text, &err);
  if (!v) return fmt("error.yaml|%s", err);
  if (v->t != V_MAP && v->t != V_NULL) return "error.yaml.notMapping";
  Val *p = get(v, "patch");
  if (p && p->t != V_MAP && p->t != V_NULL) return "error.yaml.notMapping";
  if ((err = mkdirs(e->user)) || (err = backup_auto(e)) || (err = backup_bak(user_path(e, file)))) return err;
  return write_text(user_path(e, file), text);
}

// ---- the requests

static Val *one(const char *k, Val *v) { Val *r = vmap(); put(r, k, v); return r; }

Val *api(const char *method, const char *path, const Val *b, const char **err) {
  Env env = env_pick(str(get(b, "frontend"), 0)); const Env *e = &env;
  Val *r = vmap(); *err = 0;
  const char *name = str(get(b, "name"), ""), *id = str(get(b, "id"), "");
  bool post = EQ(method, "POST");
#define ON(p) if (post && EQ(path, p))
  // Reading. These are posts too, so that each can name the input method it is about.
  ON("/api/state") return panel_state(e);
  ON("/api/job") return job();
  ON("/api/ping") return r;
  ON("/api/fonts") return one("fonts", fonts());
  ON("/api/dicts") return dict_list(e);
  ON("/api/dict/load") { Val *rows = 0; *err = dict_load(e, name, &rows); return rows ? one("rows", rows) : r; }
  ON("/api/pinyin") return one("pinyin", vstr(pinyin_of(str(get(b, "word"), ""))));
  ON("/api/backups") return one("backups", backup_list(e));
  ON("/api/backup/files") return one("files", backup_files(e, name));
  ON("/api/backup/diff") { Val *rows = 0; *err = backup_diff(e, name, str(get(b, "file"), ""), &rows); return rows ? one("rows", rows) : r; }
  ON("/api/sync/info") return sync_info(e);
  ON("/api/packages") return one("packages", pack_list(e));
  ON("/api/packages/check") return pack_check(e);
  ON("/api/releases") return releases_check(e);
  ON("/api/files") return one("files", custom_files(e));
  ON("/api/preview") { Val *plan = 0; *err = panel_plan(e, b, &plan); return plan ? one("plan", plan) : r; }
  ON("/api/scheme/import") { Val *s = scheme_import(e, str(get(b, "text"), ""), err); return s ? one("scheme", s) : r; }
  ON("/api/scheme/export") return one("text", vstr(scheme_export(get(b, "scheme"))));
  ON("/api/correction/export") return one("text", vstr(correction_text(e)));
  ON("/api/open") { *err = open_dir(e); return r; }
  ON("/api/quit") { if (api_busy()) *err = "error.busy"; else g_quit = true; return r; }

  // Writing. Never beside a running deployment: it reads the same files.
  if (api_busy()) { *err = "error.busy"; return r; }
  ON("/api/apply") {
    bool changed = false;
    if ((*err = panel_apply(e, b, &changed))) return r;
    put(r, "changed", vbool(changed));
    if (truth(get(b, "deploy"), true)) *err = start(e, "deploy", "");
    return r;
  }
  ON("/api/deploy") { *err = start(e, "deploy", ""); return r; }
  ON("/api/package/install") { *err = start(e, "install", id); return r; }
  ON("/api/package/remove") { *err = start(e, "remove", id); return r; }
  ON("/api/dict/save") { *err = dict_save(e, name, get(b, "rows")); return r; }
  ON("/api/dict/forget") { *err = learned_remove(e, name); return r; }
  ON("/api/scheme/save") { char *nid = 0; *err = scheme_save(e, get(b, "scheme"), &nid); return nid ? one("id", vstr(nid)) : r; }
  ON("/api/scheme/remove") { *err = scheme_remove(e, id); return r; }
  ON("/api/scheme/enable") { *err = scheme_enable(e, id, truth(get(b, "on"), false)); return r; }
  ON("/api/correction/import") { *err = correction_import(e, str(get(b, "text"), "")); return r; }
  ON("/api/correction/restore") { *err = correction_restore(e); return r; }
  ON("/api/backup/make") { char *n = 0; *err = backup_make(e, str(get(b, "label"), "manual"), &n); return n ? one("name", vstr(n)) : r; }
  ON("/api/backup/restore") { Strs f = strs(get(b, "files")); *err = backup_restore(e, name, get(b, "files") ? &f : 0); return r; }
  ON("/api/backup/delete") { *err = backup_delete(e, name); return r; }
  ON("/api/sync/set") { *err = sync_set(e, id, str(get(b, "dir"), "")); return r; }
  ON("/api/sync/run") { *err = env_sync(e); return r; }
  ON("/api/restart") { *err = env_restart(e); return r; }
  ON("/api/ascii") { *err = env_ascii(e, truth(get(b, "on"), false)); return r; }
  ON("/api/schema/delete") {
    if (!good_id(id)) { *err = "error.badName"; return r; }
    char *p = user_path(e, fmt("%s.schema.yaml", id));
    *err = exists(p) ? move_to_trash(e, p) : "error.unreadable";
    return r;
  }
  ON("/api/file/write") { *err = raw_write(e, str(get(b, "file"), ""), str(get(b, "text"), "")); return r; }
  ON("/api/reset/managed") { *err = panel_reset_managed(e); return r; }
  ON("/api/reset/ice") { *err = panel_reset_ice(e); return r; }
  ON("/api/reset/all") { int n = 0; *err = panel_reset_all(e, &n); return one("count", vint(n)); }
  ON("/api/fix-spaces") { int n = 0; *err = panel_fix_spaces(e, &n); return one("count", vint(n)); }
  *err = "error.notFound";
  return r;
}
