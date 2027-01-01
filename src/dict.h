// Word lists: custom phrases, small dictionaries, learned words, pinyin.
#pragma once
#include "rime.h"
Val *dict_list(const Env *e);      // {files: [{name, size, kind}], learned: [{name, size, time}]}
// Rows of a file: {"c": text} for what is not an entry, {"w","k","n"} for a word, its code and weight.
const char *dict_load(const Env *e, const char *name, Val **rows);
const char *dict_save(const Env *e, const char *name, const Val *rows);
char *pinyin_of(const char *word); // "ni hao"; "" when a character is unknown
const char *learned_remove(const Env *e, const char *name);
Val *sync_info(const Env *e);      // {id, dir, devices: [{name, time}], suggestion}
const char *sync_set(const Env *e, const char *id, const char *dir);
