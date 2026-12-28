import type { Kind } from "./project";

export type SignalId = "clock" | "cpu" | "ram" | "psram" | "flash" | "wifi";
export type SignalGroup = "时间" | "性能" | "存储" | "网络";
export type SignalDefinition = {
  id: SignalId;
  name: string;
  shortName: string;
  group: SignalGroup;
  percent: boolean;
  description: string;
  hint: string;
  keywords: string;
  template: string;
  kinds: readonly Kind[];
};

const readings: readonly Kind[] = ["label", "button", "bar", "arc"];
const percentages: readonly Kind[] = ["label", "button", "bar", "arc"];

/**
 * 设备端 signal= 字段的唯一来源。新增信号时同步修改固件的 ui_signal_kind()
 * 和目标固件版本号；百分比的文字型控件用 {value}/{name} 模板。
 */
export const signalDefinitions: readonly SignalDefinition[] = [
  {
    id: "clock",
    name: "日期时间",
    shortName: "时间",
    group: "时间",
    percent: false,
    description: "按设备本地时间显示日期或时钟，每秒刷新。",
    hint: "使用日期时间格式，例如 %H:%M:%S、%Y-%m-%d、%m / %d。",
    keywords: "clock time date rtc 时间 时钟 日期 当前 几点",
    template: "%H:%M:%S",
    kinds: ["label", "button"],
  },
  {
    id: "cpu",
    name: "CPU 占用",
    shortName: "CPU",
    group: "性能",
    percent: true,
    description: "双核处理器的实时占用百分比，100% 表示两个核心都在工作。",
    hint: "进度条和圆弧会自动填充；文字可使用 {value} 表示百分比，{name} 表示信号名。",
    keywords: "cpu processor load usage 处理器 性能 负载 占用 使用率",
    template: "CPU {value}%",
    kinds: percentages,
  },
  {
    id: "ram",
    name: "运行内存占用",
    shortName: "运行内存",
    group: "性能",
    percent: true,
    description: "内部 RAM 的已用百分比（含程序、网络和 LVGL 缓存）。",
    hint: "数值越高表示内部内存越紧张；进度条、圆弧会自动填充。",
    keywords: "ram memory internal heap 内存 运行内存 使用率 占用",
    template: "RAM {value}%",
    kinds: percentages,
  },
  {
    id: "psram",
    name: "PSRAM 占用",
    shortName: "PSRAM",
    group: "存储",
    percent: true,
    description: "8 MB 扩展 PSRAM 的已用百分比，动画和界面图片缓存占用会变化。",
    hint: "用于观察图片、固件和动画缓存的 PSRAM 余量；进度条、圆弧会自动填充。",
    keywords: "psram spiram memory cache 扩展内存 缓存 图片 动画 占用",
    template: "PSRAM {value}%",
    kinds: percentages,
  },
  {
    id: "flash",
    name: "Flash 占用",
    shortName: "Flash",
    group: "存储",
    percent: true,
    description: "当前运行固件占应用分区的百分比，不含 TF 卡和配置区。",
    hint: "显示当前固件镜像大小与应用分区容量的比例；更新固件后可能变化。",
    keywords: "flash firmware storage rom 固件 存储 闪存 程序 占用",
    template: "Flash {value}%",
    kinds: percentages,
  },
  {
    id: "wifi",
    name: "Wi-Fi 信号强度",
    shortName: "Wi-Fi",
    group: "网络",
    percent: true,
    description: "已连接无线网络的信号质量（0–100%）；未连接时为 0。",
    hint: "百分比由 RSSI 换算（约 -100 dBm 为 0%，-50 dBm 及以上为 100%）。",
    keywords: "wifi wi-fi wlan wireless rssi 无线 网络 信号 强度",
    template: "Wi-Fi {value}%",
    kinds: percentages,
  },
];

export function canSignal(kind: Kind) {
  return readings.includes(kind);
}

export function defaultSignalForKind(kind: Kind): SignalId {
  return kind === "label" ? "clock" : "cpu";
}

export function signalById(id: string | undefined) {
  return signalDefinitions.find((signal) => signal.id === id);
}

export function signalsForKind(kind: Kind) {
  return signalDefinitions.filter((signal) => signal.kinds.includes(kind));
}

export function signalAllows(id: string | undefined, kind: Kind) {
  return !!signalById(id)?.kinds.includes(kind);
}

export function filterSignals(kind: Kind, query: string) {
  const tokens = query.trim().toLowerCase().split(/\s+/).filter(Boolean);
  return signalsForKind(kind).filter((signal) => {
    if (!tokens.length) return true;
    const haystack =
      `${signal.id} ${signal.name} ${signal.group} ${signal.keywords} ${signal.description}`.toLowerCase();
    return tokens.every((token) => haystack.includes(token));
  });
}

export function signalTemplateError(id: SignalId, kind: Kind, template: string) {
  if (!canSignal(kind) || !signalAllows(id, kind)) return "该控件类型不支持所选信号";
  if (kind !== "label" && kind !== "button") return "";
  if (id === "clock") {
    return /%[YmdHMS]/.test(template) ? "" : "时钟模板需包含 %H、%M、%S、%Y、%m 或 %d";
  }
  return template.includes("{value}") ? "" : "文字模板需包含 {value} 才能显示信号读数";
}

/** 编辑器预览只使用示意值；真实数值由固件每秒采样并刷新。 */
export function demoSignal(id: SignalId, tick: number) {
  if (id === "clock") return -1;
  const wave = (amp: number, period: number, base: number) =>
    Math.max(0, Math.min(100, Math.round(base + Math.sin(tick / period) * amp)));
  switch (id) {
    case "cpu":
      return wave(11, 1.8, 34);
    case "ram":
      return wave(3, 3.4, 57);
    case "psram":
      return wave(4, 2.7, 42);
    case "flash":
      return 66;
    case "wifi":
      return wave(8, 2.1, 78);
  }
  return 0;
}

function formatClock(template: string, now: Date) {
  if (now.getFullYear() < 2020) return "--:--";
  const values: Record<string, string> = {
    H: String(now.getHours()).padStart(2, "0"),
    M: String(now.getMinutes()).padStart(2, "0"),
    S: String(now.getSeconds()).padStart(2, "0"),
    Y: String(now.getFullYear()),
    m: String(now.getMonth() + 1).padStart(2, "0"),
    d: String(now.getDate()).padStart(2, "0"),
    "%": "%",
  };
  return template.replace(/%([HMSYmd%])/g, (_, key: string) => values[key] ?? "");
}

export function formatSignal(
  id: SignalId,
  template: string,
  value: number,
  now = new Date(),
) {
  const signal = signalById(id)!;
  if (id === "clock") return formatClock(template || "%H:%M:%S", now);
  return (template || `${signal.shortName} {value}%`)
    .replace(/\{value\}/g, String(value))
    .replace(/\{name\}/g, signal.shortName);
}

export function signalTemplateHint(id: SignalId) {
  return signalById(id)?.hint ?? "";
}
