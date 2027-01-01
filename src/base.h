// Memory, strings, files and child processes shared by every module.
#pragma once
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

// ---- arena: everything a request allocates is freed in one go (one arena per thread)
void *A(size_t n);
void arena_reset(void);

// ---- strings (all results live in the arena)
typedef struct { char *s; size_t n, cap; } Buf;
void bput(Buf *b, const char *s, size_t n);
void bputs(Buf *b, const char *s);
void bputc(Buf *b, char c);
void bprintf(Buf *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
char *bstr(Buf *b);
char *dupn(const char *s, size_t n);
char *dups(const char *s);
char *fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));
char *trim(const char *s);
char *replace_all(const char *s, const char *from, const char *to);
bool starts(const char *s, const char *p);
bool ends(const char *s, const char *p);
#define EQ(a, b) (!strcmp((a), (b)))

typedef struct { char **v; int n, cap; } Strs;
void spush(Strs *l, const char *s);
bool shas(const Strs *l, const char *s);
int sindex(const Strs *l, const char *s);
void sinsert(Strs *l, int at, const char *s);
void ssort(Strs *l);
Strs ssplit(const char *s, char sep);
char *sjoin(const Strs *l, const char *sep);

// ---- files. Functions returning char* errors give NULL when all is well.
char *join(const char *dir, const char *name);
const char *basename_of(const char *path);
char *dirname_of(const char *path);
bool exists(const char *path);
bool is_dir(const char *path);
bool is_link(const char *path);
long long file_size(const char *path);  // -1 when there is none
time_t file_mtime(const char *path);
char *read_file(const char *path, size_t *len);  // NULL when it cannot be read
const char *write_file(const char *path, const void *data, size_t n);  // atomic
const char *write_text(const char *path, const char *text);
const char *backup_bak(const char *path);  // path -> path.bak, nothing when there is no file
const char *copy_file(const char *from, const char *to);
const char *mkdirs(const char *path);
const char *remove_tree(const char *path);
Strs list_dir(const char *path);  // names, sorted, without . and ..
long long tree_size(const char *path);
bool safe_rel(const char *rel);   // a relative path that stays below its folder
bool safe_name(const char *name); // one path component
char *timestamp(time_t t, const char *f);

// Files shipped inside the binary (/zip/...) or, in a plain build, beside it.
char *resource(const char *name, size_t *len);
extern const char *g_argv0;

// ---- child processes
char *find_program(const char *name);  // NULL when it is not on PATH
// Runs argv, returns the exit code (-1: could not run, -2: timed out). out takes stdout + stderr.
int run(char *const argv[], char **out, int timeout_s);
int run_detached(char *const argv[]);

typedef enum { OS_LINUX, OS_MAC, OS_WINDOWS, OS_BSD } Os;
Os host_os(void);
const char *os_name(void);
