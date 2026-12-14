import test from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import {
  ConfigTimeout,
  configReply,
  matchesReply,
  parseConfig,
  checkCommand,
  crc,
  readDevice,
  writeDevice,
  events,
} from "../src/workspace.ts";
const noop = () => {};
test("edit only startup event in TF config", () => {
  const text = readFileSync(
    new URL("../../release/sdcard/config.txt", import.meta.url),
    "utf8",
  ).replace(/\r?\n/g, "\r\n");
  const cfg = parseConfig(text);
  assert(cfg.resources.some((r) => r.kind === "anim"));
  assert.equal(
    cfg.update("upSD", ["sa:0", "su:2"]),
    text.replace("upSD=[sa:0]", "upSD=[sa:0],[su:2]"),
  );
  assert.equal(new Set(events.map((e) => e.id)).size, 13);
  assert.throws(() => cfg.update("upSD", Array(5).fill("sa:1")));
  assert.throws(() => checkCommand("中".repeat(27)));
  assert.throws(() => parseConfig("[event]\nupSD=[bad"));
});
test("64 KiB UTF-8 transfer with exact offsets and CRC", async () => {
  assert.equal(crc(Buffer.from("123456789")), "cbf43926");
  const text = "[event]\n#中文".padEnd(65532, "x"),
    data = Buffer.from(text),
    sum = crc(data);
  assert.equal(data.length, 65536);
  let received = "";
  const ask = async (cmd) => {
    const [op, arg, hex] = cmd.split(",");
    if (op === "cfg:read")
      return [
        "cfg:file",
        data.length,
        sum,
        arg,
        data.subarray(+arg, +arg + 96).toString("hex"),
      ].join(",");
    if (op === "cfg:begin") assert.equal(cmd, "cfg:begin,65536," + sum);
    else if (op === "cfg:data") {
      assert.equal(+arg, received.length / 2);
      received += hex;
    } else {
      assert.equal(cmd, "cfg:end");
      return "cfg:ok";
    }
    return "cfg:ack," + received.length / 2;
  };
  await writeDevice(await readDevice(ask, noop), ask, noop);
  assert.equal(received, data.toString("hex"));
});
test("reject truncated, corrupt and out-of-order responses and stop on interruption", async () => {
  for (const msg of [
    "cfg:file,1,00000000,0,0",
    "cfg:file,1,00000000,0,00",
    "cfg:file,1,00000000,1,00",
  ])
    await assert.rejects(readDevice(async () => msg, noop));
  for (const fail of [
    () => "cfg:ack,1",
    () => {
      throw Error("timeout");
    },
  ]) {
    const sent = [];
    await assert.rejects(
      writeDevice(
        "[event]",
        async (cmd) => {
          sent.push(cmd);
          return sent.length === 1 ? "cfg:ack,0" : fail();
        },
        noop,
      ),
    );
    assert.equal(sent.length, 2);
  }
});

test("filter stale serial replies and recover a lost read block", async () => {
  assert.equal(configReply("log cfg:ack,96\x1b[0m"), "cfg:ack,96");
  assert.equal(configReply("cfg:read,0"), undefined);
  assert.equal(matchesReply("cfg:data,96,aaaa", "cfg:ack,96"), false);
  assert.equal(matchesReply("cfg:data,96,aaaa", "cfg:ack,98"), true);
  const calls = [];
  await assert.rejects(
    readDevice(async (cmd) => {
      calls.push(cmd);
      if (cmd === "cfg:read,0") return "cfg:file,2,00000000,0,61";
      throw new ConfigTimeout("lost");
    }, noop),
    ConfigTimeout,
  );
  assert.deepEqual(calls, [
    "cfg:read,0",
    "cfg:read,1",
    "cfg:read,0",
    "cfg:read,1",
  ]);
});

test("expired read cursor restarts once from zero, never retry writes", async () => {
  const calls = [];
  await assert.rejects(readDevice(async cmd => {
    calls.push(cmd);
    return cmd === "cfg:read,0" ? "cfg:file,2,00000000,0,61" : "cfg:err,offset";
  }, noop), /偏移 1/);
  assert.deepEqual(calls, ["cfg:read,0","cfg:read,1","cfg:read,0","cfg:read,1"]);
  let writes = 0;
  await assert.rejects(writeDevice("[event]", async () => {
    writes++;
    return "cfg:err,offset";
  }, noop));
  assert.equal(writes, 1);
});
