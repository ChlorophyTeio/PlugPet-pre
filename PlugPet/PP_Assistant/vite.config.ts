import { defineConfig } from "vite";
import vue from "@vitejs/plugin-vue";
import { viteSingleFile } from "vite-plugin-singlefile";
import { readFileSync } from "node:fs";
const version = readFileSync(new URL("../VERSION", import.meta.url), "utf8").trim();
if (!/^[0-9]{2}(0[1-9]|1[0-2])(0[1-9]|[1-9][0-9])$/.test(version))
  throw Error("Expected YYMMNN in VERSION");
export default defineConfig({
  plugins: [
    vue(),
    { name: "plugpet-version", transformIndexHtml: html => html.replace("__PLUGPET_VERSION__", version) },
    viteSingleFile(),
  ],
  base: "./",
});
