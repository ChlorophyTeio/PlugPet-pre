<script setup lang="ts">
import { ref, computed } from "vue";
import Media from "./Media.vue";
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
import { defaults, thresholds, type sample } from "./touch";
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
const landing = computed(() => !system.value && !media.value && !tuning.value && !text.value && !manualMode.value);
const text = ref(""),
  status = ref("打开本地 config.txt，或连接 ESP32 后读取设备配置。"),
  source = ref("未加载");
let original = "";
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
    original = localStorage.getItem(local + ".base") || "";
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
    pairs.value = thresholds(text.value).values;
    thresholdError.value = "";
  } catch (e) {
    thresholdError.value = String(e);
  }
}
watch(text, readThresholds, { immediate: true });
function editThresholds() {
  try {
    text.value = thresholds(text.value).update(pairs.value);
    thresholdError.value = "";
    status.value = "阈值已更新到工作区。点击「写入配置」保存到 TF 卡并重载。";
    persist();
  } catch (e) {
    thresholdError.value = String(e);
  }
}
function persist() {
  try {
    localStorage.setItem(local + ".base", original);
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
    text.value &&
    raw !== text.value &&
    !confirm("替换工作区配置？未下载的事件修改会被覆盖。")
  )
    return;
  original = raw;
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
function editAction(i: number, line: string) {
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
  (value) => {
    if (value) cmd.value = buildCommand(value);
  },
  { deep: true },
);
function change(i: number, d: number) {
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
    if (remote !== original && remote !== text.value) {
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
        "将通过 " + link.value + " 写入 config.txt（含触摸阈值、事件和资源索引），不传素材。写入后将重载设备，继续吗？",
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
    original = text.value;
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
        <button :disabled="!text || !!thresholdError" @click="download(text)">
          <Download />保存配置
        </button>
        <button :disabled="!text" @click="emit('use', text)">
          <FileOutput />用于界面导出
        </button>
      </div>
    </div>
    <div class="desk">
      <div class="bar" v-show="!landing" :inert="writingMedia">
        <button v-if="manualMode && !text && !system && !tuning && !media" @click="manualMode = false">选择配置来源</button>
        <div class="device"><i :class="{online:connected}" />{{connected ? link + " 已连接" : "设备未连接"}}</div><span class="grow" />
        <button @click="emit('connect')">
          <Usb />{{ connected ? "断开" : "连接设备" }}
        </button>
        <button :disabled="!connected" @click="emit('backup')" title="读取设备当前配置并下载 device-backup.txt">
          <Download />备份设备配置
        </button>
        <button :disabled="!connected" @click="transfer(false)">
          <ArrowDownToLine />读取配置
        </button>
        <button
          class="primary"
          :disabled="!connected || !text || !!cmd || !!thresholdError"
          @click="transfer(true)"
        >
          <Upload />写入配置
        </button>
      </div>
      <div class="summaryLine" v-show="!landing">
        <b :title="source">{{ source }}</b><span>
          {{ cfg.resources.filter((r) => r.kind === "anim").length }} 个动画 ·
          {{ cfg.resources.filter((r) => r.kind === "img").length }} 张图片 ·
          {{ cfg.resources.filter((r) => r.kind === "ui").length }}
          个界面 </span
        ><span v-if="inspection">{{ inspection }}</span>
      </div>
      <div class="bodyPane">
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
        <section v-if="system" class="sysPanel">
          <h3>系统配置 · [system]</h3>
          <p v-if="!text">请先打开 TF 卡中的 config.txt，或点击「读取配置」。</p>
          <template v-else>
            <label>屏幕底色
              <input type="color" :value="'#' + sys.bg" @input="changeSystem('bg', ($event.target as HTMLInputElement).value.slice(1).toUpperCase())" />
              <code>#{{ sys.bg }}</code>
            </label>
            <div class="mirrorOptions" role="group" aria-label="屏幕镜像">
              <span>屏幕镜像</span>
              <button v-for="(label, i) in ['不镜像', '水平 X', '垂直 Y', '双向 XY']" :key="i"
                :aria-pressed="sys.mirror === ['', 'x', 'y', 'xy'][i]"
                @click="changeSystem('mirror', ['', 'x', 'y', 'xy'][i])">{{ label }}</button>
            </div>
            <p>修改整块屏幕的显示方向，不改变动画和界面素材。写入配置后生效。</p>
          </template>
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
          <div class="sensors">
            <div v-for="(label, i) in ['左键', '中键', '右键']" :key="label">
              <div class="reading" :class="{ pressed: live?.[i].pressed }">
                <div class="channel">
                  <strong
                    >{{ label }} · GPIO{{ live?.[i].gpio ?? 4 + i }}</strong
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
          <h2>设置触摸事件</h2>
          <p>选择配置来源，为开机和三个触摸键分配动作。</p>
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
              <span>选择本地 config.txt，离线编辑事件</span>
            </button>
          </div>
          <div class="startActions">
            <button v-if="!connected" class="outline" @click="emit('network')"><Wifi />无线连接</button>
            <button @click="manualMode = true">直接编辑指令</button>
            <button v-if="connected" @click="emit('backup')"><Download />备份设备配置</button>
            <button v-if="connected" @click="emit('connect')">断开连接</button>
          </div>
        </section>
        <div class="columns" v-show="!system && !media && !tuning && !landing">
          <div class="events">
            <h4>选择事件</h4>
            <button
              v-for="(e, i) in events"
              :class="{ active: i === index }"
              @click="
                index = i;
                reset();
              "
            >
              {{ e.label }}<small>{{ cfg.actions(e.key).length }} / 4</small>
            </button>
          </div>
          <div class="editor">
            <div class="tools">
              <b>{{ event.label }} · ev:{{ event.id }}</b
              ><span class="grow"></span
              ><button :disabled="!connected" @click="run('ev:' + event.id)">
                <Play />设备测试
              </button>
            </div>
            <p>
              {{
                event.id === 12 ? "开机首次加载成功后执行" : info[event.id % 4]
              }}。设备测试执行卡上的配置。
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
            <p class="clearHint">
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
              @change="syncDraft"
              @keydown.enter.prevent="cmd && text && apply()"
            />
            <div class="tools bottom">
              <button @click="reset">清空</button><span class="grow"></span>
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
      <div class="feedback" role="status">{{ status }}</div>
    </div>
  </fieldset>
</template>
<style scoped>
.workStart {
  padding: 0;
  border: none;
  max-width: 960px;
  margin: clamp(24px, 9vh, 100px) auto 0;
}
.workStart h2 { margin: 0; font-size: 26px; }
.workStart p { color: var(--quiet); margin: 10px 0 24px; }
.workSources {
  display: grid;
  grid-template-columns: repeat(3, minmax(0, 1fr));
  gap: clamp(10px, 1.5vw, 20px);
}
.workSources button {
  display: flex;
  align-items: flex-start;
  justify-content: flex-start;
  flex-direction: column;
  padding: clamp(14px, 2vw, 28px);
  background: var(--pane);
  border: 1px solid var(--line);
  border-radius: 14px;
  text-align: left;
  white-space: normal;
}
.workSources button:is(:hover,:focus-visible) { border-color: var(--accent); }
.workSources svg {
  width: 44px;
  height: 44px;
  padding: 10px;
  color: var(--accent);
  background: var(--wash);
  border-radius: 12px;
  margin-bottom: 20px;
}
.workSources strong { font-size: 17px; }
.workSources span { font-size: 13px; color: var(--quiet); line-height: 1.7; overflow-wrap: anywhere; }
.startActions { display: flex; align-items: center; gap: 10px; margin-top: 24px; flex-wrap: wrap; }
@media (max-height: 650px) {
  .workStart { margin-top: 16px; }
  .workSources svg { margin-bottom: 4px; }
}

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
  font-size: 12px;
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
.sysPanel { max-width:760px; padding:20px; border:1px solid var(--line); border-radius:14px; background:var(--surface) }
.sysPanel h3 { margin:0 0 20px }
.sysPanel label,.mirrorOptions { display:flex; gap:12px; flex-wrap:wrap; align-items:center; margin:16px 0 }
.sysPanel input[type=color] { width:64px; height:38px; padding:3px; cursor:pointer }
.sysPanel p { color:var(--sub) }
.mirrorOptions button[aria-pressed=true] { background:var(--soft); color:var(--accent); box-shadow:inset 0 0 0 1px currentColor }
.sections,.files { flex-wrap:wrap }
.sections{
 background:var(--bg);
 border-radius:10px;
 padding:4px;
}
.rail button{padding:9px 12px;font-size:13px}
.sections button[aria-pressed=true] {
  background:var(--soft);
  color:var(--accent);
  font-weight:650;
}
.device{color:var(--sub);font-size:13px}
@media(max-width:1100px){.rail button{padding:8px}.files,.sections{gap:2px}}
@media(max-width:860px){
  .rail {padding:8px;gap:4px}
  .rail button {padding:7px 5px;gap:4px}
  .files svg {display:none}
}
.device i {
  height: 8px;
  width: 8px;
  background: #8499a1;
  border-radius: 50%;
}
.device .online {
  background: #16bd89;
}
.desk {
  display: flex;
  flex-direction: column;
  min-width: 0;
}
.bar {
  flex-wrap: wrap;
  background: none;
  padding:16px clamp(16px,2vw,32px) 0;
  gap: 6px;
}
.bar strong {
  font-size: 21px;
}

.bodyPane {
  overflow: auto;
  padding: 0 clamp(16px, 2vw, 32px) 24px;
  flex: 1;
  scrollbar-width: thin;
}
.work .summaryLine {
  margin: 0;
  padding: 12px clamp(16px, 2vw, 32px) 18px;
  font-size: 13px;
  max-height: 90px;
  overflow: auto;
  background: none;
  color: var(--sub);
  flex-wrap: wrap;
  gap: 8px 18px;
}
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
  border-top: 1px solid var(--line);
  padding: 14px 24px;
  color: var(--sub);
  font-size: 13px;
  overflow-wrap: anywhere;
  max-height: 95px;
  overflow: auto;
}
.events,
.editor,
.sensors > div {
  border: 1px solid var(--line);
  border-radius: 14px;
}
.events {
  width: clamp(158px, 15vw, 210px);
  padding: 12px;
}
.events h4 {
  margin: 6px 10px 12px;
}
.events button {
  padding: 8px 10px;
  height: 34px;
}
.events button:nth-of-type(4n + 2) {
  margin-top: 8px;
}
.events button.active {
  background: var(--soft);
  color: var(--accent);
  font-weight: bold;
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
  .events {
    padding: 8px;
    width: 142px;
  }
  .events button {
    padding: 6px;
  }
  .sensors {
    gap: 8px;
  }
  .bar {
    padding: 12px;
  }
  .bar button {
    padding: 8px;
  }
  .bodyPane {
    padding-inline: 12px;
  }
  .stats strong {
    font-size: 13px;
  }
}

@media (max-height: 800px) {
  .events button {
    height: 29px;
  }
  .events button:nth-of-type(4n + 2) {
    margin-top: 4px;
  }
  .events h4 {
    margin: 2px 8px 8px;
  }
  .work .summaryLine {
    padding-block: 10px;
  }
  .feedback {
    padding-block: 10px;
  }
  .bodyPane {
    padding-bottom: 12px;
  }
}
@media (max-height: 700px) {
  .events button {
    height: 27px;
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
  font-size: 11px;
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
