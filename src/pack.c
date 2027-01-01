#include "pack.h"
#include "backup.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "../third_party/miniz/miniz.h"

// ---- SHA-256 (FIPS 180-4)

static uint32_t ror(uint32_t x, int n) { return x >> n | x << (32 - n); }
static void sha_block(uint32_t h[8], const uint8_t *p) {
  static const uint32_t K[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
  uint32_t w[64], v[8];
  for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4*i] << 24 | p[4*i+1] << 16 | p[4*i+2] << 8 | p[4*i+3];
  for (int i = 16; i < 64; i++) w[i] = w[i-16] + w[i-7] + (ror(w[i-15],7) ^ ror(w[i-15],18) ^ w[i-15] >> 3) + (ror(w[i-2],17) ^ ror(w[i-2],19) ^ w[i-2] >> 10);
  memcpy(v, h, sizeof v);
  for (int i = 0; i < 64; i++) {
    uint32_t a = v[7] + (ror(v[4],6) ^ ror(v[4],11) ^ ror(v[4],25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
    uint32_t b = (ror(v[0],2) ^ ror(v[0],13) ^ ror(v[0],22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
    memmove(v + 1, v, 7 * sizeof *v); v[4] += a; v[0] = a + b;
  }
  for (int i = 0; i < 8; i++) h[i] += v[i];
}
char *sha256_file(const char *path) {
  FILE *f = fopen(path, "rb"); if (!f) return 0;
  uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
  uint8_t *b = A(65536 + 128); uint64_t total = 0; size_t n;
  while ((n = fread(b, 1, 65536, f)) == 65536) { for (size_t i = 0; i < n; i += 64) sha_block(h, b + i); total += n; }
  bool bad = ferror(f); fclose(f);
  if (bad) return 0;
  total += n;
  size_t end = (n + 9 + 63) / 64 * 64;
  memset(b + n, 0, end - n); b[n] = 0x80;
  for (int i = 0; i < 8; i++) b[end - 1 - i] = total * 8 >> 8 * i;
  for (size_t i = 0; i < end; i += 64) sha_block(h, b + i);
  Buf r = {0}; for (int i = 0; i < 8; i++) bprintf(&r, "%08x", h[i]);
  return bstr(&r);
}

// ---- the catalogue and what is installed

static Val *catalogue(void) { char *t = resource("data/DictionaryPackages.json", 0); Val *v = t ? json_parse(t, 0) : 0; return v ? v : vlist(); }
static const Val *package(const char *id) {
  Val *c = catalogue();
  for (int i = 0; i < c->n; i++) if (EQ(str(get(c->v[i], "id"), ""), id)) return c->v[i];
  return 0;
}
static char *manifest_path(const Env *e, const char *id) { return user_path(e, fmt(".squirrel-panel/manifests/%s.json", id)); }
static Val *manifest(const Env *e, const char *id) { char *t = read_file(manifest_path(e, id), 0); Val *v = t ? json_parse(t, 0) : 0; return v && v->t == V_MAP ? v : 0; }
static bool grammar(const Val *p) { return EQ(str(get(p, "type"), ""), "grammar"); }

Val *pack_list(const Env *e) {
  Val *c = catalogue(), *r = vlist();
  for (int i = 0; i < c->n; i++) {
    Val *p = copy(c->v[i]); const char *id = str(get(p, "id"), ""); const Val *m = manifest(e, id);
    bool there = grammar(p) ? exists(user_path(e, str(get(p, "releaseAsset"), ""))) : exists(user_path(e, "rime_ice.schema.yaml"));
    put(p, "installed", vbool(there)); put(p, "byPanel", vbool(there && m));
    put(p, "installedAt", vstr(str(get(m, "installedAt"), "")));
    push(r, p);
  }
  return r;
}

// ---- downloading, with the system's curl

static int curl(const char *url, const char *to, char **out, int timeout) {
  char *c = find_program("curl");
  if (!c) return -1;
  char *argv[] = {c, "-fsSL", "--proto", "=https", "--proto-redir", "=https", "--connect-timeout", "10", "--speed-limit", "2000", "--speed-time", "30",
                  "-A", "squirrel-panel", to ? "-o" : "--max-time", to ? (char *)to : "20", (char *)url, 0};
  return run(argv, out, timeout);
}
static Val *release(const char *owner, const char *repo, const char *tag) {
  char *t; const char *u = tag ? fmt("https://api.github.com/repos/%s/%s/releases/tags/%s", owner, repo, tag) : fmt("https://api.github.com/repos/%s/%s/releases/latest", owner, repo);
  return curl(u, 0, &t, 25) ? 0 : json_parse(t, 0);
}
static const char *digest_of(const Val *p) {  // what GitHub says the file's SHA-256 is; "" if it cannot be asked
  Val *as = get(release(str(get(p, "repoOwner"), ""), str(get(p, "repoName"), ""), grammar(p) ? "LTS" : 0), "assets");
  for (int i = 0; as && i < as->n; i++)
    if (EQ(str(get(as->v[i], "name"), ""), str(get(p, "releaseAsset"), ""))) { const char *d = str(get(as->v[i], "digest"), ""); return starts(d, "sha256:") ? d + 7 : ""; }
  return "";
}
char *pack_download_path(const Env *e) { return user_path(e, ".squirrel-panel/download.tmp"); }

static const char *fetch(const Env *e, const Val *p, const char **digest, Say say) {
  if (!find_program("curl")) return "error.noCurl";
  const char *err = mkdirs(user_path(e, ".squirrel-panel")), *to = pack_download_path(e);
  if (err) return err;
  const char *want = digest_of(p);
  const char *urls[] = {str(get(p, "sourceURL"), ""), grammar(p)
    ? fmt("https://cnb.cool/amzxyz/rime-wanxiang/-/releases/download/model/%s", str(get(p, "releaseAsset"), ""))
    : "https://mirror.nju.edu.cn/github-release/iDvel/rime-ice/LatestRelease/full.zip"};
  for (int i = 0; i < 2; i++) {
    say(fmt("status.downloading|%s", urls[i]));
    remove(to);
    char *out; int rc = curl(urls[i], to, &out, 3600);
    if (rc) { say(fmt("status.downloadFailed|%s", trim(out))); continue; }
    char *have = sha256_file(to);
    if (!have) return "error.unreadable";
    *digest = have;
    if (!*want) { say("status.unverified"); return 0; }
    if (EQ(have, want)) { say("status.verified"); return 0; }
    // GitHub's own file must be what GitHub says it is. A mirror may be a build behind.
    say(i ? "status.mirrorDiffers" : "status.digestWrong");
    if (i) return 0;
  }
  remove(to);
  return "error.download";
}

// ---- installing

static bool unwanted(const char *rel) {
  static const char *const top[] = {"build/", "others/", "__MACOSX/", "AGENTS.md", "README.md", "LICENSE", "recipe.yaml"};
  for (size_t i = 0; i < sizeof top / sizeof *top; i++) if (ends(top[i], "/") ? starts(rel, top[i]) : EQ(rel, top[i])) return true;
  return rel[0] == '.' || strstr(rel, "/.");
}
static bool users_own(const char *rel) { return (starts(rel, "custom_phrase") && ends(rel, ".txt")) || ends(rel, ".custom.yaml"); }

static const char *patch_file(const Env *e, const char *name, const Val *set) {
  Custom c = custom_load(user_path(e, name)); char *out; const char *err;
  if (c.err) return fmt("error.refusedToOverwrite|%s|%s", name, c.err);
  if ((err = yaml_edit(c.text, "patch", set, &out))) return fmt("error.edit|%s|%s", name, err);
  if (EQ(out, c.text)) return 0;
  return (err = backup_bak(c.path)) ? err : write_text(c.path, out);
}
// The user's own schema list keeps its order: a new schema goes on top, ones without files leave.
static const char *fix_schemas(const Env *e, const char *add) {
  Custom c = custom_load(user_path(e, "default.custom.yaml"));
  Val *l = custom_get(&c, "schema_list"), *n = vlist(), *set = vmap(); bool has = false;
  if (!l || l->t != V_LIST) return 0;
  for (int i = 0; i < l->n; i++) {
    const char *id = l->v[i]->t == V_MAP ? str(get(l->v[i], "schema"), "") : str(l->v[i], "");
    if (!schema_source(e, id)) continue;
    has |= add && EQ(id, add); push(n, l->v[i]);
  }
  if (add && !has) { Val *m = vmap(), *all = vlist(); put(m, "schema", vstr(add)); push(all, m); for (int i = 0; i < n->n; i++) push(all, n->v[i]); n = all; }
  put(set, "schema_list", n->n ? n : vnull());
  return patch_file(e, "default.custom.yaml", set);
}

static void unlink_with_folders(const Env *e, const char *rel) {  // and the folders it leaves empty
  remove(user_path(e, rel));
  for (char *d = dirname_of(rel); !EQ(d, "."); d = dirname_of(d)) if (rmdir(user_path(e, d))) break;
}
static const char *store_manifest(const Env *e, const char *id, const char *digest, const Strs *files, const Strs *saved, const Strs *kept) {
  Val *m = vmap(); const char *err;
  put(m, "id", vstr(id)); put(m, "installedAt", vstr(timestamp(time(0), "%Y-%m-%dT%H:%M:%S%z"))); put(m, "sha256", vstr(digest));
  put(m, "files", vstrs(files)); put(m, "backedUp", vstrs(saved)); put(m, "kept", vstrs(kept));
  if ((err = mkdirs(dirname_of(manifest_path(e, id))))) return err;
  return write_text(manifest_path(e, id), json(m));
}

const char *pack_install_zip(const Env *e, const char *zip, const char *digest, Say say) {
  mz_zip_archive z; memset(&z, 0, sizeof z);
  if (!mz_zip_reader_init_file(&z, zip, 0)) return "error.badZip";
  const char *err = 0; Strs names = {0}; int n = mz_zip_reader_get_num_files(&z); int *at = A(sizeof(int) * (n + 1));
  for (int i = 0; i < n && !err; i++) {
    mz_zip_archive_file_stat s;
    if (!mz_zip_reader_file_stat(&z, i, &s)) { err = "error.badZip"; break; }
    size_t fl = strlen(s.m_filename);
    bool dir = fl && s.m_filename[fl - 1] == '/';
    if (!safe_rel(dir ? dupn(s.m_filename, fl - 1) : s.m_filename) || s.m_uncomp_size > 512u << 20) { err = "error.badZip"; break; }
    if (dir || unwanted(s.m_filename)) continue;
    at[names.n] = i; spush(&names, s.m_filename);
  }
  if (!err && !shas(&names, "rime_ice.schema.yaml")) err = "error.badZip";
  const Val *old = manifest(e, "rime-ice");
  Strs mine = strs(get(old, "files")), saved = strs(get(old, "backedUp")), kept = {0}, files = {0};
  char *bdir = user_path(e, ".squirrel-panel/backups/rime-ice");
  // First everything is unpacked (and its checksums tested), then what it replaces is put aside.
  void **data = A(sizeof(void *) * (names.n + 1)); size_t *len = A(sizeof(size_t) * (names.n + 1));
  for (int i = 0; i < names.n && !err; i++) if (!(data[i] = mz_zip_reader_extract_to_heap(&z, at[i], &len[i], 0))) err = "error.badZip";
  if (!err) say(fmt("status.installing|%d", names.n));
  for (int i = 0; i < names.n && !err; i++) {
    char *to = user_path(e, names.v[i]);
    if (users_own(names.v[i]) && exists(to)) { spush(&kept, names.v[i]); continue; }
    spush(&files, names.v[i]);
    if (exists(to) && !shas(&mine, names.v[i]) && !shas(&saved, names.v[i])) {
      char *b = join(bdir, names.v[i]);
      if ((err = mkdirs(dirname_of(b))) || (err = copy_file(to, b))) break;
      spush(&saved, names.v[i]);
    }
  }
  // The manifest goes first: an install cut short can then be removed again.
  Strs all = files; for (int i = 0; i < mine.n; i++) if (!shas(&all, mine.v[i])) spush(&all, mine.v[i]);
  if (!err) err = store_manifest(e, "rime-ice", digest, &all, &saved, &kept);
  for (int i = 0; i < names.n && !err; i++) {
    if (shas(&kept, names.v[i])) continue;
    char *to = user_path(e, names.v[i]);
    if (!(err = mkdirs(dirname_of(to)))) err = write_file(to, data[i], len[i]);
  }
  for (int i = 0; i < mine.n && !err; i++)  // files the new version no longer has
    if (!shas(&names, mine.v[i]) && safe_rel(mine.v[i]) && !shas(&saved, mine.v[i])) unlink_with_folders(e, mine.v[i]);
  if (!err) err = store_manifest(e, "rime-ice", digest, &files, &saved, &kept);
  for (int i = 0; i < names.n; i++) free(data[i]);
  mz_zip_reader_end(&z);
  return err ? err : fix_schemas(e, "rime_ice");
}

const char *pack_install(const Env *e, const char *id, Say say) {
  const Val *p = package(id); const char *err, *digest = "";
  if (!p) return "error.badName";
  if (grammar(p) && !exists(user_path(e, "rime_ice.schema.yaml"))) return "package.error.grammarRequiresRimeIce";
  if ((err = mkdirs(e->user)) || (err = backup_auto(e))) return err;
  if ((err = fetch(e, p, &digest, say))) return err;
  char *tmp = pack_download_path(e);
  if (!grammar(p)) err = pack_install_zip(e, tmp, digest, say);
  else {
    const char *asset = str(get(p, "releaseAsset"), ""); char magic[14] = {0};
    FILE *f = fopen(tmp, "rb"); if (f) { if (fread(magic, 1, 13, f) != 13) magic[0] = 0; fclose(f); }
    Strs files = {0}, none = {0}; spush(&files, asset);
    Val *set = vmap(); char *lang = dupn(asset, strlen(asset) - 5);
    put(set, "grammar/language", vstr(lang)); put(set, "grammar/collocation_prism", vstr("rime_ice.prism"));
    if (!EQ(magic, "Rime::Grammar")) err = "error.badGrammar";
    else {
      remove(user_path(e, asset));
      if (rename(tmp, user_path(e, asset))) err = "error.unreadable";
      if (!err) err = store_manifest(e, id, digest, &files, &none, &none);
      if (!err) err = patch_file(e, "rime_ice.custom.yaml", set);
    }
  }
  remove(tmp);
  return err;
}

const char *pack_remove(const Env *e, const char *id) {
  const Val *p = package(id), *m = manifest(e, id), *g = package("wanxiang-grammar"); const char *err;
  if (!p) return "error.badName";
  if (!m) return "error.notByPanel";
  if (!grammar(p) && exists(user_path(e, str(get(g, "releaseAsset"), "")))) return "package.error.grammarMustBeUninstalledFirst";
  if ((err = backup_auto(e))) return err;
  Strs f = strs(get(m, "files")), b = strs(get(m, "backedUp"));
  for (int i = 0; i < f.n; i++) if (!safe_rel(f.v[i])) return "error.badName";
  char *bdir = user_path(e, fmt(".squirrel-panel/backups/%s", id));
  for (int i = 0; i < f.n && !err; i++) {
    char *to = user_path(e, f.v[i]), *from = join(bdir, f.v[i]);
    if (shas(&b, f.v[i]) && exists(from)) err = copy_file(from, to);
    else if (!users_own(f.v[i])) unlink_with_folders(e, f.v[i]);
  }
  if (err) return err;
  if (grammar(p)) {
    Val *set = vmap(); put(set, "grammar/language", vnull()); put(set, "grammar/collocation_prism", vnull());
    if (exists(user_path(e, "rime_ice.custom.yaml")) && (err = patch_file(e, "rime_ice.custom.yaml", set))) return err;
  } else if ((err = fix_schemas(e, 0))) return err;
  if ((err = remove_tree(bdir))) return err;
  return remove_tree(manifest_path(e, id));
}

Val *pack_check(const Env *e) {
  Val *r = vmap(), *c = catalogue();
  for (int i = 0; i < c->n; i++) {
    const char *id = str(get(c->v[i], "id"), ""), *have = str(get(manifest(e, id), "sha256"), "");
    if (!*have) continue;
    const char *now = digest_of(c->v[i]);  // rime-ice's release keeps its tag "nightly": only the digest tells
    put(r, id, vstr(!*now ? "failed" : EQ(now, have) ? "latest" : "update"));
  }
  return r;
}
Val *releases_check(const Env *e) {
  Val *r = vmap();
  const char *repo = EQ(e->id, "squirrel") ? "squirrel" : EQ(e->id, "weasel") ? "weasel" : 0;
  const char *const q[2][3] = {{"frontend", "rime", repo}, {"upstream", "wolfprince12", "squirrel-Panel"}};
  for (int i = 0; i < 2; i++) {
    if (!q[i][2]) continue;
    Val *d = release(q[i][1], q[i][2], 0), *v = vmap(); const char *t = str(get(d, "tag_name"), "");
    put(v, "version", vstr(*t == 'v' ? t + 1 : t)); put(v, "url", vstr(fmt("https://github.com/%s/%s/releases/latest", q[i][1], q[i][2])));
    put(r, q[i][0], v);
  }
  return r;
}
