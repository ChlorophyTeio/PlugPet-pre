import { listReleases, lastReleaseCheck } from "./releases.ts";
import { ref } from "vue";
import { bridge, localHost } from "./bridge.ts";
import { selectWebUiRelease, tagVersion } from "./updateSelection.ts";
import { isIdle } from "./activity.ts";

export const version = document.querySelector<HTMLMetaElement>('meta[name="plugpet-version"]')?.content || "dev";
export const checkedAt = ref(0);
export const latest = ref("");
export const channel = ref(storageGet("plugpet.update.webui.channel") === "pre" ? "pre" : "main");
export const note = ref("");
export const working = ref(false);
export const available = ref(false);
export const hasBackup = ref(false);
export const ready = ref(false);
export const releases = "https://github.com/yukModule/PlugPet/releases";
type Entry = {tag_name:string; draft:boolean; prerelease:boolean; assets:{name:string;size:number;digest:string}[]};
type Result = {done:boolean; backup?:boolean; staged?:string; tag?:string; busy?:boolean; canApply?:boolean};
export const desktopRequired=ref(false);
const AUTO_KEY = "plugpet.update.webui.auto";
export const autoInstall = ref(storageGet(AUTO_KEY) !== "0");
const update = (action:string, args={}) => bridge<Result>("webUpdate",{action,...args});
const sleep = (ms:number) => new Promise(resolve=>setTimeout(resolve,ms));
let stagedVersion = "", stagedTag = "", blocked = () => false, initialized = false;
let retryAfter = 0;
let checking = false, pulling = false, applying = false, lastCheck = 0;

function storageGet(key:string) { try { return localStorage.getItem(key); } catch { return null; } }
function syncWorking() { working.value = checking || pulling || applying; }
function setReadyNote() {
  note.value = `新版本 ${stagedVersion || latest.value.slice(-6)} 已下载并通过校验，` +
    (autoInstall.value ? "空闲且未连接设备时自动更新。" : "点击更新并刷新页面。");
}
export function setWebAutoInstall(value:boolean) {
  autoInstall.value = value;
  try { localStorage.setItem(AUTO_KEY,value ? "1" : "0"); } catch {}
  if (ready.value) setReadyNote();
  if (value) void maybeAutoApply();
}
export function setWebUpdateBlocker(fn:() => boolean) { blocked = fn; }

const fromTray = location.hash === "#updates";
export async function initUpdate(blocker:() => boolean = () => false) {
  if (!localHost || initialized) return;
  initialized = true;
  blocked = blocker;
  try {
    const state = await update("ready",{version});
    hasBackup.value = !!state.backup;
    if (state.staged && state.staged > version && state.tag && tagVersion(state.tag) === state.staged && (channel.value === "pre" || state.tag.startsWith("firmware-main-"))) {
      stagedVersion = state.staged;
      stagedTag = state.tag || latest.value;
      latest.value = stagedTag;
      available.value = true;
      ready.value = true;
      setReadyNote();
    }
  } catch {
    note.value = "请安装带有更新功能的完整包";
    return;
  }
  lastCheck = Date.now();
  await checkUpdate(fromTray);
  window.setInterval(() => {
    if (Date.now() - lastCheck >= 30 * 60_000) void checkUpdate();
    void maybeAutoApply();
  }, 5000);
  window.addEventListener("online", () => void checkUpdate());
}

async function pull(entry:Entry) {
  if (pulling) return;
  desktopRequired.value=false;
  pulling = true;
  syncWorking();
  const number = tagVersion(entry.tag_name);
  note.value = `发现新版本 ${number}，正在后台拉取并校验…`;
  try {
    let result = await update("prepare",{tag:entry.tag_name});
    for (let n=0; !result.done && n<180; n++) {
      await sleep(500);
      result = await update("poll",{version:number});
    }
    if (!result.done) throw Error("下载超时，请稍后重试");
    stagedVersion = number;
    stagedTag = entry.tag_name;
    latest.value = entry.tag_name;
    available.value = true;
    ready.value = true;
    setReadyNote();
  } catch (e) {
    if (!ready.value) {
      available.value = true;
      desktopRequired.value=/需要更新桌面程序|完整包升级服务/.test(String(e));
      note.value = desktopRequired.value ? "新版页面需要配套的桌面程序。点击「检查所有更新」安装完整版本。" : "新版本拉取失败，稍后会自动重试。" + String(e);
    }
  } finally {
    pulling = false;
    syncWorking();
    void maybeAutoApply();
  }
}

function clearCandidate() {
  stagedVersion = stagedTag = latest.value = "";
  available.value = ready.value = false;
}
export async function checkUpdate(force = false) {
  if (checking || pulling || applying || !localHost) return;
  try { localStorage.setItem("plugpet.update.webui.channel",channel.value); } catch {}
  if (channel.value === "main" && latest.value.startsWith("firmware-pre-")) clearCandidate();
  desktopRequired.value=false;
  checking = true;
  lastCheck = Date.now();
  syncWorking();
  note.value = "正在查询 GitHub Releases…";
  try {
    const entry=selectWebUiRelease(await listReleases(force),channel.value as "main" | "pre");
    checkedAt.value = lastReleaseCheck;
    if (!entry) { clearCandidate(); note.value="暂无支持在线更新的发布包"; return; }
    const number=tagVersion(entry.tag_name);
    if (number<=version) {
      clearCandidate();
      latest.value=entry.tag_name;
      available.value=false;
      ready.value=false;
      note.value="当前已是最新版本";
      return;
    }
    if (stagedTag !== entry.tag_name) clearCandidate();
    latest.value=entry.tag_name;
    available.value=true;
    if (stagedVersion===number) {
      ready.value=true;
      setReadyNote();
    } else {
      checking = false;
      syncWorking();
      await pull(entry);
    }
  } catch(e) {
    note.value=(ready.value ? "已保留校验通过的版本。 " : "") + (e instanceof Error ? e.message : String(e));
  } finally {
    checking=false;
    syncWorking();
  }
}

export async function install(rollback=false) {
  if (working.value || !localHost || applying || (!rollback && !available.value)) return;
  if (!confirm((rollback?"恢复上一版页面并关闭自动安装":"更新至 "+latest.value.slice(-6))+" 后将刷新页面。请先保存工程和插件设置，继续吗？")) return;
  applying=true;
  syncWorking();
  try {
    if (rollback) {
      note.value="正在恢复上一版页面…";
      const result=await update("rollback");
      if (!result.done) throw Error("恢复失败");
      setWebAutoInstall(false);
      note.value="已恢复上一版页面，正在刷新…";
      location.reload();
      return;
    }
    const number=tagVersion(latest.value);
    if (stagedVersion!==number) await pull({tag_name:latest.value} as Entry);
    if (stagedVersion!==number || stagedTag!==latest.value) return;
    note.value="正在替换页面，请保持服务运行…";
    const result=await update("apply",{version:number});
    if (!result.done) throw Error("页面替换未完成");
    note.value="页面已更新，正在刷新…";
    location.reload();
  } catch(e) {
    note.value=String(e);
  } finally {
    applying=false;
    syncWorking();
  }
}

async function maybeAutoApply() {
  if (!initialized || !autoInstall.value || !ready.value || !stagedVersion ||
      checking || pulling || applying || !localHost) return;
  if (!isIdle(60_000) || Date.now() < retryAfter) return;
  const number=stagedVersion;
  if (blocked()) {
    note.value=`新版本 ${number} 已下载并通过校验，保存修改、断开设备并空闲后自动更新。`;
    return;
  }
  applying=true;
  syncWorking();
  try {
    note.value=`当前空闲，正在应用新版本 ${number}…`;
    const result=await update("apply",{version:number});
    if (!result.done) throw Error("页面替换未完成");
    note.value="页面已更新，正在刷新…";
    location.reload();
  } catch(e) {
    retryAfter = Date.now() + 60_000;
    if (String(e).includes("没有已校验的更新")) {
      ready.value=false;
      stagedVersion="";
      stagedTag="";
      lastCheck = 0;
    } else {
      note.value=`新版本 ${number} 已下载，等待空闲且未连接设备时自动更新。${String(e)}`;
    }
  } finally {
    applying=false;
    syncWorking();
  }
}
