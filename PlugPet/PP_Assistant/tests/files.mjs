import test from "node:test";
import assert from "node:assert/strict";
import { storage, validResource, writeCardResource } from "../src/files.ts";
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

test("computer card writer verifies nested media, skips matches and protects config", async () => {
  let data = new Uint8Array(), writes=0;
  const folders=[];
  const root = {
    async getDirectoryHandle(dir) {folders.push(dir);return this;},
    async getFileHandle(name) {
      assert.equal(name,"demo_0.espimg");
      return {
        getFile:async()=>new Blob([data]),
        createWritable:async()=>({
          write:async bytes=>{data=bytes.slice();writes++;},
          close:async()=>{}
        })
      };
    }
  };
  const path="anim/demo/demo_0.espimg", frame=new Uint8Array([1,2,3]);
  await assert.rejects(writeCardResource(root,"config.txt",frame),/无效/);
  assert.equal(await writeCardResource(root,path,frame),true);
  assert.deepEqual(folders,["anim","demo"]);
  assert.equal(await writeCardResource(root,path,frame),false);
  await assert.rejects(writeCardResource(root,path,new Uint8Array([3,2,1])),/同名/);
  assert.equal(writes,1);
  assert.deepEqual(data,frame);
});

test("storage stat decodes size and CRC and distinguishes a missing file", async () => {
  const seen = [];
  const api = storage(async (raw) => {
    const line = new TextDecoder().decode(raw);
    seen.push(line);
    if (line.startsWith("C 0 0 0 ui/present.txt\n")) return Buffer.from("12 abcdef01");
    if (line.startsWith("C 0 0 0 ui/missing.txt\n")) return Buffer.from("MISS");
    return Buffer.from("12 ABCD");
  }, new AbortController().signal);
  assert.deepEqual(await api.stat("ui/present.txt"), { size: 12, sum: "abcdef01" });
  assert.equal(await api.stat("ui/missing.txt"), null);
  assert.deepEqual(seen, ["C 0 0 0 ui/present.txt\n", "C 0 0 0 ui/missing.txt\n"]);
  await assert.rejects(api.stat("ui/bad.txt"), /文件信息异常/);
});
