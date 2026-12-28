<script setup lang="ts">
import appIcon from "../plugpet.ico?inline";
import { onMounted } from "vue";
import { initUpdate, available, version as webVersion } from "./webUpdate";
onMounted(() => initUpdate(() => connected.value || busy.value || transfer.value || dirty.value || !!manager.value?.unsaved));
onMounted(() => {
  if (location.hash === "#terminal" || location.hash === "#plugins") {
    navigate(location.hash === "#terminal" ? "设备串口" : "插件管理");
    history.replaceState(null, "", location.pathname + location.search);
  } else if (location.hash === "#updates" || location.hash === "#firmware") {
    const section = location.hash === "#firmware" ? "ota" : "web";
    navigate("网络与系统");
    nextTick(() => network.value?.jump(section));
    history.replaceState(null, "", location.pathname + location.search);
  }
});
import Network from "./Network.vue";
import Storage from "./Storage.vue";
import Cast from "./Cast.vue";
import { PanelLeft, MonitorPlay, Wifi, HardDrive } from "lucide-vue-next";
import { ref, computed, watch, nextTick, onUnmounted } from "vue";
import {
  Grid2X2,
  Magnet,
  AlignStartVertical,
  AlignCenterVertical,
  AlignEndVertical,
  AlignStartHorizontal,
  AlignCenterHorizontal,
  AlignEndHorizontal,
  Image as Picture,
  Gauge,
  Activity,
  ChartLine,
  Layers,
  PanelsTopLeft,
  Cpu,
  Square,
  Type,
  RectangleEllipsis,
  MousePointerClick,
  FolderOpen,
  FileInput,
  Keyboard,
  Sun,
  Moon,
  ImagePlus,
  Undo2,
  Redo2,
  Upload,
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
  CircleHelp,
  Puzzle,
  Terminal,
  FilePlus2,
  X,
  SlidersHorizontal,
  Check,
  Scan,
  Monitor,
  RotateCw,
  RotateCcw,
  FlipHorizontal2,
  FlipVertical2,
} from "lucide-vue-next";
import { readDraft, writeDraft } from "./drafts";
import { Search, GripVertical, AlertCircle } from "lucide-vue-next";
import JSZip from "jszip";
import Workspace from "./Workspace.vue";
import PluginManager from "./Monitor.vue";
import { bridge, localHost, wirelessPort, sharedPort, preferredPort, type Port } from "./bridge";
import { assetPaths, convert, pack, toPreview, type Assets } from "./assets";
import {
  bindings,
  chord,
  moves,
  resolve,
  restore,
  type Action,
} from "./shortcuts";
import Shortcuts from "./Shortcuts.vue";
import { corners, resize, snapAxis, type Corner } from "./geometry";
const grid = ref(false),
  snap = ref(true),
  guideX = ref(false),
  guideY = ref(false),
  gesture = ref("");
try {
  grid.value = localStorage.getItem("plugpet.grid") === "true";
  snap.value = localStorage.getItem("plugpet.snap") !== "false";
} catch {}
watch([grid, snap], () => {
  try {
    localStorage.setItem("plugpet.grid", String(grid.value));
    localStorage.setItem("plugpet.snap", String(snap.value));
  } catch {}
});
const alignments = [
  ["左对齐", AlignStartVertical],
  ["水平居中", AlignCenterVertical],
  ["右对齐", AlignEndVertical],
  ["顶部对齐", AlignStartHorizontal],
  ["垂直居中", AlignCenterHorizontal],
  ["底部对齐", AlignEndHorizontal],
] as const;
function align(i: number) {
  const l = a.value;
  if (!l || l.locked) return;
  const axis = i < 3 ? "x" : "y",
    value = Math.floor(((240 - (i < 3 ? l.w : l.h)) * (i % 3)) / 2);
  if (l[axis] !== value) {
    remember();
    l[axis] = value;
  }
}
const pictures = ref<Record<string, string>>({}),
  assetPicker = ref<HTMLInputElement>();
let assets: Assets = {};
function install(data: Assets) {
  const previews = Object.fromEntries(
    Object.entries(data).map(([path, bytes]) => [path, toPreview(bytes)]),
  );
  assets = data;
  pictures.value = previews;
}
async function importAssets(files: File[], replace = false) {
  if (!files.length || panel.value) return;
  const project = p.value,
    layer = a.value;
  if (!replace && files.length + project.layers.length > 24)
    return toast("图层总数不能超过 24");
  try {
    const results = [];
    for (const file of files) results.push(await convert(file));
    if (
      project !== p.value ||
      panel.value ||
      (replace && (!layer || layer !== a.value || layer.locked)) ||
      (!replace && project.layers.length + files.length > 24)
    )
      return;
    remember();
    search.value = "";
    for (const { w, h, bytes, path, name } of results) {
      assets[path] = bytes;
      pictures.value[path] = toPreview(bytes);
      if (replace) layer.text = path;
      else
        sel.value =
          project.layers.push(
            make("image", {
              text: path,
              w,
              h,
              x: Math.floor((240 - w) / 2),
              y: Math.floor((240 - h) / 2),
              name,
            }),
          ) - 1;
    }
    toast(
      files.some((f) => /\.gif$/i.test(f.name))
        ? "已导入 GIF 首帧。完整动画请使用工作区的素材制作。"
        : "已导入 " + files.length + " 张图片",
    );
  } catch (err) {
    toast(err);
  }
}
function pickAssets(e: Event, replace = false) {
  const input = e.target as HTMLInputElement;
  const files = Array.from(input.files || []);
  input.value = "";
  void importAssets(files, replace);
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
import {
  canSignal,
  defaultSignalForKind,
  demoSignal,
  filterSignals,
  formatSignal,
  signalById,
  signalTemplateError,
  signalTemplateHint,
  type SignalId,
} from "./signals";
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
    const { project, images } = readDraft(localStorage, key);
    validate(project);
    install(images);
    return project;
  } catch {
    return example();
  }
}
const p = ref<Project>(initial()),
  sel = ref(Math.max(0, p.value.layers.length - 2)),
  a = computed(() => p.value.layers[sel.value]);
const signalSearch = ref(""),
  signalHelp = ref(false),
  signalTick = ref(Date.now());
const availableSignals = computed(() =>
  a.value && canSignal(a.value.kind)
    ? filterSignals(a.value.kind, signalSearch.value)
    : [],
);
const signalError = computed(() => {
  const l = a.value;
  return l?.signal && (l.kind === "label" || l.kind === "button")
    ? signalTemplateError(l.signal, l.kind, l.text)
    : "";
});
const signalTimer = window.setInterval(() => (signalTick.value = Date.now()), 1000);
onUnmounted(() => clearInterval(signalTimer));
watch(sel, () => {
  signalSearch.value = "";
  signalHelp.value = false;
});
function toggleSignal(event: Event) {
  const l = a.value;
  if (!l || l.locked) return;
  remember();
  if ((event.target as HTMLInputElement).checked) {
    const id = defaultSignalForKind(l.kind);
    l.signal = id;
    if (l.kind === "label" || l.kind === "button")
      l.text = signalById(id)!.template;
  } else {
    delete l.signal;
  }
}
function chooseSignal(id: SignalId) {
  const l = a.value;
  if (!l || l.locked || l.signal === id) return;
  remember();
  l.signal = id;
  if (l.kind === "label" || l.kind === "button")
    l.text = signalById(id)!.template;
}
function clearSignalSearch() {
  signalSearch.value = "";
}
function previewText(l: Layer) {
  if (!l.signal || (l.kind !== "label" && l.kind !== "button")) return l.text;
  const now = new Date(signalTick.value);
  const value =
    l.signal === "clock"
      ? -1
      : demoSignal(l.signal, Math.floor(now.getTime() / 1000));
  return formatSignal(l.signal, l.text, value, now);
}
function previewAmount(l: Layer) {
  if (!l.signal) return l.value;
  const signal = signalById(l.signal);
  return signal?.percent
    ? demoSignal(signal.id, Math.floor(signalTick.value / 1000))
    : l.value;
}
const search = ref(""),
  renaming = ref(-1),
  renameText = ref(""),
  library = ref(true);
const dragging = ref(-1),
  dropAt = ref(-1),
  dropAbove = ref(false);
const stack = computed(() =>
  p.value.layers
    .map((item, i) => ({ item, i }))
    .filter(
      ({ item }) =>
        !search.value.trim() ||
        (item.name + " " + names[item.kind])
          .toLowerCase()
          .includes(search.value.trim().toLowerCase()),
    )
    .reverse(),
);
async function rename(i: number) {
  const l = p.value.layers[i];
  if (!l || l.locked) return;
  sel.value = renaming.value = i;
  renameText.value = l.name;
  await nextTick();
  layerList.value?.querySelector<HTMLInputElement>(".rename")?.select();
}
function finishName() {
  const l = p.value.layers[renaming.value],
    name = renameText.value.trim();
  renaming.value = -1;
  if (l && !l.locked && name && name !== l.name) {
    remember();
    l.name = name;
  }
}
function beginSort(e: DragEvent, i: number) {
  if (p.value.layers[i].locked || renaming.value >= 0 || !e.dataTransfer) {
    e.preventDefault();
    return;
  }
  dragging.value = i;
  e.dataTransfer.effectAllowed = "move";
  e.dataTransfer.setData("application/x-plugpet-layer", String(i));
}
function overRow(e: DragEvent, i: number) {
  if (dragging.value < 0) return;
  const r = (e.currentTarget as HTMLElement).getBoundingClientRect();
  dropAbove.value = e.clientY < r.top + r.height / 2;
  dropAt.value = i;
}
function endSort() {
  dragging.value = dropAt.value = -1;
}
function dropLayer(e: DragEvent) {
  const from = dragging.value,
    index = dropAt.value;
  endSort();
  if (from < 0) {
    void importAssets(Array.from(e.dataTransfer?.files || []));
    return;
  }
  if (index < 0 || !p.value.layers[from] || p.value.layers[from].locked) return;
  const slot = index + Number(dropAbove.value);
  const to = slot - Number(from < slot);
  if (from === to) return;
  sel.value = from;
  reorder(to - from);
}
const layerList = ref<HTMLElement>();
watch(
  sel,
  () =>
    layerList.value
      ?.querySelector(".active")
      ?.scrollIntoView({ block: "nearest" }),
  { flush: "post" },
);
const zoom = ref(2),
  panel = ref(""),
  notice = ref(""),
  saved = ref(true),
  pendingDraft = ref(false);
let timer: number;
function toast(t: unknown) {
  notice.value = String(t);
  clearTimeout(timer);
  timer = window.setTimeout(() => (notice.value = ""), 3500);
}
type Entry = { json: string; index: number };
const undo = ref<Entry[]>([]),
  redo = ref<Entry[]>([]);
const current = computed(() => JSON.stringify(p.value));
function snapshot() {
  return current.value;
}
function entry() {
  return { json: snapshot(), index: sel.value };
}
function remember() {
  const s = entry();
  if (undo.value.at(-1)?.json !== s.json) undo.value.push(s);
  if (undo.value.length > 80) undo.value.shift();
}
let restoring = false;
function travel(back = true) {
  const from = back ? undo : redo,
    to = back ? redo : undo;
  while (from.value.at(-1)?.json === snapshot()) from.value.pop();
  const state = from.value.pop();
  if (!state) return;
  to.value.push(entry());
  restoring = true;
  p.value = JSON.parse(state.json);
  sel.value = p.value.layers[state.index] ? state.index : -1;
  search.value = "";
}
let saveTimer: number | undefined;
function flushDraft() {
  clearTimeout(saveTimer);
  saveTimer = undefined;
  pendingDraft.value = false;
  try {
    validate(p.value);
    writeDraft(localStorage, key, p.value, assets);
    saved.value = true;
  } catch {
    saved.value = false;
  }
}
watch(
  p,
  () => {
    if (!restoring) redo.value = [];
    restoring = false;
    pendingDraft.value = true;
    clearTimeout(saveTimer);
    saveTimer = window.setTimeout(flushDraft, 240);
  },
  { deep: true },
);
window.addEventListener("pagehide", () => {
  if (saveTimer !== undefined) flushDraft();
});
function load(project: Project, data: Assets = {}) {
  validate(project);
  install(data);
  search.value = "";
  endSort();
  clipboard.value = undefined;
  resetView();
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
  search.value = "";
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
function drag(e: PointerEvent, i: number, corner?: Corner) {
  if (panel.value || e.button !== 0 || !e.isPrimary) return;
  sel.value = i;
  if (a.value.locked) return;
  const el = e.currentTarget as HTMLElement;
  el.setPointerCapture(e.pointerId);
  const target = a.value,
    initial = { ...target },
    z = zoom.value;
  let started = false;
  el.onpointermove = (ev) => {
    if (
      !el.hasPointerCapture(ev.pointerId) ||
      a.value !== target ||
      target.locked
    )
      return;
    const dx = (ev.clientX - e.clientX) / z,
      dy = (ev.clientY - e.clientY) / z;
    if (!started) {
      if (Math.max(Math.abs(dx), Math.abs(dy)) < 0.5) return;
      remember();
      started = true;
    }
    if (corner) {
      const radians = ((initial.rotate || 0) * Math.PI) / 180,
        cos = Math.cos(radians),
        sin = Math.sin(radians),
        mx = (initial.mirror || "").includes("x") ? -1 : 1,
        my = (initial.mirror || "").includes("y") ? -1 : 1,
        // 把画布上的位移换到控件自身的轴向，旋转和镜像后仍能抓住角点缩放。
        localX = mx * (cos * dx + sin * dy),
        localY = my * (-sin * dx + cos * dy),
        next = resize(initial, corner, localX, localY, ev.shiftKey),
        halfW = ((next.w - initial.w) * (corner.endsWith("e") ? 1 : -1)) / 2,
        halfH = ((next.h - initial.h) * (corner.startsWith("s") ? 1 : -1)) / 2,
        shiftX = cos * mx * halfW - sin * my * halfH,
        shiftY = sin * mx * halfW + cos * my * halfH,
        centerX = initial.x + initial.w / 2 + shiftX,
        centerY = initial.y + initial.h / 2 + shiftY;
      target.x = clamp(centerX - next.w / 2, 240 - next.w);
      target.y = clamp(centerY - next.h / 2, 240 - next.h);
      target.w = next.w;
      target.h = next.h;
      target.text = next.text;
      gesture.value = target.w + " × " + target.h + " px";
    } else {
      const enabled = snap.value && !ev.altKey;
      const x = snapAxis(initial.x + dx, initial.w, z, enabled),
        y = snapAxis(initial.y + dy, initial.h, z, enabled);
      guideX.value = x.aligned;
      guideY.value = y.aligned;
      move(x.value, y.value);
      gesture.value = "X " + target.x + "　Y " + target.y;
    }
  };
  el.onlostpointercapture = () => {
    el.onpointermove = null;
    gesture.value = "";
    guideX.value = guideY.value = false;
  };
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
  if (k === "w" || k === "h") {
    const delta = clamp(+field.value, max[k], 1) - l[k];
    Object.assign(
      l,
      resize(l, "se", k === "w" ? delta : 0, k === "h" ? delta : 0, false),
    );
  } else if (k === "radius" && (l.kind === "line" || l.kind === "arc")) {
    l.radius = clamp(+field.value, Math.min(l.w, l.h, 120), 1);
  } else l[k] = clamp(+field.value, max[k]);
  field.value = String(l[k]);
}
function transformStyle(l: Pick<Layer, "rotate" | "mirror">) {
  if (!l.rotate && !l.mirror) return undefined;
  return (
    "rotate(" +
    (l.rotate || 0) +
    "deg) scale(" +
    (l.mirror.includes("x") ? -1 : 1) +
    "," +
    (l.mirror.includes("y") ? -1 : 1) +
    ")"
  );
}
function setRotate(ev: Event) {
  const field = ev.target as HTMLInputElement,
    l = a.value;
  if (!l || l.locked) return;
  const raw = field.value.trim();
  if (raw === "" || !Number.isFinite(Number(raw))) {
    field.value = String(l.rotate);
    return;
  }
  const rotate = ((Math.round(Number(raw)) % 360) + 360) % 360;
  if (rotate !== l.rotate) {
    remember();
    l.rotate = rotate;
  }
  field.value = String(rotate);
}
function turn(deg: number) {
  const l = a.value;
  if (!l || l.locked) return;
  remember();
  l.rotate = (l.rotate + deg + 360) % 360;
}
function toggleMirror(axis: "x" | "y") {
  const l = a.value;
  if (!l || l.locked) return;
  remember();
  const other = axis === "x" ? "y" : "x";
  l.mirror = (
    (l.mirror.includes(axis) ? "" : axis) +
    (l.mirror.includes(other) ? other : "")
  ) as Layer["mirror"];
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
    hot: keys.value.paste,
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
        hot: keys.value.undo,
        run: () => travel(),
        disabled: !undo.value.length,
      },
      {
        label: "重做",
        icon: Redo2,
        hot: keys.value.redo,
        run: () => travel(false),
        disabled: !redo.value.length,
      },
    ];
  return [
    {
      label: "剪切",
      icon: Scissors,
      hot: keys.value.cut,
      run: () => copyLayer(true),
      disabled: l.locked,
    },
    { label: "复制", icon: Copy, hot: keys.value.copy, run: () => copyLayer() },
    pasteItem,
    {
      label: "创建副本",
      icon: CopyPlus,
      hot: keys.value.duplicate,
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
      hot: keys.value.up,
      icon: ChevronUp,
      run: () => reorder(1),
      disabled: l.locked || sel.value === last,
    },
    {
      label: "下移一层",
      hot: keys.value.down,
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
      hot: keys.value.hide,
      icon: l.hidden ? Eye : EyeOff,
      divider: true,
      run: () => toggle("hidden"),
    },
    {
      label: l.locked ? "解锁" : "锁定",
      hot: keys.value.lock,
      icon: l.locked ? Unlock : Lock,
      run: () => toggle("locked"),
    },
    {
      label: "删除",
      icon: Trash2,
      hot: keys.value.remove,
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
const workPage = ref<InstanceType<typeof Workspace>>();
const manager = ref<InstanceType<typeof PluginManager>>();
const network = ref<InstanceType<typeof Network>>();
const ntpActive = ref(false);
const firmwareVersion = ref("");
const collapsed = ref(false);
const showProperties = ref(false);
try { collapsed.value = localStorage.getItem("plugpet.compact") === "1"; } catch {}
watch(collapsed, value => {
  try { localStorage.setItem("plugpet.compact",value ? "1" : "0"); } catch {}
  nextTick(boundPan);
});
const destinations = [
  { key: "", label: "画布设计", icon: PanelsTopLeft },
  { key: "工作区", label: "工作区", icon: Layers },
  { key: "插件管理", label: "插件管理", icon: Puzzle },
  { key: "网络与系统", label: "网络与系统", icon: Wifi },
  { key: "备份与储存", label: "备份与储存", icon: HardDrive },
  { key: "无线投屏", label: "无线投屏", icon: MonitorPlay },
  { key: "设备串口", label: "串口终端", icon: Terminal },
];
const toolPage = computed(() =>
  destinations.find((d) => d.key && d.key === panel.value),
);
const pluginsOpened = ref(false);
let returnAfterConnect = "";
function requestConnection() {
  returnAfterConnect = panel.value;
  panel.value = "设备串口";
}
function navigate(key: string) {
  if (transfer.value) return;
  dismiss();
  returnAfterConnect = "";
  panel.value = key;
}
function closePanel() {
  if (!transfer.value) panel.value = "";
}
function warnBeforeExit(event: BeforeUnloadEvent) {
  if (!transfer.value && !manager.value?.unsaved) return;
  event.preventDefault();
  event.returnValue = true;
}
window.addEventListener("beforeunload", warnBeforeExit);
onUnmounted(() => window.removeEventListener("beforeunload", warnBeforeExit));
watch(toolPage, (page) => {
  if (page?.key === "插件管理") pluginsOpened.value = true;
  if (!page) nextTick(boundPan);
});

const keys = ref(restore()),
  dark = ref(false),
  viewport = ref<HTMLElement>(),
  panX = ref(0),
  panY = ref(0),
  hand = ref(false),
  panning = ref(false);
try {
  dark.value = localStorage.getItem("plugpet.theme") !== "light";
} catch {}
watch(
  dark,
  (value) => {
    document.documentElement.classList.toggle("dark", value);
    try {
      localStorage.setItem("plugpet.theme", value ? "dark" : "light");
    } catch {}
  },
  { immediate: true },
);
const tip = (id: Action) => bindings[id][0] + " · " + keys.value[id];
let userZoom = false;
function fitScale(v: HTMLElement) {
  const space = Math.min(v.clientWidth - 48, v.clientHeight - 80);
  return Math.max(0.5, Math.min(8, Math.floor(space / 2.4) / 100));
}
function resetView(actual = false) {
  userZoom = actual;
  const v = viewport.value;
  zoom.value = actual ? 1 : v ? fitScale(v) : 2;
  panX.value = panY.value = 0;
}
function boundPan() {
  const v = viewport.value;
  if (!v || !v.clientWidth || !v.clientHeight) return;
  if (!userZoom && panel.value !== "界面预览") {
    zoom.value = fitScale(v);
  }
  const limit = (n: number, dim: number) =>
    Math.sign(n) * Math.min(Math.abs(n), dim / 2 + zoom.value * 120 - 42);
  panX.value = limit(panX.value, v.clientWidth);
  panY.value = limit(panY.value, v.clientHeight);
}
function scaleView(delta: number, event?: WheelEvent) {
  const v = viewport.value;
  if (!v) return;
  const r = v.getBoundingClientRect(),
    x = event ? event.clientX - r.left - r.width / 2 : 0,
    y = event ? event.clientY - r.top - r.height / 2 : 0;
  const next = Math.min(
    8,
    Math.max(0.5, Math.round((zoom.value + delta) * 100) / 100),
  );
  const ratio = next / zoom.value;
  panX.value = x + (panX.value - x) * ratio;
  panY.value = y + (panY.value - y) * ratio;
  userZoom = true;
  zoom.value = next;
  boundPan();
}
function wheel(e: WheelEvent) {
  if (panel.value) return;
  e.preventDefault();
  if (gesture.value) return;
  dismiss();
  const id = resolve(keys.value, chord(e));
  const d =
    (e.deltaY || e.deltaX) *
    (e.deltaMode === 1 ? 16 : e.deltaMode === 2 ? 240 : 1);
  if (id === "zoomWheel") scaleView(-Math.sign(d) * 0.25, e);
  else if (id === "horizontal") panX.value -= d;
  else if (id === "vertical") {
    if (e.deltaY) panY.value -= d;
    else panX.value -= d;
  }
  boundPan();
}
function startPan(e: PointerEvent) {
  if (panel.value || !(e.button === 1 || (hand.value && e.button === 0)))
    return;
  e.preventDefault();
  e.stopPropagation();
  const el = e.currentTarget as HTMLElement;
  const x = panX.value,
    y = panY.value;
  el.setPointerCapture(e.pointerId);
  panning.value = true;
  el.onpointermove = (ev) => {
    panX.value = x + ev.clientX - e.clientX;
    panY.value = y + ev.clientY - e.clientY;
    boundPan();
  };
  el.onlostpointercapture = () => {
    el.onpointermove = null;
    panning.value = false;
  };
}
import { events as deviceEvents } from "./workspace";
const triggers = deviceEvents.filter((e) => e.id < 12 && e.id % 4 < 2);
const triggerName = (id: string) =>
  triggers.find((e) => String(e.id) === id)?.label;
const boundKey = computed(() => a.value?.bind?.split(",")[0] ?? "");
const boundCommand = computed(() => a.value?.bind?.split(",")[1] ?? "toggle");
const boundKind = computed(() =>
  ["toggle", "sa:stop"].includes(boundCommand.value)
    ? boundCommand.value
    : boundCommand.value.slice(0, 2),
);
function setBinding(field: "trigger" | "action" | "target", event: Event) {
  const layer = a.value;
  if (!layer || layer.locked) return;
  const value = (event.target as HTMLSelectElement).value;
  remember();
  if (field === "trigger") {
    if (value === "") delete layer.bind;
    else layer.bind = value + "," + boundCommand.value;
  } else if (field === "action")
    layer.bind =
      boundKey.value +
      "," +
      (value === "sa" || value === "su" ? value + ":0" : value);
  else layer.bind = boundKey.value + "," + boundKind.value + ":" + value;
}
const simulation = ref(""),
  invisible = ref(new Set<number>());
const activeTriggers = computed(() =>
  triggers.filter((e) =>
    p.value.layers.some((l) => !l.hidden && l.bind?.startsWith(e.id + ",")),
  ),
);
function simulate(id: string) {
  const results: string[] = [];
  p.value.layers.forEach((l, i) => {
    if (l.hidden || !l.bind?.startsWith(id + ",")) return;
    const action = l.bind.split(",")[1];
    if (action === "toggle") {
      if (!invisible.value.delete(i)) invisible.value.add(i);
      results.push(l.name + (invisible.value.has(i) ? "隐藏" : "显示"));
    } else results.push(l.name + " → " + action);
  });
  simulation.value = results.join(" · ");
}
const otherBindings = computed(() =>
  p.value.layers
    .filter(
      (l) =>
        l !== a.value && !l.hidden && l.bind?.startsWith(boundKey.value + ","),
    )
    .map((l) => l.name)
    .join("、"),
);
function previewBinding() {
  panel.value = "界面预览";
}
const previewScale = ref(1);
const displayScale = computed(() =>
  panel.value === "界面预览" ? previewScale.value : zoom.value,
);
function fitPreview() {
  previewScale.value = Math.max(
    0.5,
    Math.floor(
      Math.min(
        innerWidth - 80,
        innerHeight - (activeTriggers.value.length ? 220 : 112),
      ) / 2.4,
    ) / 100,
  );
}
window.addEventListener("resize", fitPreview);
watch(panel, () => {
  invisible.value.clear();
  simulation.value = "";
  if (panel.value === "界面预览") fitPreview();
  hand.value = false;
});
window.addEventListener("blur", () => (hand.value = false));
// The editor also changes width when the navigation rail is toggled.
const viewportObserver = new ResizeObserver(boundPan);
onMounted(() => {
  if (viewport.value) viewportObserver.observe(viewport.value);
});
onUnmounted(() => viewportObserver.disconnect());
window.onkeyup = (e) => {
  if (keys.value.hand.endsWith(chord(e).split("+").pop() || " "))
    hand.value = false;
};
window.onkeydown = (e) => {
  if (gesture.value) return;
  if (e.isComposing) return;
  if (e.key === "Escape" && menu.value) return dismiss();
  if (toolPage.value) {
    if ((e.ctrlKey || e.metaKey) && !e.shiftKey && !e.altKey && e.key.toLowerCase() === "s") {
      if (panel.value === "工作区" || panel.value === "插件管理") {
        e.preventDefault();
        if (transfer.value) return;
        if (panel.value === "工作区") workPage.value?.saveLocal();
        else void manager.value?.saveAll();
      }
    }
    // Escape belongs to the active tool (e.g. graph, search, colour picker).
    return;
  }
  if (e.key === "Escape") return closePanel();
  if (panel.value) return;
  if (
    menu.value &&
    ["Tab", "Home", "End", "ArrowDown", "ArrowUp", "Enter", " "].includes(e.key)
  )
    return menuKey(e);
  const id = resolve(keys.value, chord(e));
  if (!id) return;
  if (
    (e.target as HTMLElement)?.closest(
      "input,select,textarea,[contenteditable]",
    ) &&
    !(id === "save" && (e.ctrlKey || e.metaKey))
  )
    return;
  if (id === "hand") {
    hand.value = true;
    e.preventDefault();
    return;
  }
  const delta = moves[id];
  e.preventDefault();
  if (delta) {
    if (!a.value || a.value.locked) return;
    remember();
    const step = e.shiftKey ? 10 : 1;
    move(a.value.x + step * delta[0], a.value.y + step * delta[1]);
    return;
  }
  if (e.repeat && !["zoomIn", "zoomOut"].includes(id)) return;
  const actions: Partial<Record<Action, () => unknown>> = {
    save: saveProject,
    open: openProject,
    import: () => importFile.value?.click(),
    asset: () => assetPicker.value?.click(),
    settings: () => (panel.value = "快捷键设置"),
    preview: () => (panel.value = "界面预览"),
    export: () => (panel.value = "导出"),
    fit: () => resetView(),
    actual: () => resetView(true),
    zoomIn: () => scaleView(0.25),
    zoomOut: () => scaleView(-0.25),
    undo: () => travel(),
    redo: () => travel(false),
    redoAlt: () => travel(false),
    paste,
    copy: () => copyLayer(),
    cut: () => copyLayer(true),
    duplicate,
    remove,
    up: () => reorder(1),
    down: () => reorder(-1),
    hide: () => toggle("hidden"),
    lock: () => toggle("locked"),
  };
  if (
    a.value ||
    ![
      "up",
      "down",
      "hide",
      "lock",
      "duplicate",
      "copy",
      "cut",
      "remove",
    ].includes(id)
  )
    actions[id]?.();
  dismiss();
};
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
  if (file.size > 6 * 1024 * 1024) throw Error("界面文件或工程不能超过 6 MiB");
  const data: Assets = {};
  let project: Project;
  if (/\.pproj$/i.test(file.name)) {
    const zip = await JSZip.loadAsync(file);
    const entry = zip.file("project.json");
    if (!entry) throw Error("工程缺少 project.json");
    project = validate(JSON.parse(await entry.async("string")));
    for (const path of assetPaths(project)) {
      const asset = zip.file("assets/" + path);
      if (asset) data[path] = await asset.async("uint8array");
    }
  } else if (/\.json$/i.test(file.name))
    project = validate(JSON.parse(await file.text()));
  else if (/\.txt$/i.test(file.name))
    project = importUI(await file.text(), file.name.slice(0, -4));
  else throw Error("支持 .pproj、.json 和界面 .txt");
  if (!canReplace()) return;
  load(project, data);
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
async function saveProject() {
  if (saving.value) return;
  saving.value = true;
  try {
    validate(p.value);
    const data = snapshot(),
      name = filename() + ".pproj";
    let target = handle;
    const zip = pack(new JSZip(), p.value, assets, "assets/");
    if (!target && dialogs.showSaveFilePicker) {
      target = await dialogs.showSaveFilePicker({
        types,
        suggestedName: name,
        excludeAcceptAllOption: true,
      });
    }
    const blob = await zip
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
const slots = computed(() =>
  Array.from({ length: 8 }, (_, n) => {
    try {
      attach(config.value, n);
      return { n, available: true };
    } catch {
      return { n, available: false };
    }
  }),
);
watch(slots, (items) => {
  if (!items[id.value]?.available)
    id.value = items.find((s) => s.available)?.n ?? -1;
});
const cardInfo = computed(() => {
  const paths = [...assetPaths(p.value)];
  const missing = paths.filter((path) => !Object.hasOwn(assets, path));
  const bytes = paths.reduce((n, path) => n + (assets[path]?.length ?? 0), 0);
  let error = "";
  try {
    compile(p.value);
    if (id.value < 0)
      throw Error("没有可用的界面编号。请先在原配置中腾出一个编号。");
    if (new Blob([attach(config.value, id.value)]).size > 65536)
      throw Error("配置超过 64 KiB");
  } catch (e) {
    error = e instanceof Error ? e.message : String(e);
  }
  return {
    visible: p.value.layers.filter((l) => !l.hidden).length,
    count: paths.length - missing.length,
    missing,
    bytes,
    error,
  };
});
const deployed = ref(-1),
  deployStatus = ref(""),
  target = ref(-1),
  previousSlots = ref<number[]>([]),
  canvasSnapshot = ref<{base:string; old?:string; slot:number}>();
async function exportSnapshot() {
  if (!canvasSnapshot.value) return;
  const {base,old,slot} = canvasSnapshot.value;
  const zip = new JSZip().file("config.txt", base);
  if (old !== undefined) zip.file("ui/web" + slot + ".txt", old);
  download(await zip.generateAsync({type:"blob"}),"PlugPet-before-web"+slot+"-"+Date.now()+".zip");
}
const backupStatus = ref("");
async function backupDevice() {
  if (transfer.value || busy.value || !connected.value) return;
  transfer.value = true;
  backupStatus.value = "正在读取设备配置…";
  try {
    const raw = await readDevice(ask,n => backupStatus.value = "正在读取设备配置 " + n + "%");
    download(new Blob([raw],{type:"text/plain"}),"device-backup.txt");
    backupStatus.value = "已请求下载 device-backup.txt，请查看浏览器下载记录。";
  } catch(e) {
    backupStatus.value = "备份失败 · " + String(e);
  } finally {
    transfer.value = false;
    toast(backupStatus.value);
  }
}
watch(panel, () => {
  deployed.value = -1;
  deployStatus.value = "";
  target.value = -1;
  previousSlots.value = [];
});
async function scanWebSlots() {
  if (transfer.value) return;
  transfer.value = true;
  try {
    const base = await readDevice(
      ask,
      (n) => (deployStatus.value = "读取设备配置 " + n + "%"),
    );
    previousSlots.value = webSlots(base);
    target.value = -1;
    deployStatus.value = previousSlots.value.length
      ? "在目标界面中选择要更新的 web 编号。"
      : "没有可更新的 WebUI 界面。";
  } catch (e) {
    deployStatus.value = String(e);
  } finally {
    transfer.value = false;
  }
}
async function deploy() {
  deployed.value = -1;
  if (!connected.value || transfer.value) return;
  transfer.value = true;
  try {
    deployStatus.value = "正在读取设备配置…";
    const ui = compile(p.value);
    const base = await readDevice(
      ask,
      (n) => (deployStatus.value = "读取设备配置 " + n + "%"),
    );
    previousSlots.value = webSlots(base);
    const replace = target.value >= 0;
    if (replace && !previousSlots.value.includes(target.value))
      throw Error("所选界面已变更，请重新选择。");
    const slot = replace
      ? target.value
      : Array.from({ length: 8 }, (_, i) => i).find((i) => {
          try {
            attach(base, i);
            return true;
          } catch {
            return false;
          }
        });
    if (slot === undefined)
      throw Error("编号已满。请选择已有的 WebUI 界面进行更新。");
    const next = replace ? base : attach(base, slot);
    if (new Blob([next]).size > 65536) throw Error("配置超过 64 KiB");
    const old = replace
      ? await readDevice(
          ask,
          (n) => (deployStatus.value = "读取原界面 " + n + "%"),
          slot,
        )
      : undefined;
    const missing = new Set<string>();
    const paths = new Set(
      p.value.layers
        .filter((l) => !l.hidden && l.kind === "image")
        .map((l) => l.text),
    );
    for (const path of paths) {
      deployStatus.value = "检查图片 " + path;
      const hash = Object.hasOwn(assets, path) ? crc(assets[path]) : "-";
      try {
        await ask("cfg:image," + hash + "," + path);
      } catch (e) {
        if (!String(e).endsWith(":image") && !String(e).endsWith("：image"))
          throw e;
        missing.add(path);
      }
    }
    if (missing.size) {
      const zip = new JSZip();
      for (const path of missing)
        if (Object.hasOwn(assets, path)) zip.file(path, assets[path]);
      if (Object.keys(zip.files).length)
        download(
          await zip.generateAsync({ type: "blob" }),
          filename() + "-images.zip",
        );
      throw Error(
        "请先用读卡器将缺少或不同的图片合并到卡根目录，再重试。内嵌图片已打包，外部图片需自行复制。" +
          [...missing].join("、"),
      );
    }
    if (old === ui) {
      deployed.value = slot;
      deployStatus.value = "界面内容相同，无需写入。显示指令 su:" + slot;
      return;
    }
    if (
      !confirm(
        (replace ? "更新" : "新增") +
          "设备界面 " +
          slot +
          "（ui/web" +
          slot +
          ".txt）？重载可能中断当前动画。写入前的内容可在本页手动下载。",
      )
    ) {
      deployStatus.value = "已取消，设备未更改。";
      return;
    }
    canvasSnapshot.value = {base, old, slot};
    await writeCanvas(
      ui,
      ask,
      (n) => (deployStatus.value = "写入界面 " + n + "%"),
      slot,
      base,
      old,
    );
    const check = await readDevice(
      ask,
      (n) => (deployStatus.value = "校验配置 " + n + "%"),
    );
    if (
      check !== next ||
      (await readDevice(
        ask,
        (n) => (deployStatus.value = "校验界面 " + n + "%"),
        slot,
      )) !== ui
    )
      throw Error("回读内容不一致，请检查设备和备份，勿重复提交。");
    deployed.value = slot;
    if (hasConfig.value && config.value === base) config.value = check;
    previousSlots.value = webSlots(check);
    target.value = slot;
    deployStatus.value =
      "已写入并校验 web" +
      slot +
      "。请在工作区重新读取配置。显示指令 su:" +
      slot;
  } catch (e) {
    deployStatus.value = String(e)
      .replace(/：session$/, "：请更新支持增量导出的固件，或使用 TF 卡资源包")
      .replace(/：changed$/, "：卡上文件已更改，请重新读取")
      .replace(/：occupied$/, "：文件已存在或编号被占用，请检查卡上同名文件");
  } finally {
    transfer.value = false;
  }
}
async function exportCard() {
  try {
    const zip = pack(new JSZip(), p.value, assets);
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
const logFilter = ref("");
const frozen = ref<string[] | null>(null);
const visibleLines = computed(() => {
  const term = logFilter.value.trim().toLowerCase();
  return (frozen.value ?? lines.value).filter(line => !term || line.toLowerCase().includes(term)).reverse();
});
async function copyLog() {
  try {
    await navigator.clipboard.writeText(visibleLines.value.join("\n"));
    toast("已复制当前日志");
  } catch { toast("无法访问剪贴板，请选择日志手动复制"); }
}
let port: any, reader: any;
const ports = ref<Port[]>([]),
  selectedPort = ref(""),
  verifiedPort = ref(localStorage.getItem("plugpet.serial.verified") || ""),
  shared = ref(""),
  bridgeStatus = ref(""),
  identified = ref(false);
async function scan() {
  try {
    const data = await bridge<{ ports: Port[] }>("ports");
    ports.value = data.ports;
    selectedPort.value = preferredPort(data.ports, verifiedPort.value);
    bridgeStatus.value = data.ports.length ? "" : "没有检测到串口";
  } catch (e) {
    ports.value = [];
    selectedPort.value = "";
    bridgeStatus.value = String(e);
  }
}
watch(panel, (p) => {
  if (p !== "设备串口") returnAfterConnect = "";
  if (p === "设备串口" && localHost && !connected.value) void scan();
});
const transfer = ref(false);
const reportBoot = ref("");
const clockStatus = ref("等待设备应答"), syncing = ref(false);
let clockTimer = 0, nextSync = 0, probes = 0;
let expectedTime = "", timeAck = false, refreshAck = false;

async function syncClock() {
  if (ntpActive.value) return;
  if (!connected.value || transfer.value || syncing.value || port.writable.locked) return;
  const session = port;
  syncing.value = true;
  nextSync = Date.now() + 30 * 60_000;
  clockStatus.value = "正在同步电脑时间…";
  const now = new Date();
  const parts = [now.getFullYear(), now.getMonth()+1, now.getDate(),
    now.getHours(), now.getMinutes(), now.getSeconds()];
  const padded = parts.map(n => String(n).padStart(2, "0"));
  expectedTime = padded.slice(0,3).join("-") + " " + padded.slice(3).join(":");
  timeAck = refreshAck = false;
  try {
    await send("cn:rtc," + parts.join(","));
    if (session !== port || !connected.value || transfer.value) return;
    await send("ef:1,rtc");
    for (let i = 0; i < 30 && session === port && !(timeAck && refreshAck); i++)
      await new Promise(resolve => setTimeout(resolve, 100));
    if (session === port && !ntpActive.value)
      clockStatus.value = timeAck && refreshAck ? "设备已确认 · " + expectedTime
        : timeAck ? "时间已设置，刷新未确认" : "设备未确认校时，请重试";
  } catch {
    if (session === port) clockStatus.value = "同步失败，请重试";
  } finally {
    if (session === port) syncing.value = false;
  }
}
function clockTick() {
  if (!connected.value || transfer.value || syncing.value || port.writable.locked) return;
  if (!identified.value) {
    if (probes++ < 5) void send("cn:esp").catch(() => {});
  } else if (Date.now() >= nextSync) void syncClock();
}
onUnmounted(() => clearInterval(clockTimer));
import {
  readDevice,
  webSlots,
  writeCanvas,
  crc,
  ConfigTimeout,
  ConfigDeviceError,
  configReply,
  matchesReply,
} from "./workspace";
let reply: ((s: string) => void) | undefined;
function ask(s: string): Promise<string> {
  return new Promise((resolve, reject) => {
    if (reply || !connected.value) return reject(Error("串口忙或未连接"));
    const [op, offset] = s.split(",");
    const stage =
      op === "cfg:image"
        ? "检查图片"
        : op === "cfg:webread"
          ? "回读界面"
          : op === "cfg:web"
            ? "准备写入界面"
            : op === "cfg:read" || op === "cfg:pluginread"
              ? "读取配置，偏移 " + offset
              : op === "cfg:data"
                ? "发送配置，偏移 " + offset
                : op === "cfg:end"
                  ? "提交配置"
                  : "准备写入";
    let timeout: number | undefined;
    let settled = false;
    function finish(value: string, error?: unknown) {
      if (settled) return;
      settled = true;
      clearTimeout(timeout);
      reply = undefined;
      if (error) reject(error);
      else if (
        (op === "cfg:read" || op === "cfg:webread" || op === "cfg:pluginread") &&
        value === "cfg:err,offset"
      )
        resolve(value);
      else if (value.startsWith("cfg:err,"))
        reject(new ConfigDeviceError(stage, value.slice(8)));
      else resolve(value);
    }
    const sent = send(s);
    reply = (line) => {
      if (!matchesReply(s, line)) return;
      sent.then(
        () => finish(line),
        () => {},
      );
    };
    sent.then(
      () => {
        if (settled) return;
        timeout = window.setTimeout(
          () => {
            const hint =
              op === "cfg:end"
                ? "请先回读确认是否已写入"
                : identified.value
                  ? "已收到设备握手。若 Monitor 正在运行，请暂停高频插件并核对固件是否支持 " +
                    op +
                    " 及串口回包"
                  : "未收到 bk:esp，请核对串口并发送 cn:esp";
            finish("", new ConfigTimeout(stage + " 超时。" + hint));
          },
          op === "cfg:end" ? 20000 : 6000,
        );
      },
      (err) => finish("", err),
    );
  });
}
import { sample } from "./touch";
const touchSample = ref<ReturnType<typeof sample>>();
let touchTimeout: number;
function log(s: string) {
  if (s.startsWith("net:")) {
    network.value?.receive(s);
    if (s.startsWith("net:state,") || s === "net:time,sntp") {
      ntpActive.value = s === "net:time,sntp" || s.split(",")[8] === "1";
      if (s.startsWith("net:state,")) firmwareVersion.value = s.split(",")[10] || "";
      if (ntpActive.value) clockStatus.value = "已使用网络时间";
    }
  }
  if (/net:(join|pair),/.test(s)) return;
  const offset = s.indexOf("bk:touch,");
  const live =
    offset >= 0 && sample(s.slice(offset).replace(/\x1b\[[0-9;]*m/g, ""));
  if (live) {
    touchSample.value = live;
    clearTimeout(touchTimeout);
    touchTimeout = window.setTimeout(
      () => (touchSample.value = undefined),
      1800,
    );
    if (panel.value === "工作区") return;
  }
  if (
    (s === "→ cn:touch,channels" || s === "→ cn:touch") &&
    panel.value === "工作区"
  )
    return;
  if (!s.startsWith("→ ")) {
    if (s.endsWith("bk:esp")) {
      identified.value = true;
      if (/^COM\d+$/.test(shared.value) && verifiedPort.value !== shared.value) {
        verifiedPort.value = shared.value;
        localStorage.setItem("plugpet.serial.verified", shared.value);
      }
    }
    if (syncing.value && s.includes("RTC set: " + expectedTime)) timeAck = true;
    if (syncing.value && s.includes("RTC clock enabled")) refreshAck = true;
    if (s.startsWith("ESP-ROM:esp32s3")) {
      ntpActive.value = false;
      identified.value = false;
      probes = nextSync = 0;
      clockStatus.value = "设备重启，等待重新校时";
    }
  }
  const match = s.match(/^sd:boot,(\d+),(\d+),(\d+),(\d+)$/);
  if (match)
    reportBoot.value = `开机标志 ${match[1]} ms · 首帧 ${match[2]} ms · 缓存 ${match[3]} ms · 读取 ${match[4]} ms`;
  const packet = s.includes("cfg:") ? configReply(s) : undefined;
  if (reply && packet) {
    reply(packet);
    return;
  }
  if (s.includes("cfg:file,") || s.startsWith("→ cfg:data,")) return;
  lines.value = [...lines.value.slice(-149), s];
}
const terminalInput = ref<HTMLInputElement>();
const recentCommands: string[] = [];
let historyAt = 0, unsent = "";
function recall(step: number) {
  if (!recentCommands.length) return;
  if (historyAt === recentCommands.length) unsent = command.value;
  historyAt = Math.max(0, Math.min(recentCommands.length, historyAt + step));
  command.value = recentCommands[historyAt] ?? unsent;
}
function fillCommand(line: string) {
  command.value = line;
  historyAt = recentCommands.length;
  terminalInput.value?.focus();
}
async function submitLine() {
  const line = command.value.trim();
  if (!line || !connected.value) return;
  await send(line);
  // Keep terminal history in memory only. Skip provisioning and credential commands.
  if (/^(?:cn|sa|su|pl|ul|ev|sd|ml|clr):/i.test(line) && recentCommands[recentCommands.length - 1] !== line) {
    recentCommands.push(line);
    if (recentCommands.length > 50) recentCommands.shift();
  }
  historyAt = recentCommands.length;
  if (command.value.trim() === line) terminalInput.value?.select();
}
async function send(s: string) {
  if (!connected.value || !s.trim()) return;
  const writer = port.writable.getWriter();
  try {
    await writer.write(new TextEncoder().encode(s.trim() + "\n"));
    log("→ " + s);
  } catch (err) {
    if (transfer.value || panel.value === "工作区" || s.startsWith("net:")) throw err;
    toast(err);
  } finally {
    writer.releaseLock();
  }
}
async function connect(com = "", ip = "") {
  if (busy.value) return;
  if (connected.value) {
    await reader.cancel();
    return;
  }
  const serial = (navigator as any).serial;
  if (!ip && !com && !serial)
    return toast("请在支持 Web Serial 的 Chrome 或 Edge 中打开");
  busy.value = true;
  try {
    port = ip ? await wirelessPort(ip) : com ? await sharedPort(com) : await serial.requestPort();
    shared.value = ip ? "Wi-Fi " + ip : com;
    identified.value = false;
    reportBoot.value = "";
    if (!com && !ip) await port.open({ baudRate: 115200 });
    reader = port.readable.getReader();
    connected.value = true;
    clockStatus.value = "等待设备应答";
    probes = nextSync = 0;
    clockTimer = window.setInterval(clockTick, 2000);
    busy.value = false;
    const decoder = new TextDecoder();
    let tail = "";
    await send("cn:esp");
    if (returnAfterConnect && panel.value === "设备串口")
      panel.value = returnAfterConnect;
    while (true) {
      const { done, value } = await reader.read();
      if (done) break;
      const parts = (tail + decoder.decode(value, { stream: true })).split(
        /\r?\n/,
      );
      tail = parts.pop()!.slice(-4096);
      parts.forEach(line => log(line.replace(/\r+$/, "")));
    }
  } catch (err) {
    toast(err);
  } finally {
    busy.value = true;
    connected.value = false;
    backupStatus.value = "";
    ntpActive.value = false;
    clearInterval(clockTimer);
    syncing.value = false;
    touchSample.value = undefined;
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
  <header class="topbar">
    <button class="fold" :aria-expanded="!collapsed" :title="collapsed ? '展开导航' : '收起导航'" @click="collapsed = !collapsed"><PanelLeft /></button>
    <b class="brand"
      ><img :src="appIcon" width="34" height="34" alt="" /> PlugPet</b
    >
    <div v-if="toolPage" class="pageName">
      {{ toolPage.label }}
    </div>
    <div v-show="!toolPage" class="projectTools">
      <button title="空白工程" aria-label="空白工程" @click="newProject">
        <FilePlus2 />
      </button>
      <button :title="tip('open')" aria-label="打开工程" @click="openProject">
        <FolderOpen />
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
        :title="tip('import')"
        aria-label="导入工程"
        @click="importFile?.click()"
      >
        <FileInput />
      </button>
      <button
        :title="tip('save')"
        aria-label="保存工程"
        :disabled="saving"
        @click="saveProject()"
      >
        <Save />
      </button>
      <button
        :title="tip('settings')"
        aria-label="快捷键设置"
        @click="panel = '快捷键设置'"
      >
        <Keyboard />
      </button>
    </div>
    <span class="grow"></span>
    <button
      v-if="!toolPage"
      title="如何将画布导出到 ESP32"
      aria-label="如何将画布导出到 ESP32"
      @click="panel = '如何将画布导出到 ESP32'"
    >
      <CircleHelp />
    </button>
    <button
      :title="dark ? '切换浅色主题' : '切换深色主题'"
      :aria-label="dark ? '切换浅色主题' : '切换深色主题'"
      @click="dark = !dark"
    >
      <Sun v-if="dark" /><Moon v-else />
    </button>
    <button
      v-if="panel !== '设备串口'"
      class="deviceBadge"
      :class="{ linked: connected }"
      :disabled="transfer"
      @click="connected ? navigate('设备串口') : requestConnection()"
      :title="connected ? '打开串口终端' : '连接 ESP32'"
    >
      <i /><span>{{ connected ? shared || "Web Serial" : "连接设备" }}</span>
    </button>
    <template v-if="!toolPage"
      ><button
        class="outline"
        :title="tip('preview')"
        @click="panel = '界面预览'"
      >
        <Play />预览
      </button>
      <button class="primary" :title="tip('export')" @click="panel = '导出'">
        <Download />导出
      </button>
    </template>
  </header>
  <div class="studioFrame" :class="{collapsed}">
    <div class="destinations" role="navigation" aria-label="主导航">
      <template v-for="(d, index) in destinations" :key="d.key">
      <span v-if="index===0 || index===3" class="groupName">{{index===0?'设计与配置':'设备与连接'}}</span>
      <button class="route" :title="d.label"
        :aria-label="d.label"
        :aria-current="(toolPage?.key ?? '') === d.key ? 'page' : undefined"
        :disabled="transfer"
        @click="navigate(d.key)"
      >
        <component :is="d.icon" /><span>{{ d.label }}</span>
        <i
          v-if="(d.key === '插件管理' && manager?.unsaved) || (d.key === '网络与系统' && available)"
          :title="d.key === '插件管理' ? '有未保存的插件设置' : 'WebUI 有更新'"
        ></i>
      </button>
      </template>
      <div class="grow"></div>
      <button class="boardMark" title="检查 WebUI 更新" :disabled="transfer" @click="navigate('网络与系统'); nextTick(() => network?.jump('web'))"><Cpu /><span>WebUI {{ webVersion }}</span></button>
    </div>
    <main v-show="!toolPage" :class="{ showProperties }">
      <div class="inspectorSwitch" role="group" aria-label="编辑面板">
        <button :aria-pressed="!showProperties" @click="showProperties = false"><Layers />图层</button>
        <button :aria-pressed="showProperties" @click="showProperties = true"><SlidersHorizontal />属性</button>
      </div>
      <aside class="layerPanel">
        <h3>
          <Layers />图层 <small>{{ p.layers.length }} / 24</small
          ><span class="grow"></span
          ><input
            hidden
            multiple
            ref="assetPicker"
            type="file"
            accept=".espimg,.png,.jpg,.jpeg,.webp,.gif,.bmp"
            @change="pickAssets($event)"
          />
          <button
            aria-label="导入素材"
            :title="tip('asset')"
            @click="assetPicker?.click()"
          >
            <ImagePlus />
          </button>
          <button @click="sel = -1" title="画布设置">
            <SlidersHorizontal />
          </button>
        </h3>
        <div class="searchLayers">
          <Search /><input
            v-model="search"
            aria-label="搜索图层"
            placeholder="搜索名称或组件类型"
            @keydown.esc.stop="search = ''"
          />
          <button v-if="search" title="清空搜索" @click="search = ''">
            <X />
          </button>
        </div>
        <div
          class="list"
          ref="layerList"
          @dragover.prevent
          @drop.prevent="dropLayer"
          @dragleave="
            !layerList?.contains($event.relatedTarget as Node | null) &&
            (dropAt = -1)
          "
          @contextmenu="context($event)"
        >
          <div
            v-for="{ item, i } in stack"
            :key="i"
            class="row"
            @contextmenu.stop="context($event, i)"
            :class="{
              active: sel === i,
              dragging: dragging === i,
              above: dropAt === i && dropAbove,
              below: dropAt === i && !dropAbove,
            }"
            :draggable="!item.locked && renaming < 0"
            @dragstart="beginSort($event, i)"
            @dragover.prevent="overRow($event, i)"
            @dragend="endSort"
            @dblclick="rename(i)"
            @click="sel = i"
          >
            <GripVertical class="gripIcon" v-if="!item.locked" />
            <img
              v-if="item.kind === 'image' && pictures[item.text]"
              class="thumb"
              draggable="false"
              :src="pictures[item.text]"
              alt=""
            />
            <component v-else :is="icons[item.kind]" />
            <input
              v-if="renaming === i"
              class="rename"
              aria-label="重命名图层"
              v-model="renameText"
              maxlength="32"
              @keydown.enter.prevent="finishName"
              @keydown.esc.stop="renaming = -1"
              @blur="finishName"
              @contextmenu.stop
            />
            <span
              v-else
              class="grow"
              :title="item.name"
              :class="{ muted: item.hidden }"
              >{{ item.name }}</span><small
              v-if="item.bind"
              class="keyTag"
              :title="item.bind"
              >{{ triggerName(item.bind.split(",")[0]) }}</small
            >
            <button
              @click.stop="
                remember();
                item.locked = !item.locked;
              "
              @dblclick.stop
              title="锁定或解锁"
            >
              <Lock v-if="item.locked" /><Unlock v-else />
            </button>
            <button
              @click.stop="
                remember();
                item.hidden = !item.hidden;
              "
              @dblclick.stop
              title="显示或隐藏"
            >
              <EyeOff v-if="item.hidden" /><Eye v-else />
            </button>
          </div>
          <p v-if="!stack.length">
            {{ search ? "未找到匹配图层。" : "拖入图片，或从组件库添加图层。" }}
          </p>
        </div>
        <section class="library">
          <button
            class="libraryTitle"
            :aria-expanded="library"
            @click="library = !library"
          >
            组件库<span class="grow"></span
            ><ChevronDown v-if="library" /><ChevronUp v-else />
          </button>
          <div class="grid" v-show="library">
            <button v-for="k in kinds" class="tile" @click="add(make(k))">
              <component :is="icons[k]" />{{ names[k] }}<Plus />
            </button>
            <button
              class="tile assetTile"
              :title="tip('asset')"
              @click="assetPicker?.click()"
            >
              <ImagePlus />导入素材
            </button>
          </div>
        </section>
      </aside>
      <article>
        <nav aria-label="画布工具">
          <button
            :disabled="!undo.length"
            @click="travel()"
            :title="tip('undo')"
          >
            <Undo2 /></button
          ><button
            :disabled="!redo.length"
            @click="travel(false)"
            :title="tip('redo')"
          >
            <Redo2 /></button
          ><i></i
          ><input
            class="title"
            aria-label="工程名称"
            v-model="p.name"
            @focus="remember"
            maxlength="32"
          />
          <button
            title="8 像素网格"
            aria-label="网格"
            :aria-pressed="grid"
            :class="{ active: grid }"
            @click="grid = !grid"
          >
            <Grid2X2 />
          </button>
          <button
            title="吸附画布中心 · 按住 Alt 临时关闭"
            aria-label="中心吸附"
            :aria-pressed="snap"
            :class="{ active: snap }"
            @click="snap = !snap"
          >
            <Magnet />
          </button>
          <i></i>
          <button :title="tip('zoomOut')" @click="scaleView(-0.25)">
            <Minus />
          </button>
          <button
            class="zoomLevel"
            :title="tip('actual')"
            @click="resetView(true)"
          >
            {{ Math.round(zoom * 100) }}%
          </button>
          <button :title="tip('zoomIn')" @click="scaleView(0.25)">
            <Plus />
          </button>
          <button :title="tip('fit')" @click="resetView()"><Scan /></button>
        </nav>
        <div
          class="workspace"
          ref="viewport"
          @wheel="wheel"
          @pointerdown.capture="startPan"
          @dragover.prevent
          @drop.prevent="
            importAssets(Array.from($event.dataTransfer?.files || []))
          "
          @contextmenu="context($event)"
          :class="{ preview: panel === '界面预览', hand, panning }"
          @pointerdown.self="sel = -1"
        >
          <div
            class="wrap"
            :style="{
              width: 240 * displayScale + 'px',
              height: 240 * displayScale + 'px',
              transform:
                panel === '界面预览'
                  ? 'none'
                  : 'translate(' + panX + 'px,' + panY + 'px)',
            }"
          >
            <div
              class="canvas"
              :style="{
                background: p.bg,
                transform: 'scale(' + displayScale + ')',
              }"
              @pointerdown.self="sel = -1"
            >
              <div
                v-for="(l, i) in p.layers"
                :key="i"
                v-show="!l.hidden && !invisible.has(i)"
                @click="
                  panel === '界面预览' &&
                  l.bind &&
                  simulate(l.bind.split(',')[0])
                "
                class="layer"
                @contextmenu.stop="context($event, i)"
                :class="{ locked: l.locked, interactive: !!l.bind }"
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
                  borderRadius: ['label', 'arc', 'line', 'image'].includes(
                    l.kind,
                  )
                    ? 0
                    : l.radius + 'px',
                  transform: transformStyle(l),
                }"
                @pointerdown.stop="drag($event, i)"
              >
                <template v-if="l.kind === 'image'">
                  <img
                    v-if="pictures[l.text]?.startsWith?.('data:image/png')"
                    :src="pictures[l.text]"
                    draggable="false"
                    style="
                      width: 100%;
                      height: 100%;
                      image-rendering: pixelated;
                    "
                  />
                  <span
                    v-else
                    style="
                      background: #e2f4fa;
                      color: #075d79;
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
                      v-show="!part || previewAmount(l)"
                      :cx="l.w / 2"
                      :cy="l.h / 2"
                      :r="Math.max(0, (Math.min(l.w, l.h) - l.radius) / 2)"
                      pathLength="360"
                      :transform="'rotate(135 ' + l.w / 2 + ' ' + l.h / 2 + ')'"
                      :stroke="part ? l.color : l.bg"
                      :stroke-dasharray="(part ? previewAmount(l) * 2.7 : 270) + ' 360'"
                    />
                  </template>
                </svg>
                <span v-if="l.kind === 'label' || l.kind === 'button'">{{
                  previewText(l)
                }}</span>
                <div
                  v-if="l.kind === 'bar'"
                  :style="{
                    background: l.color,
                    width: previewAmount(l) + '%',
                    height: '100%',
                    marginRight: 'auto',
                    borderRadius: 'inherit',
                  }"
                ></div>
              </div>
            </div>
            <template v-if="!panel">
              <div
                v-if="grid"
                class="pixelGrid"
                :style="{ backgroundSize: 8 * zoom + 'px ' + 8 * zoom + 'px' }"
              ></div>
              <div v-if="guideX" class="guideX"></div>
              <div v-if="guideY" class="guideY"></div>
              <div
                v-if="a && !a.hidden"
                class="selectionBox"
                :class="{ fixed: a.locked }"
                :style="{
                  left: a.x * zoom + 'px',
                  top: a.y * zoom + 'px',
                  width: a.w * zoom + 'px',
                  height: a.h * zoom + 'px',
                  transform: transformStyle(a),
                }"
              >
                <template v-if="!a.locked">
                  <div
                    v-for="corner in corners"
                    :key="corner"
                    class="grip"
                    :class="corner"
                    title="拖动调整尺寸 · Shift 保持比例"
                    @pointerdown.stop="drag($event, sel, corner)"
                  ></div>
                </template>
              </div>
            </template>
          </div>
          <div v-if="gesture" class="readout">{{ gesture }}</div>
          <div
            class="triggerPreview"
            v-if="panel === '界面预览' && activeTriggers.length"
          >
            <div>
              <button
                v-for="e in activeTriggers"
                @click="simulate(String(e.id))"
              >
                {{ e.label }}
              </button>
            </div>
            <span role="status">{{
              simulation || "点击绑定组件或按键模拟 · 不发送到设备"
            }}</span>
          </div>
          <button v-if="panel === '界面预览'" class="exit" @click="panel = ''">
            <X />退出预览
          </button>
        </div>
        <footer>
          <Check v-if="saved" /><AlertCircle v-else style="color: #db6853" />{{
            pendingDraft
              ? "保存草稿中…"
              : saved
                ? "本地草稿已保存"
                : "草稿失败，请保存工程"
          }}<span class="grow"
            >{{ dirty ? "● 有修改 · " : "" }}{{ savedFile }}</span
          >
          <span class="displaySpec"><Monitor /> ST7789 · 240 × 240</span>
        </footer>
      </article>
      <aside class="propertyPanel">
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
              <button
                :disabled="a.locked || sel === p.layers.length - 1"
                :title="tip('up')"
                @click="reorder(1)"
              >
                <ChevronUp /></button
              ><button
                :disabled="a.locked || sel === 0"
                :title="tip('down')"
                @click="reorder(-1)"
              >
                <ChevronDown /></button
              ><button title="创建副本" @click="duplicate">
                <Copy /></button
              ><button
                :title="tip('remove')"
                :disabled="a.locked"
                @click="remove"
              >
                <Trash2 />
              </button>
            </div>
          </section>
          <fieldset :disabled="a.locked">
            <section class="binding">
              <h3>事件绑定</h3>
              <label
                >触发按键<select
                  aria-label="触发按键"
                  :value="boundKey"
                  @change="setBinding('trigger', $event)"
                >
                  <option value="">不绑定</option>
                  <option v-for="event in triggers" :value="String(event.id)">
                    {{ event.label }}
                  </option>
                </select></label
              >
              <template v-if="a.bind">
                <label
                  >执行动作<select
                    aria-label="执行动作"
                    :value="boundKind"
                    @change="setBinding('action', $event)"
                  >
                    <option value="toggle">切换自身显隐</option>
                    <option value="sa">播放动画</option>
                    <option value="sa:stop">停止动画</option>
                    <option value="su">跳转界面</option>
                  </select></label
                >
                <label v-if="boundKind === 'sa' || boundKind === 'su'"
                  >{{ boundKind === "sa" ? "动画" : "界面" }}编号<select
                    aria-label="目标编号"
                    :value="boundCommand.split(':')[1]"
                    @change="setBinding('target', $event)"
                  >
                    <option
                      v-for="n in boundKind === 'sa' ? 16 : 8"
                      :value="String(n - 1)"
                    >
                      {{ n - 1 }}
                    </option>
                  </select></label
                >
                <p v-if="a.hidden">隐藏图层不会导出，绑定也不会生效。</p>
                <p v-else>界面显示时响应电容键。全局触摸事件仍会执行。</p>
                <p v-if="otherBindings && !a.hidden">
                  同键触发：{{ otherBindings }}
                </p>
                <p v-if="boundKind === 'sa'">动画会显示在当前界面上方。</p>
                <button
                  class="outline"
                  :disabled="a.hidden"
                  @click="previewBinding"
                >
                  模拟按键
                </button>
              </template>
            </section>
            <section>
              <h3>位置与尺寸</h3>
              <div class="alignTools" role="group" aria-label="相对画布对齐">
                <button
                  v-for="([title, icon], i) in alignments"
                  :key="title"
                  :title="title"
                  :aria-label="title"
                  @click="align(i)"
                >
                  <component :is="icon" />
                </button>
              </div>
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
            <section class="transformPanel">
              <h3><RotateCw />变换</h3>
              <div class="rotationRow">
                <label
                  >旋转角度
                  <span class="angleInput"
                    ><input
                      type="number"
                      min="0"
                      max="359"
                      step="1"
                      aria-label="旋转角度（度）"
                      :value="a.rotate"
                      @change="setRotate"
                    /><span>°</span></span
                  >
                </label>
                <button
                  type="button"
                  title="逆时针旋转 90°"
                  aria-label="逆时针旋转 90 度"
                  @click="turn(-90)"
                >
                  <RotateCcw />
                </button>
                <button
                  type="button"
                  title="顺时针旋转 90°"
                  aria-label="顺时针旋转 90 度"
                  @click="turn(90)"
                >
                  <RotateCw />
                </button>
              </div>
              <div class="mirrorActions" role="group" aria-label="镜像翻转">
                <button
                  type="button"
                  :class="{ active: a.mirror.includes('x') }"
                  :aria-pressed="a.mirror.includes('x')"
                  @click="toggleMirror('x')"
                >
                  <FlipHorizontal2 />左右翻转
                </button>
                <button
                  type="button"
                  :class="{ active: a.mirror.includes('y') }"
                  :aria-pressed="a.mirror.includes('y')"
                  @click="toggleMirror('y')"
                >
                  <FlipVertical2 />上下翻转
                </button>
              </div>
              <p>
                顺时针为正，绕控件中心旋转。可分别或同时翻转左右、上下，适合图标、按钮和进度条。
              </p>
            </section>
            <section v-if="canSignal(a.kind)" class="signalPanel">
              <h3>
                <span><Activity />信号</span>
                <button
                  type="button"
                  class="signalHelpToggle"
                  :aria-expanded="signalHelp"
                  title="什么是实时信号？"
                  @click="signalHelp = !signalHelp"
                >
                  <CircleHelp />{{ signalHelp ? "收起帮助" : "使用帮助" }}
                </button>
              </h3>
              <label class="signalSwitch" :class="{ checked: a.signal }">
                <input
                  type="checkbox"
                  :checked="!!a.signal"
                  :disabled="a.locked"
                  @change="toggleSignal"
                />
                <span>
                  <strong>使用实时信号</strong>
                  <small>由设备读数或时钟自动更新，无需手动填写数值</small>
                </span>
              </label>
              <div v-if="signalHelp" class="signalHelp" role="note">
                <strong>信号是设备提供的实时数据</strong>
                <p>
                  勾选后选择一种信号。进度条和圆弧会自动填充；文字与按钮可用
                  <code>{value}</code> 插入百分比、<code>{name}</code>
                  插入信号名。时间使用 <code>%H:%M:%S</code> 等格式。
                </p>
                <p>
                  信号由固件读取并显示，每秒刷新一次。画布中的数值是示意预览，实机显示以设备当前状态为准。
                </p>
              </div>
              <template v-if="a.signal">
                <div class="signalSearch">
                  <Search />
                  <input
                    v-model="signalSearch"
                    type="search"
                    placeholder="搜索名称、用途或关键词"
                    aria-label="搜索信号"
                    autocomplete="off"
                  />
                  <button
                    v-if="signalSearch"
                    type="button"
                    title="清除搜索"
                    aria-label="清除信号搜索"
                    @click="clearSignalSearch"
                  >
                    <X />
                  </button>
                </div>
                <div
                  class="signalOptions"
                  role="radiogroup"
                  aria-label="选择实时信号"
                >
                  <label
                    v-for="signal in availableSignals"
                    :key="signal.id"
                    class="signalOption"
                    :class="{ selected: a.signal === signal.id }"
                  >
                    <input
                      type="radio"
                      name="layer-signal"
                      :value="signal.id"
                      :checked="a.signal === signal.id"
                      @change="chooseSignal(signal.id)"
                    />
                    <span>
                      <strong>
                        {{ signal.name }}
                        <small>{{ signal.group }}</small>
                      </strong>
                      <em>{{ signal.description }}</em>
                    </span>
                  </label>
                </div>
                <p v-if="!availableSignals.length" class="signalEmpty">
                  没有匹配的信号。
                  <button type="button" @click="clearSignalSearch">清除搜索</button>
                </p>
                <p v-else-if="signalSearch" class="signalCount">
                  找到 {{ availableSignals.length }} 项信号
                </p>
              </template>
            </section>
            <section>
              <h3>外观</h3>
              <template v-if="a.kind === 'label' || a.kind === 'button'">
                <label v-if="a.signal" class="signalTemplate">
                  {{ a.signal === "clock" ? "时间格式" : "文字模板" }}
                  <input
                    v-model="a.text"
                    maxlength="80"
                    :aria-invalid="!!signalError"
                    @focus="remember"
                  />
                </label>
                <input
                  v-else
                  v-model="a.text"
                  aria-label="显示文字"
                  maxlength="80"
                  @focus="remember"
                />
                <p v-if="signalError" class="signalError" role="alert">
                  <AlertCircle />{{ signalError }}
                </p>
                <p v-else-if="a.signal" class="signalHint">
                  {{ signalTemplateHint(a.signal) }}
                </p>
                <p v-else-if="a.kind === 'label'">
                  显示固定文字，不随时间变化。
                </p>
                <label
                  >字号<select v-model="a.font" @focus="remember">
                    <option v-for="f in fonts" :value="f">{{ f }}</option>
                  </select></label
                ></template
              >
              <template v-if="a.kind === 'image'">
                <label class="outline replaceAsset"
                  >替换素材<input
                    type="file"
                    accept=".espimg,.gif,.png,.jpg,.jpeg,.webp,.bmp"
                    hidden
                    @change="pickAssets($event, true)"
                /></label>
                <input
                  :readonly="!!pictures[a.text]"
                  v-model="a.text"
                  placeholder="images/logo.espimg"
                  maxlength="80"
                  @focus="remember"
                />
                <p>
                  {{
                    pictures[a.text]
                      ? "素材已嵌入工程，将随资源包导出。"
                      : "外部路径，请另行复制卡内文件。"
                  }}
                </p>
              </template>
              <template v-if="a.kind === 'line'"
                ><input v-model="a.text" maxlength="80" @focus="remember" />
                <p>相对坐标，例如 2,2;30,20</p></template
              >
              <label
                v-if="(a.kind === 'bar' || a.kind === 'arc') && !a.signal"
                >进度<input
                  type="number"
                  :value="a.value"
                  @change="adjust('value', $event)"
              /></label>
              <p
                v-if="(a.kind === 'bar' || a.kind === 'arc') && a.signal"
                class="signalHint"
              >
                {{ signalTemplateHint(a.signal) }}
              </p>
              <label v-if="!['label', 'image'].includes(a.kind)"
                >{{ ["arc", "line"].includes(a.kind) ? "线宽" : "圆角"
                }}<input
                  type="number"
                  :value="a.radius"
                  @change="adjust('radius', $event)"
              /></label>
              <label v-if="!['rect', 'image'].includes(a.kind)"
                >前景<input
                  type="color"
                  v-model="a.color"
                  @click="remember"
                />{{ a.color }}</label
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
      v-show="panel === '工作区'"
      class="modal studio toolPage"
      aria-label="设备工作区"
    >
      <Workspace ref="workPage"
        :transferring="transfer" @backup="backupDevice"
        :wifi-ip="shared.startsWith('Wi-Fi ') ? shared.slice(6) : ''"
        :visible="panel === '工作区'"
        :live="touchSample"
        :connected="connected"
        :ask="ask"
        :send="send"
        @network="navigate('网络与系统'); nextTick(() => network?.jump('connect'))"
        @connect="localHost && !connected ? requestConnection() : connect()"
        @transfer="transfer = $event"
        :download="download"
        @use="
          config = $event;
          hasConfig = true;
          panel = '导出';
        "
      />
    </div>
    <div
      v-if="pluginsOpened"
      v-show="panel === '插件管理'"
      class="modal toolPage pluginsPage"
    >
      <PluginManager :visible="panel === '插件管理'" v-if="localHost" ref="manager" :ask="ask" :connected="connected"
        :link="shared || 'Web Serial'" :transferring="transfer || busy" @transfer="transfer = $event" />
      <div class="offlinePlugins" v-else>
        <Puzzle />
        <h2>连接本机插件服务</h2>
        <p>
          在运行 PP_Monitor 的电脑上启动
          <code>release/Start_WebUI.bat</code>，使用它打开的 127.0.0.1
          地址管理插件。
        </p>
        <p>本机连接支持 M/R 连线、参数编辑和托盘控制。</p>
      </div>
    </div>
    <Cast v-if="panel === '无线投屏'" :ip="shared.startsWith('Wi-Fi ') ? shared.slice(6) : ''" @network="navigate('网络与系统'); nextTick(() => network?.jump('connect'))" />
    <Storage :backup-status="backupStatus" :transferring="transfer" :busy="busy" :visible="panel === '备份与储存'" :connected="connected" :wifi-ip="shared.startsWith('Wi-Fi ') ? shared.slice(6) : ''" :wireless="shared.startsWith('Wi-Fi ')" :firmware="firmwareVersion" @backup="backupDevice" @network="navigate('网络与系统'); nextTick(() => network?.jump('connect'))" v-show="panel === '备份与储存'" />
    <Network :transferring="transfer" :port-name="shared" :wireless="shared.startsWith('Wi-Fi ')" :busy="busy" @wireless="connect('', $event)" @disconnect="connect()" ref="network" v-show="panel === '网络与系统'" :visible="panel === '网络与系统'"
      :connected="connected" :send="send" @connect="requestConnection" />
    <div v-if="panel === '设备串口'" class="modal toolPage serialPage">
      <div class="portCard">
        <h2><Usb />设备连接</h2>
        <div class="linkState" :class="{online:connected}" role="status">
          <strong>{{ connected ? shared || "Web Serial" : "未连接" }}</strong>
          <span>{{ connected ? identified ? "ESP32 已应答" : "等待设备握手" : "选择串口或连接已配对的设备" }}</span>
        </div>

        <template v-if="localHost && !connected">
          <div class="actions" style="margin-top: 14px">
            <select
              aria-label="共享串口"
              style="flex: 1"
              v-model="selectedPort"
            >
              <option v-if="!ports.length" value="" disabled>未检测到串口</option>
              <option v-for="p in ports" :value="p.name">
                {{ p.name }}{{ p.name === verifiedPort ? " · 上次连接" : "" }}{{ p.shared ? " · 已共享" : "" }}
              </option>
            </select>
            <button @click="scan" :disabled="busy">刷新串口</button>
            <button
              class="primary"
              @click="connect(selectedPort)"
              :disabled="busy || !selectedPort"
            >
              共享连接
            </button>
          </div>
          <p>
            {{ bridgeStatus || "推荐使用共享连接，可与 PP_Monitor 同时运行。" }}
          </p>
        </template>

        <button v-if="!connected" class="wirelessShortcut" :disabled="busy"
          @click="navigate('网络与系统'); nextTick(() => network?.jump('connect'))"><Wifi />无线连接</button>
        <button v-if="connected && !ntpActive" :disabled="syncing || transfer" @click="syncClock">
          {{ syncing ? "同步中…" : "同步电脑时间" }}
        </button>
        <p v-if="connected">{{ clockStatus }} · 连接后自动校时，每 30 分钟同步</p>
        <button class="outline" :disabled="busy" @click="connect()">
          {{ shared.startsWith('Wi-Fi ') ? "断开无线" : connected ? "断开串口" : "Web Serial 直连 · 115200" }}
        </button>
        <p v-if="!connected">
          Web Serial 直连需要独占端口。仅直连时需退出 Monitor。
        </p>
      </div>
      <div class="logCard">
        <h2><Terminal />串口日志 <span class="grow"></span><small>{{ frozen ? "已暂停显示" : "最新在前" }} · {{ visibleLines.length }} 行</small></h2>
        <div class="logTools">
          <input type="search" v-model="logFilter" placeholder="筛选日志" aria-label="筛选日志" />
          <button :aria-pressed="!!frozen" @click="frozen = frozen ? null : lines.slice()">{{ frozen ? "恢复显示" : "暂停显示" }}</button>
          <button :disabled="!visibleLines.length" @click="copyLog">复制结果</button>
        </div>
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
              frozen = null;
              reportBoot = '';
            "
          >
            清空日志
          </button>
        </div>
        <p v-if="reportBoot">{{ reportBoot }}</p>
        <pre class="logView" tabindex="0" aria-label="日志内容"><span v-if="!visibleLines.length">{{ logFilter ? "没有匹配的日志" : frozen ? "已暂停显示，仍在接收数据" : "等待设备返回数据…" }}</span><span v-for="(line,i) in visibleLines" :key="i" :class="{outgoing:line.startsWith('→')}">{{ line }}</span></pre>
        <div class="actions">
          <button
            v-for="(title, cmd) in {'cn:esp':'握手', 'sa:list':'动画列表', 'sa:stop':'停止动画', 'ev:12':'开机事件'}"
            :title="cmd" @click="fillCommand(cmd)"
          >
            {{ title }} <code>{{ cmd }}</code>
          </button>
        </div>
        <form class="sendLine" @submit.prevent="submitLine">
          <input ref="terminalInput" aria-label="串口指令" placeholder="Enter 发送，↑ ↓ 切换历史指令" title="↑ ↓ 切换历史指令" v-model="command" @keydown.up.prevent="recall(-1)" @keydown.down.prevent="recall(1)" @input="historyAt = recentCommands.length" /><button
            class="primary"
            :disabled="!connected || !command.trim()"
          >
            发送
          </button>
        </form>
      </div>
    </div>
  </div>
  <div
    class="shade"
    v-if="panel && panel !== '界面预览' && !toolPage"
    @click.self="closePanel"
  >
    <div
      class="modal"
      :style="panel === '快捷键设置' ? { width: 'min(770px,95vw)' } : {}"
    >
      <h3>
        {{ panel }}<span class="grow"></span
        ><button :disabled="transfer" @click="closePanel"><X /></button>
      </h3>
      <Shortcuts
        v-if="panel === '快捷键设置'"
        :keys="keys"
        @apply="
          keys = $event;
          panel = '';
          toast('快捷键已保存');
        "
      />
      <div v-else-if="panel === '如何将画布导出到 ESP32'" class="exportGuide">
        <p>
          推荐使用串口增量更新。首次使用请升级固件，插入带 config.txt 的 TF 卡。
        </p>
        <ol>
          <li>
            <strong>连接设备并打开「导出」</strong>
            <p>
              新增时自动分配空闲编号。修改已有画布时，点击「读取界面列表」，选择更新对应的
              web 编号。
            </p>
          </li>
          <li>
            <strong>点击「增量写入」</strong>
            <p>
              如需备份，可在写入后手动下载写入前的内容。若提示缺图，先把图片包解压合并到卡根目录，补齐外部图片后重试。
            </p>
          </li>
          <li>
            <strong>在设备上查看</strong>
            <p>校验通过后点击「显示」，再到工作区读取最新设备配置。</p>
          </li>
        </ol>
        <details>
          <summary>旧固件或新卡 · 使用读卡器导出</summary>
          <ol>
            <li>
              <strong>保留原有配置</strong>
              <p>
                先备份 TF 卡。点击「导出」，在「TF 卡资源包」中选择卡根目录的
                config.txt。新卡可跳过这一步。
              </p>
            </li>
            <li>
              <strong>下载资源包</strong>
              <p>
                选一个空闲的界面编号（0–7），记下编号并点击「下载资源包」。只有可见图层会导出。
              </p>
            </li>
            <li>
              <strong>复制到卡根目录</strong>
              <p>
                先把 ZIP 解压到空文件夹，再将里面的 config.txt、ui
                和随包图片合并到卡根目录。保留其他文件，补齐提示缺少的外部图片。
              </p>
            </li>
            <li>
              <strong>在 ESP32 上显示</strong>
              <p>
                断电插卡后重新上电。连接设备，打开左侧「串口终端」。例如编号为
                7，就发送 <code>su:7</code>。请将 7 换成你选的编号。
              </p>
            </li>
          </ol>
        </details>
        <div class="actions">
          <button class="outline" @click="panel = '设备串口'">
            <Terminal />串口终端</button
          ><button class="primary" @click="panel = '导出'">
            <Download />前往导出
          </button>
        </div>
      </div>
      <fieldset v-else :disabled="transfer">
        <div class="actions">
          <button @click="exportFile('txt')"><Download />界面 TXT</button>
          <button @click="exportFile('json')"><Download />工程 JSON</button>
        </div>
        <p>
          TXT 仅导出可见组件。JSON 只保留图层和属性。携带图片请保存 .pproj
          或下载资源包。
        </p>
        <fieldset :disabled="transfer" class="increment">
          <h3>增量更新到 ESP32</h3>
          <p>
            读取卡上配置，写入后可手动下载写入前的内容。只发送界面文本，新增时自动追加索引。需要支持增量更新的固件和
            TF 卡。
          </p>
          <label
            >目标界面<select v-model="target">
              <option :value="-1">自动分配空闲编号</option>
              <option v-for="n in previousSlots" :value="n">
                更新 web{{ n }}
              </option>
            </select></label
          >
          <div class="actions">
            <button
              v-if="!connected"
              class="primary"
              @click="requestConnection"
            >
              <Usb />连接设备
            </button>
            <template v-else>
              <button @click="scanWebSlots">读取界面列表</button>
              <button class="primary" @click="deploy">
                <Upload />增量写入
              </button>
            </template>
          </div>
          <p v-if="deployStatus" role="status" style="overflow-wrap: anywhere">
            {{ deployStatus }}
          </p>
          <button
            class="outline"
            v-if="deployed >= 0 && connected"
            @click="send('su:' + deployed)"
          >
            <Monitor />显示 web{{ deployed }}
          </button>
          <button v-if="canvasSnapshot" @click="exportSnapshot">
            <Download />下载写入前的 web{{ canvasSnapshot.slot }} 备份
          </button>
        </fieldset>
        <details class="cardFallback">
          <summary>TF 卡资源包 · 离线导出</summary>
          <p>
            选择原有 config.txt
            以保留动画、事件和其他配置。下载后先解压到空目录检查，再合并到卡根目录。
          </p>
          <input type="file" accept=".txt" @change="read($event)" />
          <p v-if="!hasConfig">
            未导入配置时只生成新卡示例，请勿覆盖已有配置。
          </p>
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
              <option v-if="id < 0" :value="-1" disabled>已满</option>
              <option
                v-for="slot in slots"
                :value="slot.n"
                :disabled="!slot.available"
              >
                {{ slot.n }} · {{ slot.available ? "可用" : "已占用" }}
              </option>
            </select></label
          >
          <div class="cardInfo">
            <strong
              >{{ cardInfo.visible }} 个可见图层 ·
              {{ cardInfo.count }} 张内嵌图片</strong
            >
            <span>图片合计 {{ (cardInfo.bytes / 1024).toFixed(1) }} KiB</span>
            <div v-if="cardInfo.missing.length" class="warning">
              以下图片需另行复制到 TF 卡
              <code v-for="path in cardInfo.missing">{{ path }}</code>
            </div>
            <div v-if="cardInfo.error" role="alert" class="warning">
              {{ cardInfo.error }}
            </div>
          </div>
          <p v-if="!cardInfo.error">
            包含 config.txt 与 ui/web{{ id }}.txt。显示指令 su:{{
              id
            }}。在控件属性中勾选「信号」可显示设备时间、CPU、内存或 Flash 等实时指标。
          </p>
          <button
            class="primary"
            :disabled="!!cardInfo.error"
            @click="exportCard"
          >
            <Download />下载资源包
          </button>
        </details>
      </fieldset>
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
