import test from "node:test";
import assert from "node:assert/strict";

test("WebUI update checks, stages in background and applies without fetching again", async () => {
  const store = new Map();
  let staged = "", applied = false, reloaded = false, polls = 0;
  globalThis.location = {
    protocol: "http:",
    hostname: "127.0.0.1",
    reload() { reloaded = true; },
  };
  globalThis.window = {
    addEventListener() {},
    removeEventListener() {},
    setInterval() { return 1; },
  };
  globalThis.document = {
    visibilityState: "visible",
    querySelector() { return { content: "261204" }; },
    createElement() { return { style: {}, content: {}, setAttribute() {}, appendChild() {} }; },
  };
  globalThis.localStorage = {
    getItem(key) { return store.get(key) ?? null; },
    setItem(key, value) { store.set(key, String(value)); },
  };
  globalThis.sessionStorage = {
    getItem(key) { return store.get(key) ?? null; },
    setItem(key, value) { store.set(key, String(value)); },
  };
  globalThis.confirm = () => true;
  globalThis.fetch = async (url, options = {}) => {
    if (String(url).startsWith("https://api.github.com/")) {
      return Response.json([{
        tag_name: "firmware-main-261205", draft: false, prerelease: false,
        published_at: "2026-12-23T00:00:00Z",
        assets: [{ name: "manifest.json", size: 100, digest: "sha256:ok" }],
      }]);
    }
    const request = JSON.parse(String(options.body));
    assert.equal(request.op, "webUpdate");
    if (request.action === "prepare") return Response.json({ done: false });
    if (request.action === "poll") {
      if (++polls < 2) return Response.json({ done: false });
      staged = request.version;
      return Response.json({ done: true, staged: true });
    }
    if (request.action === "apply") {
      if (staged !== request.version) return Response.json({ error: "没有已校验的更新" }, { status: 400 });
      staged = "";
      applied = true;
      return Response.json({ done: true });
    }
    throw Error("unexpected bridge action " + request.action);
  };
  const update = await import("../src/webUpdate.ts");
  try {
    await update.checkUpdate();
    assert.equal(update.latest.value, "firmware-main-261205");
    assert.equal(update.available.value, true);
    assert.equal(update.ready.value, true);
    assert.equal(update.working.value, false);
    assert.match(update.note.value, /已下载并通过校验/);
    await update.install();
    assert.equal(applied, true);
    assert.equal(reloaded, true);
    assert.equal(polls, 2);
    const fetchBefore = globalThis.fetch;
    let tag = "firmware-pre-261206";
    globalThis.fetch = async (url, opts) => String(url).startsWith("https://api.github.com/")
      ? Response.json([{tag_name:tag,draft:false,prerelease:tag.startsWith("firmware-pre-"),
          assets:[{name:"manifest.json",digest:"sha256:ok"}]}])
      : fetchBefore(url,opts);
    update.channel.value = "pre";
    await update.checkUpdate(true);
    assert.equal(update.ready.value,true);
    assert.equal(update.latest.value,tag);
    tag = "firmware-main-261204";
    update.channel.value = "main";
    await update.checkUpdate(true);
    assert.equal(update.ready.value,false);
    assert.equal(update.available.value,false);
    assert.equal(update.latest.value,tag);
    tag = "firmware-main-261207";
    const list = globalThis.fetch;
    globalThis.fetch = async (url,opts) => String(url).startsWith("https://api.github.com/")
      ? list(url,opts) : Response.json({error:"需要更新桌面程序，请打开「检查所有更新」。"},{status:400});
    await update.checkUpdate(true);
    assert.equal(update.desktopRequired.value,true);
    assert.equal(update.ready.value,false);
    assert.match(update.note.value,/检查所有更新/);
    globalThis.fetch = fetchBefore;
  } finally {
    delete globalThis.window;
    delete globalThis.document;
  }
});
