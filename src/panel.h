// What the settings page shows, and turning it back into patches.
#pragma once
#include "rime.h"

Val *panel_state(const Env *e);                 // everything the page needs
// Works out the new text of every file `st` (the page's {settings, ice}) leads to, without writing:
// [{file, path, before, after}] for the ones that change. All or nothing.
const char *panel_plan(const Env *e, const Val *st, Val **plan);
const char *panel_write(const Env *e, const Val *plan);      // with a .bak of each
const char *panel_apply(const Env *e, const Val *st, bool *changed);
const char *panel_reset_managed(const Env *e);               // what the page manages, nothing else
const char *panel_reset_all(const Env *e, int *count);       // every *.custom.yaml, kept as .bak
const char *panel_reset_ice(const Env *e);
const char *panel_fix_spaces(const Env *e, int *files);

// User colour schemes (user_color_schemes.json, the format of Squirrel Panel)
Val *schemes_load(const Env *e);                // {schemes, managedIDs, enabledIDs}
const char *scheme_save(const Env *e, const Val *scheme, char **id);
const char *scheme_remove(const Env *e, const char *id);
const char *scheme_enable(const Env *e, const char *id, bool on);
Val *scheme_import(const Env *e, const char *yaml, const char **err);
char *scheme_export(const Val *scheme);

// Typo correction dictionary
const char *correction_import(const Env *e, const char *text);
char *correction_text(const Env *e);
const char *correction_restore(const Env *e);

// For the tests
Strs merged_list(const Strs *tmpl, const Strs *cur, const Strs *managed, bool (*on)(const char *, void *), void *u);
