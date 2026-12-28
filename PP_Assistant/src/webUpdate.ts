import { listReleases, lastReleaseCheck } from "./releases";
import { ref } from "vue";
import { bridge, localHost } from "./bridge";

export const version = document.querySelector<HTMLMetaElement>('meta[name="plugpet-version"]')?.content || "dev";
export const checkedAt = ref(0);
export const latest = ref("");
export const channel = ref("main");
export const note = ref("");
export const working = ref(false);
export const available = ref(false);
export const hasBackup = ref(false);
export const releases = "https://github.com/yukModule/PlugPet/releases";
type Entry = {tag_name:string; draft:boolean; prerelease:boolean; assets:{name:string;digest:string}[]};
type Result = {done:boolean; backup?:boolean};
const update = (action:string, args={}) => bridge<Result>("webUpdate",{action,...args});

const fromTray = location.hash === "#updates";
export async function initUpdate() {
  if (!localHost) return;
  try {
    hasBackup.value = !!(await update("ready",{version})).backup;
    await checkUpdate(fromTray);
  } catch { note.value="请安装带有更新功能的完整包"; }
}
export async function checkUpdate(force=false) {
  if (working.value) return;
  working.value=true;
  available.value=false;
  latest.value="";
  note.value="正在查询 GitHub Releases…";
  try {
    const list:Entry[]=await listReleases(force);
    checkedAt.value=lastReleaseCheck;
    const candidates=list.filter(r=>!r.draft && /^firmware-(pre|main)-[0-9]{6}$/.test(r.tag_name)
      && r.prerelease===r.tag_name.startsWith("firmware-pre-")
      && (!r.prerelease || channel.value==="pre")
      && r.assets.some(a=>a.name==="manifest.json" && a.digest?.startsWith("sha256:")));
    const entry=candidates.sort((a,b)=>b.tag_name.slice(-6).localeCompare(a.tag_name.slice(-6)) || Number(a.prerelease)-Number(b.prerelease))[0];
    if (!entry) {note.value="暂无支持在线更新的发布包";return;}
    const number=entry.tag_name.slice(-6);
    latest.value=entry.tag_name;
    if (number<=version) {note.value="当前已是最新版本";return;}
    latest.value=entry.tag_name;
    note.value="可更新至 "+number+(entry.prerelease?" · 预览版":" · 正式版");
    available.value=true;
  } catch(e) {note.value="查询失败，请检查网络或稍后重试。"+String(e);}
  finally {working.value=false;}
}
export async function install(rollback=false) {
  if (working.value || !localHost || (!rollback && !available.value)) return;
  if (!confirm((rollback?"恢复上一版页面":"更新至 "+latest.value.slice(-6))+" 后将刷新页面。请先保存工程和插件设置，继续吗？")) return;
  working.value=true;
  note.value="正在校验并替换页面，请保持服务运行…";
  try {
    let result=await update(rollback?"rollback":"start",{tag:latest.value});
    for(let n=0;!result.done && n<120;n++){
      await new Promise(resolve=>setTimeout(resolve,1000));
      result=await update("poll",{version:latest.value.slice(-6)});
    }
    if (!result.done) throw Error("下载超时，请重试");
    location.reload();
  } catch(e) {
    note.value=String(e);
    working.value=false;
  }
}
