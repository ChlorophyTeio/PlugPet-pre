import test from "node:test";
import assert from "node:assert/strict";
import { resize, snapAxis, corners } from "../src/geometry.ts";
import { make, validate, example } from "../src/project.ts";

test("吸附阈值按显示像素计算，关闭吸附时保留真实坐标", () => {
  assert.deepEqual(snapAxis(62, 120, 2, true), { value: 60, aligned: true });
  assert.equal(snapAxis(62, 120, 3, true).value, 62);
  assert.equal(snapAxis(62, 120, 2, false).value, 62);
  assert.equal(snapAxis(-99, 120, 1, true).value, 0);
});
test("四角缩放保持对角固定，图形与折线留在屏幕内", () => {
  for (const kind of ["rect", "arc", "line", "label"]) {
    const l = make(kind);
    for (const c of corners)
      for (const d of [-500, -12, 17, 500])
        for (const ratio of [true, false]) {
          const next = { ...l, ...resize(l, c, d, -d, ratio) };
          assert.equal(
            c.endsWith("w") ? next.x + next.w : next.x,
            c.endsWith("w") ? l.x + l.w : l.x,
          );
          assert.equal(
            c.startsWith("n") ? next.y + next.h : next.y,
            c.startsWith("n") ? l.y + l.h : l.y,
          );
          validate({ ...example(), layers: [next] });
        }
  }
});
test("等比缩放并同步折线端点", () => {
  const l = make("line", { x: 0, y: 0, w: 90, h: 45, text: "0,0;89,44" });
  const next = resize(l, "se", 90, 45, true);
  assert.equal(next.w, 180);
  assert.equal(next.h, 90);
  assert.equal(next.text, "0,0;179,89");
});
