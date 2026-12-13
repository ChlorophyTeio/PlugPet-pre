import test from "node:test";
import assert from "node:assert/strict";
import {
  actions,
  chord,
  conflict,
  defaults,
  resolve,
  restore,
} from "../src/shortcuts.ts";

test("默认快捷键唯一，滚轮和微调使用独立修饰键", () => {
  for (const id of actions) {
    assert.equal(conflict(defaults, id, defaults[id]), "");
    assert.equal(resolve(defaults, defaults[id]), id);
  }
  assert.equal(resolve(defaults, chord({ ctrlKey: true })), "zoomWheel");
  assert.equal(resolve(defaults, chord({ shiftKey: true })), "horizontal");
  assert.equal(resolve(defaults, chord({})), "vertical");
  assert.equal(
    resolve(defaults, chord({ key: "ArrowRight", shiftKey: true })),
    "right",
  );
  assert.equal(resolve(defaults, chord({ key: " ", code: "Space" })), "hand");
  assert.equal(resolve(defaults, chord({ key: "S", ctrlKey: true })), "save");
});
test("改键检查冲突、滚轮类型及损坏的配置", () => {
  assert.match(conflict(defaults, "save", "Ctrl+Z"), /撤销/);
  assert.match(conflict(defaults, "lock", "Shift+ArrowUp"), /微调/);
  assert.match(conflict(defaults, "zoomWheel", "A"), /滚轮/);
  assert.match(conflict(defaults, "save", "滚轮"), /键盘/);
  try {
    globalThis.localStorage = { getItem: () => JSON.stringify({ lock: "K" }) };
    assert.equal(resolve(restore(), "K"), "lock");
    globalThis.localStorage = {
      getItem: () => JSON.stringify({ lock: "Ctrl+C" }),
    };
    assert.deepEqual(restore(), defaults);
  } finally {
    delete globalThis.localStorage;
  }
});
