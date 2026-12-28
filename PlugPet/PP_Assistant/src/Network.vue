<script setup lang="ts">
import {desktopRequired, latest as webTag, checkedAt, ready as webReady, version as webVersion, available, channel as webChannel, working, note as updateNote, install, checkUpdate, hasBackup, releases, autoInstall as webAutoInstall, setWebAutoInstall} from "./webUpdate";
import { listReleases, type Release } from "./releases";
import { selectFirmwareRelease, tagVersion, deviceFirmwareVersion } from "./updateSelection";
import { isIdle } from "./activity";
import { applyMonitorLink, bridge, localHost } from "./bridge";
import { ref, computed, watch, onUnmounted, onMounted } from "vue";
import { Wifi, Monitor, ArrowUp, Clock3, UploadCloud, RefreshCw, Usb } from "lucide-vue-next";
const props = defineProps<{
  transferring: boolean;
  portName: string;
  wireless: boolean;
  busy: boolean;
  visible: boolean;
  connected: boolean;
  send: (s: string) => Promise<void>;
}>();
import { normalizeCode, pairOverWifi } from "./pairing";
const emit = defineEmits(["connect", "wireless", "disconnect"]);
const desktopNote=ref("");
async function checkDesktop() {
  try {
    await bridge("desktopUpdate");
    desktopNote.value="已打开 Windows 更新中心，请在桌面窗口中确认。";
  } catch (e) { desktopNote.value=String(e); }
}
const searching = ref(false),
  devices = ref<{ ip: string; id: string }[]>([]);
async function discover() {
  searching.value = true;
  devices.value = [];
  message.value = "";
  try {
    devices.value = await bridge<{ ip: string; id: string }[]>("discover");
    if (!devices.value.length)
      message.value = "未发现设备，请检查同一局域网内的广播或手动输入 IP";
  } catch (e) {
    message.value = String(e);
  } finally {
    searching.value = false;
  }
}
const state = ref<string[]>([]),
  aps = ref<{ name: string; rssi: number; secure: boolean }[]>([]);
const ssid = ref(""),
  password = ref(""),
  message = ref(""),
  scanning = ref(false);
const zone = ref(480),
  auto = ref(true),
  pending = ref(""),
  ip = ref(""),
  file = ref<File>();
const progress = ref(0),
  uploading = ref(false),
  paired = ref(!!localStorage.getItem("plugpet.ota.key"));
const wifiCode = ref("");
const validPin = computed(() => /^\d{8}$/.test(normalizeCode(wifiCode.value)));
function formatPin() {
  const pin=normalizeCode(wifiCode.value);
  if (validPin.value) wifiCode.value=pin.slice(0,4)+"-"+pin.slice(4);
}
const wifiPairing = ref(false);
const pairOpen = ref(!paired.value);
const reconnect = ref(localStorage.getItem("plugpet.reconnect")==="1");
watch(reconnect, on=>localStorage.setItem("plugpet.reconnect",on?"1":"0"));
onMounted(()=>{
  if (reconnect.value && paired.value && ip.value && !props.connected && !props.busy && !props.transferring)
    emit("wireless",ip.value);
});
watch(()=>props.connected, connected=>{
  if (connected) { wifiCode.value=""; pairOpen.value=false; }
});
async function pairByCode() {
  if (props.connected || props.busy || wifiPairing.value) return;
  const target = ip.value;
  wifiPairing.value=true;
  message.value="";
  try {
    const key=await pairOverWifi(target,wifiCode.value);
    if (props.connected || target!==ip.value) throw Error("连接目标已变化，请重新配对");
    localStorage.setItem("plugpet.ota.key",key);
    localStorage.setItem("plugpet.ota.ip",target);
    if (localStorage.getItem("plugpet.reconnect")===null) reconnect.value=true;
    paired.value=true;
    pairOpen.value=false;
    wifiCode.value="";
    message.value="已保存无线配对";
    if (!props.busy) emit("wireless",target);
  } catch(e) {
    message.value=e instanceof Error ? e.message : String(e);
  } finally { wifiPairing.value=false; }
}
const encoder = new TextEncoder();
const hex = (a: Uint8Array) =>
  Array.from(a, (b) => b.toString(16).padStart(2, "0")).join("");
const bytes = (s: string) =>
  Uint8Array.from(s.match(/../g) || [], (x) => parseInt(x, 16));
const name = computed(() =>
  new TextDecoder().decode(bytes(state.value[2] || "")),
);
const label = computed(
  () =>
    (
      ({
        online: "已连接",
        off: "已关闭",
        retry: "正在重连",
        idle: "尚未配网",
      }) as Record<string, string>
    )[state.value[1]] || "等待设备",
);
let timer = 0,
  timeout = 0;
async function send(s: string) {
  if (!props.connected) return;
  try {
    await props.send("net:" + s);
  } catch (e) {
    message.value = String(e);
  }
}
const brightness = computed(() => Number(state.value[15]));
const draftLevel = ref<number>();
const savingLevel = ref(false);
const levelError = ref("");
let levelTimer = 0;
function finishLevel(error = "") {
  clearTimeout(levelTimer);
  savingLevel.value = false;
  draftLevel.value = undefined;
  levelError.value = error;
}
function setLevel(level: number) {
  if (level === brightness.value) return finishLevel();
  draftLevel.value = level;
  savingLevel.value = true;
  levelError.value = "";
  levelTimer = window.setTimeout(() => finishLevel("未收到亮度确认，请重试"),6500);
  void send("brightness," + level);
}
onUnmounted(() => clearTimeout(levelTimer));
const mirror = computed(() => Number(state.value[13]));
const mirrorMode = computed(() => Number(state.value[14]));
const mirrorChoices = ["none","x","y","xy","auto"];
function setMirror(mode: number) {
  if (rotating.value !== undefined || mode === mirrorMode.value) return;
  rotating.value = 1000 + mode;
  rotationError.value = "";
  rotationTimer = window.setTimeout(() => finishRotation("未收到确认，请检查连接"), 6500);
  void send("mirror," + mirrorChoices[mode]);
}
const angles = [0, 90, 180, 270];
const rotation = computed(() => angles.find(a => String(a) === state.value[12]));
const rotating = ref<number>(), rotationError = ref("");
let rotationTimer = 0;
function finishRotation(error = "") {
  clearTimeout(rotationTimer);
  rotating.value = undefined;
  rotationError.value = error;
}
function rotate(angle: number) {
  if (rotation.value === angle || rotating.value !== undefined) return;
  rotating.value = angle;
  rotationError.value = "";
  rotationTimer = window.setTimeout(() => finishRotation("未收到确认，请检查连接"), 6500);
  void send("rotate," + angle);
}
onUnmounted(() => clearTimeout(rotationTimer));
function receive(s: string) {
  if (s === "net:error,rotation" || s === "net:error,mirror") finishRotation("设备保存失败，请重试");
  if (s === "net:error,brightness") finishLevel("设备保存亮度失败");
  const v = s.split(",");
  if (v[0] === "net:state") {
    if (!state.value.length) {
      zone.value = Number(v[6]);
      auto.value = v[7] === "1";
    }
    state.value = v;
    if (savingLevel.value && draftLevel.value === brightness.value) finishLevel();
    if (rotating.value !== undefined && (rotation.value === rotating.value || 1000 + mirrorMode.value === rotating.value)) finishRotation();
    if (v[1] === "online") {
      if (message.value === "正在连接，请稍候") message.value = "已连接";
      ip.value = v[3];
      localStorage.setItem("plugpet.ota.ip", v[3]);
    }
  } else if (v[0] === "net:ap") {
    const n = new TextDecoder().decode(bytes(v[1]));
    if (n && !aps.value.some((a) => a.name === n))
      aps.value.push({ name: n, rssi: Number(v[2]), secure: v[3] !== "0" });
  } else if (s === "net:paired" && pending.value) {
    localStorage.setItem("plugpet.ota.key", pending.value);
    pending.value = "";
    paired.value = true;
    message.value = "已与此浏览器配对";
  } else if (v[0] === "net:error" || s === "net:done") {
    scanning.value = false;
    clearTimeout(timeout);
    message.value =
      s === "net:done"
        ? "扫描完成，共 " + aps.value.length + " 个网络"
        : "设备错误 · " + v[1];
  }
}
const monitorWifi = ref(false),
  profileBusy = ref(false);
async function profile(enable?: boolean) {
  if (!localHost) return;
  profileBusy.value = true;
  try {
    if (enable !== undefined) {
      if (enable && !ip.value) throw Error("请先连接无线设备");
      const result = await applyMonitorLink(enable ? ip.value : "", false);
      if (!result) return;
      message.value = result;
    }
    monitorWifi.value = (await bridge<{enabled:boolean}>("wifiProfile")).enabled;
  } catch (e) {
    message.value = String(e);
  } finally {
    profileBusy.value = false;
  }
}
watch(
  () => props.visible,
  (v) => {
    if (v) void profile();
  },
  { immediate: true },
);
const root = ref<HTMLElement>();
const tabs = [
  { id:"connect", title:"设备连接", icon:Wifi },
  { id:"display", title:"显示与时间", icon:Monitor },
  { id:"ota", title:"固件升级", icon:UploadCloud },
  { id:"web", title:"WebUI 更新", icon:RefreshCw },
];
const tab = ref("connect");
function jump(id:string) {
  tab.value = id;
  if (root.value) root.value.scrollTop = 0;
}
defineExpose({ receive, jump });
ip.value = localStorage.getItem("plugpet.ota.ip") || "";
watch(
  () => [props.visible, props.connected],
  () => {
    clearInterval(timer);
    if (!props.connected) {
      clearTimeout(timeout);
      scanning.value=false;
      aps.value=[];
      finishRotation();
      finishLevel();
      state.value = [];
      pending.value = "";
      password.value = "";
    }
    if (props.visible && props.connected) {
      void send("status");
      timer = window.setInterval(() => {
        if (!props.transferring && !scanning.value && !uploading.value) void send("status");
      }, 5000);
    } else if (props.connected) void send("status");
  },
);
onUnmounted(() => {
  clearTimeout(timeout);
  clearInterval(timer);
});
async function scan() {
  scanning.value = true;
  aps.value = [];
  message.value = "正在扫描附近的 2.4 GHz 网络…";
  timeout = window.setTimeout(() => {
    scanning.value = false;
    message.value = "扫描超时，请检查 " + (props.portName || "USB") + " 是否连接到桌宠";
  }, 15000);
  try { await props.send("net:scan"); }
  catch (e) {
    clearTimeout(timeout);
    scanning.value=false;
    message.value=String(e);
  }
}
function join() {
  const n = encoder.encode(ssid.value),
    p = encoder.encode(password.value);
  if (
    !n.length ||
    n.length > 32 ||
    p.length > 63 ||
    (p.length && p.length < 8)
  ) {
    message.value = "网络名需 1–32 字节，密码需 8–63 字节，开放网络请留空";
    return;
  }
  message.value = "正在连接，请稍候";
  void send("join," + hex(n) + "," + hex(p));
  password.value = "";
}
function pair() {
  if (!confirm("重新配对会替换设备原密钥及此浏览器保存的密钥。继续？")) return;
  pending.value = hex(crypto.getRandomValues(new Uint8Array(32)));
  void send("pair," + pending.value);
}
function forget() {
  if (confirm("忘记设备保存的所有 Wi-Fi 网络？")) void send("forget");
}
function firmwareLabel(raw = "") {
  return raw.replace(/^ppnet-([0-9]{6})$/, "$1");
}
const supportsFiles = computed(() => /^ppnet-(?:3\.|[0-9]{6}$)/.test(state.value[10] || ""));
const CHANNEL_KEY = "plugpet.update.channel";
const savedChannel = localStorage.getItem(CHANNEL_KEY);
const channel = ref(["main", "pre", "bundle", "local"].includes(savedChannel || "") ? savedChannel! : "main");
const downloading = ref(false), releaseNote = ref("");
const autoFirmware = ref(localStorage.getItem("plugpet.update.firmware.auto") !== "0");
const autoFwNote = ref("");
let fileTag = "", fileVersion = "";
function changeChannel() {
  file.value = undefined;
  fileTag = "";
  fileVersion = "";
  releaseNote.value = "";
  try { localStorage.setItem(CHANNEL_KEY, channel.value); } catch {}
  fwCandidateTag = "";
  fwCandidateVersion = "";
  autoFwAvailable.value = false;
  fwTriedTag = "";
  void detectFirmware();
}
function chooseLocalFirmware(event: Event) {
  file.value = (event.target as HTMLInputElement).files?.[0];
  fileTag = file.value ? "local" : "";
  fileVersion = "";
  releaseNote.value = "";
  fwTriedTag = "";
}
async function fetchFirmware(selected?: Release) {
  if (downloading.value || uploading.value) return;
  downloading.value = true;
  file.value = undefined;
  fileTag = "";
  fileVersion = "";
  fwTriedTag = "";
  releaseNote.value = "正在查询 GitHub Releases…";
  try {
    if (!crypto.subtle) throw Error("请通过本机 127.0.0.1 打开 WebUI");
    const repo = "yukModule/PlugPet";
    if (channel.value === "bundle") {
      releaseNote.value = "正在校验随包固件…";
      const response = await fetch("/bundled-firmware", {
        method:"POST", headers:{"X-PlugPet":"1"}, body:"{}", signal:AbortSignal.timeout(8000)
      });
      if (!response.ok) throw Error(response.status === 404 ? "请重启新版 PlugPet 服务" :
        (await response.json()).error || "读取随包固件失败");
      const data = await response.arrayBuffer();
      const id = new TextDecoder().decode(data.slice(48,80)).split("\0")[0];
      if (!id.startsWith("ppnet-")) throw Error("随包固件格式无效");
      file.value = new File([data],id+".bin");
      fileTag = "bundle";
      fileVersion = deviceFirmwareVersion(id);
      releaseNote.value = "随包固件 " + id + " · SHA-256 已验证，未查询线上版本";
      return;
    }
    if (channel.value !== "main" && channel.value !== "pre")
      throw Error("请选择正式版或预览版固件");
    const release = selected || selectFirmwareRelease(await listReleases(true), channel.value);
    if (!release) throw Error("该通道暂无固件");
    const asset = release.assets.find(a=>a.name==="firmware.bin");
    if (!asset || asset.size>0x1f0000 || !asset.digest?.startsWith("sha256:"))
      throw Error("发布文件或校验信息不完整");
    releaseNote.value = "正在下载 "+release.tag_name;
    // GitHub release downloads lack browser CORS. Use the tagged binary and verify against the release asset.
    const res = await fetch("https://raw.githubusercontent.com/"+repo+"/"+release.tag_name+"/release/PP_Firmware/firmware.bin",
      {signal:AbortSignal.timeout(60000)});
    if (!res.ok) throw Error("下载失败 HTTP "+res.status);
    const data = await res.arrayBuffer();
    if (data.byteLength!==asset.size || "sha256:"+hex(new Uint8Array(await crypto.subtle.digest("SHA-256",data)))!==asset.digest)
      throw Error("固件与发布文件不一致");
    const version = new TextDecoder().decode(data.slice(48,80)).split("\0")[0];
    if (!version.startsWith("ppnet-")) throw Error("固件不支持 OTA");
    file.value = new File([data],release.tag_name+".bin");
    fileTag = release.tag_name;
    fileVersion = deviceFirmwareVersion(version);
    const number = release.tag_name.replace(/^firmware-(main|pre)-/, "");
    releaseNote.value = (channel.value === "main" ? "正式版 " : release.prerelease ? "预览版 " : "预览版通道 · 正式版 ") + number + (firmwareLabel(version) === number ? "" : " · " + firmwareLabel(version)) + " · SHA-256 已验证";
  } catch(e) {
    releaseNote.value = (e instanceof Error ? e.message : String(e)) + (localHost && channel.value !== "bundle" ? "。可选择随包固件或本地 BIN。" : "。可切换到本地 BIN。");
  } finally { downloading.value=false; }
}
let fwCandidateTag = "", fwCandidateVersion = "", fwTriedTag = "";
const autoFwAvailable = ref(false), autoUpgrading = ref("");
const fwDetectBusy = ref(false);
let autoFwBusy = false, autoInterval = 0;
let fwLastDetect = 0;
const pause = (ms: number) => new Promise(resolve => setTimeout(resolve, ms));
const deviceFirmware = computed(() => deviceFirmwareVersion(state.value[10] || ""));
// Only share the numeric firmware version. Never take a second serial lease.
watch(()=>props.connected ? deviceFirmware.value : "",v=>{
  if (localHost) void bridge("deviceVersion",{version:v || ""}).catch(()=>{});
});
function fwReadyMessage(number: string) {
  return `固件 ${number} 已自动拉取并通过校验，` +
    (autoFirmware.value ? "空闲时自动升级已配对的 USB 设备。" : "可手动上传，或开启空闲时自动安装。");
}
function setAutoFirmware(value: boolean) {
  autoFirmware.value = value;
  try { localStorage.setItem("plugpet.update.firmware.auto", value ? "1" : "0"); } catch {}
  if (autoFwAvailable.value) autoFwNote.value = fwReadyMessage(fwCandidateVersion);
  if (value) void autoFirmwareTick();
}
async function detectFirmware() {
  if (!localHost || fwDetectBusy.value || downloading.value || uploading.value || autoUpgrading.value) return;
  fwLastDetect = Date.now();
  if (channel.value !== "main" && channel.value !== "pre") {
    autoFwAvailable.value = false;
    autoFwNote.value = "当前固件来源为离线或本地文件，未启用自动检查。";
    return;
  }
  const current = deviceFirmware.value;
  if (!current) {
    autoFwNote.value = props.connected
      ? (state.value[10] ? `设备版本 ${state.value[10]} 不含发布编号，请手动升级。` : "正在读取设备固件版本…")
      : "连接设备后自动识别并拉取固件更新。";
    return;
  }
  fwDetectBusy.value = true;
  try {
    const release = selectFirmwareRelease(await listReleases(), channel.value);
    if (current !== deviceFirmware.value || !props.connected) return;
    if (!release) {
      autoFwAvailable.value = false;
      autoFwNote.value = "当前通道暂无可用固件。";
      return;
    }
    const number = tagVersion(release.tag_name);
    fwCandidateTag = release.tag_name;
    fwCandidateVersion = number;
    if (number <= current) {
      autoFwAvailable.value = false;
      autoFwNote.value = `设备固件 ${current} 已是最新（${channel.value === "pre" ? "预览" : "正式"}通道）。`;
      return;
    }
    autoFwAvailable.value = true;
    if (fileTag === release.tag_name && fileVersion === number) {
      autoFwNote.value = fwReadyMessage(number);
      return;
    }
    autoFwNote.value = `发现新固件 ${number}（设备 ${current}），正在自动拉取并校验…`;
    await fetchFirmware(release);
    if (fileTag === release.tag_name) {
      autoFwNote.value = fwReadyMessage(number);
      void autoFirmwareTick();
    } else {
      autoFwNote.value = "自动拉取固件失败：" + (releaseNote.value || "请检查网络");
    }
  } catch (e) {
    autoFwAvailable.value = false;
    autoFwNote.value = "自动检查固件失败：" + (e instanceof Error ? e.message : String(e));
  } finally {
    fwDetectBusy.value = false;
  }
}
async function autoFirmwareTick() {
  if (autoFwBusy || !autoFirmware.value || !localHost || autoUpgrading.value ||
      !props.connected || props.wireless || !deviceFirmware.value || deviceFirmware.value >= fwCandidateVersion || !paired.value || !autoFwAvailable.value ||
      !file.value || fileTag !== fwCandidateTag || fwTriedTag === fwCandidateTag ||
      props.transferring || uploading.value || flashing.value || downloading.value || blocked.value ||
      !isIdle(60_000)) return;
  autoFwBusy = true;
  try {
    const background = await bridge<{ running: boolean }>("backgroundCast", { action: "status" })
      .catch(() => ({ running: true }));
    if (background.running || !autoFirmware.value || !isIdle(60_000) || blocked.value ||
        !props.connected || props.wireless) return;
    const version = fwCandidateVersion;
    fwTriedTag = fwCandidateTag;
    autoUpgrading.value = version;
    autoFwNote.value = `当前空闲，正在自动升级到固件 ${version}…`;
    if (await upload(true)) {
      autoFwNote.value = `固件 ${version} 已上传，正在等待设备重启并确认版本…`;
      void waitForUpgrade(version);
    } else {
      autoUpgrading.value = "";
      autoFwNote.value = "自动升级未完成：" + (otaNote.value || "请检查设备连接");
    }
  } finally {
    autoFwBusy = false;
  }
}
async function waitForUpgrade(version: string) {
  for (let i = 0; i < 60 && autoUpgrading.value === version; i++) {
    if (props.connected) await send("status");
    await pause(1000);
  }
  if (autoUpgrading.value === version) {
    autoUpgrading.value = "";
    autoFwNote.value = `固件 ${version} 已上传，但 60 秒内未确认新版本；请重新连接设备后核对版本。`;
  }
}
watch(deviceFirmware, (now, before) => {
  if (autoUpgrading.value && now && now >= autoUpgrading.value) {
    const version = autoUpgrading.value;
    autoUpgrading.value = "";
    autoFwAvailable.value = false;
    autoFwNote.value = `设备已自动更新并运行固件 ${now}。`;
    file.value = undefined;
    fileTag = "";
    fileVersion = "";
    fwTriedTag = "";
    return;
  }
  if (autoUpgrading.value) return;
  if (now !== before) {
    fwTriedTag = "";
    void detectFirmware();
  }
});
onMounted(() => {
  autoInterval = window.setInterval(() => {
    if (props.connected && Date.now() - fwLastDetect >= 15 * 60_000) void detectFirmware();
    void autoFirmwareTick();
  }, 5000);
});
onUnmounted(() => clearInterval(autoInterval));
const otaNote = ref("");
watch([file, channel, ip, paired, downloading, () => props.wireless], () => {
  if (!uploading.value) otaNote.value = "";
});
const blocked = computed(() => {
  if (flashing.value) return "请等待有线烧录完成";
  if (props.wireless) return "升级前请先断开无线会话，设备会保持联网";
  if (!paired.value) return props.connected ? "请先点击 USB 配对" : "请先在设备连接中无线配对，或连接 USB 配对";
  if (!/^(?:\d{1,3}\.){3}\d{1,3}$/.test(ip.value) || ip.value.split(".").some(n => Number(n)>255))
    return "请输入有效的设备 IPv4 地址";
  if (downloading.value) return "请等待固件校验完成";
  if (!file.value) return channel.value === "local" ? "请选择本地应用 BIN" : "请先获取固件";
  if (file.value.size < 256 || file.value.size > 0x1f0000) return "应用大小无效，上限为 1984 KiB";
  return "";
});
async function upload(automatic=false) {
  if (blocked.value || uploading.value || (!automatic && autoUpgrading.value)) return false;
  const target = ip.value;
  const key = localStorage.getItem("plugpet.ota.key");
  if (!file.value || !key) return false;
  if (!crypto.subtle) {
    otaNote.value = "请通过 127.0.0.1 打开 WebUI";
    return false;
  }
  if (
    !/^(?:\d{1,3}\.){3}\d{1,3}$/.test(target) ||
    target.split(".").some((n) => Number(n) > 255)
  ) {
    otaNote.value = "请输入有效 IPv4 地址";
    return false;
  }
  if (
    !automatic && !confirm(
      "向 " +
        target +
        " 上传 " +
        file.value.name +
        " 并重启？升级期间请勿断电。",
    )
  )
    return false;
  if (props.wireless) {
    otaNote.value = "升级前请先断开上方无线连接，再上传固件。";
    return false;
  }
  uploading.value = true;
  progress.value = 0;
  otaNote.value = "正在验证固件…";
  let accepted = false;
  try {
    if (file.value.size > 0x1f0000) throw Error("固件超过分区大小");
    const image = new Uint8Array(await file.value.arrayBuffer());
    const text = (i: number) =>
      new TextDecoder().decode(image.slice(i, i + 32)).split("\0")[0];
    if (
      image[0] !== 233 ||
      !text(48).startsWith("ppnet-") ||
      text(80) !== "esp_desk_sys"
    )
      throw Error("请选择 PlugPet 网络版应用 firmware.bin");
    const url = "http://" + target + "/ota";
    const res = await fetch(url, {
      cache: "no-store",
      signal: AbortSignal.timeout(6000),
    });
    const challenge = await res.text();
    if (!res.ok || !/^[0-9a-f]{32}$/.test(challenge)) throw Error("设备未就绪");
    const digest = new Uint8Array(await crypto.subtle.digest("SHA-256", image));
    const secret = await crypto.subtle.importKey(
      "raw",
      bytes(key),
      { name: "HMAC", hash: "SHA-256" },
      false,
      ["sign"],
    );
    const mac = new Uint8Array(
      await crypto.subtle.sign(
        "HMAC",
        secret,
        new Uint8Array([...bytes(challenge), ...digest]),
      ),
    );
    otaNote.value = "正在上传并校验…";
    await new Promise<void>((resolve, reject) => {
      const x = new XMLHttpRequest();
      x.open("POST", url);
      x.timeout = 120000;
      if (state.value[10] && state.value[10] !== "ppnet-1.0")
        x.upload.onprogress = (e) => {
          if (e.lengthComputable)
            progress.value = Math.round((e.loaded / e.total) * 100);
        };
      x.onload = () =>
        x.status === 200 && x.responseText === "reboot"
          ? resolve()
          : reject(Error("升级未确认，请检查配对和固件"));
      x.onerror = x.ontimeout = () =>
        reject(Error("请求失败，请检查网络及设备版本"));
      x.send(new Blob([hex(digest) + hex(mac), image], { type: "text/plain" }));
    });
    otaNote.value = "设备已接受固件，重启后请核对版本和启动槽";
    accepted = true;
  } catch (e) {
    otaNote.value = String(e);
  } finally {
    uploading.value = false;
  }
  return accepted;
}

const usbPort = ref(""), usbPorts = ref<string[]>([]), usbFile = ref<File>();
const flashing = ref(false), flashNote = ref("");
let poll: number | undefined;
async function flashStatus() {
  try {
    const {state} = await bridge<{state:string}>("flashStatus");
    flashing.value = state === "running";
    flashNote.value = flashing.value ? "烧录中，请保持供电，勿关闭服务窗口…" :
      state === "ok" ? "烧录完成，请等待设备重启后重新连接。" : state;
    if (flashing.value && props.visible) poll = window.setTimeout(flashStatus, 1000);
  } catch(e) {
    flashNote.value = "无法确认烧录状态，请检查服务窗口。"+String(e);
  }
}
async function refreshUsb() {
  try {
    const { ports } = await bridge<{ports:{name:string}[]}>("ports");
    usbPorts.value = ports.map(p=>p.name);
    if (!usbPorts.value.includes(usbPort.value)) usbPort.value = "";
  } catch(e) { flashNote.value = String(e); }
}
watch(()=>props.visible, visible=>{
  clearTimeout(poll);
  if (visible && localHost) { void refreshUsb(); void flashStatus(); }
}, {immediate:true});
onUnmounted(()=>clearTimeout(poll));
async function flashUsb() {
  const bin = usbFile.value;
  if (!bin || !usbPort.value || flashing.value) return;
  if (bin.size<256 || bin.size>0x1f0000) {
    flashNote.value="应用大小无效，上限为 1984 KiB"; return;
  }
  if (!confirm("确认向 "+usbPort.value+" 烧录 "+bin.name+"？将覆盖引导程序、分区表及应用，并重置 OTA 启动槽。请勿断电。")) return;
  flashing.value=true;
  flashNote.value="正在校验固件…";
  try {
    const r=await fetch("/flash?port="+encodeURIComponent(usbPort.value),{
      method:"POST",headers:{"X-PlugPet":"1"},body:bin
    });
    if (!r.ok) throw Error((await r.json()).error);
    await flashStatus();
  } catch(e) { flashing.value=false; flashNote.value=String(e); }
}
</script>
<template>
  <div ref="root" class="modal toolPage net">
    <div class="wrap">
      <nav class="quickNav" aria-label="网络与系统分区">
        <button v-for="item in tabs" :key="item.id" :aria-pressed="tab===item.id"
          :disabled="transferring" @click="jump(item.id)">
          <component :is="item.icon" />{{ item.title }}
        </button>
      </nav>
      <header v-if="tab==='connect'" data-section="connect">
        <div>
          <h2>{{ name || "无线网络" }} · {{ label }}</h2>
          <span v-if="state[1] === 'online'"
            >{{ state[3] }}　{{ state[4] }} dBm</span
          >
          <span v-else>{{
            connected
              ? state[5] && state[5] !== "0"
                ? "重连原因码 " + state[5]
                : "等待网络信息"
              : "桌宠已联网可直接配对，首次设置 Wi-Fi 请连接 USB。"
          }}</span>
        </div>
        <button
          v-if="connected" :disabled="busy || transferring || flashing || uploading || wifiPairing" class="outline"
          @click="send('status')"
        >
          <RefreshCw />刷新状态
        </button>
      </header>

      <p v-if="message && (tab==='connect' || tab==='ota' || tab==='display')" role="status" class="notice">{{ message }}</p>
      <div v-show="tab==='connect'" class="columns">
        <div class="stack">
        <section class="lan">
        <h3>
          <Wifi />连接已联网的桌宠 <small v-if="state[10]">{{firmwareLabel(state[10])}}</small>
          <button
            v-if="localHost && !connected"
            :disabled="searching || busy"
            @click="discover"
          >
            <RefreshCw />{{ searching ? "正在查找…" : "查找设备" }}
          </button>
        </h3>
        <div v-if="connected" class="netRow">
          <strong>{{ wireless ? "无线 · " + ip : (portName || "USB") + " 已连接" }}</strong>
          <span>{{
            wireless
              ? "工作区和终端已切换至 Wi-Fi"
              : "USB 串口可保持连接；「无线投屏」可独立填写或查找 Wi-Fi 目标，无需切换主连接。使用 Wi-Fi 控制时再断开 USB。"
          }}</span>
          <button v-if="!wireless" class="outline" :disabled="busy || uploading || flashing" @click="pair">
            {{ paired ? "重新配对" : "USB 配对" }}
          </button>
          <button :disabled="busy || uploading" @click="$emit('disconnect')">
            断开连接
          </button>
        </div>
        <template v-else>
          <div class="netRow" v-if="devices.length">
            <button :disabled="wifiPairing"
              v-for="item in devices"
              :key="item.ip"
              :class="{ primary: ip === item.ip }"
              @click="ip = item.ip"
            >
              PlugPet · {{ item.id }}　{{ item.ip }}
            </button>
          </div>
          <form class="netRow" @submit.prevent="paired && !wifiPairing && $emit('wireless', ip)">
            <label for="wirelessIP">设备 IP</label>
            <input id="wirelessIP" aria-label="无线设备 IPv4" placeholder="例如 192.168.1.100" v-model.trim="ip" :disabled="wifiPairing" />
            <button v-if="paired" class="primary" :disabled="!ip || busy || wifiPairing">
              {{ busy ? "连接中…" : "无线连接" }}
            </button>
            <button v-if="paired" type="button" :disabled="busy || wifiPairing" @click="pairOpen=!pairOpen">
              {{ pairOpen ? "收起配对" : "无线配对" }}
            </button>
          </form>
          <form v-if="!paired || pairOpen" class="codePair" @submit.prevent="pairByCode">
            <strong>屏幕配对</strong>
            <p>同时按住桌宠左、右键 3 秒。核对屏幕 IP，输入 8 位数字，2 分钟内有效。</p>
            <div class="netRow">
              <input v-model="wifiCode" aria-label="屏幕配对码" type="text" inputmode="numeric" autocomplete="one-time-code" @blur="formatPin"
                placeholder="1234-5678" spellcheck="false" :disabled="wifiPairing" />
              <button class="primary" :disabled="!ip || !validPin || busy || wifiPairing">{{ wifiPairing ? "正在验证…" : "配对并连接" }}</button>
            </div>
            <p v-if="paired">将替换本浏览器记住的设备，其他电脑仍可使用原配对。</p>

          </form>
        </template>
        <label v-if="paired" class="wifiAuto"><input type="checkbox" v-model="reconnect" />打开 WebUI 时自动连接上次的无线设备</label>
      </section>
      <section class="lan" v-if="localHost">
        <h3>
          PP_Monitor <small>{{ monitorWifi ? "已选无线" : "已选 USB" }}</small>
        </h3>
        <div class="netRow">
          <button
            :disabled="
              !wireless || !supportsFiles || profileBusy
            "
            @click="profile(true)"
          >
            使用当前无线设备
          </button>
          <button
            :disabled="!monitorWifi || profileBusy"
            @click="profile(false)"
          >
            恢复 USB
          </button>
          <span
            >保存到当前 Windows 用户，运行中的 Monitor 将在确认后重启，关闭 WebUI
            后仍可运行。</span
          >
        </div>
      </section>
        </div>
        <section>
          <h3>
            <Wifi />设置桌宠 Wi-Fi
            <button
              v-if="connected" :disabled="busy || uploading || scanning"
              @click="scan"
            >
              <RefreshCw />{{ scanning ? "扫描中…" : "扫描" }}
            </button>
          </h3>
          <p v-if="wireless">已通过 Wi-Fi 连接。更换网络前，请断开无线连接并使用 USB。</p>
          <template v-else-if="!connected">
            <p>首次使用或更换路由器时，通过 USB 将 2.4 GHz 网络信息发送到桌宠。</p>
            <button class="outline" :disabled="busy || transferring || flashing || uploading || wifiPairing" @click="$emit('connect')"><Usb />连接 USB 配网</button>
          </template>
            <details v-if="!connected">
              <summary>没有 USB 线？通过热点配网</summary>
              <p>8 位配对码需要 261219 或更新固件。未保存网络时桌宠会开启 5 分钟热点，离线时可同时长按左右键 3 秒重开。手机或电脑连接屏幕上的 PlugPet 热点，输入屏幕密码，在浏览器打开 <a href="http://192.168.4.1/" target="_blank" rel="noopener noreferrer">192.168.4.1</a>，提交 2.4 GHz Wi-Fi。切回原网络后，再输入桌宠显示的配对码。</p>
              <p>也可以连接 USB 配网、配对。要撤销所有电脑的授权，同时按住设备三个键 8 秒。</p>
            </details>
          <template v-if="connected">
            <div class="list">
              <button
                v-for="ap in aps" :disabled="wireless || uploading"
                :key="ap.name"
                @click="
                  ssid = ap.name;
                  password = '';
                "
              >
                <strong>{{ ap.name }}</strong><small
                  >{{ ap.secure ? "加密" : "开放" }} · {{ ap.rssi }} dBm</small
                >
              </button>
            </div>
          <fieldset v-if="!wireless" :disabled="uploading">
            <label
              >网络名称<input v-model="ssid" placeholder="扫描选择或手动输入"
            /></label>
            <label
              >密码<input
                v-model="password"
                type="password"
                autocomplete="new-password"
                placeholder="开放网络留空"
                @keyup.enter="join"
            /></label>
            <button class="primary" :disabled="!ssid || scanning" @click="join">
              保存并连接
            </button>
            <p>最多保存三个网络，断线后依次重试。请在可信电脑上配网。</p>
            <button
              class="outline"
              @click="send(state[1] === 'off' ? 'on' : 'off')"
            >
              {{ state[1] === "off" ? "开启" : "关闭" }} Wi-Fi
            </button>
            <button @click="forget">忘记全部网络</button>
          </fieldset>
          </template>
        </section>
      </div>
      <div v-show="tab==='display'" class="columns">
        <section data-section="display">
            <h3><Monitor />显示屏</h3>
            <fieldset class="brightness" :disabled="!connected || busy || uploading || flashing || savingLevel || !Number.isFinite(brightness)">
              <label for="lcd-level">画面亮度 · {{ draftLevel ?? (brightness || 100) }}%</label>
              <button :disabled="brightness === 100" @click="setLevel(100)">恢复默认</button>
              <input id="lcd-level" type="range" min="30" max="200" step="5"
                :value="draftLevel ?? (brightness || 100)"
                @input="draftLevel = ($event.target as HTMLInputElement).valueAsNumber"
                @change="setLevel(($event.target as HTMLInputElement).valueAsNumber)" />
            </fieldset>
            <p role="status">{{ levelError || (savingLevel ? "正在保存亮度…" :
              connected && state.length && !brightness ? "请升级固件以启用亮度调节" :
              "100% 为原图，调高可提亮暗部，保留纯黑。松开后自动保存。") }}</p>
            <div class="angles" role="group" aria-label="顺时针旋转">
              <button v-for="angle in angles" :key="angle"
                :aria-pressed="rotation === angle"
                :disabled="!connected || busy || uploading || flashing || rotation === undefined || rotating !== undefined"
                @click="rotate(angle)">
                <ArrowUp :style="{transform:'rotate('+angle+'deg)'}" />{{ angle }}°
              </button>
            </div>
            <div class="angles mirrors" role="group" aria-label="旋转后镜像">
              <button v-for="axis in [1,2]" :key="axis" :aria-pressed="!!(mirror & axis)"
                :disabled="!connected || busy || uploading || flashing || !Number.isInteger(mirror) || rotating !== undefined"
                @click="setMirror(mirror ^ axis)">{{ axis === 1 ? "X 左右镜像" : "Y 上下镜像" }}</button>
              <button :disabled="!connected || busy || uploading || flashing || !Number.isInteger(mirror) || mirrorMode === 4 || rotating !== undefined"
                @click="setMirror(4)">跟随配置</button>
            </div>
            <p role="status">{{ !connected ? "连接设备后可设置屏幕方向" :
              rotationError || (rotating !== undefined ? "正在保存…" :
              rotation !== undefined ? "顺时针 " + rotation + "° · " + (mirrorMode === 4 ? "镜像跟随配置" : "自定义镜像") + " · 重启保留" :
              state.length ? "请升级设备固件以启用屏幕方向设置" : "正在读取方向…") }}</p>
          </section>
          <section>
            <h3><Clock3 />日期与时间</h3>
            <fieldset :disabled="!connected">
              <label
                ><input type="checkbox" v-model="auto" /> 自动网络校时</label
              >
              <label
                >UTC 偏移（分钟，北京时间 480）<input
                  v-model.number="zone"
                  type="number"
                  min="-720"
                  max="840"
                  step="15"
              /></label>
              <button
                class="outline"
                :disabled="!Number.isInteger(zone) || zone < -720 || zone > 840"
                @click="send('clock,' + zone + ',' + Number(auto))"
              >
                应用设置
              </button>
              {{ state[8] === "1" ? "网络已校时" : "尚未网络同步" }}
            </fieldset>
          </section>
      </div>
      <div v-show="tab==='ota'" class="columns">
        <section class="ota" data-section="ota">
            <h3><UploadCloud />无线升级</h3>
            <div class="pairRow">
              <div>
                <strong>{{ paired ? "已保存配对密钥" : "尚未配对" }}</strong>
                <small>{{ firmwareLabel(state[10]) || "未读取设备版本" }} {{ state[11] }}</small>
              </div>
              <button v-if="wireless" class="outline" :disabled="busy || uploading" @click="$emit('disconnect')">断开无线</button>
              <button v-else-if="connected" class="outline" :disabled="busy || uploading || flashing" @click="pair">{{ paired ? "重新配对" : "USB 配对" }}</button>
              <button v-else-if="!paired" class="outline" :disabled="busy || flashing" @click="jump('connect')">前往配对</button>
            </div>
            <label>设备 IP
              <input v-model.trim="ip" :readonly="wireless || uploading" placeholder="192.168.1.100" />
            </label>
            <div class="sourceRow">
              <label>固件来源
                <select v-model="channel" @change="changeChannel" :disabled="fwDetectBusy || uploading || downloading || !!autoUpgrading">
                  <option value="main">正式版 · main</option>
                  <option value="pre">预览版 · pre</option>
                  <option v-if="localHost" value="bundle">随包固件 · 离线</option>
                  <option value="local">本地 BIN</option>
                </select>
              </label>
              <button v-if="channel !== 'local'" class="outline" :disabled="fwDetectBusy || downloading || uploading || !!autoUpgrading" @click="fetchFirmware()">
                {{ downloading ? "获取中…" : fwDetectBusy ? "检查中…" : file ? "重新获取" : channel === "bundle" ? "读取随包固件" : "获取最新固件" }}
              </button>
              <input v-else aria-label="本地 BIN" :disabled="uploading" type="file" accept=".bin"
                @change="chooseLocalFirmware" />
            </div>
            <label class="auto"><input type="checkbox" :checked="autoFirmware"
              @change="setAutoFirmware(($event.target as HTMLInputElement).checked)" />
              自动识别并拉取新固件；空闲且未投屏时，自动安装到已配对的 USB 设备</label>
            <div v-if="autoFwNote" role="status" class="result">{{ autoFwNote }}</div>
            <div v-if="releaseNote" role="status" class="result">{{ releaseNote }}</div>
            <progress v-if="uploading" :value="progress" max="100" />
            <div v-if="otaNote || blocked" role="status">{{ otaNote || blocked }}</div>
            <button class="primary" :disabled="!!blocked || uploading || !!autoUpgrading" @click="upload(false)">
              {{ uploading ? "正在升级 · " + progress + "%" : "上传固件并重启" }}
            </button>
          </section>
        <section data-section="usb">
            <h3><Usb />有线烧录</h3>
            <p v-if="!localHost">请用 Start_WebUI.bat 打开本机 127.0.0.1 页面。</p>
            <template v-else>
              <p>USB 连接 ESP32-S3，断开串口并退出占用端口的监视器。无需配网。</p>
              <fieldset :disabled="flashing || uploading || busy">
                <div class="netRow">
                  <select aria-label="烧录串口" v-model="usbPort" style="width:auto">
                    <option value="">选择串口</option>
                    <option v-for="p in usbPorts" :key="p">{{ p }}</option>
                  </select>
                  <button @click="refreshUsb">刷新串口</button>
                </div>
                <label>PlugPet 应用固件（ppnet）
                  <input type="file" accept=".bin" @change="usbFile=($event.target as HTMLInputElement).files?.[0]" />
                </label>
                <button v-if="connected" @click="$emit('disconnect')">断开设备连接</button>
                <button v-else class="primary" :disabled="!usbFile || !usbPort" @click="flashUsb">
                  {{ flashing ? "正在烧录…" : "开始有线烧录" }}
                </button>
              </fieldset>
              <progress v-if="flashing" />
              <p role="status">{{flashNote}}</p>
              <small>若停在 Connecting，按住 BOOT，点按 RESET 后松开 BOOT。</small>
            </template>
          </section>
      </div>
      <div v-show="tab==='web'">
        <section class="ota" data-section="web">
            <h3><RefreshCw />WebUI 更新</h3>
            <div class="versions">
              <div><small>本机版本</small><strong>{{ webVersion }}</strong></div>
              <div><small>{{ webTag.startsWith('firmware-pre-') ? '预览版' : '正式版' }} · 最新发布</small>
                <strong>{{ webTag.slice(-6) || '—' }}</strong></div>
              <div><small>上次成功检查</small><span>{{ checkedAt ? new Date(checkedAt).toLocaleString() : '尚未检查' }}</span></div>
            </div>
            <template v-if="localHost">
              <div class="sourceRow">
                <label>更新通道
                  <select v-model="webChannel" :disabled="working" @change="checkUpdate(false)">
                    <option value="main">正式版 · main</option>
                    <option value="pre">预览版 · pre</option>
                  </select>
                </label>
                <button class="outline" :disabled="working" @click="checkUpdate(true)">{{ working ? "处理中…" : "检查更新" }}</button>
              </div>
              <progress v-if="working" aria-label="更新处理中" />
              <div class="result" role="status">{{ updateNote }}</div>
              <a v-if="webTag" :href="releases+'/tag/'+webTag" target="_blank" rel="noopener" style="color:var(--accent)">查看此版本的更新说明 ↗</a>
              <label class="auto"><input type="checkbox" :checked="webAutoInstall"
                @change="setWebAutoInstall(($event.target as HTMLInputElement).checked)" />
                自动安装已校验的页面更新（断开设备并空闲 60 秒后）</label>
              <small v-if="connected || uploading || flashing">自动安装会等待断开设备、停止烧录/投屏并保持空闲；也可手动更新。</small>
              <button class="primary" v-if="available && !desktopRequired" :disabled="working || connected || busy || uploading || flashing" @click="install()">{{ webReady ? "安装并刷新" : "重试下载并安装" }}</button>
              <button v-if="hasBackup" :disabled="working || connected || busy || uploading || flashing" @click="install(true)">恢复上一版页面</button>
            </template>
            <small v-else>请在服务所在电脑通过 127.0.0.1 打开更新功能。</small>
            <button v-if="localHost" :class="desktopRequired?'primary':'outline'" @click="checkDesktop">检查所有更新</button>
            <small v-if="desktopNote" role="status">{{ desktopNote }}</small>
            <small>更新中心会检查桌面程序、WebUI 和固件。安装桌面包不会刷写设备。</small>
            <a :href="releases" target="_blank" rel="noopener" style="color:var(--accent)">下载完整包（含服务程序） ↗</a>
          </section>
      </div>
    </div>
  </div>
</template>
<style scoped>
.net {container-type:inline-size}
.quickNav {
  display:flex;
  flex-wrap:wrap;
  height:auto;
  overflow:visible;
  padding:0;
  gap:0;
  margin:0 0 18px;
  background:none;
  border:0;
  border-bottom:1px solid var(--line);
}
.net .quickNav button {border-radius:0; color:var(--quiet); padding:14px 18px}
.net .quickNav button[aria-pressed=true] {color:var(--accent);box-shadow:inset 0 -2px currentColor}
.stack {display:grid;gap:16px;min-width:0}
.backup {display:flex;align-items:center;gap:22px;flex-wrap:wrap}
.backup div {flex:1 1 360px}
.notice {padding:10px 16px;background:var(--wash);border-radius:10px}
.auto {display:flex;align-items:flex-start;gap:8px;margin:10px 0;color:var(--quiet);font-size:13px}
.auto input {width:auto;flex:none;margin-top:2px}
header h2 {overflow-wrap:anywhere;font-size:16px}
.net .wrap header {background:none;border:0;padding:0;margin:0 0 18px}
.net header > div {display:flex;align-items:center;gap:6px 16px;flex-wrap:wrap;flex:1}
.net header span {color:var(--quiet);font-size:13px}
.net .wrap section {border-radius:8px;padding:20px}
.net .columns {align-items:start}
.net .wrap .columns h3 {font-size:16px;margin-bottom:12px}
.net .wrap .columns p {color:var(--quiet);line-height:1.65}
.net .wrap .columns p[role=status] {color:var(--accent)}
.net .wrap .columns .codePair {background:none;padding:0;margin-top:16px}

header > div,section {min-width:0}

h3 {flex-wrap:wrap}
.net .list button {margin:3px 0;background:var(--surface)}
.net .list small {white-space:nowrap}
.net .stack :deep(.card) {margin-top:0}
.net .brightness input {padding:0;margin:4px 0;height:20px}
@container (max-width: 790px) {
  .wrap .columns {grid-template-columns:minmax(0,1fr)}
  .wrap section,.wrap header {padding:16px}
  .net .quickNav button {padding:12px 9px}
  .quickNav button {font-size:13px}
}

.angles {display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:6px}
.brightness {display:grid;grid-template-columns:1fr auto;align-items:center;gap:8px;border:0;padding:0;margin:0;min-width:0}
.brightness input {grid-column:1/-1;width:100%;padding:0;accent-color:var(--accent)}
.brightness + p {margin-bottom:16px}
.angles.mirrors {margin-top:10px; grid-template-columns:repeat(3,minmax(0,1fr))}
.angles button {display:flex;flex-direction:column;align-items:center;gap:6px;margin:0;padding:10px 0;border:1px solid var(--line)}
.net .angles button[aria-pressed=true] {color:var(--accent);border-color:var(--accent);background:var(--wash)}
.angles + p {margin-bottom:0;font-size:13px}

.ota { display:grid; grid-template-columns:minmax(0,1fr); gap:16px; container-type:inline-size; }
.ota h3, .ota label, .ota button, .ota input:not([type="checkbox"]) { margin:0; }
.ota label { display:grid; gap:8px; min-width:0; }
.ota :is(select,input,button) { min-width:0; max-width:100%; min-height:40px; }
.ota select {display:block; width:100%; background:var(--surface); color:inherit; border:1px solid var(--line); border-radius:8px;}
.ota .pairRow, .ota .sourceRow { display:flex; align-items:center; gap:12px; justify-content:space-between; flex-wrap:wrap; }
.ota .pairRow small { display:block; margin-top:5px; color:var(--quiet); }
.ota .sourceRow {align-items:end}
.sourceRow label { flex:1 1 160px; }
.sourceRow input { flex:1 1 190px; }
.ota [role=status] {overflow-wrap:anywhere; font-size:13px; line-height:1.6; color:var(--quiet)}
.ota .result { padding:10px 12px; border-radius:8px; background:var(--surface);color:var(--accent) }
@container (max-width:310px) { .sourceRow button {width:100%} }


.lan form.codePair {
  display: grid;
  grid-template-columns: minmax(0,1fr);
  gap: 10px;
  margin-top: 18px;
  padding: 18px;
  background: var(--surface);
  border-radius: 12px;
}
.lan .codePair > * { margin: 0; }
.lan .codePair strong { font-size: 15px; }
.lan .codePair .netRow { display: grid; grid-template-columns: minmax(0,1fr) auto; }
.lan .codePair .netRow input { width: 100%; max-width: none; height: 42px; }
.lan .codePair .netRow button { min-height: 42px; }
.lan .codePair details { border-top: 1px solid var(--line); margin-top: 6px; }
.lan form.netRow input { max-width: none; flex: 1 1 170px; }
.lan form.netRow { flex-wrap: wrap; gap: 8px; }
.lan form.netRow :is(label,input), .lan .codePair .netRow input:not([type="checkbox"]) { margin: 0; }
.lan { container-type: inline-size; }
@container (max-width: 340px) {
  .lan .codePair .netRow { grid-template-columns: minmax(0,1fr); }
}
.lan form.netRow label { font-size: 13px; color: var(--quiet); }
@media (max-width: 1150px) {
  .lan form.codePair { padding: 14px; }
}

.codePair p,.wifiAuto { font-size:13px; line-height:1.65; color:var(--quiet); }
.codePair summary { cursor:pointer; font-size:13px; margin-top:14px; }
.codePair .netRow input { min-width:0; font:600 18px monospace; text-align:center; letter-spacing:0.1em; }
.wifiAuto { display:flex; align-items:center; gap:8px; margin-top:12px; }
.wifiAuto input { width:auto; }
.netRow {
  display: flex;
  align-items: center;
  flex-wrap: wrap;
  gap: 12px;
  margin-top: 10px;
}
.netRow input {
  max-width: 220px;
}
.netRow span {
  font-size: 13px;
  opacity: 0.8;
}
.netRow strong + span {
  flex: 1;
}
.wrap {
  box-shadow: none;
  max-width: 1240px;
  margin: auto;
}
header,
section {
  background: var(--pane);
  border: 1px solid var(--line);
  border-radius: 16px;
  padding: 24px;
}
header,
h3,
.list button {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
}
h2 {
  margin: 8px 0;
}
h3 {
  justify-content: flex-start;
  margin: 0 0 16px;
  font-size: 17px;
}
h3 button,
.list small {
  margin-left: auto;
}
small,
h3 svg,
header span,
p[role] {
  color: var(--accent);
}
header { height: auto; flex-wrap: wrap; }
.columns {
  display: grid;
  grid-template-columns: minmax(0, 1.1fr) minmax(0, 1fr);
  gap: 16px;
  align-items: start;
}

fieldset {
  border: 0;
  padding: 0;
  min-width: 0;
}
label,
input:not([type="checkbox"]),
progress {
  display: block;
  width: 100%;
  margin: 12px 0;
}
input:not([type="checkbox"]) {
  background: var(--surface);
  padding: 11px;
  border: 1px solid var(--line);
  border-radius: 8px;
}
input[type="checkbox"] { width: auto; vertical-align: middle; }
.list {
  min-height: 0;
  padding: 0;
  max-height: 250px;
  overflow: auto;
}
.list button {
  width: 100%;
}
strong {
  overflow: hidden;
  text-overflow: ellipsis;
}
p {
  font-size: 14px;
  min-height: 20px;
  line-height: 1.6;
}
svg {
  width: 18px;
  height: 18px;
}
.versions {display:grid; grid-template-columns:repeat(auto-fit,minmax(130px,1fr)); gap:8px}
.versions div {display:grid;align-content:start;gap:6px;padding:12px;background:var(--surface);border-radius:8px}
.versions small {color:var(--quiet)}
.versions strong {font-size:20px;font-variant-numeric:tabular-nums}
.versions span {font-size:13px}
[data-section=web] progress {width:100%;accent-color:var(--accent)}
</style>
