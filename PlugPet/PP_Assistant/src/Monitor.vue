<script setup lang="ts">
import { ref, watch, computed } from "vue";
import { bridge, applyMonitorLink } from "./bridge";
import BehaviorEditor from "./BehaviorEditor.vue";
import { fonts } from "./project";
import Graph from "./Graph.vue";
import { ConfigDeviceError, readPlugins, writePlugins } from "./workspace";
import { pluginNames, profile, decodeProfile, type Action, type State, type Params } from "./pluginProfile";
const props = defineProps<{visible:boolean; connected:boolean; link:string; transferring:boolean; ask:(line:string)=>Promise<string>}>();
const emit = defineEmits<{transfer:[boolean]}>();
const view = ref("响应连线");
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
const selected = ref(-1);
const wire = computed(()=>state.value?.links[selected.value]);
function editWire(index:number) {
  if (!state.value?.behaviors || !state.value.exitBehaviors) {
    status.value="请退出旧版托盘和服务，再启动配套的 PlugPet.exe。";
    return;
  }
  selected.value=index;
}
function removeWire() {
  if (!wire.value || !confirm("断开这条连线？识别插件的共用动作会保留。")) return;
  state.value!.links.splice(selected.value,1);
  selected.value=-1;
}
const recognizer = computed(()=>state.value?.monitors.find(m=>m.name===wire.value?.monitor));
function applyActions(actions:Action[], exits:Action[], persist:boolean, openParams:boolean) {
  if (!wire.value || !state.value?.behaviors || !state.value.exitBehaviors) return;
  const {monitor,exec}=wire.value;
  if (recognizer.value) recognizer.value.persist=persist;
  if (exits.length || state.value.exitBehaviors[monitor]) state.value.exitBehaviors[monitor]=exits;
  if (actions.length || state.value.behaviors[monitor]) state.value.behaviors[monitor]=actions;
  selected.value=-1;
  status.value="已应用进入和退出动作，请保存全部修改。";
  if (openParams) {
    view.value="插件参数";
    if (params.value?.name!==exec) void settings(exec);
  }
}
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
  anim: "播放动画",
  text_color: "文字颜色",
  background_color: "文本框背景颜色",
  border_color: "文本框边框颜色",
  background_opacity: "背景透明度",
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
      if (!confirm("将本机已保存的插件开关、连线、进入和退出动作、未命中策略、常驻设置和支持的参数写入设备 TF 卡 plugins.txt？\n" +
          (old === null ? "首次写入。" : "将替换卡上现有的插件配置。") + "不上传 DLL。")) {
        status.value="已取消上传。"; return;
      }
      await writePlugins(current,old,props.ask,progress);
      status.value="已写入设备 plugins.txt，回读校验通过。";
      return;
    }
    if (old === null) throw Error("卡上没有插件配置，请先上传");
    const {next,changes} = decodeProfile(old,local,files,keys);
    const details = (JSON.stringify(next.exitBehaviors)!==JSON.stringify(local.exitBehaviors) ? "退出动作："+JSON.stringify(next.exitBehaviors)+"\n" : "") +
      (JSON.stringify(next.behaviors)!==JSON.stringify(local.behaviors) ? "进入动作："+JSON.stringify(next.behaviors)+"\n" : "") + changes.map(p=>p.name + " · " + JSON.stringify(p.values)).join("\n");
    if (!confirm("从可信设备恢复到本机？将覆盖插件开关、冷却时间、未命中策略、常驻和 " + next.links.length +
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
function openTab(label: string) {
  view.value = label;
  if (label !== "插件参数" || params.value || !state.value) return;
  const first = state.value.monitors[0] ?? state.value.executors[0];
  if (first) void settings(first.name);
}
async function settings(name: string, save = false) {
  if (!save && changed.value && !confirm("放弃当前参数修改？")) return;
  if (!save) params.value=undefined;
  if (save && !confirm("更新 " + name + " 的独立配置？")) return;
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
      : "独立保存参数，或点击「保存全部修改」同时保存连线与动作。";
  } catch (e) {
    status.value = String(e);
  } finally {
    busy.value = false;
  }
}
defineExpose({
  saveAll,
  unsaved: computed(() => !!(busy.value || dirty.value || changed.value)),
});
async function saveAll() {
  if (!state.value || busy.value || (!dirty.value && !changed.value)) return;
  if (!confirm("保存已修改的插件参数和连线？运行中的 Monitor 将重新加载。")) return;
  busy.value = true;
  const reloadLinks = dirty.value;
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
    if (state.value.running && !reloadLinks) {
      status.value = "参数已保存，Monitor 将自动重载。";
    } else if (state.value.running) {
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
    const currentName = params.value?.name;
    const next = await bridge<State>(op);
    state.value = next;
    params.value = undefined;
    snapshot.value = JSON.stringify(next);
    status.value =
      op === "reload"
          ? "已请求重新加载。"
          : "M 识别行为，R 执行响应。常驻插件无需连线。";
    if (view.value==="插件参数") {
      const plugins=[...next.monitors,...next.executors];
      const current=plugins.find(p=>p.name===currentName) ?? plugins[0];
      if (current) await settings(current.name);
    }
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
  <fieldset class="pluginEditor" :disabled="busy">
    <div class="tools">
      <strong>PP_Monitor · {{ state?.running ? "运行中" : "未运行" }}</strong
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
    <div class="pluginTabs" v-if="state" role="group" aria-label="插件设置">
      <button v-for="label in ['响应连线','插件参数','输出与同步']" :key="label" :aria-pressed="view===label" @click="openTab(label)">{{ label }}<span v-if="(label==='响应连线' && dirty) || (label==='插件参数' && changed)"> *</span></button>
      <span class="grow" />
      <button class="output" @click="view='输出与同步'">输出 · {{wifi === undefined ? '未知' : wifi ? 'Wi-Fi' : 'USB'}}{{ mismatch ? ' · 与当前连接不同' : '' }}</button>
    </div>
    <div v-if="state" v-show="view==='输出与同步'" class="profileSync" :class="{ mismatch }">
      <div><strong>插件输出 · {{ wifi === undefined ? '未知' : wifi ? 'Wi-Fi' : 'USB' }}</strong>
        <small v-if="connected && link==='Web Serial'">直连独占串口，请断开并改用共享连接。</small>
        <small v-else-if="mismatch">WebUI 已连接 {{ link }}，Monitor 的输出方式不同。</small>
        <small v-else>{{ state.running ? '更换设备或重新配对后，请重新应用连接。' : '启动 Monitor 后，电脑端插件才会执行。' }}</small>
      </div>
      <button v-if="connected && link!=='Web Serial'" :class="mismatch?'primary':'outline'" :disabled="transferring" @click="useLink">
        {{ wireless ? '应用当前 Wi-Fi' : '使用 USB' }}并{{ state.running ? '重启' : '启动' }}
      </button>
    </div>
    <div v-if="state" v-show="view==='输出与同步'" class="profileSync">
      <div><strong>设备插件配置</strong><small>{{ connected ? link + ' · TF 卡 /plugins.txt' : '连接 USB 或 Wi-Fi 后同步' }} · DLL 在电脑运行</small></div>
      <button class="outline" :disabled="!connected || transferring" @click="syncPlugins(false)">从设备恢复</button>
      <button class="primary" :disabled="!connected || transferring" @click="syncPlugins(true)">上传到设备</button>
    </div>

    <template v-if="state">
      <label v-if="state.showTray != null && view==='输出与同步'" class="tray"
        ><input type="checkbox" v-model="state.showTray" />显示托盘图标
        <small>保存后重启 Monitor 生效</small></label
      >
      <div v-show="view==='响应连线'"><Graph :key="snapshot" :state="state" :busy="busy" @edit="editWire" /></div>
      <BehaviorEditor v-if="wire" :link="wire" :persist="!!recognizer?.persist" :actions="state.behaviors?.[wire.monitor] ?? []" :exits="state.exitBehaviors?.[wire.monitor] ?? []"
        :shared="state.links.filter(l=>l.monitor===wire?.monitor).length"
        @close="selected=-1" @remove="removeWire" @apply="applyActions" />
      <div v-show="view==='插件参数'" class="parameterPane">
        <p v-if="!params">选择一个识别或响应插件，编辑它的运行参数。</p>
        <div class="tools" style="flex-wrap: wrap">
          <button
            v-for="plugin in [...state.monitors, ...state.executors]"
            :key="plugin.name"
            :title="plugin.name"
            :aria-pressed="params?.name === plugin.name"
            @click="settings(plugin.name)"
          >
            {{ pluginNames.get(plugin.name) ?? plugin.name }}
          </button>
        </div>
        <section v-if="params">
          <strong>{{ params.dll || params.name }}</strong>
          <p>{{ params.source }} {{ params.template ? ' · 已读取 DLL 参数模板' : '' }}</p>
          <p v-if="!Object.keys(params.values).length">没有可编辑参数。请检查 DLL 是否提供 PP_CONFIG 或同目录的 {{ params.name }}_config.json。</p>
          <p v-if="params.name==='response'">进入指令必填。延迟指令从进入成功后开始计时，退出指令在插件停用时发送。</p>
          <div v-if="params.name === 'typewriter' && params.values.text_color" class="typePreview">
            <div :style="{
              color: String(params.values.text_color),
              borderColor: String(params.values.border_color),
              backgroundColor: String(params.values.background_color) + Number(params.values.background_opacity).toString(16).padStart(2, '0'),
              fontSize: Number(params.values.font) + 'px',
            }">PlugPet<span>|</span></div>
          </div>
          <label
            :key="params.name + k"
            class="param"
            v-for="(v, k) in params.values"
            :title="String(k)"
          >
            {{ titles[k] || k }}
            <select v-if="params.name === 'typewriter' && k === 'font'" v-model.number="params.values[k]">
              <option v-for="size in fonts" :key="size" :value="size">{{ size }} px</option>
            </select>
            <select v-else-if="params.name === 'typewriter' && k === 'anim'" v-model.number="params.values[k]">
              <option v-for="n in 16" :key="n" :value="n - 1">[anim:{{ n - 1 }}]</option>
            </select>
            <span class="typeStyle" v-else-if="params.name === 'typewriter' && k.endsWith('_color')">
              <input type="color" v-model="params.values[k]" />
              <code>{{ String(v).toUpperCase() }}</code>
            </span>
            <span class="typeStyle" v-else-if="params.name === 'typewriter' && k === 'background_opacity'">
              <input type="range" min="0" max="255" :value="255 - Number(v)"
                @input="params.values[k] = 255 - Number(($event.target as HTMLInputElement).value)" />
              <output>{{ Math.round((255 - Number(v)) * 100 / 255) }}%</output>
            </span>
            <input
              v-else-if="typeof v === 'boolean'"
              type="checkbox"
              v-model="params.values[k]"
            />
            <input
              v-else-if="typeof v === 'number'"
              type="number"
              :value="v"
              @input="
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
            仅保存{{ pluginNames.get(params.name) ?? params.name }}参数
          </button>
        </section>
      </div>
    </template>
    <div class="tools pluginSave">
      <p role="status">{{ status }}</p><span class="grow" />
      <button class="primary" :disabled="!dirty && !changed" title="Ctrl + S" @click="saveAll">
        保存全部修改
      </button>
    </div>
  </fieldset>
</template>
<style scoped>
.profileSync { display:flex; align-items:center; flex-wrap:wrap; gap:10px; padding:16px; margin:16px 0; background:var(--surface); border-radius:6px; }
.profileSync.mismatch { box-shadow: inset 3px 0 var(--accent); }
.profileSync div { flex:1 1 230px; }
.profileSync small { display:block; margin-top:6px; color:var(--quiet); background:none; padding:0; }

.pluginTabs {display:flex;gap:4px;align-items:center;flex-wrap:wrap;border-bottom:1px solid var(--line);margin:12px 0 16px}
.pluginTabs button {padding:14px;color:var(--quiet)}
.pluginTabs .output {font-size:13px}
.pluginTabs button[aria-pressed=true] {border-radius:0;box-shadow:inset 0 -2px var(--accent);color:var(--accent)}
.pluginEditor .pluginSave {background:var(--pane);padding:12px 0 0;border-top:1px solid var(--line);margin-top:18px}
.pluginSave p {overflow-wrap:anywhere;color:var(--quiet)}
.parameterPane {max-width:860px;margin:20px auto}
.parameterPane section {background:var(--surface);border-radius:6px}
.parameterPane .tools {margin-bottom:18px}
.parameterPane .tools button {border:1px solid var(--line);padding:10px 15px}
.parameterPane .tools button[aria-pressed=true] {color:var(--accent);background:var(--wash);border-color:var(--accent)}
.parameterPane .param {margin:0;padding:10px 4px;border-bottom:1px solid var(--line);grid-template-columns:minmax(165px,1fr) minmax(140px,1.6fr);white-space:normal;overflow-wrap:anywhere}
.typePreview {padding:14px;border-radius:8px;background:repeating-conic-gradient(#c4cbd3 0 25%, #eef1f5 0 50%) 0 0/20px 20px}
.typePreview div {margin:auto;max-width:232px;border:1px solid;border-radius:7px;padding:6px 8px;line-height:1.25;overflow:hidden}
.typeStyle {display:flex;align-items:center;gap:10px;min-width:0}
.typeStyle input[type=color] {width:54px;height:32px;padding:2px;cursor:pointer}
.typeStyle input[type=range] {min-width:0;width:min(190px,65%);accent-color:var(--accent)}
.typeStyle output {font-variant-numeric:tabular-nums}
.parameterPane section > button {margin-top:14px}
.parameterPane .param select,
.parameterPane .param input[type=number] {width:125px}
.pluginEditor .profileSync {padding:16px 0;border-bottom:1px solid var(--line);background:none;border-radius:0}
.pluginEditor .mismatch {padding-left:14px}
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
