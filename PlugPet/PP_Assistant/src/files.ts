import { crc } from "./workspace.ts";
const enc = new TextEncoder(),
  dec = new TextDecoder();
export type Entry = { name: string; folder: boolean };
export type Call = (data: Uint8Array<ArrayBuffer>) => Promise<Uint8Array>;
const limit = 16 * 1024 * 1024;
export function validResource(path: string) {
  return (
    enc.encode(path).length < 152 &&
    !/[\\,:~*?"<>|\x00-\x1f]|\.\./.test(path) &&
    path.split("/").every((s) => s.length && !/[. ]$/.test(s)) &&
    /^(?:(?:anim|images|img)\/.+\.espimg|ui\/.+\.txt|fonts\/.+\.(?:bin|txt))$/.test(
      path,
    )
  );
}
export function storage(call: Call, signal: AbortSignal) {
  async function request(
    op: string,
    path: string,
    offset = 0,
    size = 0,
    sum = "0",
    data?: Uint8Array,
  ) {
    signal.throwIfAborted();
    if (/[\n\r\0]/.test(path)) throw Error("无效路径");
    const header = enc.encode(
      op + " " + offset + " " + size + " " + sum + " " + path + "\n",
    );
    const packet = new Uint8Array(header.length + (data?.length || 0));
    packet.set(header);
    if (data) packet.set(data, header.length);
    const result = await call(packet);
    const status = dec.decode(result.subarray(0, 32));
    if (status.startsWith("ERR"))
      throw Error(
        status === "ERR TF"
          ? "未挂载 TF 卡"
          : status === "ERR busy"
            ? "设备正在操作配置或测速，请稍后重试"
            : path + " · " + status,
      );
    return result;
  }
  async function list(path: string) {
    const rows: Entry[] = [];
    for (;;) {
      const lines = dec
        .decode(await request("L", path, rows.length))
        .split("\n")
        .filter(Boolean);
      const more = lines.at(-1) === "+";
      if (more) lines.pop();
      for (const line of lines) {
        if (!/^[DF][^/]+$/.test(line)) throw Error("目录回包异常");
        rows.push({ name: line.slice(1), folder: line[0] === "D" });
      }
      if (!more)
        return rows.sort(
          (a, b) =>
            Number(b.folder) - Number(a.folder) ||
            a.name.localeCompare(b.name, undefined, { numeric: true }),
        );
      if (!lines.length || rows.length > 10000) throw Error("目录过大");
    }
  }
  async function download(path: string, progress: (value: number) => void) {
    let data: Uint8Array<ArrayBuffer> | undefined,
      offset = 0;
    do {
      const block = await request("G", path, offset);
      const m = /^OK (\d+)\0/.exec(dec.decode(block.subarray(0, 32)));
      if (!m || block.length < 32 || Number(m[1]) > limit)
        throw Error("文件读取失败");
      data ??= new Uint8Array(Number(m[1]));
      if (Number(m[1]) !== data.length || (data.length && block.length === 32))
        throw Error("文件发生变化");
      data.set(block.subarray(32), offset);
      offset += block.length - 32;
      progress(data.length ? offset / data.length : 1);
    } while (offset < data.length);
    if (dec.decode(await request("C", path)) !== data.length + " " + crc(data))
      throw Error("下载校验失败");
    return data;
  }
  async function stat(path: string) {
    const reply = dec.decode(await request("C", path)).trim();
    if (reply === "MISS") return null;
    const match = /^(\d+) ([0-9a-f]{8})$/.exec(reply);
    if (!match) throw Error("文件信息异常 · " + path);
    return { size: Number(match[1]), sum: match[2] };
  }
  async function upload(
    path: string,
    file: Blob,
    progress: (value: number) => void,
    overwrite: () => boolean,
  ) {
    if (!validResource(path) || !file.size || file.size > limit)
      throw Error("不支持的素材路径或大小 · " + path);
    const data = new Uint8Array(await file.arrayBuffer()),
      sum = crc(data);
    const meta = dec.decode(await request("C", path));
    if (meta === data.length + " " + sum) return false;
    if (meta !== "MISS") {
      if (!/^\d+ [0-9a-f]{8}$/.test(meta)) throw Error("文件信息异常");
      if (!overwrite()) return false;
    }
    for (let offset = 0; offset < data.length;) {
      const part = data.subarray(offset, offset + 12288);
      const ack = dec.decode(
        await request("P", path, offset, data.length, sum, part),
      );
      offset += part.length;
      if (ack !== "OK " + offset) throw Error("设备未确认写入位置");
      progress(offset / data.length);
    }
    if (dec.decode(await request("C", path)) !== data.length + " " + sum)
      throw Error("写入后校验失败");
    return true;
  }
  return { list, upload, download, stat };
}

// Direct card writes use the same resource allowlist as the Wi-Fi file API.
export async function writeCardResource(root: FileSystemDirectoryHandle, path: string,
  data: Uint8Array<ArrayBuffer>) {
  if (!validResource(path) || !data.length || data.length > limit)
    throw Error("素材路径或大小无效 · " + path);
  const parts = path.split("/");
  const name = parts.pop()!;
  let dir = root;
  for (const part of parts) dir = await dir.getDirectoryHandle(part, {create:true});
  const handle = await dir.getFileHandle(name, {create:true});
  const old = await handle.getFile();
  const sum = crc(data);
  async function matches(file: File) {
    return file.size === data.length && crc(new Uint8Array(await file.arrayBuffer())) === sum;
  }
  if (await matches(old)) return false;
  if (old.size) throw Error("存在不同内容的同名素材，请更名 · " + path);
  const stream = await handle.createWritable();
  try {
    await stream.write(data);
    await stream.close();
  } catch (e) {
    await stream.abort().catch(() => {});
    throw e;
  }
  if (!await matches(await handle.getFile())) throw Error("写卡后校验失败 · " + path);
  return true;
}
