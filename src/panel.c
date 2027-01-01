#include "panel.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "backup.h"
#include "rules.inc"

#define LEN(a) ((int)(sizeof(a) / sizeof *(a)))
#define SQ "lua_filter@*amethyst_corrector"

// ---- the input method's own config: one table for all of them
//
// "path" alone is a value of the field's type; "path=on|off" is a switch written as a word.
typedef struct { const char *id; char type; const char *squirrel, *weasel, *ibus, *def; } Field;
static const Field kFields[] = {
  {"fontFace", 's', "style/font_face", "style/font_face", 0, ""},
  {"labelFontFace", 's', "style/label_font_face", "style/label_font_face", 0, ""},
  {"commentFontFace", 's', "style/comment_font_face", "style/comment_font_face", 0, ""},
  {"fontPoint", 'n', "style/font_point", "style/font_point", 0, "16"},
  {"labelFontPoint", 'n', "style/label_font_point", "style/label_font_point", 0, "fontPoint"},
  {"commentFontPoint", 'n', "style/comment_font_point", "style/comment_font_point", 0, "fontPoint"},
  {"linear", 'b', "style/candidate_list_layout=linear|stacked", "style/horizontal", "style/horizontal", "false"},
  {"verticalText", 'b', "style/text_orientation=vertical|horizontal", "style/vertical_text", 0, "false"},
  {"cornerRadius", 'n', "style/corner_radius", "style/layout/corner_radius", 0, "7"},
  {"hilitedCornerRadius", 'n', "style/hilited_corner_radius", "style/layout/round_corner", 0, "4"},
  {"lineSpacing", 'n', "style/line_spacing", "style/layout/candidate_spacing", 0, "5"},
  {"preeditSpacing", 'n', "style/spacing", "style/layout/spacing", 0, "10"},
  {"borderWidth", 'n', "style/border_width", "style/layout/margin_x", 0, "0"},
  {"borderHeight", 'n', "style/border_height", "style/layout/margin_y", 0, "0"},
  {"frameWidth", 'n', 0, "style/layout/border_width", 0, "3"},
  {"shadow", 'b', "style/shadow", 0, 0, "false"},
  {"shadowSize", 'n', "style/shadow_size", "style/layout/shadow_radius", 0, "0"},
  {"alpha", 'n', "style/alpha", 0, 0, "1"},
  {"candidateFormat", 's', "style/candidate_format", 0, 0, "[label]. [candidate] [comment]"},
  {"labelFormat", 's', 0, "style/label_format", 0, "%s."},
  {"statusMessage", 's', "style/status_message_type", 0, 0, "mix"},
  {"inlinePreedit", 'b', "style/inline_preedit", "style/inline_preedit", "style/inline_preedit", "true"},
  {"inlineCandidate", 'b', "style/inline_candidate", 0, 0, "false"},
  {"translucency", 'b', "style/translucency", 0, 0, "false"},
  {"showPaging", 'b', "style/show_paging", 0, 0, "false"},
  {"memorizeSize", 'b', "style/memorize_size", 0, 0, "true"},
  {"mutualExclusive", 'b', "style/mutual_exclusive", 0, 0, "false"},
  {"statusHint", 'b', 0, 0, "style/status_hint", "true"},
  {"trayIcon", 'b', 0, "style/display_tray_icon", 0, "false"},
  {"globalAscii", 'b', 0, "global_ascii", 0, "false"},
  {"keyboardLayout", 's', "keyboard_layout", 0, 0, "last"},
  {"notifyWhen", 's', "show_notifications_when", 0, 0, "appropriate"},
  {"notify", 'b', 0, "show_notifications", 0, "true"},
};
static const char *field_path(const Env *e, const Field *f) {
  return EQ(e->id, "squirrel") ? f->squirrel : EQ(e->id, "weasel") ? f->weasel : EQ(e->id, "ibus") ? f->ibus : 0;
}
static const char *const *app_opts(const Env *e) {
  static const char *const sq[] = {"ascii_mode", "no_inline", "inline", "vim_mode", 0};
  static const char *const we[] = {"ascii_mode", "inline_preedit", "vim_mode", 0};
  static const char *const no[] = {0};
  return EQ(e->id, "squirrel") ? sq : EQ(e->id, "weasel") ? we : no;
}
static bool has_schemes(const Env *e) { return EQ(e->id, "squirrel") || EQ(e->id, "weasel"); }

// A field's value as the page has it, from the value in a file (NULL: nothing there).
static Val *from_file(const Field *f, const char *words, const Val *v) {
  if (!v) return 0;
  if (words) {
    size_t n = strcspn(words, "|"); const char *s = str(v, "");
    if (strlen(s) == n && !strncmp(s, words, n)) return vbool(true);
    return EQ(s, words + n + 1) ? vbool(false) : 0;
  }
  if (f->type == 's') { const char *s = str(v, 0); return s ? vstr(s) : 0; }
  if (f->type == 'b') return v->t == V_BOOL ? vbool(v->b) : 0;
  return v->t == V_INT || v->t == V_DBL ? vdbl(num(v, 0)) : 0;
}
static Val *to_file(const Field *f, const char *words, const Val *v) {
  if (!words) return f->type == 'n' ? vdbl(num(v, 0)) : f->type == 'b' ? vbool(truth(v, false)) : vstr(str(v, ""));
  size_t n = strcspn(words, "|");
  return vstr(truth(v, false) ? dupn(words, n) : words + n + 1);
}

typedef struct { const Env *e; Custom front, def, ice; Val *front_yaml, *def_yaml; } Ctx;
static Ctx ctx_load(const Env *e) {
  Ctx c = {.e = e};
  if (e->config) c.front = custom_load(user_path(e, fmt("%s.custom.yaml", e->config))); else c.front.doc = vmap();
  c.def = custom_load(user_path(e, "default.custom.yaml"));
  c.ice = custom_load(user_path(e, "rime_ice.custom.yaml"));
  c.front_yaml = frontend_yaml(e);
  c.def_yaml = factory_yaml(e, "default.yaml");
  return c;
}

static const char *split_words(const char *path, const char **words) {
  const char *eq = strchr(path, '=');
  *words = eq ? eq + 1 : 0;
  return eq ? dupn(path, eq - path) : path;
}
static Val *field_default(const Ctx *c, const Field *f, const Val *settings) {
  const char *words, *path = split_words(field_path(c->e, f), &words);
  Val *d = from_file(f, words, getpath(c->front_yaml, path));
  if (d && !EQ(f->id, "fontFace")) return d;
  if (d && f->type == 's') return vstr("");   // the factory font shows as "the system's"
  if (EQ(f->def, "fontPoint")) {              // without a size of their own they have the candidate's
    Val *p = settings ? get(settings, "fontPoint") : custom_get(&c->front, "style/font_point");
    if (!p) p = getpath(c->front_yaml, "style/font_point");
    return vdbl(num(p, 16));
  }
  return f->type == 's' ? vstr(f->def) : f->type == 'b' ? vbool(EQ(f->def, "true")) : vdbl(atof(f->def));
}
static Val *field_value(const Ctx *c, const Field *f) {
  const char *words, *path = split_words(field_path(c->e, f), &words);
  Val *v = from_file(f, words, custom_get(&c->front, path));
  return v ? v : field_default(c, f, 0);
}

// ---- default.yaml

static const struct { const char *key, *def; } kSwitchKeys[] = {
  {"Caps_Lock", "commit_code"}, {"Shift_L", "commit_code"}, {"Shift_R", "commit_code"}, {"Control_L", "noop"}, {"Control_R", "noop"}};
static const char *kTab[2][2] = {{"Tab", "Page_Down"}, {"Shift+Tab", "Page_Up"}};
#define BINDINGS "key_binder/bindings/+"

static bool is_tab(const Val *b) {
  for (int i = 0; i < 2; i++) if (EQ(str(get(b, "accept"), ""), kTab[i][0]) && EQ(str(get(b, "send"), ""), kTab[i][1])) return true;
  return false;
}
static Val *def_get(const Ctx *c, const char *path) {
  Val *v = custom_get(&c->def, path);
  return v ? v : getpath(c->def_yaml, path);
}
static Strs schema_ids(const Val *l) {
  Strs r = {0};
  for (int i = 0; l && l->t == V_LIST && i < l->n; i++) {
    const char *id = l->v[i]->t == V_MAP ? str(get(l->v[i], "schema"), 0) : str(l->v[i], 0);
    if (id && !shas(&r, id)) spush(&r, id);
  }
  return r;
}
static bool same_set(const Strs *a, const Strs *b) {
  for (int i = 0; i < a->n; i++) if (!shas(b, a->v[i])) return false;
  for (int i = 0; i < b->n; i++) if (!shas(a, b->v[i])) return false;
  return true;
}

// Punctuation: a whole map ("punctuator/full_shape") replaces Rime's table, so new entries go
// into ".../+", which adds to it. What is there already stays where it is.
static const char *punct_path(const Ctx *c, const char *shape) {
  char *p = fmt("punctuator/%s", shape);
  return custom_get(&c->def, p) ? p : fmt("%s/+", p);
}

static Val *read_settings(const Ctx *c) {
  const Env *e = c->e; Val *s = vmap();
  for (int i = 0; i < LEN(kFields); i++) if (field_path(e, &kFields[i])) put(s, kFields[i].id, field_value(c, &kFields[i]));
  if (has_schemes(e)) {
    Val *l = custom_get(&c->front, "style/color_scheme"), *d = custom_get(&c->front, "style/color_scheme_dark");
    if (!l) l = getpath(c->front_yaml, "style/color_scheme");
    if (!d) d = getpath(c->front_yaml, "style/color_scheme_dark");
    const char *light = str(l, "native"), *dark = str(d, light);
    put(s, "scheme", vstr(light));
    put(s, "schemeDark", vstr(dark));
    put(s, "followSystem", vbool(!EQ(light, dark)));
  }
  // App rules: the ones shipped with the input method, then the user's over them.
  const char *const *o = app_opts(e);
  if (*o) {
    Val *apps = vmap(), *src[2] = {get(c->front_yaml, "app_options"), custom_patch(&c->front)};
    Strs ids = {0};
    if (src[0] && src[0]->t == V_MAP) for (int i = 0; i < src[0]->n; i++) spush(&ids, src[0]->k[i]);
    for (int i = 0; src[1] && i < src[1]->n; i++) {
      const char *k = src[1]->k[i]; Val *v = src[1]->v[i];
      if (EQ(k, "app_options") && v->t == V_MAP) { for (int j = 0; j < v->n; j++) if (!shas(&ids, v->k[j])) spush(&ids, v->k[j]); }
      else if (starts(k, "app_options/")) { char *id = dupn(k + 12, strcspn(k + 12, "/")); if (!shas(&ids, id)) spush(&ids, id); }
    }
    for (int i = 0; i < ids.n; i++) {
      Val *a = vmap();
      for (int k = 0; o[k]; k++) {
        Val *v = custom_get(&c->front, fmt("app_options/%s/%s", ids.v[i], o[k]));
        if (!v) v = get(get(src[0], ids.v[i]), o[k]);
        put(a, o[k], vbool(truth(v, false)));
      }
      put(apps, ids.v[i], a);
    }
    put(s, "apps", apps);
  }
  Strs ids = schema_ids(def_get(c, "schema_list"));
  put(s, "schemas", vstrs(&ids));
  put(s, "pageSize", vint((long long)num(def_get(c, "menu/page_size"), 5)));
  put(s, "goodOldCaps", vbool(truth(def_get(c, "ascii_composer/good_old_caps_lock"), false)));
  Val *sk = vmap();
  for (int i = 0; i < LEN(kSwitchKeys); i++)
    put(sk, kSwitchKeys[i].key, vstr(str(def_get(c, fmt("ascii_composer/switch_key/%s", kSwitchKeys[i].key)), kSwitchKeys[i].def)));
  put(s, "switchKey", sk);
  Strs hk = strs(custom_get(&c->def, "switcher/hotkeys"));
  put(s, "hotkeys", vstrs(&hk));
  put(s, "caption", vstr(str(custom_get(&c->def, "switcher/caption"), "")));
  Strs so = strs(def_get(c, "switcher/save_options"));
  put(s, "saveOptions", vstrs(&so));
  put(s, "fullShape", copy(custom_get(&c->def, punct_path(c, "full_shape"))));
  put(s, "halfShape", copy(custom_get(&c->def, punct_path(c, "half_shape"))));
  for (int i = 0; i < 2; i++) { const char *k = i ? "halfShape" : "fullShape"; Val *v = get(s, k); if (!v || v->t != V_MAP) put(s, k, vmap()); }
  Val *b = custom_get(&c->def, BINDINGS), *mine = vlist(); int tabs = 0;
  for (int i = 0; b && b->t == V_LIST && i < b->n; i++) if (is_tab(b->v[i])) tabs++; else push(mine, copy(b->v[i]));
  put(s, "keyBindings", mine);
  put(s, "tabPaging", vbool(tabs == 2));
  return s;
}

// ---- colour schemes

static Val *dev_schemes(void) { char *t = resource("data/DeveloperColorSchemes.json", 0); Val *v = t ? json_parse(t, 0) : 0; return v ? v : vlist(); }
static Val *by_id(const Val *list, const char *id) {
  for (int i = 0; list && i < list->n; i++) if (EQ(str(get(list->v[i], "id"), ""), id)) return list->v[i];
  return 0;
}
static Val *scheme_info(const char *id, const Val *body, const char *group) {
  Val *r = vmap(), *c = vmap();
  put(r, "id", vstr(id)); put(r, "name", vstr(str(get(body, "name"), id))); put(r, "author", vstr(str(get(body, "author"), "")));
  put(r, "colorSpace", vstr(str(get(body, "color_space"), "srgb"))); put(r, "format", vstr(str(get(body, "color_format"), "abgr")));
  put(r, "group", vstr(group));
  for (int i = 0; body && i < body->n; i++) {
    const char *k = body->k[i], *v = str(body->v[i], "");
    if (ends(k, "_color") && starts(v, "0x")) put(c, k, vstr(v));
  }
  put(r, "colors", c);
  return r;
}
static Val *preset_body(const Val *s) {  // a user or developer scheme as Rime wants it
  Val *b = vmap(), *c = get(s, "colors");
  put(b, "name", vstr(str(get(s, "name"), "")));
  put(b, "author", vstr(str(get(s, "author"), "")));
  if (EQ(str(get(s, "colorSpace"), ""), "display_p3")) put(b, "color_space", vstr("display_p3"));
  for (int i = 0; c && i < c->n; i++) if (*str(c->v[i], "")) put(b, c->k[i], vstr(str(c->v[i], "")));
  return b;
}
static Strs patched_presets(const Ctx *c) {
  Strs r = {0}; Val *p = custom_patch(&c->front);
  for (int i = 0; p && i < p->n; i++) {
    if (EQ(p->k[i], "preset_color_schemes") && p->v[i]->t == V_MAP) for (int j = 0; j < p->v[i]->n; j++) spush(&r, p->v[i]->k[j]);
    const char *q = "preset_color_schemes/";
    if (starts(p->k[i], q) && !strchr(p->k[i] + strlen(q), '/')) spush(&r, p->k[i] + strlen(q));
  }
  return r;
}
static bool ours(const Val *reg, const char *id) {
  Strs m = strs(get(reg, "managedIDs"));
  return shas(&m, id) || by_id(get(reg, "schemes"), id) || by_id(dev_schemes(), id);
}
static Val *all_schemes(const Ctx *c, const Val *reg) {
  Val *r = vlist(), *p = get(c->front_yaml, "preset_color_schemes");
  Strs mine = patched_presets(c);
  if (EQ(c->e->id, "squirrel") && !get(p, "native")) push(r, scheme_info("native", 0, "system"));
  for (int i = 0; p && p->t == V_MAP && i < p->n; i++) {
    Val *over = shas(&mine, p->k[i]) ? custom_get(&c->front, fmt("preset_color_schemes/%s", p->k[i])) : 0;
    push(r, scheme_info(p->k[i], over ? over : p->v[i], "system"));
  }
  for (int i = 0; i < mine.n; i++)  // written by hand into the patch file
    if (!get(p, mine.v[i]) && !ours(reg, mine.v[i])) push(r, scheme_info(mine.v[i], custom_get(&c->front, fmt("preset_color_schemes/%s", mine.v[i])), "file"));
  Val *dev = dev_schemes();
  for (int i = 0; i < dev->n; i++) push(r, scheme_info(str(get(dev->v[i], "id"), ""), preset_body(dev->v[i]), "developer"));
  return r;
}

enum { MAX_ENABLED = 3 };
static char *reg_path(const Env *e) { return user_path(e, "user_color_schemes.json"); }
Val *schemes_load(const Env *e) {
  char *t = read_file(reg_path(e), 0); Val *r = t ? json_parse(t, 0) : 0;
  if (!r || r->t != V_MAP) r = vmap();
  const char *k[] = {"schemes", "managedIDs", "enabledIDs"};
  for (int i = 0; i < 3; i++) { Val *v = get(r, k[i]); if (!v || v->t != V_LIST) put(r, k[i], vlist()); }
  const char *old = str(get(r, "confirmedID"), "");  // versions before 2.0 had one
  Strs en = strs(get(r, "enabledIDs"));
  if (*old && !shas(&en, old)) { sinsert(&en, 0, old); if (en.n > MAX_ENABLED) en.n = MAX_ENABLED; put(r, "enabledIDs", vstrs(&en)); }
  drop(r, "confirmedID");
  return r;
}
static const char *schemes_store(const Env *e, const Val *r) {
  // A registry that does not parse is somebody's data: never written over.
  char *t = read_file(reg_path(e), 0);
  if (t && !json_parse(t, 0)) return "error.refusedToOverwrite|user_color_schemes.json";
  const char *err = mkdirs(e->user);
  return err ? err : write_text(reg_path(e), json(r));
}
static bool hex_color(const char *s) {
  size_t n = strlen(s);
  return starts(s, "0x") && (n == 8 || n == 10) && !s[2 + strspn(s + 2, "0123456789abcdefABCDEF")];
}
static char *make_id(const Env *e, const Val *reg, const char *name) {
  Buf b = {0}; bputs(&b, "user_"); bool dash = false;
  for (const unsigned char *p = (const unsigned char *)name; *p; p++) {
    if (isalnum(*p) && *p < 128) { if (dash && b.n > 5) bputc(&b, '-'); dash = false; bputc(&b, tolower(*p)); }
    else dash = true;
  }
  if (b.n == 5) bputs(&b, "scheme");
  char *base = bstr(&b), *id = base; (void)e;
  for (int i = 2; by_id(get(reg, "schemes"), id); i++) id = fmt("%s-%d", base, i);
  return id;
}
const char *scheme_save(const Env *e, const Val *s, char **id) {
  Val *reg = schemes_load(e), *l = get(reg, "schemes"), *n = vmap(), *c = vmap(), *src = get(s, "colors");
  const char *i = str(get(s, "id"), "");
  if (*i && !good_id(i) && !by_id(l, i)) return "error.badName";
  if (!*trim(str(get(s, "name"), ""))) return "error.badName";
  *id = *i ? dups(i) : make_id(e, reg, str(get(s, "name"), ""));
  put(n, "id", vstr(*id)); put(n, "name", vstr(trim(str(get(s, "name"), "")))); put(n, "author", vstr(str(get(s, "author"), "")));
  put(n, "colorSpace", vstr(EQ(str(get(s, "colorSpace"), ""), "display_p3") ? "display_p3" : "srgb"));
  for (int k = 0; src && k < src->n; k++) {
    const char *v = str(src->v[k], "");
    if (!*v) continue;
    if (!ends(src->k[k], "_color") || !good_id(src->k[k]) || !hex_color(v)) return "error.badColor";
    put(c, src->k[k], vstr(v));
  }
  put(n, "colors", c);
  Val *old = by_id(l, *id);
  if (old) *old = *n; else push(l, n);
  return schemes_store(e, reg);
}
static void without(Val *reg, const char *key, const char *id) {
  Strs l = strs(get(reg, key)), r = {0};
  for (int i = 0; i < l.n; i++) if (!EQ(l.v[i], id)) spush(&r, l.v[i]);
  put(reg, key, vstrs(&r));
}
const char *scheme_remove(const Env *e, const char *id) {
  Val *reg = schemes_load(e), *l = get(reg, "schemes"), *r = vlist();
  for (int i = 0; i < l->n; i++) if (!EQ(str(get(l->v[i], "id"), ""), id)) push(r, l->v[i]);
  put(reg, "schemes", r);
  without(reg, "enabledIDs", id);
  // still ours, so that the next apply takes its definition out of the patch file
  Strs m = strs(get(reg, "managedIDs"));
  if (!shas(&m, id)) { spush(&m, id); put(reg, "managedIDs", vstrs(&m)); }
  return schemes_store(e, reg);
}
const char *scheme_enable(const Env *e, const char *id, bool on) {
  Val *reg = schemes_load(e); Strs en = strs(get(reg, "enabledIDs"));
  if (!on) { without(reg, "enabledIDs", id); return schemes_store(e, reg); }
  if (shas(&en, id)) return 0;
  if (!by_id(get(reg, "schemes"), id)) return "error.badName";
  if (en.n >= MAX_ENABLED) return "scheme.enabled.maxReached";
  spush(&en, id);
  put(reg, "enabledIDs", vstrs(&en));
  return schemes_store(e, reg);
}
Val *scheme_import(const Env *e, const char *yaml, const char **err) {
  Val *d = yaml_load(fix_indent_spaces(yaml, 0), err), *p = get(d, "preset_color_schemes");
  const char *id = 0; Val *body = 0;
  if (!p) {  // or a patch file with the schemes in it
    Val *q = get(d, "patch");
    p = get(q, "preset_color_schemes");
    for (int i = 0; !p && q && q->t == V_MAP && i < q->n; i++) if (starts(q->k[i], "preset_color_schemes/")) { id = q->k[i] + 21; body = q->v[i]; break; }
  }
  for (int i = 0; p && p->t == V_MAP && i < p->n && !body; i++) if (p->v[i]->t == V_MAP) { id = p->k[i]; body = p->v[i]; }
  if (!body || body->t != V_MAP) { if (!*err) *err = "scheme.import.failed"; return 0; }
  Val *info = scheme_info(id, body, "user"), *c = get(info, "colors"), *ok = vmap(), *reg = schemes_load(e);
  for (int i = 0; i < c->n; i++) {  // 0x12AB means 0x0012AB
    const char *v = str(c->v[i], ""); size_t n = strlen(v) - 2;
    if (n < 6) v = fmt("0x%0*d%s", (int)(6 - n), 0, v + 2); else if (n == 7) v = fmt("0x0%s", v + 2);
    if (hex_color(v)) put(ok, c->k[i], vstr(v));
  }
  put(info, "colors", ok);
  if (!good_id(id) || by_id(get(reg, "schemes"), id) || by_id(dev_schemes(), id) || get(get(frontend_yaml(e), "preset_color_schemes"), id))
    put(info, "id", vstr(make_id(e, reg, str(get(info, "name"), ""))));
  drop(info, "group");
  *err = 0;
  return info;
}
char *scheme_export(const Val *s) {
  Val *root = vmap(), *p = vmap(); Buf b = {0};
  put(p, str(get(s, "id"), "scheme"), preset_body(s)); put(root, "preset_color_schemes", p);
  yaml_dump(&b, root, 0);
  return bstr(&b);
}

// ---- Rime Ice

static const char *const kLua[] = {"*corrector", "*autocap_filter", "*v_filter", "*pin_cand_filter", "*long_word_filter", "*reduce_english_filter"};
static const char *const kIceSwitches[] = {"ascii_mode", "ascii_punct", "traditionalization", "emoji", "full_shape", "search_single_char"};
static bool needs_english(const char *lua) { return EQ(lua, "*autocap_filter") || EQ(lua, "*reduce_english_filter"); }
static bool is_fuzzy(const char *r) { for (int i = 0; i < LEN(kFuzzy); i++) if (EQ(kFuzzy[i].rule, r)) return true; return false; }
static bool is_correction(const char *r) { for (int i = 0; i < LEN(kCorrectionRules); i++) if (EQ(kCorrectionRules[i], r)) return true; return false; }
static bool pinyin_family(const char *id) { return EQ(id, "rime_ice") || starts(id, "double_pinyin"); }
static const char *active_pinyin(const Val *settings) {
  Strs l = strs(get(settings, "schemas"));
  for (int i = 0; i < l.n; i++) if (pinyin_family(l.v[i])) return l.v[i];
  return "rime_ice";
}

typedef struct { Val *y; Strs translators, filters, deps, algebra; const char *opencc; Strs factory_saved; } Ice;
static Ice ice_template(const Ctx *c) {
  Ice t = {.y = factory_yaml(c->e, "rime_ice.schema.yaml")};
  Val *sw = get(t.y, "switches");
  if (!sw || sw->t != V_LIST || !sw->n) t.y = 0;
  t.translators = strs(getpath(t.y, "engine/translators"));
  t.filters = strs(getpath(t.y, "engine/filters"));
  t.deps = strs(getpath(t.y, "schema/dependencies"));
  t.algebra = strs(getpath(t.y, "speller/algebra"));
  t.opencc = str(getpath(t.y, "traditionalize/opencc_config"), "s2t.json");
  t.factory_saved = strs(getpath(c->def_yaml, "switcher/save_options"));
  return t;
}
static Strs ice_list(const Ctx *c, const char *path, const Strs *fallback) {
  Val *v = custom_get(&c->ice, path);
  return v && v->t == V_LIST ? strs(v) : *fallback;
}
static const char *switch_mode(const Strs *saved, const char *name, const Val *reset) {
  return shas(saved, name) ? "remember" : num(reset, 0) == 1 ? "on" : "off";
}

static Val *read_ice(const Ctx *c, const Val *settings) {
  Ice t = ice_template(c); Val *r = vmap(), *list = vlist();
  put(r, "installed", vbool(t.y != 0));
  Val *sw = get(t.y, "switches"), *cur = custom_get(&c->ice, "switches");
  Strs saved = strs(get(settings, "saveOptions"));
  for (int i = 0; i < (t.y ? sw->n : LEN(kIceSwitches)); i++) {
    const Val *s = t.y ? sw->v[i] : 0;
    const char *name = t.y ? str(get(s, "name"), 0) : kIceSwitches[i];
    if (!name) continue;  // {options: [...]} radio groups have no single state
    const Val *reset = get(s, "reset");
    for (int k = 0; cur && cur->t == V_LIST && k < cur->n; k++)
      if (EQ(str(get(cur->v[k], "name"), ""), name)) reset = get(cur->v[k], "reset");
    Val *o = vmap(); Strs st = strs(get(s, "states"));
    put(o, "name", vstr(name)); put(o, "states", vstrs(&st));
    put(o, "mode", vstr(t.y ? switch_mode(&saved, name, reset) : i ? "remember" : "off"));
    push(list, o);
  }
  put(r, "switches", list);
  put(r, "opencc", vstr(str(custom_get(&c->ice, "traditionalize/opencc_config"), t.opencc)));
  Strs tr = ice_list(c, "engine/translators", &t.translators), fi = ice_list(c, "engine/filters", &t.filters), al = ice_list(c, "speller/algebra", &t.algebra);
  bool none = !t.y, en = none || shas(&tr, "table_translator@melt_eng");
  put(r, "meltEng", vbool(en));
  put(r, "cnEn", vbool(none || shas(&tr, "table_translator@cn_en")));
  put(r, "radical", vbool(none || shas(&tr, "table_translator@radical_lookup")));
  put(r, "emojiDict", vbool(none || shas(&fi, "simplifier@emoji")));
  Val *lua = vmap();
  for (int i = 0; i < LEN(kLua); i++)
    put(lua, kLua[i], vbool(none || (!en && needs_english(kLua[i])) || shas(&fi, fmt("lua_filter@%s", kLua[i])) || !shas(&t.filters, fmt("lua_filter@%s", kLua[i]))));
  put(r, "lua", lua);
  bool corr = shas(&fi, SQ);
  Strs fz = {0};
  // With typo correction on, rules in both tables do not say who asked for them: the page's own
  // choice is kept in a file beside the others.
  char *kept = read_file(user_path(c->e, ".squirrel-panel/fuzzy.txt"), 0);
  Strs k = kept ? ssplit(kept, '\n') : (Strs){0};
  for (int i = 0; i < LEN(kFuzzy); i++) {
    const char *rule = kFuzzy[i].rule;
    if (shas(&al, rule) && (!corr || !is_correction(rule) || shas(&k, rule))) spush(&fz, rule);
  }
  put(r, "fuzzy", vstrs(&fz));
  Val *co = vmap();
  const char *pos = trim(str(vstr(read_file(user_path(c->e, "correction_position.txt"), 0) ?: ""), ""));
  int cnt = atoi(read_file(user_path(c->e, "correction_count.txt"), 0) ?: "1");
  put(co, "on", vbool(corr)); put(co, "position", vstr(EQ(pos, "top") ? "top" : "afterFirst")); put(co, "count", vint(cnt >= 1 && cnt <= 3 ? cnt : 1));
  put(r, "correction", co);
  const char *py = active_pinyin(settings);
  Val *pf = 0;
  if (!EQ(py, "rime_ice")) { Custom d = custom_load(user_path(c->e, fmt("%s.custom.yaml", py))); pf = custom_get(&d, "translator/preedit_format"); }
  put(r, "rawCode", vbool(pf && pf->t == V_LIST && !pf->n));
  return r;
}

// The user's order is kept; a managed item that is off goes, one that is on and missing comes back
// next to the neighbour it has in the schema.
Strs merged_list(const Strs *tmpl, const Strs *cur, const Strs *managed, bool (*on)(const char *, void *), void *u) {
  Strs r = {0};
  for (int i = 0; i < cur->n; i++) {
    const char *s = cur->v[i];
    if ((shas(managed, s) && !on(s, u)) || shas(&r, s)) continue;
    spush(&r, s);
  }
  for (int i = 0; i < tmpl->n; i++) {
    const char *s = tmpl->v[i];
    if (!shas(managed, s) || !on(s, u) || shas(&r, s)) continue;
    int at = -1;
    for (int k = i - 1; k >= 0 && at < 0; k--) { int x = sindex(&r, tmpl->v[k]); if (x >= 0) at = x + 1; }
    for (int k = i + 1; k < tmpl->n && at < 0; k++) at = sindex(&r, tmpl->v[k]);
    sinsert(&r, at < 0 ? r.n : at, s);
  }
  return r;
}
static bool ice_on(const char *s, void *u) {
  const Val *i = u;
  bool en = truth(get(i, "meltEng"), true);
  if (EQ(s, "table_translator@melt_eng") || EQ(s, "melt_eng")) return en;
  if (EQ(s, "table_translator@cn_en")) return truth(get(i, "cnEn"), true);
  if (EQ(s, "table_translator@radical_lookup") || EQ(s, "radical_pinyin") || EQ(s, "lua_filter@*search@radical_pinyin") ||
      EQ(s, "reverse_lookup_filter@radical_reverse_lookup")) return truth(get(i, "radical"), true);
  if (EQ(s, "simplifier@emoji")) return truth(get(i, "emojiDict"), true);
  if (EQ(s, SQ)) return truth(getpath(i, "correction/on"), false);
  if (starts(s, "lua_filter@")) return !(needs_english(s + 11) && !en) && truth(get(get(i, "lua"), s + 11), true);
  return true;
}
static Val *list_patch(const Strs *m, const Strs *tmpl) {  // never an empty list: that would kill the schema
  if (!m->n) return vnull();
  if (m->n == tmpl->n) {
    bool eq = true;
    for (int i = 0; i < m->n; i++) eq &= EQ(m->v[i], tmpl->v[i]);
    if (eq) return vnull();
  }
  return vstrs(m);
}

static Val *compile_ice(const Ctx *c, const Val *ice, Strs *saved) {
  Ice t = ice_template(c); Val *set = vmap();
  if (!t.y) return set;
  // switches
  Val *sw = get(t.y, "switches"), *want = get(ice, "switches"), *list = vlist(); bool factory = true; Strs mine = {0}, rem = {0};
  for (int i = 0; i < sw->n; i++) {
    Val *s = copy(sw->v[i]);
    const char *name = str(get(s, "name"), 0);
    push(list, s);
    if (!name) continue;
    spush(&mine, name);
    const char *fm = switch_mode(&t.factory_saved, name, get(s, "reset")), *mode = fm;
    for (int k = 0; want && k < want->n; k++) if (EQ(str(get(want->v[k], "name"), ""), name)) mode = str(get(want->v[k], "mode"), fm);
    if (!EQ(mode, fm)) factory = false;
    if (EQ(mode, "remember")) { spush(&rem, name); drop(s, "reset"); } else put(s, "reset", vint(EQ(mode, "on")));
  }
  put(set, "switches", factory ? vnull() : list);
  // what is remembered lives in default.custom.yaml; switches of other schemas there are not ours
  Strs s = {0};
  for (int i = 0; i < saved->n; i++) if (!shas(&mine, saved->v[i])) spush(&s, saved->v[i]);
  for (int i = 0; i < rem.n; i++) spush(&s, rem.v[i]);
  *saved = s;
  put(set, "menu/page_size", vnull());  // a value here would overrule the page size of "Behaviour"
  const char *oc = str(get(ice, "opencc"), t.opencc);
  put(set, "traditionalize/opencc_config", EQ(oc, t.opencc) ? vnull() : vstr(oc));

  Strs mt = {0}, mf = {0}, md = {0};
  const char *a[] = {"table_translator@melt_eng", "table_translator@cn_en", "table_translator@radical_lookup"};
  for (int i = 0; i < 3; i++) spush(&mt, a[i]);
  for (int i = 0; i < LEN(kLua); i++) spush(&mf, fmt("lua_filter@%s", kLua[i]));
  spush(&mf, "simplifier@emoji"); spush(&mf, "lua_filter@*search@radical_pinyin"); spush(&mf, "reverse_lookup_filter@radical_reverse_lookup"); spush(&mf, SQ);
  spush(&md, "melt_eng"); spush(&md, "radical_pinyin");
  Strs cur = ice_list(c, "engine/translators", &t.translators);
  Strs m = merged_list(&t.translators, &cur, &mt, ice_on, (void *)ice);
  put(set, "engine/translators", list_patch(&m, &t.translators));
  cur = ice_list(c, "engine/filters", &t.filters);
  m = merged_list(&t.filters, &cur, &mf, ice_on, (void *)ice);
  bool corr = truth(getpath(ice, "correction/on"), false);
  if (corr && !shas(&m, SQ)) { int u = sindex(&m, "uniquifier"); sinsert(&m, u < 0 ? m.n : u, SQ); }
  put(set, "engine/filters", list_patch(&m, &t.filters));
  cur = ice_list(c, "schema/dependencies", &t.deps);
  m = merged_list(&t.deps, &cur, &md, ice_on, (void *)ice);
  put(set, "schema/dependencies", list_patch(&m, &t.deps));

  // spelling rules: fuzzy, then correction, then everything that belongs to neither table
  cur = ice_list(c, "speller/algebra", &t.algebra);
  Strs fz = strs(get(ice, "fuzzy")), al = {0};
  for (int i = 0; i < LEN(kFuzzy); i++) if (shas(&fz, kFuzzy[i].rule)) spush(&al, kFuzzy[i].rule);
  for (int i = 0; corr && i < LEN(kCorrectionRules); i++) if (!shas(&al, kCorrectionRules[i])) spush(&al, kCorrectionRules[i]);
  for (int i = 0; i < cur.n; i++) if (!is_fuzzy(cur.v[i]) && !is_correction(cur.v[i]) && !shas(&al, cur.v[i])) spush(&al, cur.v[i]);
  put(set, "speller/algebra", list_patch(&al, &t.algebra));
  return set;
}

static const char *write_correction(const Env *e, const Val *ice) {
  const char *const txt[] = {"correction_pinyin.txt", "correction_position.txt", "correction_count.txt", "correction_strength.txt", "correction_map.txt"};
  const char *err;
  if (!truth(getpath(ice, "correction/on"), false)) {
    for (int i = 0; i < 5; i++) remove(user_path(e, txt[i]));
    return 0;
  }
  size_t n; char *d;
  if ((err = mkdirs(user_path(e, "lua")))) return err;
  if (!(d = resource("data/amethyst_corrector.lua", &n))) return "error.resource";
  if ((err = write_file(user_path(e, "lua/amethyst_corrector.lua"), d, n))) return err;
  if (!(d = resource("data/correction_pinyin.txt", &n))) return "error.resource";
  if ((err = write_file(user_path(e, txt[0]), d, n))) return err;
  if ((err = write_text(user_path(e, txt[1]), fmt("%s\n", EQ(str(getpath(ice, "correction/position"), ""), "top") ? "top" : "afterFirst")))) return err;
  int k = (int)num(getpath(ice, "correction/count"), 1);
  return write_text(user_path(e, txt[2]), fmt("%d\n", k < 1 ? 1 : k > 3 ? 3 : k));
}
const char *correction_import(const Env *e, const char *text) {
  Strs l = ssplit(replace_all(text, "\r\n", "\n"), '\n'); bool ok = false;
  for (int i = 0; i < l.n && !ok; i++) {
    const char *s = l.v[i], *t = strchr(s, '\t');
    if (!t || t == s || memchr(s, ' ', t - s)) continue;
    size_t d = strspn(t + 1, "0123456789");
    ok = d && t[1 + d] == '\t' && t[2 + d];
  }
  if (!ok) return "correction.dict.import.failed";
  const char *err = mkdirs(e->user);
  return err ? err : write_text(user_path(e, "correction_pinyin_user.txt"), sjoin(&l, "\n"));
}
char *correction_text(const Env *e) {
  char *t = read_file(user_path(e, "correction_pinyin_user.txt"), 0);
  return t ? t : resource("data/correction_pinyin.txt", 0);
}
const char *correction_restore(const Env *e) { return remove_tree(user_path(e, "correction_pinyin_user.txt")); }

// ---- the other two files

static Val *compile_front(const Ctx *c, const Val *s, Val *reg) {
  const Env *e = c->e; Val *set = vmap();
  if (!e->config) return set;
  for (int i = 0; i < LEN(kFields); i++) {
    const Field *f = &kFields[i]; const char *full = field_path(e, f);
    Val *v = get(s, f->id);
    if (!full || !v) continue;
    const char *words, *path = split_words(full, &words);
    if (EQ(f->id, "candidateFormat") && !strstr(str(v, ""), "[candidate]") && !strstr(str(v, ""), "%@")) v = vstr(f->def);
    put(set, path, same(v, field_default(c, f, s)) ? vnull() : to_file(f, words, v));
  }
  if (has_schemes(e)) {
    const char *light = str(get(s, "scheme"), "native"), *dark = str(get(s, "schemeDark"), light);
    bool follow = truth(get(s, "followSystem"), false);
    Val *dl = getpath(c->front_yaml, "style/color_scheme"), *dd = getpath(c->front_yaml, "style/color_scheme_dark");
    bool plain = EQ(light, str(dl, "native"));
    put(set, "style/color_scheme", plain ? vnull() : vstr(light));
    // Squirrel goes back to its own colours in dark mode unless it is told a scheme for it.
    if (!follow) dark = light;
    put(set, "style/color_scheme_dark", EQ(dark, str(dd, EQ(e->id, "squirrel") ? "native" : light)) ? vnull() : vstr(dark));
    Strs want = {0}, mine = patched_presets(c); Val *us = get(reg, "schemes"), *dev = dev_schemes();
    for (int i = 0; i < us->n; i++) { const char *id = str(get(us->v[i], "id"), ""); spush(&want, id); put(set, fmt("preset_color_schemes/%s", id), preset_body(us->v[i])); }
    for (int i = 0; i < dev->n; i++) {
      const char *id = str(get(dev->v[i], "id"), "");
      if ((EQ(id, light) || EQ(id, dark)) && !shas(&want, id)) { spush(&want, id); put(set, fmt("preset_color_schemes/%s", id), preset_body(dev->v[i])); }
    }
    for (int i = 0; i < mine.n; i++) if (!shas(&want, mine.v[i]) && ours(reg, mine.v[i])) put(set, fmt("preset_color_schemes/%s", mine.v[i]), vnull());
    put(reg, "managedIDs", vstrs(&want));
  }
  const char *const *o = app_opts(e);
  Val *apps = get(s, "apps"), *was = get(read_settings(c), "apps"), *fac = get(c->front_yaml, "app_options");
  for (int pass = 0; *o && pass < 2; pass++) {
    Val *m = pass ? was : apps;
    for (int i = 0; m && m->t == V_MAP && i < m->n; i++) {
      if (pass && get(apps, m->k[i])) continue;
      for (int k = 0; o[k]; k++) {
        bool v = !pass && truth(get(m->v[i], o[k]), false), d = truth(get(get(fac, m->k[i]), o[k]), false);
        put(set, fmt("app_options/%s/%s", m->k[i], o[k]), v == d ? vnull() : vbool(v));
      }
    }
  }
  return set;
}

static void def_put(const Ctx *c, Val *set, const char *path, Val *v, const Val *fallback) {
  // A factory value is not copied into the patch, but one that stands there already is left standing.
  Val *d = getpath(c->def_yaml, path);
  if (!d) d = (Val *)fallback;
  put(set, path, d && same(v, d) && !custom_get(&c->def, path) ? vnull() : v);
}
static Val *compile_default(const Ctx *c, const Val *s, const Strs *saved) {
  Val *set = vmap();
  Strs ids = strs(get(s, "schemas")), fac = schema_ids(get(c->def_yaml, "schema_list"));
  if (ids.n) {
    Val *l = vlist(); bool eq = ids.n == fac.n && !custom_get(&c->def, "schema_list");
    for (int i = 0; i < ids.n; i++) { Val *m = vmap(); put(m, "schema", vstr(ids.v[i])); push(l, m); if (eq && !EQ(ids.v[i], fac.v[i])) eq = false; }
    Strs cur = schema_ids(custom_get(&c->def, "schema_list"));
    if (!(cur.n == ids.n && EQ(sjoin(&cur, "/"), sjoin(&ids, "/")))) put(set, "schema_list", eq ? vnull() : l);
  } else put(set, "schema_list", vnull());
  int ps = (int)num(get(s, "pageSize"), 5);
  def_put(c, set, "menu/page_size", vint(ps < 1 ? 1 : ps > 10 ? 10 : ps), vint(5));
  def_put(c, set, "ascii_composer/good_old_caps_lock", vbool(truth(get(s, "goodOldCaps"), false)), vbool(false));
  for (int i = 0; i < LEN(kSwitchKeys); i++) {
    char *p = fmt("ascii_composer/switch_key/%s", kSwitchKeys[i].key);
    const char *v = str(getpath(s, fmt("switchKey/%s", kSwitchKeys[i].key)), kSwitchKeys[i].def);
    def_put(c, set, p, vstr(v), vstr(kSwitchKeys[i].def));
  }
  Strs hk = strs(get(s, "hotkeys"));
  put(set, "switcher/hotkeys", hk.n ? vstrs(&hk) : vnull());
  const char *cap = str(get(s, "caption"), "");
  put(set, "switcher/caption", *cap ? vstr(cap) : vnull());
  Strs fs = strs(getpath(c->def_yaml, "switcher/save_options"));
  put(set, "switcher/save_options", !saved->n || same_set(saved, &fs) ? vnull() : vstrs(saved));
  for (int i = 0; i < 2; i++) {
    Val *v = get(s, i ? "halfShape" : "fullShape");
    put(set, punct_path(c, i ? "half_shape" : "full_shape"), v && v->t == V_MAP && v->n ? v : vnull());
  }
  Val *kb = get(s, "keyBindings"), *l = vlist(); Strs seen = {0};
  for (int i = 0; kb && kb->t == V_LIST && i < kb->n; i++) {
    const char *a = str(get(kb->v[i], "accept"), "");
    if (!*a || is_tab(kb->v[i])) continue;
    spush(&seen, a); push(l, kb->v[i]);
  }
  for (int i = 0; truth(get(s, "tabPaging"), false) && i < 2; i++) {
    if (shas(&seen, kTab[i][0])) continue;
    Val *b = vmap(); put(b, "when", vstr("has_menu")); put(b, "accept", vstr(kTab[i][0])); put(b, "send", vstr(kTab[i][1])); push(l, b);
  }
  put(set, BINDINGS, l->n ? l : vnull());
  return set;
}

// ---- planning and writing

static const char *plan_file(Val *plan, const Custom *c, const Val *set) {
  if (c->err) return fmt("error.refusedToOverwrite|%s|%s", basename_of(c->path), c->err);
  bool any = false;
  for (int i = 0; i < set->n; i++) any |= set->v[i]->t != V_NULL;
  if (!c->there && !any) return 0;  // no file full of nothing
  const char *base = c->there ? c->text : fmt("# %s\n# Written by Squirrel Panel; you can edit it by hand.\n\npatch:\n", basename_of(c->path));
  char *out; const char *err = yaml_edit(base, "patch", set, &out);
  if (err) return fmt("error.edit|%s|%s", basename_of(c->path), replace_all(err, "|", " "));
  if (c->there && EQ(out, c->text)) return 0;
  Val *v = vmap();
  put(v, "file", vstr(basename_of(c->path))); put(v, "path", vstr(c->path));
  put(v, "before", c->there ? vstr(read_file(c->path, 0)) : vnull()); put(v, "after", vstr(out));
  push(plan, v);
  return 0;
}
static const char *plan_all(const Ctx *c, const Val *st, Val *plan, Val *reg) {
  const Val *s = get(st, "settings"), *ice = get(st, "ice"); const char *err;
  if (!s || s->t != V_MAP || !ice || ice->t != V_MAP) return "error.badRequest";
  Strs ids = strs(get(s, "schemas"));
  for (int i = 0; i < ids.n; i++) if (!good_id(ids.v[i])) return "error.badName";
  Strs saved = strs(get(s, "saveOptions"));
  Val *iset = compile_ice(c, ice, &saved);
  if (iset->n && (err = plan_file(plan, &c->ice, iset))) return err;
  const char *py = active_pinyin(s);
  if (!EQ(py, "rime_ice")) {
    Custom d = custom_load(user_path(c->e, fmt("%s.custom.yaml", py)));
    Val *pf = custom_get(&d, "translator/preedit_format"), *set = vmap();
    bool is = pf && pf->t == V_LIST && !pf->n, want = truth(get(ice, "rawCode"), false);
    if (is != want) { put(set, "translator/preedit_format", want ? vlist() : vnull()); if ((err = plan_file(plan, &d, set))) return err; }
  }
  if (c->e->config && (err = plan_file(plan, &c->front, compile_front(c, s, reg)))) return err;
  return plan_file(plan, &c->def, compile_default(c, s, &saved));
}
const char *panel_plan(const Env *e, const Val *st, Val **plan) {
  Ctx c = ctx_load(e); *plan = vlist();
  return plan_all(&c, st, *plan, schemes_load(e));
}
const char *panel_write(const Env *e, const Val *plan) {
  const char *err = plan->n ? mkdirs(e->user) : 0;
  for (int i = 0; i < plan->n && !err; i++) {
    const char *p = str(get(plan->v[i], "path"), "");
    if (!(err = backup_bak(p))) err = write_text(p, str(get(plan->v[i], "after"), ""));
  }
  return err;
}
const char *panel_apply(const Env *e, const Val *st, bool *changed) {
  Ctx c = ctx_load(e); Val *plan = vlist(), *reg = schemes_load(e), *old = copy(get(reg, "managedIDs")); const char *err;
  if ((err = plan_all(&c, st, plan, reg))) return err;
  const Val *ice = get(st, "ice"), *before = read_ice(&c, read_settings(&c));
  bool corr = ice_template(&c).y && !same(get(ice, "correction"), get(before, "correction"));
  *changed = plan->n || corr;
  if (*changed && is_dir(e->user) && (err = backup_auto(e))) return err;
  if ((corr || truth(getpath(ice, "correction/on"), false)) && ice_template(&c).y) {
    if ((err = write_correction(e, ice))) return err;
  }
  if ((err = panel_write(e, plan))) return err;
  Strs fz = strs(get(ice, "fuzzy"));
  if (ice_template(&c).y && !same(get(ice, "fuzzy"), get(before, "fuzzy"))) {
    if ((err = mkdirs(user_path(e, ".squirrel-panel")))) return err;
    if ((err = write_text(user_path(e, ".squirrel-panel/fuzzy.txt"), sjoin(&fz, "\n")))) return err;
  }
  return same(old, get(reg, "managedIDs")) ? 0 : schemes_store(e, reg);
}

// ---- the page's state

Val *panel_state(const Env *e) {
  Ctx c = ctx_load(e); Val *r = vmap(), *m = vmap(), *reg = schemes_load(e);
  Env all[4]; int n = env_all(all); Val *fl = vlist();
  for (int i = 0; i < n; i++) { Val *x = vmap(); put(x, "id", vstr(all[i].id)); put(x, "name", vstr(all[i].name)); put(x, "installed", vbool(all[i].installed)); push(fl, x); }
  put(m, "os", vstr(os_name())); put(m, "id", vstr(e->id)); put(m, "name", vstr(e->name));
  put(m, "config", vstr(e->config ? e->config : "")); put(m, "user", vstr(e->user)); put(m, "shared", vstr(e->shared ? e->shared : ""));
  put(m, "version", vstr(e->version ? e->version : "")); put(m, "installed", vbool(e->installed)); put(m, "custom", vbool(e->custom));
  put(m, "userDirReady", vbool(is_dir(e->user))); put(m, "canDeploy", vbool(e->tool && !g_envopts.no_deploy && (!e->custom || ends(e->tool, "rime_deployer"))));
  put(m, "frontends", fl);
  Val *f = vlist(), *ao = vlist();
  for (int i = 0; i < LEN(kFields); i++) if (field_path(e, &kFields[i])) push(f, vstr(kFields[i].id));
  if (has_schemes(e)) push(f, vstr("scheme"));
  for (const char *const *o = app_opts(e); *o; o++) push(ao, vstr(*o));
  put(m, "fields", f); put(m, "appOptions", ao);
  put(r, "env", m);
  Val *s = read_settings(&c);
  put(r, "settings", s);
  put(r, "ice", read_ice(&c, s));
  put(r, "schemas", schema_list(e));
  put(r, "schemes", has_schemes(e) ? all_schemes(&c, reg) : vlist());
  put(r, "userSchemes", get(reg, "schemes")); put(r, "enabledSchemes", get(reg, "enabledIDs"));
  Val *fz = vlist();
  for (int i = 0; i < LEN(kFuzzy); i++) { Val *x = vmap(); put(x, "rule", vstr(kFuzzy[i].rule)); put(x, "label", vstr(kFuzzy[i].label)); put(x, "group", vstr(kFuzzy[i].group)); push(fz, x); }
  put(r, "fuzzyRules", fz);
  Val *w = vlist(); const Custom *cs[] = {&c.front, &c.def, &c.ice};
  for (int i = 0; i < 3; i++) if (cs[i]->err) { Val *x = vmap(); put(x, "file", vstr(basename_of(cs[i]->path))); put(x, "error", vstr(cs[i]->err)); push(w, x); }
  put(r, "unparsable", w);
  // Keys the original panel writes for Squirrel, which Squirrel does not read.
  Val *kb = EQ(e->id, "squirrel") ? custom_get(&c.front, "key_bindings") : 0;
  put(r, "deadKeyBindings", vbool(kb != 0));
  return r;
}

// ---- resets

const char *panel_reset_managed(const Env *e) {
  Ctx c = ctx_load(e); Val *reg = schemes_load(e), *plan = vlist(), *f = vmap(), *d = vmap(), *ic = vmap(); const char *err;
  for (int i = 0; i < LEN(kFields); i++) { const char *w, *p = field_path(e, &kFields[i]); if (p) put(f, split_words(p, &w), vnull()); }
  put(f, "style/color_scheme", vnull()); put(f, "style/color_scheme_dark", vnull());
  Strs mine = patched_presets(&c);
  for (int i = 0; i < mine.n; i++) if (ours(reg, mine.v[i])) put(f, fmt("preset_color_schemes/%s", mine.v[i]), vnull());
  Val *apps = get(read_settings(&c), "apps");
  for (int i = 0; apps && i < apps->n; i++) for (const char *const *o = app_opts(e); *o; o++) put(f, fmt("app_options/%s/%s", apps->k[i], *o), vnull());
  const char *dk[] = {"schema_list", "menu/page_size", "ascii_composer/good_old_caps_lock", "switcher/hotkeys", "switcher/caption",
    "switcher/save_options", "punctuator/full_shape", "punctuator/half_shape", "punctuator/full_shape/+", "punctuator/half_shape/+"};
  for (int i = 0; i < LEN(dk); i++) put(d, dk[i], vnull());
  for (int i = 0; i < LEN(kSwitchKeys); i++) put(d, fmt("ascii_composer/switch_key/%s", kSwitchKeys[i].key), vnull());
  Val *b = custom_get(&c.def, BINDINGS), *l = vlist();  // only the Tab pair is ours
  for (int i = 0; b && b->t == V_LIST && i < b->n; i++) if (!is_tab(b->v[i])) push(l, b->v[i]);
  if (b) put(d, BINDINGS, l->n ? l : vnull());
  const char *ik[] = {"switches", "menu/page_size", "traditionalize/opencc_config", "engine/translators", "engine/filters", "schema/dependencies", "speller/algebra"};
  for (int i = 0; i < LEN(ik); i++) put(ic, ik[i], vnull());
  if (e->config && (err = plan_file(plan, &c.front, f))) return err;
  if ((err = plan_file(plan, &c.def, d)) || (err = plan_file(plan, &c.ice, ic))) return err;
  if (plan->n && (err = backup_auto(e))) return err;
  if ((err = panel_write(e, plan))) return err;
  return write_correction(e, vmap());
}
const char *panel_reset_all(const Env *e, int *count) {
  Strs l = list_dir(e->user); const char *err = is_dir(e->user) ? backup_auto(e) : 0;
  for (int i = 0; i < l.n && !err; i++) {
    if (!ends(l.v[i], ".custom.yaml")) continue;
    char *p = user_path(e, l.v[i]);
    if (!(err = backup_bak(p)) && !(err = remove_tree(p))) ++*count;
  }
  return err;
}
const char *panel_reset_ice(const Env *e) {
  Ctx c = ctx_load(e); const char *err; Val *plan = vlist(), *d = vmap();
  Val *sw = get(ice_template(&c).y, "switches"); Strs cur = strs(custom_get(&c.def, "switcher/save_options")), keep = {0};
  if (!sw) return "error.iceMissing";
  if (custom_get(&c.def, "switcher/save_options")) {  // back to the factory's list, other schemas' switches kept
    Strs fac = strs(getpath(c.def_yaml, "switcher/save_options")); bool other = false;
    keep = fac;
    for (int i = 0; i < cur.n; i++) {
      bool mine = shas(&fac, cur.v[i]);
      for (int k = 0; k < sw->n; k++) mine |= EQ(str(get(sw->v[k], "name"), ""), cur.v[i]);
      if (!mine) { spush(&keep, cur.v[i]); other = true; }
    }
    put(d, "switcher/save_options", other ? vstrs(&keep) : vnull());
    if ((err = plan_file(plan, &c.def, d))) return err;
  }
  if ((err = backup_auto(e)) || (err = backup_bak(c.ice.path)) || (err = panel_write(e, plan))) return err;
  if ((err = remove_tree(c.ice.path))) return err;
  return write_correction(e, vmap());
}
const char *panel_fix_spaces(const Env *e, int *files) {
  Strs l = list_dir(e->user); const char *err = 0;
  for (int i = 0; i < l.n && !err; i++) {
    if (!ends(l.v[i], ".custom.yaml")) continue;
    char *p = user_path(e, l.v[i]), *t = read_file(p, 0); int n = 0;
    char *f = t ? fix_indent_spaces(t, &n) : 0;
    if (!n) continue;
    if (!(err = backup_bak(p)) && !(err = write_text(p, f))) ++*files;
  }
  return err;
}
