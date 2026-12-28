import test from "node:test";
import assert from "node:assert/strict";
import { randomBytes, createCipheriv, createDecipheriv } from "node:crypto";
globalThis.location = new URL("http://127.0.0.1");
const { viewport, castSession } = await import("../src/cast.ts");
const { validCastIp, pickCastTarget } = await import("../src/castTarget.ts");

test("keep a separate cast target while USB is the control link", () => {
  assert.equal(validCastIp("192.168.1.20"), true);
  assert.equal(validCastIp("192.168.01.20"), false);
  assert.equal(validCastIp("300.1.1.1"), false);
  assert.equal(validCastIp("esp32.local"), false);
  assert.equal(pickCastTarget("", "192.168.1.20", "10.0.0.9"), "192.168.1.20");
  assert.equal(pickCastTarget("192.168.1.50", "192.168.1.20", "10.0.0.9"), "192.168.1.50");
  assert.equal(pickCastTarget("", "", "10.0.0.9"), "10.0.0.9");
  assert.equal(pickCastTarget("", "bad", "bad"), "");
});

test("fit, fill and pan a 16:9 source", () => {
  assert.deepEqual(viewport(1920, 1080, false, 1, 0, 0), {
    left: 0,
    top: 52.5,
    width: 240,
    height: 135,
  });
  const right = viewport(1920, 1080, true, 2, 1, 1);
  assert.equal(right.left + right.width, 240);
  assert.equal(right.top + right.height, 240);
});
test("cast: binary frames, pause, stop and authenticated replies", async () => {
  const key = randomBytes(32),
    ctrl = new AbortController(),
    messages = [];
  let token,
    closed = false,
    tamper = false;
  globalThis.localStorage = { getItem: () => key.toString("hex") };
  globalThis.WebSocket = class {
    readyState = 1;
    constructor(url) {
      assert.equal(url, "ws://192.168.0.2/cast");
    }
    close() {
      closed = true;
    }
    send(data) {
      const packet = Buffer.from(data);
      if (packet.length === 1) {
        token = randomBytes(16);
        this.onmessage({ data: Uint8Array.from(token).buffer });
        return;
      }
      const iv = packet.subarray(0, 12);
      const dec = createDecipheriv("aes-256-gcm", key, iv);
      dec.setAAD(token);
      dec.setAuthTag(packet.subarray(-16));
      messages.push(
        Buffer.concat([
          dec.update(packet.subarray(12, -16)),
          dec.final(),
        ]).toString("hex"),
      );
      token = randomBytes(16);
      const nonce = randomBytes(12),
        enc = createCipheriv("aes-256-gcm", key, nonce);
      enc.setAAD(iv);
      const reply = Buffer.concat([
        nonce,
        enc.update(Buffer.concat([token, Buffer.from([0])])),
        enc.final(),
        enc.getAuthTag(),
      ]);
      if (tamper) reply[44] ^= 1;
      this.onmessage({ data: Uint8Array.from(reply).buffer });
    }
  };
  const cast = await castSession("192.168.0.2", ctrl.signal);
  for (const bytes of [[255, 216, 255, 217], [1], [0]])
    assert.equal(await cast.send(new Uint8Array(bytes).buffer), 0);
  assert.deepEqual(messages, ["ffd8ffd9", "01", "00"]);
  tamper = true;
  await assert.rejects(cast.send(new Uint8Array([1]).buffer));
  ctrl.abort();
  assert.equal(closed, true);
});
