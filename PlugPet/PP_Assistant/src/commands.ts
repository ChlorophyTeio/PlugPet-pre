/** 画布资源显示指令的结构化编辑模型。命令中的 x/y 是 240×240 屏幕像素。 */
export type CommandKind = "anim" | "img" | "ui" | "clear";
export type ClearTarget = "ui" | "anim" | "img" | "all";

export interface CommandDraft {
  kind: CommandKind;
  index: number;
  /** null = 设备默认位置（动画/图片居中，或图片配置位置）。 */
  x: number | null;
  y: number | null;
  overlay: boolean;
  mirror: "" | "x" | "y" | "xy";
  loops: number;
  /** -1 = 不指定。 */
  stopFrame: number;
  cleanFrame: number;
  reportBack: boolean;
  /** 运行时图片缩放；0 = 配置尺寸或原图。 */
  width: number;
  height: number;
  level: 0 | 1;
  /** 仅 kind=clear：隐藏哪一类画面。不会卸载资源或删除动态组件。 */
  clearTarget: ClearTarget;
}

const limits: Record<Exclude<CommandKind, "clear">, number> = { anim: 16, img: 8, ui: 8 };

export function defaultCommand(
  kind: CommandKind,
  index: number,
): CommandDraft {
  return {
    kind,
    index,
    x: kind === "ui" ? 0 : null,
    y: kind === "ui" ? 0 : null,
    overlay: false,
    mirror: "",
    loops: 0,
    stopFrame: -1,
    cleanFrame: -1,
    reportBack: false,
    width: 0,
    height: 0,
    level: kind === "ui" ? 1 : 0,
    clearTarget: "all",
  };
}

function integer(s: string): number | null {
  if (!/^-?\d+$/.test(s)) return null;
  const n = Number(s);
  return Number.isSafeInteger(n) ? n : null;
}

function flag(s: string): boolean | null {
  if (["1", "on", "true", "yes", "ov", "overlay"].includes(s.toLowerCase()))
    return true;
  if (["0", "off", "false", "no", "n"].includes(s.toLowerCase()))
    return false;
  return null;
}

/**
 * 生成完整参数（ov 总是显式给出）：ov=1 保留已有层并叠加，ov=0 替换。
 * 不带 ov 的旧指令仍由固件按原有图层规则解释。
 */
export function buildCommand(d: CommandDraft): string {
  if (d.kind === "clear") return `clr:${d.clearTarget}`;
  const ov = d.overlay ? "1" : "0";
  if (d.kind === "anim")
    return (
      `sa:${d.index},${d.x ?? ""},${d.y ?? ""},${d.mirror},${d.loops},` +
      `${d.stopFrame < 0 ? "" : d.stopFrame},` +
      `${d.cleanFrame < 0 ? "" : d.cleanFrame},` +
      `${d.reportBack ? "b" : "0"},${ov}`
    );
  if (d.kind === "img")
    return `pl:img,${d.index},${d.x ?? ""},${d.y ?? ""},${d.width},${d.height},${d.mirror},${ov}`;
  return `su:${d.index},${d.level},${ov},${d.x ?? 0},${d.y ?? 0}`;
}

/** 只解析编辑器生成的三种显示指令；其它合法串口命令保留为原始文本。 */
export function parseCommand(
  raw: string,
): { draft: CommandDraft; explicitOverlay: boolean } | null {
  const text = raw.trim();
  if (/^clr:/i.test(text)) {
    const target = text.slice(4).trim().toLowerCase();
    if (!["ui", "anim", "img", "all"].includes(target)) return null;
    return {
      draft: { ...defaultCommand("clear", 0), clearTarget: target as ClearTarget },
      explicitOverlay: false,
    };
  }
  if (/^sa:/i.test(text)) {
    const f = text.slice(3).split(",").map((v) => v.trim());
    if (f.length < 1 || f.length > 9) return null;
    const index = integer(f[0]);
    if (index === null || index < 0 || index >= limits.anim) return null;
    const d = defaultCommand("anim", index);
    if (f[1]) {
      const x = integer(f[1]);
      if (x === null || x < -240 || x >= 240) return null;
      d.x = x === -1 ? null : x;
    }
    if (f[2]) {
      const y = integer(f[2]);
      if (y === null || y < -240 || y >= 240) return null;
      d.y = y === -1 ? null : y;
    }
    if (f[3]) {
      if (!/^(x|y|xy)$/i.test(f[3])) return null;
      d.mirror = f[3].toLowerCase() as CommandDraft["mirror"];
    }
    if (f[4]) {
      const n = integer(f[4]);
      if (n === null || n < 0 || n > 65535) return null;
      d.loops = n;
    }
    if (f[5]) {
      const n = integer(f[5]);
      if (n === null || n < 0) return null;
      d.stopFrame = n;
    }
    if (f[6]) {
      const n = integer(f[6]);
      if (n !== null) {
        if (n < 0) return null;
        d.cleanFrame = n;
      } else {
        if (f.length !== 7) return null;
        const back = flag(f[6]);
        // 固件把第 7 个非数字字段（如 b）视为完成回报。
        d.reportBack = back ?? true;
      }
    }
    if (f[7]) d.reportBack = flag(f[7]) ?? true;
    if (f.length === 9) {
      const ov = flag(f[8]);
      if (ov === null) return null;
      d.overlay = ov;
      return { draft: d, explicitOverlay: true };
    }
    return { draft: d, explicitOverlay: false };
  }
  if (/^pl:img,/i.test(text)) {
    const f = text.slice(7).split(",").map((v) => v.trim());
    if (f.length !== 7) return null;
    const index = integer(f[0]);
    if (index === null || index < 0 || index >= limits.img) return null;
    const d = defaultCommand("img", index);
    if (f[1]) {
      const n = integer(f[1]);
      if (n === null || n < -240 || n >= 240) return null;
      d.x = n;
    }
    if (f[2]) {
      const n = integer(f[2]);
      if (n === null || n < -240 || n >= 240) return null;
      d.y = n;
    }
    for (const [key, max] of [
      ["width", 240],
      ["height", 240],
    ] as const) {
      if (f[key === "width" ? 3 : 4]) {
        const n = integer(f[key === "width" ? 3 : 4]);
        if (n === null || n < 0 || n > max) return null;
        d[key] = n;
      }
    }
    if (f[5] && !/^(x|y|xy)$/i.test(f[5])) return null;
    if (f[5]) d.mirror = f[5].toLowerCase() as CommandDraft["mirror"];
    const ov = flag(f[6]);
    if (ov === null) return null;
    d.overlay = ov;
    return { draft: d, explicitOverlay: true };
  }
  if (/^su:/i.test(text)) {
    const f = text.slice(3).split(",").map((v) => v.trim());
    if (f.length < 1 || f.length > 5) return null;
    const index = integer(f[0]);
    if (index === null || index < 0 || index >= limits.ui) return null;
    const d = defaultCommand("ui", index);
    if (f.length >= 2) {
      if (f[1] !== "0" && f[1] !== "1") return null;
      d.level = Number(f[1]) as 0 | 1;
    }
    if (f.length >= 3) {
      const ov = flag(f[2]);
      if (ov === null) return null;
      d.overlay = ov;
    }
    if (f.length >= 4 && f[3]) {
      const x = integer(f[3]);
      if (x === null || x < -240 || x >= 240) return null;
      d.x = x;
    }
    if (f.length >= 5 && f[4]) {
      const y = integer(f[4]);
      if (y === null || y < -240 || y >= 240) return null;
      d.y = y;
    }
    return { draft: d, explicitOverlay: f.length >= 3 };
  }
  return null;
}

/** 无法解析的显示指令给出提示；普通串口指令和旧版预载命令仍可原样发送。 */
export function rawCommandError(raw: string): string {
  const text = raw.trim();
  if (!text) return "";
  if (/^clr:/i.test(text)) {
    return parseCommand(text) ? "" : "清除范围无效，请选择 ui、anim、img 或 all";
  }
  const anim = /^sa:\d+(?:\D|$)/i.test(text);
  const ui = /^su:\d+(?:\D|$)/i.test(text);
  const image = /^pl:img,\d+,/i.test(text);
  if (!anim && !ui && !image) return "";
  return parseCommand(text)
    ? ""
    : "显示指令的参数不完整或超出范围，请检查编号、X/Y、尺寸、播放参数和叠加开关";
}

/** 检查编辑器草稿，返回错误文本，空串代表有效。 */
export function draftError(d: CommandDraft): string {
  if (d.kind === "clear")
    return ["ui", "anim", "img", "all"].includes(d.clearTarget)
      ? ""
      : "清除范围无效";
  if (!Number.isInteger(d.index) || d.index < 0 || d.index >= limits[d.kind])
    return "资源编号超出范围";
  const xy = [d.x, d.y];
  if (xy.some((v) => v !== null && (!Number.isInteger(v) || v < -240 || v >= 240)))
    return "X/Y 需为 -240 到 239 的整数";
  if (!Number.isInteger(d.loops) || d.loops < 0 || d.loops > 65535)
    return "播放次数需为 0–65535（0 为循环）";
  if (!Number.isInteger(d.stopFrame) || d.stopFrame < -1)
    return "停止帧需为 -1（关闭）或非负整数";
  if (!Number.isInteger(d.cleanFrame) || d.cleanFrame < -1)
    return "清除帧需为 -1（关闭）或非负整数";
  if (
    [d.width, d.height].some(
      (v) => !Number.isInteger(v) || v < 0 || v > 240,
    )
  )
    return "图片宽高需为 0（保持原始）或 1–240";
  if ((d.width > 0 && d.height === 0) || (d.width === 0 && d.height > 0))
    return "图片缩放请同时填写宽和高，或都填 0 保持比例原值";
  if (!["x", "y", "xy"].includes(d.mirror) && d.mirror !== "")
    return "镜像方向无效";
  if (d.reportBack && d.kind !== "anim") return "只有动画支持完成回报";
  if (d.reportBack && d.loops === 0) return "完成回报需要有限播放次数";
  if (d.kind === "ui" && d.level !== 0 && d.level !== 1)
    return "界面层级只能为 0 或 1";
  return "";
}
