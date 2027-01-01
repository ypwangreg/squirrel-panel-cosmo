// Squirrel Panel, as one program for every system: a small web server for one page on this computer.
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <unistd.h>
#include "api.h"

enum { MAX_CONN = 32, MAX_HEAD = 16384, MAX_BODY = 32 << 20, IDLE_S = 600 };

typedef struct { int fd; char *in; size_t n, cap; char *out; size_t on, sent; time_t since; } Conn;
static Conn C[MAX_CONN];
static char s_code[33], s_token[33];  // the code in the address works once and is traded for the token
static int s_port;
static time_t s_seen;

static void secret(char out[33]) {
  unsigned char b[16];
  if (getentropy(b, sizeof b)) { perror("getentropy"); exit(1); }
  for (int i = 0; i < 16; i++) snprintf(out + 2 * i, 3, "%02x", b[i]);
}
static bool equal(const char *a, const char *b) {  // takes as long wherever they differ
  if (strlen(a) != strlen(b) || !*b) return false;
  unsigned char d = 0; for (; *a; a++, b++) d |= *a ^ *b;
  return !d;
}
static void finish(Conn *c) { close(c->fd); free(c->in); free(c->out); memset(c, 0, sizeof *c); c->fd = -1; }

static void reply(Conn *c, int code, const char *type, const char *body, size_t n) {
  char *h = fmt("HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nConnection: close\r\nCache-Control: no-store\r\n"
    "X-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\nCross-Origin-Resource-Policy: same-origin\r\n"
    "Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; connect-src 'self'; form-action 'none'; base-uri 'none'; frame-ancestors 'none'\r\n\r\n",
    code, code == 200 ? "OK" : "Error", type, n);
  size_t hn = strlen(h);
  c->out = malloc(hn + n + 1);
  if (!c->out) { finish(c); return; }
  memcpy(c->out, h, hn); memcpy(c->out + hn, body, n); c->on = hn + n; c->sent = 0;
}
static void reply_json(Conn *c, int code, const Val *v) { char *t = json(v); reply(c, code, "application/json; charset=utf-8", t, strlen(t)); }
static void fail(Conn *c, int code, const char *err) { Val *v = vmap(); put(v, "error", vstr(err)); reply_json(c, code, v); }

static char *header(const char *head, const char *name) {
  size_t n = strlen(name);
  for (const char *p = strstr(head, "\r\n"); p && p[2] && p[2] != '\r'; p = strstr(p + 2, "\r\n"))
    if (!strncasecmp(p + 2, name, n) && p[2 + n] == ':') { const char *v = p + 3 + n; return trim(dupn(v, strcspn(v, "\r"))); }
  return 0;
}

// Returns whether the request was whole (then there is an answer).
static bool handle(Conn *c) {
  char *end = c->n ? strstr(c->in, "\r\n\r\n") : 0;
  if (!end) { if (c->n > MAX_HEAD) { fail(c, 431, "error.badRequest"); return true; } return false; }
  char *head = dupn(c->in, end + 2 - c->in), *cl = header(head, "Content-Length");
  long long len = cl ? strtoll(cl, 0, 10) : 0;
  if (len < 0 || len > MAX_BODY || header(head, "Transfer-Encoding")) { fail(c, 413, "error.badRequest"); return true; }
  size_t hn = end + 4 - c->in;
  if (c->n - hn < (size_t)len) return false;

  Strs f = ssplit(dupn(head, strcspn(head, "\r")), ' ');
  const char *host = header(head, "Host"), *origin = header(head, "Origin");
  if (f.n != 3 || !host) { fail(c, 400, "error.badRequest"); return true; }
  // Only under its own name: a page elsewhere that points its name at 127.0.0.1 gets nothing.
  if (!EQ(host, fmt("127.0.0.1:%d", s_port)) && !EQ(host, fmt("localhost:%d", s_port))) { fail(c, 403, "error.forbidden"); return true; }
  if (origin && !EQ(origin, fmt("http://%s", host))) { fail(c, 403, "error.forbidden"); return true; }
  char *path = dupn(f.v[1], strcspn(f.v[1], "?#"));

  if (EQ(f.v[0], "GET")) {
    static const struct { const char *ext, *type; } T[] = {{".html", "text/html; charset=utf-8"}, {".js", "text/javascript; charset=utf-8"},
      {".css", "text/css; charset=utf-8"}, {".json", "application/json"}, {".png", "image/png"}, {".svg", "image/svg+xml"}};
    const char *name = EQ(path, "/") ? "index.html" : path + 1, *type = 0; size_t n;
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) if (ends(name, T[i].ext)) type = T[i].type;
    char *t = type && safe_rel(name) ? resource(fmt("web/%s", name), &n) : 0;
    if (t) reply(c, 200, type, t, n); else fail(c, 404, "error.notFound");
    return true;
  }
  const char *err = 0; char *body = dupn(c->in + hn, len);
  Val *b = len ? json_parse(body, &err) : vmap();
  if (!EQ(f.v[0], "POST") || !b || b->t != V_MAP) { fail(c, 400, "error.badRequest"); return true; }
  if (EQ(path, "/api/session")) {
    if (!equal(str(get(b, "code"), ""), s_code)) { fail(c, 403, "error.session"); return true; }
    s_code[0] = 0;
    Val *v = vmap(); put(v, "token", vstr(s_token)); put(v, "version", vstr(kVersion));
    reply_json(c, 200, v);
    return true;
  }
  char *tok = header(head, "X-Token");
  if (!tok || !equal(tok, s_token)) { fail(c, 403, "error.session"); return true; }
  s_seen = time(0);
  Val *v = api("POST", path, b, &err);
  if (err) { put(v, "error", vstr(err)); reply_json(c, EQ(err, "error.notFound") ? 404 : EQ(err, "error.busy") ? 409 : 422, v); }
  else reply_json(c, 200, v);
  return true;
}

static int serve(int fd, bool stay) {
  for (int i = 0; i < MAX_CONN; i++) C[i].fd = -1;
  s_seen = time(0);
  long long idle = 0; time_t tick = time(0);
  for (;;) {
    struct pollfd p[MAX_CONN + 1]; int at[MAX_CONN + 1], n = 0; bool busy = false;
    p[n++] = (struct pollfd){.fd = fd, .events = POLLIN};
    for (int i = 0; i < MAX_CONN; i++) if (C[i].fd >= 0) { at[n] = i; busy |= C[i].out != 0; p[n++] = (struct pollfd){.fd = C[i].fd, .events = C[i].out ? POLLOUT : POLLIN}; }
    if (g_quit && !busy) return 0;
    if (poll(p, n, 1000) < 0 && errno != EINTR) { perror("poll"); return 1; }
    time_t now = time(0);
    // Seconds are counted by turns of this loop, so a computer that slept does not come back to a dead page.
    if (now != tick) { tick = now; idle = s_seen >= now - 1 || api_busy() ? 0 : idle + 1; }
    if (!stay && idle > IDLE_S) { puts("No page is open any more: done."); return 0; }
    for (int k = 1; k < n; k++) {
      Conn *c = &C[at[k]];
      if (c->fd < 0) continue;
      if (c->out) {
        if (p[k].revents & (POLLERR | POLLHUP)) { finish(c); continue; }
        if (p[k].revents & POLLOUT) {
          ssize_t w = send(c->fd, c->out + c->sent, c->on - c->sent, MSG_NOSIGNAL);
          if (w > 0) c->sent += w;
          if ((w < 0 && errno != EAGAIN && errno != EINTR)) { finish(c); continue; }
          if (c->sent == c->on) { shutdown(c->fd, SHUT_WR); finish(c); continue; }
        }
      } else if (p[k].revents) {
        if (c->cap - c->n < 65537) {
          size_t cap = c->cap ? c->cap * 2 : 131072; char *t = realloc(c->in, cap);
          if (!t) { finish(c); continue; }
          c->in = t; c->cap = cap;
        }
        ssize_t r = recv(c->fd, c->in + c->n, 65536, 0);
        if (r <= 0) { if (r < 0 && (errno == EAGAIN || errno == EINTR)) continue; finish(c); continue; }
        c->n += r; c->in[c->n] = 0;
        handle(c);
        arena_reset();
      }
      if (c->fd >= 0 && now - c->since > 60) finish(c);
    }
    if (p[0].revents & POLLIN) {
      int s = accept(fd, 0, 0), i = 0;
      if (s < 0) continue;
      while (i < MAX_CONN && C[i].fd >= 0) i++;
      if (i == MAX_CONN) { i = 0; for (int k = 1; k < MAX_CONN; k++) if (C[k].since < C[i].since) i = k; finish(&C[i]); }
      fcntl(s, F_SETFL, O_NONBLOCK); fcntl(s, F_SETFD, FD_CLOEXEC);
      C[i] = (Conn){.fd = s, .since = now};
    }
  }
}

static void open_page(const char *url) {
  Os os = host_os(); int rc = -1;
  if (os == OS_MAC) rc = run_detached((char *[]){"open", (char *)url, 0});
  else if (os == OS_WINDOWS) rc = run_detached((char *[]){"rundll32.exe", "url.dll,FileProtocolHandler", (char *)url, 0});
  else if (getenv("DISPLAY") || getenv("WAYLAND_DISPLAY")) rc = run_detached((char *[]){"xdg-open", (char *)url, 0});
  if (rc) puts("Open this address in a browser on this computer.");
}

static const char kHelp[] =
  "Squirrel Panel %s - settings for the Rime input method (Squirrel, Weasel, fcitx5-rime, ibus-rime)\n\n"
  "  --no-browser          only print the address\n"
  "  --port N              listen on this port (default: any free one)\n"
  "  --stay                do not end when no page is open\n"
  "  --frontend NAME       squirrel, weasel, fcitx5 or ibus (default: what is installed)\n"
  "  --user-dir DIR        the Rime folder to edit\n"
  "  --shared-dir DIR      the folder with the files Rime came with\n"
  "  --no-deploy           write files only, never run or tell the input method\n"
  "  --api PATH [JSON]     answer one request of the page and end (JSON - reads it from standard input)\n"
  "  --version, --help\n";

int main(int argc, char **argv) {
  g_argv0 = argv[0];
  bool browser = true, stay = false; int port = 0; const char *path = 0, *body = "{}";
  for (int i = 1; i < argc; i++) {
    const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : 0;
    if (EQ(a, "--no-browser")) browser = false;
    else if (EQ(a, "--stay")) stay = true;
    else if (EQ(a, "--no-deploy")) g_envopts.no_deploy = true;
    else if (EQ(a, "--version")) { printf("squirrel-panel %s\n", kVersion); return 0; }
    else if (EQ(a, "--help") || EQ(a, "-h")) { printf(kHelp, kVersion); return 0; }
    else if (v && EQ(a, "--port")) { port = atoi(v); i++; }
    else if (v && EQ(a, "--frontend")) { g_envopts.frontend = v; i++; }
    else if (v && EQ(a, "--user-dir")) { g_envopts.user = v; i++; }
    else if (v && EQ(a, "--shared-dir")) { g_envopts.shared = v; i++; }
    else if (v && EQ(a, "--api")) { path = v; i++; if (i + 1 < argc && argv[i + 1][0] != '-') body = argv[++i]; else if (i + 1 < argc && EQ(argv[i + 1], "-")) { body = 0; i++; } }
    else { fprintf(stderr, "unknown option %s\n\n", a); fprintf(stderr, kHelp, kVersion); return 2; }
  }
  const char *f = g_envopts.frontend;
  if (f && !EQ(f, "squirrel") && !EQ(f, "weasel") && !EQ(f, "fcitx5") && !EQ(f, "ibus")) { fprintf(stderr, "unknown input method %s\n", f); return 2; }
  if (port < 0 || port > 65535) { fputs("bad port\n", stderr); return 2; }
  signal(SIGPIPE, SIG_IGN);

  if (path) {
    Buf in = {0}; char b[4096]; size_t n; const char *err = 0;
    if (!body) { while ((n = fread(b, 1, sizeof b, stdin))) bput(&in, b, n); body = bstr(&in); }
    Val *v = json_parse(body, &err);
    if (!v || v->t != V_MAP) { fprintf(stderr, "bad JSON: %s\n", err ? err : "not an object"); return 2; }
    Val *r = api("POST", path, v, &err);
    if (err) put(r, "error", vstr(err));
    while (api_busy()) usleep(20000);
    if (!err && (EQ(path, "/api/apply") || EQ(path, "/api/deploy") || starts(path, "/api/package/"))) put(r, "job", api("POST", "/api/job", vmap(), &err));
    puts(json(r));
    return get(r, "error") != 0;
  }

  int fd = socket(AF_INET, SOCK_STREAM, 0), yes = 1;
  struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  socklen_t al = sizeof a;
  if (host_os() != OS_WINDOWS) setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);  // there it would let others share the port
  if (fd < 0 || bind(fd, (struct sockaddr *)&a, sizeof a) || listen(fd, 64) || getsockname(fd, (struct sockaddr *)&a, &al)) { perror("cannot listen on 127.0.0.1"); return 1; }
  fcntl(fd, F_SETFL, O_NONBLOCK); fcntl(fd, F_SETFD, FD_CLOEXEC);
  s_port = ntohs(a.sin_port);
  secret(s_code); secret(s_token);
  char url[96]; snprintf(url, sizeof url, "http://127.0.0.1:%d/#%s", s_port, s_code);
  printf("Squirrel Panel: %s\n(the address works once; Ctrl+C ends)\n", url); fflush(stdout);
  if (browser) open_page(url);
  arena_reset();
  return serve(fd, stay);
}
