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
export type FrameTiming = {
  frame: number;
  cycle: number;
  withinMs: number;
  totalMs: number;
};

/**
 * 从 GIF 的 Graphic Control Extension 读取原始帧延时，避免浏览器把很短或
 * 为 0 的延时统一“修正”为 100 ms。返回值与图像帧一一对应；不是有效 GIF
 * 或数据截断时返回空数组，由调用方退回 ImageDecoder 的时长。
 */
export function gifFrameTimes(data: ArrayBuffer | Uint8Array): number[] {
  const b = data instanceof Uint8Array ? data : new Uint8Array(data);
  if (b.length < 13 || String.fromCharCode(...b.subarray(0, 6)).match(/^GIF8[79]a$/) === null)
    return [];
  let p = 13;
  if (b[10] & 0x80) p += 3 * (1 << ((b[10] & 7) + 1));
  const times: number[] = [];
  let delay = 100;
  function skipBlocks() {
    while (p < b.length) {
      const n = b[p++];
      if (!n) return true;
      if (p + n > b.length) return false;
      p += n;
    }
    return false;
  }
  while (p < b.length) {
    const marker = b[p++];
    if (marker === 0x3b) return times;
    if (marker === 0x21) {
      if (p >= b.length) return [];
      const label = b[p++];
      if (label === 0xf9) {
        // block size 4 + packed + delay(centiseconds) + transparent color + terminator
        if (p + 5 >= b.length || b[p] !== 4) return [];
        const centiseconds = b[p + 2] | (b[p + 3] << 8);
        // 固件的下限是 10 ms；GIF 的 0 延时按“尽快”取最小值。
        delay = Math.min(60000, Math.max(10, centiseconds * 10));
      }
      if (!skipBlocks()) return [];
    } else if (marker === 0x2c) {
      if (p + 9 > b.length) return [];
      const flags = b[p + 8];
      p += 9;
      if (flags & 0x80) {
        p += 3 * (1 << ((flags & 7) + 1));
        if (p > b.length) return [];
      }
      if (p >= b.length) return [];
      p++; // LZW minimum code size
      if (!skipBlocks()) return [];
      times.push(delay);
      delay = 100;
    } else return [];
  }
  return []; // 没有 trailer 的截断 GIF
}

/** 按累计时长定位应显示的原素材帧；时间轴与显示帧率无关。 */
export function frameAt(elapsedMs: number, durations: number[]): FrameTiming {
  if (
    !durations.length ||
    durations.some((d) => !Number.isInteger(d) || d < 1 || d > 60000)
  )
    throw Error("逐帧时长须为 1–60000 毫秒的整数");
  const totalMs = durations.reduce((a, b) => a + b, 0);
  const at = Math.max(0, elapsedMs),
    cycle = Math.floor(at / totalMs),
    withinMs = at - cycle * totalMs;
  let end = 0;
  for (let frame = 0; frame < durations.length; frame++) {
    end += durations[frame];
    if (withinMs < end)
      return { frame, cycle, withinMs, totalMs };
  }
  return {
    frame: durations.length - 1,
    cycle,
    withinMs,
    totalMs,
  };
}

/**
 * 把逐帧时长编码为可续行的 `frame_ms=` 配置。连续相同值用 `<ms>x<次数>`
 * 压缩；每行保持在上位机、固件共用的 512 字节行长限制之内。
 */
export function encodeFrameTimes(durations: number[], budget = 480) {
  if (
    !durations.length ||
    durations.length > 999 ||
    durations.some(
      (d) => !Number.isInteger(d) || d < 10 || d > 60000,
    ) ||
    !Number.isInteger(budget) ||
    budget < 32
  )
    throw Error("帧时间轴须为 1–999 帧、每帧 10–60000 毫秒");
  const tokens: string[] = [];
  for (let i = 0; i < durations.length; ) {
    let end = i + 1;
    while (end < durations.length && durations[end] === durations[i]) end++;
    const repeat = end - i;
    tokens.push(durations[i] + (repeat > 1 ? "x" + repeat : ""));
    i = end;
  }
  const lines: string[] = [];
  let line = "";
  for (const token of tokens) {
    const next = line ? line + "," + token : token;
    if (line && "frame_ms=".length + next.length > budget) {
      lines.push("frame_ms=" + line);
      line = token;
    } else line = next;
  }
  if (line) lines.push("frame_ms=" + line);
  return lines;
}

export function planMedia(
  base: string,
  anim: boolean,
  name: string,
  w: number,
  h: number,
  count: number,
  ms: number,
  durations?: number[],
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
  if (durations !== undefined) {
    if (!anim) throw Error("只有动画可以保存逐帧时长");
    if (
      durations.length !== count ||
      durations.some(
        (d) => !Number.isInteger(d) || d < 10 || d > 60000,
      )
    )
      throw Error("逐帧时长数量须与帧数相同，每帧 10–60000 毫秒");
  }
  const timeline = durations ? durations.slice() : undefined;
  const fixedMs = timeline
    ? Math.round(timeline.reduce((a, b) => a + b, 0) / timeline.length)
    : ms;
  const variable = !!timeline && timeline.some((d) => d !== fixedMs);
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
    ...(anim
      ? [
          "frames=" + count,
          "t=" + fixedMs,
          ...(variable ? encodeFrameTimes(timeline!) : []),
        ]
      : ["x=0", "y=0"]),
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
