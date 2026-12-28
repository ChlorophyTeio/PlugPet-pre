<script setup lang="ts">
import {
  ref,
  shallowRef,
  computed,
  watchEffect,
  watch,
  onUnmounted,
} from "vue";
import { channel } from "./bridge";
import { storage, writeCardResource } from "./files";
import JSZip from "jszip";
import { Download, Play, Pause, FolderOpen } from "lucide-vue-next";
import { espimg, planMedia, decodeEspimg, frameAt, gifFrameTimes } from "./media";
const props = defineProps<{
  wifiIp: string;
  base: string;
  active: boolean;
  download: (blob: Blob, name: string) => void;
}>();
const emit = defineEmits<{ add: [string, boolean]; transfer: [boolean] }>();
const canvas = ref<HTMLCanvasElement>(),
  picker = ref<HTMLInputElement>(),
  fontPicker = ref<HTMLInputElement>();
const frames = shallowRef<ImageBitmap[]>([]),
  index = ref(0),
  playing = ref(false),
  busy = ref(false);
const durations = shallowRef<number[]>([]);
const mode = ref("动画"),
  label = ref("PlugPet"),
  size = ref(36),
  color = ref("#ffffff"),
  font = shallowRef<FontFace>();
const w = ref(240),
  h = ref(240),
  scale = ref(100),
  x = ref(0),
  y = ref(0),
  ms = ref(100),
  name = ref("sample"),
  status = ref("导入 GIF 或按文件名排序的图片序列。");
const isText = computed(() => mode.value === "文字贴图"),
  anim = computed(() => mode.value === "动画");
const count = computed(() => (anim.value ? frames.value.length : 1));
const fixedInterval = computed(() =>
  Math.min(60000, Math.max(10, Math.round(Number(ms.value) || 100))),
);
const hasVariableTiming = computed(
  () =>
    anim.value &&
    durations.value.length === count.value &&
    durations.value.length > 1 &&
    durations.value.some((d) => d !== durations.value[0]),
);
const timeline = computed(() =>
  hasVariableTiming.value
    ? durations.value
    : Array(count.value).fill(fixedInterval.value),
);
const timelineTotal = computed(() =>
  timeline.value.reduce((sum, d) => sum + d, 0),
);
const timelineRange = computed(
  () => Math.min(...timeline.value) + "–" + Math.max(...timeline.value),
);
const timelineLabel = computed(() =>
  timelineTotal.value >= 1000
    ? (timelineTotal.value / 1000).toFixed(3) + " 秒"
    : timelineTotal.value + " ms",
);
const ready = computed(() =>
  isText.value ? !!label.value.trim() : !!frames.value.length,
);
const bytes = computed(() => w.value * h.value * 3 * count.value);
function clear() {
  playing.value = false;
  frames.value.forEach((f) => f.close());
  frames.value = [];
  durations.value = [];
  index.value = 0;
}
function useFixedTiming() {
  const average = fixedInterval.value;
  durations.value = [];
  ms.value = average;
  index.value = 0;
  status.value =
    "已改用平均固定间隔 " +
    average +
    " ms；导出时只写入 t=" +
    average +
    "。";
}
onUnmounted(() => {
  clear();
  if (font.value) document.fonts.delete(font.value);
});
watch(mode, () => {
  playing.value = false;
  index.value = 0;
  center();
  status.value = isText.value
    ? "文字导出为透明静态图片，设备无需安装字体。"
    : anim.value
      ? "导入 GIF 或图片序列。"
      : "导出当前素材的首帧。";
});
const visible = ref(!document.hidden);
function visibility() {
  visible.value = !document.hidden;
}
document.addEventListener("visibilitychange", visibility);
onUnmounted(() => document.removeEventListener("visibilitychange", visibility));
watch(
  [visible, playing, () => props.active, timeline],
  (_now, _old, cleanup) => {
    if (!visible.value || !playing.value || !props.active || count.value < 2)
      return;
    const seq = timeline.value;
    if (seq.length !== count.value) return;
    // 这里是 watch 回调，不会把动画推进中的 index 变化当依赖重启时间轴。
    let offset = 0;
    const start = index.value;
    for (let i = 0; i < start && i < seq.length; i++) offset += seq[i];
    const startedAt = performance.now() - offset;
    let raf = 0;
    const tick = (now: number) => {
      const pos = frameAt(Math.max(0, now - startedAt), seq);
      if (index.value !== pos.frame) index.value = pos.frame;
      raf = requestAnimationFrame(tick);
    };
    raf = requestAnimationFrame(tick);
    cleanup(() => cancelAnimationFrame(raf));
  },
  { immediate: true },
);
function center() {
  x.value = y.value = 0;
}
function fit(fill = false) {
  center();
  const f = frames.value[0];
  if (f)
    scale.value =
      100 * (fill ? Math.max : Math.min)(w.value / f.width, h.value / f.height);
}
function draw(c: HTMLCanvasElement, i: number) {
  const width = Math.min(240, Math.max(1, Math.round(w.value))),
    height = Math.min(240, Math.max(1, Math.round(h.value)));
  if (c.width !== width) c.width = width;
  if (c.height !== height) c.height = height;
  const ctx = c.getContext("2d", { willReadFrequently: true })!;
  ctx.resetTransform();
  ctx.clearRect(0, 0, c.width, c.height);
  ctx.translate(c.width / 2 + Number(x.value), c.height / 2 + Number(y.value));
  if (isText.value) {
    ctx.textAlign = "center";
    ctx.textBaseline = "middle";
    ctx.font =
      size.value + "px " + (font.value ? "PlugPetCustom, " : "") + "sans-serif";
    ctx.fillStyle = color.value;
    ctx.fillText(label.value, 0, 0);
  } else {
    const f = frames.value[i];
    if (f) {
      const a = (f.width * scale.value) / 100,
        b = (f.height * scale.value) / 100;
      ctx.drawImage(f, -a / 2, -b / 2, a, b);
    }
  }
  return ctx;
}
watchEffect(() => {
  if (canvas.value) draw(canvas.value, index.value);
});
function drag(e: PointerEvent) {
  if (busy.value || e.button !== 0) return;
  playing.value = false;
  const c = canvas.value!,
    r = c.getBoundingClientRect(),
    ox = x.value,
    oy = y.value;
  c.setPointerCapture(e.pointerId);
  c.onpointermove = (p) => {
    x.value = Math.round(ox + ((p.clientX - e.clientX) * w.value) / r.width);
    y.value = Math.round(oy + ((p.clientY - e.clientY) * h.value) / r.height);
  };
  c.onlostpointercapture = () => (c.onpointermove = null);
}
async function loadFont() {
  const input = fontPicker.value!,
    file = input.files?.[0];
  input.value = "";
  if (!file) return;
  busy.value = true;
  try {
    const face = await new FontFace(
      "PlugPetCustom",
      await file.arrayBuffer(),
    ).load();
    if (font.value) document.fonts.delete(font.value);
    document.fonts.add(face);
    font.value = face;
    status.value = "已加载 " + file.name;
  } catch {
    status.value = "字体加载失败，请选择有效的 TTF 或 OTF 文件";
  } finally {
    busy.value = false;
  }
}
async function load() {
  const input = picker.value!,
    files = Array.from(input.files || []).sort((a, b) =>
      a.name.localeCompare(b.name, undefined, { numeric: true }),
    );
  input.value = "";
  if (!files.length) return;
  busy.value = true;
  playing.value = false;
  const next: ImageBitmap[] = [];
  let frameDurations: number[] = [];
  let pixels = 0,
    interval = 100;
  function add(f: ImageBitmap) {
    pixels += f.width * f.height;
    if (pixels > 32000000 || next.length >= 999) {
      f.close();
      throw Error("素材超过浏览器预览预算，请缩小素材或减少帧数");
    }
    next.push(f);
  }
  try {
    const file = files[0];
    if (anim.value && files.length === 1 && /\.gif$/i.test(file.name)) {
      const Decoder = (window as any).ImageDecoder;
      if (!Decoder)
        throw Error("当前环境无法解码 GIF，请用 Chrome 或 Edge 打开本机地址");
      const gifBytes = new Uint8Array(await file.arrayBuffer());
      const rawDurations = gifFrameTimes(gifBytes);
      const decoder = new Decoder({ type: "image/gif", data: gifBytes });
      try {
        await decoder.tracks.ready;
        const total = decoder.tracks.selectedTrack.frameCount;
        if (total > 999) throw Error("固件每段动画最多 999 帧");
        if (!total) throw Error("GIF 中没有帧");
        for (let i = 0; i < total; i++) {
          status.value = "解码 " + (i + 1) + " / " + total;
          const { image } = await decoder.decode({ frameIndex: i });
          try {
            const previous = frameDurations[i - 1] ?? 100;
            const sourceDuration =
              rawDurations.length === total ? rawDurations[i] : undefined;
            frameDurations.push(
              sourceDuration ??
                (image.duration > 0
                  ? Math.min(60000, Math.max(10, Math.round(image.duration / 1000)))
                  : previous),
            );
            add(await createImageBitmap(image));
          } finally {
            image.close();
          }
        }
      } finally {
        decoder.close();
      }
    } else
      for (const file of files) {
        if (/\.espimg$/i.test(file.name)) {
          const { w, h, rgba } = decodeEspimg(
            new Uint8Array(await file.arrayBuffer()),
          );
          add(await createImageBitmap(new ImageData(rgba, w, h)));
        } else add(await createImageBitmap(file));
      }
    if (!next.length) throw Error("未读取到有效帧");
    clear();
    frames.value = next;
    if (anim.value && frameDurations.length === next.length) {
      const varying = frameDurations.some((d) => d !== frameDurations[0]);
      durations.value = varying ? frameDurations : [];
      interval = Math.round(
        frameDurations.reduce((sum, d) => sum + d, 0) / frameDurations.length,
      );
    } else durations.value = [];
    ms.value = interval;
    name.value =
      file.name
        .replace(/\.[^.]+$/, "")
        .replace(/[^a-zA-Z0-9_-]/g, "")
        .slice(0, 24) || "asset";
    fit();
    playing.value = next.length > 1;
    status.value =
      next.length +
      " 帧 · " +
      next[0].width +
      " × " +
      next[0].height +
      " px · " +
      (hasVariableTiming.value
        ? "已保留原素材的逐帧时序"
        : "每帧 " + interval + " ms") +
      " · 拖动画面调整位置";
  } catch (e) {
    next.forEach((f) => f.close());
    status.value = String(e);
  } finally {
    busy.value = false;
  }
}
type Picker = (options: {mode:"readwrite"}) => Promise<FileSystemDirectoryHandle>;
const writing = shallowRef<AbortController>();
onUnmounted(() => writing.value?.abort());
const pickerWindow = window as Window & {showDirectoryPicker?:Picker};
async function save(target: "zip" | "card" | "wifi") {
  if (busy.value) return;
  const direct = target !== "zip";
  emit("transfer", true);
  busy.value = true;
  playing.value = false;
  try {
    const base = props.base;
    const plan = planMedia(
      base,
      anim.value,
      name.value,
      w.value,
      h.value,
      count.value,
      ms.value,
      anim.value && durations.value.length === count.value
        ? durations.value
        : undefined,
    );
    if (
      ![x.value, y.value].every(Number.isInteger) ||
      !(isText.value ? size.value > 0 : scale.value > 0)
    )
      throw Error("请检查位置、缩放或字号");
    const ip = props.wifiIp;
    const controller = new AbortController();
    if (direct && !base) throw Error("请先读取配置或打开 config.txt");
    let root: FileSystemDirectoryHandle | undefined;
    let api: ReturnType<typeof storage> | undefined;
    if (target === "card") {
      if (!pickerWindow.showDirectoryPicker) throw Error("请使用本机 Edge / Chrome，或导出增量包");
      root = await pickerWindow.showDirectoryPicker({mode:"readwrite"});
      if (!confirm("将素材写入所选目录「" + root.name + "」。请确认已选 TF 卡根目录，不会修改 config.txt。")) {
        status.value="已取消"; return;
      }
    }
    if (target === "wifi") {
      if (!ip) throw Error("请在网络与系统中连接 Wi-Fi 设备");
      if (!confirm("通过 Wi-Fi 将 " + count.value + " 个素材文件写到 " + ip + " 的 TF 卡？不会修改 config.txt。")) {
        status.value="已取消"; return;
      }
      api = storage(await channel(ip,"files"),controller.signal);
    }
    const zip = new JSZip(), c = document.createElement("canvas");
    if (direct) writing.value = controller;
    let changed = 0;
    for (let i = 0; i < count.value; i++) {
      const rgba = draw(c, i).getImageData(0, 0, w.value, h.value).data;
      controller.signal.throwIfAborted();
      const path = plan.path(i), data = espimg(w.value,h.value,rgba);
      if (direct) {
        if (base !== props.base || (api && ip !== props.wifiIp)) throw Error("连接或配置发生变化，已停止");
        const progress = (n:number) => {
          status.value = (api ? "Wi-Fi" : "电脑") + " 写卡 · " + (i+1) + " / " + count.value +
            " · " + Math.floor(100*(i+n)/count.value) + "%";
        };
        progress(0);
        const updated = api ? await api.upload(path,new Blob([data]),progress,()=>{
          throw Error("存在不同内容的同名素材，请更名 · " + path);
        }) : await writeCardResource(root!,path,data);
        if (updated) changed++;
        continue;
      }
      zip.file(path,data);
      if (i % 12 === 0) {
        status.value = "转换 " + (i + 1) + " / " + count.value;
        await new Promise((r) => setTimeout(r, 0));
      }
    }
    if (direct) {
      controller.signal.throwIfAborted();
      if (base !== props.base) throw Error("工作区配置已改变，请重新核对索引");
      emit("add",plan.config,true);
      status.value = "已写入 " + changed + " 个文件，跳过 " + (count.value-changed) +
        " 个相同文件。" + (root ? "请安全弹出 TF 卡并装回设备。" : "") + "再点击「写入配置」生效。";
      return;
    }
    if (!base) zip.file("append-config.txt",plan.section);
    const blob = await zip.generateAsync({ type: "blob" });
    if (base !== props.base) throw Error("工作区配置发生变化，请重新导出");
    props.download(blob, name.value + ".zip");
    if (base) emit("add", plan.config,false);
    status.value = base
      ? "已加入工作区（" +
        (anim.value ? "sa:" : "img:") +
        plan.id +
        "）。请把本次增量包解压到卡根目录，再通过 UART 或 Wi-Fi 写入配置。"
      : "未加载配置。请复制素材并将 append-config.txt 内容追加至空闲编号，避免覆盖原配置。";
  } catch (e) {
    status.value = e instanceof DOMException && e.name === "AbortError" ? "已取消，保留已写入的文件，未添加配置索引。" :
      String(e) + (direct ? "。未添加索引，已写入的文件保留，可重试。" : "");
  } finally {
    busy.value = false;
    writing.value = undefined;
    emit("transfer",false);
  }
}
</script>
<template>
  <fieldset :disabled="busy">
    <section>
      <div class="stage">
        <canvas ref="canvas" @pointerdown="drag" />
        <button v-if="!ready && !isText" class="importHere" @click="picker?.click()"><FolderOpen />{{ anim ? "打开 GIF 或图片序列" : "打开图片" }}</button>
      </div>
      <div v-if="anim" class="line">
        <button
          class="outline"
          :disabled="count < 2"
          @click="playing = !playing"
        >
          <Pause v-if="playing" /><Play v-else />{{ playing ? "暂停" : "播放" }}
        </button>
        <input
          aria-label="当前帧"
          type="range"
          min="0"
          :max="Math.max(0, count - 1)"
          v-model.number="index"
          @input="playing = false"
          :disabled="count < 2"
        />
        {{ count ? index + 1 : 0 }} / {{ count }}
      </div>
    </section>
    <section>
      <div class="line modes">
        <button
          v-for="m in ['动画', '图片', '文字贴图']"
          :aria-pressed="mode === m"
          @click="mode = m"
        >
          {{ m }}
        </button>
      </div>
      <template v-if="isText">
        <input v-model="label" placeholder="输入文字" maxlength="100" />
        <div class="line">
          <button class="outline" @click="fontPicker?.click()">载入字体</button
          ><input
            ref="fontPicker"
            type="file"
            hidden
            accept=".ttf,.otf"
            @change="loadFont"
          />
          <label
            >字号<input type="number" v-model.number="size" min="1" /></label
          ><input type="color" v-model="color" />
        </div>
      </template>
      <template v-else>
        <input
          ref="picker"
          type="file"
          hidden
          accept=".gif,.png,.jpg,.jpeg,.webp,.espimg"
          :multiple="anim"
          @change="load"
        />
        <button v-if="ready" class="outline" @click="picker?.click()">
          <FolderOpen />{{ anim ? "更换 GIF 或图片序列" : "更换图片" }}
        </button>
        <div class="line">
          <button @click="fit()">适应</button
          ><button @click="fit(true)">填满</button
          ><label
            >缩放 %<input
              type="number"
              min="0.01"
              step="0.1"
              v-model.number="scale"
          /></label>
        </div>
      </template>
      <div class="line">
        <label
          >宽<input type="number" min="1" max="240" v-model.number="w" /></label
        ><label
          >高<input type="number" min="1" max="240" v-model.number="h" /></label
        ><label v-if="anim && !hasVariableTiming"
          >间隔 ms<input type="number" min="10" max="60000" v-model.number="ms"
        /></label>
      </div>
      <div v-if="hasVariableTiming" class="timeline" role="note">
        <div class="line">
          <strong>原素材时序</strong>
          <span>{{ count }} 帧 · 总计 {{ timelineLabel }} · 每帧 {{ timelineRange }} ms</span>
          <button class="outline" @click="useFixedTiming">改用固定间隔</button>
        </div>
        <small
          >按累计时长显示每一帧；输出保留逐帧时长。设备帧率较低时会跳帧追赶，不会把动画整体放慢。</small
        >
      </div>
      <div class="line">
        <label>X<input type="number" v-model.number="x" /></label
        ><label>Y<input type="number" v-model.number="y" /></label
        ><button @click="center">居中</button>
      </div>
      <div class="line">
        <label class="resourceName">资源名称<input v-model="name" aria-label="资源名称" maxlength="24" /></label>
      </div>
      <div class="line">
        <button :class="{primary:base && !wifiIp}" :disabled="!ready || !base" @click="save('card')">电脑写卡</button>
        <button :class="{primary:!!wifiIp}" :disabled="!ready || !base || !wifiIp" @click="save('wifi')">Wi-Fi 写卡</button>
        <button :disabled="!ready" @click="save('zip')">
          <Download />导出增量包
        </button>
      </div>
      <small>{{ !base ? "直接写卡前，请读取配置或打开 config.txt。" :
        wifiIp ? "目标设备 " + wifiIp + " · 素材校验后再写入配置" :
        "电脑写卡请选择 TF 卡根目录。无线写卡请先在「网络与系统」连接设备。" }}</small>
      <small v-if="ready" :class="{ warn: bytes > 8 * 1024 * 1024 }"
        >像素数据 {{ (bytes / 1048576).toFixed(2) }} MiB ·
        {{
          bytes > 8 * 1024 * 1024
            ? "超过 8 MiB，无法全部缓存"
            : "可用缓存还需扣除系统开销"
        }}</small
      >
    </section>
  </fieldset>
  <div class="note" role="status">{{ status }}
    <button v-if="writing" @click="writing.abort()">停止写卡</button>
  </div>
</template>
<style scoped>
fieldset {
  margin: 0 auto;
  max-width:1180px;
  padding: 0;
  border: none;
  display: grid;
  grid-template-columns: minmax(0,1fr) minmax(356px, .85fr);
  gap: 14px 24px;
}
section {
  border:0;
  padding:0;
  display: flex;
  flex-direction: column;
  gap: 10px;
  min-width: 0;
}
.modes button { flex:1; background:var(--surface); min-height:38px }
.modes button[aria-pressed=true] { background:var(--wash); color:var(--accent); box-shadow:inset 0 -2px var(--accent) }
.stage { position:relative }
.stage .importHere { position:absolute;background:var(--pane);border:1px solid var(--line);color:var(--accent);padding:12px 18px }
.resourceName { width:100%;border-top:1px solid var(--line);padding-top:16px }
.line label { margin-block:3px }
.dark .stage { background: #1c1c1c; }
.dark canvas { background: repeating-conic-gradient(#363636 0 25%, #2c2c2c 0 50%) 0/20px 20px; }
.stage {
  background: #192126;
  display: grid;
  place-items: center;
  height: clamp(260px,48vh,540px);
  border-radius: 6px;
}
canvas {
  background: repeating-conic-gradient(#324147 0 25%, #2b373c 0 50%) 0/20px 20px;
  cursor: move;
  touch-action: none;
}
.line {
  display: flex;
  align-items: center;
  gap: 9px;
  flex-wrap: wrap;
}
input {
  flex: 1;
  min-width: 0;
  border: 1px solid var(--line);
  padding: 7px;
  border-radius: 6px;
  accent-color: var(--accent);
}
input[type="number"] {
  width: 73px;
}
input[type="color"] {
  height: 34px;
}
.note {
  margin-top: 10px;
  padding: 11px;
  background: var(--wash);
  color: var(--accent);
  border-radius: 8px;
}
small {
  color: var(--quiet);
  font-size:13px;
  line-height:1.6;
}
.warn {
  color: #ab4312;
}
.timeline {
  padding: 10px;
  border: 1px solid var(--line);
  border-radius: 8px;
  background: var(--wash);
}
.timeline small {
  display: block;
  margin-top: 6px;
}
@media(max-width:880px){
  fieldset {grid-template-columns:1fr}
  .stage {height:265px}
}
</style>
