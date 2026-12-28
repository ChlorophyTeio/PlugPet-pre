import test from "node:test";
import assert from "node:assert/strict";
import { autoIndexResources, describeIndex } from "../src/resourceIndex.ts";
import { parseConfig, crc } from "../src/workspace.ts";
import { compareCardFiles, comparisonCounts, localHashCandidates } from "../src/storageCompare.ts";
import { hashLocalFiles, readDeviceFiles, readFolderFiles } from "../src/cardAudit.ts";

const base = [
  "[ui:0]", "name=web0", "dir=ui/web0.txt", "lv=1", "",
  "[anim:0]", "name=Image_1450210700777617", "dir=anim/web_0_Image_1450210700777617",
  "frames=2", "t=50", "",
  "[system]", "mirror=", "",
  "[event]", "upSD=[su:0]", "touchMD=[sa:0]", "",
].join("\r\n");

const assetFiles = [
  "ui/web0.txt",
  "anim/web_0_Image_1450210700777617/web_0_Image_1450210700777617_0.espimg",
  "anim/web_0_Image_1450210700777617/web_0_Image_1450210700777617_1.espimg",
  ...Array.from({ length: 44 }, (_, i) => `anim/web_1_tt/web_1_tt_${i}.espimg`).reverse(),
  "images/badge.espimg",
  "ui/fresh.txt",
  "ui/ignored.json",
  "anim/loose.espimg",
  "anim/../escape.txt",
];

test("new exported animation and other card resources get free indexes without duplicates", () => {
  const result = autoIndexResources(base, assetFiles);
  assert.deepEqual(result.added, [
    { kind: "anim", id: 1, name: "web_1_tt", path: "anim/web_1_tt", frames: 44, start: 0 },
    { kind: "img", id: 0, name: "badge", path: "images/badge.espimg" },
    { kind: "ui", id: 1, name: "fresh", path: "ui/fresh.txt" },
  ]);
  assert.match(describeIndex(result.added), /web_1_tt/);
  assert.match(result.text, /\r\n\[anim:1\]\r\nname=web_1_tt\r\ndir=anim\/web_1_tt\r\nframes=44\r\nstart=0\r\nt=100\r\n/);
  assert.match(result.text, /\[img:0\]\r\nname=badge\r\ndir=images\/badge\.espimg/);
  assert.match(result.text, /\[ui:1\]\r\nname=fresh\r\ndir=ui\/fresh\.txt\r\nlv=1/);
  assert.equal((result.text.match(/\[anim:0\]/g) || []).length, 1);
  const cfg = parseConfig(result.text);
  assert.deepEqual(cfg.resources.filter((r) => r.kind === "anim").map((r) => r.id), [0, 1]);
  assert.deepEqual(cfg.resources.filter((r) => r.kind === "ui").map((r) => r.id), [0, 1]);
  assert.equal(cfg.actions("upSD")[0], "su:0");
  assert.equal(cfg.actions("touchMD")[0], "sa:0");
  assert.equal(autoIndexResources(result.text, assetFiles).text, result.text);
});

test("automatic indexing respects occupied slots limits and leaves unchanged configs byte-identical", () => {
  const full = ["[system]", "", ...Array.from({ length: 16 }, (_, i) => [`[anim:${i}]`, `dir=anim/old${i}`, "frames=1", ""].join("\r\n"))].join("\r\n");
  const result = autoIndexResources(full, ["anim/new/new_0.espimg", "ui/a.txt", "ui/b.txt", ...Array.from({ length: 10 }, (_, i) => `ui/u${i}.txt`)]);
  assert.equal(result.added.some((r) => r.kind === "anim"), false);
  assert.equal(result.added.filter((r) => r.kind === "ui").length, 8);
  assert.equal(autoIndexResources(base, ["ui/web0.txt", "ui/notes.txt.bak"]).text, base);
  assert.equal(autoIndexResources(base, []).text, base);
});

test("compare distinguishes identical, changed, one-sided and unverified files", () => {
  const local = [
    { path: "anim/a/a_0.espimg", size: 3, sum: "00112233" },
    { path: "anim/a/a_1.espimg", size: 3, sum: "00112233" },
    { path: "config.txt", size: 7, sum: "aabbccdd" },
    { path: "only-local.txt", size: 1, sum: "00000000" },
    { path: "images/ine.espimg", size: 2 },
    { path: "images/sized.espimg", size: 4, sum: "aaaaaaaa" },
    { path: "System Volume Information/WPSettings.dat", size: 12, sum: "00000000" },
  ];
  const remote = [
    { path: "ANIM/A/A_0.espimg", size: 3, sum: "00112233" },
    { path: "anim/a/a_1.espimg", size: 3, sum: "ffffffff" },
    { path: "config.txt", size: 8, sum: "aabbccdd" },
    { path: "only-remote.txt", size: 1, sum: "00000000" },
    { path: "images/ine.espimg", size: 2, sum: "01020304" },
    { path: "images/sized.espimg", size: 4, sum: "bbbbbbbb" },
    { path: "System Volume Information/IndexerVolumeGuid", size: 76, sum: "12345678" },
    { path: "$RECYCLE.BIN/desktop.ini", size: 22, sum: "12345678" },
  ];
  const rows = compareCardFiles(local, remote);
  assert.deepEqual(rows.map((r) => [r.path, r.state]), [
    ["anim/a/a_0.espimg", "same"],
    ["anim/a/a_1.espimg", "changed"],
    ["config.txt", "changed"],
    ["images/ine.espimg", "unverified"],
    ["images/sized.espimg", "changed"],
    ["only-local.txt", "local-only"],
    ["only-remote.txt", "device-only"],
  ]);
  assert.deepEqual(comparisonCounts(rows), { same: 1, changed: 3, localOnly: 1, deviceOnly: 1, unverified: 1 });
  assert.deepEqual(localHashCandidates(local, remote), ["images/ine.espimg"]);
});

test("card audit recursively stats only device files and hashes matching local files in batches", async () => {
  const entries = {
    "": [{ name: "anim", folder: true }, { name: "config.txt", folder: false }, { name: "System Volume Information", folder: true }],
    anim: [{ name: "a", folder: true }, { name: "empty.txt", folder: false }],
    "anim/a": [{ name: "a_0.espimg", folder: false }, { name: "a_1.espimg", folder: false }],
  };
  const sums = { "config.txt": ["2", "aabbccdd"], "anim/a/a_0.espimg": ["3", "00112233"], "anim/a/a_1.espimg": ["3", "ffffffff"] };
  const listed = [], stated = [];
  const api = {
    async list(dir) { listed.push(dir); return entries[dir] || []; },
    async stat(path) { stated.push(path); const s = sums[path]; return s ? { size: Number(s[0]), sum: s[1] } : null; },
  };
  const remote = await readDeviceFiles(api, () => {});
  assert.deepEqual(listed, ["", "anim", "anim/a"]);
  assert.deepEqual(stated, ["anim/a/a_0.espimg", "anim/a/a_1.espimg", "anim/empty.txt", "config.txt"]);
  assert.deepEqual(remote.map((r) => r.path), ["anim/a/a_0.espimg", "anim/a/a_1.espimg", "config.txt"]);
  assert.equal(remote.length, 3);
  const local = [
    { path: "anim/a/a_0.espimg", size: 3 },
    { path: "anim/a/a_1.espimg", size: 3 },
    { path: "config.txt", size: 3 },
    { path: "local-only.txt", size: 3 },
    { path: "anim/a/a_2.espimg", size: 3 },
    { path: "same-size-missing-device.txt", size: 3 },
  ];
  const batches = [];
  const hash = await hashLocalFiles(local, localHashCandidates(local, remote), async (paths) => {
    batches.push(paths);
    return paths.map((path) => ({ path, sum: "00000000" }));
  }, () => {}, 2);
  assert.deepEqual(batches, [["anim/a/a_0.espimg", "anim/a/a_1.espimg"]]);
  assert.deepEqual([...hash], [["anim/a/a_0.espimg", "00000000"], ["anim/a/a_1.espimg", "00000000"]]);
  assert.equal(hash.has("local-only.txt"), false);
});

test("browser-selected sdcard folders hash relative paths and skip the selected root", async () => {
  const encoder = new TextEncoder();
  const files = ["alpha", "beta", ".DS_Store"].map((name) => ({ name, bytes: encoder.encode(name) }));
  const result = await readFolderFiles(
    files.map((file) => ({ ...file, arrayBuffer: async () => file.bytes.buffer })),
    (file) => file.name === ".DS_Store" ? "System Volume Information/.DS_Store" : "anim/example/" + file.name,
    (bytes) => crc(bytes),
    () => {},
  );
  assert.deepEqual(result.map((r) => r.path), ["anim/example/alpha", "anim/example/beta"]);
  assert.deepEqual(result.map((r) => r.sum), [crc(new TextEncoder().encode("alpha")), crc(new TextEncoder().encode("beta"))]);
});
