import test from "node:test";
import assert from "node:assert/strict";
import {borderColor,keyFrame} from "../src/chroma.ts";

test("detect near-solid background inside transparent letterboxing",()=>{
  const pixels=new Uint8ClampedArray(240*240*4);
  assert.equal(borderColor(pixels),undefined);
  for(let y=60;y<180;y++)for(let x=0;x<240;x++)
    pixels.set(x>40&&x<200&&y>80&&y<160?[255,0,0,255]:[2,200+(x%3),3,255],(y*240+x)*4);
  assert.match(borderColor(pixels),/^#02c[89a]03$/);
});
test("pack four feather levels, preserve source transparency",()=>{
  const p=new Uint8ClampedArray([0,255,0,255,20,255,0,255,30,255,0,255,40,255,0,255]);
  assert.equal(keyFrame(p,"#00ff00",10,30)[0],0xe4);
  assert.deepEqual([...p.filter((_,i)=>i%4===3)],[0,85,170,255]);
  assert.equal(keyFrame(p,"#000000",0,0)[0],0xe4);
});
test("hard cutoff, no feather or division by zero",()=>{
  const p=new Uint8ClampedArray([0,0,0,255,9,9,9,255,10,10,10,255,11,11,11,255]);
  assert.equal(keyFrame(p,"#000000",10,0)[0],192);
});
