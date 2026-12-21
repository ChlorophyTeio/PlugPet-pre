<script setup lang="ts">
import { ref, onUnmounted, watch } from "vue";
import {
  Folder,
  HardDrive,
  Download,
  ArrowUp,
  RefreshCw,
  File,
  FolderInput,
  Upload,
} from "lucide-vue-next";
import { channel } from "./bridge";
import { storage, validResource, type Entry } from "./files";
const props = defineProps<{ ip: string }>();
const path = ref(""),
  items = ref<Entry[]>([]),
  progress = ref(0),
  status = ref("点击读取目录，或选择电脑上的 sdcard 文件夹同步。"),
  busy = ref(false),
  loaded = ref(false);
const single = ref<HTMLInputElement>(),
  directory = ref<HTMLInputElement>();
let controller = new AbortController();
onUnmounted(() => controller.abort());
watch(
  () => props.ip,
  () => {
    controller.abort();
    loaded.value = false;
    items.value = [];
    path.value = "";
  },
);
async function run(job: (api: ReturnType<typeof storage>) => Promise<void>) {
  if (busy.value) return;
  controller = new AbortController();
  busy.value = true;
  progress.value = 0;
  try {
    await job(storage(await channel(props.ip, "files"), controller.signal));
  } catch (e) {
    status.value = controller.signal.aborted
      ? "已停止，已提交的文件保留，请刷新目录。"
      : String(e);
  } finally {
    busy.value = false;
  }
}
const join = (name: string) => (path.value ? path.value + "/" + name : name);
function browse(next = path.value) {
  void run(async (api) => {
    status.value = "读取目录中…";
    items.value = await api.list(next);
    path.value = next;
    loaded.value = true;
    status.value = items.value.length + " 项 · 点击文件下载，点击文件夹进入";
  });
}
function download(name: string) {
  void run(async (api) => {
    status.value = "下载 · " + name;
    const data = await api.download(join(name), (n) => (progress.value = n));
    const a = document.createElement("a");
    a.href = URL.createObjectURL(new Blob([data]));
    a.download = name;
    a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 30000);
    status.value = "已校验并下载 · " + name;
  });
}
function pick(input: HTMLInputElement, folder = false) {
  const all = Array.from(input.files || []);
  input.value = "";
  if (!all.length) return;
  const files = all
    .map((file) => {
      const parts = file.webkitRelativePath.split("/");
      if (
        parts[0] === "sdcard" ||
        !["anim", "img", "images", "ui", "fonts"].includes(parts[0])
      )
        parts.shift();
      return { file, target: folder ? parts.join("/") : join(file.name) };
    })
    .filter((f) => validResource(f.target));
  if (!files.length) {
    status.value =
      "请选择 sdcard 资源目录，或进入 anim、img、images、ui、fonts 子目录上传对应素材。";
    return;
  }
  if (
    folder &&
    !confirm(
      "检查 " +
        files.length +
        " 个资源文件，覆盖同路径的不同内容，跳过 " +
        (all.length - files.length) +
        " 个非素材文件。不会写入 config.txt 或删除其他文件。继续？",
    )
  )
    return;
  void run(async (api) => {
    let changed = 0;
    for (const [i, { file, target }] of files.entries()) {
      status.value = i + 1 + " / " + files.length + " · " + target;
      if (
        await api.upload(
          target,
          file,
          (n) => (progress.value = (i + n) / files.length),
          () => folder || confirm("覆盖 " + target + "？"),
        )
      )
        changed++;
      progress.value = (i + 1) / files.length;
    }
    items.value = await api.list(path.value);
    loaded.value = true;
    status.value =
      "已写入 " +
      changed +
      " 项，跳过 " +
      (all.length - changed) +
      " 项。" +
      (changed ? "请在终端发送 sr 重新加载。" : "");
  });
}
</script>
<template>
  <section class="card">
    <h3><HardDrive />TF 卡资源 <small>增量同步</small></h3>
    <div class="actions">
      <button class="primary" :disabled="busy" @click="directory?.click()">
        <FolderInput />同步文件夹
      </button>
      <button :disabled="busy || !path" @click="single?.click()">
        <Upload />上传到当前目录
      </button>
      <button :disabled="busy" @click="browse()">
        <RefreshCw />{{ loaded ? "刷新" : "读取目录" }}
      </button>
      <button v-if="busy" @click="controller.abort()">停止</button>
      <input
        ref="directory"
        type="file"
        hidden
        webkitdirectory
        multiple
        @change="pick(directory!, true)"
      />
      <input
        ref="single"
        type="file"
        hidden
        accept=".espimg,.txt,.bin"
        @change="pick(single!)"
      />
    </div>
    <p>配置请在工作区单独写入。同步只更新变化的素材，不删除卡上文件。</p>
    <progress v-if="busy" :value="progress" max="1" />
    <p role="status">{{ status }}</p>
    <template v-if="loaded">
      <div class="actions">
        <button
          :disabled="busy || !path"
          aria-label="上级目录"
          @click="browse(path.split('/').slice(0, -1).join('/'))"
        >
          <ArrowUp /></button
        ><strong>/{{ path }}</strong>
      </div>
      <div class="files">
        <button
          v-for="item in items"
          :key="item.name"
          :disabled="busy"
          @click="item.folder ? browse(join(item.name)) : download(item.name)"
        >
          <component :is="item.folder ? Folder : File" /><span>{{
            item.name
          }}</span
          ><Download v-if="!item.folder" />
        </button>
      </div>
    </template>
  </section>
</template>
<style scoped>
.card {
  margin-top: 16px;
  background: var(--pane);
  border: 1px solid var(--line);
  border-radius: 16px;
  padding: 22px;
}
h3,
.actions {
  display: flex;
  align-items: center;
  gap: 10px;
  flex-wrap: wrap;
  margin: 0 0 14px;
}
small,
p[role],
svg {
  color: var(--accent);
}
p,
strong {
  font-size: 13px;
  overflow-wrap: anywhere;
}
progress {
  width: 100%;
  accent-color: var(--accent);
}
.files {
  display: grid;
  grid-template-columns: repeat(auto-fill, minmax(210px, 1fr));
  gap: 6px;
  max-height: 245px;
  overflow: auto;
}
.files button {
  justify-content: flex-start;
  min-width: 0;
}
.files span {
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
  flex: 1;
  text-align: left;
}
</style>
