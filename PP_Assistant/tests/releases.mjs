import {test} from "node:test";
import assert from "node:assert/strict";
import {listReleases} from "../src/releases.ts";

test("release checks share one query and respect GitHub reset time", async t => {
  const store = new Map();
  globalThis.sessionStorage = {getItem:k=>store.get(k),setItem:(k,v)=>store.set(k,v)};
  let hits=0;
  t.mock.method(globalThis,"fetch",async ()=>{
    if (++hits===1) return Response.json([{tag_name:"firmware-main-261203",assets:[]}]);
    return new Response("",{status:403,headers:{"X-RateLimit-Remaining":"0",
      "X-RateLimit-Reset":String(Math.floor(Date.now()/1000)+120)}});
  });
  await Promise.all([listReleases(),listReleases()]);
  assert.equal((await listReleases())[0].tag_name,"firmware-main-261203");
  assert.equal(hits,1);
  store.clear();
  await assert.rejects(listReleases(),/额度/);
  await assert.rejects(listReleases(),/额度/);
  assert.equal(hits,2);
});

test("manual check refreshes cached results and honors Retry-After", async t => {
  const store = new Map();
  globalThis.sessionStorage = {getItem:k=>store.get(k), setItem:(k,v)=>store.set(k,v)};
  let hits=0;
  t.mock.method(globalThis,"fetch",async () => {
    hits++;
    if(hits===3) return new Response("",{status:429,headers:{"Retry-After":"60"}});
    return Response.json([{tag_name:"v"+hits,assets:[]}]);
  });
  assert.equal((await listReleases())[0].tag_name,"v1");
  assert.equal((await listReleases(true))[0].tag_name,"v2");
  assert.equal((await listReleases())[0].tag_name,"v2");
  await assert.rejects(listReleases(true),/额度/);
  await assert.rejects(listReleases(true),/额度/);
  assert.equal(hits,3);
});
