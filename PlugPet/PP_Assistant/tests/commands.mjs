import test from "node:test";
import assert from "node:assert/strict";
import { buildCommand, defaultCommand, draftError, parseCommand, rawCommandError } from "../src/commands.ts";

test("资源显示指令默认值：动画/图片居中不叠加，界面左上并在上层", () => {
  const anim = defaultCommand("anim", 2);
  assert.equal(buildCommand(anim), "sa:2,,,,0,,,0,0");
  const img = defaultCommand("img", 1);
  assert.equal(buildCommand(img), "pl:img,1,,,0,0,,0");
  const ui = defaultCommand("ui", 3);
  assert.equal(buildCommand(ui), "su:3,1,0,0,0");
});

test("动画完整参数往返：位置、镜像、有限次数、停止/清除帧、回报与叠加", () => {
  const d = { ...defaultCommand("anim", 5), x: 37, y: -12, mirror: "xy", loops: 3, stopFrame: 4, cleanFrame: 2, reportBack: true, overlay: true };
  assert.equal(buildCommand(d), "sa:5,37,-12,xy,3,4,2,b,1");
  const p = parseCommand(buildCommand(d));
  assert.ok(p);
  assert.equal(p.explicitOverlay, true);
  assert.deepEqual(p.draft, d);
  assert.equal(draftError(p.draft), "");
});

test("图片完整参数往返：运行时位置、尺寸、镜像与叠加", () => {
  const d = { ...defaultCommand("img", 7), x: -20, y: 100, width: 160, height: 80, mirror: "y", overlay: true };
  assert.equal(buildCommand(d), "pl:img,7,-20,100,160,80,y,1");
  const p = parseCommand(buildCommand(d));
  assert.ok(p);
  assert.deepEqual(p.draft, d);
  assert.equal(p.explicitOverlay, true);
  assert.equal(draftError(p.draft), "");
});

test("界面扩展参数：偏移、显式叠加/替换；旧 su 保持未显式标记", () => {
  const d = { ...defaultCommand("ui", 2), x: 15, y: -30, overlay: true };
  assert.equal(buildCommand(d), "su:2,1,1,15,-30");
  assert.deepEqual(parseCommand("su:2,1,1,15,-30").draft, d);
  const replaced = parseCommand("su:2,0,0,15,-30");
  assert.equal(replaced.explicitOverlay, true);
  assert.equal(replaced.draft.overlay, false);
  const legacy = parseCommand("su:2,1");
  assert.equal(legacy.explicitOverlay, false);
  assert.equal(legacy.draft.x, 0);
  const minimal = parseCommand("su:2");
  assert.equal(minimal.explicitOverlay, false);
  assert.equal(minimal.draft.level, 1);
});

test("兼容读取旧动画/图片指令，重建时显式写 ov", () => {
  const short = parseCommand("sa:0,10,20,x,3");
  assert.ok(short);
  assert.equal(short.explicitOverlay, false);
  assert.equal(short.draft.x, 10);
  assert.equal(short.draft.y, 20);
  assert.equal(short.draft.loops, 3);
  assert.equal(buildCommand(short.draft), "sa:0,10,20,x,3,,,0,0");
  const back = parseCommand("sa:4,,,y,2,6,b");
  assert.ok(back);
  assert.equal(back.draft.reportBack, true);
  assert.equal(back.draft.stopFrame, 6);
  assert.equal(back.draft.x, null);
  assert.equal(parseCommand("pl:img,3"), null);
  assert.equal(parseCommand("sa:stop"), null);
  assert.equal(parseCommand("su:1,1,0,-8,9,extra"), null);
});

test("校验非法输入：越界位置、尺寸、次数、回报和不支持的字段", () => {
  const d = defaultCommand("img", 0);
  assert.match(draftError({ ...d, x: 240 }), /X\/Y/);
  assert.match(draftError({ ...d, width: 80 }), /同时填写宽和高/);
  assert.match(draftError({ ...d, index: 8 }), /资源编号/);
  const a = defaultCommand("anim", 15);
  assert.match(draftError({ ...a, reportBack: true, loops: 0 }), /有限播放次数/);
  assert.match(draftError({ ...a, loops: -1 }), /播放次数/);
  assert.match(draftError({ ...a, stopFrame: -2 }), /停止帧/);
  assert.equal(parseCommand("sa:16"), null);
  assert.equal(parseCommand("pl:img,0,1,2,241,0,,0"), null);
  assert.equal(parseCommand("su:0,1,maybe,0,0"), null);
});

test("原始输入只对格式错误的显示指令报错，保留普通命令与旧版预载", () => {
  assert.match(rawCommandError("pl:img,3,1,2,300,10,x,0"), /不完整或超出范围/);
  assert.match(rawCommandError("sa:16,0"), /不完整或超出范围/);
  assert.match(rawCommandError("su:2,1,maybe,0,0"), /不完整或超出范围/);
  for (const valid of ["sa:0", "sa:0,12,20,x,2", "su:2,1", "pl:img,3,1,2,100,50,x,1"]) {
    assert.equal(rawCommandError(valid), "", valid);
  }
  for (const raw of ["pl:img,3", "sa:stop", "sa:list", "cn:ram", "ui:0"]) {
    assert.equal(rawCommandError(raw), "", raw);
  }
});

test("清除画面指令：范围往返、大小写与空白、非法值与普通命令区分", () => {
  for (const target of ["ui", "anim", "img", "all"]) {
    const d = { ...defaultCommand("clear", 0), clearTarget: target };
    assert.equal(buildCommand(d), `clr:${target}`);
    const p = parseCommand(` CLR:${target.toUpperCase()} `);
    assert.ok(p);
    assert.deepEqual(p.draft, d);
    assert.equal(p.explicitOverlay, false);
    assert.equal(draftError(d), "");
    assert.equal(rawCommandError(`clr:${target}`), "");
  }
  assert.equal(parseCommand("clr:"), null);
  assert.equal(parseCommand("clr:everything"), null);
  assert.equal(parseCommand("clr:all,extra"), null);
  assert.match(rawCommandError("clr:everything"), /清除范围无效/);
  assert.match(draftError({ ...defaultCommand("clear", 0), clearTarget: "screen" }), /清除范围无效/);
  assert.equal(rawCommandError("clr"), "");
});
