type Release = {
  tag_name: string; draft: boolean; prerelease: boolean; published_at: string;
  assets: {name: string; size: number; digest: string}[];
};
const key = "plugpet.releases.v1";
let pending: Promise<Release[]> | undefined;

async function query(): Promise<Release[]> {
  const res = await fetch("https://api.github.com/repos/yukModule/PlugPet/releases?per_page=100",
    {cache:"no-store",signal:AbortSignal.timeout(15000)});
  if (!res.ok) {
    if ((res.status === 403 || res.status === 429) &&
        res.headers.get("X-RateLimit-Remaining") === "0") {
      const reset = Number(res.headers.get("X-RateLimit-Reset")) * 1000;
      if (reset > Date.now()) {
        try { sessionStorage.setItem(key, JSON.stringify({reset})); } catch {}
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
  try { sessionStorage.setItem(key, JSON.stringify({expires: Date.now()+300000,list})); } catch {}
  return list;
}
function limited(reset: number) {
  return Error("GitHub 查询额度已用完，请" + (reset > Date.now()
    ? "在 " + new Date(reset).toLocaleTimeString() + " 后" : "稍后") + "重试");
}
export async function listReleases(): Promise<Release[]> {
  let cache;
  try { cache = JSON.parse(sessionStorage.getItem(key) || "null"); } catch {}
  if (cache?.reset > Date.now()) throw limited(cache.reset);
  if (cache?.expires > Date.now() && Array.isArray(cache.list)) return cache.list;
  return pending ??= query().finally(() => { pending = undefined; });
}
