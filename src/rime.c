#include "rime.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

EnvOpts g_envopts;

static const char *env_dir(const char *name) {
  const char *s = getenv(name);
  return s && *s ? replace_all(s, "\\", "/") : 0;
}
static const char *home(void) {
  const char *h = env_dir("HOME");
  if (!h) h = env_dir("USERPROFILE");
  return h ? h : ".";
}

// ---- who is there

static const char *mac_version(const char *app) {  // from an XML Info.plist
  char *t = read_file(join(app, "Contents/Info.plist"), 0), *p = t ? strstr(t, "CFBundleShortVersionString") : 0;
  if (p && (p = strstr(p, "<string>"))) { p += 8; char *e = strchr(p, '<'); if (e) return dupn(p, e - p); }
  return 0;
}

static Env squirrel(void) {
  Env e = {.id = "squirrel", .name = "Squirrel", .config = "squirrel", .user = join(home(), "Library/Rime")};
  const char *apps[] = {"/Library/Input Methods/Squirrel.app", join(home(), "Library/Input Methods/Squirrel.app")};
  for (int i = 0; i < 2; i++) {
    if (!is_dir(apps[i])) continue;
    e.installed = true;
    e.tool = join(apps[i], "Contents/MacOS/Squirrel");
    e.shared = join(apps[i], "Contents/SharedSupport");
    e.version = mac_version(apps[i]);
    break;
  }
  return e;
}

static Env weasel(void) {
  const char *ad = env_dir("APPDATA");
  Env e = {.id = "weasel", .name = "Weasel", .config = "weasel", .user = join(ad ? ad : join(home(), "AppData/Roaming"), "Rime")};
  char *out;
  if (host_os() == OS_WINDOWS &&
      !run((char *[]){"reg", "query", "HKCU\\Software\\Rime\\Weasel", "/v", "RimeUserDir", 0}, &out, 5)) {
    char *p = strstr(out, "REG_SZ");
    if (p) {
      p += 6;
      char *v = trim(dupn(p, strcspn(p, "\r\n")));
      if (*v) e.user = replace_all(v, "\\", "/");
    }
  }
  const char *roots[] = {env_dir("ProgramFiles"), env_dir("ProgramFiles(x86)"), "C:/Program Files", "C:/Program Files (x86)"};
  for (int i = 0; i < 4 && !e.installed; i++) {
    if (!roots[i]) continue;
    char *rime = join(roots[i], "Rime");
    Strs l = list_dir(rime);
    for (int k = l.n - 1; k >= 0; k--) {
      char *tool = fmt("%s/%s/WeaselDeployer.exe", rime, l.v[k]);
      if (!starts(l.v[k], "weasel") || !exists(tool)) continue;
      e.installed = true; e.tool = tool; e.shared = fmt("%s/%s/data", rime, l.v[k]);
      if (starts(l.v[k], "weasel-")) e.version = l.v[k] + 7;
      break;
    }
  }
  return e;
}

static const char *first_dir(const char *const *d) {
  for (; *d; d++) if (is_dir(*d)) return *d;
  return 0;
}
static const char *linux_shared(void) {
  return first_dir((const char *const[]){"/usr/share/rime-data", "/usr/local/share/rime-data",
    "/run/current-system/sw/share/rime-data", "/app/share/rime-data", 0});
}
static Env fcitx5(void) {
  const char *x = env_dir("XDG_DATA_HOME");
  Env e = {.id = "fcitx5", .name = "fcitx5-rime", .user = join(x ? x : join(home(), ".local/share"), "fcitx5/rime")};
  e.installed = exists("/usr/share/fcitx5/addon/rime.conf") || exists("/usr/local/share/fcitx5/addon/rime.conf");
  e.shared = linux_shared();
  e.tool = find_program("rime_deployer");
  return e;
}
static Env ibus(void) {
  const char *x = join(home(), ".config");  // ibus-rime itself does not look at XDG_CONFIG_HOME
  Env e = {.id = "ibus", .name = "ibus-rime", .config = "ibus_rime", .user = join(x, "ibus/rime")};
  e.installed = exists("/usr/share/ibus/component/rime.xml") || exists("/usr/local/share/ibus/component/rime.xml");
  e.shared = linux_shared();
  e.tool = find_program("rime_deployer");
  return e;
}

int env_all(Env out[4]) {
  int n = 0;
  Env all[4] = {squirrel(), weasel(), fcitx5(), ibus()};
  Os os = host_os();
  for (int i = 0; i < 4; i++) {
    bool here = i == 0 ? os == OS_MAC : i == 1 ? os == OS_WINDOWS : os == OS_LINUX || os == OS_BSD;
    if (g_envopts.frontend ? EQ(g_envopts.frontend, all[i].id) : here) out[n++] = all[i];
  }
  if (!n) out[n++] = all[0];
  if (n == 2 && !out[0].installed && (out[1].installed || (!is_dir(out[0].user) && is_dir(out[1].user)))) {
    Env t = out[0]; out[0] = out[1]; out[1] = t;
  }
  for (int i = 0; i < n; i++) {
    if (g_envopts.user) { out[i].user = replace_all(g_envopts.user, "\\", "/"); out[i].custom = true; }
    if (g_envopts.shared) { out[i].shared = replace_all(g_envopts.shared, "\\", "/"); out[i].custom = true; }
  }
  return n;
}
Env env_pick(const char *id) {
  Env a[4]; int n = env_all(a);
  for (int i = 0; i < n; i++) if (id && EQ(a[i].id, id)) return a[i];
  return a[0];
}

// ---- files

char *user_path(const Env *e, const char *name) { return join(e->user, name); }

static Val *load_map(const char *path) {
  char *t = read_file(path, 0);
  Val *v = t ? yaml_load(t, 0) : 0;
  return v && v->t == V_MAP ? v : 0;
}
Val *factory_yaml(const Env *e, const char *name) {
  Val *v = load_map(user_path(e, name));
  if (!v && e->shared) v = load_map(join(e->shared, name));
  return v ? v : vmap();
}
Val *frontend_yaml(const Env *e) {
  if (!e->config) return vmap();
  // Rime takes the user's own copy whole, if there is one (Rime Ice brings such files).
  const char *name = fmt("%s.yaml", e->config);
  Val *v = factory_yaml(e, name);
  if (!v->n) { char *t = resource(fmt("data/%s", name), 0); v = t ? yaml_load(t, 0) : 0; }
  return v && v->t == V_MAP ? v : vmap();
}

bool good_id(const char *s) {
  if (!*s || *s == '.' || strlen(s) > 120) return false;
  for (; *s; s++) if (!isalnum((unsigned char)*s) && !strchr("_-.", *s)) return false;
  return true;
}
bool schema_source(const Env *e, const char *id) {
  const char *f = fmt("%s.schema.yaml", id);
  return exists(user_path(e, f)) || (e->shared && exists(join(e->shared, f)));
}

static Val *schema_info(const char *dir, const char *file, bool user) {
  Val *r = vmap();
  char *id = dupn(file, strlen(file) - strlen(".schema.yaml"));
  char *t = read_file(join(dir, file), 0);
  Val *s = 0;
  if (t) {  // only the head: the rest may use more than a plain reader knows
    Buf b = {0}; Strs l = ssplit(t, '\n');
    for (int i = 0; i < l.n && !starts(l.v[i], "switches:") && !starts(l.v[i], "engine:"); i++) { bputs(&b, l.v[i]); bputc(&b, '\n'); }
    s = get(yaml_load(bstr(&b), 0), "schema");
  }
  put(r, "id", vstr(str(get(s, "schema_id"), id)));
  put(r, "name", vstr(str(get(s, "name"), id)));
  put(r, "version", vstr(str(get(s, "version"), "")));
  Val *a = get(s, "author"); Strs al = strs(a);
  put(r, "author", vstr(a && a->t == V_LIST ? sjoin(&al, "、") : str(a, "")));
  put(r, "description", vstr(trim(str(get(s, "description"), ""))));
  put(r, "user", vbool(user));
  return r;
}
static int by_name(const void *a, const void *b) {
  return strcmp(str(get(*(Val **)a, "name"), ""), str(get(*(Val **)b, "name"), ""));
}
Val *schema_list(const Env *e) {
  Val *found = vmap(), *r = vlist();
  const char *dirs[] = {e->shared, e->user};
  for (int d = 0; d < 2; d++) {
    if (!dirs[d]) continue;
    Strs l = list_dir(dirs[d]);
    for (int i = 0; i < l.n; i++) {
      if (!ends(l.v[i], ".schema.yaml") || l.v[i][0] == '.') continue;
      Val *s = schema_info(dirs[d], l.v[i], d == 1);
      if (good_id(str(get(s, "id"), ""))) put(found, str(get(s, "id"), ""), s);
    }
  }
  for (int i = 0; i < found->n; i++) push(r, found->v[i]);
  if (r->n) qsort(r->v, r->n, sizeof *r->v, by_name);
  return r;
}

// ---- deploying

// yaml-cpp's messages in librime's log. Older versions of librime do not say which file they mean
// ("Error parsing YAML: yaml-cpp: ..."); such an entry has an empty path. Each error is told once.
Val *parse_build_errors(const char *log) {
  Val *r = vlist(); Strs l = ssplit(log, '\n'), seen = {0};
  for (int i = 0; i < l.n; i++) {
    char *p = strstr(l.v[i], "Error parsing YAML"), *path = "", *m;
    int line, col, used = 0;
    if (!p) continue;
    p += strlen("Error parsing YAML");
    if (starts(p, " \"")) {
      char *q = strchr(p += 2, '"');
      if (!q) continue;
      path = replace_all(replace_all(dupn(p, q - p), "\\", "/"), "/./", "/"); p = q;
    }
    m = strstr(p, "error at line ");
    if (!m || sscanf(m, "error at line %d, column %d:%n", &line, &col, &used) != 2 || !used) continue;
    char *key = fmt("%s|%s", path, m); bool again = false;
    for (int j = 0; j < seen.n; j++) again |= EQ(seen.v[j], key);
    if (again) continue;
    spush(&seen, key);
    Val *v = vmap();
    put(v, "file", vstr(basename_of(path))); put(v, "path", vstr(path));
    put(v, "line", vint(line)); put(v, "column", vint(col)); put(v, "message", vstr(trim(m + used)));
    push(r, v);
  }
  return r;
}

// Names the file of each error that came without one: the user's files that do not parse, in order.
static void name_build_errors(const Env *e, Val *issues) {
  Strs l = list_dir(e->user), broken = {0}; int k = 0; bool any = false;
  for (int i = 0; i < issues->n; i++) any |= !*str(get(issues->v[i], "path"), "");
  for (int i = 0; any && i < l.n; i++)
    if (ends(l.v[i], ".yaml") && !ends(l.v[i], ".dict.yaml") && custom_load(user_path(e, l.v[i])).err) spush(&broken, l.v[i]);
  for (int i = 0; i < issues->n; i++) {
    if (*str(get(issues->v[i], "path"), "") || !broken.n) continue;
    const char *f = broken.v[k < broken.n ? k++ : broken.n - 1];
    put(issues->v[i], "file", vstr(f)); put(issues->v[i], "path", vstr(user_path(e, f)));
  }
}

static Strs enabled_schemas(const Env *e) {
  Custom c = custom_load(user_path(e, "default.custom.yaml"));
  Val *l = custom_get(&c, "schema_list");
  if (!l) l = get(factory_yaml(e, "default.yaml"), "schema_list");
  Strs r = {0};
  for (int i = 0; l && l->t == V_LIST && i < l->n; i++) {
    const char *id = l->v[i]->t == V_MAP ? str(get(l->v[i], "schema"), 0) : str(l->v[i], 0);
    if (id) spush(&r, id);
  }
  return r;
}

// fcitx5 deploys by itself when this "setting" is set (fcitx5-rime, RimeEngine::setSubConfig).
static int fcitx5_ask(const char *what) {
  char *uri = fmt("fcitx://config/addon/rime/%s", what);
  if (!run((char *[]){"busctl", "--user", "call", "org.fcitx.Fcitx5", "/controller", "org.fcitx.Fcitx.Controller1",
                      "SetConfig", "sv", uri, "s", "", 0}, 0, 20)) return 0;
  return run((char *[]){"dbus-send", "--session", "--print-reply", "--dest=org.fcitx.Fcitx5", "/controller",
                        "org.fcitx.Fcitx.Controller1.SetConfig", fmt("string:%s", uri), "variant:string:", 0}, 0, 20);
}

static char *newest_log(const char *dir) {  // Weasel writes its log to a file
  Strs l = list_dir(dir); const char *best = 0; time_t t = 0;
  for (int i = 0; i < l.n; i++) {
    char *p = join(dir, l.v[i]); time_t m = file_mtime(p);
    if (strstr(l.v[i], "INFO") && m >= t && !is_dir(p)) { t = m; best = p; }
  }
  char *s = best ? read_file(best, 0) : 0;
  return s ? s : "";
}

Deploy env_deploy(const Env *e, void (*say)(const char *)) {
  Deploy d = {.ok = true, .log = "", .issues = vlist()};
  Strs on = enabled_schemas(e), missing = {0};
  for (int i = 0; i < on.n; i++) if (!schema_source(e, on.v[i])) spush(&missing, on.v[i]);
  if (missing.n) { d.ok = false; d.failed = missing; d.err = fmt("error.schemaSourcesMissing|%s", sjoin(&missing, ", ")); return d; }
  if (g_envopts.no_deploy || !e->tool || (e->custom && !ends(e->tool, "rime_deployer"))) { d.skipped = true; return d; }
  time_t start = time(0);
  int rc; char *log = "";
  if (say) say("status.deploying");
  if (EQ(e->id, "squirrel")) {
    rc = run((char *[]){(char *)e->tool, "--reload", 0}, &log, 30);
    d.log = log;
    d.ok = !rc;  // Squirrel builds in the background: nothing to look at yet
    if (rc) d.err = fmt("error.commandFailed|Squirrel --reload|%d", rc);
    return d;
  }
  if (EQ(e->id, "weasel")) {
    rc = run((char *[]){(char *)e->tool, "/deploy", 0}, &log, 600);
    const char *tmp = env_dir("TEMP");
    d.log = tmp ? newest_log(join(tmp, "rime.weasel")) : log;
  } else {
    if (!e->shared) { d.skipped = true; return d; }
    rc = run((char *[]){(char *)e->tool, "--build", (char *)e->user, (char *)e->shared, user_path(e, "build"), 0}, &log, 900);
    d.log = log;
  }
  d.issues = parse_build_errors(d.log);
  name_build_errors(e, d.issues);
  for (int i = 0; i < on.n; i++) {
    char *f = fmt("build/%s.schema.yaml", on.v[i]);
    if (!exists(user_path(e, f)) && !(e->shared && exists(join(e->shared, f)))) spush(&d.failed, on.v[i]);
  }
  (void)start;
  if (rc) { d.ok = false; d.err = fmt("error.commandFailed|%s|%d", basename_of(e->tool), rc); }
  else if (d.issues->n || d.failed.n) d.ok = false;
  if (!rc && !e->custom) {
    if (EQ(e->id, "fcitx5")) fcitx5_ask("deploy");
    if (EQ(e->id, "ibus") && !run((char *[]){"ibus", "engine", 0}, 0, 5)) run((char *[]){"ibus", "restart", 0}, 0, 20);
  }
  return d;
}

const char *env_sync(const Env *e) {
  if (e->custom || g_envopts.no_deploy) return "error.customFolder";
  int rc = -1;
  if (EQ(e->id, "fcitx5")) rc = fcitx5_ask("sync");
  else if (!e->tool) return "error.squirrelNotInstalled";
  else if (EQ(e->id, "squirrel")) rc = run((char *[]){(char *)e->tool, "--sync", 0}, 0, 60);
  else if (EQ(e->id, "weasel")) rc = run((char *[]){(char *)e->tool, "/sync", 0}, 0, 600);
  else return "error.noSync";  // ibus-rime can only be asked from its own menu
  return rc ? fmt("error.commandFailed|sync|%d", rc) : 0;
}

const char *env_restart(const Env *e) {
  if (e->custom || g_envopts.no_deploy) return "error.customFolder";
  int rc = -1;
  if (EQ(e->id, "squirrel") && e->tool) {
    run((char *[]){(char *)e->tool, "--quit", 0}, 0, 20);
    sleep(1);
    rc = run((char *[]){"open", dirname_of(dirname_of(dirname_of(e->tool))), 0}, 0, 20);
  } else if (EQ(e->id, "weasel") && e->tool) {
    char *srv = join(dirname_of(e->tool), "WeaselServer.exe");
    run((char *[]){srv, "/q", 0}, 0, 20);
    sleep(1);
    rc = run_detached((char *[]){srv, 0});
  } else if (EQ(e->id, "fcitx5")) {
    rc = run_detached((char *[]){"fcitx5", "-r", "-d", 0});
  } else if (EQ(e->id, "ibus")) {
    rc = run((char *[]){"ibus", "restart", 0}, 0, 20);
  }
  return rc ? fmt("error.commandFailed|restart|%d", rc) : 0;
}

const char *env_ascii(const Env *e, bool ascii) {
  if (e->custom || g_envopts.no_deploy) return "error.customFolder";
  int rc = -1;
  if (EQ(e->id, "squirrel") && e->tool) rc = run((char *[]){(char *)e->tool, ascii ? "--ascii" : "--nascii", 0}, 0, 20);
  else if (EQ(e->id, "weasel") && e->tool) rc = run((char *[]){join(dirname_of(e->tool), "WeaselServer.exe"), ascii ? "/ascii" : "/nascii", 0}, 0, 20);
  else return "error.notHere";
  return rc ? fmt("error.commandFailed|ascii|%d", rc) : 0;
}

const char *move_to_trash(const Env *e, const char *path) {
  const char *dir, *err;
  Os os = host_os();
  char *stamp = timestamp(time(0), "%Y%m%d-%H%M%S");
  const char *name = basename_of(path), *dot = strchr(name + 1, '.');
  if (os == OS_MAC) dir = join(home(), ".Trash");
  else if (os == OS_WINDOWS || e->custom) dir = user_path(e, ".squirrel-panel/trash");
  else { const char *x = env_dir("XDG_DATA_HOME"); dir = join(x ? x : join(home(), ".local/share"), "Trash/files"); }
  if ((err = mkdirs(dir))) return err;
  char *to = join(dir, name);
  if (exists(to)) to = join(dir, fmt("%.*s-%s%s", (int)(dot ? dot - name : (long)strlen(name)), name, stamp, dot ? dot : ""));
  if (ends(dir, "Trash/files")) {  // the freedesktop trash wants to know where it came from
    char *info = join(dirname_of(dir), "info");
    if ((err = mkdirs(info))) return err;
    Buf b = {0};
    for (const char *p = path; *p; p++) {
      if (isalnum((unsigned char)*p) || strchr("/._-~", *p)) bputc(&b, *p); else bprintf(&b, "%%%02X", (unsigned char)*p);
    }
    err = write_text(join(info, fmt("%s.trashinfo", basename_of(to))),
                     fmt("[Trash Info]\nPath=%s\nDeletionDate=%s\n", bstr(&b), timestamp(time(0), "%Y-%m-%dT%H:%M:%S")));
    if (err) return err;
  }
  if (!rename(path, to)) return 0;
  if (errno != EXDEV) return fmt("%s: %s", path, strerror(errno));
  return (err = copy_file(path, to)) ? err : remove_tree(path);
}
