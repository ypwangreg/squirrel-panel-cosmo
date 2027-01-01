// Edits to Rime's *.custom.yaml that leave every byte they are not about alone.
#pragma once
#include "val.h"

typedef struct {
  char *path;
  bool there;        // the file exists
  char *text;        // its text, special indentation spaces made plain
  Val *doc;          // parsed; an empty map for a missing file
  const char *err;   // why it may not be written to (it does not parse)
} Custom;

Custom custom_load(const char *path);
// The value a path has in the file's "patch" section: written flat ("style/font_point"),
// nested, or any mix. NULL when it is not there.
Val *custom_get(const Custom *c, const char *path);
Val *custom_patch(const Custom *c);  // the whole section, or NULL

// Sets every path of `set` (a null removes it) in the section `root` of a YAML text (root NULL: the
// top level). The result is parsed again and compared with what it should be, unmanaged keys
// included; on any difference an error is returned and the text is not to be used.
const char *yaml_edit(const char *text, const char *root, const Val *set, char **out);

char *fix_indent_spaces(const char *text, int *fixed);
