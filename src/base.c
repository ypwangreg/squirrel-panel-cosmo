#include "base.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __COSMOPOLITAN__
#include <cosmo.h>
#endif

extern char **environ;
const char *g_argv0 = "";

// ---- arena

typedef struct Chunk { struct Chunk *next; } Chunk;
static _Thread_local Chunk *t_chunks;

// Each block is its own malloc, so AddressSanitizer sees an overrun of any of them.
void *A(size_t n) {
  Chunk *c = calloc(1, sizeof(Chunk) + sizeof(void *) + n);
  if (!c) { fputs("out of memory\n", stderr); abort(); }
  c->next = t_chunks;
  t_chunks = c;
  return (char *)c + sizeof(Chunk) + sizeof(void *);
}

void arena_reset(void) {
  while (t_chunks) { Chunk *n = t_chunks->next; free(t_chunks); t_chunks = n; }
}

// ---- strings

void bput(Buf *b, const char *s, size_t n) {
  if (b->n + n + 1 > b->cap) {
    size_t cap = b->cap ? b->cap * 2 : 64;
    while (cap < b->n + n + 1) cap *= 2;
    char *p = A(cap);
    if (b->n) memcpy(p, b->s, b->n);
    b->s = p; b->cap = cap;
  }
  if (n) memcpy(b->s + b->n, s, n);
  b->n += n;
  b->s[b->n] = 0;
}
void bputs(Buf *b, const char *s) { bput(b, s, strlen(s)); }
void bputc(Buf *b, char c) { bput(b, &c, 1); }
static char *vfmt(const char *f, va_list ap) {
  va_list c; va_copy(c, ap);
  int n = vsnprintf(0, 0, f, c); va_end(c);
  char *p = A(n + 1);
  vsnprintf(p, n + 1, f, ap);
  return p;
}
void bprintf(Buf *b, const char *f, ...) {
  va_list ap; va_start(ap, f); char *s = vfmt(f, ap); va_end(ap); bputs(b, s);
}
char *bstr(Buf *b) { if (!b->s) bput(b, "", 0); return b->s; }
char *dupn(const char *s, size_t n) { char *p = A(n + 1); memcpy(p, s, n); return p; }
char *dups(const char *s) { return dupn(s, strlen(s)); }
char *fmt(const char *f, ...) { va_list ap; va_start(ap, f); char *s = vfmt(f, ap); va_end(ap); return s; }
char *trim(const char *s) {
  while (*s && strchr(" \t\r\n", *s)) s++;
  size_t n = strlen(s);
  while (n && strchr(" \t\r\n", s[n - 1])) n--;
  return dupn(s, n);
}
char *replace_all(const char *s, const char *from, const char *to) {
  Buf b = {0}; size_t k = strlen(from); const char *p;
  while ((p = strstr(s, from))) { bput(&b, s, p - s); bputs(&b, to); s = p + k; }
  bputs(&b, s);
  return bstr(&b);
}
bool starts(const char *s, const char *p) { return !strncmp(s, p, strlen(p)); }
bool ends(const char *s, const char *p) {
  size_t a = strlen(s), b = strlen(p); return a >= b && !strcmp(s + a - b, p);
}

void sinsert(Strs *l, int at, const char *s) {
  if (l->n == l->cap) {
    int cap = l->cap ? l->cap * 2 : 8;
    char **v = A(cap * sizeof *v);
    if (l->n) memcpy(v, l->v, l->n * sizeof *v);
    l->v = v; l->cap = cap;
  }
  memmove(l->v + at + 1, l->v + at, (l->n - at) * sizeof *l->v);
  l->v[at] = dups(s); l->n++;
}
void spush(Strs *l, const char *s) { sinsert(l, l->n, s); }
int sindex(const Strs *l, const char *s) {
  for (int i = 0; i < l->n; i++) if (EQ(l->v[i], s)) return i;
  return -1;
}
bool shas(const Strs *l, const char *s) { return sindex(l, s) >= 0; }
static int cmp(const void *a, const void *b) { return strcmp(*(char **)a, *(char **)b); }
void ssort(Strs *l) { if (l->n) qsort(l->v, l->n, sizeof *l->v, cmp); }
Strs ssplit(const char *s, char sep) {
  Strs r = {0};
  for (;;) {
    const char *e = strchr(s, sep);
    if (!e) { spush(&r, s); return r; }
    spush(&r, dupn(s, e - s)); s = e + 1;
  }
}
char *sjoin(const Strs *l, const char *sep) {
  Buf b = {0};
  for (int i = 0; i < l->n; i++) { if (i) bputs(&b, sep); bputs(&b, l->v[i]); }
  return bstr(&b);
}

// ---- files

char *join(const char *d, const char *n) { return ends(d, "/") ? fmt("%s%s", d, n) : fmt("%s/%s", d, n); }
const char *basename_of(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }
char *dirname_of(const char *p) {
  const char *s = strrchr(p, '/');
  return !s ? dups(".") : s == p ? dups("/") : dupn(p, s - p);
}
bool exists(const char *p) { struct stat st; return !stat(p, &st); }
bool is_dir(const char *p) { struct stat st; return !stat(p, &st) && S_ISDIR(st.st_mode); }
bool is_link(const char *p) { struct stat st; return !lstat(p, &st) && S_ISLNK(st.st_mode); }
long long file_size(const char *p) { struct stat st; return stat(p, &st) ? -1 : (long long)st.st_size; }
time_t file_mtime(const char *p) { struct stat st; return stat(p, &st) ? 0 : st.st_mtime; }

char *read_file(const char *path, size_t *len) {
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return 0;
  struct stat st;
  if (fstat(fd, &st) || S_ISDIR(st.st_mode)) { close(fd); return 0; }
  Buf b = {0};
  if (st.st_size > 0) { b.cap = st.st_size + 2; b.s = A(b.cap); }
  char tmp[16384]; ssize_t k;
  while ((k = read(fd, tmp, sizeof tmp)) > 0) bput(&b, tmp, k);
  close(fd);
  if (k < 0) return 0;
  if (len) *len = b.n;
  return bstr(&b);
}

static const char *oserr(const char *what, const char *path) {
  return fmt("%s: %s: %s", what, path, strerror(errno));
}

const char *write_file(const char *path, const void *data, size_t n) {
  // A symbolic link (people keep their Rime folder in a dotfiles repo) stays a link:
  // the file it points to is the one that is replaced.
  if (is_link(path)) {
    char *real = realpath(path, 0);
    if (real) { path = dups(real); free(real); }
  }
  struct stat st;
  mode_t mode = stat(path, &st) ? 0644 : st.st_mode & 0777;
  // (no dot in front: on Windows a file made with one is hidden, and stays so under its new name)
  const char *tmp = fmt("%s/sp-%s.tmp", dirname_of(path), basename_of(path));
  int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, mode);
  if (fd < 0) return oserr("write", path);
  const char *p = data; size_t left = n;
  while (left) {
    ssize_t k = write(fd, p, left);
    if (k < 0 && errno == EINTR) continue;
    if (k <= 0) { const char *e = oserr("write", path); close(fd); unlink(tmp); return e; }
    p += k; left -= k;
  }
  fsync(fd);
  if (close(fd) || rename(tmp, path)) { const char *e = oserr("write", path); unlink(tmp); return e; }
  return 0;
}
const char *write_text(const char *path, const char *t) { return write_file(path, t, strlen(t)); }
const char *copy_file(const char *from, const char *to) {
  size_t n; char *d = read_file(from, &n);
  return d ? write_file(to, d, n) : oserr("read", from);
}
const char *backup_bak(const char *path) {
  return exists(path) ? copy_file(path, fmt("%s.bak", path)) : 0;
}
const char *mkdirs(const char *path) {
  if (is_dir(path)) return 0;
  char *up = dirname_of(path);
  if (!EQ(up, path) && !is_dir(up)) { const char *e = mkdirs(up); if (e) return e; }
  return mkdir(path, 0755) && errno != EEXIST ? oserr("mkdir", path) : 0;
}
Strs list_dir(const char *path) {
  Strs r = {0}; DIR *d = opendir(path);
  if (!d) return r;
  struct dirent *e;
  while ((e = readdir(d))) if (!EQ(e->d_name, ".") && !EQ(e->d_name, "..")) spush(&r, e->d_name);
  closedir(d);
  ssort(&r);
  return r;
}
const char *remove_tree(const char *path) {
  if (is_dir(path) && !is_link(path)) {
    Strs l = list_dir(path);
    for (int i = 0; i < l.n; i++) { const char *e = remove_tree(join(path, l.v[i])); if (e) return e; }
    return rmdir(path) ? oserr("remove", path) : 0;
  }
  return unlink(path) && errno != ENOENT ? oserr("remove", path) : 0;
}
long long tree_size(const char *path) {
  if (is_link(path)) return 0;
  if (!is_dir(path)) { long long n = file_size(path); return n < 0 ? 0 : n; }
  long long t = 0; Strs l = list_dir(path);
  for (int i = 0; i < l.n; i++) t += tree_size(join(path, l.v[i]));
  return t;
}
bool safe_name(const char *s) {
  if (!*s || EQ(s, ".") || EQ(s, "..")) return false;
  for (; *s; s++) if ((unsigned char)*s < 32 || strchr("/\\:", *s)) return false;
  return true;
}
bool safe_rel(const char *rel) {
  if (!*rel) return false;
  Strs p = ssplit(rel, '/');
  for (int i = 0; i < p.n; i++) if (!safe_name(p.v[i])) return false;
  return true;
}
char *timestamp(time_t t, const char *f) {
  struct tm tm; char b[64]; localtime_r(&t, &tm); strftime(b, sizeof b, f, &tm); return dups(b);
}

char *resource(const char *name, size_t *len) {
  if (!safe_rel(name)) return 0;
  const char *dir = getenv("SQUIRREL_PANEL_RES");
#ifdef __COSMOPOLITAN__
  char *d = dir ? 0 : read_file(fmt("/zip/%s", name), len);
  if (d) return d;
#endif
  return read_file(join(dir ? dir : dirname_of(g_argv0), name), len);
}

// ---- child processes

char *find_program(const char *name) {
  if (strchr(name, '/')) return !access(name, X_OK) && !is_dir(name) ? dups(name) : 0;
  const char *path = getenv("PATH");
  Strs d = ssplit(path && *path ? path : "/usr/local/bin:/usr/bin:/bin", ':');
  spush(&d, "/opt/homebrew/bin"); spush(&d, "/usr/local/bin");
  for (int i = 0; i < d.n; i++) {
    if (!*d.v[i]) continue;
    char *p = join(d.v[i], name);
    if (!access(p, X_OK) && !is_dir(p)) return p;
    p = fmt("%s.exe", p);
    if (host_os() == OS_WINDOWS && exists(p)) return p;
  }
  return 0;
}

int run(char *const argv[], char **out, int timeout_s) {
  if (out) *out = "";
  char *prog = find_program(argv[0]);
  if (!prog) return -1;
  int p[2];
  if (pipe(p)) return -1;
  fcntl(p[0], F_SETFD, FD_CLOEXEC);
  posix_spawn_file_actions_t fa;
  posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_adddup2(&fa, p[1], 1);
  posix_spawn_file_actions_adddup2(&fa, p[1], 2);
  if (p[1] > 2) posix_spawn_file_actions_addclose(&fa, p[1]);
  pid_t pid;
  int rc = posix_spawn(&pid, prog, &fa, 0, argv, environ);
  posix_spawn_file_actions_destroy(&fa);
  close(p[1]);
  if (rc) { close(p[0]); return -1; }
  Buf b = {0}; time_t end = time(0) + timeout_s; bool late = false;
  for (;;) {
    struct pollfd f = {p[0], POLLIN, 0};
    int k = poll(&f, 1, 250);
    if (k > 0) {
      char t[8192]; ssize_t n = read(p[0], t, sizeof t);
      if (n <= 0) break;
      bput(&b, t, n);
    } else if (waitpid(pid, &rc, WNOHANG) == pid) {
      // It ended but something it started still holds the pipe (an input method put in the background).
      pid = 0; break;
    }
    if (time(0) > end) { late = true; kill(pid, SIGKILL); break; }
  }
  close(p[0]);
  if (pid) while (waitpid(pid, &rc, 0) < 0 && errno == EINTR) {}
  if (out) *out = bstr(&b);
  return late ? -2 : WIFEXITED(rc) ? WEXITSTATUS(rc) : -1;
}

int run_detached(char *const argv[]) {
  char *prog = find_program(argv[0]);
  if (!prog) return -1;
  posix_spawn_file_actions_t fa;
  posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
  posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
  pid_t pid;
  int rc = posix_spawn(&pid, prog, &fa, 0, argv, environ);
  posix_spawn_file_actions_destroy(&fa);
  return rc ? -1 : 0;
}

Os host_os(void) {
#ifdef __COSMOPOLITAN__
  return IsWindows() ? OS_WINDOWS : IsXnu() ? OS_MAC : IsLinux() ? OS_LINUX : OS_BSD;
#elif defined(__APPLE__)
  return OS_MAC;
#elif defined(__linux__)
  return OS_LINUX;
#else
  return OS_BSD;
#endif
}
const char *os_name(void) { return (const char *[]){"linux", "macos", "windows", "bsd"}[host_os()]; }
