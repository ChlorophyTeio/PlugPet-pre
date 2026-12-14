<script setup lang="ts">
import { computed, ref, onMounted, onUnmounted } from "vue";
import { GripVertical, RotateCcw } from "lucide-vue-next";
type Plugin = { name: string; enabled: boolean; cooldown_ms?: number | null };
type Point = { x: number; y: number };
type Link = { monitor: string; exec: string; mode: string };
const props = defineProps<{
  busy: boolean;
  state: {
    monitors: Plugin[];
    executors: Plugin[];
    links: Link[];
    modes: string[];
    always: string[];
  };
}>();
const names = new Map(
  Object.entries({
    activity: "活动监控",
    watching: "全屏观影",
    letter_rain: "字母雨",
    coin_rain: "金币雨",
    response: "通用响应",
  }),
);
const labels = new Map(
  Object.entries({
    typing: "打字",
    browsing: "浏览",
    watching: "观影",
    game: "游戏",
  }),
);
const inputs = new Map([
  ["letter_rain", ["typing"]],
  ["coin_rain", ["watching", "game"]],
]);
const board = ref<HTMLElement>(),
  width = ref(840),
  all = ref(false),
  source = ref(""),
  tip = ref(""),
  moving = ref(""),
  cursor = ref<Point>();
const positions = ref<Record<string, Point>>({});
const key = "plugpet.graph.v1";
const observer = new ResizeObserver(
  ([entry]) => (width.value = Math.max(650, entry.contentRect.width)),
);
onMounted(() => {
  observer.observe(board.value!);
  try {
    const saved = JSON.parse(localStorage.getItem(key) || "{}");
    for (const [id, p] of Object.entries<Point>(saved))
      if (Number.isFinite(p.x) && Number.isFinite(p.y)) positions.value[id] = p;
  } catch {}
});
onUnmounted(() => observer.disconnect());
function remember() {
  try {
    localStorage.setItem(key, JSON.stringify(positions.value));
  } catch {}
}
const W = 244;
const nodes = computed(() =>
  [true, false].flatMap((left) => {
    let top = 18;
    return (left ? props.state.monitors : props.state.executors).map(
      (plugin) => {
        const name = plugin.name,
          id = (left ? "M:" : "R:") + name;
        const modes = left
          ? []
          : props.state.modes.filter(
              (m) =>
                all.value ||
                !inputs.has(name) ||
                inputs.get(name)?.includes(m) ||
                props.state.links.some((l) => l.exec === name && l.mode === m),
            );
        const height = left ? 124 : 80 + 28 * modes.length;
        const pos = positions.value[id];
        const x = Math.min(
          width.value - W - 12,
          Math.max(12, pos?.x ?? (left ? 24 : width.value - W - 24)),
        );
        const y = Math.max(12, Math.min(10000, pos?.y ?? top));
        top += height + 16;
        return { id, left, plugin, modes, x, y, height };
      },
    );
  }),
);
type Card = (typeof nodes.value)[number];
const height = computed(() =>
  Math.max(260, ...nodes.value.map((n) => n.y + n.height + 18)),
);
function output(n: Card) {
  return { x: n.x + W, y: n.y + 100 };
}
function curve(a: Point, b: Point) {
  const d = Math.max(56, Math.abs(b.x - a.x) * 0.46);
  return (
    "M" +
    a.x +
    " " +
    a.y +
    " C" +
    (a.x + d) +
    " " +
    a.y +
    " " +
    (b.x - d) +
    " " +
    b.y +
    " " +
    b.x +
    " " +
    b.y
  );
}
const wires = computed(() =>
  props.state.links.map((l, i) => {
    const m = nodes.value.find((n) => n.left && n.plugin.name === l.monitor),
      r = nodes.value.find((n) => !n.left && n.plugin.name === l.exec);
    const title = "断开 " + l.monitor + " → " + l.exec + " · " + l.mode;
    if (!m || !r || !r.modes.includes(l.mode)) return { title, i };
    const a = output(m),
      b = { x: r.x, y: r.y + 56 + 28 * r.modes.indexOf(l.mode) };
    return {
      title,
      i,
      path: curve(a, b),
      inactive: !m.plugin.enabled || !r.plugin.enabled,
    };
  }),
);
const preview = computed(() => {
  const n = nodes.value.find((n) => n.left && n.plugin.name === source.value);
  return n && cursor.value ? curve(output(n), cursor.value) : "";
});
function cancel() {
  source.value = "";
  cursor.value = undefined;
  moving.value = "";
  tip.value = "";
}
function select(name: string) {
  const old = source.value;
  cancel();
  if (old !== name) source.value = name;
}
function unlink(i: number) {
  props.state.links.splice(i, 1);
  cancel();
}
function connect(exec: string, mode: string) {
  const links = props.state.links,
    monitor = source.value;
  const matches = links.filter((l) => l.exec === exec && l.mode === mode);
  cancel();
  if (!monitor) {
    if (matches.length === 1) unlink(links.indexOf(matches[0]));
    else
      tip.value = matches.length
        ? "点击具体连线断开连接"
        : "请先选择 M 的模式输出";
    return;
  }
  if (matches.some((l) => l.monitor === monitor)) {
    tip.value = "该连线已存在";
    return;
  }
  if (links.length >= 32) {
    tip.value = "最多 32 条连线";
    return;
  }
  if (
    new Set([...links.filter((l) => l.mode === mode).map((l) => l.exec), exec])
      .size > 8
  ) {
    tip.value = "每种模式最多 8 个响应";
    return;
  }
  links.push({ monitor, mode, exec });
  if (monitor === "watching" && mode !== "watching")
    tip.value = "注意：watching 仅输出观影模式，此连线不会触发";
}
let start: Point, origin: Point;
function begin(e: PointerEvent, n: Card, wire = false) {
  if (props.busy || e.button !== 0 || !e.isPrimary) return;
  cancel();
  start = { x: e.clientX, y: e.clientY };
  origin = { x: n.x, y: n.y };
  if (wire) source.value = n.plugin.name;
  else moving.value = n.id;
  (e.currentTarget as HTMLElement).setPointerCapture(e.pointerId);
}
function move(e: PointerEvent) {
  if (
    !e.isPrimary ||
    !(e.currentTarget as HTMLElement).hasPointerCapture(e.pointerId)
  )
    return;
  const dx = e.clientX - start.x,
    dy = e.clientY - start.y;
  if (moving.value)
    positions.value[moving.value] = {
      x: Math.max(12, Math.min(width.value - W - 12, origin.x + dx)),
      y: Math.min(10000, Math.max(12, origin.y + dy)),
    };
  else if (source.value && Math.hypot(dx, dy) > 3) {
    const rect = board.value!.getBoundingClientRect();
    cursor.value = { x: e.clientX - rect.left, y: e.clientY - rect.top };
  }
}
function end(e: PointerEvent) {
  if (moving.value) {
    remember();
    moving.value = "";
    return;
  }
  if (!cursor.value) return;
  const target = document
    .elementFromPoint(e.clientX, e.clientY)
    ?.closest<HTMLElement>("[data-mode]");
  if (target && !props.busy)
    connect(target.dataset.exec!, target.dataset.mode!);
  else cancel();
}
</script>
<template>
  <div class="strip">
    <strong>响应连线 · {{ state.links.length }} / 32</strong>
    <label><input type="checkbox" v-model="all" />全部端口</label>
    <button
      @click="
        positions = {};
        remember();
        cancel();
      "
    >
      <RotateCcw />重置布局
    </button>
  </div>
  <div class="viewport" :inert="busy" @keydown.esc.stop="cancel">
    <div
      class="board"
      ref="board"
      :style="{ height: height + 'px' }"
      @click.self="cancel"
    >
      <svg class="wires" width="100%" height="100%">
        <template v-for="w in wires" :key="w.i">
          <g
            v-if="w.path"
            :class="{ inactive: w.inactive }"
            @click="unlink(w.i)"
            tabindex="0"
            role="button"
            :aria-label="w.title"
            @keydown.enter.prevent="unlink(w.i)"
          >
            <title>{{ w.title }}</title>
            <path :d="w.path" stroke="transparent" stroke-width="15" />
            <path :d="w.path" stroke="currentColor" stroke-width="2.5" />
          </g>
        </template>
        <path
          v-if="preview"
          :d="preview"
          stroke="currentColor"
          stroke-dasharray="6 4"
        />
      </svg>
      <article
        v-for="n in nodes"
        :key="n.id"
        :class="{
          active: moving === n.id,
          selected: n.left && source === n.plugin.name,
        }"
        :style="{
          left: n.x + 'px',
          top: n.y + 'px',
          width: W + 'px',
          height: n.height + 'px',
        }"
      >
        <div
          class="head"
          @pointerdown="begin($event, n)"
          @pointermove="move"
          @pointerup="end"
          @pointercancel="cancel"
        >
          <GripVertical /><b :class="{ orange: !n.left }">{{
            n.left ? "M" : "R"
          }}</b
          ><strong :title="n.plugin.name"
            >{{ names.get(n.plugin.name) }} {{ n.plugin.name }}</strong
          >
          <input
            type="checkbox"
            :aria-label="'启用 ' + n.plugin.name"
            title="启用插件"
            v-model="n.plugin.enabled"
            @pointerdown.stop
          />
        </div>
        <template v-if="n.left">
          <label v-if="n.plugin.cooldown_ms != null" class="delay"
            >冷却时间<input
              type="number"
              min="0"
              max="3600000"
              v-model.number="n.plugin.cooldown_ms"
            />ms</label
          >
          <button
            class="output"
            :class="{
              lit:
                source === n.plugin.name ||
                state.links.some((l) => l.monitor === n.plugin.name),
            }"
            @pointerdown="begin($event, n, true)"
            @pointermove="move"
            @pointerup="end"
            @pointercancel="cancel"
            @click="!$event.detail && select(n.plugin.name)"
          >
            模式输出<i />
          </button>
        </template>
        <template v-else>
          <button
            v-for="mode in n.modes"
            :key="mode"
            class="port"
            :class="{
              lit: state.links.some(
                (l) => l.exec === n.plugin.name && l.mode === mode,
              ),
            }"
            :data-exec="n.plugin.name"
            :data-mode="mode"
            @click="connect(n.plugin.name, mode)"
          >
            <i />{{ labels.get(mode) }}<span :title="mode">{{ mode }}</span>
          </button>
          <label class="always"
            ><input
              type="checkbox"
              v-model="state.always"
              :value="n.plugin.name"
              :disabled="
                state.always.length >= 8 &&
                !state.always.includes(n.plugin.name)
              "
            />常驻 <span>always</span></label
          >
        </template>
      </article>
    </div>
  </div>
  <button
    v-for="w in wires.filter((w) => !w.path)"
    :key="w.i"
    @click="unlink(w.i)"
  >
    {{ w.title }}（端口缺失）
  </button>
  <div class="hint" role="status">
    {{
      tip ||
      (source
        ? source + " → 选择右侧输入端口，点击空白取消"
        : "从 M 模式输出拖到 R 输入，或依次点击两端 · 点击连线断开 · 拖动标题移动节点")
    }}
  </div>
</template>
<style scoped>
.strip,
.head,
.delay,
.always,
.strip label {
  display: flex;
  align-items: center;
  gap: 8px;
}
.strip {
  margin: 6px 0;
  font-size: 13px;
}
.strip strong {
  margin-right: auto;
}
.viewport {
  max-height: clamp(250px, calc(95vh - 365px), 570px);
  overflow: auto;
  border: 1px solid var(--line);
  border-radius: 12px;
  background:
    radial-gradient(
        circle,
        color-mix(in srgb, currentColor 12%, transparent) 1px,
        transparent 1px
      )
      0 0/16px 16px,
    #f6f7fb;
  --wire: #007da7;
  font-size: 13px;
}
.dark .viewport {
  background-color: #171922;
  --wire: #55c8f6;
}
.board {
  position: relative;
  min-width: 650px;
}
.wires {
  position: absolute;
  inset: 0;
  width: 100%;
  height: 100%;
  fill: none;
  color: var(--wire);
  pointer-events: none;
}
g {
  pointer-events: stroke;
  cursor: pointer;
}
g.inactive {
  opacity: 0.48;
}
g:hover,
g:focus {
  color: #ef6156;
}
article {
  overflow: visible;
  border: 0;
  position: absolute;
  background: white;
  box-shadow:
    0 3px 12px #15163610,
    0 0 0 1px var(--line);
  border-radius: 12px;
}
.dark article {
  background: #292c39;
}
article.active,
article.selected {
  z-index: 2;
  outline: 2px solid var(--wire);
}
.head {
  height: 42px;
  padding: 0 11px;
  cursor: grab;
  border-bottom: 1px solid var(--line);
  touch-action: none;
  user-select: none;
}
.head strong,
span {
  white-space: nowrap;
  overflow: hidden;
  text-overflow: ellipsis;
}
.head strong {
  flex: 1;
}
.head svg,
span {
  opacity: 0.7;
}
b {
  background: #187fa7;
  color: white;
  padding: 3px 6px;
  border-radius: 6px;
}
.orange {
  background: #b66521;
}
input[type="checkbox"] {
  width: 15px;
  height: 15px;
  accent-color: var(--accent);
  cursor: pointer;
  margin: 0;
}
label {
  margin: 0;
}
.port i {
  margin-left: -14px;
}
.output i {
  margin-right: -14px;
}
.delay {
  height: 44px;
  padding: 0 14px;
}
.delay input {
  width: 92px;
  padding: 5px 8px;
  border: 1px solid var(--line);
  border-radius: 6px;
  margin-left: auto;
}
.port,
.output,
.always {
  width: 100%;
  height: 28px;
  justify-content: flex-start;
  padding: 0 7px;
  gap: 9px;
}
.output {
  position: absolute;
  top: 86px;
  justify-content: flex-end;
  touch-action: none;
}
i {
  width: 14px;
  height: 14px;
  border-radius: 50%;
  border: 2px solid var(--wire);
  flex: none;
}
.lit,
.port:hover,
.output:hover {
  color: var(--wire);
}
.lit i,
.port:hover i,
.output:hover i {
  background: var(--wire);
}
.hint {
  font-size: 12px;
  margin: 9px 0;
  opacity: 0.85;
}
</style>
