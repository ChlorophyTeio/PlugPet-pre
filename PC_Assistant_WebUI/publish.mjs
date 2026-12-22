import { copyFileSync, existsSync } from "node:fs";
copyFileSync("dist/index.html", "PC_Assistant.html");
if (existsSync("../release")) {

  const {readFileSync,writeFileSync} = await import("node:fs");
  const {createHash} = await import("node:crypto");
  const read = name => readFileSync("../release/" + name);
  const digest = bytes => createHash("sha256").update(bytes).digest("hex");
  const html = readFileSync("dist/index.html");
  const version = html.toString().match(/name="plugpet-version" content="([0-9]{6})"/)?.[1];
  if (!version) throw Error("Missing YYMMNN WebUI version");
  const firmware = read("ESP_Firmware/firmware.bin");
  const id = firmware.subarray(48,80).toString().split("\0")[0];
  if (id !== "ppnet-" + version) throw Error("Firmware " + id + " does not match WebUI " + version);
  const host = read("PlugPetWeb.exe");
  copyFileSync("dist/index.html", "../release/PC_Assistant.html");
  writeFileSync("../release/manifest.json", JSON.stringify({
    version, hostApi: 1, htmlSha256: digest(html),
    hostSha256: digest(host),
    firmwareSha256: digest(firmware)
  }, null, 2) + "\n");
}
