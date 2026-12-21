<script setup lang="ts">
import { ref, onBeforeUnmount, watch } from "vue";
import {
  Camera,
  Monitor,
  Film,
  Cast,
  Square,
  Settings2,
} from "lucide-vue-next";
import { bridge, localHost } from "./bridge";
import { viewport, castSession } from "./cast";
const props = defineProps<{ ip: string }>();
defineEmits(["network"]);
const canvas = ref<HTMLCanvasElement>(),
  video = ref<HTMLVideoElement>(),
  picker = ref<HTMLInputElement>();
const ready = ref(false),
  active = ref(false),
  paused = ref(true),
  loop = ref(true),
  fill = ref(false),
  zoom = ref(1),
  x = ref(0.5),
  y = ref(0.5),
  fps = ref(18),
  quality = ref(0.62);
const name = ref("选择播放来源"),
  message = ref(""),
  stats = ref(""),
  duration = ref(0),
  time = ref(0);
let url = "",
  stream: MediaStream | undefined,
  decoder: any,
  image: VideoFrame | undefined,
  index = 0,
  due = 0,
  loading = false,
  animation = 0,
  last = 0,
  version = 0;
let controller: AbortController | undefined,
  stopping = false;
function reset() {
  zoom.value = 1;
  x.value = y.value = 0.5;
  fill.value = false;
}
function cancel() {
  controller?.abort();
  controller = undefined;
  active.value = false;
  stats.value = "";
  stopping = false;
}
function clear() {
  version++;
  cancel();
  cancelAnimationFrame(animation);
  stream?.getTracks().forEach((t) => {
    t.onended = null;
    t.stop();
  });
  stream = undefined;
  const v = video.value;
  if (v) {
    v.pause();
    v.srcObject = null;
    v.removeAttribute("src");
    v.load();
  }
  if (url) URL.revokeObjectURL(url);
  url = "";
  decoder?.close();
  decoder = undefined;
  image?.close();
  image = undefined;
  index = due = 0;
  loading = false;
  duration.value = time.value = 0;
  ready.value = false;
  paused.value = true;
  name.value = "选择播放来源";
  message.value = "";
  reset();
}
watch(() => props.ip, clear);
onBeforeUnmount(clear);
function stop() {
  stopping = true;
  paused.value = true;
  video.value?.pause();
  if (stream) clear();
  else if (!decoder && video.value) video.value.currentTime = 0;
}
async function gifFrame() {
  const d = decoder;
  loading = true;
  try {
    const result = await d.decode({ frameIndex: index });
    if (d !== decoder) {
      result.image.close();
      return;
    }
    image?.close();
    image = result.image;
    due = performance.now() + Math.max(20, (image!.duration || 100000) / 1000);
    index++;
  } catch (e) {
    if (d === decoder) {
      clear();
      message.value = String(e);
    }
  } finally {
    if (d === decoder) loading = false;
  }
}
function paint(now: number) {
  animation = requestAnimationFrame(paint);
  render(now);
}
function render(now: number) {
  if (now - last < 1000 / 30 - 2) return;
  last = now;
  if (decoder && !paused.value && !loading && now >= due) {
    if (index >= decoder.tracks.selectedTrack.frameCount) {
      if (!loop.value) {
        stop();
        return;
      }
      index = 0;
    }
    void gifFrame();
  }
  const v = video.value!,
    c = canvas.value!;
  if (!image && v.readyState < 2) return;
  const r = viewport(
    image?.displayWidth || v.videoWidth,
    image?.displayHeight || v.videoHeight,
    fill.value,
    zoom.value,
    x.value,
    y.value,
  );
  const ctx = c.getContext("2d", { alpha: false })!;
  ctx.fillStyle = "black";
  ctx.fillRect(0, 0, 240, 240);
  ctx.drawImage(image || v, r.left, r.top, r.width, r.height);
  ready.value = true;
  if (!decoder) {
    time.value = v.currentTime;
    duration.value = Number.isFinite(v.duration) ? v.duration : 0;
  }
}
async function open(source: "file" | "screen" | "camera", file?: File) {
  if (source === "file" && !file) return;
  clear();
  const epoch = version;
  try {
    const v = video.value!;
    name.value = file?.name || (source === "screen" ? "屏幕共享" : "摄像头");
    if (file && /\.gif$/i.test(file.name)) {
      const D = (window as any).ImageDecoder;
      if (!D) throw Error("GIF 请使用新版 Chrome 或 Edge 打开本机地址");
      const bytes = await file.arrayBuffer();
      if (version !== epoch) return;
      decoder = new D({ type: "image/gif", data: bytes });
      await decoder.tracks.ready;
    } else {
      v.muted = !file;
      if (file) {
        url = URL.createObjectURL(file);
        v.src = url;
      } else {
        const media =
          source === "screen"
            ? await navigator.mediaDevices.getDisplayMedia({
                video: true,
                audio: false,
              })
            : await navigator.mediaDevices.getUserMedia({
                video: true,
                audio: false,
              });
        if (epoch !== version) {
          media.getTracks().forEach((t) => t.stop());
          return;
        }
        stream = media;
        v.srcObject = media;
        media.getVideoTracks()[0].onended = clear;
      }
      await v.play();
    }
    if (version === epoch) {
      paused.value = false;
      paint(performance.now());
    }
  } catch (e) {
    if (version === epoch) {
      clear();
      message.value = String(e);
    }
  }
}
async function toggle() {
  if (!decoder) {
    if (paused.value) await video.value!.play();
    else video.value!.pause();
  } else if (paused.value && index >= decoder.tracks.selectedTrack.frameCount)
    index = 0;
  paused.value = !paused.value;
}
function jpeg() {
  return new Promise<Blob>((ok, no) =>
    canvas.value!.toBlob(
      (b) => (b ? ok(b) : no(Error("编码失败"))),
      "image/jpeg",
      quality.value,
    ),
  );
}
async function start() {
  if (active.value || !props.ip || !ready.value) return;
  const ctrl = (controller = new AbortController());
  active.value = true;
  stopping = false;
  message.value = "正在连接…";
  try {
    if (paused.value) await toggle();
    const session = await castSession(props.ip, ctrl.signal);
    let first = true,
      frames = 0,
      since = performance.now();
    message.value = "正在投屏";
    while (!ctrl.signal.aborted) {
      const begin = performance.now();
      if (stopping) {
        await session.send(new Uint8Array([0]).buffer);
        break;
      }
      if (document.hidden) render(begin);
      const hold = paused.value && !first;
      const data = hold
        ? new Uint8Array([1]).buffer
        : await (await jpeg()).arrayBuffer();
      if (data.byteLength > 65536) throw Error("单帧过大，请降低画质");
      const code = await session.send(data);
      if (code === 1) throw Error("设备无法解码 JPEG");
      first = code === 2;
      if (!hold) frames++;
      const now = performance.now();
      if (now - since >= 1000) {
        stats.value = hold
          ? "暂停"
          : ((1000 * frames) / (now - since)).toFixed(1) +
            " fps · " +
            (data.byteLength / 1024).toFixed(1) +
            " KB/帧";
        frames = 0;
        since = now;
      }
      await new Promise((resolve) =>
        setTimeout(
          resolve,
          hold ? 450 : Math.max(0, 1000 / fps.value - (now - begin)),
        ),
      );
    }
    if (controller === ctrl) message.value = "投屏已结束";
  } catch (e) {
    if (controller === ctrl) {
      if (stream) clear();
      else {
        video.value?.pause();
        paused.value = true;
      }
      message.value = String(e);
    }
  } finally {
    if (controller === ctrl) cancel();
  }
}
type Task = {
  running: boolean;
  paused: boolean;
  loop: boolean;
  status?: string;
  ip: string;
  name: string;
  position: number;
  duration: number;
  preview?: string;
};
const job = ref<Task>(),
  problem = ref(""),
  pending = ref(false);
let polling = false,
  serial = 0;
function clock(ms: number) {
  const s = Math.floor(ms / 1000);
  return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0");
}
async function background(action = "status", value?: number | boolean) {
  if (!localHost || (action === "status" && (pending.value || polling))) return;
  const id = ++serial;
  if (action === "status") polling = true;
  else {
    pending.value = true;
    problem.value = "";
  }
  try {
    const settings =
      action === "start"
        ? {
            ip: props.ip,
            key: localStorage.getItem("plugpet.ota.key"),
            quality: Math.round(quality.value * 100),
            fps: fps.value,
            zoom: zoom.value,
            x: x.value,
            y: y.value,
            loop: loop.value,
            fill: fill.value,
          }
        : {};
    const result = await bridge<Task>("backgroundCast", {
      action,
      value,
      ...settings,
    });
    if (id !== serial) return;
    if (result.running && !job.value?.running) clear();
    job.value = result;
    problem.value = "";
  } catch (e) {
    if (id === serial) problem.value = String(e);
  } finally {
    if (action === "status") polling = false;
    else pending.value = false;
  }
}
void background();
const timer = window.setInterval(() => {
  if (!document.hidden && !active.value) void background();
}, 900);
onBeforeUnmount(() => {
  serial++;
  clearInterval(timer);
});
</script>
<template>
  <div class="modal toolPage cast">
    <div class="wrap">
      <header>
        <div>
          <h2>无线投屏</h2>
          <p>240 × 240 · 临时播放，不写入 TF 卡或 Flash</p>
        </div>
        <button @click="$emit('network')">
          {{ ip ? "Wi-Fi · " + ip : "连接无线设备" }}
        </button>
      </header>
      <p v-if="problem" role="status">{{ problem }}</p>
      <div v-if="job?.running" class="grid">
        <section>
          <div class="screen">
            <img
              v-if="job.preview"
              :src="'data:image/jpeg;base64,' + job.preview"
              alt="后台画面"
            />
            <p v-else>{{ job.status }}</p>
          </div>
          <div class="bar">
            <strong>{{ job.name || "选择视频" }}</strong
            ><small>{{ job.ip }}</small>
          </div>
          <template v-if="job.duration">
            <input
              aria-label="后台播放进度"
              type="range"
              min="0"
              :max="job.duration"
              :value="job.position"
              @change="
                background(
                  'seek',
                  Number(($event.target as HTMLInputElement).value),
                )
              "
            />
            <div class="bar">
              <small
                >{{ clock(job.position) }} / {{ clock(job.duration) }}</small
              ><span>{{ job.status }}</span>
            </div>
          </template>
        </section>
        <section>
          <h3><Film />后台串流</h3>
          <p>
            可以关闭浏览器。保留 PlugPetWeb
            服务窗口，重新打开「无线投屏」即可继续控制。
          </p>
          <div v-if="job.name" class="row">
            <button
              class="primary"
              :disabled="pending"
              @click="background('pause', !job.paused)"
            >
              {{ job.paused ? "继续" : "暂停" }}
            </button>
            <button :disabled="pending" @click="background('stop')">
              <Square />结束串流
            </button>
            <label
              ><input
                type="checkbox"
                :checked="job.loop"
                @change="background('loop', !job.loop)"
              />循环播放</label
            >
          </div>
          <p v-else>请在 Windows 文件选择框中选择视频或点击取消。</p>
          <p>预览为低频采样。重新选择视频前请结束当前串流。</p>
        </section>
      </div>
      <div v-else class="grid">
        <section>
          <div class="screen">
            <canvas ref="canvas" width="240" height="240" v-show="ready" />
            <div v-if="!ready">
              <Monitor :size="48" />
              <p>选择来源，在这里预览</p>
            </div>
          </div>
          <video ref="video" playsinline :loop="loop" @ended="stop" hidden />
          <div class="bar">
            <strong>{{ name }}</strong><small>{{ stats }}</small>
          </div>
          <input
            v-if="duration"
            type="range"
            min="0"
            :max="duration"
            step="0.1"
            :value="time"
            aria-label="播放进度"
            @input="
              video!.currentTime = Number(
                ($event.target as HTMLInputElement).value,
              )
            "
          />
          <div class="row">
            <button
              class="primary"
              :disabled="!ip || !ready || active"
              @click="start"
            >
              <Cast />{{ active ? "投屏中" : "开始投屏" }}
            </button>
            <button :disabled="!ready" @click="toggle">
              {{ paused ? "播放" : "暂停" }}
            </button>
            <button :disabled="!ready" @click="stop"><Square />停止</button>
            <button v-if="ready" @click="clear">关闭来源</button>
          </div>
          <p role="status">
            {{
              message ||
              (!ip
                ? "请先在「网络与系统」无线连接 ppnet-3.1 设备。"
                : "音频在电脑播放，离开本页将停止投屏。")
            }}
          </p>
        </section>
        <section>
          <template v-if="localHost">
            <h3>后台串流</h3>
            <div class="row">
              <button
                class="primary"
                :disabled="!ip || active || pending"
                @click="background('start')"
              >
                <Film />选择视频并后台播放
              </button>
            </div>
            <p>
              关闭浏览器仍可播放。使用下方画面设置，建议选择 H.264 MP4。请保持
              WebUI 服务窗口开启。
            </p>
            <p v-if="job?.status" role="status">{{ job.status }}</p></template
          >
          <h3>浏览器投屏</h3>
          <input
            hidden
            type="file"
            ref="picker"
            accept="video/*,image/gif"
            @change="
              open('file', picker!.files?.[0]);
              picker!.value = '';
            "
          />
          <div class="row">
            <button @click="picker?.click()"><Film />视频 / GIF</button>
            <button @click="open('screen')"><Monitor />共享屏幕</button>
            <button @click="open('camera')"><Camera />摄像头</button>
          </div>
          <p>
            共享屏幕前，请隐藏敏感内容。放大后调整水平和垂直位置，选取投屏区域。
          </p>
          <div class="bar">
            <h3><Settings2 />画面调整</h3>
            <button @click="reset">重置</button>
          </div>
          <div class="row">
            <label><input type="checkbox" v-model="fill" />填满屏幕</label
            ><label><input type="checkbox" v-model="loop" />循环播放</label>
          </div>
          <label
            >缩放 · {{ Math.round(zoom * 100) }}%<input
              type="range"
              min="1"
              max="12"
              step=".05"
              v-model.number="zoom"
          /></label>
          <label
            >水平位置<input
              type="range"
              min="0"
              max="1"
              step=".001"
              v-model.number="x"
          /></label>
          <label
            >垂直位置<input
              type="range"
              min="0"
              max="1"
              step=".001"
              v-model.number="y"
          /></label>
          <label
            >目标帧率 · {{ fps }} fps<input
              type="range"
              min="5"
              max="25"
              v-model.number="fps"
          /></label>
          <label
            >JPEG 画质 · {{ Math.round(quality * 100) }}%<input
              type="range"
              min=".3"
              max=".9"
              step=".01"
              v-model.number="quality"
          /></label>
        </section>
      </div>
    </div>
  </div>
</template>
<style scoped>
.wrap {
  max-width: 1100px;
  margin: auto;
}
header,
.bar,
.row,
h3 {
  display: flex;
  align-items: center;
  gap: 10px;
  flex-wrap: wrap;
}
header,
.bar {
  justify-content: space-between;
  margin-bottom: 16px;
}
h2,
h3 {
  margin: 0;
}
.grid {
  display: grid;
  grid-template-columns: 1.3fr 1fr;
  gap: 18px;
}
section {
  padding: 22px;
  background: var(--pane);
  border: 1px solid var(--line);
  border-radius: 16px;
  min-width: 0;
}
.screen {
  display: grid;
  place-items: center;
  background: #080b10;
  color: #aab6c6;
  text-align: center;
  width: min(100%, 440px);
  aspect-ratio: 1;
  margin: 0 auto 20px;
  border-radius: 12px;
  overflow: hidden;
}
canvas,
.screen img {
  width: 100%;
  height: 100%;
}
.row {
  margin: 16px 0;
}
small,
p[role],
h3 svg {
  color: var(--accent);
}
strong {
  overflow-wrap: anywhere;
}
p,
label {
  font-size: 13px;
  line-height: 1.6;
}
input[type="range"] {
  display: block;
  width: 100%;
  padding: 0;
  margin: 8px 0 15px;
  accent-color: var(--accent);
}
input[hidden],
video {
  display: none;
}
@media (max-width: 950px) {
  .grid {
    grid-template-columns: 1fr;
  }
}
</style>
