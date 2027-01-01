// Dictionary packages from GitHub (Rime Ice, the Wanxiang grammar model).
#pragma once
#include "rime.h"
Val *pack_list(const Env *e);
typedef void (*Say)(const char *line);
const char *pack_install(const Env *e, const char *id, Say say);
const char *pack_remove(const Env *e, const char *id);
Val *pack_check(const Env *e);     // {id: "latest" | "update" | "failed"}
Val *releases_check(const Env *e); // {frontend: {version, url}, upstream: {version, url}}
const char *pack_install_zip(const Env *e, const char *zip, const char *digest, Say say);  // for the tests too
char *pack_download_path(const Env *e);
char *sha256_file(const char *path);
