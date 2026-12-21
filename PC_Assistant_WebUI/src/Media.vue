<script setup lang="ts">
import {
  ref,
  shallowRef,
  computed,
  watchEffect,
  watch,
  onUnmounted,
} from "vue";
import JSZip from "jszip";
import { Download, Play, Pause, FolderOpen } from "lucide-vue-next";
import { espimg, planMedia, decodeEspimg } from "./media";
const props = defineProps<{
  base: string;
  active: boolean;
  download: (blob: Blob, name: string) => void;
}>();
const emit = defineEmits<{ add: [string] }>();
const canvas = ref<HTMLCanvasElement>(),
  picker = ref<HTMLInputElement>(),
  fontPicker = ref<HTMLInputElement>();
const frames = shallowRef<ImageBitmap[]>([]),
  index = ref(0),
  playing = ref(false),
  busy = ref(false);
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
const ready = computed(() =>
  isText.value ? !!label.value.trim() : !!frames.value.length,
);
const bytes = computed(() => w.value * h.value * 3 * count.value);
function clear() {
  playing.value = false;
  frames.value.forEach((f) => f.close());
  frames.value = [];
  index.value = 0;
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
watchEffect((cleanup) => {
  if (!visible.value || !playing.value || !props.active || count.value < 2)
    return;
  const timer = setInterval(
    () => (index.value = (index.value + 1) % count.value),
    Math.max(10, ms.value),
  );
  cleanup(() => clearInterval(timer));
});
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
  if (e.button !== 0) return;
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
      const decoder = new Decoder({
        type: "image/gif",
        data: await file.arrayBuffer(),
      });
      try {
        await decoder.tracks.ready;
        const total = decoder.tracks.selectedTrack.frameCount;
        if (total > 999) throw Error("固件每段动画最多 999 帧");
        for (let i = 0; i < total; i++) {
          status.value = "解码 " + (i + 1) + " / " + total;
          const { image } = await decoder.decode({ frameIndex: i });
          try {
            if (!i && image.duration)
              interval = Math.max(10, Math.round(image.duration / 1000));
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
      " px · 拖动画面调整位置";
  } catch (e) {
    next.forEach((f) => f.close());
    status.value = String(e);
  } finally {
    busy.value = false;
  }
}
async function save() {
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
    );
    if (
      ![x.value, y.value].every(Number.isInteger) ||
      !(isText.value ? size.value > 0 : scale.value > 0)
    )
      throw Error("请检查位置、缩放或字号");
    const zip = new JSZip(),
      c = document.createElement("canvas");
    for (let i = 0; i < count.value; i++) {
      const rgba = draw(c, i).getImageData(0, 0, w.value, h.value).data;
      zip.file(plan.path(i), espimg(w.value, h.value, rgba));
      if (i % 12 === 0) {
        status.value = "转换 " + (i + 1) + " / " + count.value;
        await new Promise((r) => setTimeout(r, 0));
      }
    }
    zip.file(
      base ? "config.txt" : "append-config.txt",
      plan.config || plan.section,
    );
    const blob = await zip.generateAsync({ type: "blob" });
    if (base !== props.base) throw Error("工作区配置发生变化，请重新导出");
    props.download(blob, name.value + ".zip");
    if (base) emit("add", plan.config);
    status.value = base
      ? "已加入工作区（" +
        (anim.value ? "sa:" : "img:") +
        plan.id +
        "）。请把本次增量包解压到卡根目录，保留已有资源。"
      : "未加载配置。请复制素材并将 append-config.txt 内容追加至空闲编号，避免覆盖原配置。";
  } catch (e) {
    status.value = String(e);
  } finally {
    busy.value = false;
  }
}
</script>
<template>
  <fieldset :disabled="busy">
    <section>
      <div class="stage"><canvas ref="canvas" @pointerdown="drag" /></div>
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
          :disabled="count < 2"
        />
        {{ count ? index + 1 : 0 }} / {{ count }}
      </div>
    </section>
    <section>
      <div class="line">
        <button
          v-for="m in ['动画', '图片', '文字贴图']"
          :class="{ primary: mode === m }"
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
        <button class="outline" @click="picker?.click()">
          <FolderOpen />{{ anim ? "导入 GIF 或图片序列" : "导入图片" }}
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
        ><label v-if="anim"
          >间隔 ms<input type="number" min="10" v-model.number="ms"
        /></label>
      </div>
      <div class="line">
        <label>X<input type="number" v-model.number="x" /></label
        ><label>Y<input type="number" v-model.number="y" /></label
        ><button @click="center">居中</button>
      </div>
      <div class="line">
        <input v-model="name" aria-label="资源名称" maxlength="24" /><button
          class="primary"
          :disabled="!ready"
          @click="save"
        >
          <Download />导出增量包
        </button>
      </div>
      <small :class="{ warn: bytes > 8 * 1024 * 1024 }"
        >像素数据 {{ (bytes / 1048576).toFixed(2) }} MiB ·
        {{
          bytes > 8 * 1024 * 1024
            ? "超过 8 MiB，无法全部缓存"
            : "可用缓存还需扣除系统开销"
        }}</small
      >
    </section>
    <div class="note">{{ status }}</div>
  </fieldset>
</template>
<style scoped>
fieldset {
  margin: 12px 0 0;
  padding: 0;
  border: none;
  display: grid;
  grid-template-columns: 1fr 1fr;
  gap: 14px 24px;
}
section {
  display: flex;
  flex-direction: column;
  gap: 10px;
  min-width: 0;
}
.dark .stage { background: #1c1c1c; }
.dark canvas { background: repeating-conic-gradient(#363636 0 25%, #2c2c2c 0 50%) 0/20px 20px; }
.stage {
  background: #192126;
  display: grid;
  place-items: center;
  height: 300px;
  border-radius: 12px;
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
  grid-column: 1/-1;
  padding: 11px;
  background: #e4f5fb;
  color: #075d79;
  border-radius: 8px;
}
small {
  color: #536873;
}
.warn {
  color: #ab4312;
}
</style>
