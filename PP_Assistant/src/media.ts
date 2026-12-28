import { crc, parseConfig } from "./workspace.ts";

export function espimg(w: number, h: number, rgba: Uint8ClampedArray) {
  if (
    ![w, h].every((x) => Number.isInteger(x) && x >= 1 && x <= 240) ||
    rgba.length !== w * h * 4
  )
    throw Error("画幅必须在 1 至 240 像素之间");
  const bytes = new Uint8Array(32 + w * h * 3),
    v = new DataView(bytes.buffer);
  bytes.set([69, 83, 80, 73, 1, 1, 1]);
  v.setUint16(8, w, true);
  v.setUint16(10, h, true);
  v.setUint32(12, bytes.length - 32, true);
  for (let i = 0, j = 32; i < rgba.length; i += 4, j += 3) {
    const rgb =
      ((rgba[i] & 248) << 8) | ((rgba[i + 1] & 252) << 3) | (rgba[i + 2] >> 3);
    v.setUint16(j, rgb);
    bytes[j + 2] = rgba[i + 3];
  }
  v.setUint32(16, parseInt(crc(bytes.subarray(32)), 16), true);
  return bytes;
}
export function planMedia(
  base: string,
  anim: boolean,
  name: string,
  w: number,
  h: number,
  count: number,
  ms: number,
) {
  if (!/^[a-zA-Z0-9_-]{1,24}$/.test(name))
    throw Error("名称限 1–24 位英文、数字、短横线或下划线");
  if (![w, h].every((x) => Number.isInteger(x) && x >= 1 && x <= 240))
    throw Error("宽高须为 1–240 的整数");
  if (
    !Number.isInteger(count) ||
    count < 1 ||
    count > 999 ||
    (!anim && count !== 1)
  )
    throw Error("请选择 1–999 帧");
  if (anim && (!Number.isInteger(ms) || ms < 10 || ms > 60000))
    throw Error("帧间隔须为 10–60000 毫秒");
  const kind = anim ? "anim" : "img",
    limit = anim ? 16 : 8;
  const ids = new Set(
    Array.from(base.matchAll(/^\s*\[(anim|img):(\d+)\]/gim))
      .filter((m) => m[1].toLowerCase() === kind)
      .map((m) => Number(m[2])),
  );
  let id = 0;
  while (ids.has(id)) id++;
  if (id >= limit) throw Error("资源编号已满");
  const stem = "web_" + id + "_" + name,
    dir = anim ? "anim/" + stem : "images/" + stem + ".espimg";
  if (base.toLowerCase().includes(dir.toLowerCase()))
    throw Error("资源路径已存在，请更名");
  const eol = base.includes("\r\n") ? "\r\n" : "\n";
  const section = [
    "[" + kind + ":" + id + "]",
    "name=" + name,
    "dir=" + dir,
    "w=" + w,
    "h=" + h,
    ...(anim ? ["frames=" + count, "t=" + ms] : ["x=0", "y=0"]),
    "",
  ].join(eol);
  const config = base ? base + eol + eol + section : "";
  if (config) parseConfig(config);
  return {
    id,
    section,
    config,
    path: (i: number) => (anim ? dir + "/" + stem + "_" + i + ".espimg" : dir),
  };
}
export function decodeEspimg(bytes: Uint8Array) {
  const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.length);
  if (
    bytes.length < 32 ||
    v.getUint32(0) !== 0x45535049 ||
    bytes[4] !== 1 ||
    bytes[5] > 1 ||
    bytes[6] !== 1
  )
    throw Error("无效的 ESPI 图片头");
  const w = v.getUint16(8, true),
    h = v.getUint16(10, true),
    bpp = 2 + bytes[5],
    n = w * h * bpp;
  if (
    !w ||
    !h ||
    w * h > 4000000 ||
    n !== bytes.length - 32 ||
    n !== v.getUint32(12, true) ||
    parseInt(crc(bytes.subarray(32)), 16) !== v.getUint32(16, true)
  )
    throw Error("ESPIMG 尺寸或校验失败");
  const rgba = new Uint8ClampedArray(w * h * 4);
  for (let i = 32, j = 0; i < bytes.length; i += bpp, j += 4) {
    const rgb = v.getUint16(i);
    rgba[j] = ((rgb >> 11) * 255) / 31;
    rgba[j + 1] = (((rgb >> 5) & 63) * 255) / 63;
    rgba[j + 2] = ((rgb & 31) * 255) / 31;
    rgba[j + 3] = bpp === 3 ? bytes[i + 2] : 255;
  }
  return { w, h, rgba };
}
