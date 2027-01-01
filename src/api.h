// The requests of the settings page. Every answer is JSON.
#pragma once
#include "rime.h"
Val *api(const char *method, const char *path, const Val *body, const char **err);
bool api_busy(void);          // a deployment or an installation is under way
extern bool g_quit;
extern const char kVersion[];
