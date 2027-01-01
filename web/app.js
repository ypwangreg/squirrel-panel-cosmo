// The settings page of Squirrel Panel. It holds a copy of the settings, and "Apply" sends the whole
// copy back; the program works out what that means for the files.
"use strict";
const $ = (id) => document.getElementById(id), copy = (v) => JSON.parse(JSON.stringify(v)), same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
let T = {}, lang = "en", token = "", version = "", S = null, E = null, page = "appearance", front = "", note = "", noteBad = false, busy = false;
const LANGS = { en: "English", "zh-Hans": "简体中文", "zh-Hant": "繁體中文" };

// ---- words
function t(key, ...args) {
  let s = T[key] ?? key;
  s = s.replace(/\{(\d)\}/g, (m, i) => args[i] ?? "");
  if (!S) return s;
  s = s.replaceAll("~/Library/Rime", S.env.user);
  if (S.env.id !== "squirrel") {
    if (S.env.config) s = s.replaceAll("squirrel.custom.yaml", S.env.config + ".custom.yaml");
    s = s.replace(/Squirrel(?!( Panel|-))|鼠须管|鼠鬚管/g, S.env.name);
  }
  return s;
}
const has = (k) => Object.hasOwn(T, k);
function errText(e) {
  const [k, ...a] = String(e).split("|");
  return has(k) ? t(k, ...a.map((x) => has(x) ? t(x) : x)) : String(e);
}

// ---- elements. Text always goes in as text, never as markup.
function h(tag, props, ...kids) {
  const [name, ...cls] = tag.split("."), el = document.createElement(name);
  if (cls.length) el.className = cls.join(" ");
  for (const [k, v] of Object.entries(props || {})) {
    if (v === undefined || v === null || v === false) continue;
    if (k.startsWith("on")) el.addEventListener(k.slice(2), v);
    else if (k === "style") Object.assign(el.style, v);
    else if (k in el && k !== "list") el[k] = v;
    else el.setAttribute(k, v === true ? "" : v);
  }
  el.append(...kids.flat(9).filter((x) => x !== undefined && x !== null && x !== false));
  return el;
}
const btn = (text, fn, cls = "", more) => h("button" + (cls && "." + cls), { type: "button", onclick: fn, ...more }, text);
const card = (title, ...kids) => h("section", null, title && h("h2", null, title), kids);
const dim = (text) => text && h("p.dim", null, text);
let ids = 0;
function row(label, hint, ...ctl) {
  const first = ctl.flat().find((c) => c instanceof Element && /^(INPUT|SELECT|TEXTAREA)$/.test(c.tagName)), id = "f" + ++ids;
  if (first && !first.id) first.id = id;
  return h("div.row", null, h("div.lab", null, h("label", { htmlFor: first ? first.id : "" }, label), hint && h("div.dim", null, hint)), h("div.ctl", null, ctl));
}
const check = (on, set, more) => h("input", { type: "checkbox", checked: on, onchange: (e) => set(e.target.checked), ...more });
const select = (val, opts, set, more) => { const s = h("select", { onchange: (e) => set(e.target.value), ...more }, opts.map(([v, n]) => h("option", { value: v }, n))); if (!opts.some(([v]) => v === val)) s.append(h("option", { value: val }, val)); s.value = val; return s; };
const text = (val, set, more) => h("input", { type: "text", value: val, spellcheck: false, oninput: (e) => set(e.target.value), ...more });
function dialog(title, body, buttons, small) {
  const d = h("dialog" + (small ? ".small" : ""), { "aria-label": title, onclose: () => d.remove() }, h("h2", null, title), body, h("div.bar", null, h("span.grow"), buttons(() => d.close())));
  document.body.append(d); d.showModal(); return d;
}
const ask = (title, msg, ok) => new Promise((res) => {
  const d = dialog(title, h("p", null, msg), (close) => [btn(t("alert.cancel"), close), btn(ok, () => { res(true); close(); }, "danger")], true);
  d.addEventListener("close", () => res(false));
});
function save(name, body) { const a = h("a", { href: "data:text/plain;charset=utf-8," + encodeURIComponent(body), download: name }); document.body.append(a); a.click(); a.remove(); }
const pick = (accept) => new Promise((res) => { const i = h("input", { type: "file", accept, onchange: async () => res(i.files[0] ? await i.files[0].text() : null), oncancel: () => res(null) }); i.click(); });

// ---- talking to the program
async function call(path, body = {}) {
  let r, j;
  try { r = await fetch("/api/" + path, { method: "POST", headers: { "Content-Type": "application/json", "X-Token": token }, body: JSON.stringify(front ? { frontend: front, ...body } : body) }); j = await r.json(); }
  catch { throw "error.gone"; }
  if (j.error) throw j.error;
  return j;
}
function say(msg, bad) { note = msg; noteBad = !!bad; foot(); }
async function doing(fn) { try { return await fn(); } catch (e) { if (typeof e !== "string") { console.error(e); e = String(e); } say(errText(e), true); return undefined; } }

const dirty = () => S && (!same(S.settings, E.settings) || !same(S.ice, E.ice));
async function load(keep) {  // keep: undefined = what the files say; false = unless something was edited, even while this was on its way
  const s = await call("state"), old = keep || (keep === false && dirty()) ? E : null;
  S = s;
  E = old || { settings: copy(S.settings), ice: copy(S.ice) };
  cache = {};
}
let cache = {};
function lazy(key, path, body) {  // data of one page, fetched when it is first shown
  if (cache[key] === undefined) { cache[key] = null; doing(() => call(path, body)).then((v) => { cache[key] = v ?? {}; render(); }); }
  return cache[key];
}
async function watch(done) {  // follows the running job until it ends
  busy = true; render();
  for (;;) {
    let j; try { j = await call("job"); } catch (e) { busy = false; $("job").replaceChildren(); return say(errText(e), true); }
    const last = j.log.at(-1);
    if (j.running) { $("job").replaceChildren(h("b", null, last ? errText(last) : t("status.deploying")), h("progress", { style: { width: "100%" } }), j.bytes > 0 ? h("div.dim", null, (j.bytes / 1e6).toFixed(1) + " MB") : ""); await new Promise((r) => setTimeout(r, 400)); continue; }
    await doing(async () => { await load(false); });
    busy = false; $("job").replaceChildren();
    const r = j.result || {};
    lastDeploy = r;
    if (j.error) say(errText(j.error), true);
    else if (r.error) say(errText(r.error), true);
    else if (r.skipped) say(t("status.savedOnly"));
    else if (r.issues?.length) say(t("diagnose.found", r.issues.length) + " " + r.issues[0].file + " " + t("diagnose.lineCol", r.issues[0].line, r.issues[0].column), true);
    else if (r.failed?.length) say(t("deploy.logMissing", r.failed.join(", ")), true);
    else say(done || t(S.env.id === "squirrel" ? "status.deployed" : "deploy.result.ok"));
    if (j.log.includes("status.unverified") || j.log.includes("status.mirrorDiffers")) say(note + " " + t("status.unverified"), true);
    return render();
  }
}
let lastDeploy = null;
async function apply() {
  say(t("status.saving"));
  await doing(async () => {
    const sent = { settings: copy(E.settings), ice: copy(E.ice) }, r = await call("apply", sent);
    Object.assign(S, sent);  // not E: it may have been edited meanwhile
    await watch(r.changed ? "" : t("status.loaded"));
  });
}
const act = (path, body, msg, deploy) => doing(async () => { await call(path, body); if (deploy) { await call("deploy"); await watch(msg); } else { await load(false); say(msg || ""); render(); } });
async function preview() {
  const r = await doing(() => call("preview", { settings: E.settings, ice: E.ice }));
  if (!r) return;
  dialog(t("yaml.title"), h("div.scroll", { style: { maxHeight: "65vh" } }, dim(t("yaml.subtitle")), r.plan.length ? r.plan.map((p) => [h("h3", null, p.file), h("pre", null, p.after)]) : h("p", null, t("yaml.nothing"))), (close) => btn(t("yaml.close"), close));
}

// ---- frame
const PAGES = { appearance: looks, schemas, riceIce: ice, dictionary: dicts, behavior, appOptions: apps, amethystCorrection: correction, backupSync: backups, maintenance, about };
function foot() {
  const d = dirty();
  $("foot").replaceChildren(h("span.msg" + (noteBad ? ".bad" : ""), null, d && !noteBad ? t("footer.dirty") : note), btn(t("button.revert"), () => { E = { settings: copy(S.settings), ice: copy(S.ice) }; say(t("status.reverted")); render(); }, "", { disabled: !d || busy }),
    btn(t("button.viewYAML"), preview, "", { disabled: !S }), btn(t("button.applyDeploy"), apply, "main", { disabled: !d || busy || !S || S.unparsable.length > 0 }));
}
function render() {
  if (!S) return;
  document.documentElement.lang = lang;
  const shown = Object.keys(PAGES).filter((p) => p !== "appOptions" || S.env.appOptions.length);
  if (!shown.includes(page)) page = shown[0];
  $("nav").replaceChildren(h("div.brand", null, h("img", { src: "logo.png", alt: "" }), t("app.name")),
    ...shown.map((p) => btn(t("nav." + p), () => { page = p; say(noteBad ? "" : note); render(); $("main").scrollTop = 0; }, "", { "aria-current": p === page ? "page" : null })),
    h("div.end", null, S.env.frontends.length > 1 && select(S.env.id, S.env.frontends.map((f) => [f.id, f.name + (f.installed ? "" : " –")]), async (v) => {
      if (dirty() && !await ask(t("dictionary.editor.discardConfirm"), "", t("dictionary.editor.discard"))) return render();
      front = v; sessionStorage.front = v; await doing(() => load()); render();
    }, { "aria-label": t("own.frontend") }), select(lang, Object.entries(LANGS), async (v) => { await words(v); render(); }, { "aria-label": "Language" })));
  const m = $("main"), top = m.scrollTop, at = document.activeElement?.id;
  ids = 0;
  m.replaceChildren(h("h1", null, t("nav." + page)),
    !S.env.installed && !S.env.custom && h("div.banner", null, t("banner.squirrelNotInstalled")) || "", !S.env.userDirReady && h("div.banner", null, t("banner.userDirNotReady")) || "",
    ...S.unparsable.map((u) => h("div.banner", null, t("banner.unparsable", u.file), " ", u.error && errText(u.error), " ", btn(t("own.editFile"), () => editFile(u.file)))),
    ...[PAGES[page]()].flat(9).filter(Boolean));
  m.scrollTop = top; if (at && m.querySelector("#" + CSS.escape(at))) $(at).focus({ preventScroll: true });
  foot();
}
const changed = () => { note = ""; noteBad = false; foot(); };
const set = (k, draw) => (v) => { E.settings[k] = v; changed(); draw && render(); };
const field = (k) => S.env.fields.includes(k);

// ---- appearance
const COLORS = ["text_color", "back_color", "border_color", "candidate_text_color", "candidate_back_color", "comment_text_color", "label_color", "hilited_candidate_text_color", "hilited_candidate_back_color", "hilited_comment_text_color", "hilited_candidate_label_color", "preedit_back_color", "hilited_text_color", "hilited_back_color", "shadow_color"];
function rgba(s, format = "abgr") {  // 0xBBGGRR or 0xAABBGGRR
  const n = s.length === 8 ? "FF" + s.slice(2) : s.slice(2), b = [0, 2, 4, 6].map((i) => parseInt(n.substr(i, 2), 16));
  if (s.length === 8) return format === "abgr" ? [b[3], b[2], b[1], 255] : [b[1], b[2], b[3], 255];
  return format === "argb" ? [b[1], b[2], b[3], b[0]] : format === "rgba" ? b : [b[3], b[2], b[1], b[0]];
}
function cssColor(s, sch, alpha = 1) {
  if (!s || !/^0x([0-9a-f]{6}|[0-9a-f]{8})$/i.test(s)) return undefined;
  const c = rgba(s, sch.format), a = (c[3] / 255 * alpha).toFixed(3);
  return sch.colorSpace === "display_p3" ? `color(display-p3 ${c.slice(0, 3).map((x) => (x / 255).toFixed(4)).join(" ")} / ${a})` : `rgba(${c[0]},${c[1]},${c[2]},${a})`;
}
const NATIVE = { back_color: "0xFFFFFF", text_color: "0x8E8A8A", candidate_text_color: "0x000000", hilited_candidate_back_color: "0xFF850A", hilited_candidate_text_color: "0xFFFFFF" };
function paint(sch, alpha = 1) {
  const c = sch.id === "native" ? NATIVE : sch.colors, f = (...k) => { for (const x of k) if (c[x]) return cssColor(c[x], sch, alpha); };
  const r = { back: f("back_color") || "#fff", text: f("text_color") || "#000", border: f("border_color") };
  r.cand = f("candidate_text_color") || r.text; r.candBack = f("candidate_back_color"); r.hiText = f("hilited_candidate_text_color", "hilited_text_color") || r.cand;
  r.hiBack = f("hilited_candidate_back_color", "hilited_back_color") || "transparent"; r.label = f("label_color") || r.cand; r.hiLabel = f("hilited_candidate_label_color", "label_hilited_color") || r.hiText;
  r.com = f("comment_text_color") || r.cand; r.hiCom = f("hilited_comment_text_color") || r.hiText; r.pre = f("hilited_text_color") || r.text; r.preBack = f("hilited_back_color"); r.border ||= "#8886";
  return r;
}
const schemeOf = (id) => [...S.schemes, ...S.userSchemes].find((s) => s.id === id) || { id, name: id, colors: {} };
function candWindow(sch, n) {
  const s = E.settings, p = paint(sch, s.alpha ?? 1), fp = s.fontPoint ?? 16, lin = s.linear, w = ["你好", "拟好", "你", "尼", "泥", "逆", "妮", "昵", "腻", "霓"];
  const com = ["", "", "nǐ", "ní", "", "", "", "", "", ""], fam = (f) => f ? f.split(",").map((x) => JSON.stringify(x.trim())).join(",") + ", system-ui, sans-serif" : "system-ui, sans-serif";
  const cands = w.slice(0, Math.min(n, 10)).map((x, i) => h("span.c", { style: { background: i ? p.candBack : p.hiBack, color: i ? p.cand : p.hiText, borderRadius: (s.hilitedCornerRadius ?? 4) + "px", padding: "2px 6px" } },
    h("span", { style: { fontSize: (s.labelFontPoint ?? fp) + "px", fontFamily: fam(s.labelFontFace), color: i ? p.label : p.hiLabel } }, s.labelFormat ? s.labelFormat.replace("%s", (i + 1) % 10) + " " : (i + 1) % 10 + ". "), x,
    com[i] && h("span", { style: { fontSize: (s.commentFontPoint ?? fp) + "px", fontFamily: fam(s.commentFontFace), color: i ? p.com : p.hiCom } }, " " + com[i])));
  const pad = (v, d) => Math.max(0, d + (v || 0)) + "px", weasel = S.env.id === "weasel";
  return h("div.win", { style: { background: p.back, color: p.text, borderColor: p.border, borderWidth: (weasel ? s.frameWidth ?? 1 : 1) + "px", borderRadius: (s.cornerRadius ?? 7) + "px", padding: pad(s.borderHeight, weasel ? 0 : 6) + " " + pad(s.borderWidth, weasel ? 0 : 6), fontSize: fp + "px", fontFamily: fam(s.fontFace), boxShadow: s.shadowSize ? `0 2px ${s.shadowSize * 2}px #0006` : "0 3px 12px #0003", writingMode: s.verticalText ? "vertical-rl" : "" } },
    !s.inlinePreedit && h("div", { style: { marginBlockEnd: (s.preeditSpacing ?? 8) + "px" } }, h("span", { style: { color: p.pre, background: p.preBack } }, "ni hao")),
    h("div.cands", { style: { flexDirection: lin ? "row" : "column", gap: (s.lineSpacing ?? 5) + "px", flexWrap: "wrap" } }, cands));
}
function schemeCard(s, on, click) {
  const p = paint(s);
  return h("button.scheme", { type: "button", "aria-pressed": String(on), onclick: click, title: s.author || "" }, h("div.sw", { style: { background: p.back, borderColor: p.border, color: p.cand } }, h("span", { style: { background: p.hiBack, color: p.hiText } }, "1 你好"), " 2 拟好"), h("small", null, s.name));
}
function slider(k, label, min, max, step = 1) {
  if (!field(k)) return;
  const v = E.settings[k], put = (x, o) => { if (!Number.isFinite(x)) return; E.settings[k] = x; o.value = x; changed(); drawPreview(); };
  const n = h("input", { type: "number", value: v, step, min, max, oninput: (e) => put(e.target.valueAsNumber, r) }), r = h("input", { type: "range", min: Math.min(min, v), max: Math.max(max, v), step, value: v, "aria-label": label, oninput: (e) => put(e.target.valueAsNumber, n) });
  return row(label, null, n, r);
}
const toggle = (k, label, hint) => field(k) && row(label, hint, check(E.settings[k], (v) => { set(k)(v); drawPreview(); }));
function drawPreview() { const p = $("preview"); if (p) p.replaceChildren(candWindow(schemeOf(E.settings.scheme), E.settings.pageSize)); }
function fontRow(k, size, label) {
  if (!field(k)) return;
  const l = text(E.settings[k], (v) => { set(k)(v); drawPreview(); }, { placeholder: t("appearance.font.system"), list: "fonts" });
  l.setAttribute("list", "fonts");
  const old = E.settings.fontPoint;
  const n = h("input", { type: "number", min: 6, max: 72, value: E.settings[size], "aria-label": label + " " + t("appearance.font.candidateSize"), oninput: (e) => {
    const v = e.target.valueAsNumber; if (!Number.isFinite(v)) return;
    if (size === "fontPoint") for (const x of ["labelFontPoint", "commentFontPoint"]) if (E.settings[x] === E.settings.fontPoint) { E.settings[x] = v; const o = document.querySelector(`[data-size=${x}]`); if (o) o.value = v; }  // those without a size of their own follow
    E.settings[size] = v; changed(); drawPreview();
  } });
  n.dataset.size = size;
  return row(label, null, l, n);
}
async function fontList() {
  let l = (await doing(() => call("fonts")))?.fonts || [];
  if (!l.length && window.queryLocalFonts) try { l = [...new Set((await queryLocalFonts()).map((f) => f.family))].sort(); } catch { }
  if (!l.length) l = ["PingFang SC", "PingFang TC", "Songti SC", "Kaiti SC", "Heiti SC", "Hiragino Sans GB", "STFangsong", "Yuanti SC", "Helvetica Neue", "Avenir", "Menlo"];
  $("fonts")?.remove(); document.body.append(h("datalist", { id: "fonts" }, l.map((f) => h("option", { value: f }))));
}
function looks() {
  if (!$("fonts")) fontList();
  const s = E.settings;
  if (!S.env.fields.length) return card(null, h("p", null, t("own.noAppearance")));
  const groups = [["system", "appearance.scheme.group.system"], ["developer", "appearance.scheme.group.developer"], ["file", "own.schemesFile"], ["mine", "appearance.scheme.group.custom"]];
  const list = (key) => groups.map(([g, title]) => {
    const l = g === "mine" ? S.userSchemes.filter((x) => S.enabledSchemes.includes(x.id) || x.id === s[key]) : S.schemes.filter((x) => x.group === g);
    return l.length && [h("h3", null, t(title)), h("div.schemes", null, l.map((x) => schemeCard(x, s[key] === x.id, () => { s[key] = x.id; if (!s.followSystem) s.schemeDark = s.scheme; changed(); render(); })))];
  });
  setTimeout(drawPreview);
  return [card(t("appearance.preview.title"), h("div.preview", { id: "preview" })),
    field("scheme") && card(t("appearance.scheme.title"), list("scheme"), h("div.bar", null, btn(t("appearance.scheme.custom.open"), () => schemeEditor())),
      row(t("appearance.scheme.followSystem"), null, check(s.followSystem, (v) => { s.followSystem = v; if (!v) s.schemeDark = s.scheme; changed(); render(); })),
      s.followSystem && [h("h3", null, t("appearance.scheme.dark")), list("schemeDark")]),
    field("fontFace") && card(t("appearance.font.title"), dim(t("own.fontHint")), fontRow("fontFace", "fontPoint", t("appearance.font.candidate")), fontRow("labelFontFace", "labelFontPoint", t("appearance.font.label")), fontRow("commentFontFace", "commentFontPoint", t("appearance.font.comment"))),
    card(t("appearance.layout.title"),
      field("linear") && row(t("appearance.layout.arrangement"), null, select(String(s.linear), [["false", t("appearance.layout.vertical")], ["true", t("appearance.layout.horizontal")]], (v) => { set("linear")(v === "true"); drawPreview(); })),
      field("verticalText") && row(t("appearance.layout.textOrientation"), null, select(String(s.verticalText), [["false", t("appearance.layout.horizontalText")], ["true", t("appearance.layout.verticalText")]], (v) => { set("verticalText")(v === "true"); drawPreview(); })),
      slider("cornerRadius", t("appearance.layout.cornerRadius"), 0, 24), slider("hilitedCornerRadius", t("appearance.layout.hilitedCornerRadius"), 0, 20), slider("lineSpacing", t("appearance.layout.lineSpacing"), 0, 24), slider("preeditSpacing", t("appearance.layout.preeditSpacing"), 0, 24),
      slider("borderWidth", t(S.env.id === "weasel" ? "own.marginX" : "appearance.layout.borderWidth"), 0, 20), slider("borderHeight", t(S.env.id === "weasel" ? "own.marginY" : "appearance.layout.borderHeight"), 0, 20), slider("frameWidth", t("appearance.layout.borderWidth"), 0, 10),
      toggle("shadow", t("scheme.toggle.shadow")), slider("shadowSize", t("appearance.layout.shadowSize"), 0, 24), slider("alpha", t("appearance.layout.alpha"), 0.2, 1, 0.05),
      field("candidateFormat") && row(t("appearance.layout.candidateFormat"), t("appearance.layout.candidateFormat.hint"), text(s.candidateFormat, set("candidateFormat"), { size: 32 })), field("labelFormat") && row(t("own.labelFormat"), t("own.labelFormat.hint"), text(s.labelFormat, (v) => { set("labelFormat")(v); drawPreview(); }, { size: 10 }))),
    card(t("appearance.behavior.title"), toggle("inlinePreedit", t("appearance.behavior.inlineCode")), toggle("inlineCandidate", t("appearance.behavior.inlineCandidate")), toggle("translucency", t("appearance.behavior.translucency")), toggle("showPaging", t("appearance.behavior.showPaging")), toggle("memorizeSize", t("appearance.behavior.memorizeSize")), toggle("mutualExclusive", t("appearance.behavior.mutualExclusive")), toggle("statusHint", t("own.statusHint")), toggle("trayIcon", t("own.trayIcon")),
      field("statusMessage") && row(t("appearance.behavior.statusMessage"), t("appearance.behavior.statusMessage.hint"), select(s.statusMessage, ["mix", "long", "short", "never"].map((x) => [x, t("appearance.behavior.statusMessage." + x)]), set("statusMessage"))))];
}
function schemeEditor(cur) {
  let sch = copy(cur || S.userSchemes[0] || { id: "", name: "", author: "", colorSpace: "srgb", colors: {} });
  const box = h("div.scroll", { style: { maxHeight: "70vh" } });
  const hex = (c) => c ? "#" + rgba(c).slice(0, 3).map((x) => x.toString(16).padStart(2, "0")).join("") : "#888888";
  const abgr = (rgb, a) => "0x" + (a < 255 ? a.toString(16).padStart(2, "0") : "") + rgb.slice(5, 7) + rgb.slice(3, 5) + rgb.slice(1, 3);
  const draw = () => box.replaceChildren(h("div.preview", null, candWindow(sch, 5)),
    h("div.bar", null, S.userSchemes.map((u) => [btn(u.name, () => { sch = copy(u); draw(); }, u.id === sch.id ? "main" : ""), h("label.chk", null, check(S.enabledSchemes.includes(u.id), (on) => doing(async () => { await call("scheme/enable", { id: u.id, on }); await load(true); draw(); render(); })), t("scheme.list.enable"))]), btn(t("scheme.list.new"), () => { sch = { id: "", name: "", author: "", colorSpace: "srgb", colors: {} }; draw(); }),
      btn(t("scheme.action.import"), () => doing(async () => { const x = await pick(".yaml,.yml,.txt"); if (x === null) return; sch = (await call("scheme/import", { text: x })).scheme; delete sch.group; draw(); }))), dim(t("scheme.enabled.hint")),
    row(t("scheme.field.name"), null, text(sch.name, (v) => sch.name = v)), row(t("scheme.field.author"), null, text(sch.author, (v) => sch.author = v)), row(t("scheme.field.colorSpace"), null, select(sch.colorSpace, [["srgb", t("scheme.colorSpace.srgb")], ["display_p3", t("scheme.colorSpace.p3")]], (v) => { sch.colorSpace = v; draw(); })),
    row(t("scheme.loadFrom.title"), t("scheme.loadFrom.hint"), btn(t("generic.select"), () => { const b = schemeOf(E.settings.scheme); sch.colors = copy(b.id === "native" ? NATIVE : b.colors); if (b.format && b.format !== "abgr") for (const k in sch.colors) { const c = rgba(sch.colors[k], b.format); sch.colors[k] = abgr("#" + c.slice(0, 3).map((x) => x.toString(16).padStart(2, "0")).join(""), c[3]); } sch.colorSpace = b.colorSpace || "srgb"; draw(); })),
    h("h3", null, t("scheme.section.colors")), dim(t("scheme.section.colors.hint")),
    h("div.colors", null, [...new Set([...COLORS, ...Object.keys(sch.colors)])].map((k) => { const v = sch.colors[k], name = has("scheme.field." + k) ? t("scheme.field." + k) : k; return h("div.item", null, h("label.chk.grow", { title: k }, check(!!v, (on) => { if (on) sch.colors[k] = "0x888888"; else delete sch.colors[k]; draw(); }), name),
      v && h("input", { type: "color", value: hex(v), "aria-label": name, onchange: (e) => { sch.colors[k] = abgr(e.target.value, rgba(v)[3]); draw(); } }), v && h("input", { type: "range", min: 0, max: 255, value: rgba(v)[3], style: { width: "60px" }, "aria-label": name + " " + t("appearance.layout.alpha"), onchange: (e) => { sch.colors[k] = abgr(hex(v), +e.target.value); draw(); } })); })));
  draw();
  const store = (use) => doing(async () => { const { id } = await call("scheme/save", { scheme: sch }); sch.id = id; if (!S.enabledSchemes.includes(id) && S.enabledSchemes.length < 3) await call("scheme/enable", { id, on: true }); await load(true); if (use) { E.settings.scheme = id; if (!E.settings.followSystem) E.settings.schemeDark = id; } say(t("scheme.status.saved")); draw(); render(); return true; });
  const d = dialog(t("appearance.scheme.custom.title"), box, (close) => [S.userSchemes.length > 0 && btn(t("scheme.list.delete"), async () => { if (sch.id && await ask(t("scheme.list.delete"), sch.name, t("generic.remove"))) doing(async () => { await call("scheme/remove", { id: sch.id }); await load(true); if (E.settings.scheme === sch.id) E.settings.scheme = E.settings.schemeDark = S.env.id === "squirrel" ? "native" : S.schemes[0].id; close(); render(); }); }, "danger"),
    btn(t("scheme.action.export"), () => doing(async () => save((sch.id || "scheme") + ".yaml", (await call("scheme/export", { scheme: sch })).text))), btn(t("scheme.action.save"), () => store(false)), btn(t("scheme.action.use"), async () => { if (await store(true)) close(); }, "main"), btn(t("common.close"), close)]);
  return d;
}

// ---- schemas
function schemas() {
  const on = E.settings.schemas, all = Object.fromEntries(S.schemas.map((x) => [x.id, x])), move = (i, d) => { const [x] = on.splice(i, 1); on.splice(i + d, 0, x); changed(); render(); };
  const off = S.schemas.filter((x) => !on.includes(x.id));
  return [card(t("schema.enabled.title"), dim(t("own.orderHint")), on.length ? on.map((id, i) => h("div.item", null, h("div.grow", null, h("b", null, all[id]?.name || id), " ", h("span.dim", null, id, all[id] ? "" : " – " + t("schema.notFound"))), i === 0 && h("span.tag", null, t("scheme.field.default")), btn("↑", () => move(i, -1), "icon", { disabled: !i, "aria-label": t("own.up") + " " + id }), btn("↓", () => move(i, 1), "icon", { disabled: i === on.length - 1, "aria-label": t("own.down") + " " + id }), btn(t("generic.remove"), () => { on.splice(i, 1); changed(); render(); }))) : dim(t("schema.enabled.empty"))),
    card(t("schema.available.title"), off.length ? off.map((x) => h("div.item", null, h("div.grow", null, h("b", null, x.name), " ", h("span.dim", null, x.id, " ", x.version), x.description && h("div.dim", null, x.description.slice(0, 200))), x.user && h("span.tag", null, t("schema.userProvided")), btn(t("generic.enable"), () => { on.push(x.id); changed(); render(); }),
      x.user && btn("🗑", async () => { if (await ask(t("schema.delete.confirm.title"), t("schema.delete.confirm.message", x.name), t("schema.delete.confirm.ok"))) act("schema/delete", { id: x.id }, t("schema.deleted.ok", x.name)); }, "icon", { title: t("schema.delete.help"), "aria-label": t("schema.delete.help") }))) : dim(t(S.schemas.length ? "schema.available.allEnabled" : "schema.available.empty"))),
    card(t("schema.switch.title"), dim(t("schema.hotkeys.hint")), E.settings.hotkeys.map((k, i) => h("div.item", null, h("code.grow", null, k), btn(t("generic.remove"), () => { E.settings.hotkeys.splice(i, 1); changed(); render(); }))), h("div.bar", null, recorder(t("generic.add") + " – " + t("schema.hotkeys.recordHint"), (k) => { if (!E.settings.hotkeys.includes(k)) E.settings.hotkeys.push(k); changed(); render(); }), E.settings.hotkeys.length > 0 && btn(t("schema.hotkeys.restore"), () => { E.settings.hotkeys = []; changed(); render(); })),
      row(t("schema.caption"), null, text(E.settings.caption, set("caption"), { placeholder: "〔方案選單〕" })))];
}
const KEYS = { Backquote: "grave", Minus: "minus", Equal: "equal", BracketLeft: "bracketleft", BracketRight: "bracketright", Backslash: "backslash", Semicolon: "semicolon", Quote: "apostrophe", Comma: "comma", Period: "period", Slash: "slash", Space: "space", Tab: "Tab", Enter: "Return", Escape: "Escape", Backspace: "BackSpace", Delete: "Delete", Insert: "Insert", Home: "Home", End: "End", PageUp: "Page_Up", PageDown: "Page_Down", ArrowUp: "Up", ArrowDown: "Down", ArrowLeft: "Left", ArrowRight: "Right" };
function rimeKey(e) {
  const c = e.code, k = KEYS[c] || (/^Key[A-Z]$/.test(c) ? c[3].toLowerCase() : /^Digit\d$/.test(c) ? c[5] : /^F\d+$/.test(c) ? c : "");
  return k && [e.ctrlKey && "Control", e.altKey && "Alt", e.shiftKey && "Shift", e.metaKey && "Super", k].filter(Boolean).join("+");
}
function recorder(label, got) {
  let on = false; const stop = () => { on = false; b.textContent = label; };
  const b = btn(label, () => { on = true; b.textContent = t("schema.hotkeys.listening"); b.focus(); }, "", { onkeydown: (e) => { if (!on) return; e.preventDefault(); e.stopPropagation(); const k = rimeKey(e); if (k) { stop(); got(k); } }, onblur: stop });
  return b;
}

// ---- behaviour
const SENDS = ["Page_Up", "Page_Down", "Up", "Down", "Left", "Right", "Home", "End", "Return", "space", "Escape", "BackSpace", "Delete", "Shift+Delete", "2", "3"], TOGGLES = ["ascii_mode", "ascii_punct", "full_shape", "traditionalization", "simplification", "emoji"];
function behavior() {
  const s = E.settings, kb = s.keyBindings;
  return [card(t("behavior.candidates.title"), row(t("behavior.pageSize"), t("behavior.pageSize.hint"), h("input", { type: "number", min: 1, max: 10, value: s.pageSize, oninput: (e) => { const v = e.target.valueAsNumber; if (v >= 1 && v <= 10) set("pageSize")(Math.round(v)); } })), row(t("behavior.pagingKeys.tab"), t("behavior.pagingKeys.hint"), check(s.tabPaging, set("tabPaging")))),
    card(t("behavior.candidateKeys.title"), dim(t("own.keysHint")), S.deadKeyBindings && h("p.bad", null, t("own.deadKeys")), kb.length > 0 && h("table", null, h("tr", null, ["when", "accept", "send"].map((x) => h("th", null, t("behavior.candidateKeys." + x))), h("th")), kb.map((b, i) => {
      const plain = b.send ? "send:" + b.send : b.toggle ? "toggle:" + b.toggle : "";
      return h("tr", null, h("td", null, select(b.when || "always", ["paging", "has_menu", "composing", "always"].map((w) => [w, t("behavior.when." + w)]), (v) => { b.when = v; changed(); }, { "aria-label": t("behavior.candidateKeys.when") })), h("td", null, recorder(b.accept || t("schema.hotkeys.recordHint"), (k) => { b.accept = k; changed(); render(); })),
        h("td", null, plain || !Object.keys(b).some((k) => !["when", "accept"].includes(k)) ? select(plain, [...SENDS.map((x) => ["send:" + x, x]), ...TOGGLES.map((x) => ["toggle:" + x, "⇄ " + x])], (v) => { const [k, x] = v.split(":"); delete b.send; delete b.toggle; b[k] = x; changed(); }, { "aria-label": t("behavior.candidateKeys.send") }) : h("code", null, JSON.stringify(Object.fromEntries(Object.entries(b).filter(([k]) => !["when", "accept"].includes(k)))))), h("td", null, btn(t("generic.remove"), () => { kb.splice(i, 1); changed(); render(); })));
    })), h("div.bar", null, btn(t("behavior.candidateKeys.add"), () => { kb.push({ when: "has_menu", accept: "", send: "Page_Down" }); changed(); render(); }))),
    card(t("behavior.switching.title"), row(t("behavior.capsLock"), t("behavior.capsLock.hint"), check(s.goodOldCaps, set("goodOldCaps"))), Object.keys(s.switchKey).map((k) => row(t("behavior.switchKey." + k), t("behavior.switch." + s.switchKey[k] + ".detail"), select(s.switchKey[k], ["commit_code", "commit_text", "clear", "inline_ascii", "noop"].map((v) => [v, t("behavior.switch." + v)]), (v) => { s.switchKey[k] = v; changed(); render(); })))),
    card(t("behavior.system.title"), field("keyboardLayout") && row(t("behavior.keyboardLayout"), null, select(s.keyboardLayout, [["last", t("behavior.layout.last")], ["com.apple.keylayout.ABC", t("behavior.layout.ABC")], ["com.apple.keylayout.USExtended", t("behavior.layout.USExtended")], ["com.apple.keylayout.US", t("behavior.layout.US")]], set("keyboardLayout"))),
      field("notifyWhen") && row(t("behavior.notifications"), null, select(s.notifyWhen, ["appropriate", "always", "never"].map((v) => [v, t("behavior.notifications." + v)]), set("notifyWhen"))), toggle("notify", t("behavior.notifications")), toggle("globalAscii", t("own.globalAscii")),
      h("h3", null, t("behavior.quickActions")), dim(t("behavior.quickActions.hint")), h("div.bar", null, ["squirrel", "weasel"].includes(S.env.id) && [btn(t("button.asciiMode"), () => act("ascii", { on: true })), btn(t("button.chineseMode"), () => act("ascii", { on: false }))], btn(t("button.restartSquirrel"), () => act("restart"))))];
}

// ---- apps
const COMMON = { squirrel: [["Terminal", "com.apple.Terminal"], ["iTerm2", "com.googlecode.iterm2"], ["VS Code", "com.microsoft.VSCode"], ["Xcode", "com.apple.dt.Xcode"], ["Spotlight", "com.apple.Spotlight"], ["Final Cut Pro", "com.apple.FinalCut"]], weasel: [["cmd", "cmd.exe"], ["PowerShell", "powershell.exe"], ["Windows Terminal", "windowsterminal.exe"], ["VS Code", "code.exe"], ["Visual Studio", "devenv.exe"], ["Vim", "gvim.exe"]] };
function apps() {
  const a = E.settings.apps, name = { ascii_mode: "asciiMode", no_inline: "noInline", inline: "inline", inline_preedit: "inline", vim_mode: "vimMode" }; let id = "";
  const add = (x) => { x = x.trim(); if (S.env.id === "weasel") x = x.toLowerCase(); if (!x || x.includes("/") || a[x]) return; a[x] = Object.fromEntries(S.env.appOptions.map((o) => [o, o === "ascii_mode"])); changed(); render(); };
  const common = (COMMON[S.env.id] || []).filter(([, x]) => !a[x]);
  return [card(t("appOptions.title"), Object.keys(a).length ? h("table", null, h("tr", null, h("th", null, t("appOptions.header.app")), S.env.appOptions.map((o) => h("th", null, t("appOptions." + name[o]))), h("th")), Object.keys(a).map((x) => h("tr", null, h("td", null, x), S.env.appOptions.map((o) => h("td", null, check(a[x][o], (v) => { a[x][o] = v; changed(); }, { "aria-label": x + " " + o }))), h("td", null, btn(t("generic.remove"), () => { delete a[x]; changed(); render(); }))))) : dim(t("appOptions.empty")),
    h("div.bar", null, text("", (v) => id = v, { placeholder: S.env.id === "weasel" ? "notepad.exe" : "com.example.App", "aria-label": t("appOptions.add") }), btn(t("appOptions.add"), () => add(id))), common.length > 0 && h("div.bar", null, t("appOptions.addCommon"), common.map(([n, x]) => btn(n, () => add(x))))),
    card(t("appOptions.explain.title"), S.env.appOptions.map((o) => h("p", null, h("b", null, t("appOptions." + name[o])), " – ", h("span.dim", null, t("appOptions." + name[o] + ".detail"))))), dim(t("own.builtinApps"))];
}

// ---- Rime Ice
const LUA = { "*corrector": "corrector", "*autocap_filter": "autocap", "*v_filter": "vFilter", "*pin_cand_filter": "pinCand", "*long_word_filter": "longWord", "*reduce_english_filter": "reduceEnglish" };
function ice() {
  const i = E.ice, no = !i.installed, upd = () => { changed(); render(); }, pinyin = S.schemas.filter((x) => x.id === "rime_ice" || x.id.startsWith("double_pinyin")), cur = E.settings.schemas.find((x) => x === "rime_ice" || x.startsWith("double_pinyin"));
  const chk = (k, hint) => row(t("riceice.lexicon." + k), hint && t("riceice.lexicon." + k + ".detail"), check(i[{ meltEng: "meltEng", cnEn: "cnEn", radical: "radical", emojiDict: "emojiDict" }[k]], (v) => { i[k] = v; upd(); }, { disabled: no }));
  return [packages(), no && h("div.banner", null, t("riceice.notInstalled")),
    !no && [card(t("riceice.basic.title"), dim(t("riceice.basic.hint")), i.switches.map((s) => row(has("riceice.switch." + s.name) ? t("riceice.switch." + s.name) : s.name, s.states.join(" / "), select(s.mode, ["remember", "on", "off"].map((m) => [m, t("riceice.mode." + m)]), (v) => { s.mode = v; upd(); }))), dim(t("riceice.saveOptions.note"))),
      card(t("riceice.lexicon.title"), dim(t("riceice.lexicon.hint")), chk("meltEng", 1), chk("cnEn", 1), chk("radical", 1), chk("emojiDict", 1)),
      card(t("riceice.lang.title"), row(t("riceice.opencc"), null, select(i.opencc, ["s2t", "s2hk", "s2tw", "s2twp"].map((x) => [x + ".json", t("riceice.opencc." + x)]), (v) => { i.opencc = v; upd(); })),
        row(t("riceice.pinyin.title"), t("riceice.pinyin.hint"), select(cur || "", pinyin.map((x) => [x.id, x.name]), (v) => { const l = E.settings.schemas; E.settings.schemas = [v, ...l.filter((x) => x !== v)]; if (v === "rime_ice") i.rawCode = false; upd(); })),
        row(t("riceice.pinyin.rawCode"), t(cur && cur !== "rime_ice" ? "riceice.pinyin.rawCode.hint" : "riceice.pinyin.rawCode.unavailable"), check(i.rawCode, (v) => { i.rawCode = v; upd(); }, { disabled: !cur || cur === "rime_ice" }))),
      card(t("riceice.fuzzy.title"), dim(t("riceice.fuzzy.hint")), ["initials", "finals", "syllables"].map((g) => [h("h3", null, t("riceice.fuzzy." + g)), h("div.checks", null, S.fuzzyRules.filter((r) => r.group === g).map((r) => h("label.chk", { title: r.rule }, check(i.fuzzy.includes(r.rule), (v) => { const s = new Set(i.fuzzy); v ? s.add(r.rule) : s.delete(r.rule); i.fuzzy = S.fuzzyRules.map((x) => x.rule).filter((x) => s.has(x)); changed(); }), r.label)))]), h("div.bar", null, btn(t("riceice.fuzzy.clear"), () => { i.fuzzy = []; upd(); }))),
      card(t("riceice.lua.title"), dim(t("riceice.advanced.hint")), Object.entries(LUA).map(([k, n]) => { const need = !i.meltEng && ["*autocap_filter", "*reduce_english_filter"].includes(k); return row(t("riceice.lua." + n), need && t("riceice.lua.needEnglish"), check(i.lua[k], (v) => { i.lua[k] = v; changed(); }, { disabled: need })); })),
      card(t("riceice.maintenance.title"), h("div.bar", null, btn(t("riceice.raw.title"), () => editFile("rime_ice.custom.yaml")), btn(t("riceice.emergencyReset"), async () => { if (await ask(t("alert.iceEmergencyResetTitle"), t("alert.iceEmergencyResetMessage"), t("alert.iceEmergencyReset"))) doing(async () => { await call("reset/ice"); await load(); await call("deploy"); await watch(t("status.reset")); }); }, "danger")))]];
}
function packages() {
  const l = lazy("packages", "packages"), upd = cache.updates;
  return card(t("package.title"), !l ? "…" : (l.packages || []).map((p) => h("div.item", null, h("div.grow", null, h("b", null, lang === "en" ? p.name_en : p.name), " ", h("span.tag", null, t(p.installed ? p.byPanel ? "package.status.installed" : "package.status.external" : "package.status.notInstalled")), " ", upd?.[p.id] && h("span.tag", null, t({ latest: "package.status.upToDate", update: "package.status.updateAvailable", failed: "about.update.failed" }[upd[p.id]])), h("div.dim", null, lang === "en" ? p.description_en : p.description), h("a", { href: p.homepage, target: "_blank", rel: "noreferrer" }, t("package.button.homepage"))),
    btn(t(!p.installed ? "package.button.install" : p.byPanel ? "package.button.update" : "package.button.manage"), () => doing(async () => { await call("package/install", { id: p.id }); await watch(t("own.installed")); }), "", { disabled: busy }), p.byPanel && btn(t("package.button.uninstall"), async () => { if (await ask(t("package.button.uninstall"), lang === "en" ? p.name_en : p.name, t("package.button.uninstall"))) doing(async () => { await call("package/remove", { id: p.id }); await watch(t("package.log.removed")); }); }, "danger", { disabled: busy }))),
    h("div.bar", null, btn(t("package.button.checkAll"), () => doing(async () => { say(t("package.status.checking")); cache.updates = await call("packages/check"); say(""); render(); }))));
}

// ---- correction
function correction() {
  const c = E.ice.correction, no = !E.ice.installed, upd = () => changed();
  return [h("section", null, h("h2", null, t("correction.intro.title")), h("p", { style: { whiteSpace: "pre-line" } }, t("correction.intro"))), no && h("div.banner", null, t("riceice.notInstalled")),
    card(t("correction.control.title"), row(t("correction.control.enable"), t("correction.control.enable.desc"), check(c.on, (v) => { c.on = v; upd(); }, { disabled: no })), S.env.id !== "squirrel" && dim(t("own.needLua")), row(t("correction.position.title"), t("correction.position.desc"), select(c.position, [["top", t("correction.position.top")], ["afterFirst", t("correction.position.afterFirst")]], (v) => { c.position = v; upd(); }, { disabled: no })), row(t("correction.count.title"), t("correction.count.desc"), select(String(c.count), ["1", "2", "3"].map((x) => [x, x]), (v) => { c.count = +v; upd(); }, { disabled: no }))),
    card(t("correction.dict.title"), dim(t("correction.dict.desc")), h("div.bar", null, btn(t("correction.dict.export"), () => doing(async () => save("correction_pinyin.txt", (await call("correction/export")).text))), btn(t("correction.dict.import"), () => doing(async () => { const x = await pick(".txt"); if (x !== null) await act("correction/import", { text: x }, t("correction.dict.import.done"), true); })), btn(t("correction.dict.restore"), () => act("correction/restore", {}, t("correction.dict.restore.done"), true))))];
}

// ---- dictionaries and punctuation
function punct(k, title) {
  const m = E.settings[k], plain = (v) => Array.isArray(v) && v.every((x) => typeof x === "string") || typeof v === "string"; let key = "", val = "";
  const parse = (s) => { const l = s.split(/\s+/).filter(Boolean); return l.length > 1 ? l : l[0] || ""; };
  return h("div", null, h("h3", null, title), Object.keys(m).map((c) => h("div.item", null, h("code", { style: { minWidth: "2em" } }, c), h("span.grow", null, plain(m[c]) ? text([m[c]].flat().join("  "), (v) => { m[c] = parse(v); changed(); }, { "aria-label": c }) : h("code", null, JSON.stringify(m[c]))), btn(t("generic.remove"), () => { delete m[c]; changed(); render(); }))),
    h("div.bar", null, text("", (v) => key = v, { size: 3, maxLength: 1, placeholder: t("punctuation.keyPlaceholder"), "aria-label": t("punctuation.keyPlaceholder") }), text("", (v) => val = v, { placeholder: t("own.symbols"), "aria-label": t("own.symbols") }), btn(t("punctuation.add"), () => { const v = parse(val); if (/^[\x21-\x7e]$/.test(key) && v.length) { m[key] = v; changed(); render(); } })));
}
function dicts() {
  const d = lazy("dicts", "dicts"), kb = (n) => n < 0 ? "–" : (n / 1024).toFixed(1) + " KB";
  const group = (kind, title, hint) => { const l = (d?.files || []).filter((f) => f.kind === kind); return l.length > 0 && [h("h3", null, t(title)), dim(t(hint)), l.map((f) => h("div.item", null, h("span.grow", null, f.name), h("span.dim", null, kb(f.size)), btn(t("dictionary.edit"), () => editDict(f.name))))]; };
  return [card(t("dictionary.files.title"), dim(t("dictionary.files.hint")), d ? [group("phrases", "dictionary.files.phrase.title", "dictionary.files.phrase.hint"), group("dict", "dictionary.files.dict.title", "dictionary.files.dict.hint")] : "…"),
    card(t("punctuation.title"), dim(t("own.punctHint")), punct("fullShape", t("punctuation.fullShape")), punct("halfShape", t("punctuation.halfShape"))),
    card(t("dictionary.learning.title"), dim(t("dictionary.learning.hint")), d?.learned?.length ? d.learned.map((u) => h("div.item", null, h("span.grow", null, u.name), h("span.dim", null, kb(u.size), " · ", new Date(u.time * 1000).toLocaleString(lang)), btn(t("own.forget"), async () => { if (await ask(t("own.forget"), t("own.forget.ask", u.name), t("schema.delete.confirm.ok"))) act("dict/forget", { name: u.name }, t("schema.deleted.ok", u.name), true); }, "danger"))) : dim(t("dictionary.empty")))];
}
async function editDict(name) {
  const r = await doing(() => call("dict/load", { name })); if (!r) return;
  let rows = r.rows, find = "", shown = 300, mod = false; const phrases = name.startsWith("custom_phrase"), list = h("div.scroll"), count = h("span.dim");
  const draw = () => { const l = rows.filter((x) => x.c === undefined && (!find || x.w.includes(find) || x.k.includes(find))); count.textContent = t("dictionary.editor.count", l.length);
    list.replaceChildren(h("table", null, h("tr", null, ["word", "code", "weight"].map((c) => h("th", null, t("dictionary.editor." + c))), h("th")), l.slice(0, shown).map((x) => h("tr", null, ["w", "k", "n"].map((c, i) => h("td", i === 2 ? { style: { width: "90px" } } : null, text(x[c], (v) => { x[c] = v; mod = true; }, { "aria-label": x.w }))), h("td", null, btn("✕", () => { rows = rows.filter((y) => y !== x); mod = true; draw(); }, "icon", { "aria-label": t("generic.remove") + " " + x.w }))))), l.length > shown ? btn("…", () => { shown += 1000; draw(); }) : ""); };
  const w = h("input", { type: "text", placeholder: t("dictionary.editor.addWord"), "aria-label": t("dictionary.editor.addWord"), onkeydown: (e) => { if (e.key === "Enter" && !e.isComposing) add(); } });
  const add = () => doing(async () => { const v = w.value.trim(); if (!v) return; let k = (await call("pinyin", { word: v })).pinyin; if (phrases) k = k.replaceAll(" ", ""); rows.push({ w: v, k, n: "" }); mod = true; w.value = ""; find = ""; shown = Math.max(shown, rows.length); draw(); list.scrollTop = list.scrollHeight; });
  draw();
  const d = dialog(name, h("div", null, dim(t("dictionary.editor.legend")), h("div.bar", null, w, btn(t("dictionary.editor.add"), add), h("span.grow"), count, h("input", { type: "search", placeholder: t("dictionary.editor.search"), "aria-label": t("dictionary.editor.search"), oninput: (e) => { find = e.target.value; draw(); } })), list), (close) => [btn(t("dictionary.editor.cancel"), () => leave(close)), btn(t("dictionary.editor.save"), () => doing(async () => { await call("dict/save", { name, rows }); mod = false; close(); cache = {}; await call("deploy"); await watch(t("dictionary.editor.saved")); }), "main")]);
  const leave = async (close) => { if (!mod || await ask(t("dictionary.editor.discardConfirm"), name, t("dictionary.editor.discard"))) close(); };
  d.addEventListener("cancel", (e) => { if (mod) { e.preventDefault(); leave(() => d.close()); } });
}

// ---- backups and sync
function backups() {
  const b = lazy("backups", "backups"), s = lazy("sync", "sync/info"), ed = cache.syncEdit ||= s && { id: s.id || "", dir: s.dir || "" };
  const refresh = (msg) => { cache = {}; say(msg); render(); }; let label = "";
  const canSync = S.env.id !== "ibus" && !S.env.custom;
  return [card(t("backupSync.backup.title"), dim(t("own.backupHint")), h("div.bar", null, text("", (v) => label = v, { placeholder: t("own.backupLabel"), "aria-label": t("own.backupLabel") }), btn(t("backupSync.backup.create"), () => doing(async () => { const r = await call("backup/make", { label: label.trim() || "manual" }); refresh(t("backupSync.backup.created", r.name)); }))),
      b?.backups?.length ? h("div.scroll", null, b.backups.map((x) => h("div.item", null, h("div.grow", null, h("b", null, x.label || t("backup.label.auto")), h("div.dim", null, x.name, " · ", x.files, " · ", (x.size / 1024).toFixed(0), " KB")), btn(t("backupSync.backup.compare"), () => compare(x.name)), btn(t("backupSync.backup.restore"), async () => { if (await ask(t("backupSync.restore.confirmTitle"), t("own.restoreAsk"), t("backupSync.restore.button"))) doing(async () => { await call("backup/restore", { name: x.name }); await load(); await call("deploy"); await watch(t("backupSync.backup.restored")); }); }), btn(t("backupSync.backup.delete"), async () => { if (await ask(t("backupSync.delete.confirmTitle"), t("backupSync.delete.confirmMessage"), t("backupSync.delete.button"))) doing(async () => { await call("backup/delete", { name: x.name }); refresh(""); }); }, "danger")))) : dim(b ? t("backupSync.backup.empty") : "…")),
    s && ed && card(t("backupSync.sync.title"), row(t("backupSync.sync.id"), t("backupSync.sync.id.hint"), text(ed.id, (v) => ed.id = v, { placeholder: t("backupSync.sync.idPlaceholder"), size: 28 })), row(t("backupSync.sync.dir"), t("backupSync.sync.dir.hint"), text(ed.dir, (v) => ed.dir = v, { placeholder: s.effective, size: 40 })),
      h("div.bar", null, s.suggestion && btn(t("backupSync.icloud.use"), () => { ed.dir = s.suggestion; ed.id ||= "device-" + Array.from(crypto.getRandomValues(new Uint8Array(4)), (x) => x.toString(16).padStart(2, "0")).join("").toUpperCase(); say(t("backupSync.icloud.filled")); render(); }), btn(t("backupSync.saveAndDeploy"), () => doing(async () => { await call("sync/set", ed); cache = {}; await call("deploy"); await watch(t("backupSync.message.saved")); })), canSync ? btn(t("backupSync.syncNow"), () => act("sync/run", {}, t("backupSync.message.syncStarted"))) : dim(t("own.noSync"))),
      h("h3", null, t("backupSync.device.title")), s.devices?.length ? s.devices.map((x) => h("div.item", null, h("span.grow", null, x.name), h("span.dim", null, new Date(x.time * 1000).toLocaleString(lang)))) : dim(t("backupSync.device.empty")))];
}
async function compare(name) {
  const r = await doing(() => call("backup/files", { name })); if (!r?.files.length) return;
  const out = h("div"), show = async (file) => { const x = await doing(() => call("backup/diff", { name, file })); if (!x) return; const n = x.rows.filter((y) => y[0] !== "=").length;
    out.replaceChildren(h("p", null, n ? t("backupSync.compare.differences", n) : t("backupSync.compare.identical"), " ", n > 0 && btn(t("own.restoreFile"), () => doing(async () => { await call("backup/restore", { name, files: [file] }); await load(); d.close(); await call("deploy"); await watch(t("backupSync.backup.restored")); })) || ""), h("div.diff", null, h("div.l.dim", null, t("backupSync.compare.backup")), h("div.dim", null, t("backupSync.compare.current")), x.rows.map(([k, , , a, b]) => [h("div.l" + (k === "-" ? ".del" : ""), null, a), h("div" + (k === "+" ? ".add" : ""), null, b)]))); };
  const d = dialog(t("backupSync.compare.title"), h("div", null, h("div.bar", null, t("backupSync.compare.file"), select(r.files[0], r.files.map((f) => [f, f]), show)), out), (close) => btn(t("common.close"), close));
  show(r.files[0]);
}

// ---- maintenance
function maintenance() {
  const d = lastDeploy, acts = (title, sub, button, fn, danger) => row(t(title), t(sub), btn(t(button), fn, danger ? "danger" : "", { disabled: busy }));
  return [card(t("diagnose.title"), dim(t("diagnose.hint")), h("div.bar", null, btn(t("diagnose.button.run"), () => doing(async () => { await call("deploy"); await watch(); }), "main", { disabled: busy || !S.env.canDeploy }), !S.env.canDeploy && h("span.dim", null, t("own.cannotDeploy"))),
      d && !d.skipped && [d.issues?.length ? d.issues.map((x) => h("div.item", null, h("div.grow", null, h("b", null, x.file), " ", t("diagnose.lineCol", x.line, x.column), h("div.bad", null, x.message)), x.file.endsWith(".custom.yaml") && btn(t("own.editFile"), () => editFile(x.file, x.line)))) : S.env.id !== "squirrel" && h("p.good", null, t("diagnose.clean")), d.failed?.length > 0 && h("p.bad", null, t("deploy.logMissing", d.failed.join(", "))), h("h3", null, t("diagnose.rawLog")), h("pre", null, d.log || t("diagnose.logEmpty"))]),
    card(t("own.files"), dim(t("own.files.hint")), (lazy("files", "files")?.files || []).map((f) => h("div.item", null, h("span.grow", null, f.file, f.error && h("div.bad", null, errText(f.error))), f.badSpaces > 0 && h("span.tag", null, t("about.fixWhitespace.title")), btn(t("dictionary.edit"), () => editFile(f.file))))),
    card(t("maintenance.fix.title"), acts("about.reload.title", "about.reload.subtitle", "about.reload.button", () => doing(async () => { await load(); say(t("footer.reloaded")); render(); })), acts("about.fixWhitespace.title", "about.fixWhitespace.subtitle", "about.fixWhitespace.button", () => doing(async () => { const r = await call("fix-spaces"); await load(); say(t(r.count ? "status.whitespaceFixed" : "status.whitespaceNone")); render(); })),
      acts("about.reset.title", "about.reset.subtitle", "about.reset.button", async () => { if (await ask(t("alert.resetTitle"), t("alert.resetMessage"), t("alert.reset"))) doing(async () => { await call("reset/managed"); await load(); await call("deploy"); await watch(t("status.reset")); }); }, 1),
      acts("about.squirrelReset.title", "about.squirrelReset.subtitle", "about.squirrelReset.button", async () => { if (await ask(t("alert.squirrelResetTitle"), t("alert.squirrelResetMessage"), t("alert.squirrelReset"))) doing(async () => { await call("reset/all"); await load(); await call("deploy"); await watch(t("status.squirrelReset")); }); }, 1), row(t("menu.openUserDir"), S.env.user, btn(t("generic.open"), () => act("open"))))];
}
async function editFile(file, line) {
  const r = await doing(() => call("files")); if (!r) return;
  const a = h("textarea", { spellcheck: false, value: r.files.find((f) => f.file === file)?.text || "patch:\n", "aria-label": file }), e = h("p.bad");
  dialog(file, h("div", null, dim(t("riceice.raw.hint")), a, e), (close) => [btn(t("common.close"), close), btn(t("riceice.raw.apply"), async () => { try { await call("file/write", { file, text: a.value }); } catch (x) { e.textContent = errText(x); return; } close(); await doing(async () => { await load(); await call("deploy"); await watch(t("riceice.raw.applied")); }); }, "main")]);
  if (line) { const at = a.value.split("\n").slice(0, line - 1).join("\n").length + 1; a.focus(); a.setSelectionRange(at, at); }
}

// ---- about
function about() {
  const v = cache.releases, link = (k, u) => h("a", { href: u, target: "_blank", rel: "noreferrer", style: { marginRight: "14px" } }, t(k));
  return [card(t("app.name") + " " + version, h("p", null, t("own.about")), h("p.dim", null, t("about.disclaimer")), h("p.dim", null, t("about.license")), h("p", null, link("own.original", "https://github.com/wolfprince12/squirrel-Panel"), link("about.link.rime", "https://rime.im"), link("about.link.squirrel", "https://github.com/rime/squirrel"))),
    card(t("about.header.status"), row(S.env.name, null, h("span", null, S.env.installed ? S.env.version ? "v" + S.env.version : t("own.present") : t("about.squirrel.notInstalled"))), row(t("about.userDir"), null, h("code", null, S.env.user)), S.env.shared && row(t("own.shared"), null, h("code", null, S.env.shared))),
    card(t("about.header.update"), h("div.bar", null, btn(t("about.update.check"), () => doing(async () => { say(t("about.update.checking")); cache.releases = await call("releases"); say(""); render(); }))), v && Object.entries(v).map(([k, x]) => row(k === "upstream" ? t("own.original") : S.env.name, null, x.version ? h("span", null, t("about.update.latest", x.version), " ", h("a", { href: x.url, target: "_blank", rel: "noreferrer" }, t("about.update.download"))) : t("about.update.failed")))),
    card(null, h("div.bar", null, btn(t("own.quit"), async () => { if (dirty() && !await ask(t("own.quit"), t("dictionary.editor.discardConfirm"), t("own.quit"))) return; if (await doing(() => call("quit"))) ended("own.ended"); })))];
}

// ---- start
async function words(l) { lang = LANGS[l] ? l : "en"; localStorage.lang = lang; T = await (await fetch(`/i18n/${lang}.json`)).json(); document.title = t("app.name"); }
function ended(k) { S = null; $("nav").replaceChildren(); $("foot").replaceChildren(); $("main").replaceChildren(h("h1", null, t("app.name")), h("p", null, t(k))); }
(async () => {
  const n = navigator.language || "en";
  await words(localStorage.lang || (/^zh.*(hant|tw|hk|mo)/i.test(n) ? "zh-Hant" : /^zh/i.test(n) ? "zh-Hans" : "en"));
  const code = location.hash.slice(1); history.replaceState(null, "", "/");
  if (code) try { const r = await call("session", { code }); sessionStorage.token = r.token; sessionStorage.version = r.version; } catch { }
  token = sessionStorage.token || ""; version = sessionStorage.version || ""; front = sessionStorage.front || "";
  try { await load(); } catch (e) { return ended(e === "error.session" ? "error.session" : "error.gone"); }
  render();
  let missed = 0;
  setInterval(async () => { if (!S) return; try { await call("ping"); missed = 0; } catch { if (++missed === 3) ended("error.gone"); } }, 20000);
  addEventListener("beforeunload", (e) => { if (dirty()) e.preventDefault(); });
})();
