import assert from "node:assert/strict";
import test from "node:test";

test("bridge queues writes, preserves UTF-8 fragments and releases a single lease", async (t) => {
  globalThis.window = new EventTarget();
  globalThis.location = new URL("http://127.0.0.1:8765/");
  const { sharedPort } = await import("../src/bridge.ts");
  const calls = [],
    data = Buffer.from("应答\n");
  let active = 0;
  t.mock.method(globalThis, "fetch", async (url, options) => {
    assert.equal(url, "/bridge");
    const body = JSON.parse(options.body);
    calls.push(body);
    if (body.op === "open") return Response.json({ lease: "session" });
    assert.equal(body.lease, "session");
    if (body.op === "close") return Response.json({ closed: true });
    assert.equal(++active, 1);
    await new Promise((r) => setTimeout(r, 2));
    active--;
    return Response.json({
      data: (body.line === "cn:esp"
        ? data.subarray(0, 2)
        : data.subarray(2)
      ).toString("base64"),
    });
  });
  const bus = await sharedPort("COM7");
  const writer = bus.writable.getWriter(),
    reader = bus.readable.getReader();
  await Promise.all(
    ["cn:esp", "sa:list"].map((s) => writer.write(Buffer.from(s + "\n"))),
  );
  const decoder = new TextDecoder();
  assert.equal(
    decoder.decode((await reader.read()).value, { stream: true }),
    "",
  );
  assert.equal(decoder.decode((await reader.read()).value), "应答\n");
  await reader.cancel();
  await bus.close();
  assert.deepEqual(
    calls.map((c) => c.line || c.op),
    ["open", "cn:esp", "sa:list", "close"],
  );
});

test("prefer the last verified desktop pet over shared system ports", async () => {
  const { preferredPort } = await import("../src/bridge.ts");
  const ports = [{name:"COM1",shared:true},{name:"COM3",shared:true},{name:"COM7",shared:false}];
  assert.equal(preferredPort(ports,"COM7"),"COM7");
  assert.equal(preferredPort(ports,"COM8"),"COM3");
  assert.equal(preferredPort(ports,"COM1"),"COM1");
  assert.equal(preferredPort(ports.slice(0,1),""),"COM1");
  assert.equal(preferredPort([],"COM3"),"");
});
