import type { Entry } from "./files.ts";
import { isCardSystemPath, type CardStamp } from "./storageCompare.ts";

export type DeviceFileApi = {
  list: (path: string) => Promise<Entry[]>;
  stat: (path: string) => Promise<{ size: number; sum: string } | null>;
};

/** Read every visible file and its CRC32 from the card, one request at a time. */
export async function readDeviceFiles(
  api: DeviceFileApi,
  progress: (path: string, count: number) => void = () => {},
): Promise<CardStamp[]> {
  const files: CardStamp[] = [];
  async function visit(directory: string) {
    for (const entry of await api.list(directory)) {
      const path = directory ? directory + "/" + entry.name : entry.name;
      if (isCardSystemPath(path)) continue;
      if (entry.folder) {
        await visit(path);
        continue;
      }
      progress(path, files.length);
      const info = await api.stat(path);
      if (info) files.push({ path, size: info.size, sum: info.sum });
    }
  }
  await visit("");
  return files.sort((a, b) => a.path.localeCompare(b.path, undefined, { numeric: true, sensitivity: "base" }));
}

/** Hash only local files whose sizes match the card, in bounded bridge requests. */
export async function hashLocalFiles(
  files: readonly CardStamp[],
  paths: readonly string[],
  hash: (paths: string[]) => Promise<Array<{ path: string; sum: string }>>,
  progress: (done: number, total: number) => void = () => {},
  batchSize = 128,
) {
  const wanted = new Set(paths.map((path) => path.toLowerCase()));
  const result = new Map<string, string>();
  const pending = files.filter((file) => wanted.has(file.path.toLowerCase())).map((file) => file.path);
  for (let start = 0; start < pending.length; start += batchSize) {
    const chunk = pending.slice(start, start + batchSize);
    for (const item of await hash(chunk)) result.set(item.path.toLowerCase(), item.sum.toLowerCase());
    progress(Math.min(start + chunk.length, pending.length), pending.length);
  }
  return result;
}

/** Read a browser-selected sdcard copy; paths are relative to the selected root. */
export async function readFolderFiles(
  files: readonly File[],
  relative: (file: File) => string,
  hash: (bytes: Uint8Array) => string,
  progress: (done: number, total: number) => void = () => {},
): Promise<CardStamp[]> {
  const result: CardStamp[] = [];
  for (let i = 0; i < files.length; i++) {
    const file = files[i];
    const path = relative(file);
    if (!path || isCardSystemPath(path)) {
      progress(i + 1, files.length);
      continue;
    }
    progress(i + 1, files.length);
    result.push({ path, size: file.size, sum: hash(new Uint8Array(await file.arrayBuffer())) });
  }
  return result.sort((a, b) => a.path.localeCompare(b.path, undefined, { numeric: true, sensitivity: "base" }));
}
