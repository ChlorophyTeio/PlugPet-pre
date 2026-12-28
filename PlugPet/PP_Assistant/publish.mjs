import { existsSync, readFileSync, writeFileSync } from "node:fs";
const html = Buffer.from(readFileSync("dist/index.html", "utf8").replace(/\r+\n/g, "\n"));
writeFileSync("PP_Assistant.html", html);
if (existsSync("../../release")) {

  const {createHash} = await import("node:crypto");
  const read = name => readFileSync("../../release/" + name);
  const digest = bytes => createHash("sha256").update(bytes).digest("hex");
  const version = html.toString().match(/name="plugpet-version" content="([0-9]{6})"/)?.[1];
  if (!version) throw Error("Missing YYMMNN WebUI version");
  const firmware = read("PP_Firmware/firmware.bin");
  const id = firmware.subarray(48,80).toString().split("\0")[0];
  if (id !== "ppnet-" + version) throw Error("Firmware " + id + " does not match WebUI " + version);
  const host = read("PlugPet.exe");
  writeFileSync("../../release/PP_Assistant.html", html);
  writeFileSync("../../release/manifest.json", JSON.stringify({
    version, hostApi: 6, htmlSha256: digest(html),
    hostSha256: digest(host),
    firmwareSha256: digest(firmware)
  }, null, 2) + "\n");
}
