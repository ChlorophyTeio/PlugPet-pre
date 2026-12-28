import {
  canSignal,
  signalAllows,
  signalById,
  signalTemplateError,
  type SignalId,
} from "./signals.ts";

export const kinds = [
  "label",
  "rect",
  "bar",
  "button",
  "image",
  "arc",
  "line",
] as const;
export type Kind = (typeof kinds)[number];
export const mirrors = ["", "x", "y", "xy"] as const;
export type Mirror = (typeof mirrors)[number];
export function validBinding(value: unknown): value is string {
  return (
    typeof value === "string" &&
    /^[014589],(?:toggle|sa:(?:stop|[0-9]|1[0-5])|su:[0-7])$/.test(value) &&
    !/[\r\n]/.test(value)
  );
}
export type Layer = {
  bind?: string;
  name: string;
  kind: Kind;
  x: number;
  y: number;
  w: number;
  h: number;
  bg: string;
  color: string;
  text: string;
  signal?: SignalId;
  rotate: number;
  mirror: Mirror;
  font: number;
  radius: number;
  value: number;
  hidden: boolean;
  locked: boolean;
};
export type Project = { version: 1; name: string; bg: string; layers: Layer[] };
export const names = {
  label: "文本",
  rect: "矩形",
  bar: "进度条",
  button: "按钮",
  image: "图片",
  arc: "圆弧",
  line: "折线",
};
export const fonts = [14, 16, 20, 24, 28, 32];
export function make(kind: Kind, props: Partial<Layer> = {}): Layer {
  return {
    kind,
    name: names[kind],
    x: 60,
    y: 96,
    w: 120,
    h: kind === "bar" ? 12 : 48,
    bg: kind === "bar" ? "#dddafa" : "#7663ed",
    color:
      kind === "label" ? "#272343" : kind === "bar" ? "#624ce1" : "#ffffff",
    text:
      kind === "image"
        ? ""
        : kind === "line"
          ? "2,40;50,6;116,40"
          : names[kind],
    font: 20,
    radius: kind === "line" ? 2 : kind === "arc" ? 8 : 10,
    ...(kind === "arc" ? { w: 96, h: 96 } : {}),
    value: 65,
    rotate: 0,
    mirror: "",
    hidden: false,
    locked: false,
    ...props,
  };
}
export function example(): Project {
  const rect = (
    name: string,
    x: number,
    y: number,
    w: number,
    h: number,
    bg: string,
    radius = 10,
  ) => make("rect", { name, x, y, w, h, bg, radius });
  return {
    version: 1,
    name: "晚安小助手",
    bg: "#e6e2ff",
    layers: [
      rect("耳朵 L", 53, 35, 28, 50, "#8170e7", 14),
      rect("耳朵 R", 159, 35, 28, 50, "#8170e7", 14),
      rect("耳机", 21, 79, 198, 45, "#927df8", 16),
      rect("外壳", 30, 48, 180, 102, "#ffffff", 43),
      rect("面罩", 40, 58, 160, 82, "#242139", 35),
      rect("左眼", 78, 81, 13, 30, "#71f5d0", 7),
      rect("右眼", 149, 81, 13, 30, "#71f5d0", 7),
      rect("脸颊 L", 60, 109, 15, 6, "#ff9db5"),
      rect("脸颊 R", 165, 109, 15, 6, "#ff9db5"),
      rect("微笑", 111, 111, 18, 5, "#71f5d0"),
      make("label", {
        name: "时间",
        text: "%H:%M",
        signal: "clock",
        x: 40,
        y: 154,
        w: 160,
        h: 44,
        font: 32,
      }),
      make("label", {
        name: "日期",
        text: "%m / %d",
        signal: "clock",
        x: 50,
        y: 198,
        w: 140,
        h: 22,
        font: 14,
        color: "#72689d",
      }),
    ],
  };
}
export function validate(p: Project) {
  const color = (s: string) =>
    typeof s === "string" && /^#[0-9a-f]{6}$/i.test(s);
  if (
    p?.version !== 1 ||
    !color(p.bg) ||
    typeof p.name !== "string" ||
    !Array.isArray(p.layers) ||
    p.layers.length > 24
  )
    throw Error("工程格式或图层数量不正确");
  for (const a of p.layers) {
    if (a.rotate === undefined) a.rotate = 0;
    if (a.mirror === undefined) a.mirror = "";
    if (
      a.kind === "label" &&
      !a.signal &&
      typeof a.text === "string" &&
      /%[YmdHMS]/.test(a.text)
    ) {
      a.signal = "clock";
    }
    if (
      a.kind === "image" &&
      (typeof a.text !== "string" ||
        !/^(?:[\w-]+\/)*[\w.-]+\.espimg$/i.test(a.text))
    )
      throw Error("图片需要卡根目录相对路径，如 images/logo.espimg");
    if (
      a.kind === "line" &&
      (typeof a.text !== "string" ||
        !/^\d+,\d+(;\d+,\d+){1,11}$/.test(a.text) ||
        a.text.split(";").some((pt: string) => {
          const [x, y] = pt.split(",").map(Number);
          return x >= a.w || y >= a.h;
        }))
    )
      throw Error("折线需有 2–12 个图层内的坐标点，如 2,2;30,20");
    if (
      (a.kind === "line" || a.kind === "arc") &&
      (a.radius < 1 || a.radius > Math.min(a.w, a.h))
    )
      throw Error("线宽必须大于零且不能超过图层尺寸");
    if (
      (a.bind !== undefined && !validBinding(a.bind)) ||
      !kinds.includes(a.kind) ||
      typeof a.name !== "string" ||
      typeof a.hidden !== "boolean" ||
      typeof a.locked !== "boolean" ||
      !color(a.bg) ||
      !color(a.color) ||
      !fonts.includes(a.font) ||
      typeof a.text !== "string" ||
      /[\r\n\0]/.test(a.text) ||
      new TextEncoder().encode(a.text).length > 80 ||
      ![a.x, a.y, a.w, a.h, a.radius, a.value, a.rotate].every(
        Number.isInteger,
      ) ||
      a.rotate < 0 ||
      a.rotate > 359 ||
      !mirrors.includes(a.mirror as Mirror) ||
      a.x < 0 ||
      a.y < 0 ||
      a.w < 1 ||
      a.h < 1 ||
      a.x + a.w > 240 ||
      a.y + a.h > 240 ||
      a.radius < 0 ||
      a.radius > 120 ||
      a.value < 0 ||
      a.value > 100
    )
      throw Error("图层属性无效或超出 240 × 240 画布");
    if (a.signal !== undefined) {
      const signal = signalById(a.signal);
      if (!signal || !signalAllows(signal.id, a.kind))
        throw Error("该控件类型不支持所选信号");
      if (a.kind === "label" || a.kind === "button") {
        const error = signalTemplateError(signal.id, a.kind, a.text);
        if (error) throw Error(error);
      }
    }
  }
  return p;
}
export function compile(p: Project) {
  validate(p);
  const blocks = ["[ui]\nbg=" + p.bg.slice(1) + "\nbg_opa=255"];
  for (const a of p.layers) {
    if (a.hidden) continue;
    const fields: Record<string, string | number> = {
      x: a.x,
      y: a.y,
      w: a.w,
      h: a.h,
    };
    if (a.kind === "image") fields.src = a.text;
    else if (a.kind === "line")
      Object.assign(fields, {
        points: a.text,
        width: a.radius,
        color: a.color.slice(1),
        rounded: 1,
      });
    else if (a.kind === "arc")
      Object.assign(fields, {
        bg: a.bg.slice(1),
        width: a.radius,
        start_angle: 135,
        end_angle: 45,
      });
    else if (a.kind !== "label")
      Object.assign(fields, { bg: a.bg.slice(1), radius: a.radius });
    if (a.kind === "label" || a.kind === "button") {
      Object.assign(fields, {
        text: a.text,
        font: a.font,
        color: a.color.slice(1),
        align: "center",
        valign: "center",
      });
    }
    if (a.kind === "bar" || a.kind === "arc")
      Object.assign(fields, {
        ind: a.color.slice(1),
        min: 0,
        max: 100,
        value: a.value,
      });
    if (a.signal) fields.signal = a.signal;
    if (a.bind) fields.bind = a.bind;
    if (a.rotate) fields.rotate = a.rotate;
    if (a.mirror) fields.mirror = a.mirror;
    blocks.push(
      "[" +
        a.kind +
        "]\n" +
        Object.entries(fields)
          .map(([k, v]) => k + "=" + v)
          .join("\n"),
    );
  }
  return blocks.join("\n\n") + "\n";
}
// Reject unsupported styles instead of discarding them on the next export.
export function importUI(text: string, name: string): Project {
  const project: Project = { version: 1, name, bg: "#000000", layers: [] };
  let header = false,
    layer: Layer | undefined;
  for (const [i, raw] of text.split(/\r?\n/).entries()) {
    const line = raw.trim();
    if (!line || /^[#;]/.test(line)) continue;
    const section = line.match(/^\[([^\]]+)\]$/)?.[1].toLowerCase();
    if (section === "ui" && !header) {
      header = true;
      continue;
    }
    if (!header)
      throw Error("请选择以 [ui] 开头的界面文件，config.txt 请在导出时载入");
    if (section) {
      const kind = kinds.find((k) => k === section);
      if (!kind) throw Error(`第 ${i + 1} 行暂不支持 ${line}，未替换当前工程`);
      layer = make(kind, {
        x: 0,
        y: 0,
        name: names[kind] + " " + (project.layers.length + 1),
      });
      project.layers.push(layer);
      continue;
    }
    const sep = line.indexOf("=");
    const key = line.slice(0, sep).trim().toLowerCase(),
      value = line.slice(sep + 1).trim();
    const invalid = () =>
      Error(`第 ${i + 1} 行属性不支持或格式错误：${line.slice(0, 60)}`);
    if (sep < 1) throw invalid();
    if (key === "bind") {
      if (!layer || layer.bind || !validBinding(value)) throw invalid();
      layer.bind = value;
      continue;
    }
    if (key === "signal") {
      if (!layer || !signalAllows(value, layer.kind) || layer.signal)
        throw invalid();
      layer.signal = value as SignalId;
      continue;
    }
    if (key === "mirror") {
      if (
        !layer ||
        !["x", "y", "xy"].includes(value)
      )
        throw invalid();
      layer.mirror = value as Mirror;
      continue;
    }
    if (key === "rtc") {
      if (!layer || layer.kind !== "label" || layer.signal || value !== "1")
        throw invalid();
      layer.signal = "clock";
      continue;
    }
    if (key === "bg" || key === "color" || key === "ind") {
      if (!/^#?[0-9a-f]{6}$/i.test(value)) throw invalid();
      const color = "#" + value.replace(/^#/, "");
      if (key === "bg" && layer?.kind !== "label")
        (layer ?? project).bg = color;
      else if (
        layer &&
        (key === "ind"
          ? ["bar", "arc"].includes(layer.kind)
          : ["label", "button", "line"].includes(layer.kind))
      )
        layer.color = color;
      else throw invalid();
    } else if (!layer) {
      if (
        !(key === "bg_opa" && value === "255") &&
        !(/^(pad|radius|border_w)$/.test(key) && value === "0")
      )
        throw invalid();
    } else if (
      (layer.kind === "image" && key === "src") ||
      (layer.kind === "line" && key === "points")
    )
      layer.text = value;
    else if (
      ["arc", "line"].includes(layer.kind) &&
      key === "width" &&
      /^\d+$/.test(value)
    )
      layer.radius = Number(value);
    else if (["label", "button"].includes(layer.kind) && key === "text") {
      layer.text = value;
    } else if (key === "hidden" && /^[01]$/.test(value))
      layer.hidden = value === "1";
    else if (
      ["x", "y", "w", "h", "font", "radius", "value", "rotate"].includes(key) &&
      /^\d+$/.test(value)
    ) {
      if (
        (key === "value" && !["bar", "arc"].includes(layer.kind)) ||
        (key === "font" && !["label", "button"].includes(layer.kind)) ||
        (key === "radius" && layer.kind === "label")
      )
        throw invalid();
      Object.assign(layer, { [key]: Number(value) });
    } else if (!(
      ((key === "align" || key === "valign") && value === "center") ||
      (layer.kind === "line" && key === "rounded" && value === "1") ||
      (layer.kind === "arc" &&
        ((key === "start_angle" && value === "135") ||
          (key === "end_angle" && value === "45"))) ||
      (["bar", "arc"].includes(layer.kind) &&
        ((key === "min" && value === "0") ||
          (key === "max" && value === "100")))
    ))
      throw invalid();
  }
  if (!header || text.includes("�")) throw Error("请选择 UTF-8 编码的界面文件");
  return validate(project);
}
export function attach(config: string, id: number) {
  if (!Number.isInteger(id) || id < 0 || id > 7)
    throw Error("界面编号范围 0–7");
  if (new RegExp("^\\s*\\[ui\\s*:\\s*0*" + id + "\\s*\\]", "im").test(config))
    throw Error("编号已占用，换一个编号");
  if (
    config
      .toLowerCase()
      .replaceAll(String.fromCharCode(92), "/")
      .includes("ui/web" + id + ".txt")
  )
    throw Error("已有配置引用同名文件，请更换编号");
  const nl = config.includes("\r\n") ? "\r\n" : "\n";
  return (
    config +
    [
      "",
      "",
      "[ui:" + id + "]",
      "name=web" + id,
      "dir=ui/web" + id + ".txt",
      "lv=1",
      "",
    ].join(nl)
  );
}
