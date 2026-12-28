type Key = "bg" | "mirror";

function scan(text: string) {
  const rows = text.split(/\r?\n/);
  let active = false, header = -1;
  const index = { bg: -1, mirror: -1 };
  const values = { bg: "000000", mirror: "" };
  rows.forEach((row, i) => {
    const section = row.trim().match(/^\[([^\]]+)\]/);
    if (section) {
      active = /^(system|sys|ui)$/i.test(section[1].trim());
      if (active) header = i;
      return;
    }
    const pair = active && row.match(/^\s*(bg|mirror)\s*=\s*([^;#]*)/i);
    if (!pair) return;
    const key = pair[1].toLowerCase() as Key;
    index[key] = i;
    if (key === "mirror") {
      values.mirror = (/x/i.test(pair[2]) ? "x" : "") + (/y/i.test(pair[2]) ? "y" : "");
    } else {
      const rgb = parseInt(pair[2], 16);
      if (Number.isFinite(rgb)) values.bg = (rgb & 0xffffff).toString(16).padStart(6, "0").toUpperCase();
    }
  });
  return { rows, header, index, values };
}

export function readSystem(text: string) {
  return scan(text).values;
}

export function setSystem(text: string, key: Key, value: string) {
  if (!(key === "bg" ? /^[0-9a-f]{6}$/i : /^x?y?$/).test(value)) throw Error("系统配置值无效");
  const { rows, header, index } = scan(text);
  const i = index[key];
  const nl = text.includes("\r\n") ? "\r\n" : "\n";
  if (i >= 0) {
    rows[i] = rows[i].replace(/^(\s*\w+\s*=\s*)[^;#]*?(\s*(?:[;#].*)?)$/,
      (_, prefix, suffix) => prefix + value + suffix);
  } else if (header >= 0) {
    rows.splice(header + 1, 0, key + "=" + value);
  } else {
    return text + (text && !text.endsWith("\n") ? nl : "") + "[system]" + nl + key + "=" + value + nl;
  }
  return rows.join(nl);
}
