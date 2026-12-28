// Store the small editable document separately from its immutable image data.
import type { Project } from "./project";
const prefix = "plugpet.web.v1.picture.";
const encoded = new WeakMap<Uint8Array, string>();
function encode(bytes: Uint8Array) {
  const cached = encoded.get(bytes);
  if (cached) return cached;
  let raw = "";
  for (let i = 0; i < bytes.length; i += 16384)
    raw += String.fromCharCode(...bytes.subarray(i, i + 16384));
  const value = btoa(raw);
  encoded.set(bytes, value);
  return value;
}
export function readDraft(storage: Storage, key: string) {
  const { embedded, mediaKeys, ...project } = JSON.parse(
    storage.getItem(key) || "",
  );
  const images: Record<string, Uint8Array> = {};
  for (const { kind, text } of project.layers) {
    if (kind !== "image" || Object.hasOwn(images, text)) continue;
    const id = mediaKeys?.[text];
    const value = id ? storage.getItem(prefix + id) : embedded?.[text];
    if (id && !value) throw Error("图片缓存缺失");
    if (value)
      images[text] = Uint8Array.from(atob(value), (c) => c.charCodeAt(0));
  }
  return { project, images };
}
export function writeDraft(
  storage: Storage,
  key: string,
  p: Project,
  assets: Record<string, Uint8Array>,
) {
  let prev: Record<string, string> = {};
  try {
    prev = JSON.parse(storage.getItem(key) || "{}")?.mediaKeys || {};
  } catch {
    /* Allow saving over a malformed draft. */
  }
  const mediaKeys: Record<string, string> = {};
  const added: string[] = [];
  try {
    for (const { kind, text } of p.layers) {
      if (kind !== "image" || !Object.hasOwn(assets, text) || mediaKeys[text])
        continue;
      const value = encode(assets[text]);
      let id = prev[text];
      if (!id || storage.getItem(prefix + id) !== value) {
        id = Array.from(crypto.getRandomValues(new Uint32Array(4))).join("-");
        storage.setItem(prefix + id, value);
        added.push(id);
      }
      mediaKeys[text] = id;
    }
    storage.setItem(key, JSON.stringify({ ...p, mediaKeys }));
  } catch (err) {
    for (const id of added) storage.removeItem(prefix + id);
    throw err;
  }
  for (const [path, id] of Object.entries(prev))
    if (mediaKeys[path] !== id) storage.removeItem(prefix + id);
}
