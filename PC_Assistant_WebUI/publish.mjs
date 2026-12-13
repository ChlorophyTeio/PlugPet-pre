import { copyFileSync, existsSync } from "node:fs";
copyFileSync("dist/index.html", "PC_Assistant.html");
if (existsSync("../release")) {
  copyFileSync("dist/index.html", "../release/PC_Assistant.html");
}
