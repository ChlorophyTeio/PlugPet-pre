import test from "node:test";
import assert from "node:assert/strict";
import { storage, validResource } from "../src/files.ts";
import { crc } from "../src/workspace.ts";

test("resource sync protects config and excludes traversal and non-resource paths", () => {
  for (const s of [
    "config.txt",
    "ui/../config.txt",
    "anim//a.espimg",
    "ui/. /file.txt",
    "ui/x\nfile.txt",
    "x.espimg",
    "anim/file.txt",
    "fonts/x.dll",
  ])
    assert.equal(validResource(s), false, s);
  for (const s of [
    "ui/clock.txt",
    "anim/example/frame_11.espimg",
    "images/logo.espimg",
    "fonts/test.bin",
  ])
    assert.equal(validResource(s), true, s);
});

test("directory pagination, binary blocks, CRC skip, overwrite decision and download", async () => {
  const src = Buffer.alloc(27000);
  for (let i = 0; i < src.length; i++) src[i] = i & 255;
  let card,
    parts = 0;
  const api = storage(async (raw) => {
    const i = raw.indexOf(10);
    const [op, offset, size, sum, path] = Buffer.from(raw.subarray(0, i))
      .toString()
      .split(" ");
    const bytes = raw.subarray(i + 1);
    if (op === "L")
      return Buffer.from(+offset ? "Danim\n" : "Fconfig.txt\n+\n");
    assert.equal(path, "anim/test/1.espimg");
    if (op === "C")
      return Buffer.from(card ? card.length + " " + crc(card) : "MISS");
    if (op === "G") {
      const header = Buffer.alloc(32);
      header.write("OK " + card.length);
      return Buffer.concat([header, card.subarray(+offset, +offset + 16352)]);
    }
    assert.equal(op, "P");
    assert.equal(+size, src.length);
    assert.equal(sum, crc(src));
    assert.equal(+offset, card?.length || 0);
    parts++;
    card = Buffer.concat([card || Buffer.alloc(0), bytes]);
    return Buffer.from("OK " + card.length);
  }, new AbortController().signal);
  assert.deepEqual(
    (await api.list("")).map((x) => x.name),
    ["anim", "config.txt"],
  );
  const path = "anim/test/1.espimg",
    file = new Blob([src]);
  assert.equal(
    await api.upload(
      path,
      file,
      () => {},
      () => false,
    ),
    true,
  );
  assert.equal(parts, 3);
  assert.equal(
    await api.upload(
      path,
      file,
      () => {},
      () => true,
    ),
    false,
  );
  assert.deepEqual(Buffer.from(await api.download(path, () => {})), src);
  card[0]++;
  assert.equal(
    await api.upload(
      path,
      file,
      () => {},
      () => false,
    ),
    false,
  );
  assert.equal(parts, 3);
});

test("wrong write acknowledgement and interrupted transfer never commit a next block", async () => {
  const controller = new AbortController();
  const api = storage(
    async (raw) => Buffer.from(raw[0] === 67 ? "MISS" : "OK 1"),
    controller.signal,
  );
  await assert.rejects(
    api.upload(
      "ui/a.txt",
      new Blob(["123"]),
      () => {},
      () => true,
    ),
    /确认/,
  );
  controller.abort();
  await assert.rejects(api.list(""), { name: "AbortError" });
});
