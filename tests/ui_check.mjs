// The page in a real browser: ui_check.mjs PROGRAM [OUT] [FRONTEND] [USERDIR]
// Opens every page in every language, changes settings by clicking, and looks at the files.
import { spawn } from "node:child_process";
import { mkdtempSync, readFileSync, writeFileSync, mkdirSync, cpSync, existsSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
const [prog, out, front = "squirrel", given] = process.argv.slice(2), tmp = mkdtempSync(join(tmpdir(), "sp-ui-")), user = given || join(tmp, "Rime");
if (!given) { mkdirSync(user); for (const f of ["default.yaml", "rime_ice.schema.yaml"]) cpSync(new URL("ice/" + f, import.meta.url), join(user, f)); }
let bad = 0, n = 0; const ok = (c, what) => { n++; if (!c) { bad++; console.log("FAIL", what); } };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms)), kids = [];
const start = (cmd, args, re) => new Promise((res, rej) => { const p = spawn(cmd, args, { stdio: ["ignore", "pipe", "pipe"] }); kids.push(p); let s = ""; const on = (d) => { s += d; const m = re.exec(s); if (m) res(m[1]); }; p.stdout.on("data", on); p.stderr.on("data", on); p.on("exit", () => rej(new Error(cmd + " ended: " + s))); setTimeout(() => rej(new Error("no answer: " + s)), 20000).unref(); });
const chrome = process.env.CHROME || ["/usr/bin/google-chrome", "/usr/bin/chromium", "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"].find(existsSync);
try {
  const url = await start("sh", [prog, "--no-browser", "--frontend", front, "--user-dir", user, ...(process.env.SHARED ? ["--shared-dir", process.env.SHARED] : []), ...(process.env.DEPLOY ? [] : ["--no-deploy"])], /(http:\/\/127\S+)/);
  const ws = await start(chrome, ["--headless=new", "--no-first-run", "--remote-debugging-port=0", "--user-data-dir=" + join(tmp, "chrome"), "--window-size=1200,900", "about:blank"], /listening on (ws:\S+)/);
  const s = new WebSocket(ws); await new Promise((r) => s.onopen = r);
  let id = 0, sid; const wait = {}, errors = [];
  s.onmessage = (m) => { const d = JSON.parse(m.data); if (d.id) { wait[d.id](d); return; } if (d.method === "Runtime.exceptionThrown") errors.push(d.params.exceptionDetails.exception?.description || d.params.exceptionDetails.text); if (d.method === "Log.entryAdded" && d.params.entry.level === "error") errors.push(d.params.entry.text + " " + (d.params.entry.url || "")); };
  const cdp = (method, params = {}) => new Promise((r) => { wait[++id] = (d) => { if (d.error) console.log(method, d.error.message); r(d.result); }; s.send(JSON.stringify({ id, method, params, sessionId: sid })); });
  const { targetId } = await cdp("Target.createTarget", { url: "about:blank" }); sid = (await cdp("Target.attachToTarget", { targetId, flatten: true })).sessionId;
  await cdp("Runtime.enable"); await cdp("Log.enable"); await cdp("Page.enable");
  const js = async (e) => { const r = await cdp("Runtime.evaluate", { expression: e, awaitPromise: true, returnByValue: true, userGesture: true }); if (r.exceptionDetails) errors.push(e.slice(0, 80) + ": " + (r.exceptionDetails.exception?.description || r.exceptionDetails.text)); return r.result.value; };
  const until = async (e, what) => { for (let i = 0; i < 400; i++) { if (await js(e)) return true; await sleep(50); } ok(false, "waited for " + (what || e)); };
  const shot = async (name) => { if (out) { mkdirSync(out, { recursive: true }); writeFileSync(join(out, name + ".png"), Buffer.from((await cdp("Page.captureScreenshot")).data, "base64")); } };
  const file = (f) => existsSync(join(user, f)) ? readFileSync(join(user, f), "utf8") : "";
  const click = (sel, txt) => js(`(() => { const b = [...document.querySelectorAll(${JSON.stringify(sel)})].filter((x) => !${JSON.stringify(txt ?? "")} || x.textContent.includes(${JSON.stringify(txt ?? "")})).at(-1); if (!b) throw new Error("nothing to click: " + ${JSON.stringify(sel + " " + txt)}); b.click(); return true; })()`);
  await cdp("Page.navigate", { url }); await until("typeof S !== 'undefined' && !!S && !!document.querySelector('nav button')", "the page");
  ok(await js("location.hash") === "", "the code stays in the address");
  for (const l of ["en", "zh-Hans", "zh-Hant"]) {
    await js(`words(${JSON.stringify(l)}).then(render)`);
    for (const p of await js("Object.keys(PAGES)")) {
      await js(`page = ${JSON.stringify(p)}; render()`); await until("!document.querySelector('main').textContent.includes('…') || true"); await sleep(60);
      const raw = await js("[...document.querySelectorAll('main *, nav *, footer *')].filter((e) => !e.children.length && /^(own|nav|error|status|behavior|riceice|appearance|schema|generic|about|package|correction)\\.[a-zA-Z_.]+$/.test(e.textContent)).map((e) => e.textContent).join()");
      ok(!raw, `${l} ${p}: no words for ${raw}`); ok(!await js("/\\{\\d\\}|undefined|\\[object/.test(document.querySelector('main').textContent)"), `${l} ${p}: odd text`);
      await shot(`${l}-${p}`);
    }
  }
  if (!given) {
    await js("words('en').then(() => { page = 'behavior'; render(); })");
    await js("(() => { const i = document.querySelector('main input[type=number]'); i.value = 8; i.dispatchEvent(new Event('input')); })()");
    ok(await js("dirty()"), "a change is noticed"); await click("footer button", "Apply"); await until("!busy && !dirty()", "apply");
    ok(/menu\/page_size: 8\n/.test(file("default.custom.yaml")), "page size written: " + file("default.custom.yaml"));
    await click("nav button", "Appearance"); await click(".scheme", ""); await js("(() => { const i = document.querySelector('[data-size=fontPoint]'); i.value = 20; i.dispatchEvent(new Event('input')); })()");
    ok(await js("E.settings.labelFontPoint") === 20, "label size follows"); await click("footer button", "View YAML"); await until("!!document.querySelector('dialog pre')"); ok(await js("document.querySelector('dialog pre').textContent.includes('style/font_point: 20')"), "preview"); await shot("yaml"); await click("dialog button", "Close");
    await click("footer button", "Apply"); await until("!busy && !dirty()"); ok(/style\/font_point: 20\n/.test(file(front + ".custom.yaml")) && (front !== "squirrel" || !/label_font_point/.test(file(front + ".custom.yaml"))), file(front + ".custom.yaml"));
    await click("main button", "Edit Custom Scheme"); await js("(() => { const i = document.querySelectorAll('dialog input[type=text]'); i[0].value = 'Test one'; i[0].dispatchEvent(new Event('input')); })()"); await click("dialog .colors input[type=checkbox]"); await shot("scheme"); await click("dialog button", "Use This"); await until("!document.querySelector('dialog')"); await click("footer button", "Apply"); await until("!busy && !dirty()"); ok(/color_scheme: user_test-one\n/.test(file(front + ".custom.yaml")), "own scheme: " + file(front + ".custom.yaml"));
    // an edit made while a save, or the reload after it, is on its way is neither lost nor taken for saved
    await js("words('en').then(() => { window.fetch0 = window.fetch; window.fetch = async (...a) => { const r = await fetch0(...a); if (/state|apply/.test(a[0])) await new Promise((r) => setTimeout(r, 300)); return r; }; })");
    for (const [when, go, size] of [["the reload", "call('deploy').then(() => { watch(); })", 6], ["the save", "(() => { E.settings.pageSize = 4; apply(); })()", 9]]) {
      await js(go); await sleep(when === "the save" ? 100 : 250); await js(`E.settings.pageSize = ${size}; render()`); await sleep(900); await until("!busy"); ok(await js(`E.settings.pageSize === ${size} && dirty()`), `an edit during ${when} is lost`);
    }
    await click("footer button", "Apply"); await sleep(400); await until("!busy && !dirty()"); ok(/page_size: 9\n/.test(file("default.custom.yaml")), "the edit is saved afterwards"); await js("window.fetch = fetch0; 0");
    await click("nav button", "Dictionary"); await until("!!cache.dicts"); await click("main button", "Edit"); await until("!!document.querySelector('dialog')"); await js("(() => { document.querySelector('dialog input').value = '银行'; })()"); await click("dialog button", "Add"); await until("document.querySelectorAll('dialog table input').length === 3"); await shot("dict"); await click("dialog button", "Save"); await until("!busy && !document.querySelector('dialog')"); ok(/银行\tyinhang\n/.test(file("custom_phrase.txt")), file("custom_phrase.txt"));
    await js("(() => { const i = document.querySelector('main input[placeholder=Key]'), v = document.querySelector('main input[placeholder^=Symbols]'); i.value = '/'; i.dispatchEvent(new Event('input')); v.value = '、 /'; v.dispatchEvent(new Event('input')); [...document.querySelectorAll('main button')].find((b) => b.textContent === 'Add Mapping').click(); })()"); ok(await js("JSON.stringify(E.settings.fullShape)") === '{"/":["、","/"]}', "punctuation");
    await js("E = { settings: copy(S.settings), ice: copy(S.ice) }; render()");
    await click("nav button", "Schemas"); await click("main button", "Click to record"); await cdp("Input.dispatchKeyEvent", { type: "keyDown", code: "F4", key: "F4", windowsVirtualKeyCode: 115 }); ok(await js("E.settings.hotkeys.join()") === "F4", "hotkey F4: " + await js("E.settings.hotkeys.join()"));
    await click("main button", "Click to record"); await cdp("Input.dispatchKeyEvent", { type: "keyDown", code: "Backquote", key: "`", modifiers: 2, windowsVirtualKeyCode: 192 }); ok(await js("E.settings.hotkeys.join()") === "F4,Control+grave", "hotkey: " + await js("E.settings.hotkeys.join()"));
    await js("E = { settings: copy(S.settings), ice: copy(S.ice) }; render()"); await click("nav button", "Backup"); await until("!!cache.backups?.backups?.length"); await click("main button", "Compare"); await until("!!document.querySelector('.diff')"); await shot("diff"); await click("dialog button", "Close");
    await click("nav button", "Correction"); await js("document.querySelector('main input[type=checkbox]').click()"); await click("footer button", "Apply"); await until("!busy && !dirty()"); ok(/amethyst_corrector/.test(file("rime_ice.custom.yaml")), "correction");
    await js("document.querySelectorAll('dialog').forEach((d) => d.close())"); await click("nav button", "Maintenance"); await click("main button.danger", "Reset "); await until("!!document.querySelector('dialog')"); await shot("ask"); await click("dialog button", "Reset"); await until("!busy && !document.querySelector('dialog')"); for (let i = 0; i < 200 && (file("default.custom.yaml") || file("rime_ice.custom.yaml")); i++) await sleep(50); await until("!busy"); ok(!file("default.custom.yaml") && !file("rime_ice.custom.yaml"), "reset");
    await cdp("Page.reload"); await sleep(300); await until("typeof S !== 'undefined' && !!S"); ok(true); await cdp("Emulation.setEmulatedMedia", { features: [{ name: "prefers-color-scheme", value: "dark" }] }); await shot("dark"); await cdp("Emulation.setDeviceMetricsOverride", { width: 420, height: 800, deviceScaleFactor: 1, mobile: true }); await shot("narrow"); ok(await js("document.documentElement.scrollWidth <= 420"), "fits a narrow window");
    // the address worked once; without the token nothing answers
    ok((await fetch(new URL("/api/state", url), { method: "POST", body: "{}" })).status === 403, "no token"); ok((await fetch(new URL("/api/session", url), { method: "POST", body: JSON.stringify({ code: new URL(url).hash.slice(1) }) })).status === 403, "code used twice");
    await js("call('quit')"); await until("call('ping').then(() => false, () => true)", "the end"); errors.splice(0, errors.length, ...errors.filter((e) => !/CONNECTION_REFUSED/.test(e)));
  }
  ok(!errors.length, "errors in the page:\n" + errors.join("\n"));
} catch (e) { ok(false, e.stack); }
for (const k of kids) k.removeAllListeners("exit"), k.kill();
await sleep(300); rmSync(tmp, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 });
console.log(`${n - bad} page checks passed, ${bad} failed`); process.exit(bad ? 1 : 0);
