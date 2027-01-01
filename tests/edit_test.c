// The YAML editor: exact cases first, then random files and edits.
#include <stdlib.h>
#include "../src/edit.h"
#include "test.h"

static char *ed(const char *text, const char *set) {
  const char *e; char *out = "";
  Val *v = json_parse(set, &e);
  OK(v, "%s", e ? e : "");
  e = yaml_edit(text, "patch", v, &out);
  return e ? fmt("ERR %s", e) : out;
}

static void exact(void) {
  // upstream: CustomYAMLFileTests
  IS(ed("# 用户手写的注释，不能丢\npatch:\n  style/color_scheme: native   # 行尾注释\n  # 另一行注释\n  menu/page_size: 5\n",
        "{\"style/color_scheme\":\"azure\",\"menu/page_size\":9}"),
     "# 用户手写的注释，不能丢\npatch:\n  style/color_scheme: azure   # 行尾注释\n  # 另一行注释\n  menu/page_size: 9\n");
  IS(ed("patch:\n  style/color_scheme: native\n  menu/page_size: 5\n", "{\"menu/page_size\":null}"),
     "patch:\n  style/color_scheme: native\n");
  IS(ed("patch:\n", "{\"punctuator/full_shape\":{\"，\":[\"、\",\"，\"]}}"),
     "patch:\n  punctuator/full_shape:\n    '，':\n      - '、'\n      - '，'\n");
  IS(ed("patch:\n", "{\"key_bindings\":[{\"when\":\"has_menu\",\"accept\":\"Tab\",\"send\":\"Page_Down\"},{\"accept\":\"Shift+Tab\"}]}"),
     "patch:\n  key_bindings:\n    - when: has_menu\n      accept: Tab\n      send: Page_Down\n    - accept: Shift+Tab\n");
  IS(ed("patch:\n", "{\"preset_color_schemes/abc\":{\"name\":\"ABC\",\"text_color\":\"0xFFFFFF\"}}"),
     "patch:\n  preset_color_schemes/abc:\n    name: ABC\n    text_color: 0xFFFFFF\n");
  IS(ed("patch:\n  style/color_scheme: native\n  # 用户注释\n  app_options/com.xxx/ascii_mode: true\n",
        "{\"style/color_scheme\":null,\"app_options/com.xxx/ascii_mode\":null}"),
     "patch:\n  # 用户注释\n");
  // no file, no section, comments only, no newline at the end, Windows line ends
  IS(ed("", "{\"a\":1}"), "patch:\n  a: 1\n");
  IS(ed("# hello", "{\"a\":1}"), "# hello\npatch:\n  a: 1\n");
  IS(ed("other: 1\n\n# tail\n", "{\"a\":1}"), "other: 1\npatch:\n  a: 1\n\n# tail\n");
  IS(ed("patch:\n  a: 1", "{\"b\":2}"), "patch:\n  a: 1\n  b: 2\n");
  IS(ed("patch:\r\n  a: 1 # x\r\n", "{\"a\":2}"), "patch:\r\n  a: 2 # x\r\n");
  IS(ed("patch:\r\n  a: 1\r\n", "{\"zz\":null}"), "patch:\r\n  a: 1\r\n");
  IS(ed("patch: {}\n", "{\"a\":1}"), "patch:\n  a: 1\n");
  IS(ed("patch: ~  # none yet\n", "{\"a\":1}"), "patch:  # none yet\n  a: 1\n");
  IS(ed("patch: {a: 1, b: {c: 2}}\n", "{\"b/c\":3}"), "patch:\n  a: 1\n  b:\n    c: 3\n");
  // the indentation the user chose
  IS(ed("patch:\n    a: 1\n    l:\n    - x\n    - y\n", "{\"b\":2,\"l\":[\"z\"]}"),
     "patch:\n    a: 1\n    l:\n    - z\n    b: 2\n");
  // nested and mixed paths
  IS(ed("patch:\n  style:\n    font_point: 14  # big\n    x: 1\n", "{\"style/font_point\":18,\"style/x\":null}"),
     "patch:\n  style:\n    font_point: 18  # big\n");
  IS(ed("patch:\n  style:\n    x: 1\n  b: 2\n", "{\"style/x\":null}"), "patch:\n  b: 2\n");
  IS(ed("patch:\n  app_options:\n    com.a.b:\n      ascii_mode: true\n", "{\"app_options/com.a.b/vim_mode\":true}"),
     "patch:\n  app_options:\n    com.a.b:\n      ascii_mode: true\n  app_options/com.a.b/vim_mode: true\n");
  IS(ed("patch:\n  s: {x: 1, z: 2} # both\n", "{\"s/x\":5}"), "patch:\n  s: # both\n    x: 5\n    z: 2\n");
  IS(ed("patch:\n  s/x: 1\n  s:\n    x: 2\n  t: 3\n", "{\"s/x\":null}"), "patch:\n  t: 3\n");
  // value kinds replacing each other
  IS(ed("patch:\n  a: 1 # one\n  b: 2\n", "{\"a\":[\"x\"]}"), "patch:\n  a: # one\n    - x\n  b: 2\n");
  IS(ed("patch:\n  a: # why\n    - x\n    # in between\n    - y\n  # of b\n  b: 2\n", "{\"a\":7}"), "patch:\n  a: 7\n  # of b\n  b: 2\n");
  IS(ed("patch:\n  a: |\n    text\n    more\n  b: 2\n", "{\"a\":\"z\"}"), "patch:\n  a: z\n  b: 2\n");
  IS(ed("patch:\n  a: |\n    text\n\n", "{\"b\":\"z\"}"), "patch:\n  a: |\n    text\n  b: z\n");
  IS(ed("patch:\n  'a/b' : \"old: # no\" # keep\n", "{\"a/b\":\"new: 'x'\"}"), "patch:\n  'a/b' : 'new: ''x''' # keep\n");
  IS(ed("patch:\n  a:\n  b: 1\n", "{\"a\":\"v\"}"), "patch:\n  a: v\n  b: 1\n");
  IS(ed("patch:\n  「a」: 一二 # 注\n", "{\"「a」\":\"三\"}"), "patch:\n  「a」: '三' # 注\n");
  // texts that must come back as they went in
  IS(ed("patch:\n", "{\"a\":\"yes\",\"b\":\"12\",\"c\":\"\",\"d\":\"x\\ny\",\"e\":[],\"f\":1.5,\"g\":true}"),
     "patch:\n  a: 'yes'\n  b: '12'\n  c: ''\n  d: \"x\\ny\"\n  e: []\n  f: 1.5\n  g: true\n");
  // what must be refused
  HAS(ed("patch:\n  a: [1, 2\n", "{\"a\":1}"), "ERR");
  HAS(ed("- a\n", "{\"a\":1}"), "ERR error.yaml.notMapping");
  HAS(ed("patch: text\n", "{\"a\":1}"), "ERR error.yaml.notMapping");
  HAS(ed("patch:\n\ta: 1\n", "{\"a\":1}"), "ERR");
  HAS(ed("patch:\n  a: 1\n  a: 2\n", "{\"a\":3}"), "ERR line 3");
  HAS(ed("patch:\n  a: &x 1\n  b: *x\n", "{\"a\":null}"), "ERR error.verify");  // would leave a dangling alias
  // colours stay as written
  IS(ed("patch:\n  c: 0x00EEDD\n", "{\"d\":1}"), "patch:\n  c: 0x00EEDD\n  d: 1\n");
  IS(ed("\xEF\xBB\xBFpatch:\n  a: 1\n", "{\"a\":2}"), "patch:\n  a: 2\n");
}

static unsigned rnd_s;
static unsigned rnd(unsigned n) { rnd_s = rnd_s * 1103515245 + 12345; return (rnd_s >> 16) % n; }
static const char *const kKeys[] = {"a", "b", "a/b", "a/c", "b/d", "a/b/c", "键", "x y", "com.a.b", "k-1"};
static const char *const kWords[] = {"foo", "it's", "a: b", "# no", "", "0x12AB", "true", "-", "中文", "12", "x\ny", "[", "*a", " lead", "1e3", "@x", "tab\tin"};

static Val *rnd_val(int depth) {
  switch (rnd(depth > 2 ? 4 : 6)) {
    case 0: return vint(rnd(100));
    case 1: return vbool(rnd(2));
    case 2: case 3: return vstr(kWords[rnd(17)]);
    case 4: { Val *l = vlist(); for (int n = rnd(4); n--;) push(l, rnd_val(depth + 1)); return l; }
    default: { Val *m = vmap(); for (int n = rnd(4); n--;) put(m, kKeys[rnd(10)], rnd_val(depth + 1)); return m; }
  }
}
// Any edit of any file either gives exactly the tree it should (yaml_edit checks that itself) or is
// refused; here: how often it is refused, that comments survive, and that doing it twice is a no-op.
static void random_edits(void) {
  int refused = 0, runs = 4000;
  for (int i = 0; i < runs; i++) {
    rnd_s = i * 7919 + 1;
    Val *m = vmap(), *set = vmap();
    for (int n = rnd(6); n--;) put(m, kKeys[rnd(10)], rnd_val(0));
    Buf b = {0};
    bputs(&b, "# top\npatch:");
    if (m->n) { bputs(&b, "\n"); yaml_dump(&b, m, 2); } else bputs(&b, rnd(2) ? " {}\n" : "\n");
    if (rnd(3) == 0) bputs(&b, "# tail\nother: [1, {z: 2}]\n");
    for (int n = 1 + rnd(4); n--;) put(set, kKeys[rnd(10)], rnd(3) ? rnd_val(0) : vnull());
    char *out = "", *again = "";
    const char *e = yaml_edit(bstr(&b), "patch", set, &out);
    if (e) { refused++; if (refused < 4) printf("refused (%d) %s\n%s-- %s\n", i, e, bstr(&b), json(set)); arena_reset(); continue; }
    HAS(out, "# top\n");
    if (strstr(bstr(&b), "# tail")) HAS(out, "# tail\nother: [1, {z: 2}]\n");
    OK(!yaml_edit(out, "patch", set, &again) && EQ(out, again), "(%d) second pass differs:\n%s\n--\n%s\n%s", i, out, again, json(set));
    arena_reset();
  }
  OK(!refused, "%d of %d edits refused", refused, runs);
}

void edit_tests(void) {
  exact();
  arena_reset();
  random_edits();
  int n; IS(fix_indent_spaces("patch:\n\xE2\x80\x85 a: '\xE3\x80\x80'\n", &n), "patch:\n  a: '\xE3\x80\x80'\n"); OK(n == 1);
  const char *e;
  Val *j = json_parse("{\"a\":[1,2.5,\"\\u4f60\\ud83d\\ude00\",null,true]}", &e);
  IS(json(j), "{\"a\":[1,2.5,\"你😀\",null,true]}");
  OK(!json_parse("{\"a\":1,}", &e)); OK(!json_parse("[1] x", &e)); OK(!json_parse("\"\\u0000\"", &e)); OK(!json_parse("{\"a\"", &e));
}
