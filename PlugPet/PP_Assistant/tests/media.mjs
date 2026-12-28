import test from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import {
  espimg,
  decodeEspimg,
  planMedia,
  frameAt,
  encodeFrameTimes,
  gifFrameTimes,
} from "../src/media.ts";
import { parseConfig } from "../src/workspace.ts";

test("RGB565 big endian and per-pixel alpha", () => {
  const rgba = new Uint8ClampedArray([
    255, 0, 0, 0, 0, 255, 0, 127, 0, 0, 255, 255,
  ]);
  const bytes = espimg(3, 1, rgba);
  assert.deepEqual([...bytes.slice(32)], [248, 0, 0, 7, 224, 127, 0, 31, 255]);
  assert.deepEqual(decodeEspimg(bytes).rgba, rgba);
  bytes[32] ^= 1;
  assert.throws(() => decodeEspimg(bytes));
});
test("roundtrip existing TF frame", () => {
  const bytes = readFileSync(
    new URL(
      "../../../release/sdcard/anim/neco_run/neco_run_0.espimg",
      import.meta.url,
    ),
  );
  const { w, h, rgba } = decodeEspimg(bytes);
  assert.equal(w, 130);
  assert.equal(h, 149);
  assert.deepEqual(
    Buffer.from(espimg(w, h, rgba).slice(32)),
    bytes.subarray(32),
  );
});
test("append at free index, preserve source and independent picture numbers", () => {
  const base = "[anim:0]\r\n[anim:2]\r\n[event]\r\nupSD=[sa:0]";
  const a = planMedia(base, true, "run", 240, 240, 4, 30);
  assert(a.config.startsWith(base));
  assert.equal(a.path(3), "anim/web_1_run/web_1_run_3.espimg");
  const b = planMedia(a.config, false, "label", 120, 40, 1, 0);
  assert.equal(b.id, 0);
  assert.equal(parseConfig(b.config).resources.at(-1).dir, b.path(0));
  assert.equal(planMedia("", false, "a", 1, 1, 1, 0).config, "");
  assert.throws(() => planMedia(base, true, "../x", 1, 1, 1, 10));
  assert.throws(() => planMedia(base, true, "x", 1, 1, 1000, 10));
  assert.throws(() =>
    planMedia(
      Array.from({ length: 8 }, (_, i) => "[img:" + i + "]").join("\n"),
      false,
      "x",
      1,
      1,
      1,
      10,
    ),
  );
});
test("frame timeline follows accumulated source durations, not display fps", () => {
  const durations = [30, 30, 30, 30, 70, 130];
  assert.deepEqual(frameAt(0, durations), {
    frame: 0,
    cycle: 0,
    withinMs: 0,
    totalMs: 320,
  });
  assert.equal(frameAt(89.9, durations).frame, 2);
  assert.equal(frameAt(90, durations).frame, 3);
  assert.equal(frameAt(119.9, durations).frame, 3);
  assert.equal(frameAt(120, durations).frame, 4);
  assert.equal(frameAt(319.9, durations).frame, 5);
  assert.deepEqual(frameAt(320, durations), {
    frame: 0,
    cycle: 1,
    withinMs: 0,
    totalMs: 320,
  });
  assert.equal(frameAt(2 * 320 + 200, durations).cycle, 2);
  assert.equal(frameAt(2 * 320 + 200, durations).frame, 5);
  // 显示端只能拿到 10 fps 的 tick，但是目标仍是原素材的 30 ms 帧。
  assert.equal(frameAt(100, durations).frame, 3);
  assert.throws(() => frameAt(0, []));
  assert.throws(() => frameAt(0, [30, -1]));
});
test("variable timing encodes as compact continuation lines and survives config edits", () => {
  assert.deepEqual(encodeFrameTimes([30, 30, 30, 40, 40, 50]), [
    "frame_ms=30x3,40x2,50",
  ]);
  const odd = Array.from({ length: 999 }, (_, i) => 10 + (i % 7) * 9);
  const lines = encodeFrameTimes(odd);
  assert(lines.length > 1);
  assert(lines.every((line) => line.startsWith("frame_ms=") && line.length <= 480));
  const decoded = lines.flatMap((line) =>
    line
      .slice(9)
      .split(",")
      .flatMap((token) => {
        const [ms, count] = token.split("x").map(Number);
        return Array(count || 1).fill(ms);
      }),
  );
  assert.deepEqual(decoded, odd);
  const base = "[anim:0]\nname=old\nframes=2\nt=30\n";
  const a = planMedia(base, true, "mixed", 240, 240, 5, 30, [20, 20, 40, 40, 60]);
  assert.match(a.section, /\r?\nt=36\r?\n/);
  assert.match(a.section, /frame_ms=20x2,40x2,60/);
  const parsed = parseConfig(a.config).resources.at(-1);
  assert.equal(parsed.frame_ms, "20x2,40x2,60");
  assert.equal(parseConfig(a.section).resources.at(-1).frame_ms, "20x2,40x2,60");
  const uniform = planMedia(base, true, "same", 240, 240, 3, 100, [30, 30, 30]);
  assert.match(uniform.section, /\r?\nt=30\r?\n/);
  assert.doesNotMatch(uniform.section, /frame_ms=/);
  assert.throws(() => planMedia(base, true, "bad", 1, 1, 2, 30, [30]));
  assert.throws(() => planMedia(base, true, "bad", 1, 1, 2, 30, [30, 5]));
  assert.throws(() => planMedia(base, true, "bad", 1, 1, 2, 30, [30, 30.5]));
  assert.throws(() => planMedia(base, false, "bad", 1, 1, 1, 0, [30]));
});
test("GIF frame delays come from the source block control data", () => {
  const gif = (delays) => {
    const b = [..."GIF89a"].map((c) => c.charCodeAt(0));
    b.push(1, 0, 1, 0, 0x80, 0, 0, 0, 0, 0, 255, 255, 255);
    for (const delay of delays) {
      if (delay !== null) {
        b.push(0x21, 0xf9, 4, 0, delay & 255, delay >> 8, 0, 0);
      }
      b.push(0x2c, 0, 0, 0, 0, 1, 0, 1, 0, 0, 2, 2, 0x44, 0x01, 0);
    }
    return Uint8Array.from([...b, 0x3b]);
  };
  assert.deepEqual(gifFrameTimes(gif([3, 27, 0, 65535])), [
    30, 270, 10, 60000,
  ]);
  assert.deepEqual(gifFrameTimes(gif([4])), [40]);
  assert.deepEqual(gifFrameTimes(gif([])), []);
  // An animated GIF is allowed to omit the GCE; browsers normally default
  // that frame to 100 ms, and the firmware's timeline uses the same default.
  const plain = gif([null]);
  plain.set([..."GIF87a"].map((c) => c.charCodeAt(0)));
  assert.deepEqual(gifFrameTimes(plain), [100]);
  assert.deepEqual(gifFrameTimes(gif([4]).slice(0, 22)), []);
  assert.deepEqual(gifFrameTimes(new Uint8Array([1, 2, 3])), []);
});
