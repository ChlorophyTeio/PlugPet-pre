<script setup lang="ts">
import { ref, computed } from "vue";
import Media from "./Media.vue";
const media = ref(false);
import { watch, watchEffect } from "vue";
import { defaults, thresholds, type sample } from "./touch";
const scale = computed(() =>
  Math.max(30, ...(props.live ?? []).map((c) => c.press * 1.25)),
);
function percent(v: number | null) {
  return Math.min(100, Math.max(0, ((v ?? 0) * 100) / scale.value)) + "%";
}
const tuning = ref(false),
  pairs = ref(defaults()),
  thresholdError = ref("");
function addResource(raw: string) {
  text.value = raw;
  inspection.value = "新资源需解压到 TF 卡";
  persist();
}
import {
  MousePointer2,
  Activity,
  Images,
  Folder,
  X,
  FileOutput,
  ArrowDownToLine,
  FolderOpen,
  Download,
  Upload,
  Usb,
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
  live?: ReturnType<typeof sample>;
  connected: boolean;
  visible: boolean;
  ask: (cmd: string) => Promise<string>;
  send: (cmd: string) => Promise<void>;
  download: (file: Blob, name: string) => void;
}>();
const emit = defineEmits<{
  close: [];
  connect: [];
  transfer: [boolean];
  use: [string];
}>();
const local = "plugpet.config.v1";
const text = ref(""),
  status = ref("打开本地 config.txt，或连接 ESP32 后读取设备配置。"),
  source = ref("未加载");
let original = "";
const pending = ref(false);
const noReply = ref(false);
watchEffect((cleanup) => {
  noReply.value = false;
  if (!props.visible || !props.connected || !tuning.value || pending.value)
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
const anim = ref(0),
  x = ref(-1),
  y = ref(-1),
  loops = ref(0),
  mirror = ref(""),
  back = ref(false);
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
    status.value = "阈值已更新到工作区。点击「写入设备」保存到 TF 卡并重载。";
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
}
function replace(raw: string, name: string, files?: File[]) {
  parseConfig(raw);
  if (
    text.value &&
    raw !== text.value &&
    !confirm("替换工作区配置？未下载的事件修改会被覆盖。")
  )
    return;
  original = raw;
  inspection.value = files ? inspectFiles(raw, files) : "";
  text.value = raw;
  source.value = name;
  index.value = 0;
  reset();
  status.value = "已加载配置。素材仍保存在 TF 卡，不通过串口传图。";
  persist();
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
    status.value = "事件已更新至工作区，尚未写入设备。";
    persist();
  } catch (err) {
    status.value = String(err);
  }
}
function change(i: number, d: number) {
  const list = actions.value.slice();
  const [s] = list.splice(i, 1);
  if (d) list.splice(i + d, 0, s);
  store(list);
}
function apply() {
  const list = actions.value.slice();
  list[edit.value < 0 ? list.length : edit.value] = cmd.value.trim();
  store(list);
}
function build() {
  if (
    ![x.value, y.value, loops.value, anim.value].every(Number.isInteger) ||
    loops.value < 0 ||
    loops.value > 65535 ||
    ![x.value, y.value].every((v) => v >= -1 && v < 240) ||
    anim.value < 0 ||
    anim.value > 15 ||
    (back.value && !loops.value)
  ) {
    status.value = "检查编号、坐标与次数。完成回报需要有限播放次数。";
    return;
  }
  cmd.value =
    "sa:" +
    [
      anim.value,
      x.value === -1 ? "" : x.value,
      y.value === -1 ? "" : y.value,
      mirror.value,
      loops.value,
    ].join(",") +
    (back.value ? ",,,b" : "");
}
async function run(line: string) {
  try {
    checkCommand(line);
    await props.send(line.replace(/^(sa|su|ev|pl|ul|ef|cn),/i, "$1:"));
    status.value = "已发送 " + line;
  } catch (err) {
    status.value = String(err);
  }
}
function download(raw: string, name = "config.txt") {
  props.download(new Blob([raw], { type: "text/plain" }), name);
}
async function transfer(write: boolean) {
  if (pending.value) return;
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
      download(remote, "device-backup.txt");
      throw Error(
        "设备配置与工作区来源不一致，已停止写卡并下载设备副本。请先保存草稿，再读取设备。",
      );
    }
    if (remote === text.value) {
      status.value = "配置已一致，无需重复写卡。";
      return;
    }
    if (
      !confirm(
        "将下载旧配置备份并替换 TF 卡 config.txt，设备将重新加载。继续吗？",
      )
    ) {
      status.value = "已取消";
      return;
    }
    download(remote, "device-backup.txt");
    await writeDevice(
      text.value,
      props.ask,
      (n) => (status.value = "发送配置 " + n + "%"),
    );
    original = text.value;
    status.value = "设备已确认写入并重载。可用设备测试检查事件。";
    persist();
  } catch (err) {
    status.value = String(err);
  } finally {
    pending.value = false;
    emit("transfer", false);
  }
}
</script>
<template>
  <fieldset :disabled="pending" class="work">
    <div class="rail">
      <div class="identity">
        <div class="pet"><i /><i /></div>
        <div>
          <strong>PlugPet</strong>
          <div>ESP32-S3</div>
        </div>
      </div>
      <div class="captionTitle">工作区</div>
      <div class="sections">
        <button
          :class="{ chosen: !media && !tuning }"
          @click="
            media = false;
            tuning = false;
          "
        >
          <MousePointer2 />触摸事件
        </button>
        <button
          :class="{ chosen: tuning }"
          @click="
            media = false;
            tuning = true;
          "
        >
          <Activity />触摸阈值
        </button>
        <button
          :class="{ chosen: media }"
          @click="
            media = true;
            tuning = false;
          "
        >
          <Images />素材制作
        </button>
      </div>

      <div class="captionTitle">配置文件</div>
      <div class="files">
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
      <div class="device">
        <i :class="{ online: connected }" />{{
          connected ? "串口已连接" : "设备未连接"
        }}
      </div>
    </div>
    <div class="desk">
      <div class="bar">
        <strong>{{
          media ? "素材制作" : tuning ? "触摸阈值" : "触摸事件"
        }}</strong><span class="grow" />
        <button @click="emit('connect')">
          <Usb />{{ connected ? "断开" : "连接设备" }}
        </button>
        <button :disabled="!connected" @click="transfer(false)">
          <ArrowDownToLine />读取设备
        </button>
        <button
          class="primary"
          :disabled="!connected || !text || !!cmd || !!thresholdError"
          @click="transfer(true)"
        >
          <Upload />写入设备
        </button>
        <button
          aria-label="关闭工作区"
          title="关闭工作区"
          @click="emit('close')"
        >
          <X />
        </button>
      </div>
      <div class="summaryLine">
        <b :title="source">{{ source }}</b><span>
          {{ cfg.resources.filter((r) => r.kind === "anim").length }} 个动画 ·
          {{ cfg.resources.filter((r) => r.kind === "img").length }} 张图片 ·
          {{ cfg.resources.filter((r) => r.kind === "ui").length }}
          个界面 </span
        ><span v-if="inspection">{{ inspection }}</span>
      </div>
      <div class="bodyPane">
        <Media
          v-show="media"
          :active="media && visible"
          :base="text"
          :download="props.download"
          @add="addResource"
        />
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
        <div class="columns" v-show="!media && !tuning">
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
                @click="
                  edit = i;
                  cmd = s;
                "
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
            <div class="resources">
              <button
                v-for="r in cfg.resources"
                @click="
                  r.kind === 'anim'
                    ? ((anim = r.id), (cmd = 'sa:' + r.id))
                    : (cmd = (r.kind === 'img' ? 'pl:img,' : 'su:') + r.id)
                "
              >
                {{
                  r.kind === "anim"
                    ? "动画"
                    : r.kind === "img"
                      ? "预载图片"
                      : "界面"
                }}
                {{ r.id }} · {{ r.name }}
              </button>
            </div>
            <div class="tools params">
              <label>动画<input type="number" v-model.number="anim" /></label>
              <label>X<input type="number" v-model.number="x" /></label>
              <label>Y<input type="number" v-model.number="y" /></label>
              <label>次数<input type="number" v-model.number="loops" /></label>
              <select v-model="mirror">
                <option value="">原图</option>
                <option value="x">水平翻转</option>
                <option value="y">垂直翻转</option>
                <option value="xy">双向翻转</option>
              </select>
              <label><input type="checkbox" v-model="back" />回报</label>
              <button @click="build">生成指令</button>
            </div>
            <p>坐标 -1 居中，次数 0 循环。可选择资源或手动输入串口指令。</p>
            <input
              placeholder="例如 sa:0 或 su:0"
              v-model="cmd"
              @keydown.enter.prevent="cmd && text && apply()"
            />
            <div class="tools bottom">
              <button @click="reset">清空</button><span class="grow"></span>
              <button :disabled="!cmd || !connected" @click="run(cmd)">
                立即执行
              </button>
              <button class="primary" :disabled="!cmd || !text" @click="apply">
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
:global(.studio.modal) {
  padding: 0;
  width: min(1440px, 96vw);
  height: min(920px, 94dvh);
  overflow: hidden;
  border: 1px solid var(--line);
}
.studio .work {
  height: 100%;
  display: grid;
  grid-template-columns: clamp(190px, 17vw, 238px) minmax(0, 1fr);
  grid-template-rows: minmax(0, 1fr);
  --surface: #fff;
  --bg: #f2f7f9;
  --sub: #536873;
  --soft: color-mix(in srgb, var(--accent) 13%, transparent);
  background: var(--bg);
}
.dark .studio .work {
  --surface: #1b252a;
  --bg: #10171b;
  --sub: #abc0ca;
}
.rail,
.bar,
.feedback,
.events,
.editor,
.sensors > div {
  background: var(--surface);
}
.rail {
  display: flex;
  flex-direction: column;
  padding: 24px 14px 14px;
  border-right: 1px solid var(--line);
  overflow: auto;
}
.identity,
.device,
.bar,
.summaryLine {
  display: flex;
  align-items: center;
  gap: 10px;
}
.identity {
  padding: 0 8px;
  color: var(--sub);
  font-size: 12px;
}
.identity strong {
  display: block;
  font-size: 19px;
  color: var(--accent);
  margin-bottom: 3px;
}
.pet {
  background: var(--primary-fill);
  border-radius: 15px;
  width: 50px;
  height: 46px;
  display: flex;
  align-items: center;
  justify-content: center;
  gap: 10px;
  position: relative;
}
.pet:before {
  content: "";
  position: absolute;
  inset: 9px 5px;
  background: #122935;
  border: 2px solid white;
  border-radius: 12px;
}
.pet i {
  z-index: 1;
  width: 4px;
  height: 10px;
  border-radius: 4px;
  background: #75f4cf;
}
.captionTitle {
  padding: 26px 14px 10px;
  font-size: 12px;
  color: var(--sub);
  letter-spacing: 1px;
}
.sections,
.files {
  display: grid;
  gap: 4px;
}
.rail button {
  width: 100%;
  justify-content: flex-start;
  height: 42px;
  padding: 0 14px;
  gap: 12px;
}
.rail .chosen {
  color: var(--accent);
  background: var(--soft);
  font-weight: 700;
}
.device {
  margin-top: auto;
  padding: 20px 12px 6px;
  color: var(--sub);
  font-size: 13px;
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
  padding: 16px 22px;
  border-bottom: 1px solid var(--line);
  gap: 6px;
}
.bar strong {
  font-size: 21px;
}
.bar button:last-child {
  margin-left: 6px;
}
.bodyPane {
  overflow: auto;
  padding: 0 clamp(16px, 2vw, 32px) 24px;
  flex: 1;
  scrollbar-width: thin;
}
.work .summaryLine {
  margin: 0;
  padding: 16px clamp(16px, 2vw, 32px);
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
.params button {
  background: var(--soft);
  color: var(--accent);
}
</style>
