<script setup lang="ts">
import { ref, computed } from "vue";
import Media from "./Media.vue";
import appIcon from "../plugpet.ico?inline";
import { Settings2 } from "lucide-vue-next";
import { readSystem, setSystem } from "./system";
const system = ref(false);
const sys = computed(() => readSystem(text.value));
function changeSystem(key: "bg" | "mirror", value: string) {
  text.value = setSystem(text.value, key, value);
  status.value = "系统配置已修改。保存配置可下载文件，写入配置后设备生效。";
  persist();
}
const media = ref(false);
const manualMode = ref(false);
import { bridge, channel, localHost } from "./bridge";
import { storage } from "./files";
import { autoIndexResources, describeIndex } from "./resourceIndex";
import { watch, watchEffect } from "vue";
import { onMounted, onUnmounted } from "vue";
import { defaults, defaultGpios, touchGpios, thresholds, type sample } from "./touch";
import {
  buildCommand,
  defaultCommand,
  draftError,
  parseCommand,
  rawCommandError,
  type ClearTarget,
  type CommandDraft,
} from "./commands";
const scale = computed(() =>
  Math.max(30, ...(props.live ?? []).map((c) => c.press * 1.25)),
);
function percent(v: number | null) {
  return Math.min(100, Math.max(0, ((v ?? 0) * 100) / scale.value)) + "%";
}
const tuning = ref(false),
  pairs = ref(defaults()),
  pins = ref(defaultGpios()),
  thresholdError = ref("");
function addResource(raw: string, written: boolean) {
  text.value = raw;
  inspection.value = written ? "素材已校验 · 配置待写入" : "新资源需解压到 TF 卡";
  status.value = written ? "已添加素材索引。点击「写入配置」将索引、触摸事件和阈值一起发送到设备。" : "请先解压素材，再写入配置。";
  persist();
}
import {
  MousePointer2,
  Activity,
  Images,
  Folder,
  FileOutput,
  ArrowDownToLine,
  FolderOpen,
  Download,
  Upload,
  Usb,
  Wifi,
  Play,
  Trash2,
  ChevronUp,
  ChevronDown,
  Plus,
  Pencil,
} from "lucide-vue-next";
import {
  events,
  parseConfig,
  checkCommand,
  readDevice,
  writeDevice,
} from "./workspace";
const props = defineProps<{
  transferring: boolean;
  wifiIp: string;
  live?: ReturnType<typeof sample>;
  connected: boolean;
  visible: boolean;
  ask: (cmd: string) => Promise<string>;
  send: (cmd: string) => Promise<void>;
  download: (file: Blob, name: string) => void;
}>();
const emit = defineEmits<{
  backup: [];
  connect: [];
  network: [];
  transfer: [boolean];
  use: [string];
}>();
const local = "plugpet.config.v1";
const landing = computed(() => !media.value && !tuning.value && !text.value && (system.value || !manualMode.value));
const initialStatus = "打开本地 config.txt，或连接 ESP32 后读取设备配置。";
const text = ref(""),
  status = ref(initialStatus),
  source = ref("未加载");
const original = ref("");
const pane = ref<HTMLElement>();
watch([system, tuning, media], () => { if (pane.value) pane.value.scrollTop = 0; });
function selectTrigger(i: number) {
  if (i === index.value || !discardCommand()) return;
  index.value = i;
  reset();
  if (pane.value) pane.value.scrollTop = 0;
}
function enterColor(input: HTMLInputElement) {
  const hex = input.value.trim().replace(/^#/, "").toUpperCase();
  if (/^[0-9A-F]{6}$/.test(hex)) changeSystem("bg", hex);
  else status.value = "请输入 6 位十六进制颜色，例如 FF8800。";
  input.value = sys.value.bg;
}
const pending = ref(false);
const link = computed(() => props.wifiIp ? "Wi-Fi · " + props.wifiIp : "UART");
const writingMedia = ref(false);
function mediaTransfer(active: boolean) {
  writingMedia.value = active;
  emit("transfer", active);
}
const noReply = ref(false);
watchEffect((cleanup) => {
  noReply.value = false;
  if (!props.visible || !props.connected || !tuning.value || pending.value || props.transferring)
    return;
  let attempts = 0,
    sending = false,
    stopped = false;
  const timer = window.setInterval(async () => {
    if (document.hidden || sending) return;
    const current = props.live?.[0];
    if (current) attempts = 0;
    noReply.value = !current && attempts >= 6;
    const extended = current
      ? current.perChannel
      : attempts < 2 || attempts % 2 === 1;
    if (!current) attempts++;
    if (noReply.value && attempts % 5 !== 0) return;
    sending = true;
    try {
      await props.send(extended ? "cn:touch,channels" : "cn:touch");
    } catch (e) {
      if (!stopped) status.value = String(e);
    } finally {
      sending = false;
    }
  }, 500);
  cleanup(() => {
    stopped = true;
    clearInterval(timer);
  });
});
try {
  const draft = localStorage.getItem(local);
  if (draft) {
    parseConfig(draft);
    text.value = draft;
    source.value = "浏览器草稿";
    status.value = "已恢复上次工作区。写卡前会核对设备原配置。";
    original.value = localStorage.getItem(local + ".base") || "";
  }
} catch {}
const cfg = computed(() => parseConfig(text.value || "[event]"));
const index = ref(0),
  event = computed(() => events[index.value]),
  actions = computed(() => cfg.value.actions(event.value.key));
const input = ref<HTMLInputElement>(),
  folder = ref<HTMLInputElement>(),
  inspection = ref(""),
  cmd = ref(""),
  edit = ref(-1);
const draft = ref<CommandDraft | null>(null);
const cmdError = computed(() =>
  draft.value ? draftError(draft.value) : rawCommandError(cmd.value),
);
const overlayHint = computed(() => {
  const d = draft.value;
  if (!d || d.kind === "clear") return "";
  if (!d.overlay)
    return "替换当前画面：先隐藏原有的界面、图片和动画，再单独显示当前内容。";
  return d.kind === "anim"
    ? "上一帧画面会冻结为背景，再在背景上播放当前动画；背景不会跟随旧画面变化。"
    : "保留当前画面作为背景，把当前内容叠在最前；透明区域可透出下方内容。";
});
const clearHint = computed(() => {
  const d = draft.value;
  if (!d || d.kind !== "clear") return "";
  const scope =
    d.clearTarget === "ui"
      ? "全部界面"
      : d.clearTarget === "anim"
        ? "动画及其冻结的叠加快照"
        : d.clearTarget === "img"
          ? "全部图片"
          : "全部界面、动画和图片";
  return `将隐藏${scope}。素材缓存和动态组件会保留，可用资源按钮重新显示。`;
});
const clearOptions: ReadonlyArray<readonly [ClearTarget, string, string]> = [
  ["all", "全部画面", "隐藏全部界面、动画和图片"],
  ["ui", "全部界面", "只隐藏界面，保留动画和图片"],
  ["anim", "动画和叠加快照", "停止当前动画并隐藏冻结的叠加快照"],
  ["img", "全部图片", "只隐藏图片，保留界面和动画"],
];
const info = [
  "松开时立即执行",
  "按下时立即执行",
  "松开后等待已启用的动画回报，再执行接续动作",
  "接续阶段需要的回报到齐后执行，可用于恢复待机",
];
function readThresholds() {
  try {
    const config = thresholds(text.value);
    pairs.value = config.values;
    pins.value = config.gpios;
    thresholdError.value = config.invalidPins ? "引脚配置无效，请选择可用引脚或恢复默认引脚。" : "";
  } catch (e) {
    thresholdError.value = String(e);
  }
}
watch(text, readThresholds, { immediate: true });
function changePin(i: number, event: Event) {
  const pin = Number((event.target as HTMLSelectElement).value);
  const other = pins.value.indexOf(pin);
  if (other >= 0) pins.value[other] = pins.value[i];
  pins.value[i] = pin;
  editThresholds();
}
function editThresholds() {
  try {
    text.value = thresholds(text.value).update(pairs.value, pins.value);
    thresholdError.value = "";
    status.value = "触摸配置已更新到工作区。点击「写入配置」保存到 TF 卡并重载。";
    persist();
  } catch (e) {
    thresholdError.value = String(e);
  }
}
function persist() {
  try {
    localStorage.setItem(local + ".base", original.value);
    localStorage.setItem(local, text.value);
  } catch {
    status.value = "无法写入浏览器草稿，请下载配置备份";
  }
}
function reset() {
  edit.value = -1;
  cmd.value = "";
  draft.value = null;
}
let discoveryToken = 0;
async function hostCardPaths() {
  const result = await bridge<{ files: { path: string }[] }>("sdcardScan");
  return result.files.map((file) => file.path);
}
async function deviceCardPaths(ip: string) {
  const controller = new AbortController();
  const api = storage(await channel(ip, "files"), controller.signal);
  const paths: string[] = [];
  async function walk(directory: string) {
    for (const entry of await api.list(directory)) {
      const path = directory ? directory + "/" + entry.name : entry.name;
      if (entry.folder) await walk(path);
      else paths.push(path);
    }
  }
  await walk("");
  return paths;
}
async function discoverResources(raw: string) {
  if (!raw) return;
  const token = ++discoveryToken;
  let paths: string[] = [], place = "";
  try {
    if (props.connected && props.wifiIp) {
      place = "设备 TF 卡";
      try {
        paths = await deviceCardPaths(props.wifiIp);
      } catch (error) {
        if (!localHost) throw error;
        place = "本地 sdcard";
        paths = await hostCardPaths();
      }
    } else if (localHost) {
      place = "本地 sdcard";
      paths = await hostCardPaths();
    } else return;
  } catch (error) {
    if (token === discoveryToken && text.value === raw)
      inspection.value = "未能自动检查素材：" + String(error).replace(/^Error:\s*/, "");
    return;
  }
  if (token !== discoveryToken || text.value !== raw) return;
  const indexed = autoIndexResources(raw, paths);
  if (!indexed.added.length) return;
  text.value = indexed.text;
  inspection.value = describeIndex(indexed.added) + "。" + place + "上未写入索引的素材现在可以选用。";
  status.value = "已加载配置，并自动补入素材索引。索引目前只在工作区中，点击「写入配置」后设备才会识别。";
  persist();
}
function selectEvents() {
  system.value = false;
  media.value = false;
  tuning.value = false;
  if (props.visible && text.value) void discoverResources(text.value);
}
function rediscoverOnReturn() {
  if (props.visible && text.value) void discoverResources(text.value);
}
onMounted(() => {
  window.addEventListener("focus", rediscoverOnReturn);
  document.addEventListener("visibilitychange", rediscoverOnReturn);
});
onUnmounted(() => {
  window.removeEventListener("focus", rediscoverOnReturn);
  document.removeEventListener("visibilitychange", rediscoverOnReturn);
});
function replace(raw: string, name: string, files?: File[]) {
  parseConfig(raw);
  if (
    (cmd.value || (text.value && raw !== text.value)) &&
    !confirm("替换工作区配置？未保存的系统、事件和阈值修改会被覆盖。")
  )
    return;
  original.value = raw;
  const indexed = files
    ? autoIndexResources(raw, files.map((file) => file.webkitRelativePath.split("/").slice(1).join("/")))
    : { text: raw, added: [] };
  inspection.value = files ? inspectFiles(indexed.text, files) : "";
  text.value = indexed.text;
  source.value = name;
  index.value = 0;
  reset();
  status.value = "已加载配置。" + (indexed.added.length ? describeIndex(indexed.added) + "。" : "") + "素材仍保存在 TF 卡，不通过串口传图。";
  persist();
  if (!files) void discoverResources(indexed.text);
}
function inspectFiles(raw: string, files: File[]) {
  const paths = new Set(
    files.map((f) =>
      f.webkitRelativePath.split("/").slice(1).join("/").toLowerCase(),
    ),
  );
  const absent: string[] = [];
  for (const r of parseConfig(raw).resources) {
    const dir = (r.dir || "")
      .replaceAll("\\", "/")
      .replace(/^\/+|\/+$/g, "")
      .toLowerCase();
    if (r.kind === "img") {
      const path = dir.endsWith(".espimg")
        ? dir
        : dir +
          "/" +
          (r.name.toLowerCase() || dir.split("/").pop()) +
          ".espimg";
      if (!paths.has(path)) absent.push("图片 " + r.id);
    } else if (r.kind === "ui") {
      if (!paths.has(dir)) absent.push("界面 " + r.id);
    } else {
      const prefix = r.prefix?.toLowerCase() || dir.split("/").pop();
      const n = Number(r.frames);
      if (!Number.isInteger(n) || n <= 0 || n > 65535) {
        absent.push("动画 " + r.id + " 帧数异常");
        continue;
      }
      let missing = 0;
      for (let i = 0; i < n; i++)
        if (
          !paths.has(
            dir + "/" + prefix + "_" + (Number(r.start || 0) + i) + ".espimg",
          )
        )
          missing++;
      if (missing) absent.push("动画 " + r.id + " 缺 " + missing + " 帧");
    }
  }
  return absent.length
    ? "请核对：" + absent.join("，")
    : "界面、图片和动画帧路径检查通过";
}
async function open(e: Event) {
  const el = e.target as HTMLInputElement,
    files = Array.from(el.files || []),
    file =
      el === folder.value
        ? files.find((f) => /^[^/]+\/config\.txt$/i.test(f.webkitRelativePath))
        : files[0];
  el.value = "";
  if (!file) {
    status.value = "目录根部未找到 config.txt";
    return;
  }
  try {
    if (file.size > 65536) throw Error("文件超过 64 KiB");
    replace(
      new TextDecoder("utf-8", { fatal: true, ignoreBOM: true }).decode(
        await file.arrayBuffer(),
      ),
      file.webkitRelativePath || file.name,
      el === folder.value ? files : undefined,
    );
  } catch (err) {
    status.value = String(err);
  }
}
function store(list: string[]) {
  try {
    text.value = cfg.value.update(event.value.key, list);
    reset();
    status.value = "事件已更新至工作区，尚未写入配置。";
    persist();
  } catch (err) {
    status.value = String(err);
  }
}
function syncDraft() {
  draft.value = parseCommand(cmd.value)?.draft ?? null;
}
function discardCommand() {
  return !cmd.value || cmd.value === actions.value[edit.value] || confirm("当前指令尚未应用，放弃修改？");
}
function editAction(i: number, line: string) {
  if (!discardCommand()) return;
  edit.value = i;
  cmd.value = line;
  syncDraft();
}
function chooseResource(r: { kind: string; id: number }) {
  if (r.kind !== "anim" && r.kind !== "img" && r.kind !== "ui") return;
  draft.value = defaultCommand(r.kind, r.id);
  cmd.value = buildCommand(draft.value);
}
function chooseClear(target: ClearTarget) {
  draft.value = { ...defaultCommand("clear", 0), clearTarget: target };
  cmd.value = buildCommand(draft.value);
}
function updateNumber(
  key: "index" | "x" | "y" | "loops",
  nullable: boolean,
  event: Event,
) {
  const d = draft.value;
  if (!d || d.kind === "clear") return;
  const raw = (event.target as HTMLInputElement).value;
  const value = raw === "" ? null : Number(raw);
  if (key === "x" || key === "y") d[key] = nullable ? value : (value ?? 0);
  else d[key] = value ?? 0;
}
watch(
  draft,
  (value, previous) => {
    // Parsing an existing command must preserve omitted fields until a control changes.
    if (value && value === previous) cmd.value = buildCommand(value);
  },
  { deep: true },
);
function change(i: number, d: number) {
  if (!discardCommand()) return;
  const list = actions.value.slice();
  const [s] = list.splice(i, 1);
  if (d) list.splice(i + d, 0, s);
  store(list);
}
function apply() {
  if (cmdError.value) {
    status.value = cmdError.value;
    return;
  }
  const list = actions.value.slice();
  list[edit.value < 0 ? list.length : edit.value] = cmd.value.trim();
  store(list);
}
function build() {
  if (!draft.value) {
    status.value = "请选择资源或清除范围，或手动输入受支持的显示指令。";
    return;
  }
  if (cmdError.value) {
    status.value = cmdError.value;
    return;
  }
  cmd.value = buildCommand(draft.value);
  status.value =
    draft.value.kind === "clear"
      ? "清除指令已更新。它只隐藏画面，不卸载素材缓存或删除动态组件。"
      : draft.value.overlay
        ? "已生成叠加指令：当前内容会显示在上一画面之上。"
        : "已生成替换指令：当前内容将替换已有画面，再添加到事件或立即执行。";
}
async function run(line: string) {
  try {
    checkCommand(line);
    const problem =
      draft.value && line === cmd.value ? cmdError.value : rawCommandError(line);
    if (problem) throw Error(problem);
    await props.send(line.replace(/^(sa|su|ev|pl|ul|ef|cn|clr),/i, "$1:"));
    status.value = "已发送 " + line;
  } catch (err) {
    status.value = String(err);
  }
}
defineExpose({saveLocal});
function saveLocal() {
  if (writingMedia.value || pending.value || props.transferring) return;
  if (!text.value) { status.value = "请先读取或打开配置。"; return; }
  if (thresholdError.value) { status.value = thresholdError.value; return; }
  if (cmd.value) { status.value = "当前指令未应用，请先添加到事件或清空。"; selectEvents(); return; }
  download(text.value);
  status.value = "已请求下载 config.txt，设备配置未改变。";
}
function download(raw: string, name = "config.txt") {
  props.download(new Blob([raw], { type: "text/plain" }), name);
}
async function transfer(write: boolean) {
  if (pending.value || writingMedia.value) return;
  pending.value = true;
  emit("transfer", true);
  try {
    status.value = "正在读取设备配置…";
    const remote = await readDevice(
      props.ask,
      (n) => (status.value = "读取配置 " + n + "%"),
    );
    if (!write) {
      replace(remote, "ESP32");
      return;
    }
    if (remote !== original.value && remote !== text.value) {
      throw Error(
        "设备配置与工作区来源不一致，已停止写入。可手动备份设备配置，保存草稿后再读取设备。",
      );
    }
    if (remote === text.value) {
      status.value = "配置已一致，无需重复写卡。";
      return;
    }
    if (
      !confirm(
        "将通过 " + link.value + " 写入 config.txt（含触摸引脚、阈值、事件和资源索引），不传素材。写入后将重载设备，继续吗？",
      )
    ) {
      status.value = "已取消";
      return;
    }
    await writeDevice(
      text.value,
      props.ask,
      (n) => (status.value = "发送配置 " + n + "%"),
    );
    original.value = text.value;
    if (inspection.value === "素材已校验 · 配置待写入") inspection.value = "素材与配置已写入";
    status.value = "设备已确认写入并重载。可用设备测试检查事件。";
    persist();
  } catch (err) {
    status.value = String(err);
  } finally {
    pending.value = false;
    emit("transfer", false);
  }
}
watch(
  () => [props.visible, props.connected, props.wifiIp],
  ([visible]) => {
    if (visible && text.value) void discoverResources(text.value);
  },
  { immediate: true },
);
</script>
<template>
  <fieldset :disabled="pending || (transferring && !writingMedia)" class="work">
    <div class="rail" :inert="writingMedia">
      <div class="sections" role="group" aria-label="工作区功能">
        <button :aria-pressed="system" :class="{ chosen: system }" @click="system = true; media = false; tuning = false">
          <Settings2 />系统配置
        </button>
        <button
          :aria-pressed="!system && !media && !tuning"
          @click="selectEvents"
        >
          <MousePointer2 />触摸事件
        </button>
        <button
          :aria-pressed="tuning"
          @click="
            system = false;
            media = false;
            tuning = true;
          "
        >
          <Activity />触摸阈值
        </button>
        <button
          :aria-pressed="media"
          @click="
            system = false;
            media = true;
            tuning = false;
          "
        >
          <Images />素材制作
        </button>
      </div>

      <div class="files" v-show="!landing">
        <input hidden ref="input" type="file" accept=".txt" @change="open" />
        <input
          hidden
          ref="folder"
          type="file"
          webkitdirectory
          multiple
          @change="open"
        />
        <button @click="folder?.click()"><Folder />打开目录</button>
        <button @click="input?.click()"><FolderOpen />打开配置</button>
        <button :disabled="!connected" @click="transfer(false)" title="从设备读回 config.txt"><ArrowDownToLine />读取配置</button>
      </div>
    </div>
    <div class="desk">
      <div class="summaryLine" v-if="!landing && !media" :inert="writingMedia">
        <button v-if="!text" @click="manualMode = false; selectEvents()">选择配置来源</button>
        <template v-else>
          <b :title="source">{{ source }}</b>
          <span>{{ cfg.resources.filter(r => r.kind === 'anim').length }} 动画 · {{ cfg.resources.filter(r => r.kind === 'img').length }} 图片 · {{ cfg.resources.filter(r => r.kind === 'ui').length }} 界面</span>
          <span v-if="inspection">{{ inspection }}</span>
          <span class="grow"></span>
          <button v-if="connected" @click="emit('backup')" title="从设备下载原配置"><Download />备份设备配置</button>
          <button :disabled="!!thresholdError || !!cmd" @click="emit('use', text)"><FileOutput />用于界面导出</button>
        </template>
      </div>
      <div ref="pane" class="bodyPane">
        <div v-show="media">
        <Media
          :active="media && visible"
          :base="text"
          :wifi-ip="connected ? wifiIp : ''"
          @transfer="mediaTransfer"
          :download="props.download"
          @add="addResource"
        />
        </div>
        <section v-if="system && text" class="sysPanel">
          <div class="sample">
            <div class="screenMock" :style="{background:'#' + sys.bg}">
              <div :style="{transform:'scale(' + (sys.mirror.includes('x') ? -1 : 1) + ',' + (sys.mirror.includes('y') ? -1 : 1) + ')'}">
                <img :src="appIcon" width="55" height="55" alt="" />
                <strong>PlugPet</strong>
              </div>
            </div>
            <span>方向示意 · 240 × 240</span>
          </div>
          <div class="screenSettings">
            <h3>屏幕底色</h3>
            <div class="colors">
              <input type="color" aria-label="选择底色" :value="'#' + sys.bg" @input="changeSystem('bg', ($event.target as HTMLInputElement).value.slice(1).toUpperCase())" />
              <label>#<input aria-label="十六进制底色" maxlength="7" :value="sys.bg" @change="enterColor($event.target as HTMLInputElement)" @keydown.enter="($event.target as HTMLInputElement).blur()" /></label>
              <button v-for="color in ['000000','FFFFFF','232323','007398']" :key="color" :style="{background:'#'+color}" :title="'#'+color" :aria-label="'底色 #'+color" :aria-pressed="color===sys.bg" @click="changeSystem('bg',color)"></button>
            </div>
            <h3>屏幕镜像</h3>
            <div class="mirrorOptions" role="group" aria-label="屏幕镜像">
              <button v-for="(label, i) in ['不镜像', '水平 X', '垂直 Y', '双向 XY']" :key="i"
                :aria-pressed="sys.mirror === ['', 'x', 'y', 'xy'][i]"
                @click="changeSystem('mirror', ['', 'x', 'y', 'xy'][i])">{{ label }}</button>
            </div>
            <p>改变整屏方向，原始素材保持不变。写入配置后在设备上生效。</p>
          </div>
        </section>
        <div v-if="tuning">
          <p>
            按下阈值越低越灵敏。松开值必须低于按下值。默认按下 15%，松开 5%。
          </p>
          <p role="status" v-if="connected && !live && noReply">
            未收到触摸数据，正在自动重试。若 Monitor
            正在运行，请暂停高频插件。也可在串口终端发送
            cn:touch，检查固件是否返回 bk:touch。
          </p>
          <p v-if="live && !live[0].perChannel">
            设备返回全局阈值。若要独立调整三路阈值，请更新固件。
          </p>
          <div class="tools pinTools" v-if="text">
            <span>左 / 中 / 右</span>
            <button :disabled="pending" @click="pins = [1, 2, 7]; editThresholds()">备用 1 / 2 / 7</button>
            <button :disabled="pending" @click="pins = defaultGpios(); editThresholds()">恢复默认引脚 4 / 5 / 6</button>
          </div>
          <p>换脚需 261222 或更新固件。选择已用引脚会交换两键。断电接线，写入配置后松手约 2 秒完成校准。</p>
          <p v-if="text && live && live.some((c, i) => c.gpio !== pins[i])" class="warning" role="status">
            设备采样引脚与所选不同。写入后请核对卡片顶部的实际 GPIO，若未改变请检查固件版本。
          </p>
          <div class="sensors">
            <div v-for="(label, i) in ['左键', '中键', '右键']" :key="label">
              <div class="reading" :class="{ pressed: live?.[i].pressed }">
                <div class="channel">
                  <strong
                    >{{ label }} · GPIO{{ live?.[i].gpio ?? pins[i] }}</strong
                  ><b>{{
                    live
                      ? live[i].pressed
                        ? "按下"
                        : "松开"
                      : connected
                        ? pending
                          ? "传输中"
                          : noReply
                            ? "无应答"
                            : "采样中"
                        : "离线"
                  }}</b>
                </div>
                <div class="channel">
                  <strong class="delta">{{
                    live
                      ? ((live[i].change ?? 0) > 0 ? "+" : "") + live[i].delta
                      : "—"
                  }}</strong><small>变化率</small>
                </div>
                <div
                  class="meter"
                  :title="
                    '量程 0–' + scale + '%，短线为设备松开值，长线为按下值'
                  "
                >
                  <div
                    :style="{ width: percent(live?.[i].change ?? null) }"
                  ></div>
                  <template v-if="live"
                    ><i :style="{ left: percent(live[i].release) }" /><i
                      :style="{ left: percent(live[i].press) }"
                  /></template>
                </div>
                <div class="stats">
                  <span
                    >原始<strong>{{ live?.[i].raw ?? "—" }}</strong></span
                  ><span
                    >滤波<strong>{{ live?.[i].filtered ?? "—" }}</strong></span
                  ><span
                    >基线<strong>{{ live?.[i].base ?? "—" }}</strong></span
                  >
                </div>
                <small>{{
                  live
                    ? "设备按下 " +
                      live[i].press +
                      "% · 松开 " +
                      live[i].release +
                      "%"
                    : connected
                      ? pending
                        ? "配置传输期间暂停采样"
                        : noReply
                          ? "正在重试…"
                          : "等待设备采样…"
                      : "未连接设备"
                }}</small>
              </div>
              <label>触摸引脚
                <select :aria-label="label + '触摸引脚'" :disabled="!text || pending" :value="pins[i]" @change="changePin(i, $event)">
                  <option v-for="pin in touchGpios" :key="pin" :value="pin">GPIO{{ pin }}</option>
                </select>
              </label>
              <label v-for="(field, j) in ['按下 %', '松开 %']"
                >{{ field }}
                <input
                  type="number"
                  :aria-label="label + field"
                  min="1"
                  max="100"
                  :disabled="!text"
                  v-model.number="pairs[i * 2 + j]"
                  @input="editThresholds"
                />
              </label>
            </div>
          </div>
          <p v-if="!text">请先读取设备配置或打开 config.txt。</p>
          <div class="tools" v-else>
            <button
              :disabled="!live"
              @click="
                pins = live!.map(c => c.gpio);
                pairs = live!.flatMap((c) => [c.press, c.release]);
                editThresholds();
              "
            >
              填入设备值
            </button>
            <button
              @click="
                pairs = defaults();
                editThresholds();
              "
            >
              恢复默认阈值
            </button>
            <button v-if="thresholdError" @click="readThresholds">
              撤销无效输入
            </button>
            <span v-if="cmd">请先在触摸事件中应用或清空待编辑指令。</span>
          </div>
        </div>
        <p v-if="thresholdError" class="warning">{{ thresholdError }}</p>
        <section class="workStart" v-if="landing">
          <h2>打开工作区配置</h2>
          <p>从设备读取 config.txt，或在电脑上打开文件。</p>
          <div class="workSources">
            <button @click="connected ? transfer(false) : emit('connect')">
              <Wifi v-if="connected && wifiIp" /><Usb v-else /><strong>{{ connected ? "读取设备配置" : "连接 USB" }}</strong>
              <span>{{ connected ? link + " · 读取 config.txt" : "连接串口后读取桌宠配置" }}</span>
            </button>
            <button @click="folder?.click()">
              <Folder /><strong>打开目录</strong>
              <span>从 sdcard 加载配置和素材</span>
            </button>
            <button @click="input?.click()">
              <FolderOpen /><strong>打开配置</strong>
              <span>仅编辑 config.txt，不加载素材</span>
            </button>
          </div>
          <div class="startActions">
            <button v-if="!connected" class="outline" @click="emit('network')"><Wifi />无线连接</button>
            <button v-if="!system" @click="manualMode = true">直接编辑指令</button>
            <button v-if="connected" @click="emit('backup')"><Download />备份设备配置</button>
            <button v-if="connected" @click="emit('connect')">断开连接</button>
          </div>
        </section>
        <div class="columns" v-show="!system && !media && !tuning && !landing">
          <div class="events">
            <h4>选择事件</h4>
            <button :aria-pressed="index === 0" @click="selectTrigger(0)">开机动作 <small>{{ cfg.actions(events[0].key).length }} / 4</small></button>
            <div class="triggerGrid">
              <div v-for="(name,k) in ['左键','中键','右键']" :key="name">
                <strong>{{ name }}</strong>
                <button v-for="(e,j) in events.slice(1+k*4,5+k*4)" :key="e.key"
                  :aria-label="e.label" :title="e.label+' · '+info[e.id % 4]" :aria-pressed="e.key===event.key"
                  @click="selectTrigger(1+k*4+j)">
                  {{ e.label.slice(2) }}<small>{{ cfg.actions(e.key).length || '–' }}</small>
                </button>
              </div>
            </div>
            <p>数字为已配置的指令数，每个事件最多 4 条。</p>
          </div>
          <div class="editor">
            <div class="tools">
              <b>{{ event.label }} · ev:{{ event.id }}</b
              ><span class="grow"></span
              ><button title="执行设备上已保存的事件，不包含待写入的修改" :disabled="!connected" @click="run('ev:' + event.id)">
                <Play />测试卡上事件
              </button>
            </div>
            <p>
              {{
                event.id === 12 ? "开机首次加载成功后执行" : info[event.id % 4]
              }}。
            </p>
            <div
              class="tools action"
              v-for="(s, i) in actions"
              :class="{ active: edit === i }"
            >
              <code class="grow" :title="s">{{ s }}</code>
              <button title="上移" :disabled="!i" @click="change(i, -1)">
                <ChevronUp /></button
              ><button
                title="下移"
                :disabled="i === actions.length - 1"
                @click="change(i, 1)"
              >
                <ChevronDown />
              </button>
              <button
                title="编辑"
                @click="editAction(i, s)"
              >
                <Pencil />
              </button>
              <button title="删除" @click="change(i, 0)"><Trash2 /></button>
            </div>
            <div class="empty" v-if="!actions.length">
              {{
                text
                  ? "此事件暂无指令，请在下方添加。"
                  : "读取设备或打开配置后，即可编辑事件。"
              }}
            </div>
            <h4>指令编辑器</h4>
            <div class="resources" aria-label="选择要显示的资源">
              <button
                v-for="r in cfg.resources"
                :key="r.kind + ':' + r.id"
                :class="{
                  active: draft?.kind === r.kind && draft?.index === r.id,
                }"
                @click="chooseResource(r)"
              >
                {{
                  r.kind === "anim"
                    ? "动画"
                    : r.kind === "img"
                      ? "图片"
                      : "界面"
                }}
                {{ r.id }} · {{ r.name }}
              </button>
            </div>
            <div class="clearBar" aria-label="清除当前画面">
              <span>清除画面</span>
              <button
                v-for="option in clearOptions"
                :key="option[0]"
                :title="option[2]"
                :class="{
                  active:
                    draft?.kind === 'clear' &&
                    draft.clearTarget === option[0],
                }"
                @click="chooseClear(option[0])"
              >
                {{ option[1] }}
              </button>
            </div>
            <p v-if="draft?.kind === 'clear'" class="clearHint">
              仅隐藏当前显示内容，保留素材缓存和动态组件，可立即重新显示。
            </p>
            <div v-if="draft && draft.kind === 'clear'" class="commandNote">
              <strong>清除当前画面</strong>
              <span>{{ clearHint }}</span>
            </div>
            <template v-else-if="draft">
              <label class="overlayChoice">
                <input type="checkbox" v-model="draft.overlay" />
                <span>
                  <strong>叠加显示到上一画面</strong>
                  <small>勾选后保留已有画面，把当前内容叠在最前；关闭则替换上一画面。</small>
                </span>
              </label>
              <p class="modeHint">{{ overlayHint }}</p>
              <div class="tools params">
                <label>
                  {{
                    draft.kind === "anim"
                      ? "动画"
                      : draft.kind === "img"
                        ? "图片"
                        : "界面"
                  }}
                  <input
                    type="number"
                    min="0"
                    :value="draft.index"
                    @input="updateNumber('index', false, $event)"
                  />
                </label>
                <label>
                  X
                  <input
                    type="number"
                    min="-240"
                    max="239"
                    :placeholder="
                      draft.kind === 'anim'
                        ? '居中'
                        : draft.kind === 'img'
                          ? '默认位置'
                          : '0'
                    "
                    :value="draft.x ?? ''"
                    @input="updateNumber('x', true, $event)"
                  />
                </label>
                <label>
                  Y
                  <input
                    type="number"
                    min="-240"
                    max="239"
                    :placeholder="
                      draft.kind === 'anim'
                        ? '居中'
                        : draft.kind === 'img'
                          ? '默认位置'
                          : '0'
                    "
                    :value="draft.y ?? ''"
                    @input="updateNumber('y', true, $event)"
                  />
                </label>
                <template v-if="draft.kind === 'anim'">
                  <label>
                    次数
                    <input
                      type="number"
                      min="0"
                      max="65535"
                      :value="draft.loops"
                      @input="updateNumber('loops', false, $event)"
                    />
                  </label>
                  <select v-model="draft.mirror" aria-label="动画镜像">
                    <option value="">原图</option>
                    <option value="x">水平翻转</option>
                    <option value="y">垂直翻转</option>
                    <option value="xy">双向翻转</option>
                  </select>
                  <label>
                    <input type="checkbox" v-model="draft.reportBack" />完成回报
                  </label>
                </template>
                <button :disabled="!!cmdError" @click="build">生成指令</button>
              </div>
              <p v-if="draft.kind === 'anim'" class="fieldHint">
                X/Y 留空或 -1 表示居中，次数 0 循环。完成回报需要有限播放次数。
              </p>
              <p v-else-if="draft.kind === 'img'" class="fieldHint">
                图片会立即加载并显示；X/Y 留空时沿用图片配置的位置。
              </p>
              <p v-else class="fieldHint">
                界面会显示在最前；X/Y 是界面左上角的屏幕坐标。
              </p>
            </template>
            <p v-else>
              选择上方资源或清除范围，可设置叠加与位置；也可以直接手动输入串口指令。
            </p>
            <p v-if="cmdError" class="commandError" role="alert">
              {{ cmdError }}
            </p>
            <input
              aria-label="串口指令"
              placeholder="例如 sa:0 或 su:0"
              v-model="cmd"
              @input="draft = null"
              @keydown.enter.prevent="cmd && text && apply()"
            />
            <div class="tools bottom">
              <button :disabled="!cmd" @click="reset">{{ edit === -1 ? "清空" : "取消编辑" }}</button>
              <button v-if="!draft && cmd && parseCommand(cmd)?.draft" @click="syncDraft">编辑参数</button>
              <span class="grow"></span>
              <button
                :disabled="!cmd || !connected || !!cmdError"
                @click="run(cmd)"
              >
                立即执行
              </button>
              <button
                class="primary"
                :disabled="!cmd || !text || !!cmdError"
                @click="apply"
              >
                <Plus />{{ edit === -1 ? "添加到事件" : "更新指令" }}
              </button>
            </div>
          </div>
        </div>
      </div>
      <div class="feedback" v-show="!landing || pending || status !== initialStatus" :inert="writingMedia">
        <span role="status">{{ status }}</span>
        <button v-if="cmd && (system || tuning || media)" @click="selectEvents">返回未应用的指令</button>
        <template v-if="!landing && text">
          <b v-if="text !== original">已修改</b>
          <button class="outline" :disabled="!!thresholdError" @click="saveLocal" title="下载 config.txt 到电脑 (Ctrl + S)"><Download />保存到电脑</button>
          <button v-if="connected" class="primary" :disabled="!!cmd || !!thresholdError" @click="transfer(true)"><Upload />写入配置</button>
          <button v-else class="primary" @click="emit('connect')"><Usb />连接设备</button>
        </template>
      </div>
    </div>
  </fieldset>
</template>
<style scoped>
.sysPanel,.workStart {border:0;padding:0}
.workStart {
  margin:clamp(24px,8vh,96px) auto;
  max-width:630px;
}
.workStart h2 {font-size:22px;margin:0}
.workStart p,.events p,.sysPanel p {color:var(--sub); font-size:13px; line-height:1.65}
.workSources {margin:24px 0 12px;border-block:1px solid var(--line)}
.workSources button {
  width:100%;display:grid;grid-template-columns:28px minmax(120px,1fr) 2fr 14px;
  padding:20px 14px;gap:10px;text-align:left;white-space:normal;
}
.workSources button+button {border-top:1px solid var(--line)}
.workSources button::after {content:"›";font:22px/1 sans-serif;color:var(--sub)}
.workSources svg {color:var(--accent);width:21px;height:21px}
.workSources span {font-size:13px;color:var(--sub)}
.startActions {display:flex;gap:8px;flex-wrap:wrap}
.reading {
  --signal: #067da5;
  font-variant-numeric: tabular-nums;
  border-bottom: 1px solid var(--line);
  padding-bottom: 10px;
  margin-bottom: 10px;
}
.dark .reading {
  --signal: #54ccff;
}
.reading.pressed {
  --signal: #138350;
}
.dark .reading.pressed {
  --signal: #59dc99;
}
.channel,
.stats {
  display: flex;
  align-items: center;
  justify-content: space-between;
}
.channel b {
  border-radius: 6px;
  padding: 3px 10px;
  font-size: 12px;
  background: var(--line);
}
.pressed b,
.delta {
  color: var(--signal);
}
.delta {
  font-size: 24px;
  margin: 8px 0;
}
.meter {
  height: 7px;
  position: relative;
  border-radius: 5px;
  background: var(--line);
}
.meter div {
  height: 100%;
  background: var(--signal);
  border-radius: inherit;
  transition: width 0.16s;
}
.meter i {
  position: absolute;
  width: 2px;
  background: currentColor;
  bottom: -2px;
  height: 10px;
}
.meter i:last-child {
  height: 14px;
}
.stats {
  margin: 13px 0 9px;
  font-size: 12px;
}
.stats strong {
  display: block;
  font-size: 14px;
  margin-top: 3px;
}
.sensors {
  display: grid;
  grid-template-columns: repeat(3, 1fr);
  gap: 10px;
  margin: 14px 0;
}
.sensors > div {
  padding: 16px;
  border: 1px solid var(--line);
  border-radius: 12px;
}
.pinTools { flex-wrap: wrap; margin: 12px 0; }
.sensors select,
.sensors input {
  width: 90px;
}
.sensors label {
  justify-content: space-between;
}
.tools,
.columns {
  display: flex;
  align-items: center;
  gap: 5px;
}
.tools {
  flex-wrap: wrap;
}
.columns {
  align-items: stretch;
  gap: 18px;
}

.events {
  width: 155px;
  border-right: 1px solid var(--line);
  padding-right: 12px;
  flex: none;
}
.events button {
  width: 100%;
  justify-content: space-between;
  font-size: 13px;
}
.editor {
  min-width: 0;
  flex: 1;
}
.resources {
  display: flex;
  gap: 5px;
  flex-wrap: wrap;
  max-height: 110px;
  overflow: auto;
}
.resources button,
.action {
  background: #f2f7f9;
  font-size: 13px;
  min-height: 35px;
}
.action {
  margin-bottom: 5px;
  padding-left: 10px;
}
.action.active {
  background: #dcf2fa;
}
.params input[type="number"] {
  width: 56px;
  padding: 7px 4px;
}
.params select {
  width: 98px;
}
.params label {
  gap: 4px;
}
.bottom {
  margin-top: 10px;
}
p {
  margin: 6px 0 10px;
}
h4 {
  margin: 16px 0 10px;
}
.work {
  min-width: 0;
}

.studio .work {
  height: 100%;
  display: grid;
  grid-template-columns:minmax(0,1fr);
  grid-template-rows:auto minmax(0,1fr);
  --surface: #fff;
  --bg: #f2f7f9;
  --sub: #536873;
  --soft: color-mix(in srgb, var(--accent) 13%, transparent);
  background: var(--bg);
}
.dark .studio .work {
  --surface: #1c1c1c;
  --bg: #121212;
  --sub: #bcbcbc;
}
.rail,
.bar,
.feedback,
.events,
.editor,
.sensors > div {
  background: var(--surface);
}
.rail,.device,.bar,.summaryLine,.sections,.files{
 display:flex;
 align-items:center;
 gap:6px;
}
.rail{
 justify-content:space-between;
 flex-wrap:wrap;
 padding:12px clamp(14px,2vw,32px);
 border-bottom:1px solid var(--line);
}
.sysPanel {
  display:grid;grid-template-columns:minmax(245px, 1fr) minmax(320px,1.4fr);
  gap:clamp(20px,4vw,60px);align-items:center;
  max-width:960px;margin:clamp(22px,7vh,80px) auto;
}
.sample {display:grid;justify-items:center;gap:22px;color:var(--sub);font-size:13px}
.screenMock {width:min(100%,290px,40vh);aspect-ratio:1;display:grid;place-items:center;
 border:8px solid #292929;outline:1px solid #515151;border-radius:16px}
.screenMock div {display:grid;justify-items:center;gap:10px;color:white;text-shadow:0 1px 4px #000;font-size:20px}
.screenSettings h3 {font-size:16px;margin:0 0 16px}
.colors,.mirrorOptions,.colors label {display:flex;align-items:center;gap:10px;flex-wrap:wrap}
.colors {padding:0 0 24px;margin:0 0 24px;border-bottom:1px solid var(--line)}
.colors input[type=color] {width:48px;height:38px;padding:2px;cursor:pointer}
.colors label {gap:6px;margin-right:6px}
.colors label input {width:86px;font:15px Consolas,monospace}
.colors button {width:24px;height:24px;border:1px solid #8887}
.colors button[aria-pressed=true] {outline:2px solid var(--accent);outline-offset:2px}
.mirrorOptions {gap:4px}
.mirrorOptions button {background:var(--surface);border:1px solid var(--line);flex:1;min-height:40px}
.mirrorOptions button[aria-pressed=true] {background:var(--soft);color:var(--accent);border-color:var(--accent)}
.sections,.files {flex-wrap:wrap}
.rail {padding-block:0; min-height:54px}
.rail .sections {padding:0;gap:0;background:none}
.rail .sections button {height:52px;padding:0 14px;border-radius:0;color:var(--sub)}
.rail button{padding:9px 12px;font-size:13px}
.sections button[aria-pressed=true] {
  background:none;
  color:var(--accent);
  box-shadow:inset 0 -2px var(--accent);
  font-weight:600;
}
.device{color:var(--sub);font-size:13px}
@media(max-width:1100px){.rail button{padding:8px}.files,.sections{gap:2px}}
@media(max-width:860px){
  .rail {padding:8px;gap:4px}
  .rail button {padding:7px 5px;gap:4px}
  .files svg {display:none}
}
.desk {
  display: flex;
  flex-direction: column;
  min-width: 0;
}
.bodyPane {
  overflow: auto;
  padding: 16px clamp(16px, 2vw, 32px) 24px;
  flex: 1;
  scrollbar-width: thin;
}
.work .summaryLine {
  margin:0;min-height:46px;padding:4px clamp(16px,2vw,32px);
  color:var(--sub);font-size:13px;gap:12px;flex-wrap:wrap;
  max-height:90px;overflow:auto;border-bottom:1px solid var(--line);
}
.summaryLine button {padding:6px}
.summaryLine b {
  max-width: 45%;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
  color: var(--accent);
}
.summaryLine span {
  overflow-wrap: anywhere;
}
.feedback {
  display:flex;gap:10px;align-items:center;border-top:1px solid var(--line);
  padding:11px clamp(14px,2vw,32px);font-size:13px;
}
.feedback span {flex:1;min-width:0;max-height:58px;overflow:auto;overflow-wrap:anywhere;color:var(--sub)}
.feedback b {color:var(--accent);font-weight:500}
.feedback button {min-height:36px}
.work .columns {max-width:1300px;margin:auto;align-items:flex-start}
.work .events,.editor,.sensors > div {border:1px solid var(--line);border-radius:8px}
.work .events {width:clamp(244px,23vw,315px);padding:16px;position:sticky;top:0}
.work .events h4 {margin:0 0 17px;font-size:15px}
.work .events button {transition:none;height:40px; margin:0; padding:0 10px; background:var(--bg);border:1px solid transparent}
.work .events button:hover {border-color:var(--sub)}
.work .events button[aria-pressed=true] {background:var(--soft);border-color:var(--accent);color:var(--accent)}
.triggerGrid {display:grid;grid-template-columns:repeat(3,1fr);gap:6px;text-align:center}
.triggerGrid strong {display:block;font-size:13px;margin:20px 0 12px}
.work .triggerGrid button {padding:0 6px;margin-bottom:6px;justify-content:space-evenly}
.studio .work .events small {color:inherit;background:transparent;padding:0;opacity:.8}
.events p {margin-bottom:0}
@media(max-height:650px),(max-width:880px){.work .events{position:static}}
@media(max-width:880px){
  .work .columns {flex-direction:column}
  .work .events,.editor {width:100%}
  .triggerGrid {grid-template-columns:1fr}
  .triggerGrid > div {display:flex;gap:6px;align-items:center}
  .triggerGrid strong {flex:none;margin:0 8px}
  .work .triggerGrid button {margin:4px 0;height:32px}
  .rail .sections button {padding:0 8px;height:40px}
  .feedback {flex-wrap:wrap;gap:5px}
  .feedback span {flex-basis:100%;max-height:36px}
  .sysPanel {grid-template-columns:minmax(190px,1fr) minmax(310px,1.5fr)}
  .mirrorOptions button {padding-inline:5px}
}
.editor {
  padding: clamp(16px, 2vw, 28px);
}
.editor b {
  font-size: 18px;
}
.editor p,
.bodyPane > div > p {
  color: var(--sub);
  font-size: 13px;
  line-height: 1.65;
}
.empty {
  margin: 20px 0;
  border-radius: 10px;
  border: 1px dashed var(--line);
  color: var(--sub);
  padding: 24px 12px;
  text-align: center;
  background: var(--bg);
  font-size: 13px;
}
.editor h4 {
  margin: 24px 0 12px;
  font-size: 16px;
}
.params {
  gap: 6px 14px;
  margin: 14px 0;
}
.params label {
  margin: 0;
}
.bottom {
  margin-top: 20px;
}
.sensors {
  gap: 16px;
}
.sensors > div {
  padding: clamp(14px, 1.6vw, 26px);
}
.reading {
  padding-bottom: 20px;
  margin-bottom: 20px;
}
.delta {
  font-size: 32px;
  margin: 18px 0;
}
.stats {
  margin: 22px 0;
}
.stats strong {
  font-size: 16px;
}
@media (max-width: 1120px) {
  .work .columns {
    gap: 10px;
  }

  .sensors {
    gap: 8px;
  }
  .bodyPane {
    padding-inline: 12px;
  }
  .stats strong {
    font-size: 13px;
  }
}

@media (max-height: 800px) {


  .feedback {
    padding-block: 10px;
  }
  .bodyPane {
    padding-bottom: 12px;
  }
}

.resources button {
  max-width: 100%;
  white-space: normal;
  overflow-wrap: anywhere;
}
.resources button:hover,
.params button:hover {
  color: var(--accent);
}
.resources button.active {
  color: var(--accent);
  background: var(--soft);
  box-shadow: inset 0 0 0 1px var(--accent);
}
.params button {
  background: var(--soft);
  color: var(--accent);
}
.params button:disabled {
  cursor: not-allowed;
  opacity: 0.55;
}
.clearBar {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  gap: 6px;
  margin-top: 12px;
}
.clearBar > span {
  margin-right: 2px;
  color: var(--sub);
  font-size: 12px;
}
.clearBar button {
  padding: 5px 9px;
  border: 1px solid var(--line);
  border-radius: 7px;
  color: var(--sub);
  background: var(--bg);
  font-size: 13px;
  cursor: pointer;
}
.clearBar button:hover {
  color: var(--accent);
  border-color: var(--accent);
}
.clearBar button.active {
  color: var(--accent);
  border-color: var(--accent);
  background: var(--soft);
  box-shadow: inset 0 0 0 1px var(--accent);
}
.clearHint {
  margin: 6px 0 0 !important;
  font-size: 11px !important;
  line-height: 1.5 !important;
}
.commandNote {
  display: flex;
  flex-direction: column;
  gap: 4px;
  margin: 14px 0;
  padding: 10px 12px;
  border: 1px solid var(--line);
  border-radius: 9px;
  background: var(--soft);
  font-size: 12px;
  line-height: 1.55;
}
.commandNote strong {
  color: var(--accent);
  font-size: 13px;
}
.commandNote span {
  color: var(--sub);
}
.overlayChoice {
  display: flex;
  align-items: flex-start;
  gap: 8px;
  margin: 14px 0 8px;
  padding: 9px 10px;
  border: 1px solid var(--line);
  border-radius: 9px;
  background: var(--surface, var(--bg));
  cursor: pointer;
}
.overlayChoice input {
  flex: none;
  width: auto;
  padding: 0;
  margin-top: 3px;
}
.overlayChoice span {
  display: flex;
  flex-direction: column;
  gap: 3px;
}
.overlayChoice strong {
  font-size: 12px;
}
.overlayChoice small {
  color: var(--sub);
  font-size: 11px;
  line-height: 1.45;
}
.modeHint {
  margin: 0 0 6px !important;
  padding: 7px 9px;
  border-left: 2px solid var(--accent);
  border-radius: 3px;
  background: var(--soft);
  font-size: 11px !important;
  line-height: 1.55 !important;
}
.params input[type="checkbox"] {
  flex: none;
  width: auto;
  padding: 0;
}
.fieldHint {
  margin: 0 0 8px !important;
  font-size: 11px !important;
  line-height: 1.5 !important;
}
.commandError {
  margin: 0 0 8px !important;
  color: #b42318;
  font-size: 12px !important;
}
.dark .commandError {
  color: #ff8a80;
}
</style>
