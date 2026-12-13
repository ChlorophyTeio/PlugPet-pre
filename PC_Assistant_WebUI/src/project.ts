export const kinds = ["label", "rect", "bar", "button"] as const;
export type Kind = (typeof kinds)[number];
export type Layer = {
  name: string;
  kind: Kind;
  x: number;
  y: number;
  w: number;
  h: number;
  bg: string;
  color: string;
  text: string;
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
    text: names[kind],
    font: 20,
    radius: 10,
    value: 65,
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
        x: 40,
        y: 154,
        w: 160,
        h: 44,
        font: 32,
      }),
      make("label", {
        name: "日期",
        text: "%m / %d",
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
    if (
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
      ![a.x, a.y, a.w, a.h, a.radius, a.value].every(Number.isInteger) ||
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
    if (a.kind !== "label")
      Object.assign(fields, { bg: a.bg.slice(1), radius: a.radius });
    if (a.kind === "label" || a.kind === "button") {
      Object.assign(fields, {
        text: a.text,
        font: a.font,
        color: a.color.slice(1),
        align: "center",
        valign: "center",
      });
      if (a.kind === "label" && /%[YmdHMS]/.test(a.text)) fields.rtc = 1;
    }
    if (a.kind === "bar")
      Object.assign(fields, {
        ind: a.color.slice(1),
        min: 0,
        max: 100,
        value: a.value,
      });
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
