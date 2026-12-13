import test from "node:test";
import assert from "node:assert/strict";
import { example, attach, compile, make } from "../src/project.ts";
test("保留既有事件、编号、注释、未知段与 CRLF", () => {
  const cfg =
    "[event]\r\nupSD=[sa:7]\r\n[ui:0]\r\ndir=ui/home.txt\r\n# comment\r\n[unknown]\r\nx=42";
  const out = attach(cfg, 7);
  assert(out.startsWith(cfg + "\r\n"));
  assert(out.includes("[ui:7]\r\nname=web7"));
  assert.throws(() => attach(cfg, 0));
  assert.throws(() => attach(cfg, 8));
  assert.throws(() => attach("[UI:07]", 7));
  assert.throws(() => attach("[ui:2]\ndir=ui/web7.txt", 7));
});
test("导出固件格式并跳过隐藏图层", () => {
  const p = example();
  p.layers = [
    make("label", { text: "%H:%M" }),
    make("button", { hidden: true }),
    make("bar"),
    make("rect"),
  ];
  const s = compile(p);
  assert.match(s, /\[label\][^[]*rtc=1/);
  assert(!s.includes("[button]"));
  assert(s.indexOf("[bar]") < s.indexOf("[rect]"));
});
test("拒绝超出固件限制的工程", () => {
  for (const data of [
    { x: -1 },
    { w: 241 },
    { text: "abc\n[ui]" },
    { bg: "red" },
    { font: 17 },
  ]) {
    const p = example();
    p.layers.push(make("label", data));
    assert.throws(() => compile(p));
  }
  assert.throws(() =>
    compile({ ...example(), layers: Array(25).fill(make("rect")) }),
  );
});
