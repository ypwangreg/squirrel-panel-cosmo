// Backups, word lists, sync settings, packages.
#include "../src/backup.h"
#include "../src/dict.h"
#include "../src/pack.h"
#include "../third_party/miniz/miniz.h"
#include "util.h"

static void quiet(const char *s) { (void)s; }

static void backups(void) {
  Env e = new_env("squirrel", true); char *n = 0;
  writef(&e, "a.custom.yaml", "patch:\n  x: 1\n"); GOOD(mkdirs(user_path(&e, "build"))); writef(&e, "build/b.yaml", "1"); GOOD(mkdirs(user_path(&e, "lua"))); writef(&e, "lua/f.lua", "--1");
  writef(&e, "w.dict.yaml", "x"); GOOD(backup_make(&e, "first", &n));
  Strs f = strs(backup_files(&e, n)); IS(sjoin(&f, " "), "a.custom.yaml default.yaml lua/f.lua");
  writef(&e, "a.custom.yaml", "patch:\n  x: 2\n  y: 3\n"); Val *d = 0; GOOD(backup_diff(&e, n, "a.custom.yaml", &d));
  IS(json(d), "[[\"=\",1,1,\"patch:\",\"patch:\"],[\"-\",2,0,\"  x: 1\",\"\"],[\"+\",0,2,\"\",\"  x: 2\"],[\"+\",0,3,\"\",\"  y: 3\"]]");
  writef(&e, "lua/f.lua", "--2"); Strs one = {0}; spush(&one, "a.custom.yaml"); GOOD(backup_restore(&e, n, &one));
  IS(file(&e, "a.custom.yaml"), "patch:\n  x: 1\n"); IS(file(&e, "lua/f.lua"), "--2"); GOOD(backup_restore(&e, n, 0)); IS(file(&e, "lua/f.lua"), "--1");
  spush(&one, "../a"); OK(backup_restore(&e, n, &one)); OK(backup_restore(&e, "..", 0)); OK(backup_delete(&e, "../")); OK(backup_diff(&e, n, "../../etc/passwd", &d));
  for (int i = 0; i < AUTO_BACKUPS + 3; i++) GOOD(backup_auto(&e));
  Val *l = backup_list(&e); OK(l->n == AUTO_BACKUPS + 1, "%d", l->n); GOOD(backup_delete(&e, n)); OK(backup_list(&e)->n == AUTO_BACKUPS);
  end_env(&e);
}

static void words(void) {
  Env e = new_env("squirrel", false); Val *r = 0;
  const char *t = "# Rime table\n#@/db_name\tcustom_phrase.txt\n#@/db_type\ttabledb\n\n你好\tnihao\t10\n世界\tshijie\nodd\ta\tb\tc\n";
  writef(&e, "custom_phrase.txt", t); GOOD(dict_load(&e, "custom_phrase.txt", &r)); GOOD(dict_save(&e, "custom_phrase.txt", r)); IS(file(&e, "custom_phrase.txt"), t); IS(file(&e, "custom_phrase.txt.bak"), t);
  Val *n = vmap(); put(n, "w", vstr("新")); put(n, "k", vstr("xin")); put(n, "n", vstr("")); push(r, n); push(r, vmap()); GOOD(dict_save(&e, "custom_phrase.txt", r)); IS(file(&e, "custom_phrase.txt"), fmt("%s新\txin\n", t));
  put(n, "w", vstr("a\nb")); OK(dict_save(&e, "custom_phrase.txt", r));
  Val *l = vlist(); put(n, "w", vstr("新")); push(l, n); GOOD(dict_save(&e, "custom_phrase_double.txt", l)); HAS(file(&e, "custom_phrase_double.txt"), "#@/db_type\ttabledb\n"); HAS(file(&e, "custom_phrase_double.txt"), "\n新\txin\n");
  t = "# my words\n---\nname: my\nversion: \"1\"\n...\n\n词\tci\t5\n字\n"; writef(&e, "my.dict.yaml", t); GOOD(dict_load(&e, "my.dict.yaml", &r)); IS(str(get(r->v[6], "w"), ""), "词"); IS(str(get(r->v[2], "c"), ""), "name: my");
  GOOD(dict_save(&e, "my.dict.yaml", r)); IS(file(&e, "my.dict.yaml"), t);
  OK(dict_load(&e, "../x.dict.yaml", &r)); OK(dict_save(&e, "default.yaml", r)); OK(dict_save(&e, "new.dict.yaml", r));
  GOOD(mkdirs(user_path(&e, "luna.userdb"))); writef(&e, "luna.userdb/1", "x"); HAS(json(dict_list(&e)), "luna.userdb"); GOOD(learned_remove(&e, "luna.userdb")); OK(!exists(user_path(&e, "luna.userdb")) && exists(user_path(&e, ".squirrel-panel/trash/luna.userdb/1")));
  IS(pinyin_of("你好"), "ni hao"); IS(pinyin_of("银行"), "yin hang"); IS(pinyin_of("绿"), "lv"); IS(pinyin_of("Vim编辑"), "vim bian ji"); IS(pinyin_of("你，好"), "ni hao"); IS(pinyin_of(""), "");
  GOOD(sync_set(&e, "my-mac", fmt("%s/shared", e.user))); HAS(file(&e, "installation.yaml"), "installation_id: my-mac\n"); GOOD(mkdirs(user_path(&e, "shared/other"))); HAS(json(sync_info(&e)), "\"other\"");
  writef(&e, "installation.yaml", "distribution_name: x  # c\ninstallation_id: \"old\"\nsync_dir: '/a'\n"); GOOD(sync_set(&e, "new", "")); IS(file(&e, "installation.yaml"), "distribution_name: x  # c\ninstallation_id: new\n");
  OK(sync_set(&e, "a/b", "")); OK(sync_set(&e, "a", "relative"));
  end_env(&e);
}

static char *make_zip(const Env *e, const char *const *kv) {
  char *p = user_path(e, "test.zip.tmp"); mz_zip_archive z = {0}; remove(p); OK(mz_zip_writer_init_file(&z, p, 0));
  for (; *kv; kv += 2) OK(mz_zip_writer_add_mem(&z, kv[0], kv[1], strlen(kv[1]), 6));
  OK(mz_zip_writer_finalize_archive(&z) && mz_zip_writer_end(&z)); return p;
}
static char *evil_zip(const Env *e, const char *name) {  // miniz will not write such a name: it is put in afterwards
  char *plain = fmt("%.*s", (int)strlen(name), "QQQQQQQQQQQQQQQQ"), *z = make_zip(e, (const char *[]){"rime_ice.schema.yaml", "s", plain, "x", 0});
  size_t n; char *t = read_file(z, &n); int k = 0;
  for (size_t i = 0; i + strlen(name) <= n; i++) if (!memcmp(t + i, plain, strlen(name))) { memcpy(t + i, name, strlen(name)); k++; }
  OK(k == 2); GOOD(write_file(z, t, n)); return z;
}
static void packages(void) {
  Env e = new_env("squirrel", false);
  writef(&e, "default.yaml", "mine: 1\n"); writef(&e, "default.custom.yaml", "patch:\n  schema_list:\n    - schema: luna\n"); writef(&e, "luna.schema.yaml", "a: 1\n"); writef(&e, "custom_phrase.txt", "my words\n");
  char *z = make_zip(&e, (const char *[]){"default.yaml", "ice: 1\n", "rime_ice.schema.yaml", "s", "lua/a.lua", "1", "README.md", "r", "custom_phrase.txt", "theirs", "old.yaml", "o", 0});
  GOOD(pack_install_zip(&e, z, "d1", quiet)); IS(file(&e, "default.yaml"), "ice: 1\n"); IS(file(&e, "custom_phrase.txt"), "my words\n"); OK(!exists(user_path(&e, "README.md")));
  HAS(file(&e, "default.custom.yaml"), "    - schema: rime_ice\n    - schema: luna\n");
  z = make_zip(&e, (const char *[]){"default.yaml", "ice: 2\n", "rime_ice.schema.yaml", "s2", 0}); GOOD(pack_install_zip(&e, z, "d2", quiet)); IS(file(&e, "default.yaml"), "ice: 2\n"); OK(!exists(user_path(&e, "old.yaml")));
  const char *bad[] = {"../evil", "/abs", "a/../../x", "a\\..\\x"};
  for (int i = 0; i < 4; i++) { z = evil_zip(&e, bad[i]); OK(pack_install_zip(&e, z, "", quiet), "%s", bad[i]); }
  IS(file(&e, "rime_ice.schema.yaml"), "s2"); writef(&e, "no.tmp", "not a zip"); OK(pack_install_zip(&e, user_path(&e, "no.tmp"), "", quiet));
  GOOD(pack_remove(&e, "rime-ice")); IS(file(&e, "default.yaml"), "mine: 1\n"); IS(file(&e, "custom_phrase.txt"), "my words\n"); OK(!exists(user_path(&e, "rime_ice.schema.yaml")) && !exists(user_path(&e, "lua")));
  IS(file(&e, "default.custom.yaml"), "patch:\n  schema_list:\n    - schema: luna\n"); OK(pack_remove(&e, "rime-ice"));
  writef(&e, "h", "abc"); IS(sha256_file(user_path(&e, "h")), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"); writef(&e, "h", "");  IS(sha256_file(user_path(&e, "h")), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  end_env(&e);
}
static void logs(void) {
  Val *l = parse_build_errors("E0101 x.cc:1] Error parsing YAML \"/u/./default.custom.yaml\" : yaml-cpp: error at line 3, column 5: illegal map value\nother\n");
  IS(json(l), "[{\"file\":\"default.custom.yaml\",\"path\":\"/u/default.custom.yaml\",\"line\":3,\"column\":5,\"message\":\"illegal map value\"}]");
  l = parse_build_errors("E1 x.cc:73] Error parsing YAML: yaml-cpp: error at line 5, column 1: no end\nE2 x.cc:73] Error parsing YAML: yaml-cpp: error at line 5, column 1: no end\n");
  IS(json(l), "[{\"file\":\"\",\"path\":\"\",\"line\":5,\"column\":1,\"message\":\"no end\"}]");
}
void files_tests(void) { backups(); words(); packages(); logs(); }
