import { validResource } from "./files.ts";
import { parseConfig } from "./workspace.ts";
type Resource = ReturnType<typeof parseConfig>["resources"][number];

export type IndexedResource = {
  kind: "anim" | "img" | "ui";
  id: number;
  name: string;
  path: string;
  frames?: number;
  start?: number;
};
export type AutoIndex = { text: string; added: IndexedResource[] };

const limits = { anim: 16, img: 8, ui: 8 } as const;
const rootPattern = {
  anim: /^anim\/.+\.espimg$/,
  img: /^(?:images|img)\/.+\.espimg$/,
  ui: /^ui\/.+\.txt$/,
} as const;

function cleanPath(path: string) {
  return path.replaceAll("\\", "/").replace(/^(?:\.\/)+|\/+$/g, "");
}
function dirname(path: string) {
  return path.slice(0, path.lastIndexOf("/"));
}
function basename(path: string) {
  return path.slice(path.lastIndexOf("/") + 1);
}
function key(path: string) {
  return cleanPath(path).toLowerCase();
}
function resourcePath(resource: Resource) {
  const dir = key(resource.dir || "");
  if (!dir) return "";
  if (resource.kind === "img") {
    if (dir.endsWith(".espimg")) return dir;
    const name = (resource.name || basename(dir)).replace(/\.espimg$/i, "");
    return dir + "/" + name.toLowerCase() + ".espimg";
  }
  return dir;
}
function safePath(file: string) {
  return !file.startsWith("/") && !file.endsWith("/") && !file.toLowerCase().includes("/../");
}

/** Describe card files which are not indexed yet; never mutates config or the card. */
export function autoIndexResources(raw: string, input: readonly string[]): AutoIndex {
  const cfg = parseConfig(raw);
  const files = new Map<string, string>();
  for (const value of input) {
    const path = cleanPath(value);
    if (safePath(path) && validResource(path) && !files.has(key(path)))
      files.set(key(path), path);
  }

  const used = {
    anim: new Set<number>(),
    img: new Set<number>(),
    ui: new Set<number>(),
  };
  const covered = new Set<string>();
  for (const resource of cfg.resources) {
    if (resource.kind !== "anim" && resource.kind !== "img" && resource.kind !== "ui") continue;
    if (Number.isInteger(resource.id)) used[resource.kind].add(resource.id);
    const directory = key(resource.dir || "");
    if (!directory) continue;
    if (resource.kind === "anim") {
      const prefix = (resource.prefix || basename(directory)).toLowerCase();
      covered.add("anim\0" + directory + "\0" + prefix);
    } else {
      const path = resourcePath(resource);
      if (path) covered.add(resource.kind + "\0" + path);
    }
  }

  const additions: IndexedResource[] = [];
  const normalized = [...files.values()].sort((a, b) => a.localeCompare(b, undefined, { numeric: true }));
  for (const path of normalized) {
    if (!path.toLowerCase().startsWith("anim/")) continue;
    const name = basename(path);
    const match = /^(.*)_([0-9]+)\.espimg$/i.exec(name);
    if (!match || !match[1]) continue;
    const directory = dirname(path), prefix = match[1], frame = Number(match[2]);
    const identity = "anim\0" + key(directory) + "\0" + prefix.toLowerCase();
    if (covered.has(identity) || additions.some((r) => key(r.path) === key(directory) && (r.name || "").toLowerCase() === prefix.toLowerCase()))
      continue;
    const frames: number[] = [];
    for (let i = frame; ; i++) {
      if (!files.has(key(directory + "/" + prefix + "_" + i + ".espimg"))) break;
      frames.push(i);
    }
    if (frames.length > 999) frames.length = 999;
    if (used.anim.size >= limits.anim) break;
    let id = 0;
    while (used.anim.has(id)) id++;
    if (id >= limits.anim) break;
    used.anim.add(id);
    covered.add(identity);
    additions.push({ kind: "anim", id, name: prefix, path: directory, frames: frames.length, start: frame });
  }

  for (const path of normalized) {
    const kind = path.toLowerCase().startsWith("ui/") ? "ui" : "img";
    if (!rootPattern[kind].test(path) || path.toLowerCase().startsWith("anim/")) continue;
    const identity = kind + "\0" + key(path);
    if (covered.has(identity) || additions.some((r) => kind === "img" && key(r.path) === key(path))) continue;
    if (used[kind].size >= limits[kind]) continue;
    let id = 0;
    while (used[kind].has(id)) id++;
    if (id >= limits[kind]) continue;
    used[kind].add(id);
    covered.add(identity);
    const name = kind === "ui" ? basename(path).replace(/\.txt$/i, "") : basename(path).replace(/\.espimg$/i, "");
    additions.push({ kind, id, name, path });
  }

  if (!additions.length) return { text: raw, added: [] };
  const eol = raw.includes("\r\n") ? "\r\n" : "\n";
  let out = raw;
  if (out && !out.endsWith("\n")) out += eol;
  if (out) out += eol;
  for (const resource of additions) {
    const label = resource.name.replace(/[\r\n]/g, " ");
    const section = resource.kind === "anim"
      ? `[anim:${resource.id}]\nname=${label}\ndir=${resource.path}\nframes=${resource.frames}\nstart=${resource.start}\nt=100`
      : resource.kind === "img"
        ? `[img:${resource.id}]\nname=${label}\ndir=${resource.path}`
        : `[ui:${resource.id}]\nname=${label}\ndir=${resource.path}\nlv=1`;
    out += section.replaceAll("\n", eol) + eol + eol;
  }
  parseConfig(out);
  return { text: out, added: additions };
}

export function describeIndex(added: readonly IndexedResource[]) {
  if (!added.length) return "";
  return "已自动补入素材索引：" + added.map((r) => r.name).join("、");
}
