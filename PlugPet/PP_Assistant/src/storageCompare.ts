export type CardStamp = { path: string; size: number; sum?: string };
export type CompareState = "same" | "changed" | "local-only" | "device-only" | "unverified";
export type CardComparison = {
  path: string;
  state: CompareState;
  local?: CardStamp;
  device?: CardStamp;
};

/** Windows 自动维护的 FAT32 卷目录，不属于可同步的素材。 */
export function isCardSystemPath(path: string) {
  const top = path.replace(/\\/g, "/").split("/")[0].toLowerCase();
  return top === "system volume information" || top === "$recycle.bin";
}

/** Compare two directory snapshots by path, byte length, then CRC32. */
export function compareCardFiles(local: readonly CardStamp[], device: readonly CardStamp[]): CardComparison[] {
  const left = new Map(local.filter((file) => !isCardSystemPath(file.path)).map((file) => [file.path.toLowerCase(), file]));
  const right = new Map(device.filter((file) => !isCardSystemPath(file.path)).map((file) => [file.path.toLowerCase(), file]));
  const names = new Set([...left.keys(), ...right.keys()]);
  return [...names].map((name) => {
    const a = left.get(name), b = right.get(name);
    const path = a?.path ?? b!.path;
    if (!b) return { path, state: "local-only" as const, local: a };
    if (!a) return { path, state: "device-only" as const, device: b };
    if (a.size !== b.size) return { path, state: "changed" as const, local: a, device: b };
    if (!a.sum || !b.sum) return { path, state: "unverified" as const, local: a, device: b };
    return {
      path,
      state: a.sum.toLowerCase() === b.sum.toLowerCase() ? ("same" as const) : ("changed" as const),
      local: a,
      device: b,
    };
  }).sort((a, b) => a.path.localeCompare(b.path, undefined, { numeric: true, sensitivity: "base" }));
}

export function comparisonCounts(rows: readonly CardComparison[]) {
  const result = { same: 0, changed: 0, localOnly: 0, deviceOnly: 0, unverified: 0 };
  for (const row of rows) {
    if (row.state === "local-only") result.localOnly++;
    else if (row.state === "device-only") result.deviceOnly++;
    else result[row.state]++;
  }
  return result;
}

export function localHashCandidates(local: readonly CardStamp[], device: readonly CardStamp[]) {
  const deviceSizes = new Map(device.map((file) => [file.path.toLowerCase(), file.size]));
  return local
    .filter((file) => !isCardSystemPath(file.path) && !file.sum && deviceSizes.get(file.path.toLowerCase()) === file.size)
    .map((file) => file.path);
}
