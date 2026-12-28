export const bindings = {
  open: ["打开工程", "Ctrl+O"],
  import: ["导入工程", "Ctrl+I"],
  save: ["保存工程", "Ctrl+S"],
  export: ["导出", "Ctrl+E"],
  asset: ["导入素材", "Shift+I"],
  settings: ["快捷键设置", "Ctrl+/"],
  preview: ["界面预览", "P"],
  fit: ["适应画布", "Ctrl+0"],
  actual: ["实际像素", "1"],
  zoomIn: ["放大画布", "Ctrl+="],
  zoomOut: ["缩小画布", "Ctrl+-"],
  undo: ["撤销", "Ctrl+Z"],
  redo: ["重做", "Ctrl+Y"],
  redoAlt: ["重做（备用）", "Ctrl+Shift+Z"],
  copy: ["复制", "Ctrl+C"],
  cut: ["剪切", "Ctrl+X"],
  paste: ["粘贴", "Ctrl+V"],
  duplicate: ["创建副本", "Ctrl+D"],
  remove: ["删除", "Delete"],
  up: ["上移一层", "Ctrl+]"],
  down: ["下移一层", "Ctrl+["],
  hide: ["隐藏 / 显示", "H"],
  lock: ["锁定 / 解锁", "L"],
  zoomWheel: ["滚轮缩放", "Ctrl+滚轮"],
  horizontal: ["水平平移", "Shift+滚轮"],
  vertical: ["垂直平移", "滚轮"],
  hand: ["按住并拖动画布", "Space"],
  left: ["向左微调", "ArrowLeft"],
  right: ["向右微调", "ArrowRight"],
  north: ["向上微调", "ArrowUp"],
  south: ["向下微调", "ArrowDown"],
} as const;
export type Action = keyof typeof bindings;
export type Keys = Record<Action, string>;
export const actions = Object.keys(bindings) as Action[];
export const defaults = Object.fromEntries(
  actions.map((id) => [id, bindings[id][1]]),
) as Keys;
export function chord(e: KeyboardEvent | WheelEvent) {
  let key = "滚轮";
  if ("key" in e) {
    if (
      [
        "Control",
        "Alt",
        "Shift",
        "Meta",
        "Dead",
        "Process",
        "Unidentified",
      ].includes(e.key)
    )
      return "";
    key =
      e.code === "Space"
        ? "Space"
        : e.code === "Equal"
          ? "="
          : e.code === "Minus"
            ? "-"
            : e.key.length === 1
              ? e.key.toUpperCase()
              : e.key;
  }
  return [
    e.ctrlKey || e.metaKey ? "Ctrl" : "",
    e.altKey ? "Alt" : "",
    e.shiftKey ? "Shift" : "",
    key,
  ]
    .filter(Boolean)
    .join("+");
}
export const moves: Partial<Record<Action, [number, number]>> = {
  left: [-1, 0],
  right: [1, 0],
  north: [0, -1],
  south: [0, 1],
};
export function resolve(keys: Keys, combo: string) {
  return actions.find(
    (id) =>
      keys[id] === combo ||
      (moves[id] &&
        !keys[id].includes("Shift+") &&
        keys[id] === combo.replace("Shift+", "")),
  );
}
export function conflict(keys: Keys, id: Action, value: string) {
  if (value.endsWith("滚轮") !== defaults[id].endsWith("滚轮"))
    return defaults[id].endsWith("滚轮")
      ? "请在按键上滚动滚轮，可同时按修饰键。"
      : "请按键盘上的按键。";
  if (
    [
      "Tab",
      "Enter",
      "Escape",
      "Ctrl+W",
      "Ctrl+T",
      "Ctrl+N",
      "Ctrl+Shift+T",
      "Alt+F4",
    ].includes(value)
  )
    return "请避开浏览器保留按键。";
  if (moves[id] && value.includes("Shift+"))
    return "微调保留 Shift 用于移动 10 像素。";
  const other = actions.find(
    (k) =>
      k !== id &&
      (keys[k] === value ||
        (moves[k] && keys[k] === value.replace("Shift+", "")) ||
        (moves[id] && keys[k].replace("Shift+", "") === value)),
  );
  return other ? "与「" + bindings[other][0] + "」冲突，请换一个组合。" : "";
}
export const storageKey = "plugpet.shortcuts.v1";
export function restore() {
  try {
    const keys = {
      ...defaults,
      ...JSON.parse(localStorage.getItem(storageKey) || "{}"),
    };
    if (
      actions.every(
        (id) =>
          typeof keys[id] === "string" &&
          keys[id] &&
          !conflict(keys, id, keys[id]),
      )
    )
      return keys as Keys;
  } catch {}
  return { ...defaults };
}
