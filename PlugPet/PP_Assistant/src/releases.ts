export type Release = {
  tag_name: string; draft: boolean; prerelease: boolean; published_at: string;
  assets: {name: string; size: number; digest: string}[];
};
const key = "plugpet.releases.v1";
export let lastReleaseCheck = 0;
function storage() {
  try { return localStorage; } catch { return sessionStorage; }
}
let pending: Promise<Release[]> | undefined;

async function query(): Promise<Release[]> {
  const res = await fetch("https://api.github.com/repos/yukModule/PlugPet/releases?per_page=100",
    {cache:"no-store",signal:AbortSignal.timeout(15000)});
  if (!res.ok) {
    if ((res.status === 403 || res.status === 429) &&
        (res.status === 429 || res.headers.get("X-RateLimit-Remaining") === "0" || res.headers.has("Retry-After"))) {
      const until = Number(res.headers.get("X-RateLimit-Reset")) * 1000;
      const retry = Number(res.headers.get("Retry-After"));
      const reset = until > Date.now() ? until : Date.now() + (retry > 0 ? retry : 60) * 1000;
      if (reset > Date.now()) {
        try { storage().setItem(key, JSON.stringify({reset})); } catch {}
      }
      throw limited(reset);
    }
    throw Error("GitHub 查询失败 HTTP " + res.status);
  }
  const entries: Release[] = await res.json();
  const list = entries.map(({tag_name,draft,prerelease,published_at,assets}) => ({
    tag_name,draft,prerelease,published_at,
    assets: assets.map(({name,size,digest}) => ({name,size,digest}))
  }));
  lastReleaseCheck = Date.now();
  try { storage().setItem(key, JSON.stringify({expires: lastReleaseCheck+300000,list})); } catch {}
  return list;
}
function limited(reset: number) {
  return Error("GitHub 查询额度已用完，请" + (reset > Date.now()
    ? "在 " + new Date(reset).toLocaleTimeString() + " 后" : "稍后") + "重试");
}
export async function listReleases(force = false): Promise<Release[]> {
  let cache;
  try { cache = JSON.parse(storage().getItem(key) || "null"); } catch {}
  if (cache?.reset > Date.now()) throw limited(cache.reset);
  if (pending) return pending;
  if (!force && cache?.expires > Date.now() && Array.isArray(cache.list)) {
    lastReleaseCheck = cache.expires - 300000;
    return cache.list;
  }
  return pending = query().catch(error => {
    if (error?.name === "TimeoutError") throw Error("GitHub 查询超时，请检查网络后重试");
    if (error instanceof TypeError) throw Error("无法连接 GitHub，请检查网络或代理");
    throw error;
  }).finally(() => { pending = undefined; });
}
