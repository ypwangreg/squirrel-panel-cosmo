#include "edit.h"
#include <string.h>

// ---- finding a path

enum { DEEP = 12 };
typedef struct { Val *m[DEEP]; int i[DEEP]; int n; } Ent;       // the entry and the maps it is in
typedef struct { Ent e[32]; int n; } Ents;

static void locate(Val *m, const Strs *p, int from, Ent at, Ents *out) {
  if (!m || m->t != V_MAP || at.n == DEEP) return;
  for (int to = p->n; to > from; to--) {  // the longest key first: a flat key wins over a nested one
    Strs part = {p->v + from, to - from, 0};
    char *key = sjoin(&part, "/");
    for (int i = 0; i < m->n; i++) {
      if (!EQ(m->k[i], key)) continue;
      Ent e = at; e.m[e.n] = m; e.i[e.n++] = i;
      if (to == p->n) { if (out->n < 32) out->e[out->n++] = e; }
      else locate(m->v[i], p, to, e, out);
    }
  }
}
static Ents find(Val *root, const char *path) {
  Ents r = {0}; Strs p = ssplit(path, '/'); Ent e = {0};
  locate(root, &p, 0, e, &r);
  return r;
}
Val *custom_patch(const Custom *c) { return get(c->doc, "patch"); }
Val *custom_get(const Custom *c, const char *path) {
  Ents r = find(custom_patch(c), path);
  return r.n ? r.e[0].m[r.e[0].n - 1]->v[r.e[0].i[r.e[0].n - 1]] : 0;
}

// ---- lines

static size_t bytes(const char *line, int col) {  // where column `col` (in characters) starts
  const char *p = line;
  while (*p && col-- > 0) { p++; while ((*p & 0xC0) == 0x80) p++; }
  return p - line;
}
static void cut(Strs *l, int a, int b) {  // lines a..b
  memmove(l->v + a, l->v + b + 1, (l->n - b - 1) * sizeof *l->v);
  l->n -= b - a + 1;
}
static void paste(Strs *l, int at, const char *text) {
  Strs t = ssplit(text, '\n');
  for (int i = 0; i + 1 < t.n; i++) sinsert(l, at + i, t.v[i]);  // text ends with a newline
}
static bool own_line(const Strs *l, const Val *m, int i) {
  const char *s = l->v[m->kl[i]];
  return strspn(s, " ") == bytes(s, m->kc[i]);
}
static bool scalarish(const Val *v) { return (v->t != V_LIST && v->t != V_MAP) || !v->n; }

// The end of a | text counts the empty lines after it; no value needs to own those.
static void trim_last(const Strs *l, Val *v) {
  while (v->last > v->l0 && (v->last >= l->n || !l->v[v->last][strspn(l->v[v->last], " ")])) v->last--;
  for (int i = 0; i < v->n; i++) trim_last(l, v->v[i]);
}

static const char *replace(Strs *l, Val *m, int i, const Val *v) {
  if (!own_line(l, m, i)) return "error.yamlLayout";
  Val *old = m->v[i];
  int kl = m->kl[i];
  const char *line = l->v[kl];
  const char *colon = strchr(line + bytes(line, m->ke[i]), ':');
  if (!colon) return "error.yamlLayout";
  const char *head = dupn(line, colon + 1 - line);
  bool block = !old->flow && !scalarish(old);
  bool span = !block && old->l0 == old->l1;   // stands on one line: what follows it can stay
  const char *ol = l->v[old->l0];
  const char *rest = span ? ol + bytes(ol, old->c1) : "";
  if (scalarish(v)) {
    char *t = yaml_scalar(v);
    if (span) {
      char *before = dupn(ol, bytes(ol, old->c0));
      l->v[old->l0] = fmt("%s%s%s%s", before, ends(before, ":") ? " " : "", t, rest);
    } else {
      cut(l, kl, old->last); sinsert(l, kl, fmt("%s %s", head, t));
    }
    return 0;
  }
  Buf b = {0};
  if (block && old->l0 > kl) {
    yaml_dump(&b, v, old->c0);
    cut(l, old->l0, old->last); paste(l, old->l0, bstr(&b));
  } else {
    yaml_dump(&b, v, m->kc[i] + 2);
    if (old->l0 != kl) rest = "";
    int last = old->last < kl ? kl : old->last;
    cut(l, kl, last);
    sinsert(l, kl, fmt("%s%s", head, rest));
    paste(l, kl + 1, bstr(&b));
  }
  return 0;
}

// An entry inside {…} cannot be cut out by lines: the outermost flow value is written again.
static const char *through_flow(Strs *l, Ent *e, const Val *v) {
  int f = 1;
  while (!e->m[f]->flow) f++;
  Val *m = e->m[e->n - 1];
  if (v) m->v[e->i[e->n - 1]] = (Val *)v; else drop(m, m->k[e->i[e->n - 1]]);
  Val *outer = e->m[f];
  Val *fresh = copy(outer);
  return replace(l, e->m[f - 1], e->i[f - 1], fresh);
}
static bool in_flow(const Ent *e) {
  for (int i = 1; i < e->n; i++) if (e->m[i]->flow) return true;
  return false;
}

static const char *remove_entry(Strs *l, Ent e) {
  while (e.n > 1 && e.m[e.n - 1]->n == 1) e.n--;  // the last member takes its map with it
  if (in_flow(&e)) return through_flow(l, &e, 0);
  Val *m = e.m[e.n - 1]; int i = e.i[e.n - 1];
  if (!own_line(l, m, i)) return "error.yamlLayout";
  int last = m->v[i]->last;
  cut(l, m->kl[i], last < m->kl[i] ? m->kl[i] : last);
  return 0;
}

static const char *add(Strs *l, int at, int indent, const char *path, const Val *v) {
  Buf b = {0}; char *pad = dupn("                                ", indent < 32 ? indent : 32);
  if (scalarish(v)) bprintf(&b, "%s%s: %s\n", pad, yaml_key(path), yaml_scalar(v));
  else { bprintf(&b, "%s%s:\n", pad, yaml_key(path)); yaml_dump(&b, v, indent + 2); }
  paste(l, at, bstr(&b));
  return 0;
}

static char *join_lines(Strs *l) {
  while (l->n && !*l->v[l->n - 1]) l->n--;
  return l->n ? fmt("%s\n", sjoin(l, "\n")) : dups("");
}

// One path; `*text` becomes the new text.
static const char *edit_one(char **text, const char *root, const char *path, const Val *v) {
  const char *err;
  for (int round = 0; round < 3; round++) {
    Val *doc = yaml_load(*text, &err);
    if (!doc) return err;
    if (doc->t != V_MAP && doc->t != V_NULL) return "error.yaml.notMapping";
    Strs l = ssplit(*text, '\n');
    while (l.n && !*l.v[l.n - 1]) l.n--;
    trim_last(&l, doc);
    bool del = v->t == V_NULL;
    Val *sec = root ? get(doc, root) : doc;
    int ri = -1;
    if (root) for (int i = 0; i < doc->n; i++) if (EQ(doc->k[i], root)) ri = i;

    if (!sec) {                                   // no such section yet
      if (del) return 0;
      if (doc->flow) return "error.yamlLayout";
      int at = doc->t == V_MAP && doc->n ? doc->last + 1 : l.n;
      sinsert(&l, at, fmt("%s:", root));
      *text = join_lines(&l);
      continue;
    }
    if (sec->t != V_MAP && sec->t != V_NULL) return "error.yaml.notMapping";
    if (sec->t == V_NULL || !sec->n || sec->flow) {
      Ents r = find(sec, path);
      if (del && !r.n) return 0;
      if (!root) { if (sec->flow) return "error.yamlLayout"; return add(&l, l.n, 0, path, v), *text = join_lines(&l), NULL; }
      if (sec->t == V_MAP && sec->n) {            // patch: {a: 1} becomes a block
        if ((err = replace(&l, doc, ri, sec))) return err;
        *text = join_lines(&l);
        continue;
      }
      const char *line = l.v[doc->kl[ri]];        // patch:   patch: {}   patch: ~
      const char *colon = strchr(line + bytes(line, doc->ke[ri]), ':');
      if (!colon || sec->last > doc->kl[ri]) return "error.yamlLayout";
      const char *ol = l.v[sec->l0];
      const char *rest = sec->l0 == doc->kl[ri] ? ol + bytes(ol, sec->c1) : colon + 1;
      l.v[doc->kl[ri]] = fmt("%.*s%s", (int)(colon + 1 - line), line, rest);
      add(&l, doc->kl[ri] + 1, doc->kc[ri] + 2, path, v);
      *text = join_lines(&l);
      return 0;
    }

    Ents r = find(sec, path);
    if (!r.n) {
      if (del) return 0;
      add(&l, sec->last + 1, sec->kc[0], path, v);
    } else {
      Ent e = r.e[0];
      Val *m = e.m[e.n - 1]; int i = e.i[e.n - 1];
      if (!del && same(m->v[i], v) && m->v[i]->t == v->t) return 0;
      err = del ? remove_entry(&l, e) : in_flow(&e) ? through_flow(&l, &e, v) : replace(&l, m, i, v);
      if (err) return err;
    }
    *text = join_lines(&l);
    if (!(del && r.n > 1)) return 0;              // the same path written twice: remove them all
    round = 0;
  }
  return "error.yamlLayout";
}

static void tree_set(Val *sec, const char *path, const Val *v) {
  for (;;) {
    Ents r = find(sec, path);
    if (!r.n) { if (v->t != V_NULL) put(sec, path, (Val *)v); return; }
    Ent e = r.e[0];
    if (v->t != V_NULL) { e.m[e.n - 1]->v[e.i[e.n - 1]] = (Val *)v; return; }
    while (e.n > 1 && e.m[e.n - 1]->n == 1) e.n--;
    drop(e.m[e.n - 1], e.m[e.n - 1]->k[e.i[e.n - 1]]);
  }
}

const char *yaml_edit(const char *text, const char *root, const Val *set, char **out) {
  const char *err;
  if (starts(text, "\xEF\xBB\xBF")) text += 3;
  bool crlf = strstr(text, "\r\n");
  char *t = crlf ? replace_all(text, "\r\n", "\n") : dups(text);
  Val *want = yaml_load(t, &err);
  if (!want) return err;
  want = copy(want);
  if (want->t == V_NULL) want = vmap();
  if (want->t != V_MAP) return "error.yaml.notMapping";
  char *before = t;
  for (int i = 0; i < set->n; i++) if ((err = edit_one(&t, root, set->k[i], set->v[i]))) return err;

  Val *sec = root ? get(want, root) : want;
  if (root && (!sec || sec->t == V_NULL)) { sec = vmap(); put(want, root, sec); }
  for (int i = 0; i < set->n; i++) tree_set(sec, set->k[i], set->v[i]);
  Val *have = yaml_load(t, &err);
  if (!have) return fmt("error.verify|%s", err);
  if (have->t == V_MAP && root && !get(have, root)) put(have, root, vnull());
  if (have->t == V_NULL) { have = vmap(); if (root) put(have, root, vnull()); }
  if (!same(want, have)) return "error.verify|";
  *out = EQ(before, t) ? dups(text) : crlf ? replace_all(t, "\n", "\r\n") : t;
  return 0;
}

// ---- files

char *fix_indent_spaces(const char *s, int *fixed) {
  Buf b = {0}; bool lead = true; int n = 0;
  while (*s) {
    const unsigned char *u = (const unsigned char *)s;
    int k = 0;
    if (lead) {
      if (u[0] == 0xC2 && u[1] == 0xA0) k = 2;                                          // U+00A0
      else if (u[0] == 0xE2 && u[1] == 0x80 && ((u[2] >= 0x80 && u[2] <= 0x8A) || u[2] == 0xAF)) k = 3;
      else if (u[0] == 0xE2 && u[1] == 0x81 && u[2] == 0x9F) k = 3;
      else if (u[0] == 0xE3 && u[1] == 0x80 && u[2] == 0x80) k = 3;                      // U+3000
    }
    if (k) { bputc(&b, ' '); s += k; n++; continue; }
    if (*s == '\n') lead = true; else if (*s != ' ') lead = false;
    bputc(&b, *s++);
  }
  if (fixed) *fixed = n;
  return bstr(&b);
}

Custom custom_load(const char *path) {
  Custom c = {.path = dups(path), .text = "", .doc = vmap()};
  c.there = exists(path);
  if (!c.there) return c;
  size_t n = 0; char *t = read_file(path, &n);
  if (!t) { c.err = "error.unreadable"; return c; }
  if (strlen(t) != n) { c.err = "error.notText"; return c; }
  c.text = fix_indent_spaces(t, 0);
  Val *d = yaml_load(c.text, &c.err);
  if (!d) return c;
  Val *p = get(d, "patch");
  if ((d->t != V_MAP && d->t != V_NULL) || (p && p->t != V_MAP && p->t != V_NULL)) { c.err = "error.yaml.notMapping"; return c; }
  if (d->t == V_MAP) c.doc = d;
  return c;
}
