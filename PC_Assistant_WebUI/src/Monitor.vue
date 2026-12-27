<script setup lang="ts">
import { ref, watch, computed } from "vue";
import { bridge, applyMonitorLink } from "./bridge";
import Graph from "./Graph.vue";
import { ConfigDeviceError, readPlugins, writePlugins } from "./workspace";
import { profile, decodeProfile, type State, type Params } from "./pluginProfile";
const props = defineProps<{visible:boolean; connected:boolean; link:string; transferring:boolean; ask:(line:string)=>Promise<string>}>();
const emit = defineEmits<{transfer:[boolean]}>();
const state = ref<State>(),
  snapshot = ref(""),
  status = ref("正在读取 Monitor 配置…"),
  busy = ref(false);
const dirty = computed(
  () => state.value && JSON.stringify(state.value) !== snapshot.value,
);
const params = ref<Params>(),
  original = ref("");
const changed = computed(
  () => params.value && JSON.stringify(params.value) !== original.value,
);
const titles: Record<string, string> = {
  typing_min_keys: "最少按键数",
  typing_window_ms: "统计窗口 (ms)",
  typing_prob: "打字概率 (%)",
  game_prob: "游戏概率 (%)",
  watch_prob: "观影概率 (%)",
  browse_prob: "浏览概率 (%)",
  browse_exe: "浏览器进程",
  watch_exe: "播放器进程",
  game_exe: "游戏进程",
  browser_exe: "浏览器进程",
  prob_player: "播放器概率 (%)",
  prob_browser: "浏览器概率 (%)",
  prob_fullscreen: "全屏概率 (%)",
  slot_count: "槽位数",
  spawn_interval_ms: "生成间隔 (ms)",
  fall_min_ms: "最短下落 (ms)",
  fall_max_ms: "最长下落 (ms)",
  fall_distance: "下落距离",
  margin_ms: "余量 (ms)",
  size: "尺寸",
  font: "字号",
  layer: "图层",
  enter: "进入指令",
  after: "延迟指令",
  exit: "退出指令",
  delay_ms: "延时 (ms)",
};
async function syncPlugins(upload: boolean) {
  if (!state.value || busy.value || props.transferring || !props.connected) return;
  if (dirty.value || changed.value) {
    status.value = "请先保存连线和插件参数，或刷新放弃更改。";
    return;
  }
  busy.value = true;
  emit("transfer",true);
  const progress = (n:number) => status.value = "同步插件配置 · " + n + "%";
  const keys = Object.keys(titles);
  try {
    status.value = "正在核对插件配置…";
    const local = await bridge<State>("monitor");
    if (local.revision !== state.value.revision) throw Error("本机配置已变更，请刷新后重试");
    const files: Params[] = [];
    for (const {name} of [...local.monitors,...local.executors]) {
      try { files.push(await bridge<Params>("parameters",{name})); }
      catch (e) { if (!String(e).includes("没有独立配置文件")) throw e; }
    }
    const old = await readPlugins(props.ask,progress);
    const current = profile(local,files,keys);
    if (old === current) { status.value="本机与设备插件配置一致。"; return; }
    if (upload) {
      if (old !== null && !old.startsWith("PPPLUGIN1\n")) throw Error("卡上 plugins.txt 已被其他文件占用");
      decodeProfile(current,local,files,keys);
      if (!confirm("将本机已保存的插件开关、连线、常驻设置和支持的参数写入设备 TF 卡 plugins.txt？\n" +
          (old === null ? "首次写入。" : "将替换卡上现有的插件配置。") + "不上传 DLL。")) {
        status.value="已取消上传。"; return;
      }
      await writePlugins(current,old,props.ask,progress);
      status.value="已写入设备 plugins.txt，回读校验通过。";
      return;
    }
    if (old === null) throw Error("卡上没有插件配置，请先上传");
    const {next,changes} = decodeProfile(old,local,files,keys);
    const details = changes.map(p=>p.name + " · " + JSON.stringify(p.values)).join("\n");
    if (!confirm("从可信设备恢复到本机？将覆盖插件开关、冷却时间、常驻和 " + next.links.length +
        " 条连线，运行中的 Monitor 会重载。\n参数变更（请核对响应指令）\n" + (details || "无"))) {
      status.value="已取消恢复。"; return;
    }
    const undo: Params[] = [];
    try {
      for (const change of changes) {
        const saved = await bridge<Params>("update",change);
        undo.push({...files.find(p=>p.name===change.name)!,revision:saved.revision});
      }
      const saved = await bridge<State>("save",next);
      state.value=saved;
      snapshot.value=JSON.stringify(saved);
      params.value=undefined;
      status.value="已从设备恢复插件配置，原文件已备份。";
    } catch (e) {
      const failed: string[] = [];
      for (const item of undo.reverse()) {
        try { await bridge("update",item); } catch { failed.push(item.name); }
      }
      throw Error(String(e)+"。请刷新核对本机配置。" + (failed.length ? "未能回滚："+failed.join("、") : ""));
    }
  } catch (e) {
    const code=e instanceof ConfigDeviceError ? e.code : "";
    status.value=code === "changed" ? "设备配置已变更，请重新读取后再操作。" :
      code === "card" ? "请插入可用的 TF 卡，再同步插件配置。" :
      code === "session" ? "请确认固件已更新至 261220 或更高版本。" : String(e);
  } finally {
    busy.value=false;
    emit("transfer",false);
  }
}
async function settings(name: string, save = false) {
  if (!save && changed.value && !confirm("放弃当前参数修改？")) return;
  if (save && !confirm("备份并更新 " + name + " 的独立配置？")) return;
  busy.value = true;
  try {
    const result = await bridge<Params>(
      save ? "update" : "parameters",
      save ? params.value : { name },
    );
    params.value = result;
    original.value = JSON.stringify(result);
    status.value = save
      ? "参数已保存，Monitor 将自动重载。"
      : "参数单独保存，不改变插件连线。";
  } catch (e) {
    status.value = String(e);
  } finally {
    busy.value = false;
  }
}
defineExpose({
  unsaved: computed(() => !!(busy.value || dirty.value || changed.value)),
});
async function saveAll() {
  if (!state.value || busy.value || (!dirty.value && !changed.value)) return;
  if (!confirm("保存已修改的插件参数和连线？运行中的 Monitor 将重新加载。")) return;
  busy.value = true;
  let savedParams = false;
  try {
    if (params.value && changed.value) {
      const result = await bridge<Params>("update", params.value);
      params.value = result;
      original.value = JSON.stringify(result);
      savedParams = true;
    }
    if (dirty.value) {
      const result = await bridge<State>("save", state.value);
      state.value = result;
      snapshot.value = JSON.stringify(result);
    }
    status.value = "已保存，请启动 Monitor 运行插件。";
    if (state.value.running) {
      try {
        await bridge("reload");
        status.value = "已保存，已请求 Monitor 重载。";
      } catch {
        status.value = "已保存，未确认重载。请刷新 Monitor 状态或重新启动。";
      }
    }
  } catch (e) {
    status.value = (savedParams ? "参数已保存，连线未确认。" : "") + String(e);
  } finally { busy.value = false; }
}
async function run(op: string) {
  if (busy.value) return;
  if (
    (dirty.value || changed.value) &&
    !confirm("放弃未保存的修改并刷新？")
  )
    return;
  if (op === "stop" && !confirm("退出当前发布目录的 Monitor？常驻响应将停止。"))
    return;
  busy.value = true;
  try {
    const next = await bridge<State>(op);
    state.value = next;
    params.value = undefined;
    snapshot.value = JSON.stringify(next);
    status.value =
      op === "reload"
          ? "已请求重新加载。"
          : "M 识别行为，R 执行响应。常驻插件无需连线。";
  } catch (e) {
    status.value = String(e);
  } finally {
    busy.value = false;
  }
}
const wifi = ref<boolean>();
const wireless = computed(()=>props.link.startsWith("Wi-Fi "));
const mismatch = computed(()=>props.connected && wifi.value !== undefined && wireless.value !== wifi.value);
async function refreshLink() {
  try { wifi.value = (await bridge<{enabled:boolean}>("wifiProfile")).enabled; }
  catch { wifi.value = undefined; }
}
async function useLink() {
  if (busy.value || !props.connected || props.transferring || props.link==="Web Serial") return;
  busy.value=true;
  try {
    const result=await applyMonitorLink(wireless.value ? props.link.slice(6) : "",true);
    if (result) status.value=result;
  } catch(e) { status.value=String(e); }
  finally {
    await refreshLink();
    const actual=await bridge<State>("monitor").catch(()=>undefined);
    if (actual && state.value) {
      state.value.running=actual.running;
      snapshot.value=JSON.stringify({...JSON.parse(snapshot.value),running:actual.running});
    }
    busy.value=false;
  }
}
watch(()=>props.visible,visible=>{
  if (visible) {
    void refreshLink();
    if (!dirty.value && !changed.value) void run("monitor");
  }
},{immediate:true});
</script>
<template>
  <fieldset :disabled="busy">
    <div class="tools">
      <strong>PC_Monitor · {{ state?.running ? "运行中" : "未运行" }}</strong
      ><span class="grow" />
      <button @click="run('monitor')">刷新</button>
      <button v-if="state?.running" @click="run('reload')">重载</button>
      <button
        v-if="state"
        class="outline"
        @click="run(state.running ? 'stop' : 'start')"
      >
        {{ state.running ? "退出 Monitor" : "启动 Monitor" }}
      </button>
    </div>
    <div v-if="state" class="profileSync" :class="{ mismatch }">
      <div><strong>插件输出 · {{ wifi === undefined ? '未知' : wifi ? 'Wi-Fi' : 'USB' }}</strong>
        <small v-if="connected && link==='Web Serial'">直连独占串口，请断开并改用共享连接。</small>
        <small v-else-if="mismatch">WebUI 已连接 {{ link }}，Monitor 的输出方式不同。</small>
        <small v-else>{{ state.running ? '更换设备或重新配对后，请重新应用连接。' : '启动 Monitor 后，电脑端插件才会执行。' }}</small>
      </div>
      <button v-if="connected && link!=='Web Serial'" :class="mismatch?'primary':'outline'" :disabled="transferring" @click="useLink">
        {{ wireless ? '应用当前 Wi-Fi' : '使用 USB' }}并{{ state.running ? '重启' : '启动' }}
      </button>
    </div>
    <div v-if="state" class="profileSync">
      <div><strong>设备插件配置</strong><small>{{ connected ? link + ' · TF 卡 /plugins.txt' : '连接 USB 或 Wi-Fi 后同步' }} · DLL 在电脑运行</small></div>
      <button class="outline" :disabled="!connected || transferring" @click="syncPlugins(false)">从设备恢复</button>
      <button class="primary" :disabled="!connected || transferring" @click="syncPlugins(true)">上传到设备</button>
    </div>
    <p role="status">{{ status }}</p>
    <template v-if="state">
      <label v-if="state.showTray != null" class="tray"
        ><input type="checkbox" v-model="state.showTray" />显示托盘图标
        <small>保存后重启 Monitor 生效</small></label
      >
      <Graph :key="snapshot" :state="state" :busy="busy" />
      <details>
        <summary>插件参数</summary>
        <div class="tools" style="flex-wrap: wrap">
          <button
            v-for="plugin in [...state.monitors, ...state.executors]"
            :class="{ primary: params?.name === plugin.name }"
            @click="settings(plugin.name)"
          >
            {{ plugin.name }}
          </button>
        </div>
        <section v-if="params">
          <label
            class="param"
            v-for="(v, k) in params.values"
            :title="String(k)"
          >
            {{ titles[k] || k }}
            <input
              v-if="typeof v === 'boolean'"
              type="checkbox"
              v-model="params.values[k]"
            />
            <input
              v-else-if="typeof v === 'number'"
              type="number"
              :value="v"
              @change="
                params.values[k] = Number(
                  ($event.target as HTMLInputElement).value,
                )
              "
            />
            <input v-else type="text" v-model="params.values[k]" />
          </label>
          <button
            class="outline"
            :disabled="!changed"
            @click="settings(params.name, true)"
          >
            保存 {{ params.name }} 参数
          </button>
        </section>
      </details>
    </template>
    <div class="tools">
      <span class="grow" />
      <button class="primary" :disabled="!dirty && !changed" @click="saveAll">
        保存插件配置
      </button>
    </div>
  </fieldset>
</template>
<style scoped>
.profileSync { display:flex; align-items:center; flex-wrap:wrap; gap:10px; padding:16px; margin:16px 0; background:var(--surface); border-radius:12px; }
.profileSync.mismatch { box-shadow: inset 3px 0 var(--accent); }
.profileSync div { flex:1 1 230px; }
.profileSync small { display:block; margin-top:6px; color:var(--quiet); background:none; padding:0; }

summary {
  cursor: pointer;
  font-weight: 600;
  padding: 8px 0;
}
.param {
  display: grid;
  grid-template-columns: 165px 1fr;
  margin: 7px 0;
}
fieldset {
  min-width: 0;
  border: none;
  padding: 0;
  margin: 0;
}
.tools,
.tray {
  display: flex;
  align-items: center;
  gap: 8px;
  margin: 7px 0;
}
section {
  background: #f2f7f9;
  border-radius: 12px;
  padding: 14px;
}

input[type="number"] {
  width: 86px;
}
input[type="checkbox"] {
  accent-color: var(--accent);
  width: auto;
}

p {
  font-size: 13px;
  color: #466371;
  white-space: normal;
  margin: 0;
}
</style>
