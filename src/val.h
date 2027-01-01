// A small value tree, with JSON (the web page) and YAML (Rime's files) on either side of it.
#pragma once
#include "base.h"

typedef enum { V_NULL, V_BOOL, V_INT, V_DBL, V_STR, V_LIST, V_MAP } Type;

typedef struct Val Val;
struct Val {
  Type t;
  bool b;
  long long i;
  double d;
  const char *s;      // a string, and for a YAML scalar its text as written in the file
  Val **v;            // members of a list or map
  const char **k;     // keys of a map, in the file's order
  int n, cap;
  // Where a YAML value stands: lines from 0, columns in characters. Used by the editor only.
  int l0, c0, l1, c1; // start and end (the end is exclusive in its line)
  int last;           // last line with something of this value on it
  bool flow;          // [a, b] or {a: b}
  int *kl, *kc, *ke;  // of each key: line, column, column after it
};

Val *vnull(void), *vbool(bool b), *vint(long long i), *vdbl(double d), *vstr(const char *s);
Val *vlist(void), *vmap(void), *vstrs(const Strs *l);
void push(Val *list, Val *v);
void put(Val *map, const char *key, Val *v);   // replaces or appends
void drop(Val *map, const char *key);
Val *get(const Val *map, const char *key);     // NULL when absent or when this is not a map
Val *getpath(const Val *map, const char *path);// "a/b/c", nested maps only
Val *copy(const Val *v);
bool same(const Val *a, const Val *b);         // numbers by value, a null equals an empty map

const char *str(const Val *v, const char *def);// the text of any scalar
bool truth(const Val *v, bool def);
double num(const Val *v, double def);
Strs strs(const Val *v);                       // the scalars of a list

Val *json_parse(const char *s, const char **err);
char *json(const Val *v);

Val *yaml_load(const char *text, const char **err);  // NULL with *err set when it does not parse
void yaml_dump(Buf *b, const Val *v, int indent);    // block style, one trailing newline
char *yaml_scalar(const Val *v);
char *yaml_key(const char *k);
