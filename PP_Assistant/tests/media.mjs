import test from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { espimg, decodeEspimg, planMedia } from "../src/media.ts";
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
      "../../release/sdcard/anim/neco_run/neco_run_0.espimg",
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
