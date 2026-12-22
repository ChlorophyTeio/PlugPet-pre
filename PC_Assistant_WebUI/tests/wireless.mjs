import test from "node:test";
import assert from "node:assert/strict";
import { randomBytes, createDecipheriv, createCipheriv } from "node:crypto";
globalThis.location = new URL("http://127.0.0.1");
globalThis.window = new EventTarget();
const { wirelessPort } = await import("../src/bridge.ts");
test("wireless protocol: pairing, commands, delayed replies, disconnect", async (t) => {
  const key = randomBytes(32);
  const storage = new Map();
  globalThis.localStorage = {
    getItem: (k) => storage.get(k),
    setItem: (k, v) => storage.set(k, v),
  };
  let challenge,
    pending = "",
    calls = 0;
  t.mock.method(globalThis, "fetch", async (url, opt) => {
    assert.equal(url, "http://192.168.1.2/rpc");
    if (!opt.method) {
      challenge = randomBytes(16);
      return new Response(challenge);
    }
    const data = Buffer.from(await opt.body.arrayBuffer());
    const iv = data.subarray(0, 12);
    const dec = createDecipheriv("aes-256-gcm", key, iv);
    dec.setAAD(challenge);
    dec.setAuthTag(data.subarray(-16));
    challenge = null;
    let line;
    try {
      line = Buffer.concat([
        dec.update(data.subarray(12, -16)),
        dec.final(),
      ]).toString();
    } catch {
      return new Response("", { status: 403 });
    }
    calls++;
    const nonce = randomBytes(12);
    const enc = createCipheriv("aes-256-gcm", key, nonce);
    enc.setAAD(iv);
    const response = Buffer.concat([
      nonce,
      enc.update(pending),
      enc.final(),
      enc.getAuthTag(),
    ]);
    pending = line === "cn:esp" ? "bk:esp\n" : "";
    return new Response(response);
  });
  const open = () => wirelessPort("192.168.1.2");
  await assert.rejects(open, /USB/);
  storage.set("plugpet.ota.key", "00".repeat(32));
  await assert.rejects(open, /配对失效/);
  storage.set("plugpet.ota.key", key.toString("hex"));
  const port = await open();
  const reader = port.readable.getReader();
  const write = (line) =>
    port.writable.getWriter().write(new TextEncoder().encode(line + "\n"));
  await assert.rejects(write("net:pair,abc"), /USB/);
  await assert.rejects(write("a\nb"), /511/);
  await write("cn:esp");
  assert.equal(
    new TextDecoder().decode((await reader.read()).value),
    "bk:esp\n",
  );
  await reader.cancel();
  assert.equal((await reader.read()).done, true);
  assert.equal(calls, 3);
});

test("retry handshake once but never resend a lost command", async t => {
  globalThis.localStorage = { getItem: () => "11".repeat(32) };
  let gets = 0, posts = 0;
  t.mock.method(globalThis, "fetch", async (_, opt) => {
    if (!opt.method) {
      if (++gets === 1) throw new DOMException("timeout", "TimeoutError");
      return new Response(randomBytes(16));
    }
    posts++;
    throw new TypeError("reset");
  });
  await assert.rejects(wirelessPort("192.168.1.2"), /可能已执行/);
  assert.equal(gets, 2);
  assert.equal(posts, 1);
});
