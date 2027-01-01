// Settings in, patch files out. The cases of Squirrel Panel's own tests, and the differences.
#include "util.h"

static Val *J(const char *s) { const char *e; Val *v = json_parse(s, &e); OK(v, "%s in %s", e, s); return v ? v : vnull(); }
static void set(Val *st, const char *path, const char *js) {
  Val *m = st; Strs p = ssplit(path, '|');
  for (int i = 0; i + 1 < p.n; i++) m = get(m, p.v[i]);
  OK(m && m->t == V_MAP, "%s", path);
  put(m, p.v[p.n - 1], J(js));
}
static void apply(const Env *e, Val *st) { bool c; GOOD(panel_apply(e, st, &c)); }
static void mode(Val *st, const char *name, const char *m) {
  Val *l = getpath(st, "ice/switches");
  for (int i = 0; i < l->n; i++) if (EQ(str(get(l->v[i], "name"), ""), name)) { put(l->v[i], "mode", vstr(m)); return; }
  OK(0, "no switch %s", name);
}
static char *modes(const Val *st) {
  Buf b = {0}; Val *l = getpath(st, "ice/switches");
  for (int i = 0; i < l->n; i++) bprintf(&b, "%s%c", i ? " " : "", *str(get(l->v[i], "mode"), "?"));  // (o)n/(o)ff, (r)emember
  return bstr(&b);
}

static void untouched(const char *front, bool ice) {  // opening and saving without a change writes nothing
  Env e = new_env(front, ice); Val *plan = 0;
  Val *st = panel_state(&e);
  GOOD(panel_plan(&e, st, &plan));
  OK(plan && !plan->n, "%s: %s", front, plan ? json(plan) : "");
  bool c = true; GOOD(panel_apply(&e, st, &c)); OK(!c);
  Strs l = list_dir(e.user); OK(l.n == (ice ? 2 : 0), "%s", sjoin(&l, " "));
  end_env(&e);
}

static void looks(void) {
  Env e = new_env("squirrel", false); Val *st = panel_state(&e);
  set(st, "settings|fontPoint", "18"); set(st, "settings|labelFontPoint", "18"); set(st, "settings|commentFontPoint", "18"); set(st, "settings|linear", "true"); set(st, "settings|alpha", "0.85"); set(st, "settings|fontFace", "\"PingFang SC\"");
  set(st, "settings|notifyWhen", "\"never\""); set(st, "settings|scheme", "\"azure\""); set(st, "settings|schemeDark", "\"azure\"");
  apply(&e, st);
  char *t = file(&e, "squirrel.custom.yaml");
  HAS(t, "  style/font_point: 18\n"); HAS(t, "  style/candidate_list_layout: linear\n"); HAS(t, "  style/alpha: 0.85\n");
  HAS(t, "  style/font_face: 'PingFang SC'\n"); HAS(t, "  show_notifications_when: never\n"); HAS(t, "  style/color_scheme: azure\n"); HAS(t, "  style/color_scheme_dark: azure\n");
  HASNT(t, "corner_radius");
  IS(file(&e, "default.custom.yaml"), "(no file)");  // nothing was changed there
  OK(same(get(panel_state(&e), "settings"), get(st, "settings")), "%s\n%s", json(get(panel_state(&e), "settings")), json(get(st, "settings")));
  set(st, "settings|fontPoint", "16"); set(st, "settings|labelFontPoint", "16"); set(st, "settings|commentFontPoint", "16"); set(st, "settings|linear", "false"); apply(&e, st);
  t = file(&e, "squirrel.custom.yaml"); HASNT(t, "font_point"); HASNT(t, "candidate_list"); HAS(t, "azure");
  // a scheme for each of light and dark
  set(st, "settings|followSystem", "true"); set(st, "settings|schemeDark", "\"lost_temple\""); apply(&e, st);
  HAS(file(&e, "squirrel.custom.yaml"), "  style/color_scheme_dark: lost_temple\n");
  // one of the extra schemes brings its definition, and takes it away again
  Val *dev = json_parse(read_file("data/DeveloperColorSchemes.json", 0), 0); const char *id = str(get(dev->v[0], "id"), "");
  set(st, "settings|followSystem", "false"); put(get(st, "settings"), "scheme", vstr(id)); apply(&e, st);
  HAS(file(&e, "squirrel.custom.yaml"), fmt("  preset_color_schemes/%s:\n", id));
  set(st, "settings|scheme", "\"native\""); apply(&e, st);
  HASNT(file(&e, "squirrel.custom.yaml"), "preset_color_schemes"); HASNT(file(&e, "squirrel.custom.yaml"), "color_scheme");
  end_env(&e);

  e = new_env("weasel", false); st = panel_state(&e);
  set(st, "settings|linear", "true"); set(st, "settings|cornerRadius", "9"); set(st, "settings|labelFormat", "\"%s\""); set(st, "settings|notify", "false");
  apply(&e, st); t = file(&e, "weasel.custom.yaml");
  HAS(t, "  style/horizontal: true\n"); HAS(t, "  style/layout/corner_radius: 9\n"); HAS(t, "  style/label_format: '%s'\n"); HAS(t, "  show_notifications: false\n");
  end_env(&e);
  e = new_env("fcitx5", false); st = panel_state(&e);
  OK(!get(getpath(st, "settings"), "fontPoint")); OK(get(getpath(st, "settings"), "pageSize")); end_env(&e);
}

static void user_schemes(void) {
  Env e = new_env("squirrel", false); char *id; Val *st = panel_state(&e);
  GOOD(scheme_save(&e, J("{\"name\":\"My Blue!\",\"author\":\"me\",\"colorSpace\":\"display_p3\",\"colors\":{\"back_color\":\"0xFFEEDD\",\"text_color\":\"\"}}"), &id));
  IS(id, "user_my-blue");
  GOOD(scheme_save(&e, J("{\"name\":\"My Blue\",\"colors\":{\"back_color\":\"0x80112233\"}}"), &id)); IS(id, "user_my-blue-2");
  OK(scheme_save(&e, J("{\"name\":\"x\",\"colors\":{\"back_color\":\"red\"}}"), &id)); OK(scheme_save(&e, J("{\"name\":\"x\",\"colors\":{\"a: b_color\":\"0x112233\"}}"), &id));
  GOOD(scheme_enable(&e, "user_my-blue", true));
  apply(&e, st);
  HAS(file(&e, "squirrel.custom.yaml"), "  preset_color_schemes/user_my-blue:\n    name: 'My Blue!'\n    author: me\n    color_space: display_p3\n    back_color: 0xFFEEDD\n");
  writef(&e, "squirrel.custom.yaml", fmt("%s  preset_color_schemes/by_hand:\n    name: Hand\n    back_color: 0x0000FF\n", file(&e, "squirrel.custom.yaml")));
  GOOD(scheme_remove(&e, "user_my-blue")); apply(&e, panel_state(&e));
  HASNT(file(&e, "squirrel.custom.yaml"), "user_my-blue:"); HAS(file(&e, "squirrel.custom.yaml"), "user_my-blue-2:"); HAS(file(&e, "squirrel.custom.yaml"), "by_hand:\n    name: Hand");
  HAS(json(get(panel_state(&e), "schemes")), "\"by_hand\"");
  const char *err = 0;
  Val *s = scheme_import(&e, "preset_color_schemes:\n  nice:\n    name: Nice\n    color_space: display_p3\n    back_color: 0x12AB\n    junk_color: zzz\n", &err);
  OK(s && EQ(str(get(s, "id"), ""), "nice") && EQ(str(getpath(s, "colors/back_color"), ""), "0x0012AB") && !getpath(s, "colors/junk_color"), "%s", s ? json(s) : err);
  Val *back = scheme_import(&e, scheme_export(s), &err); OK(back && same(back, s), "%s", err ? err : "");
  OK(!scheme_import(&e, "a: 1\n", &err) && err);
  writef(&e, "user_color_schemes.json", "{broken"); OK(scheme_enable(&e, "nice", false)); IS(file(&e, "user_color_schemes.json"), "{broken");
  end_env(&e);
}

static void behaviour(void) {
  Env e = new_env("squirrel", true); Val *st = panel_state(&e);
  IS(str(getpath(st, "settings/switchKey/Caps_Lock"), ""), "clear");  // what Rime Ice sets, not our fallback
  set(st, "settings|pageSize", "7"); set(st, "settings|tabPaging", "true"); set(st, "settings|hotkeys", "[\"F4\"]");
  set(st, "settings|schemas", "[\"double_pinyin\",\"rime_ice\"]"); set(st, "settings|fullShape", "{\"/\":[\"、\",\"/\"]}");
  put(getpath(st, "settings/switchKey"), "Shift_L", vstr("noop"));
  set(st, "settings|keyBindings", "[{\"when\":\"composing\",\"accept\":\"Control+j\",\"send\":\"Down\"}]");
  apply(&e, st); char *t = file(&e, "default.custom.yaml");
  HAS(t, "  menu/page_size: 7\n"); HAS(t, "  switcher/hotkeys:\n    - F4\n"); HAS(t, "  schema_list:\n    - schema: double_pinyin\n    - schema: rime_ice\n");
  HAS(t, "  punctuator/full_shape/+:\n    '/':\n      - '、'\n      - '/'\n"); HAS(t, "  ascii_composer/switch_key/Shift_L: noop\n"); HASNT(t, "Caps_Lock");
  HAS(t, "  key_binder/bindings/+:\n    - when: composing\n      accept: Control+j\n      send: Down\n    - when: has_menu\n      accept: Tab\n      send: Page_Down\n    - when: has_menu\n      accept: Shift+Tab\n      send: Page_Up\n");
  HASNT(t, "save_options");
  Val *now = panel_state(&e); OK(same(get(now, "settings"), get(st, "settings")), "\n%s\n%s", json(get(now, "settings")), json(get(st, "settings")));
  set(st, "settings|tabPaging", "false"); apply(&e, st); t = file(&e, "default.custom.yaml"); HASNT(t, "Page_Down"); HAS(t, "Control+j");
  // a complete table written by hand is edited where it is
  writef(&e, "default.custom.yaml", "patch:\n  punctuator/full_shape:\n    ',': '，'\n    '.': { commit: '。' }\n");
  st = panel_state(&e); put(getpath(st, "settings/fullShape"), "!", vstr("！")); apply(&e, st);
  IS(file(&e, "default.custom.yaml"), "patch:\n  punctuator/full_shape:\n    ',': '，'\n    '.':\n      commit: '。'\n    '!': '！'\n");
  // a file Rime cannot read either is left alone, and nothing else is written
  writef(&e, "default.custom.yaml", "patch:\n  a: [\n"); set(st, "settings|fontPoint", "20");
  bool c; HAS(panel_apply(&e, st, &c), "error.refusedToOverwrite|default.custom.yaml"); IS(file(&e, "default.custom.yaml"), "patch:\n  a: [\n"); IS(file(&e, "squirrel.custom.yaml"), "(no file)");
  set(st, "settings|schemas", "[\"../x\"]"); OK(panel_apply(&e, st, &c));
  end_env(&e);
}

static void apps(void) {
  Env e = new_env("squirrel", false); Val *st = panel_state(&e), *a = getpath(st, "settings/apps");
  OK(truth(get(get(a, "com.apple.Terminal"), "ascii_mode"), false), "%s", json(a));
  put(a, "com.x.y", J("{\"ascii_mode\":true,\"vim_mode\":true}")); put(get(a, "com.apple.Terminal"), "ascii_mode", vbool(false));
  apply(&e, st); char *t = file(&e, "squirrel.custom.yaml");
  HAS(t, "app_options/com.x.y/ascii_mode: true"); HAS(t, "app_options/com.x.y/vim_mode: true"); HAS(t, "app_options/com.apple.Terminal/ascii_mode: false");
  st = panel_state(&e); a = getpath(st, "settings/apps"); OK(!truth(get(get(a, "com.apple.Terminal"), "ascii_mode"), true)); OK(truth(get(get(a, "com.x.y"), "vim_mode"), false));
  drop(a, "com.x.y"); apply(&e, st); HASNT(file(&e, "squirrel.custom.yaml"), "com.x.y");
  end_env(&e);
}

static void rime_ice(void) {
  Env e = new_env("squirrel", true); Val *st = panel_state(&e), *ice = get(st, "ice");
  IS(modes(st), "o r r r r r");
  mode(st, "emoji", "off"); mode(st, "full_shape", "on"); apply(&e, st);
  char *t = file(&e, "rime_ice.custom.yaml"), *d = file(&e, "default.custom.yaml");
  HAS(t, "    - name: emoji\n      states:\n        - '💀'\n        - '😄'\n      reset: 0\n"); HAS(t, "name: full_shape\n      states:\n        - '半角'\n        - '全角'\n      reset: 1\n");
  HAS(t, "abbrev:"); HAS(d, "  switcher/save_options:\n    - ascii_punct\n    - traditionalization\n    - search_single_char\n");
  Val *now = panel_state(&e); IS(json(getpath(now, "ice/switches")), json(getpath(st, "ice/switches")));
  // all back to the factory's: the whole list goes, so that an update of Rime Ice can bring its own
  mode(st, "emoji", "remember"); mode(st, "full_shape", "remember"); apply(&e, st);
  HASNT(file(&e, "rime_ice.custom.yaml"), "switches"); HASNT(file(&e, "default.custom.yaml"), "save_options");
  // parts of the engine
  put(ice, "meltEng", vbool(false)); put(get(ice, "lua"), "*v_filter", vbool(false)); put(ice, "opencc", vstr("s2tw.json")); put(ice, "fuzzy", J("[\"derive/^([zcs])h/$1/\"]"));
  apply(&e, st); t = file(&e, "rime_ice.custom.yaml");
  HASNT(t, "melt_eng"); HASNT(t, "v_filter"); HASNT(t, "autocap"); HAS(t, "cn_en"); HAS(t, "radical_pinyin"); HAS(t, "traditionalize/opencc_config: s2tw.json"); HAS(t, "speller/algebra:\n    - 'derive/^([zcs])h/$1/'\n");
  now = panel_state(&e);
  OK(!truth(getpath(now, "ice/meltEng"), true) && !truth(get(getpath(now, "ice/lua"), "*v_filter"), true) && truth(get(getpath(now, "ice/lua"), "*autocap_filter"), false));
  IS(json(getpath(now, "ice/fuzzy")), json(get(ice, "fuzzy")));
  put(ice, "meltEng", vbool(true)); put(get(ice, "lua"), "*v_filter", vbool(true)); put(ice, "opencc", vstr("s2t.json")); put(ice, "fuzzy", vlist()); apply(&e, st);
  OK(!custom_patch(&(Custom){.doc = yaml_load(file(&e, "rime_ice.custom.yaml"), 0)})->n, "%s", file(&e, "rime_ice.custom.yaml"));
  // typo correction
  put(ice, "fuzzy", J("[\"derive/^([zcs])h/$1/\"]")); put(get(ice, "correction"), "on", vbool(true)); put(get(ice, "correction"), "count", vint(2)); apply(&e, st);
  t = file(&e, "rime_ice.custom.yaml"); HAS(t, "    - 'lua_filter@*amethyst_corrector'\n    - uniquifier\n"); IS(file(&e, "correction_count.txt"), "2\n"); IS(file(&e, "correction_position.txt"), "afterFirst\n");
  HAS(file(&e, "lua/amethyst_corrector.lua"), "get_user_data_dir"); OK(file_size(user_path(&e, "correction_pinyin.txt")) > 1000000);
  now = panel_state(&e); OK(same(get(now, "ice"), ice), "\n%s\n%s", json(get(now, "ice")), json(ice));
  put(get(ice, "correction"), "on", vbool(false)); apply(&e, st); HASNT(file(&e, "rime_ice.custom.yaml"), "amethyst"); OK(!exists(user_path(&e, "correction_pinyin.txt")));
  // a stale page size here would overrule "Behaviour"; what the user wrote stays
  writef(&e, "rime_ice.custom.yaml", "patch:\n  menu/page_size: 9\n  translator/dictionary: mine  # keep\n  engine/filters:\n    - lua_filter@*my_own\n    - uniquifier\n");
  apply(&e, panel_state(&e)); t = file(&e, "rime_ice.custom.yaml"); HASNT(t, "page_size"); HAS(t, "  translator/dictionary: mine  # keep\n"); HAS(t, "lua_filter@*my_own");
  // raw code for double pinyin
  set(st, "settings|schemas", "[\"double_pinyin_flypy\"]"); put(ice, "rawCode", vbool(true)); apply(&e, st);
  HAS(file(&e, "double_pinyin_flypy.custom.yaml"), "  translator/preedit_format: []\n"); OK(truth(getpath(panel_state(&e), "ice/rawCode"), false));
  GOOD(panel_reset_ice(&e)); OK(!exists(user_path(&e, "rime_ice.custom.yaml")) && exists(user_path(&e, "rime_ice.custom.yaml.bak")));
  end_env(&e);
  // not installed: whatever the page holds, no file for it
  e = new_env("squirrel", false); st = panel_state(&e); put(get(st, "ice"), "emojiDict", vbool(false)); apply(&e, st); IS(file(&e, "rime_ice.custom.yaml"), "(no file)"); end_env(&e);
}

static bool all_on(const char *s, void *u) { return !u || !EQ(s, u); }
static void merging(void) {
  Strs t = ssplit("a b c d", ' '), m = ssplit("b d", ' '), c;
#define MERGE(cur, off, want) do { c = ssplit(cur, ' '); Strs r = merged_list(&t, &c, &m, all_on, off); IS(sjoin(&r, " "), want); } while (0)
  MERGE("a b c d", 0, "a b c d"); MERGE("a b c d", "b", "a c d"); MERGE("a c d", 0, "a b c d"); MERGE("x c", 0, "x b c d");
  MERGE("d c b a x", 0, "d c b a x"); MERGE("a a b", "d", "a b"); MERGE("x", 0, "x b d");
}

static void resets(void) {
  Env e = new_env("squirrel", true); int n = 0;
  writef(&e, "squirrel.custom.yaml", "patch:\n  style/font_point: 30\n  mine: 1 # stays\n"); writef(&e, "default.custom.yaml", "patch:\n  menu/page_size: 9\n  key_binder/bindings/+:\n    - { when: has_menu, accept: Tab, send: Page_Down }\n    - { when: always, accept: F5, toggle: emoji }\n  other/x: 2\n");
  GOOD(panel_reset_managed(&e)); IS(file(&e, "squirrel.custom.yaml"), "patch:\n  mine: 1 # stays\n");
  IS(file(&e, "default.custom.yaml"), "patch:\n  key_binder/bindings/+:\n    - when: always\n      accept: F5\n      toggle: emoji\n  other/x: 2\n");
  writef(&e, "x.custom.yaml", "patch:\n\xE3\x80\x80 a: 1\n"); GOOD(panel_fix_spaces(&e, &n)); OK(n == 1); IS(file(&e, "x.custom.yaml"), "patch:\n  a: 1\n");
  n = 0; GOOD(panel_reset_all(&e, &n)); OK(n == 3); OK(exists(user_path(&e, "squirrel.custom.yaml.bak")) && !exists(user_path(&e, "squirrel.custom.yaml")));
  end_env(&e);
}

void panel_tests(void) {
  const char *f[] = {"squirrel", "weasel", "ibus", "fcitx5"};
  for (int i = 0; i < 4; i++) { untouched(f[i], false); untouched(f[i], true); }
  looks(); user_schemes(); behaviour(); apps(); rime_ice(); merging(); resets();
}
