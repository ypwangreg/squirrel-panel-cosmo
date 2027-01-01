// The input method on this machine (Squirrel, Weasel, ibus-rime, fcitx5-rime) and its folders.
#pragma once
#include "edit.h"

typedef struct {
  const char *id;       // squirrel, weasel, ibus, fcitx5
  const char *name;     // as people know it
  const char *config;   // name of its own config ("squirrel" -> squirrel.custom.yaml); NULL: it has none
  const char *user;     // the user's Rime folder
  const char *shared;   // the folder of the files it came with, or NULL
  const char *tool;     // the program that deploys, or NULL
  const char *version;  // or NULL
  bool installed;
  bool custom;          // folders given on the command line: the running input method is never told
} Env;

typedef struct { const char *frontend, *user, *shared; bool no_deploy; } EnvOpts;
extern EnvOpts g_envopts;

int env_all(Env out[4]);            // every one this system can have, the best first
Env env_pick(const char *id);       // the one asked for, or the best

char *user_path(const Env *e, const char *name);
// The factory text of a config file: the user's folder first (Rime Ice brings its own default.yaml),
// then the shared one. Never the compiled copy in build/.
Val *factory_yaml(const Env *e, const char *name);
Val *frontend_yaml(const Env *e);   // squirrel.yaml / weasel.yaml ..., with the built-in text as last resort

Val *schema_list(const Env *e);     // [{id, name, version, author, description, user}]
bool schema_source(const Env *e, const char *id);  // <id>.schema.yaml exists
bool good_id(const char *id);       // a schema / package / scheme id fit to be part of a file name

// Deploying
typedef struct { bool ok; bool skipped; char *log; const char *err; Val *issues; Strs failed; } Deploy;
Deploy env_deploy(const Env *e, void (*say)(const char *line));
const char *env_sync(const Env *e);
const char *env_restart(const Env *e);
const char *env_ascii(const Env *e, bool ascii);
Val *parse_build_errors(const char *log);  // [{file, path, line, column, message}]
const char *move_to_trash(const Env *e, const char *path);
