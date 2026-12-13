import type { Layer } from "./project";
export type Corner = "nw" | "ne" | "sw" | "se";
export const corners: Corner[] = ["nw", "ne", "sw", "se"];
export function snapAxis(
  pos: number,
  size: number,
  zoom: number,
  enabled: boolean,
) {
  const max = 240 - size;
  const value = Math.round(Math.min(max, Math.max(0, pos)));
  const center = Math.floor(max / 2);
  const aligned =
    enabled &&
    Math.abs(pos - center) * zoom <= 5 &&
    value !== 0 &&
    value !== max;
  return { value: aligned ? center : value, aligned };
}
export function resize(
  l: Layer,
  corner: Corner,
  dx: number,
  dy: number,
  ratio: boolean,
) {
  const west = corner.endsWith("w"),
    north = corner.startsWith("n");
  const maxW = west ? l.x + l.w : 240 - l.x,
    maxH = north ? l.y + l.h : 240 - l.y;
  let w = l.w + (west ? -dx : dx),
    h = l.h + (north ? -dy : dy);
  const min = l.kind === "line" || l.kind === "arc" ? Math.max(1, l.radius) : 1;
  if (ratio) {
    const scale = Math.max(
      min / l.w,
      min / l.h,
      Math.min(
        maxW / l.w,
        maxH / l.h,
        (l.w * w + l.h * h) / (l.w * l.w + l.h * l.h),
      ),
    );
    w = l.w * scale;
    h = l.h * scale;
  }
  w = Math.min(maxW, Math.max(min, Math.round(w)));
  h = Math.min(maxH, Math.max(min, Math.round(h)));
  const text =
    l.kind === "line" && /^\d+,\d+(;\d+,\d+)+$/.test(l.text)
      ? l.text
          .split(";")
          .map((pair) => {
            const [x, y] = pair.split(",").map(Number);
            return [
              Math.round((x * (w - 1)) / Math.max(1, l.w - 1)),
              Math.round((y * (h - 1)) / Math.max(1, l.h - 1)),
            ].join(",");
          })
          .join(";")
      : l.text;
  return {
    x: west ? l.x + l.w - w : l.x,
    y: north ? l.y + l.h - h : l.y,
    w,
    h,
    text,
  };
}
