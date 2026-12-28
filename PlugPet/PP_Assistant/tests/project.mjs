import test from "node:test";
import assert from "node:assert/strict";
import { example, attach, compile, make, importUI } from "../src/project.ts";
import { readFileSync } from "node:fs";
test("图片、圆弧、折线往返与越界检查", () => {
  const p = example();
  p.layers = [
    make("image", { text: "images/web_0_test.espimg" }),
    make("arc"),
    make("line"),
  ];
  const source = compile(p);
  assert.equal(compile(importUI(source, "media")), source);
  p.layers[2].text = "0,0;240,240";
  assert.throws(() => compile(p));
  p.layers.pop();
  p.layers[0].text = "../invalid.espimg";
  assert.throws(() => compile(p));
});
test("时钟样例迁移为时间信号并保留位置", () => {
  const text = readFileSync(
    new URL("../../../release/sdcard/ui/clock.txt", import.meta.url),
    "utf8",
  );
  const p = importUI(text, "clock");
  assert.equal(p.layers.length, 6);
  assert.equal(p.layers[0].x, 43);
  assert.equal(p.layers[1].text, "%H:%M:%S");
  assert.equal(compile(p).match(/signal=clock/g).length, 3);
});
test("四类可见组件导出再导入", () => {
  const p = example();
  p.layers.push(make("bar"), make("button", { text: "A=B" }));
  const txt = compile(p);
  assert.equal(compile(importUI(txt, "demo")), txt);
});
test("禁止把配置、未知组件、无效属性当作界面", () => {
  for (const text of [
    "[system]",
    "[ui]\n[image]",
    "[ui]\n[rect]\nx=bad",
    "[ui]\n[bar]\nmax=200",
  ])
    assert.throws(() => importUI(text, "bad"));
});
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
  assert.match(s, /\[label\][^[]*signal=clock/);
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

test("按键绑定跨工程和 TXT 往返，拒绝非法事件及命令", () => {
  const p = example();
  p.layers = [
    make("button", { bind: "1,sa:15" }),
    make("rect", { bind: "4,toggle" }),
    make("label", { bind: "9,su:7" }),
    make("arc", { bind: "8,sa:stop" }),
  ];
  const raw = compile(JSON.parse(JSON.stringify(p)));
  assert.equal(compile(importUI(raw, "绑定")), raw);
  assert.throws(() =>
    importUI(
      raw.replace("bind=4,toggle", "bind=4,toggle\nbind=0,toggle"),
      "重复",
    ),
  );
  for (const bad of [
    "1,sa:16",
    "9,su:8",
    "2,toggle",
    "5,cfg:end",
    "1,ev:1",
    "1,sa:1\n",
    "0,sa:stop;sr",
  ]) {
    p.layers[0].bind = bad;
    assert.throws(() => compile(p));
  }
  p.layers[0].bind = "5,sa:0";
  p.layers[0].hidden = true;
  assert(!compile(p).includes("bind=5,sa:0"));
});

test("控件旋转与双向镜像：往返、默认值与旧草稿兼容", () => {
  const p = example();
  p.layers = [
    make("rect"),
    make("label", { rotate: 90 }),
    make("bar", { mirror: "x" }),
    make("arc", { rotate: 225, mirror: "y" }),
    make("button", { rotate: 359, mirror: "xy" }),
    make("line", { mirror: "xy" }),
  ];
  const raw = compile(p);
  assert.match(raw, /\[label\][\s\S]*?rotate=90\n/);
  assert.match(raw, /\[bar\][\s\S]*?mirror=x\n/);
  assert.match(raw, /\[arc\][\s\S]*?rotate=225\nmirror=y\n/);
  assert.match(raw, /\[button\][\s\S]*?rotate=359\nmirror=xy\n/);
  assert.doesNotMatch(raw, /rotate=0|mirror=(?:\n|$)/);
  const restored = importUI(raw, "变换");
  assert.equal(compile(restored), raw);
  assert.deepEqual(
    restored.layers.map((layer) => [layer.rotate, layer.mirror]),
    [
      [0, ""],
      [90, ""],
      [0, "x"],
      [225, "y"],
      [359, "xy"],
      [0, "xy"],
    ],
  );
  const legacy = make("rect");
  delete legacy.rotate;
  delete legacy.mirror;
  assert(!compile({ ...example(), layers: [legacy] }).includes("rotate="));
  assert.equal(legacy.rotate, 0);
  assert.equal(legacy.mirror, "");
});

test("拒绝非法旋转角度或镜像，且不猜测未知属性", () => {
  for (const data of [
    { rotate: -1 },
    { rotate: 360 },
    { rotate: 45.5 },
    { rotate: "90" },
    { mirror: "z" },
    { mirror: "X" },
    { mirror: "yx" },
  ]) {
    const p = example();
    p.layers.push(make("rect", data));
    assert.throws(() => compile(p));
  }
  for (const extra of [
    "rotate=abc",
    "rotate=-1",
    "rotate=360",
    "rotate=12.5",
    "mirror=z",
    "mirror=yx",
    "mirror=",
  ]) {
    assert.throws(
      () => importUI("[ui]\n[rect]\n" + extra, "bad"),
      undefined,
      extra,
    );
  }
});
