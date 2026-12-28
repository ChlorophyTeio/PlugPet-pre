import test from "node:test";
import assert from "node:assert/strict";
import {
  deviceFirmwareVersion,
  selectFirmwareRelease,
  selectWebUiRelease,
  tagVersion,
} from "../src/updateSelection.ts";

const release = (tag, prerelease, assets = []) => ({
  tag_name: tag,
  draft: false,
  prerelease,
  published_at: "2026-12-20T00:00:00Z",
  assets,
});
const page = { name: "manifest.json", size: 100, digest: "sha256:ok" };
const bin = { name: "firmware.bin", size: 1346784, digest: "sha256:ok" };

test("select newest compatible WebUI and firmware from both channels", () => {
  assert.equal(tagVersion("firmware-pre-261205"), "261205");
  assert.equal(tagVersion("firmware-main-261205"), "261205");
  assert.equal(tagVersion("firmware-main-26120"), "");
  assert.equal(deviceFirmwareVersion("ppnet-261204"), "261204");
  assert.equal(deviceFirmwareVersion("ppnet-3.2"), "");
  const list = [
    release("firmware-main-261203", false, [page, bin]),
    release("firmware-main-261205", false, [page]),
    release("firmware-pre-261205", true, [page, { ...bin, size: 1400000 }]),
    release("firmware-main-261204", false, [page, bin]),
    release("firmware-main-261206", false, [page, bin]),
    release("firmware-main-261207", false, [{ ...bin, digest: "" }]),
    release("firmware-main-261299", true, [page, bin]),
  ];
  assert.equal(selectWebUiRelease(list, "main").tag_name, "firmware-main-261206");
  assert.equal(selectWebUiRelease(list, "pre").tag_name, "firmware-main-261206");
  assert.equal(selectFirmwareRelease(list, "main").tag_name, "firmware-main-261206");
  assert.equal(selectFirmwareRelease(list, "pre").tag_name, "firmware-main-261206");
  assert.equal(
    selectFirmwareRelease([release("firmware-main-261298", false, [page, { ...bin, size: 0x1f0001 }])], "main"),
    undefined,
  );
});

test("same-number stable release wins on pre, drafts and malformed channels ignored", () => {
  const list = [
    release("firmware-pre-261205", true, [page, bin]),
    release("firmware-main-261205", false, [page, bin]),
    { ...release("firmware-main-261208", false, [page, bin]), draft: true },
    release("firmware-pre-261207", false, [page, bin]),
  ];
  assert.equal(selectFirmwareRelease(list, "pre").tag_name, "firmware-main-261205");
  assert.equal(selectFirmwareRelease(list, "main").tag_name, "firmware-main-261205");
  assert.equal(selectWebUiRelease([], "pre"), undefined);
});
