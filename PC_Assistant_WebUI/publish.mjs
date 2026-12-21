import { copyFileSync, existsSync } from "node:fs";
copyFileSync("dist/index.html", "PC_Assistant.html");
if (existsSync("../release")) {
  copyFileSync("dist/index.html", "../release/PC_Assistant.html");
}

if (existsSync("../release/PlugPetWeb.exe")) {
  const {readFileSync,writeFileSync} = await import("node:fs");
  const {createHash} = await import("node:crypto");
  const read = name => readFileSync("../release/" + name);
  const digest = bytes => createHash("sha256").update(bytes).digest("hex");
  const html = read("PC_Assistant.html");
  const version = html.toString().match(/name="plugpet-version" content="([0-9]{6})"/)?.[1];
  if (!version) throw Error("Missing YYMMNN WebUI version");
  writeFileSync("../release/manifest.json", JSON.stringify({
    version, hostApi: 1, htmlSha256: digest(html),
    hostSha256: digest(read("PlugPetWeb.exe")),
    firmwareSha256: digest(read("ESP_Firmware/firmware.bin"))
  }, null, 2) + "\n");
}
