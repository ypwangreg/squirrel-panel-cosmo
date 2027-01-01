#include "val.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../third_party/libyaml/yaml.h"

static Val *mk(Type t) { Val *v = A(sizeof *v); v->t = t; return v; }
Val *vnull(void) { return mk(V_NULL); }
Val *vbool(bool b) { Val *v = mk(V_BOOL); v->b = b; return v; }
Val *vint(long long i) { Val *v = mk(V_INT); v->i = i; return v; }
Val *vdbl(double d) {
  if (d == floor(d) && fabs(d) < 1e15) return vint((long long)d);
  Val *v = mk(V_DBL); v->d = d; return v;
}
Val *vstr(const char *s) { Val *v = mk(V_STR); v->s = dups(s); return v; }
Val *vlist(void) { return mk(V_LIST); }
Val *vmap(void) { return mk(V_MAP); }
Val *vstrs(const Strs *l) { Val *v = vlist(); for (int i = 0; i < l->n; i++) push(v, vstr(l->v[i])); return v; }

static void *grow(void *old, int n, int cap, size_t sz) {
  void *p = A(cap * sz); if (n) memcpy(p, old, n * sz); return p;
}
void push(Val *l, Val *v) {
  if (l->n == l->cap) {
    int cap = l->cap ? l->cap * 2 : 8;
    l->v = grow(l->v, l->n, cap, sizeof *l->v);
    if (l->t == V_MAP) {
      l->k = grow(l->k, l->n, cap, sizeof *l->k);
      l->kl = grow(l->kl, l->n, cap, sizeof(int));
      l->kc = grow(l->kc, l->n, cap, sizeof(int));
      l->ke = grow(l->ke, l->n, cap, sizeof(int));
    }
    l->cap = cap;
  }
  l->v[l->n++] = v;
}
static int find(const Val *m, const char *k) {
  if (m && m->t == V_MAP) for (int i = 0; i < m->n; i++) if (EQ(m->k[i], k)) return i;
  return -1;
}
void put(Val *m, const char *k, Val *v) {
  int i = find(m, k);
  if (i >= 0) { m->v[i] = v; return; }
  push(m, v); m->k[m->n - 1] = dups(k);
}
void drop(Val *m, const char *k) {
  int i = find(m, k);
  if (i < 0) return;
  for (int j = i; j + 1 < m->n; j++) {
    m->v[j] = m->v[j + 1]; m->k[j] = m->k[j + 1];
    m->kl[j] = m->kl[j + 1]; m->kc[j] = m->kc[j + 1]; m->ke[j] = m->ke[j + 1];
  }
  m->n--;
}
Val *get(const Val *m, const char *k) { int i = find(m, k); return i < 0 ? 0 : m->v[i]; }
Val *getpath(const Val *m, const char *path) {
  Strs p = ssplit(path, '/');
  for (int i = 0; i < p.n && m; i++) m = get(m, p.v[i]);
  return (Val *)m;
}
Val *copy(const Val *v) {
  if (!v) return 0;
  Val *r = mk(v->t);
  r->b = v->b; r->i = v->i; r->d = v->d; r->s = v->s;
  for (int i = 0; i < v->n; i++) { push(r, copy(v->v[i])); if (v->t == V_MAP) r->k[i] = v->k[i]; }
  return r;
}
static bool empty(const Val *v) { return !v || v->t == V_NULL || (v->t == V_MAP && !v->n); }
bool same(const Val *a, const Val *b) {
  if (empty(a) || empty(b)) return empty(a) && empty(b);
  bool na = a->t == V_INT || a->t == V_DBL, nb = b->t == V_INT || b->t == V_DBL;
  if (na && nb) return num(a, 0) == num(b, 0);
  if (a->t != b->t) return false;
  if (a->t == V_BOOL) return a->b == b->b;
  if (a->t == V_STR) return EQ(a->s, b->s);
  if (a->n != b->n) return false;
  for (int i = 0; i < a->n; i++)
    if (!same(a->v[i], a->t == V_MAP ? get(b, a->k[i]) : b->v[i]) ||
        (a->t == V_MAP && !get(b, a->k[i]))) return false;
  return true;
}

const char *str(const Val *v, const char *def) {
  if (!v) return def;
  if (v->s) return v->s;
  switch (v->t) {
    case V_BOOL: return v->b ? "true" : "false";
    case V_INT: return fmt("%lld", v->i);
    case V_DBL: return fmt("%g", v->d);
    default: return def;
  }
}
bool truth(const Val *v, bool def) { return v && v->t == V_BOOL ? v->b : def; }
double num(const Val *v, double def) { return !v ? def : v->t == V_INT ? (double)v->i : v->t == V_DBL ? v->d : def; }
Strs strs(const Val *v) {
  Strs r = {0};
  if (v && v->t == V_LIST)
    for (int i = 0; i < v->n; i++) { const char *s = str(v->v[i], 0); if (s) spush(&r, s); }
  return r;
}

// ---- JSON

typedef struct { const char *p; const char *err; int depth; } J;
static void ws(J *j) { while (*j->p && strchr(" \t\r\n", *j->p)) j->p++; }
static void utf8(Buf *b, unsigned c) {
  if (c < 0x80) bputc(b, c);
  else if (c < 0x800) { bputc(b, 0xC0 | c >> 6); bputc(b, 0x80 | (c & 63)); }
  else if (c < 0x10000) { bputc(b, 0xE0 | c >> 12); bputc(b, 0x80 | (c >> 6 & 63)); bputc(b, 0x80 | (c & 63)); }
  else { bputc(b, 0xF0 | c >> 18); bputc(b, 0x80 | (c >> 12 & 63)); bputc(b, 0x80 | (c >> 6 & 63)); bputc(b, 0x80 | (c & 63)); }
}
static int hex4(const char *p) {
  int v = 0;
  for (int i = 0; i < 4; i++) {
    if (!isxdigit((unsigned char)p[i])) return -1;
    v = v * 16 + (isdigit((unsigned char)p[i]) ? p[i] - '0' : (p[i] | 32) - 'a' + 10);
  }
  return v;
}
static char *jstr(J *j) {
  Buf b = {0};
  for (j->p++; *j->p != '"'; j->p++) {
    unsigned char c = *j->p;
    if (c < 32) { j->err = "bad string"; return ""; }
    if (c != '\\') { bputc(&b, c); continue; }
    c = *++j->p;
    const char *e = "\"\\/bfnrt", *q = c ? strchr(e, c) : 0;
    if (q) { bputc(&b, "\"\\/\b\f\n\r\t"[q - e]); continue; }
    int u = c == 'u' ? hex4(j->p + 1) : -1;
    if (u <= 0) { j->err = "bad escape"; return ""; }  // \u0000 cannot be held
    j->p += 4;
    if (u >= 0xD800 && u < 0xDC00 && j->p[1] == '\\' && j->p[2] == 'u') {
      int lo = hex4(j->p + 3);
      if (lo >= 0xDC00 && lo < 0xE000) { u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00); j->p += 6; }
    }
    utf8(&b, u);
  }
  j->p++;
  return bstr(&b);
}
static Val *jval(J *j) {
  ws(j);
  char c = *j->p;
  if (j->depth > 64) { j->err = "too deep"; return vnull(); }
  if (c == '"') { char *s = jstr(j); return vstr(s); }
  if (c == '{' || c == '[') {
    Val *v = c == '{' ? vmap() : vlist();
    char close = c == '{' ? '}' : ']';
    j->p++; j->depth++; ws(j);
    if (*j->p == close) { j->p++; j->depth--; return v; }
    while (!j->err) {
      char *k = 0; ws(j);
      if (c == '{') {
        if (*j->p != '"') { j->err = "key expected"; break; }
        k = jstr(j); ws(j);
        if (*j->p != ':') { j->err = "colon expected"; break; }
        j->p++;
      }
      Val *x = jval(j);
      if (k) put(v, k, x); else push(v, x);
      ws(j);
      if (*j->p == ',') { j->p++; continue; }
      if (*j->p == close) { j->p++; break; }
      j->err = "comma expected";
    }
    j->depth--;
    return v;
  }
  if (!strncmp(j->p, "true", 4)) { j->p += 4; return vbool(true); }
  if (!strncmp(j->p, "false", 5)) { j->p += 5; return vbool(false); }
  if (!strncmp(j->p, "null", 4)) { j->p += 4; return vnull(); }
  if (c == '-' || isdigit((unsigned char)c)) {
    char *e, *e2; double d = strtod(j->p, &e); long long i = strtoll(j->p, &e2, 10);
    Val *v = e == e2 ? vint(i) : vdbl(d);
    j->p = e; return v;
  }
  j->err = "value expected";
  return vnull();
}
Val *json_parse(const char *s, const char **err) {
  J j = {s, 0, 0}; Val *v = jval(&j); ws(&j);
  if (!j.err && *j.p) j.err = "text after the value";
  if (err) *err = j.err;
  return j.err ? 0 : v;
}
static void jesc(Buf *b, const char *s) {
  bputc(b, '"');
  for (; *s; s++) {
    unsigned char c = *s;
    if (c == '"' || c == '\\') { bputc(b, '\\'); bputc(b, c); }
    else if (c == '\n') bputs(b, "\\n");
    else if (c < 32) bprintf(b, "\\u%04x", c);
    else bputc(b, c);
  }
  bputc(b, '"');
}
static void jout(Buf *b, const Val *v) {
  if (!v) { bputs(b, "null"); return; }
  switch (v->t) {
    case V_NULL: bputs(b, "null"); break;
    case V_BOOL: bputs(b, v->b ? "true" : "false"); break;
    case V_INT: bprintf(b, "%lld", v->i); break;
    case V_DBL: bprintf(b, "%.15g", v->d); break;
    case V_STR: jesc(b, v->s); break;
    default:
      bputc(b, v->t == V_MAP ? '{' : '[');
      for (int i = 0; i < v->n; i++) {
        if (i) bputc(b, ',');
        if (v->t == V_MAP) { jesc(b, v->k[i]); bputc(b, ':'); }
        jout(b, v->v[i]);
      }
      bputc(b, v->t == V_MAP ? '}' : ']');
  }
}
char *json(const Val *v) { Buf b = {0}; jout(&b, v); return bstr(&b); }

// ---- YAML in

// Rime reads every scalar as text and knows only true / false as booleans, so yes, on and 0x1F
// stay strings here: a colour can never come back out as a decimal number.
static Val *scalar(const char *s, size_t n, bool plain) {
  Val *v = vstr(dupn(s, n));
  if (!plain) return v;
  const char *t = v->s;
  if (!*t || EQ(t, "~") || EQ(t, "null") || EQ(t, "Null") || EQ(t, "NULL")) { v->t = V_NULL; v->s = 0; return v; }
  if (EQ(t, "true") || EQ(t, "True") || EQ(t, "TRUE")) { v->t = V_BOOL; v->b = true; return v; }
  if (EQ(t, "false") || EQ(t, "False") || EQ(t, "FALSE")) { v->t = V_BOOL; return v; }
  const char *p = t + (*t == '-' || *t == '+');
  size_t digits = strspn(p, "0123456789");
  if (digits && digits < 18 && !p[digits]) { v->t = V_INT; v->i = strtoll(t, 0, 10); return v; }
  if (*p && !p[strspn(p, "0123456789.eE+-")] && (isdigit((unsigned char)*p) || (*p == '.' && isdigit((unsigned char)p[1])))) {
    char *e; double d = strtod(t, &e);
    if (!*e) { v->t = V_DBL; v->d = d; }
  }
  return v;
}

typedef struct { yaml_parser_t p; const char *err; Val *anchors; int depth; } Y;
static bool next(Y *y, yaml_event_t *e) {
  if (yaml_parser_parse(&y->p, e)) return true;
  memset(e, 0, sizeof *e);
  y->err = fmt("line %d, column %d: %s", (int)y->p.problem_mark.line + 1,
               (int)y->p.problem_mark.column + 1, y->p.problem ? y->p.problem : "syntax error");
  return false;
}
static Val *node(Y *y, yaml_event_t *e) {
  Val *v; const char *anchor = 0;
  yaml_mark_t a = e->start_mark, z = e->end_mark;
  if (e->type == YAML_ALIAS_EVENT) {
    Val *t = get(y->anchors, (char *)e->data.alias.anchor);
    yaml_event_delete(e);
    if (!t) { y->err = fmt("line %d: unknown alias", (int)a.line + 1); return vnull(); }
    v = mk(0); *v = *t;  // shares the members, so nested aliases cannot explode
    v->l0 = a.line; v->c0 = a.column; v->l1 = v->last = z.line; v->c1 = z.column; v->flow = true;
    return v;
  }
  if (e->type == YAML_SCALAR_EVENT) {
    yaml_scalar_style_t st = e->data.scalar.style;
    v = scalar((char *)e->data.scalar.value, e->data.scalar.length, st == YAML_PLAIN_SCALAR_STYLE && e->data.scalar.plain_implicit);
    if (strlen((char *)e->data.scalar.value) != e->data.scalar.length) y->err = "a text with a NUL character";
    if (e->data.scalar.anchor) anchor = dups((char *)e->data.scalar.anchor);
    yaml_event_delete(e);
    v->last = z.line;
    if ((st == YAML_LITERAL_SCALAR_STYLE || st == YAML_FOLDED_SCALAR_STYLE) && !z.column && z.line > a.line) v->last--;
  } else {
    bool map = e->type == YAML_MAPPING_START_EVENT;
    v = map ? vmap() : vlist();
    v->flow = map ? e->data.mapping_start.style == YAML_FLOW_MAPPING_STYLE
                  : e->data.sequence_start.style == YAML_FLOW_SEQUENCE_STYLE;
    yaml_char_t *an = map ? e->data.mapping_start.anchor : e->data.sequence_start.anchor;
    if (an) anchor = dups((char *)an);
    yaml_event_delete(e);
    v->last = a.line;
    if (++y->depth > 200) { y->err = "nested too deeply"; return v; }
    for (;;) {
      yaml_event_t x;
      if (!next(y, &x)) return v;
      if (x.type == YAML_MAPPING_END_EVENT || x.type == YAML_SEQUENCE_END_EVENT) {
        z = x.end_mark; yaml_event_delete(&x);
        if (v->flow) v->last = z.line;
        break;
      }
      const char *key = 0; int kl = 0, kc = 0, ke = 0;
      if (map) {
        kl = x.start_mark.line; kc = x.start_mark.column; ke = x.end_mark.column;
        if (x.type != YAML_SCALAR_EVENT || x.end_mark.line != x.start_mark.line) {
          yaml_event_delete(&x);
          y->err = fmt("line %d: only one-line text keys are supported", kl + 1);
          return v;
        }
        key = dups((char *)x.data.scalar.value);
        yaml_event_delete(&x);
        if (get(v, key)) { y->err = fmt("line %d: duplicate key \"%s\"", kl + 1, key); return v; }
        if (!next(y, &x)) return v;
      }
      Val *c = node(y, &x);
      push(v, c);
      if (map) { int i = v->n - 1; v->k[i] = key; v->kl[i] = kl; v->kc[i] = kc; v->ke[i] = ke; }
      if (y->err) return v;
      if (!v->flow) { if (c->last > v->last) v->last = c->last; if (kl > v->last) v->last = kl; }
    }
    y->depth--;
  }
  v->l0 = a.line; v->c0 = a.column; v->l1 = z.line; v->c1 = z.column;
  if (anchor) put(y->anchors, anchor, v);
  return v;
}
Val *yaml_load(const char *text, const char **err) {
  Y y = {0}; yaml_event_t e; Val *v = 0;
  y.anchors = vmap();
  yaml_parser_initialize(&y.p);
  yaml_parser_set_input_string(&y.p, (const unsigned char *)text, strlen(text));
  while (!y.err && next(&y, &e)) {
    yaml_event_type_t t = e.type;
    if (t == YAML_SCALAR_EVENT || t == YAML_SEQUENCE_START_EVENT || t == YAML_MAPPING_START_EVENT || t == YAML_ALIAS_EVENT) {
      if (v) { yaml_event_delete(&e); break; }  // only the first document counts
      v = node(&y, &e);
      continue;
    }
    yaml_event_delete(&e);
    if (t == YAML_STREAM_END_EVENT) break;
  }
  yaml_parser_delete(&y.p);
  if (err) *err = y.err;
  return y.err ? 0 : v ? v : vnull();
}

// ---- YAML out

static bool plain_safe(const char *s) {
  static const char *const words[] = {"true", "false", "null", "yes", "no", "on", "off", "y", "n", 0};
  if (!isalpha((unsigned char)*s) && *s != '_') return false;
  for (int i = 0; words[i]; i++) if (!strcasecmp(s, words[i])) return false;
  for (; *s; s++) if (!isalnum((unsigned char)*s) && !strchr("_./+-@", *s)) return false;
  return true;
}
static char *quoted(const char *s) {
  Buf b = {0}; bool ctl = false;
  if (plain_safe(s)) return dups(s);
  // A colour stays bare, as Rime's own files write it.
  if (s[0] == '0' && s[1] == 'x' && s[2] && !s[2 + strspn(s + 2, "0123456789abcdefABCDEF")]) return dups(s);
  for (const char *p = s; *p; p++) {
    unsigned char c = *p;
    if (c < 32 || c == 127 || (c == 0xC2 && (unsigned char)p[1] < 0xA0) ||
        (c == 0xE2 && (unsigned char)p[1] == 0x80 && ((unsigned char)p[2] == 0xA8 || (unsigned char)p[2] == 0xA9))) ctl = true;
  }
  if (!ctl) return fmt("'%s'", replace_all(s, "'", "''"));
  bputc(&b, '"');
  for (const char *p = s; *p; p++) {
    unsigned char c = *p;
    if (c == '"' || c == '\\') { bputc(&b, '\\'); bputc(&b, c); }
    else if (c == '\n') bputs(&b, "\\n");
    else if (c == '\t') bputs(&b, "\\t");
    else if (c < 32 || c == 127) bprintf(&b, "\\x%02X", c);
    else if (c == 0xC2 && (unsigned char)p[1] < 0xA0) bprintf(&b, "\\x%02X", (unsigned char)*++p);
    else if (c == 0xE2 && (unsigned char)p[1] == 0x80 && ((unsigned char)p[2] | 1) == 0xA9) { bprintf(&b, "\\u20%02X", (unsigned char)p[2] - 0x80); p += 2; }
    else bputc(&b, c);
  }
  bputc(&b, '"');
  return bstr(&b);
}
char *yaml_key(const char *k) { return quoted(k); }
char *yaml_scalar(const Val *v) {
  if (v->t == V_STR) return quoted(v->s);
  if (v->t == V_LIST) return "[]";
  if (v->t == V_MAP) return "{}";
  if (v->t == V_NULL) return "~";
  return dups(str(v, ""));
}
static bool scalarish(const Val *v) { return (v->t != V_LIST && v->t != V_MAP) || !v->n; }
static void pad(Buf *b, int n) { while (n-- > 0) bputc(b, ' '); }
static void dump(Buf *b, const Val *v, int ind, bool inline_first) {
  for (int i = 0; i < v->n; i++) {
    const Val *c = v->v[i];
    if (!(inline_first && !i)) pad(b, ind);
    bputs(b, v->t == V_MAP ? fmt("%s:", yaml_key(v->k[i])) : "-");
    if (scalarish(c)) bprintf(b, " %s\n", yaml_scalar(c));
    else if (v->t == V_LIST) { bputc(b, ' '); dump(b, c, ind + 2, true); }
    else { bputc(b, '\n'); dump(b, c, ind + 2, false); }
  }
}
void yaml_dump(Buf *b, const Val *v, int ind) {
  if (scalarish(v)) { pad(b, ind); bprintf(b, "%s\n", yaml_scalar(v)); }
  else dump(b, v, ind, false);
}
