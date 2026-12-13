import { espimg, decodeEspimg } from "./media";
import { crc } from "./workspace";
import type { Project } from "./project";
import type JSZip from "jszip";

export type Assets = Record<string, Uint8Array>;
export const assetPaths = (project: Project) =>
  new Set(project.layers.filter((l) => l.kind === "image").map((l) => l.text));
export function pack(zip: JSZip, p: Project, assets: Assets, prefix = "") {
  for (const path of assetPaths(p))
    if (Object.hasOwn(assets, path)) zip.file(prefix + path, assets[path]);
  return zip;
}
export function toPreview(bytes: Uint8Array) {
  const { w, h, rgba } = decodeEspimg(bytes);
  if (w > 240 || h > 240) throw Error("工程贴图超出屏幕尺寸");
  const c = document.createElement("canvas");
  c.width = w;
  c.height = h;
  c.getContext("2d")!.putImageData(new ImageData(rgba, w, h), 0, 0);
  return c.toDataURL();
}
export function draft(p: Project, assets: Assets) {
  const embedded: Record<string, string> = {};
  for (const path of assetPaths(p)) {
    if (!Object.hasOwn(assets, path)) continue;
    const bytes = assets[path];
    let raw = "";
    for (let i = 0; i < bytes.length; i += 16384)
      raw += String.fromCharCode(...bytes.subarray(i, i + 16384));
    embedded[path] = btoa(raw);
  }
  return JSON.stringify({ ...p, embedded });
}
export async function convert(file: File) {
  let bitmap: ImageBitmap;
  if (/\.espimg$/i.test(file.name)) {
    const { w, h, rgba } = decodeEspimg(
      new Uint8Array(await file.arrayBuffer()),
    );
    bitmap = await createImageBitmap(new ImageData(rgba, w, h));
  } else {
    if (!/\.(png|gif|jpg|jpeg|webp|bmp)$/i.test(file.name))
      throw Error("不支持的图片格式");
    bitmap = await createImageBitmap(file);
  }
  try {
    const ratio = Math.min(1, 240 / bitmap.width, 240 / bitmap.height);
    const canvas = document.createElement("canvas");
    const w = (canvas.width = Math.max(1, Math.round(bitmap.width * ratio))),
      h = (canvas.height = Math.max(1, Math.round(bitmap.height * ratio)));
    const ctx = canvas.getContext("2d")!;
    ctx.drawImage(bitmap, 0, 0, w, h);
    const bytes = espimg(w, h, ctx.getImageData(0, 0, w, h).data);
    return {
      w,
      h,
      bytes,
      path: "images/layer_" + crc(bytes) + ".espimg",
      name: file.name.replace(/\.[^.]+$/, "").slice(0, 32),
    };
  } finally {
    bitmap.close();
  }
}
