import test from "node:test";
import assert from "node:assert/strict";
import { readSystem, setSystem } from "../src/system.ts";

test("system settings preserve resource fields, comments and line endings", () => {
  const source = "\uFEFF[sys]\r\nmirror=X\r\n[system]\r\nBG = 00FF00 ; color\r\nmirror= y\r\nextra=1\r\n[ui:0]\r\nbg=001122";
  assert.deepEqual(readSystem(source), { bg: "00FF00", mirror: "y" });
  const changed = setSystem(setSystem(source, "bg", "123456"), "mirror", "");
  assert.equal(changed, source.replace("00FF00", "123456").replace("= y", "= "));
  assert.equal(readSystem(changed).mirror, "");
});

test("missing system section is added only on edit", () => {
  const source = "[event]\nupSD=[sa:0]";
  const changed = setSystem(setSystem(source, "mirror", "xy"), "bg", "000012");
  assert.equal(changed, source + "\n[system]\nbg=000012\nmirror=xy\n");
  assert.throws(() => setSystem(source, "mirror", "z"));
  assert.throws(() => setSystem(source, "bg", "fff"));
});
