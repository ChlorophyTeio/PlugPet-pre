import test from "node:test";
import assert from "node:assert/strict";
import { createCastScaler, castScaleFactor } from "../src/castScale.ts";

test("scaling follows visible zoom, bounded even for large imports", () => {
  assert.deepEqual([120,240,480,960,1920,3840,16000].map(w=>castScaleFactor(w,240)),
    [1,1,1,2,4,8,8]);
  assert.equal(castScaleFactor(1920,1920),1);
});

test("crop once, halve the visible region and clear scratch alpha on reuse", () => {
  let allocated=0;
  const calls=[], clears=[];
  function context(canvas) {
    return {canvas, clearRect(...args){clears.push(args)},
      drawImage(src,...args){calls.push([src.width,...args])}};
  }
  globalThis.document={createElement(){
    allocated++;
    return {getContext(){return context(this)}};
  }};
  try {
    const scaler=createCastScaler(), target=context({width:240});
    const draw=()=>scaler.draw(target,{width:3840},3840,
      {left:-120,top:0,width:480,height:270});
    draw();
    assert.deepEqual(calls,[[3840,-480,0,1920,1080],[960,0,0,480,480],[480,0,0,240,240]]);
    draw();
    assert.equal(allocated,2);
    assert.deepEqual(clears,[[0,0,960,960],[0,0,480,480],[0,0,960,960],[0,0,480,480]]);
    scaler.clear();
    draw();
    assert.equal(allocated,4);
  } finally { delete globalThis.document; }
});
