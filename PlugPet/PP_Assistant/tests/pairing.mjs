import test from "node:test";
import assert from "node:assert/strict";
import { createHash, createCipheriv, randomBytes } from "node:crypto";
import { normalizeCode, pairOverWifi } from "../src/pairing.ts";

const ip="192.168.1.7";
// ESP-IDF esp_prov/security/srp6a.py, PlugPet:00123456, private a = 32 × 0xa5.
const fixture={
  "A": "d4f9f4fdcfa550be5344f342ef681acbdd6817e5781b3ce49a6fc1aa30b44680",
  "M": "3883026b8906a2bd74a2d656d3e9467489d7e3b50872bd72a9b34df29fdf41599eb04e5cd49902cd06111d05826c90a4aeafec90cb727487f208894909372988",
  "H": "235f5c4ce5d103e70691b4aa477b85923c0520a53098762930547acc565f5564fd906e95409a71b76f89038db5b3c0aa58692a122d2cd56b998bdc78917e760d",
  "K": "4996ae307d64b0955b868cfe096837b0ced6eafb16008a9a40575e226f191db24187811818ecc7057e2a4853bed494a786f021b70edcef1345df798ff2c9985f"
};

test("screen PIN matches ESP-IDF with leading zeroes and a short server public value", async t=>{
  const key=randomBytes(32);
  let tamper=-1;
  t.mock.method(globalThis.crypto,"getRandomValues",buf=>buf.fill(165));
  t.mock.method(globalThis,"fetch",async (url,opts)=>{
    assert.equal(url,"http://"+ip+"/pair/pin");
    assert.equal(opts.redirect,"error");
    const body=Buffer.from(await opts.body.arrayBuffer());
    if (body.length===384) {
      assert.equal(createHash("sha256").update(body).digest("hex"),fixture.A);
      return new Response(Buffer.concat([Buffer.from(Array.from({length:16},(_,i)=>i+1)),
        createHash("shake256",{outputLength:383}).update("PlugPet test challenge").digest()]));
    }
    assert.equal(body.toString("hex"),fixture.M);
    const proof=Buffer.from(fixture.H,"hex"), iv=randomBytes(12);
    const cipher=createCipheriv("aes-256-gcm",Buffer.from(fixture.K,"hex").subarray(0,32),iv);
    cipher.setAAD(proof);
    const packet=Buffer.concat([proof,iv,cipher.update(key),cipher.final(),cipher.getAuthTag()]);
    if(tamper>=0) packet[tamper]^=1;
    return new Response(packet);
  });
  assert.equal(normalizeCode(" 0012 3456 "),"00123456");
  assert.equal(await pairOverWifi(ip,"0012-3456"),key.toString("hex"));
  for(tamper of [0,123]) await assert.rejects(pairOverWifi(ip,"00123456"),/无法验证/);
});

test("reject invalid input locally and explain pairing failures", async t=>{
  let status=200;
  const request=t.mock.method(globalThis,"fetch",async()=>new Response(null,{status}));
  for(const code of ["","1234567","123456789","1234-567a","12-345678","0123456789ABCDEFGHJK"])
    await assert.rejects(pairOverWifi(ip,code),/8 位/);
  for(const address of ["","127.1","256.0.0.0","192.168.01.7","example.com"])
    await assert.rejects(pairOverWifi(address,"00123456"),/IPv4/);
  assert.equal(request.mock.callCount(),0);
  for(const [error,pattern] of [[200,/不完整/],[409,/失效/],[403,/不正确/],[404,/USB/]]) {
    status=error;
    await assert.rejects(pairOverWifi(ip,"00123456"),pattern);
  }
});
