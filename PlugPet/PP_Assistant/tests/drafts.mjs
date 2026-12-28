import test from "node:test";
import assert from "node:assert/strict";
import { readDraft, writeDraft } from "../src/drafts.ts";
const path = "images/test.espimg";
const bytes = Uint8Array.of(0, 10, 255);
function fixture() {
  const map = new Map(),
    writes = [];
  const storage = {
    getItem: (k) => map.get(k),
    setItem(k, v) {
      writes.push(k);
      map.set(k, v);
    },
    removeItem: (k) => map.delete(k),
  };
  const project = {
    layers: [
      { kind: "image", text: path, x: 0 },
      { kind: "image", text: path, x: 10 },
    ],
  };
  return { project, storage, map, writes };
}
test("旧版草稿图片迁移，同图复用且移动时不重写图片", () => {
  const { project, storage, map, writes } = fixture();
  map.set(
    "draft",
    JSON.stringify({ ...project, embedded: { [path]: "AAr/" } }),
  );
  const { images } = readDraft(storage, "draft");
  assert.deepEqual(images[path], bytes);
  writeDraft(storage, "draft", project, images);
  assert.equal(writes.length, 2);
  project.layers[0].x = 25;
  writeDraft(storage, "draft", project, images);
  assert.deepEqual(writes.slice(2), ["draft"]);
  assert.deepEqual(readDraft(storage, "draft"), { project, images });
  project.layers = [];
  writeDraft(storage, "draft", project, images);
  assert.equal(map.size, 1);
});
test("存储空间不足时保留上次成功的草稿并清理本次新增图片", () => {
  const { project, storage, map } = fixture();
  writeDraft(storage, "draft", project, { [path]: bytes });
  const original = new Map(map),
    save = storage.setItem;
  storage.setItem = (k, v) => {
    if (k === "draft") throw Error("quota");
    save(k, v);
  };
  assert.throws(
    () => writeDraft(storage, "draft", project, { [path]: Uint8Array.of(1) }),
    /quota/,
  );
  assert.deepEqual(map, original);
});
