<script setup lang="ts">
import { ref, onBeforeUnmount, onMounted, watch, computed } from "vue";
import {
  Image as ImageIcon,
  Camera,
  Monitor,
  Film,
  Cast,
  Square,
  Settings2,
  Wifi,
  RefreshCw,
} from "lucide-vue-next";
import { bridge, localHost } from "./bridge";
import {borderColor,keyFrame} from "./chroma";
import { viewport, castSession } from "./cast";
import { createCastScaler } from "./castScale";
import { validCastIp, pickCastTarget } from "./castTarget";
const scaler = createCastScaler();
const props = defineProps<{ ip: string }>();
defineEmits(["network"]);
const CAST_IP_KEY = "plugpet.cast.ip";
const target = ref(
  pickCastTarget(
    props.ip,
    localStorage.getItem(CAST_IP_KEY),
    localStorage.getItem("plugpet.ota.ip"),
  ),
);
const targetValid = computed(() => validCastIp(target.value));
const targets = ref<{ ip: string; id: string }[]>([]), finding = ref(false);
const scanNote = ref("");
watch(
  () => props.ip,
  (ip) => {
    if (validCastIp(ip) && !active.value && !job.value?.running) target.value = ip;
  },
);
watch(target, (ip) => {
  if (!validCastIp(ip)) return;
  try {
    localStorage.setItem(CAST_IP_KEY, ip);
  } catch {}
});
async function findDevices() {
  if (!localHost || finding.value) return;
  finding.value = true;
  scanNote.value = "";
  try {
    targets.value = await bridge<{ ip: string; id: string }[]>("discover");
    if (!targets.value.length) scanNote.value = "未发现设备，请确认同一局域网或手动填写 IP";
  } catch (e) {
    scanNote.value = String(e);
  } finally {
    finding.value = false;
  }
}
function chooseTarget(ip: string) {
  if (!validCastIp(ip)) return;
  target.value = ip;
  targets.value = [];
  scanNote.value = "";
  problem.value = "";
}
const canvas = ref<HTMLCanvasElement>(),
  video = ref<HTMLVideoElement>();
const still = ref<ImageBitmap>(), switching = ref(false);
const sourceKind = ref("");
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
let paintedGif: VideoFrame | undefined;
let controller: AbortController | undefined,
  stopping = false;
const keying=ref(false), autoKey=ref(true), keyColor=ref("#00ff00"), tolerance=ref(38), feather=ref(0), picking=ref(false);
const original=document.createElement("canvas");
original.width=original.height=240;
const sourceCtx=original.getContext("2d",{willReadFrequently:true})!;
let alpha:Uint8Array<ArrayBuffer>|undefined, detect=true;
function pickColor(event: MouseEvent) {
  if (!picking.value || !ready.value) return;
  const rect=canvas.value!.getBoundingClientRect();
  const [r,g,b,a]=sourceCtx.getImageData(Math.floor((event.clientX-rect.left)*240/rect.width),Math.floor((event.clientY-rect.top)*240/rect.height),1,1).data;
  if (!a) return;
  keyColor.value="#"+[r,g,b].map(v=>v.toString(16).padStart(2,"0")).join("");
  autoKey.value=false;
  picking.value=false;
}
function detectColor() {
  picking.value=false;
  autoKey.value=true;
  detect=true;
  repaint();
}
function reset() {
  keying.value=false; autoKey.value=true; tolerance.value=38; feather.value=0; picking.value=false;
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
  scaler.clear();
  paintedGif = undefined;
  version++;
  detect=true; picking.value=false; alpha=undefined;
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
  still.value?.close();
  still.value = undefined;
  index = due = 0;
  loading = false;
  duration.value = time.value = 0;
  ready.value = false;
  paused.value = true;
  sourceKind.value = "";
  name.value = "选择播放来源";
  message.value = "";
  zoom.value = 1; x.value = y.value = 0.5; fill.value = false;
}
watch(() => props.ip, clear);
onMounted(() => {
  if (localHost && !targetValid.value) void findDevices();
});
onBeforeUnmount(clear);
function stop() {
  stopping = true;
  paused.value = true;
  video.value?.pause();
  if (stream) clear();
  else if (!still.value && !decoder && video.value) video.value.currentTime = 0;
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
  if (still.value && ready.value && last !== -Infinity) return;
  const force = last === -Infinity;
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
  if (!still.value && !image && v.readyState < 2) return;
  if (!force && image && image === paintedGif) return;
  paintedGif = image;
  const sourceWidth = still.value?.width || image?.displayWidth || v.videoWidth;
  const r = viewport(
    sourceWidth,
    still.value?.height || image?.displayHeight || v.videoHeight,
    fill.value,
    zoom.value,
    x.value,
    y.value,
  );
  const ctx = c.getContext("2d")!;
  const target=keying.value ? sourceCtx : ctx;
  if (keying.value) target.clearRect(0,0,240,240);
  else {ctx.fillStyle="black";ctx.fillRect(0,0,240,240);}
  scaler.draw(target, still.value || image || v, sourceWidth, r);
  if (keying.value) {
    const frame=sourceCtx.getImageData(0,0,240,240);
    if (detect && autoKey.value) {
      const color=borderColor(frame.data);
      if (color) {keyColor.value=color;detect=false;}
    }
    alpha=keyFrame(frame.data,keyColor.value,tolerance.value,feather.value);
    ctx.putImageData(frame,0,0);
  } else alpha=undefined;
  ready.value = true;
  if (!decoder && !still.value) {
    time.value = v.currentTime;
    duration.value = Number.isFinite(v.duration) ? v.duration : 0;
  }
}
function chooseFile(event: Event) {
  const input = event.target as HTMLInputElement;
  const file = input.files?.[0];
  input.value = "";
  if (file) void open("file", file);
}
function dropFile(event: DragEvent) {
  const file = event.dataTransfer?.files[0];
  if (file && !pending.value) void open("file", file);
}
async function open(source: "file" | "screen" | "camera", file?: File) {
  if (source === "file" && !file) return;
  if (switching.value) return;
  switching.value = true;
  let epoch = version;
  let replacing = false;
  let media: MediaStream | undefined;
  let bitmap: ImageBitmap | undefined;
  try {
    problem.value = "";
    const gif = file && (file.type === "image/gif" || /\.gif$/i.test(file.name));
    if (!file) {
      // Request capture within the click gesture. Cancelling keeps the old preview.
      if (!navigator.mediaDevices || (source === "screen" && !navigator.mediaDevices.getDisplayMedia))
        throw Error("共享屏幕和摄像头需要在 Chrome 或 Edge 通过 127.0.0.1 或 HTTPS 打开");
      media = source === "screen"
        ? await navigator.mediaDevices.getDisplayMedia({video:true,audio:false})
        : await navigator.mediaDevices.getUserMedia({video:true,audio:false});
    } else if (!gif && (file.type.startsWith("image/") || /\.(png|jpe?g|webp|bmp|avif)$/i.test(file.name))) {
      bitmap = await createImageBitmap(file);
    }
    if (epoch !== version) return;
    if (job.value?.running && !leaving.value) {
      await background("stop");
      if (problem.value || epoch !== version) return;
    }
    clear();
    replacing = true;
    epoch = version;
    const v = video.value!;
    sourceKind.value = file ? (gif || bitmap ? "picture" : "video") : source;
    name.value = file?.name || (source === "screen" ? "屏幕共享" : "摄像头");
    if (bitmap) {
      still.value = bitmap;
      bitmap = undefined;
    } else if (file && gif) {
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
      } else if (media) {
        stream = media;
        v.srcObject = media;
        media.getVideoTracks()[0].onended = clear;
        media = undefined;
      }
      if (file) await v.play();
      else void v.play().catch(e => { if (epoch === version) { clear(); problem.value = String(e); } });
    }
    if (version === epoch) {
      paused.value = false;
      if (still.value) { last = -Infinity; render(performance.now()); }
      else paint(performance.now());
    }
  } catch (e) {
    if (version === epoch) {
      const badVideo = file && url && video.value?.error;
      if (replacing) clear();
      if (badVideo) message.value = "无法解码视频，请尝试 H.264 MP4 或 WebM";
      else problem.value = e instanceof DOMException && e.name === "NotAllowedError" ? "已取消共享或未授予权限" : String(e);
    }
  } finally {
    bitmap?.close();
    media?.getTracks().forEach(t => t.stop());
    switching.value = false;
  }
}
let stillChanged = false;
function repaint() {
  if (ready.value) {
    last = -Infinity;
    render(performance.now());
    stillChanged = true;
  }
}
watch([zoom,x,y,fill,keyColor,tolerance,feather],repaint);
watch(keying,()=>{detect=true;picking.value=false;repaint();});
async function toggle() {
  if (!decoder) {
    if (paused.value) await video.value!.play();
    else video.value!.pause();
  } else if (paused.value && index >= decoder.tracks.selectedTrack.frameCount)
    index = 0;
  paused.value = !paused.value;
}
function jpeg() {
  const mask=alpha;
  return new Promise<Blob>((ok, no) =>
    (mask ? original : canvas.value!).toBlob(
      (b) => (b ? ok(mask ? new Blob(["PPA0", mask, b]) : b) : no(Error("编码失败"))),
      "image/jpeg",
      quality.value,
    ),
  );
}
async function start() {
  if (active.value || !targetValid.value || !ready.value) return;
  const ctrl = (controller = new AbortController());
  active.value = true;
  stopping = false;
  message.value = "正在连接…";
  try {
    if (paused.value && !still.value) await toggle();
    const session = await castSession(target.value, ctrl.signal);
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
      const hold = (paused.value || !!still.value) && !first && !stillChanged;
      stillChanged = false;
      const data = hold
        ? new Uint8Array([1]).buffer
        : await (await jpeg()).arrayBuffer();
      if (data.byteLength > 65536) throw Error("单帧过大，请降低 JPEG 画质或关闭抠色");
      const code = await session.send(data);
      if (code === 1) throw Error(keying.value ? "透明投屏需要支持背景抠色的固件，请升级固件或关闭背景抠色" : "设备无法解码 JPEG");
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
  source?: string;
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
const leaving = ref(false);
const job = ref<Task>(),
  problem = ref(""),
  pending = ref(false);
let polling = false,
  serial = 0;
function clock(ms: number) {
  const s = Math.floor(ms / 1000);
  return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0");
}
async function background(action = "status", value?: number | boolean, source = "video") {
  if (!localHost || (action === "status" && (pending.value || polling))) return;
  if (action === "start" && !targetValid.value) {
    problem.value = "请先填写或查找投屏设备的 Wi-Fi IP";
    return;
  }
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
            source,
            ip: target.value,
            key: localStorage.getItem("plugpet.ota.key"),
            quality: Math.round(quality.value * 100),
            fps: fps.value,
            zoom: zoom.value,
            x: x.value,
            y: y.value,
            loop: loop.value,
            fill: fill.value,
            keying:keying.value, autoKey:autoKey.value, color:keyColor.value, tolerance:tolerance.value, feather:feather.value,
          }
        : {};
    const result = await bridge<Task>("backgroundCast", {
      action,
      value,
      ...settings,
    });
    if (id !== serial) return;
    if (action === "stop") leaving.value = result.running;
    if (!result.running) leaving.value = false;
    if (result.running && !job.value?.running && !leaving.value) clear();
    job.value = result;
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
  <div class="modal toolPage cast" @dragover.prevent @drop.prevent="dropFile">
    <div class="wrap">
      <p v-if="problem" role="status">{{ problem }}</p>
      <section class="castTarget">
        <div class="castRow">
          <label><Wifi :size="16" />投屏设备
            <input v-model.trim="target" aria-label="投屏设备 IPv4" placeholder="192.168.1.100"
              :disabled="active || job?.running || pending" inputmode="decimal" />
          </label>
          <button v-if="localHost" :disabled="finding || active || job?.running" @click="findDevices">
            <RefreshCw :size="16" />{{ finding ? "正在查找…" : "查找设备" }}
          </button>
          <button class="outline" @click="$emit('network')">网络设置</button>
        </div>
        <div v-if="targets.length" class="castTargets">
          <button v-for="item in targets" :key="item.ip" @click="chooseTarget(item.ip)">
            {{ item.id }} · {{ item.ip }}
          </button>
        </div>
        <p v-if="scanNote">{{ scanNote }}</p>
      </section>
      <div class="sources">
        <label class="choose" :class="{selected:sourceKind==='picture'}"><ImageIcon />图片 / GIF
          <input type="file" aria-label="选择图片或 GIF" :disabled="switching || pending"
            accept="image/png,image/jpeg,image/webp,image/bmp,image/avif,image/gif,.png,.jpg,.jpeg,.webp,.bmp,.avif,.gif"
            @change="chooseFile" />
        </label>
        <label class="choose" :class="{selected:sourceKind==='video'}"><Film />视频
          <input type="file" aria-label="选择视频" :disabled="switching || pending"
            accept="video/*,.mp4,.m4v,.mov,.webm,.mkv,.avi" @change="chooseFile" />
        </label>
        <button :disabled="switching || pending" :aria-pressed="sourceKind==='screen'" @click="open('screen')"><Monitor />共享屏幕</button>
        <button :disabled="switching || pending" :aria-pressed="sourceKind==='camera'" @click="open('camera')"><Camera />摄像头</button>
      </div>
      <p v-if="job?.running && !leaving">选择新来源会结束后台串流。共享屏幕前请隐藏敏感内容。</p>
      <div v-if="job?.running && !leaving" class="grid">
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
            <strong>{{ job.name || job.status }}</strong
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
            可以关闭浏览器。保留 PlugPet
            服务窗口，重新打开「无线投屏」即可继续控制。
          </p>
          <div v-if="job.name" class="castRow">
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
            <label v-if="job.duration"
              ><input
                type="checkbox"
                :checked="job.loop"
                @change="background('loop', !job.loop)"
              />循环播放</label
            >
          </div>
          <p v-else>请在 Windows 中选择文件或确认共享。<button :disabled="pending" @click="background('stop')">返回浏览器投屏</button></p>
          <p>后台预览显示抠色前的原图，抠色参数在开始后台播放时生效。重新选择来源前请结束当前串流。</p>
        </section>
      </div>
      <div v-show="!job?.running || leaving" class="grid">
        <section>
          <div class="screen">
            <canvas :class="{keyed:keying,picking}" @click="pickColor" ref="canvas" width="240" height="240" v-show="ready" />
            <div v-if="!ready">
              <Monitor :size="48" />
              <p>点击上方选择来源，或拖入图片、GIF、视频</p>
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
          <div class="castRow">
            <button
              class="primary"
              :disabled="!targetValid || !ready || active"
              @click="start"
            >
              <Cast />{{ active ? "投屏中" : "开始投屏" }}
            </button>
            <button v-if="ready && !still" :disabled="!ready" @click="toggle">
              {{ paused ? "播放" : "暂停" }}
            </button>
            <button v-if="active" @click="stop"><Square />停止</button>
            <button v-if="ready" @click="clear">关闭来源</button>
          </div>
          <p role="status">
            {{
              message ||
              (!targetValid
                ? "仅本机预览。填入桌宠 IP 后可投屏，无需断开 USB。"
                : "音频在电脑播放，离开本页将停止投屏。")
            }}
          </p>
        </section>
        <section>
          <div class="bar">
            <h3><Settings2 />画面调整</h3>
            <button class="outline" @click="reset">重置画面</button>
          </div>
          <div class="castRow">
            <label><input type="checkbox" v-model="fill" />填满屏幕</label
            ><label><input type="checkbox" v-model="loop" />循环播放</label>
          </div>
          <div class="chroma">
            <label><input type="checkbox" v-model="keying" />背景抠色</label>
            <p v-if="!keying">投屏时暂时遮住桌宠画面，停止后恢复。</p>
            <template v-if="keying">
              <div class="castRow">
                <button :aria-pressed="autoKey" @click="detectColor">自动取色</button>
                <input type="color" aria-label="背景色" v-model="keyColor" @input="autoKey=false; picking=false" />
                <button :disabled="!ready" :aria-pressed="picking" @click="picking=!picking">{{picking?"取消取色":"画面取色"}}</button>
              </div>
              <label class="slider">容差 · {{tolerance}}<input type="range" min="0" max="180" v-model.number="tolerance" /></label>
              <label class="slider">羽化 · {{feather}}<input type="range" min="0" max="120" v-model.number="feather" /></label>
              <p>{{ picking ? "点击预览中的背景取色" : "棋盘格表示透明，设备上显示为纯黑，半透明边缘与黑色混合。需要新版 261204 固件。" }}</p>
            </template>
          </div>
          <label class="slider"
            >缩放 · {{ Math.round(zoom * 100) }}%<input
              type="range"
              min="1"
              max="12"
              step=".05"
              v-model.number="zoom"
          /></label>
          <label class="slider"
            >水平位置<input
              type="range"
              min="0"
              max="1"
              step=".001"
              v-model.number="x"
          /></label>
          <label class="slider"
            >垂直位置<input
              type="range"
              min="0"
              max="1"
              step=".001"
              v-model.number="y"
          /></label>
          <label class="slider"
            >目标帧率 · {{ fps }} fps<input
              type="range"
              min="5"
              max="25"
              v-model.number="fps"
          /></label>
          <label class="slider"
            >JPEG 画质 · {{ Math.round(quality * 100) }}%<input
              type="range"
              min=".3"
              max=".9"
              step=".01"
              v-model.number="quality"
          /></label>
          <div v-if="localHost" class="background">
            <h3><Film />后台串流</h3>
            <p>{{ leaving ? "正在结束旧任务，请关闭旧选择框。" : !targetValid ? "先填写或查找投屏设备。离线预览请用顶部「选择视频」。" : active ? "请先停止浏览器投屏。" : "在 Windows 重新选择文件或确认采集。关闭浏览器后继续投屏，请保留服务窗口。" }}</p>
            <fieldset class="bgSources" :disabled="!targetValid || active || pending || switching || leaving">
              <button @click="background('start', undefined, 'picture')"><ImageIcon />图片 / GIF</button>
              <button @click="background('start')"><Film />视频</button>
              <button @click="background('start', undefined, 'screen')"><Monitor />整个主屏幕</button>
              <button @click="background('start', undefined, 'camera')"><Camera />摄像头</button>
            </fieldset>
            <p v-if="job?.status && !leaving" role="status">{{ job.status }}</p>
          </div>
        </section>
      </div>
    </div>
  </div>
</template>
<style scoped>
.keyed {background:repeating-conic-gradient(#585858 0 25%,#383838 0 50%) 0/24px 24px}
.picking {cursor:crosshair}
.chroma {background:var(--surface);border-radius:10px;padding:2px 12px;margin-bottom:10px}
.chroma button[aria-pressed=true] {color:var(--accent);background:var(--wash)}
.chroma .castRow {margin:6px 0}
.chroma p {color:var(--quiet)}
.cast .castTarget {margin:0 0 16px;padding:0;background:none;border:0}
.castTarget label {font-size:14px}
.cast .castTarget input {max-width:340px;margin:0}
.cast .castTarget .castRow {align-items:center}
.cast .grid>section {padding:18px}
.cast .grid>section:first-child .castRow {margin:10px 0}
.cast .grid>section:first-child .bar {margin-bottom:8px}
.cast .grid>section:first-child strong {max-width:100%;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.cast .sources {gap:6px}
.cast .sources :is(button,.choose) {border-radius:5px}
@media(min-width:951px) and (min-height:680px) {
 .cast .grid > section:first-child {position:sticky;top:0}
}
.castTarget .castRow {margin:0;align-items:stretch}
.castTarget label {display:flex;align-items:center;gap:8px;flex:1;min-width:200px}
.castTarget input {flex:1;min-width:120px}
.castTarget p {margin:7px 0 0;color:var(--quiet);font-size:13px}
.castTargets {display:flex;flex-wrap:wrap;gap:6px;margin-top:9px}
.cast .sources :is(.selected,[aria-pressed=true]) {color:var(--accent);background:var(--wash);border-color:var(--accent)}
.cast .slider {display:grid;grid-template-columns:145px minmax(0,1fr);margin:0;min-height:44px}
.cast .slider input {margin:0}
.cast .background {border-top:1px solid var(--line);padding-top:18px;margin-top:18px}
.cast .background p {color:var(--quiet)}
.cast .bgSources {display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:8px;border:0;padding:0;margin:0;min-width:0}
.cast .background button {width:100%;justify-content:center}
.cast input {accent-color:var(--primary-fill)}
.cast .screen p {max-width:240px;padding:0 10px}
.cast .castRow .primary {flex:1;min-height:40px}
.sources {display:grid; grid-template-columns:repeat(auto-fit,minmax(135px,1fr));gap:10px;margin:16px 0}
.sources :is(button,.choose) {min-height:42px;justify-content:center;background:var(--pane);border:1px solid var(--line);border-radius:8px;margin:0;color:inherit;font-size:14px}
.sources .choose {position:relative;overflow:hidden}
.sources .choose input[type=file] {position:absolute;inset:0;width:100%;height:100%;padding:0;margin:0;opacity:0;cursor:pointer}
.choose input::file-selector-button {cursor:pointer}
.sources :is(.choose,button):is(:hover,:focus-within) {border-color:var(--accent);color:var(--accent)}
.sources .choose:has(:disabled) {opacity:.4}
.cast input[type=checkbox] {width:auto}
.cast .bar strong {min-width:0}
.cast .grid {align-items:start}

.wrap {
  max-width: 1100px;
  margin: auto;
}
 .bar,
.castRow,
h3 {
  display: flex;
  align-items: center;
  gap: 10px;
  flex-wrap: wrap;
}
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
  grid-template-columns: minmax(0,1.3fr) minmax(0,1fr);
  gap: 18px;
}
section {
  padding: 22px;
  background: var(--pane);
  border: 1px solid var(--line);
  border-radius: 8px;
  min-width: 0;
}
.screen {
  display: grid;
  place-items: center;
  background: #0b0b0b;
  color: #aab6c6;
  text-align: center;
  width: min(100%, clamp(210px, calc(100dvh - 445px), 460px));
  aspect-ratio: 1;
  margin: 0 auto 12px;
  border-radius: 12px;
  overflow: hidden;
}
canvas,
.screen img {
  width: 100%;
  height: 100%;
}
.castRow {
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
