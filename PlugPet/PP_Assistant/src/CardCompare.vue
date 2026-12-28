<script setup lang="ts">
import { computed, ref, watch } from "vue";
import {
  ArrowLeftRight,
  CheckCircle2,
  Eye,
  EyeOff,
  FileQuestion,
  FileWarning,
  FolderOpen,
  LoaderCircle,
  RefreshCw,
} from "lucide-vue-next";
import { bridge, channel, localHost } from "./bridge";
import { storage } from "./files";
import { crc } from "./workspace";
import { compareCardFiles, comparisonCounts, localHashCandidates, type CardStamp } from "./storageCompare";
import { hashLocalFiles, readDeviceFiles, readFolderFiles } from "./cardAudit";

const props = defineProps<{ ip: string; visible: boolean }>();
const busy = ref(false);
const status = ref("读取两边目录后，比较路径、大小和 CRC32。只校对，不修改文件。");
const rows = ref<ReturnType<typeof compareCardFiles>>([]);
const showSame = ref(false);
const hostMode = ref(localHost);
const picked = ref<File[]>([]);
const folderName = ref("");
const folderInput = ref<HTMLInputElement>();
const lastCompared = ref("");

const counts = computed(() => comparisonCounts(rows.value));
const visibleRows = computed(() => (showSame.value ? rows.value : rows.value.filter((row) => row.state !== "same")));
const localLabel = computed(() => {
  if (hostMode.value) return "release/sdcard";
  return folderName.value ? "所选文件夹 / " + folderName.value : "尚未选择本地文件夹";
});
const stateText: Record<string, string> = {
  same: "一致",
  changed: "内容不同",
  "local-only": "仅本地有",
  "device-only": "仅 TF 卡有",
  unverified: "待核对",
};

watch(
  () => props.ip,
  () => {
    rows.value = [];
    lastCompared.value = "";
    status.value = "设备地址已改变，请重新开始校对。";
  },
);

function chooseFolder() {
  folderInput.value?.click();
}
function pickFolder(event: Event) {
  const input = event.target as HTMLInputElement;
  picked.value = Array.from(input.files || []);
  folderName.value = picked.value[0]?.webkitRelativePath.split("/")[0] || "";
  hostMode.value = false;
  rows.value = [];
  lastCompared.value = "";
  status.value = picked.value.length
    ? "已选择 " + picked.value.length + " 个本地文件，点击开始校对。"
    : "没有选择本地文件夹。";
  input.value = "";
}
function usePublished() {
  hostMode.value = true;
  picked.value = [];
  folderName.value = "";
  rows.value = [];
  lastCompared.value = "";
  status.value = "已选择发布目录 sdcard，点击开始校对。";
}
function formatSize(bytes: number) {
  if (bytes < 1024) return bytes + " B";
  if (bytes < 1024 * 1024) return (bytes / 1024).toFixed(1) + " KB";
  return (bytes / 1024 / 1024).toFixed(2) + " MB";
}
function filePath(file: File) {
  return file.webkitRelativePath.split("/").slice(1).join("/") || file.name;
}

async function run() {
  if (busy.value || !props.ip) return;
  if (!hostMode.value && !picked.value.length) {
    status.value = "请先选择本地 sdcard 文件夹。";
    return;
  }
  busy.value = true;
  rows.value = [];
  lastCompared.value = "";
  try {
    status.value = "正在读取设备 TF 卡目录和文件校验值…";
    const api = storage(await channel(props.ip, "files"), new AbortController().signal);
    const remote = await readDeviceFiles(api, (path, count) => {
      status.value = "正在校验 TF 卡 · 已完成 " + count + " 个 · " + path;
    });
    let local: CardStamp[];
    if (hostMode.value) {
      status.value = "正在读取本地 release/sdcard…";
      const scan = await bridge<{ files: { path: string; size: number }[] }>("sdcardScan");
      local = scan.files.map((file) => ({ path: file.path, size: file.size }));
      const needed = localHashCandidates(local, remote);
      if (needed.length) {
        status.value = "正在计算本地文件 CRC32（0 / " + needed.length + "）…";
        const sums = await hashLocalFiles(
          local,
          needed,
          async (paths) => {
            const result = await bridge<{ files: { path: string; crc: string }[] }>("sdcardCrc", { paths });
            return result.files.map((file) => ({ path: file.path, sum: file.crc }));
          },
          (done, total) => (status.value = "正在计算本地文件 CRC32（" + done + " / " + total + "）…"),
        );
        local = local.map((file) =>
          sums.has(file.path.toLowerCase()) ? { ...file, sum: sums.get(file.path.toLowerCase()) } : file,
        );
      }
    } else {
      local = await readFolderFiles(
        picked.value,
        filePath,
        crc,
        (done, total) => (status.value = "正在读取本地文件夹（" + done + " / " + total + "）…"),
      );
    }
    rows.value = compareCardFiles(local, remote);
    const result = counts.value;
    lastCompared.value = new Date().toLocaleTimeString();
    status.value =
      "校对完成：" +
      (result.same + result.changed + result.localOnly + result.deviceOnly + result.unverified
        ? result.same + " 个一致，" + result.changed + " 个内容不同，" + result.localOnly + " 个仅本地，" +
          result.deviceOnly + " 个仅 TF 卡，" + result.unverified + " 个待核对。"
        : "两边目录都是空的。");
    if (result.same && !result.changed && !result.localOnly && !result.deviceOnly && !result.unverified) showSame.value = true;
  } catch (error) {
    status.value = "校对失败：" + String(error);
  } finally {
    busy.value = false;
  }
}
</script>

<template>
  <section class="compare">
    <header>
      <div>
        <h3><ArrowLeftRight />本地 sdcard ↔ ESP32 TF 卡</h3>
        <p>只读校对路径、大小和 CRC32。不会自动上传、删除或覆盖文件。</p>
      </div>
      <button class="primary" :disabled="busy || !ip" @click="run">
        <LoaderCircle v-if="busy" class="spin" /><RefreshCw v-else />{{ busy ? "校对中…" : "开始校对" }}
      </button>
    </header>

    <div class="sourceRow">
      <div>
        <strong>本地母本</strong>
        <span>{{ localLabel }}</span>
      </div>
      <div class="sourceActions">
        <input ref="folderInput" class="hiddenInput" type="file" webkitdirectory multiple @change="pickFolder" />
        <button class="outline" :disabled="busy" @click="chooseFolder"><FolderOpen />选择本地文件夹</button>
        <button v-if="!hostMode && localHost" class="quiet" :disabled="busy" @click="usePublished"><RefreshCw />使用发布目录</button>
      </div>
      <div>
        <strong>设备 TF 卡</strong>
        <span>Wi-Fi · {{ ip || "未连接" }}</span>
      </div>
    </div>

    <p class="status" :class="{ failed: status.startsWith('校对失败') }" role="status">{{ status }}</p>

    <template v-if="rows.length">
      <div class="summary">
        <span class="chip same"><CheckCircle2 />一致 <b>{{ counts.same }}</b></span>
        <span class="chip changed"><FileWarning />内容不同 <b>{{ counts.changed }}</b></span>
        <span class="chip local-only">仅本地有 <b>{{ counts.localOnly }}</b></span>
        <span class="chip device-only">仅 TF 卡有 <b>{{ counts.deviceOnly }}</b></span>
        <span v-if="counts.unverified" class="chip unverified"><FileQuestion />待核对 <b>{{ counts.unverified }}</b></span>
        <button class="showSame" :aria-pressed="showSame" :disabled="!counts.same" @click="showSame = !showSame">
          <Eye v-if="showSame" /><EyeOff v-else />{{ showSame ? "隐藏一致项" : "显示一致项" }}
        </button>
      </div>
      <div class="resultHead">
        <span>文件 / 相对路径</span><span>大小</span><span>校对结果</span>
      </div>
      <div class="rows" role="table" aria-label="sdcard 与 TF 卡校对结果">
        <div v-if="!visibleRows.length" class="allSame"><CheckCircle2 />两边文件完全一致。</div>
        <div v-for="row in visibleRows" :key="row.path" class="resultRow" :class="row.state" role="row">
          <span class="path" role="cell" :title="row.path">{{ row.path }}</span>
          <span class="size" role="cell">{{ row.local ? formatSize(row.local.size) : row.device ? formatSize(row.device.size) : "—" }}</span>
          <span class="verdict" role="cell">{{ stateText[row.state] }}</span>
        </div>
      </div>
      <small v-if="lastCompared">本次校对时间 {{ lastCompared }}。内容不同表示两边都有该文件，但 CRC32 不一致；待核对表示大小不同或缺少校验值。</small>
    </template>
    <p v-else-if="!busy" class="emptyHint">
      默认比较本机发布目录 <code>release/sdcard/</code>。也可以选择从 TF 卡复制到电脑的整个 sdcard 文件夹。设备端的大小与 CRC32 通过 Wi-Fi 读取。
    </p>
  </section>
</template>

<style scoped>
.compare { background: var(--pane); border: 1px solid var(--line); border-radius: 16px; padding: 24px; min-width: 0; container-type: inline-size; }
.compare header { display: flex; align-items: flex-start; justify-content: space-between; gap: 14px; flex-wrap: wrap; border: 0; background: none; padding: 0; }
.compare h3 { display: flex; align-items: center; gap: 9px; margin: 0 0 8px; font-size: 17px; }
.compare p { font-size: 13px; line-height: 1.6; }
.compare svg { width: 17px; height: 17px; }
.compare > header p { color: var(--quiet); margin: 0; }
.spin { animation: spin 1s linear infinite; }
@keyframes spin { to { transform: rotate(360deg); } }
.sourceRow { display: grid; gap: 8px; margin-top: 18px; }
.sourceRow > div { display: flex; align-items: center; gap: 10px; flex-wrap: wrap; }
.sourceRow > div > strong { min-width: 76px; font-size: 13px; }
.sourceRow > div > span { color: var(--accent); font-size: 13px; overflow-wrap: anywhere; }
.sourceActions { gap: 6px !important; margin-bottom: 5px; }
.hiddenInput { display: none; }
.quiet { background: none; color: var(--quiet); font-size: 12px; }
.status { margin: 14px 0; padding: 10px 12px; border-left: 2px solid var(--accent); border-radius: 0 8px 8px 0; background: var(--wash); color: var(--accent); overflow-wrap: anywhere; }
.status.failed { border-color: #d9822b; color: #df9d4e; }
.summary { display: flex; gap: 6px; flex-wrap: wrap; align-items: center; margin: 14px 0 12px; }
.chip { display: inline-flex; align-items: center; gap: 5px; font-size: 12px; padding: 5px 8px; border-radius: 7px; background: var(--surface); color: var(--quiet); }
.chip b { font-size: 13px; font-weight: 600; }
.chip.same { color: #60b58e; }
.chip.changed { color: #e0a153; }
.chip.local-only { color: #4da8cb; }
.chip.device-only { color: #bc8bd9; }
.chip.unverified { color: #aaa; }
.showSame { margin-left: auto; font-size: 12px; color: var(--quiet); padding: 6px 8px; border: 1px solid var(--line); }
.resultHead, .resultRow { display: grid; grid-template-columns: minmax(0, 1fr) 82px 92px; align-items: center; gap: 10px; padding: 8px 10px; }
.resultHead { color: var(--quiet); font-size: 12px; border-bottom: 1px solid var(--line); }
.rows { max-height: 330px; overflow: auto; border: 1px solid var(--line); border-radius: 9px; }
.resultRow { min-height: 45px; font-size: 13px; border-bottom: 1px solid var(--line); }
.resultRow:last-child { border-bottom: 0; }
.resultRow .path { overflow-wrap: anywhere; font-family: Consolas, "Microsoft YaHei", monospace; font-size: 12px; }
.resultRow .size { color: var(--quiet); font-size: 12px; white-space: nowrap; }
.resultRow .verdict { font-size: 12px; }
.resultRow.changed .verdict { color: #e0a153; }
.resultRow.local-only .verdict { color: #4da8cb; }
.resultRow.device-only .verdict { color: #bc8bd9; }
.resultRow.unverified .verdict { color: #aaa; }
.resultRow.same .verdict { color: #60b58e; }
.allSame { display: flex; align-items: center; justify-content: center; gap: 8px; padding: 26px 12px; color: #60b58e; }
.emptyHint { color: var(--quiet); margin: 14px 0 0; }
.compare small { display: block; color: var(--quiet); margin-top: 9px; line-height: 1.5; font-size: 12px; }
code { color: var(--accent); }
@container (max-width: 520px) {
  .compare { padding: 16px; }
  .resultHead, .resultRow { grid-template-columns: minmax(0, 1fr) 70px 76px; gap: 6px; }
  .showSame { margin-left: 0; }
}
</style>
