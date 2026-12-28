export const touchGpios = [1, 2, 4, 5, 6, 7, 13];
export const defaultGpios = () => [4, 5, 6];
function validGpios(pins: number[]) {
  return pins.length === 3 && new Set(pins).size === 3 && pins.every(pin => touchGpios.includes(pin));
}
export const keys = ["left", "middle", "right"];
export const defaults = () => [15, 5, 15, 5, 15, 5];
export function thresholds(raw: string) {
  const lines = raw.split("\n"),
    values = defaults(),
    positions = [-1, -1, -1];
  let gpioLine = -1, gpios = defaultGpios(), invalidPins = false;
  let start = -1,
    end = lines.length,
    inside = false;
  lines.forEach((line, i) => {
    const header = line.trim().match(/^\[([^\]]+)\]/);
    if (header) {
      if (inside) end = i;
      inside = header[1].trim().toLowerCase() === "touch";
      if (inside) {
        if (start >= 0) throw Error("配置有多个 [touch] 段，请先合并");
        start = i;
      }
      return;
    }
    if (!inside) return;
    const entry = line.trim().match(/^gpios\s*=([^;#]*)/i);
    if (entry) {
      if (gpioLine >= 0) throw Error("重复的 gpios 项，请先合并");
      gpioLine = i;
      const pins = entry[1].split(",").map(v => /^\d+$/.test(v.trim()) ? Number(v) : NaN);
      invalidPins = !validGpios(pins);
      if (!invalidPins) gpios = pins;
      return;
    }
    const m = line.trim().match(/^\s*(left|middle|right)\s*=(.*)$/i);
    if (!m) return;
    const k = keys.indexOf(m[1].toLowerCase());
    if (positions[k] >= 0) throw Error("重复的阈值项 " + keys[k]);
    positions[k] = i;
    const v = m[2].match(/^\s*(\d+)\s*,\s*(\d+)\s*(?:[;#].*)?$/);
    if (v) {
      values[2 * k] = Number(v[1]);
      values[2 * k + 1] = Number(v[2]);
    }
  });
  return {
    values,
    gpios, invalidPins,
    update(input: number[], pins = gpios) {
      if (!validGpios(pins)) throw Error("请选择三个不同的可用触摸引脚");
      if (!raw) throw Error("请先读取设备或打开已有配置");
      if (
        input.length !== 6 ||
        !input.every(
          (n, i) =>
            Number.isInteger(n) &&
            n >= 1 &&
            n <= 100 &&
            (i % 2 === 0 || n < input[i - 1]),
        )
      )
        throw Error("每路须为整数，1 ≤ 松开 < 按下 ≤ 100");
      const result = lines.slice(),
        missing: string[] = [],
        cr = raw.includes("\r\n") ? "\r" : "";
      if (start < 0) missing.push("[touch]" + cr);
      if (gpioLine >= 0) {
        result[gpioLine] = lines[gpioLine].replace(
          /^([^=]+=)[ \t]*[^#;\r]*?([ \t]*(?:[#;].*)?\r?)$/,
          (_, pre, suffix) => pre + pins.join(",") + suffix,
        );
      } else if (pins.join(",") !== defaultGpios().join(",")) {
        missing.push("gpios=" + pins.join(",") + cr);
      }
      positions.forEach((i, k) => {
        const pair = input[2 * k] + "," + input[2 * k + 1];
        if (i < 0) missing.push(keys[k] + "=" + pair + cr);
        else
          result[i] = lines[i].replace(
            /^([^=]+=)[ \t]*[^#;\r]*?([ \t]*(?:[#;].*)?\r?)$/,
            (_, pre, suffix) => pre + pair + suffix,
          );
      });
      result.splice(end, 0, ...missing);
      const next = result.join("\n");
      if (new TextEncoder().encode(next).length > 65536)
        throw Error("配置超过 64 KiB");
      return next;
    },
  };
}
export function sample(line: string) {
  const parts = line.trim().split(",");
  if (
    parts.shift() !== "bk:touch" ||
    (parts.length !== 24 && parts.length !== 18) ||
    parts.some((x) => !/^-?\d+$/.test(x))
  )
    return;
  const data = parts.map(Number);
  return keys.map((_, i) => {
    const [gpio, raw, filtered, base, pressed] = data.slice(3 + i * 5);
    const change = base ? ((filtered - base) * data[2] * 100) / base : null;
    return {
      change,
      gpio,
      raw,
      filtered,
      base,
      pressed,
      delta: change == null ? "待校准" : change.toFixed(1) + "%",
      perChannel: data.length === 24,
      press: data[18 + i * 2] ?? data[0],
      release: data[19 + i * 2] ?? data[1],
    };
  });
}
