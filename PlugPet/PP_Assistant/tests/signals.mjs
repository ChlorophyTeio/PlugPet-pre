import test from "node:test";
import assert from "node:assert/strict";
import { compile, example, importUI, make, validate } from "../src/project.ts";
import {
  demoSignal,
  filterSignals,
  formatSignal,
  signalById,
  signalDefinitions,
  signalTemplateError,
  signalTemplateHint,
  signalsForKind,
} from "../src/signals.ts";

test("信号定义覆盖时钟和设备指标，并可分类检索", () => {
  assert.deepEqual(
    signalDefinitions.map((signal) => signal.id),
    ["clock", "cpu", "ram", "psram", "flash", "wifi"],
  );
  assert.deepEqual(
    ["label", "bar", "button", "arc"].map((kind) => signalsForKind(kind).length),
    [6, 5, 6, 5],
  );
  assert.equal(signalsForKind("rect").length, 0);
  assert.equal(filterSignals("bar", "cpu 处理器")[0].id, "cpu");
  assert.equal(filterSignals("label", "rssi")[0].id, "wifi");
  assert.equal(filterSignals("label", "not-a-signal").length, 0);
  for (const signal of signalDefinitions) {
    assert.ok(signal.description.length > 8);
    assert.ok(signalTemplateHint(signal.id).length > 8);
  }
});

test("文字模板显示实时读数，时钟支持日期格式", () => {
  assert.equal(formatSignal("cpu", "处理器 {value}%", 37), "处理器 37%");
  assert.equal(formatSignal("ram", "{name}: {value}", 58), "运行内存: 58");
  const now = new Date(2026, 11, 23, 14, 5, 9);
  assert.equal(formatSignal("clock", "%Y-%m-%d %H:%M:%S", 0, now), "2026-12-23 14:05:09");
  assert.equal(formatSignal("clock", "%H:%M", 0, new Date(1970, 0, 1)), "--:--");
  assert.equal(signalTemplateError("clock", "label", "%H:%M"), "");
  assert.match(signalTemplateError("clock", "label", "固定文字"), /时钟模板/);
  assert.equal(signalTemplateError("cpu", "bar", ""), "");
  assert.match(signalTemplateError("cpu", "label", "CPU"), /\{value\}/);
  for (const id of ["cpu", "ram", "psram", "flash", "wifi"]) {
    const value = demoSignal(id, 3);
    assert.ok(value >= 0 && value <= 100);
  }
});

test("信号导出为 signal= 字段，所有受支持控件往返一致", () => {
  const p = example();
  p.layers = [
    make("label", { signal: "cpu", text: "CPU {value}% / {name}" }),
    make("button", { signal: "clock", text: "%H:%M" }),
    make("bar", { signal: "ram", value: 50 }),
    make("arc", { signal: "flash", value: 50 }),
    make("label", { signal: "wifi", text: "{value}%" }),
    make("label", { signal: "psram", text: "{name} {value}%" }),
  ];
  const text = compile(p);
  assert.equal(text.match(/^signal=/gm).length, 6);
  assert.match(text, /text=CPU \{value\}% \/ \{name\}[\s\S]*?signal=cpu/);
  assert.equal(compile(importUI(text, "信号")), text);
});

test("非法信号、模板和不支持的控件会被拒绝", () => {
  const bad = (patch) => {
    const p = example();
    p.layers = [make("label")];
    Object.assign(p.layers[0], patch);
    assert.throws(() => validate(p), /信号|模板/);
  };
  bad({ signal: "temperature" });
  bad({ signal: "cpu", text: "CPU" });
  bad({ signal: "clock", text: "固定文字" });
  for (const kind of ["rect", "image", "line"]) {
    const p = example();
    p.layers = [
      make(kind, kind === "image" ? { text: "images/test.espimg" } : {}),
    ];
    p.layers[0].signal = "cpu";
    assert.throws(() => validate(p), /不支持所选信号/);
  }
});

test("旧 rtc=1 自动迁移，新 signal 格式拒绝冲突与非法字段", () => {
  const legacy = "[ui]\nbg=000000\n\n[label]\nx=1\ny=1\nw=100\nh=20\ntext=%H:%M\nrtc=1";
  const migrated = importUI(legacy, "旧时钟");
  assert.equal(migrated.layers[0].signal, "clock");
  const out = compile(migrated);
  assert.match(out, /signal=clock/);
  assert(!out.includes("rtc="));

  for (const extra of [
    "signal=unknown",
    "rtc=2",
    "signal=clock\nsignal=clock",
    "signal=clock\nrtc=1",
    "rtc=1\nrtc=1",
    "signal=cpu\nrtc=1",
  ]) {
    assert.throws(() => importUI(legacy.replace("rtc=1", extra), "坏时钟"), undefined, extra);
  }
  assert.equal(signalById("clock").name, "日期时间");
});
