<script setup lang="ts">
import { computed } from "vue";
import { Download, HardDrive, Wifi, FolderInput, ArrowRight } from "lucide-vue-next";
import Files from "./Files.vue";
import CardCompare from "./CardCompare.vue";

const props = defineProps<{
  backupStatus: string;
  transferring: boolean;
  busy: boolean;
  visible: boolean;
  connected: boolean;
  wifiIp: string;
  wireless: boolean;
  firmware: string;
}>();
const emit = defineEmits<{ backup: []; network: [] }>();
const supportsFiles = computed(() => /^ppnet-(?:3\.|[0-9]{6}$)/.test(props.firmware || ""));
</script>

<template>
  <div class="modal toolPage storage">
    <div class="wrap">
      <header>
        <div>
          <small>ESP32-S3　/　备份与储存</small>
          <h2>备份与储存</h2>
          <p>备份设备配置，管理本机 sdcard 母本与 ESP32 TF 卡的素材和文件。</p>
        </div>
        <span class="routeState"><HardDrive />本机母本 · 设备 TF 卡</span>
      </header>

      <section class="backup">
        <div>
          <h3><Download />设备配置备份</h3>
          <p>通过 UART 或 Wi-Fi 从设备读取 config.txt，包含触摸事件、阈值和资源索引。不会修改工作区草稿，也不包含素材或 Wi-Fi 密码。</p>
          <small role="status">{{ transferring ? backupStatus : !connected ? "请先连接设备" : backupStatus || "保存为 device-backup.txt" }}</small>
        </div>
        <button class="primary" :disabled="!connected || transferring || busy" @click="emit('backup')">
          <Download />{{ transferring ? "读取中…" : "备份设备配置" }}
        </button>
      </section>

      <template v-if="!wireless || !supportsFiles">
        <section class="notReady">
          <div>
            <h3><Wifi />TF 卡文件操作</h3>
            <p v-if="!wireless">浏览或校对 ESP32 TF 卡需要先用 Wi-Fi 连接设备。USB 串口控制连接仍可用于配置备份；本机 sdcard 母本始终可以查看。</p>
            <p v-else>请升级设备固件以启用无线 TF 卡和文件校对。</p>
          </div>
          <button v-if="!wireless" class="outline" @click="emit('network')"><ArrowRight />前往网络连接</button>
        </section>
      </template>
      <div v-else :inert="transferring" class="storageGrid">
        <div class="stack">
          <CardCompare :ip="wifiIp" :visible="visible" />
          <Files :ip="wifiIp" />
        </div>
        <aside class="guide">
          <h3><FolderInput />本地 sdcard 母本</h3>
          <p>本机发布目录的 <code>sdcard/</code> 是可拷入 TF 卡的完整母本。素材制作导出和配置调优完成后，应把最终文件与配置同步到这里。</p>
          <p>校对会读取两边目录，并依次比较路径、字节数和 CRC32 校验和。校对只读，不会上传、删除或覆盖任何文件。</p>
          <small>Wi-Fi 直连 TF 卡进行校对；USB 主连接仍可备份配置。</small>
        </aside>
      </div>
    </div>
  </div>
</template>

<style scoped>
.storage { container-type: inline-size; }
.wrap { max-width: 1240px; margin: auto; display: grid; gap: 16px; }
header, section { background: var(--pane); border: 1px solid var(--line); border-radius: 16px; padding: 24px; }
header { height: auto; display: flex; align-items: center; justify-content: space-between; gap: 18px; flex-wrap: wrap; padding: 24px; background: linear-gradient(105deg, var(--wash), var(--pane) 68%); }
h2 { margin: 8px 0; font-size: 22px; }
h3 { display: flex; align-items: center; gap: 9px; margin: 0 0 14px; font-size: 17px; }
p { font-size: 14px; line-height: 1.65; }
small { color: var(--accent); line-height: 1.6; }
svg { width: 18px; height: 18px; }
.routeState { display: inline-flex; align-items: center; gap: 8px; padding: 9px 12px; border: 1px solid var(--line); border-radius: 10px; color: var(--accent); font-size: 13px; }
.backup { display: flex; align-items: center; gap: 22px; flex-wrap: wrap; }
.backup div { flex: 1 1 360px; min-width: 0; }
.notReady { display: flex; align-items: center; justify-content: space-between; gap: 18px; flex-wrap: wrap; }
.notReady > div { flex: 1 1 420px; }
.storageGrid { display: grid; grid-template-columns: minmax(0, 1fr) minmax(230px, 280px); gap: 16px; align-items: start; }
.stack { display: grid; gap: 16px; min-width: 0; }
.guide { background: var(--pane); border: 1px solid var(--line); border-radius: 16px; padding: 22px; min-width: 0; }
.guide p { color: var(--quiet); }
.guide code { color: var(--accent); }
.guide small { display: block; }
@container (max-width: 860px) { .storageGrid { grid-template-columns: minmax(0, 1fr); } }
@container (max-width: 600px) { header, section, .guide { padding: 16px; } }
</style>
