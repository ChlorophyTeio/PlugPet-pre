import test from "node:test";
import assert from "node:assert/strict";
import { createHash, createHmac, createCipheriv, randomBytes } from "node:crypto";
import { pairOverWifi } from "../src/pairing.ts";

const ip="192.168.1.7", code="0123456789ABCDEFGHJK";
test("wireless pairing authenticates the screen code and binds reply to the request", async t=>{
  const key=randomBytes(32);
  let replay;
  t.mock.method(globalThis,"fetch",async (url,opts)=>{
    assert.equal(url,"http://"+ip+"/pair");
    assert.equal(opts.redirect,"error");
    assert.equal(opts.method,"POST");
    const req=Buffer.from(await opts.body.arrayBuffer());
    assert.equal(req.length,32);
    const nonce=req.subarray(0,16);
    assert.deepEqual(req.subarray(16),createHmac("sha256",code).update(nonce).digest().subarray(0,16));
    if (replay) return new Response(replay);
    const iv=randomBytes(12);
    const cipher=createCipheriv("aes-256-gcm",createHash("sha256").update(code).digest(),iv);
    cipher.setAAD(nonce);
    replay=Buffer.concat([iv,cipher.update(key),cipher.final(),cipher.getAuthTag()]);
    return new Response(replay);
  });
  assert.equal(await pairOverWifi(ip,"O123 4567 89ab cdef ghjK"),key.toString("hex"));
  await assert.rejects(pairOverWifi(ip,code),/验证设备应答/);
});
test("invalid target and code stay local, expired codes and legacy firmware are actionable",async t=>{
  let status=409;
  const f=t.mock.method(globalThis,"fetch",async()=>new Response("",{status}));
  await assert.rejects(pairOverWifi("192.168.1.7/path",code),/IPv4/);
  await assert.rejects(pairOverWifi(ip,"123456"),/配对码/);
  assert.equal(f.mock.callCount(),0);
  await assert.rejects(pairOverWifi(ip,code),/失效/);
  status=403;
  await assert.rejects(pairOverWifi(ip,code),/不正确/);
  status=404;
  await assert.rejects(pairOverWifi(ip,code),/USB/);
  status=200;
  await assert.rejects(pairOverWifi(ip,code),/不完整/);
});
