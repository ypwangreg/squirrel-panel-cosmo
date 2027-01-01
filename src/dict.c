#include "dict.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

enum { MAX_DICT = 256 * 1024 };

static bool is_phrases(const char *n) { return starts(n, "custom_phrase") && ends(n, ".txt"); }
static bool editable(const char *n) { return safe_name(n) && (is_phrases(n) || ends(n, ".dict.yaml")); }

Val *dict_list(const Env *e) {
  Val *r = vmap(), *f = vlist(), *u = vlist(); Strs l = list_dir(e->user); bool have = false;
  for (int i = 0; i < l.n; i++) {
    char *p = user_path(e, l.v[i]); Val *v = vmap();
    put(v, "name", vstr(l.v[i]));
    if (ends(l.v[i], ".userdb") && is_dir(p)) {
      put(v, "size", vint(tree_size(p))); put(v, "time", vint(file_mtime(p))); push(u, v);
    } else if (editable(l.v[i]) && !is_dir(p) && !is_link(p) && file_size(p) < MAX_DICT) {
      have |= EQ(l.v[i], "custom_phrase.txt");
      put(v, "size", vint(file_size(p))); put(v, "kind", vstr(is_phrases(l.v[i]) ? "phrases" : "dict")); push(f, v);
    }
  }
  if (!have) { Val *v = vmap(); put(v, "name", vstr("custom_phrase.txt")); put(v, "size", vint(-1)); put(v, "kind", vstr("phrases")); push(f, v); }
  put(r, "files", f); put(r, "learned", u);
  return r;
}

const char *dict_load(const Env *e, const char *name, Val **rows) {
  if (!editable(name)) return "error.badName";
  char *p = user_path(e, name); *rows = vlist();
  if (!exists(p)) return is_phrases(name) ? 0 : "error.unreadable";
  size_t n; char *t = file_size(p) < MAX_DICT ? read_file(p, &n) : 0;
  if (!t) return "error.unreadable";
  if (strlen(t) != n) return "error.notText";
  Strs l = ssplit(replace_all(t, "\r\n", "\n"), '\n');
  if (l.n && !*l.v[l.n - 1]) l.n--;
  bool head = !is_phrases(name);  // a .dict.yaml starts with YAML, up to the line "..."
  for (int i = 0; i < l.n; i++) {
    const char *s = l.v[i]; Val *v = vmap();
    Strs f = ssplit(s, '\t');
    if (head || !*trim(s) || *s == '#' || f.n > 3) {
      put(v, "c", vstr(s));
      if (head && EQ(trim(s), "...")) head = false;
    } else {
      put(v, "w", vstr(f.v[0])); put(v, "k", vstr(f.n > 1 ? f.v[1] : "")); put(v, "n", vstr(f.n > 2 ? f.v[2] : ""));
    }
    push(*rows, v);
  }
  return 0;
}
const char *dict_save(const Env *e, const char *name, const Val *rows) {
  if (!editable(name) || !rows || rows->t != V_LIST) return "error.badName";
  char *p = user_path(e, name); Buf b = {0}; const char *err;
  if (is_link(p) || file_size(p) >= MAX_DICT) return "error.unreadable";
  if (!exists(p) && !is_phrases(name)) return "error.badName";
  if (!exists(p)) bprintf(&b, "# Rime table\n# coding: utf-8\n#@/db_name\t%s\n#@/db_type\ttabledb\n#\n# word<Tab>code<Tab>weight\n", name);
  for (int i = 0; i < rows->n; i++) {
    const Val *v = rows->v[i]; const char *c = str(get(v, "c"), 0);
    if (c) { if (strchr(c, '\n')) return "error.badRequest"; bprintf(&b, "%s\n", c); continue; }
    const char *w = trim(str(get(v, "w"), "")), *k = trim(str(get(v, "k"), "")), *n = trim(str(get(v, "n"), ""));
    if (!*w && !*k) continue;
    if (strpbrk(w, "\t\r\n") || strpbrk(k, "\t\r\n") || strpbrk(n, "\t\r\n") || *w == '#') return "error.badRequest";
    bprintf(&b, "%s", w);
    if (*k || *n || is_phrases(name)) bprintf(&b, "\t%s", k);
    if (*n) bprintf(&b, "\t%s", n);
    bputc(&b, '\n');
  }
  if ((err = mkdirs(e->user)) || (err = backup_bak(p))) return err;
  return write_text(p, bstr(&b));
}

const char *learned_remove(const Env *e, const char *name) {
  if (!safe_name(name) || !ends(name, ".userdb") || !is_dir(user_path(e, name))) return "error.badName";
  return move_to_trash(e, user_path(e, name));
}

// ---- pinyin

static char *s_words, *s_chars;  // kept for the life of the program
static char *keep(const char *name) { char *t = resource(name, 0); return strdup(t ? t : ""); }

static const char *char_pinyin(const char *c, size_t n) {
  for (const char *l = s_chars; *l;) {
    const char *tab = strchr(l, '\t'), *end = strchr(l, '\n');
    if (!tab || !end) break;
    for (const char *p = tab + 1; p < end;) {
      size_t k = 1; while ((p[k] & 0xC0) == 0x80) k++;
      if (k == n && !memcmp(p, c, n)) return dupn(l, tab - l);
      p += k;
    }
    l = end + 1;
  }
  return 0;
}
// Splits "zhongguo" so that every part is a syllable of the table and there are `want` of them.
static bool split(const char *s, int want, Strs *out) {
  if (!*s || !want) return !*s && !want;
  for (int k = (int)strlen(s) < 6 ? (int)strlen(s) : 6; k > 0; k--) {
    char *q = fmt("\n%.*s\t", k, s);
    if (!strstr(s_chars, q)) continue;
    int n = out->n; spush(out, dupn(s, k));
    if (split(s + k, want - 1, out)) return true;
    out->n = n;
  }
  return false;
}
char *pinyin_of(const char *word) {
  if (!s_chars) { s_chars = keep("data/pinyin.txt"); s_words = keep("data/correction_pinyin.txt"); }
  Strs r = {0}; int chars = 0; bool ascii = false;
  for (const unsigned char *p = (const unsigned char *)word; *p; p++) { if (*p < 128) ascii = true; if ((*p & 0xC0) != 0x80) chars++; }
  if (!ascii && chars > 1 && chars < 9) {  // a word knows better how its characters are read
    size_t n = strlen(word);
    for (const char *p = s_words; (p = strstr(p, word)); p += n) {
      if ((p[-1] != '\t' && p[-1] != ',') || (p[n] != '\n' && p[n] != ',' && p[n])) continue;
      const char *l = p; while (l > s_words && l[-1] != '\n') l--;
      if (split(dupn(l, strcspn(l, "\t")), chars, &r)) return sjoin(&r, " ");
    }
  }
  r.n = 0;
  for (const char *p = word; *p;) {
    size_t k = 1;
    if ((unsigned char)*p < 128) {
      while (isalnum((unsigned char)p[0]) && isalnum((unsigned char)p[k])) k++;
      if (isalnum((unsigned char)*p)) { char *w = dupn(p, k); for (char *q = w; *q; q++) *q = tolower((unsigned char)*q); spush(&r, w); }
    } else {
      while ((p[k] & 0xC0) == 0x80) k++;
      const char *y = char_pinyin(p, k);
      if (y) spush(&r, y); else if (k == 3 && (unsigned char)*p >= 0xE3 && (unsigned char)*p <= 0xE9) return "";
    }
    p += k;
  }
  return sjoin(&r, " ");
}

// ---- syncing (Rime's own, through a shared folder)

Val *sync_info(const Env *e) {
  Val *r = vmap(), *dev = vlist(); char *t = read_file(user_path(e, "installation.yaml"), 0);
  Val *y = t ? yaml_load(t, 0) : 0;
  const char *dir = str(get(y, "sync_dir"), ""), *id = str(get(y, "installation_id"), "");
  const char *d = *dir ? replace_all(dir, "\\", "/") : user_path(e, "sync");
  Strs l = list_dir(d);
  for (int i = 0; i < l.n; i++) {
    char *p = join(d, l.v[i]);
    if (!is_dir(p) || l.v[i][0] == '.') continue;
    Val *v = vmap(); put(v, "name", vstr(l.v[i])); put(v, "time", vint(file_mtime(p))); push(dev, v);
  }
  put(r, "id", vstr(id)); put(r, "dir", vstr(dir)); put(r, "effective", vstr(d)); put(r, "devices", dev);
  const char *cloud = host_os() == OS_MAC && ends(e->user, "/Library/Rime")
    ? fmt("%.*s/Library/Mobile Documents/com~apple~CloudDocs", (int)(strlen(e->user) - 13), e->user) : 0;
  put(r, "suggestion", vstr(cloud && is_dir(cloud) ? join(cloud, "RimeSync") : ""));
  return r;
}
const char *sync_set(const Env *e, const char *id, const char *dir) {
  for (const char *p = id; *p; p++) if (!isalnum((unsigned char)*p) && !strchr("_-.", *p)) return "error.badName";
  if (!*id || *id == '.') return "error.badName";
  bool abs = dir[0] == '/' || (isalpha((unsigned char)dir[0]) && dir[1] == ':');
  if ((*dir && !abs) || strpbrk(dir, "\r\n")) return "error.badPath";
  const char *err; char *p = user_path(e, "installation.yaml"), *t = read_file(p, 0), *out;
  if (!t && exists(p)) return "error.unreadable";
  Val *set = vmap();
  put(set, "installation_id", vstr(id)); put(set, "sync_dir", *dir ? vstr(dir) : vnull());
  if ((err = yaml_edit(t ? t : "", 0, set, &out))) return fmt("error.edit|installation.yaml|%s", err);
  if (*dir && (err = mkdirs(dir))) return err;
  if ((err = mkdirs(e->user)) || (err = backup_bak(p))) return err;
  return write_text(p, out);
}
