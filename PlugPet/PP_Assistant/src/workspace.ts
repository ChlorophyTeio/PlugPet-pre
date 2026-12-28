export const events = [
  { key: "upSD", label: "开机动作", id: 12 },
  ...["左键", "中键", "右键"].flatMap((btn, i) =>
    ["按下", "抬起", "接续", "收尾"].map((stage, j) => ({
      key: "touch" + "LMR"[i] + "DUBO"[j],
      label: btn + stage,
      id: i * 4 + [1, 0, 2, 3][j],
    })),
  ),
];
const enc = new TextEncoder();
export function checkCommand(cmd: string) {
  if (
    !cmd.trim() ||
    /[\r\n\[\]\0]/.test(cmd) ||
    /^cfg:/i.test(cmd.trim()) ||
    enc.encode(cmd).length > 80
  )
    throw Error("请输入单条指令，最多 80 字节，不含方括号、换行或 cfg: 指令");
}
export function parseConfig(text: string) {
  if (!text || enc.encode(text).length > 65536 || /[\0�]/.test(text))
    throw Error("配置必须为有效 UTF-8 文本，最大 64 KiB");
  const rows = text.split("\n"),
    resources: {
      kind: string;
      id: number;
      name: string;
      frames: string;
      dir?: string;
      prefix?: string;
      start?: string;
      frame_ms?: string;
    }[] = [];
  let section = "",
    start = -1,
    end = rows.length,
    known = false;
  const entries = new Map<
    string,
    { index: number; actions: string[]; suffix: string }
  >();
  rows.forEach((line, index) => {
    const trimmed = line.trim(),
      head = trimmed.match(/^\[([^\]]+)\]/);
    if (head) {
      if (section === "event") end = index;
      section = head[1].toLowerCase();
      if (section === "event") {
        if (start >= 0) throw Error("存在多个 event 段，请先合并");
        start = index;
      }
      const r = section.match(/^(anim|ui|img):(\d+)$/);
      if (r)
        resources.push({ kind: r[1], id: Number(r[2]), name: "", frames: "" });
      known ||= !!r || /^(system|sys|ui)$/.test(section) || section === "event";
      return;
    }
    const match = trimmed.match(/^(\w+)\s*=\s*(.*)$/);
    if (!match) return;
    const key = match[1].toLowerCase(),
      value = match[2];
    if (
      section === "event" &&
      events.some((e) => e.key.toLowerCase() === key)
    ) {
      const bare = value && !/[\[\]]/.test(value) && !/^[#;]/.test(value);
      const actions = bare
        ? [value]
        : Array.from(value.matchAll(/\[([^\]]*)\]/g), (m) => m[1]);
      const suffix = bare ? "" : value.slice(value.lastIndexOf("]") + 1);
      if (
        entries.has(key) ||
        actions.length > 4 ||
        (!bare && !/^(?:\[[^\[\]]+\]\s*,?\s*){0,4}([;#][^\[\]]*)?$/.test(value))
      )
        throw Error("无法无损解析事件 " + match[1]);
      entries.set(key, { index, actions, suffix });
    } else if (
      /^(anim|ui|img):\d+$/.test(section) &&
      (key === "name" ||
        key === "frames" ||
        key === "dir" ||
        key === "prefix" ||
        key === "start" ||
        key === "frame_ms")
    )
      if (key === "frame_ms") {
        const resource = resources[resources.length - 1];
        resource.frame_ms = resource.frame_ms
          ? resource.frame_ms + "," + value
          : value;
      } else resources[resources.length - 1][key] = value;
  });
  if (!known) throw Error("请选择 PlugPet config.txt");
  return {
    resources,
    actions: (key: string) => entries.get(key.toLowerCase())?.actions || [],
    update(key: string, commands: string[]) {
      if (!events.some((e) => e.key === key) || commands.length > 4)
        throw Error("每个事件最多 4 条指令");
      commands.forEach(checkCommand);
      const entry = entries.get(key.toLowerCase()),
        lines = rows.slice(),
        eol = text.includes("\r\n") ? "\r" : "";
      const value = commands.map((c) => "[" + c + "]").join(",");
      if (entry) {
        const old = lines[entry.index];
        lines[entry.index] =
          old.slice(0, old.indexOf("=") + 1) +
          value +
          entry.suffix +
          (old.endsWith("\r") ? "\r" : "");
      } else {
        if (start < 0) lines.push("[event]" + eol);
        lines.splice(
          start < 0 ? lines.length : end,
          0,
          key + "=" + value + eol,
        );
      }
      const result = lines.join("\n");
      if (enc.encode(result).length > 65536) throw Error("已超过 64 KiB");
      return result;
    },
  };
}
export function crc(bytes: Uint8Array) {
  let c = 0xffffffff;
  for (const b of bytes) {
    c ^= b;
    for (let i = 0; i < 8; i++) c = (c >>> 1) ^ (c & 1 ? 0xedb88320 : 0);
  }
  return (~c >>> 0).toString(16).padStart(8, "0");
}
type Exchange = (cmd: string) => Promise<string>;
type Progress = (n: number) => void;
export class ConfigTimeout extends Error {}
export class ConfigDeviceError extends Error {
  readonly code: string;
  constructor(stage: string, code: string) {
    super(stage + "，设备拒绝操作：" + code);
    this.code = code;
  }
}
export class ReadOffsetError extends Error {}
export function configReply(line: string) {
  const clean = line.replace(/\x1b\[[0-9;]*m/g, "").trim();
  return clean
    .match(
      /cfg:(?:file,\d+,[a-fA-F0-9]{8},\d+,(?:[a-fA-F0-9]{2}){1,96}|ack,\d+|ok|err,[\w-]+)$/,
    )?.[0]
    .toLowerCase();
}
export function matchesReply(command: string, line: string) {
  if (line.startsWith("cfg:err,")) return true;
  const [op, offset, hex] = command.split(",");
  if (op === "cfg:pluginread" || op === "cfg:read" || op === "cfg:webread")
    return line.startsWith("cfg:file,") && line.split(",")[3] === offset;
  if (op === "cfg:end" || op === "cfg:image") return line === "cfg:ok";
  return (
    line ===
    "cfg:ack," +
      (op === "cfg:plugins" || op === "cfg:begin" || op === "cfg:web"
        ? 0
        : Number(offset) + hex.length / 2)
  );
}
export async function readDevice(
  ask: Exchange,
  progress: Progress,
  web?: number | "plugins",
) {
  try {
    return await readSnapshot(ask, progress, web);
  } catch (e) {
    if (!(e instanceof ConfigTimeout || e instanceof ReadOffsetError)) throw e;
    // Firmware advances its cursor before sending a block. Restart at zero.
    progress(0);
    return readSnapshot(ask, progress, web);
  }
}
async function readSnapshot(ask: Exchange, progress: Progress, web?: number | "plugins") {
  const bytes = new Uint8Array(65536);
  let offset = 0,
    size = 0,
    sum = "";
  do {
    const reply = await ask(
      web === undefined
        ? "cfg:read," + offset
        : web === "plugins" ? "cfg:pluginread," + offset
        : "cfg:webread," + offset + "," + web,
    );
    if (reply === "cfg:err,offset")
      throw new ReadOffsetError(
        "读取偏移 " + offset + " 已失效，请暂停高频监控插件后重试",
      );
    const m = reply.match(
      /^cfg:file,(\d+),([a-f0-9]{8}),(\d+),((?:[a-f0-9]{2}){1,96})$/,
    );
    if (
      !m ||
      +m[1] > 65536 ||
      +m[3] !== offset ||
      offset + m[4].length / 2 > +m[1] ||
      (offset && (+m[1] !== size || m[2] !== sum))
    )
      throw Error("配置分块错误，已停止");
    size = +m[1];
    sum = m[2];
    for (let i = 0; i < m[4].length; i += 2)
      bytes[offset++] = parseInt(m[4].slice(i, i + 2), 16);
    progress(Math.floor((offset * 100) / size));
  } while (offset < size);
  const data = bytes.subarray(0, size);
  if (crc(data) !== sum) throw Error("读取校验失败");
  const text = new TextDecoder("utf-8", {
    fatal: true,
    ignoreBOM: true,
  }).decode(data);
  if (web === undefined) parseConfig(text);
  return text;
}
export async function writeDevice(
  text: string,
  ask: Exchange,
  progress: Progress,
) {
  parseConfig(text);
  return sendText(text, ask, progress);
}
export function webSlots(config: string) {
  const found: number[] = [];
  for (const section of config.split(/^\s*\[/m)) {
    const m = section.match(/^ui:([0-7])\]/i);
    if (!m) continue;
    const lines = section.split(/\r?\n/).map((x) => x.trim());
    if (
      lines.includes("name=web" + m[1]) &&
      lines.includes("dir=ui/web" + m[1] + ".txt")
    )
      found.push(Number(m[1]));
  }
  return found;
}
export async function writeCanvas(
  text: string,
  ask: Exchange,
  progress: Progress,
  id: number,
  base: string,
  previous?: string,
) {
  if (
    !Number.isInteger(id) ||
    id < 0 ||
    id > 7 ||
    !text.startsWith("[ui]") ||
    !base
  )
    throw Error("无效的画布或编号");
  if (previous !== undefined && !webSlots(base).includes(id))
    throw Error("仅允许更新 WebUI 生成的界面");
  return sendText(
    text,
    ask,
    progress,
    "," +
      id +
      "," +
      crc(enc.encode(base)) +
      (previous === undefined ? "" : "," + crc(enc.encode(previous))),
  );
}
async function sendText(
  text: string,
  ask: Exchange,
  progress: Progress,
  web = "",
  plugins = false,
) {
  const data = enc.encode(text);
  if (!data.length || data.length > 65536)
    throw Error("文本大小应为 1–65536 字节");
  let result = await ask(
    (plugins ? "cfg:plugins," : web ? "cfg:web," : "cfg:begin,") + data.length + "," + crc(data) + web,
  );
  for (let i = 0; i < data.length;) {
    if (result !== "cfg:ack," + i) throw Error("写入偏移错误，已停止");
    const block = data.subarray(i, i + 96);
    result = await ask(
      "cfg:data," +
        i +
        "," +
        Array.from(block, (b) => b.toString(16).padStart(2, "0")).join(""),
    );
    i += block.length;
    progress(Math.floor((i * 100) / data.length));
  }
  if (
    result !== "cfg:ack," + data.length ||
    (await ask("cfg:end")) !== "cfg:ok"
  )
    throw Error("设备未确认写入");
}

export async function readPlugins(ask: Exchange, progress: Progress) {
  try {
    return await readDevice(ask, progress, "plugins");
  } catch (error) {
    if (error instanceof ConfigDeviceError && error.code === "missing") return null;
    throw error;
  }
}

export async function writePlugins(text: string, previous: string | null, ask: Exchange, progress: Progress) {
  const base = previous === null ? "new" : crc(enc.encode(previous));
  try {
    await sendText(text, ask, progress, "," + base, true);
  } catch (error) {
    if (!(error instanceof ConfigTimeout)) throw error;
    // A lost final ACK can mean the new file is already installed.
  }
  if (await readPlugins(ask, progress) !== text) throw Error("插件配置回读不一致，请重新读取设备");
}
