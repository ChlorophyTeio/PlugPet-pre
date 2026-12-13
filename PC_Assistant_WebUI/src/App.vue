<script setup lang="ts">
import { ref, computed, watch, nextTick, onUnmounted } from "vue";
import {
  Image as Picture,
  Gauge,
  ChartLine,
  Bot,
  Layers,
  Square,
  Type,
  RectangleEllipsis,
  MousePointerClick,
  FolderOpen,
  FileInput,
  FilePenLine,
  Undo2,
  Redo2,
  Download,
  Save,
  Play,
  Plus,
  Minus,
  Trash2,
  Copy,
  ClipboardPaste,
  Scissors,
  CopyPlus,
  ChevronsUp,
  ChevronsDown,
  Eye,
  EyeOff,
  Lock,
  Unlock,
  ChevronUp,
  ChevronDown,
  Usb,
  Terminal,
  FilePlus2,
  X,
  SlidersHorizontal,
  Check,
  Scan,
  Monitor,
} from "lucide-vue-next";
import JSZip from "jszip";
import Workspace from "./Workspace.vue";
import PluginManager from "./Monitor.vue";
import { bridge, localHost, sharedPort, type Port } from "./bridge";
import { decodeEspimg } from "./media";
const pictures = ref<Record<string, string>>({});
async function previewPicture(e: Event) {
  const input = e.target as HTMLInputElement,
    file = input.files?.[0],
    layer = a.value;
  input.value = "";
  if (!file || !layer) return;
  try {
    const { w, h, rgba } = decodeEspimg(
      new Uint8Array(await file.arrayBuffer()),
    );
    const c = document.createElement("canvas");
    c.width = w;
    c.height = h;
    c.getContext("2d")!.putImageData(new ImageData(rgba, w, h), 0, 0);
    if (a.value !== layer) return;
    remember();
    if (!layer.text.endsWith("/" + file.name) && layer.text !== file.name)
      layer.text = "images/" + file.name;
    pictures.value[layer.text] = c.toDataURL();
  } catch (err) {
    toast(err);
  }
}
import {
  make,
  example,
  compile,
  importUI,
  validate,
  attach,
  names,
  fonts,
  kinds,
  type Layer,
  type Project,
} from "./project";
const icons = {
  image: Picture,
  arc: Gauge,
  line: ChartLine,
  label: Type,
  rect: Square,
  bar: RectangleEllipsis,
  button: MousePointerClick,
};
const key = "plugpet.web.v1";
function initial() {
  try {
    return validate(JSON.parse(localStorage.getItem(key) || ""));
  } catch {
    return example();
  }
}
const p = ref<Project>(initial()),
  sel = ref(p.value.layers.length - 2),
  a = computed(() => p.value.layers[sel.value]);
const stack = computed(() =>
  p.value.layers.map((item, i) => ({ item, i })).reverse(),
);
const zoom = ref(
    window.innerHeight < 730 || window.innerWidth < 1050 ? 1.5 : 2,
  ),
  panel = ref(""),
  notice = ref(""),
  saved = ref(true),
  clock = ref(new Date());
const tick = setInterval(() => (clock.value = new Date()), 1000);
onUnmounted(() => clearInterval(tick));
let timer: number;
function toast(t: unknown) {
  notice.value = String(t);
  clearTimeout(timer);
  timer = window.setTimeout(() => (notice.value = ""), 3500);
}
const undo = ref<string[]>([]),
  redo = ref<string[]>([]);
function snapshot() {
  return JSON.stringify(p.value);
}
function remember() {
  const s = snapshot();
  if (undo.value.at(-1) !== s) undo.value.push(s);
  if (undo.value.length > 80) undo.value.shift();
  redo.value = [];
}
function travel(back = true) {
  const from = back ? undo : redo,
    to = back ? redo : undo;
  if (!from.value.length) return;
  to.value.push(snapshot());
  p.value = JSON.parse(from.value.pop()!);
  sel.value = -1;
}
watch(
  p,
  () => {
    try {
      validate(p.value);
      localStorage.setItem(key, snapshot());
      saved.value = true;
    } catch {
      saved.value = false;
    }
  },
  { deep: true },
);
function load(project: Project) {
  p.value = validate(project);
  undo.value = [];
  redo.value = [];
  config.value = "";
  hasConfig.value = false;
  handle = undefined;
  savedFile.value = "";
  baseline.value = snapshot();
  sel.value = -1;
}
function add(item: Layer) {
  if (p.value.layers.length >= 24) return toast("最多 24 个图层");
  remember();
  sel.value = p.value.layers.push(item) - 1;
}
function remove() {
  if (!a.value || a.value.locked) return;
  remember();
  p.value.layers.splice(sel.value, 1);
  sel.value = -1;
}
function reorder(dir: number) {
  let i = sel.value + dir;
  if (!p.value.layers[i] || a.value.locked) return;
  remember();
  p.value.layers.splice(i, 0, ...p.value.layers.splice(sel.value, 1));
  sel.value = i;
}
const clamp = (v: number, max: number, min = 0) =>
  Math.max(min, Math.min(max, Math.round(v) || 0));
function move(x: number, y: number) {
  if (!a.value || a.value.locked) return;
  a.value.x = clamp(x, 240 - a.value.w);
  a.value.y = clamp(y, 240 - a.value.h);
}
function drag(e: PointerEvent, i: number) {
  if (panel.value || e.button !== 0) return;
  sel.value = i;
  if (a.value.locked) return;
  const el = e.currentTarget as HTMLElement;
  el.setPointerCapture(e.pointerId);
  let { x, y } = a.value,
    z = zoom.value,
    started = false;
  el.onpointermove = (ev) => {
    if (!el.hasPointerCapture(ev.pointerId)) return;
    if (!started) {
      remember();
      started = true;
    }
    move(x + (ev.clientX - e.clientX) / z, y + (ev.clientY - e.clientY) / z);
  };
  el.onlostpointercapture = () => (el.onpointermove = null);
}
const dims = ["x", "y", "w", "h"] as const;
function adjust(k: (typeof dims)[number] | "radius" | "value", ev: Event) {
  const field = ev.target as HTMLInputElement,
    l = a.value;
  const max = {
    x: 240 - l.w,
    y: 240 - l.h,
    w: 240 - l.x,
    h: 240 - l.y,
    radius: 120,
    value: 100,
  };
  remember();
  l[k] = clamp(+field.value, max[k], k === "w" || k === "h" ? 1 : 0);
  field.value = String(l[k]);
}
const clipboard = ref<Layer>();
const menu = ref<{
  left: number;
  top: number;
  point?: { x: number; y: number };
}>();
const popup = ref<HTMLElement>();
function dismiss() {
  menu.value = undefined;
}
function outside(e: Event) {
  if (menu.value && !popup.value?.contains(e.target as Node)) dismiss();
}
document.addEventListener("pointerdown", outside, true);
window.addEventListener("blur", dismiss);
window.addEventListener("resize", dismiss);
document.addEventListener("scroll", outside, true);
onUnmounted(() => {
  document.removeEventListener("pointerdown", outside, true);
  window.removeEventListener("blur", dismiss);
  window.removeEventListener("resize", dismiss);
  document.removeEventListener("scroll", outside, true);
});
async function context(e: MouseEvent, index = -1) {
  if (panel.value || e.shiftKey) return;
  e.preventDefault();
  sel.value = index;
  const rect = (e.target as Element)
    .closest(".canvas")
    ?.getBoundingClientRect();
  const point = rect
    ? {
        x: (e.clientX - rect.left) / zoom.value,
        y: (e.clientY - rect.top) / zoom.value,
      }
    : undefined;
  menu.value = { left: e.clientX, top: e.clientY, point };
  await nextTick();
  if (!menu.value || !popup.value) return;
  menu.value.left = clamp(
    e.clientX,
    innerWidth - popup.value.offsetWidth - 8,
    8,
  );
  menu.value.top = clamp(
    e.clientY,
    innerHeight - popup.value.offsetHeight - 8,
    8,
  );
  popup.value.focus({ preventScroll: true });
}
function copyLayer(cut = false) {
  if (!a.value || (cut && a.value.locked)) return;
  clipboard.value = { ...a.value };
  if (cut) remove();
}
function insert(layer: Layer, offset = 0, here = true) {
  const pt = here ? menu.value?.point : undefined;
  const x = pt ? pt.x - layer.w / 2 : layer.x + offset;
  const y = pt ? pt.y - layer.h / 2 : layer.y + offset;
  add({
    ...layer,
    x: clamp(x, 240 - layer.w),
    y: clamp(y, 240 - layer.h),
    locked: false,
    hidden: false,
  });
}
function duplicate() {
  if (a.value) insert({ ...a.value, name: a.value.name + " 副本" }, 6, false);
}
function paste() {
  if (clipboard.value) insert(clipboard.value, 6);
}
function toggle(k: "hidden" | "locked") {
  remember();
  a.value[k] = !a.value[k];
}
const menuItems = computed(() => {
  const l = a.value,
    full = p.value.layers.length >= 24,
    last = p.value.layers.length - 1;
  const pasteItem = {
    label: "粘贴",
    icon: ClipboardPaste,
    hot: "Ctrl+V",
    run: paste,
    disabled: !clipboard.value || full,
  };
  if (!l)
    return [
      ...kinds.map((k) => ({
        label: "添加" + names[k],
        icon: icons[k],
        run: () => insert(make(k)),
        disabled: full,
      })),
      { ...pasteItem, divider: true },
      {
        label: "撤销",
        icon: Undo2,
        hot: "Ctrl+Z",
        run: () => travel(),
        disabled: !undo.value.length,
      },
      {
        label: "重做",
        icon: Redo2,
        hot: "Ctrl+Y",
        run: () => travel(false),
        disabled: !redo.value.length,
      },
    ];
  return [
    {
      label: "剪切",
      icon: Scissors,
      hot: "Ctrl+X",
      run: () => copyLayer(true),
      disabled: l.locked,
    },
    { label: "复制", icon: Copy, hot: "Ctrl+C", run: () => copyLayer() },
    pasteItem,
    {
      label: "创建副本",
      icon: CopyPlus,
      hot: "Ctrl+D",
      run: duplicate,
      disabled: full,
    },
    {
      label: "置于顶层",
      icon: ChevronsUp,
      divider: true,
      run: () => reorder(last - sel.value),
      disabled: l.locked || sel.value === last,
    },
    {
      label: "上移一层",
      icon: ChevronUp,
      run: () => reorder(1),
      disabled: l.locked || sel.value === last,
    },
    {
      label: "下移一层",
      icon: ChevronDown,
      run: () => reorder(-1),
      disabled: l.locked || sel.value === 0,
    },
    {
      label: "置于底层",
      icon: ChevronsDown,
      run: () => reorder(-sel.value),
      disabled: l.locked || sel.value === 0,
    },
    {
      label: l.hidden ? "显示" : "隐藏",
      icon: l.hidden ? Eye : EyeOff,
      divider: true,
      run: () => toggle("hidden"),
    },
    {
      label: l.locked ? "解锁" : "锁定",
      icon: l.locked ? Unlock : Lock,
      run: () => toggle("locked"),
    },
    {
      label: "删除",
      icon: Trash2,
      hot: "Del",
      danger: true,
      divider: true,
      run: remove,
      disabled: l.locked,
    },
  ];
});
function menuKey(e: KeyboardEvent) {
  if (!popup.value) return;
  if (e.key === "Tab") return dismiss();
  if (!["ArrowUp", "ArrowDown", "Home", "End"].includes(e.key)) return;
  e.preventDefault();
  const buttons = Array.from(
    popup.value.querySelectorAll<HTMLButtonElement>("button:enabled"),
  );
  const i = buttons.indexOf(document.activeElement as HTMLButtonElement);
  const n = buttons.length;
  const dest =
    e.key === "Home"
      ? 0
      : e.key === "End"
        ? n - 1
        : e.key === "ArrowDown"
          ? (i + 1) % n
          : i <= 0
            ? n - 1
            : i - 1;
  buttons[dest]?.focus();
}
const manager = ref<InstanceType<typeof PluginManager>>();
function closePanel() {
  if (!transfer.value && (!manager.value || manager.value.canClose()))
    panel.value = "";
}
window.onkeydown = (e) => {
  if (e.key === "Escape" && menu.value) return dismiss();
  if (e.key === "Escape") return closePanel();
  if (
    !panel.value &&
    (e.ctrlKey || e.metaKey) &&
    ["s", "o", "i", "e"].includes(e.key.toLowerCase())
  ) {
    e.preventDefault();
    dismiss();
    switch (e.key.toLowerCase()) {
      case "s":
        void saveProject(e.shiftKey);
        break;
      case "o":
        void openProject();
        break;
      case "i":
        importFile.value?.click();
        break;
      case "e":
        panel.value = "导出";
        break;
    }
    return;
  }
  if (
    panel.value ||
    /INPUT|SELECT|TEXTAREA/.test((e.target as HTMLElement).tagName)
  )
    return;
  if (e.ctrlKey || e.metaKey) {
    const shortcuts: Record<string, () => void> = {
      z: () => travel(!e.shiftKey),
      y: () => travel(false),
      v: paste,
      ...(a.value
        ? { c: () => copyLayer(), x: () => copyLayer(true), d: duplicate }
        : {}),
    };
    const action = shortcuts[e.key.toLowerCase()];
    if (action) {
      e.preventDefault();
      action();
      dismiss();
    }
    return;
  }
  if (menu.value && e.key !== "Delete") return menuKey(e);
  dismiss();
  if (!a.value || a.value.locked) return;
  if (e.key === "Delete") remove();
  if (e.key.startsWith("Arrow")) {
    e.preventDefault();
    remember();
    const step = e.shiftKey ? 10 : 1;
    move(
      a.value.x +
        step * (Number(e.key === "ArrowRight") - Number(e.key === "ArrowLeft")),
      a.value.y +
        step * (Number(e.key === "ArrowDown") - Number(e.key === "ArrowUp")),
    );
  }
};
function display(l: Layer) {
  const d = clock.value,
    v: Record<string, number> = {
      H: d.getHours(),
      M: d.getMinutes(),
      S: d.getSeconds(),
      Y: d.getFullYear(),
      m: d.getMonth() + 1,
      d: d.getDate(),
    };
  return l.kind === "label"
    ? l.text.replace(/%([HMSYmd])/g, (_, k) => String(v[k]).padStart(2, "0"))
    : l.text;
}
function download(blob: Blob, name: string) {
  let link = document.createElement("a");
  link.href = URL.createObjectURL(blob);
  link.download = name;
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 5000);
}
const openFile = ref<HTMLInputElement>(),
  importFile = ref<HTMLInputElement>(),
  config = ref(""),
  id = ref(7),
  hasConfig = ref(false);
const baseline = ref(snapshot()),
  savedFile = ref(""),
  saving = ref(false);
const dirty = computed(() => baseline.value !== snapshot());
let handle: FileSystemFileHandle | undefined;
const dialogs = window as Window & {
  showSaveFilePicker?: (options: object) => Promise<FileSystemFileHandle>;
  showOpenFilePicker?: (options: object) => Promise<FileSystemFileHandle[]>;
};
const types = [
  { description: "PlugPet 工程", accept: { "application/zip": [".pproj"] } },
];
const filename = () =>
  p.value.name.replace(/[\\/:*?"<>|]/g, "_").trim() || "PlugPet";
function report(err: unknown) {
  if (!(err instanceof DOMException && err.name === "AbortError")) toast(err);
}
function canReplace() {
  return (
    !saving.value &&
    (!dirty.value ||
      confirm("当前工程有未保存的修改。继续将覆盖浏览器草稿，确定吗？"))
  );
}
function newProject() {
  if (canReplace()) load({ ...example(), layers: [], name: "新建界面" });
}
async function openProject() {
  if (!dialogs.showOpenFilePicker) return openFile.value?.click();
  try {
    const [source] = await dialogs.showOpenFilePicker({
      types,
      excludeAcceptAllOption: true,
    });
    await importProject(await source.getFile(), source);
  } catch (err) {
    report(err);
  }
}
async function importProject(file: File, source?: FileSystemFileHandle) {
  if (file.size > 2 * 1024 * 1024) throw Error("界面文件或工程不能超过 2 MiB");
  let project: Project;
  if (/\.pproj$/i.test(file.name)) {
    const zip = await JSZip.loadAsync(file);
    const entry = zip.file("project.json");
    if (!entry) throw Error("工程缺少 project.json");
    project = validate(JSON.parse(await entry.async("string")));
  } else if (/\.json$/i.test(file.name))
    project = validate(JSON.parse(await file.text()));
  else if (/\.txt$/i.test(file.name))
    project = importUI(await file.text(), file.name.slice(0, -4));
  else throw Error("支持 .pproj、.json 和界面 .txt");
  if (!canReplace()) return;
  load(project);
  if (source && /\.pproj$/i.test(file.name)) {
    handle = source;
    savedFile.value = file.name;
  }
  toast("已载入 " + file.name);
}
async function read(e: Event, project = false) {
  const input = e.target as HTMLInputElement,
    file = input.files?.[0];
  if (!file) return;
  input.value = "";
  try {
    if (project) {
      await importProject(file);
    } else {
      const text = await file.text();
      if (
        !/^\[(system|event|ui:\d+|anim:\d+)\]/im.test(text) ||
        text.includes("�")
      )
        throw Error("请选择 UTF-8 格式的 config.txt");
      config.value = text;
      hasConfig.value = true;
    }
  } catch (err) {
    toast(err);
  }
}
async function saveProject(asCopy = false) {
  if (saving.value) return;
  saving.value = true;
  try {
    validate(p.value);
    const data = snapshot(),
      name = filename() + ".pproj";
    let target = asCopy ? undefined : handle;
    if (!target && dialogs.showSaveFilePicker) {
      target = await dialogs.showSaveFilePicker({
        types,
        suggestedName: name,
        excludeAcceptAllOption: true,
      });
    }
    const blob = await new JSZip()
      .file("project.json", data)
      .generateAsync({ type: "blob" });
    if (target) {
      const writer = await target.createWritable();
      try {
        await writer.write(blob);
        await writer.close();
      } catch (err) {
        await writer.abort().catch(() => {});
        throw err;
      }
      handle = target;
      savedFile.value = target.name;
      toast("已保存 " + target.name);
    } else {
      download(blob, name);
      savedFile.value = "";
      toast("已请求下载工程，请在浏览器中确认");
    }
    baseline.value = data;
  } catch (err) {
    report(err);
  } finally {
    saving.value = false;
  }
}
function exportFile(format: "txt" | "json") {
  try {
    const data =
      format === "txt"
        ? compile(p.value)
        : JSON.stringify(validate(p.value), null, 2);
    download(
      new Blob([data], { type: "text/plain;charset=utf-8" }),
      filename() + "." + format,
    );
    panel.value = "";
  } catch (err) {
    toast(err);
  }
}
async function exportCard() {
  try {
    const zip = new JSZip();
    zip.file("ui/web" + id.value + ".txt", compile(p.value));
    const cfg = attach(config.value, id.value);
    if (new Blob([cfg]).size > 65536) throw Error("配置超过 64 KiB");
    zip.file("config.txt", cfg);
    download(
      await zip.generateAsync({ type: "blob" }),
      filename() + "-sdcard.zip",
    );
    panel.value = "";
  } catch (err) {
    toast(err);
  }
}
const connected = ref(false),
  busy = ref(false),
  command = ref("cn:esp"),
  lines = ref<string[]>([]);
let port: any, reader: any;
const ports = ref<Port[]>([]),
  selectedPort = ref(""),
  shared = ref(""),
  bridgeStatus = ref(""),
  identified = ref(false);
async function scan() {
  try {
    const data = await bridge<{ ports: Port[] }>("ports");
    ports.value = data.ports;
    selectedPort.value =
      (data.ports.find((p) => p.shared) || data.ports[0])?.name || "";
    bridgeStatus.value = data.ports.length ? "" : "没有检测到串口";
  } catch (e) {
    ports.value = [];
    selectedPort.value = "";
    bridgeStatus.value = String(e);
  }
}
watch(panel, (p) => {
  if (p === "设备串口" && localHost && !connected.value) void scan();
});
const transfer = ref(false);
const reportBoot = ref("");
let reply: ((s: string) => void) | undefined;
function ask(s: string): Promise<string> {
  return new Promise((resolve, reject) => {
    if (reply || !connected.value) return reject(Error("串口忙或未连接"));
    const timeout = setTimeout(
      () => finish("", Error("设备未确认，请检查固件支持及连接")),
      s === "cfg:end" ? 20000 : 6000,
    );
    let settled = false;
    function finish(value: string, error?: unknown) {
      if (settled) return;
      settled = true;
      clearTimeout(timeout);
      reply = undefined;
      if (error) reject(error);
      else if (value.startsWith("cfg:err,"))
        reject(Error("设备拒绝操作：" + value.slice(8)));
      else resolve(value);
    }
    const sent = send(s);
    reply = (line) => {
      sent.then(
        () => finish(line),
        () => {},
      );
    };
    sent.catch((err) => finish("", err));
  });
}
function log(s: string) {
  if (s === "bk:esp") identified.value = true;
  const match = s.match(/^sd:boot,(\d+),(\d+),(\d+),(\d+)$/);
  if (match)
    reportBoot.value = `开机标志 ${match[1]} ms · 首帧 ${match[2]} ms · 缓存 ${match[3]} ms · 读取 ${match[4]} ms`;
  if (reply && s.startsWith("cfg:")) {
    reply(s);
    return;
  }
  if (s.startsWith("cfg:file,") || s.startsWith("→ cfg:data,")) return;
  lines.value = [...lines.value.slice(-149), s];
}
async function send(s: string) {
  if (!connected.value || !s.trim()) return;
  const writer = port.writable.getWriter();
  try {
    await writer.write(new TextEncoder().encode(s.trim() + "\n"));
    log("→ " + s);
  } catch (err) {
    if (transfer.value || panel.value === "工作区") throw err;
    toast(err);
  } finally {
    writer.releaseLock();
  }
}
async function connect(com = "") {
  if (busy.value) return;
  if (connected.value) {
    await reader.cancel();
    return;
  }
  const serial = (navigator as any).serial;
  if (!com && !serial)
    return toast("请在支持 Web Serial 的 Chrome 或 Edge 中打开");
  busy.value = true;
  try {
    port = com ? await sharedPort(com) : await serial.requestPort();
    shared.value = com;
    identified.value = false;
    reportBoot.value = "";
    if (!com) await port.open({ baudRate: 115200 });
    reader = port.readable.getReader();
    connected.value = true;
    busy.value = false;
    const decoder = new TextDecoder();
    let tail = "";
    await send("cn:esp");
    while (true) {
      const { done, value } = await reader.read();
      if (done) break;
      const parts = (tail + decoder.decode(value, { stream: true })).split(
        /\r?\n/,
      );
      tail = parts.pop()!.slice(-4096);
      parts.forEach(log);
    }
  } catch (err) {
    toast(err);
  } finally {
    connected.value = false;
    shared.value = "";
    identified.value = false;
    reply?.("cfg:err,串口已断开");
    reader?.releaseLock();
    reader = null;
    await port?.close().catch(() => {});
    port = null;
    busy.value = false;
  }
}
</script>
<template>
  <header>
    <b class="brand"><Bot /> PlugPet</b>
    <button title="空白工程" @click="newProject">
      <FilePlus2 />
    </button>
    <button title="打开工程 · Ctrl+O" @click="openProject">
      <FolderOpen />打开
    </button>
    <input
      hidden
      ref="openFile"
      type="file"
      accept=".pproj"
      @change="read($event, true)"
    />
    <input
      ref="importFile"
      type="file"
      hidden
      accept=".txt,.json,.pproj"
      @change="read($event, true)"
    />
    <button
      title="导入界面 TXT、工程 JSON 或 PPROJ · Ctrl+I"
      @click="importFile?.click()"
    >
      <FileInput />导入
    </button>
    <button title="保存工程 · Ctrl+S" :disabled="saving" @click="saveProject()">
      <Save />{{ saving ? "保存中" : "保存" }}
    </button>
    <button
      title="工程另存为 · Ctrl+Shift+S"
      :disabled="saving"
      @click="saveProject(true)"
    >
      <FilePenLine />另存为
    </button>
    <span class="grow"></span>
    <button @click="panel = '工作区'"><Layers />工作区</button>
    <button @click="panel = '设备串口'">
      <Usb />{{ connected ? shared || "串口已打开" : "连接设备" }}
    </button>
    <button class="outline" @click="panel = '界面预览'"><Play />预览</button>
    <button class="primary" title="导出 · Ctrl+E" @click="panel = '导出'">
      <Download />导出
    </button>
  </header>
  <main>
    <aside>
      <h3>
        <Layers />图层 <small>{{ p.layers.length }} / 24</small
        ><span class="grow"></span
        ><button @click="sel = -1" title="画布设置">
          <SlidersHorizontal />
        </button>
      </h3>
      <div class="list" @contextmenu="context($event)">
        <div
          v-for="{ item, i } in stack"
          :key="i"
          class="row"
          @contextmenu.stop="context($event, i)"
          :class="{ active: sel === i }"
          @click="sel = i"
        >
          <component :is="icons[item.kind]" /><span class="grow">{{
            item.name
          }}</span>
          <button
            @click.stop="
              remember();
              item.locked = !item.locked;
            "
            title="锁定或解锁"
          >
            <Lock v-if="item.locked" /><Unlock v-else />
          </button>
          <button
            @click.stop="
              remember();
              item.hidden = !item.hidden;
            "
            title="显示或隐藏"
          >
            <EyeOff v-if="item.hidden" /><Eye v-else />
          </button>
        </div>
        <p v-if="!stack.length">从组件库添加第一个图层</p>
      </div>
      <section>
        <h3>组件库</h3>
        <div class="grid">
          <button v-for="k in kinds" class="tile" @click="add(make(k))">
            <component :is="icons[k]" />{{ names[k] }}<Plus />
          </button>
        </div>
      </section>
    </aside>
    <article>
      <nav>
        <button :disabled="!undo.length" @click="travel()" title="撤销">
          <Undo2 /></button
        ><button :disabled="!redo.length" @click="travel(false)" title="重做">
          <Redo2 /></button
        ><i></i
        ><input
          class="title"
          aria-label="工程名称"
          v-model="p.name"
          @focus="remember"
          maxlength="32"
        />
        <span class="grow"></span
        ><button @click="zoom = Math.max(0.5, zoom - 0.25)"><Minus /></button
        >{{ zoom * 100 }}%<button @click="zoom = Math.min(4, zoom + 0.25)">
          <Plus /></button
        ><button title="重置缩放" @click="zoom = 2"><Scan /></button>
      </nav>
      <div
        class="workspace"
        @contextmenu="context($event)"
        :class="{ preview: panel === '界面预览' }"
        @pointerdown.self="sel = -1"
      >
        <div
          class="wrap"
          :style="{ width: 240 * zoom + 'px', height: 240 * zoom + 'px' }"
        >
          <div class="caption">
            <Monitor /> ST7789 <span class="grow"></span>240 × 240
          </div>
          <div
            class="canvas"
            :style="{ background: p.bg, transform: 'scale(' + zoom + ')' }"
            @pointerdown.self="sel = -1"
          >
            <div
              v-for="(l, i) in p.layers"
              :key="i"
              v-show="!l.hidden"
              class="layer"
              @contextmenu.stop="context($event, i)"
              :class="{ selected: !panel && sel === i, locked: l.locked }"
              :style="{
                left: l.x + 'px',
                top: l.y + 'px',
                width: l.w + 'px',
                height: l.h + 'px',
                color: l.color,
                fontSize: l.font + 'px',
                background: ['label', 'arc', 'line', 'image'].includes(l.kind)
                  ? 'transparent'
                  : l.bg,
                borderRadius: ['label', 'arc', 'line', 'image'].includes(l.kind)
                  ? 0
                  : l.radius + 'px',
              }"
              @pointerdown.stop="drag($event, i)"
            >
              <template v-if="l.kind === 'image'">
                <img
                  v-if="pictures[l.text]?.startsWith?.('data:image/png')"
                  :src="pictures[l.text]"
                  draggable="false"
                  style="width: 100%; height: 100%; image-rendering: pixelated"
                />
                <span
                  v-else
                  style="
                    background: #eeeafa;
                    color: #5847aa;
                    font-size: 11px;
                    width: 100%;
                    padding: 5px;
                  "
                  >{{ l.text || "选择图片" }}</span
                >
              </template>
              <svg
                v-if="l.kind === 'line' || l.kind === 'arc'"
                style="width: 100%; height: 100%; pointer-events: none"
                :viewBox="'0 0 ' + l.w + ' ' + l.h"
                fill="none"
                :stroke-width="l.radius"
                stroke-linecap="round"
              >
                <polyline
                  v-if="l.kind === 'line'"
                  :points="l.text.replaceAll(';', ' ')"
                  :stroke="l.color"
                  stroke-linejoin="round"
                />
                <template v-else>
                  <circle
                    v-for="part in [0, 1]"
                    v-show="!part || l.value"
                    :cx="l.w / 2"
                    :cy="l.h / 2"
                    :r="Math.max(0, (Math.min(l.w, l.h) - l.radius) / 2)"
                    pathLength="360"
                    :transform="'rotate(135 ' + l.w / 2 + ' ' + l.h / 2 + ')'"
                    :stroke="part ? l.color : l.bg"
                    :stroke-dasharray="(part ? l.value * 2.7 : 270) + ' 360'"
                  />
                </template>
              </svg>
              <span v-if="l.kind === 'label' || l.kind === 'button'">{{
                display(l)
              }}</span>
              <div
                v-if="l.kind === 'bar'"
                :style="{
                  background: l.color,
                  width: l.value + '%',
                  height: '100%',
                  marginRight: 'auto',
                  borderRadius: 'inherit',
                }"
              ></div>
            </div>
          </div>
        </div>
        <button v-if="panel === '界面预览'" class="exit" @click="panel = ''">
          <X />退出预览
        </button>
      </div>
      <footer>
        <Check />{{ saved ? "草稿已保存至浏览器" : "草稿保存失败"
        }}<span class="grow"
          >{{ dirty ? "● 有修改 · " : "" }}{{ savedFile }}</span
        ><button v-if="localHost" @click="panel = '插件管理'">插件管理</button
        ><Terminal /><button @click="panel = '设备串口'">串口终端</button>
      </footer>
    </article>
    <aside>
      <h3>
        <SlidersHorizontal />属性<span class="grow"></span
        ><small>{{ a ? names[a.kind] : "画布" }}</small>
      </h3>
      <template v-if="a">
        <section>
          <input
            v-model="a.name"
            @focus="remember"
            maxlength="32"
            :disabled="a.locked"
          />
          <div class="actions">
            <button title="上移一层" @click="reorder(1)"><ChevronUp /></button
            ><button title="下移一层" @click="reorder(-1)">
              <ChevronDown /></button
            ><button title="创建副本" @click="duplicate">
              <Copy /></button
            ><button title="删除" @click="remove"><Trash2 /></button>
          </div>
        </section>
        <fieldset :disabled="a.locked">
          <section>
            <h3>位置与尺寸</h3>
            <div class="grid">
              <label v-for="k in dims"
                >{{ k.toUpperCase()
                }}<input
                  type="number"
                  :value="a[k]"
                  @change="adjust(k, $event)"
              /></label>
            </div>
          </section>
          <section>
            <h3>外观</h3>
            <template v-if="a.kind === 'label' || a.kind === 'button'">
              <input v-model="a.text" maxlength="80" @focus="remember" />
              <p v-if="a.kind === 'label'">时钟格式 %H:%M:%S</p>
              <label
                >字号<select v-model="a.font" @focus="remember">
                  <option v-for="f in fonts" :value="f">{{ f }}</option>
                </select></label
              ></template
            >
            <template v-if="a.kind === 'image'">
              <label class="outline"
                >载入 ESPIMG 预览<input
                  type="file"
                  accept=".espimg"
                  hidden
                  @change="previewPicture"
              /></label>
              <input
                v-model="a.text"
                placeholder="images/logo.espimg"
                maxlength="80"
                @focus="remember"
              />
              <p>工程只保存卡内路径，图片须另行复制。</p>
            </template>
            <template v-if="a.kind === 'line'"
              ><input v-model="a.text" maxlength="80" @focus="remember" />
              <p>相对坐标，例如 2,2;30,20</p></template
            >
            <label v-if="a.kind === 'bar' || a.kind === 'arc'"
              >进度<input
                type="number"
                :value="a.value"
                @change="adjust('value', $event)"
            /></label>
            <label v-if="!['label', 'image'].includes(a.kind)"
              >{{ ["arc", "line"].includes(a.kind) ? "线宽" : "圆角"
              }}<input
                type="number"
                :value="a.radius"
                @change="adjust('radius', $event)"
            /></label>
            <label v-if="!['rect', 'image'].includes(a.kind)"
              >前景<input type="color" v-model="a.color" @click="remember" />{{
                a.color
              }}</label
            >
            <label v-if="!['label', 'image', 'line'].includes(a.kind)"
              >背景<input type="color" v-model="a.bg" @click="remember" />{{
                a.bg
              }}</label
            >
          </section>
        </fieldset></template
      >
      <section>
        <h3>画布</h3>
        <label
          >底色<input type="color" v-model="p.bg" @click="remember" />{{
            p.bg
          }}</label
        >
        <p>ESP32-S3 · 240 × 240 px</p>
      </section>
    </aside>
  </main>
  <div
    class="shade"
    v-show="panel === '工作区'"
    @click.self="!transfer && (panel = '')"
  >
    <div class="modal" style="width: min(950px, 96vw)">
      <h3>
        工作区 · 事件与素材<span class="grow"></span
        ><button :disabled="transfer" @click="panel = ''"><X /></button>
      </h3>
      <Workspace
        :visible="panel === '工作区'"
        :connected="connected"
        :ask="ask"
        :send="send"
        @connect="localHost && !connected ? (panel = '设备串口') : connect()"
        @transfer="transfer = $event"
        :download="download"
        @use="
          config = $event;
          hasConfig = true;
          panel = '导出';
        "
      />
    </div>
  </div>
  <div
    class="shade"
    v-if="panel && panel !== '界面预览' && panel !== '工作区'"
    @click.self="closePanel"
  >
    <div
      class="modal"
      :style="panel === '插件管理' ? { width: 'min(770px,95vw)' } : {}"
    >
      <h3>
        {{ panel }}<span class="grow"></span
        ><button @click="closePanel"><X /></button>
      </h3>
      <PluginManager v-if="panel === '插件管理'" ref="manager" />
      <template v-else-if="panel === '设备串口'">
        <div class="actions" v-if="localHost">
          <button class="outline" @click="panel = '插件管理'">插件管理</button>
          <span>PC_Monitor · 本机桥接</span>
        </div>
        <template v-if="localHost && !connected">
          <div class="actions" style="margin-top: 14px">
            <select
              aria-label="共享串口"
              style="flex: 1"
              v-model="selectedPort"
            >
              <option v-for="p in ports" :value="p.name">
                {{ p.name }}{{ p.shared ? " · 已共享" : "" }}
              </option>
            </select>
            <button @click="scan" :disabled="busy">刷新</button>
            <button
              class="primary"
              @click="connect(selectedPort)"
              :disabled="busy || !selectedPort"
            >
              共享连接
            </button>
          </div>
          <p>
            {{ bridgeStatus || "可与 Monitor 共用串口，请先断开旧版上位机。" }}
          </p>
        </template>
        <p v-if="connected">
          {{ shared ? "本机桥接 · " + shared : "Web Serial" }} ·
          {{ identified ? "ESP32 已应答" : "等待 bk:esp" }}
        </p>
        <button class="outline" :disabled="busy" @click="connect()">
          {{ connected ? "断开串口" : "Web Serial 直连" }} · 115200
        </button>
        <p v-if="!connected">
          Web Serial 直连需要独占端口。仅直连时需退出 Monitor。
        </p>
        <div class="actions">
          <button :disabled="!connected" @click="send('sd:info')">
            开机耗时与卡信息
          </button>
          <button :disabled="!connected" @click="send('sd:bench')">
            只读测速
          </button>
          <button
            @click="
              lines = [];
              reportBoot = '';
            "
          >
            清空日志
          </button>
        </div>
        <p v-if="reportBoot">{{ reportBoot }}</p>
        <pre>{{ lines.slice().reverse().join("\n") }}</pre>
        <div class="actions">
          <button
            v-for="cmd in ['cn:esp', 'sa:list', 'sa:stop', 'ev:12']"
            @click="command = cmd"
          >
            {{ cmd }}
          </button>
        </div>
        <form @submit.prevent="send(command)">
          <input v-model="command" /><button
            class="primary"
            :disabled="!connected"
          >
            发送
          </button>
        </form></template
      >
      <template v-else>
        <div class="actions">
          <button @click="exportFile('txt')"><Download />界面 TXT</button>
          <button @click="exportFile('json')"><Download />工程 JSON</button>
        </div>
        <p>TXT 仅导出可见组件。JSON 保留全部图层和编辑属性。</p>
        <h3>TF 卡资源包</h3>
        <p>
          选择原有 config.txt
          以保留动画、事件和其他配置。下载后先解压到空目录检查，再合并到卡根目录。
        </p>
        <input type="file" accept=".txt" @change="read($event)" />
        <p v-if="!hasConfig">未导入配置时只生成新卡示例，请勿覆盖已有配置。</p>
        <button
          v-else
          @click="
            config = '';
            hasConfig = false;
          "
        >
          移除已导入配置
        </button>
        <label
          >界面编号<select v-model="id">
            <option v-for="i in 8" :value="i - 1">{{ i - 1 }}</option>
          </select></label
        >
        <p>
          包含 config.txt 与 ui/web{{ id }}.txt。显示指令 su:{{ id }}，时钟刷新
          ef:1,rtc。
        </p>
        <button class="primary" @click="exportCard">
          <Download />下载资源包
        </button>
      </template>
    </div>
  </div>
  <div
    v-if="menu"
    ref="popup"
    class="context"
    role="menu"
    tabindex="-1"
    :aria-label="a?.name || '画布'"
    :style="{ left: menu.left + 'px', top: menu.top + 'px' }"
    @contextmenu.prevent
  >
    <template v-for="entry in menuItems" :key="entry.label">
      <hr v-if="'divider' in entry && entry.divider" />
      <button
        role="menuitem"
        :disabled="'disabled' in entry && entry.disabled"
        :class="{ danger: 'danger' in entry && entry.danger }"
        @click="
          entry.run();
          dismiss();
        "
      >
        <component :is="entry.icon" />{{ entry.label
        }}<kbd v-if="'hot' in entry">{{ entry.hot }}</kbd>
      </button>
    </template>
  </div>
  <div v-if="notice" class="toast">{{ notice }}</div>
</template>
