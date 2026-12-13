<script setup lang="ts">
import { ref, onMounted, computed } from "vue";
import { bridge } from "./bridge";
import { Plus, Trash2 } from "lucide-vue-next";
type Plugin = { name: string; enabled: boolean; cooldown_ms?: number | null };
type State = {
  running: boolean;
  monitors: Plugin[];
  executors: Plugin[];
  links: { monitor: string; mode: string; exec: string }[];
  always: string[];
  modes: string[];
  revision: string;
};
const state = ref<State>(),
  snapshot = ref(""),
  status = ref("正在读取 Monitor 配置…"),
  busy = ref(false);
const dirty = computed(
  () => state.value && JSON.stringify(state.value) !== snapshot.value,
);
type Params = {
  name: string;
  revision: string;
  values: Record<string, number | boolean | string>;
};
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
  canClose: () =>
    !busy.value &&
    (!(changed.value || dirty.value) || confirm("放弃未保存的插件修改？")),
});
async function run(op: string) {
  if (busy.value) return;
  if (
    op !== "save" &&
    (dirty.value || changed.value) &&
    !confirm("放弃未保存的修改并刷新？")
  )
    return;
  if (op === "stop" && !confirm("退出当前发布目录的 Monitor？常驻响应将停止。"))
    return;
  if (
    op === "save" &&
    !confirm("备份并写入 PC_Monitor/config.json？运行中的 Monitor 将自动重载。")
  )
    return;
  busy.value = true;
  try {
    const next = await bridge<State>(op, op === "save" ? state.value : {});
    state.value = next;
    if (op !== "save") params.value = undefined;
    snapshot.value = JSON.stringify(next);
    status.value =
      op === "save"
        ? "已保存，原配置备份为 config.json.webui.bak。"
        : op === "reload"
          ? "已请求重新加载。"
          : "识别插件产生模式，响应插件执行行为。常驻响应独立于模式。";
  } catch (e) {
    status.value = String(e);
  } finally {
    busy.value = false;
  }
}
function add() {
  const s = state.value!;
  s.links.push({
    monitor: s.monitors[0].name,
    mode: s.modes[0],
    exec: s.executors[0].name,
  });
}
onMounted(() => run("monitor"));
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
    <template v-if="state">
      <div class="pair">
        <section>
          <h4>行为识别 M · 冷却时间</h4>
          <div class="tools" v-for="m in state.monitors" :key="m.name">
            <label
              ><input type="checkbox" v-model="m.enabled" />{{ m.name }}</label
            ><span class="grow" />
            <template v-if="m.cooldown_ms != null"
              ><input
                type="number"
                min="0"
                max="3600000"
                v-model.number="m.cooldown_ms"
              />
              ms</template
            >
          </div>
        </section>
        <section>
          <h4>行为响应 R</h4>
          <div class="tools" v-for="r in state.executors" :key="r.name">
            <label
              ><input type="checkbox" v-model="r.enabled" />{{ r.name }}</label
            ><span class="grow" />
            <label
              ><input
                type="checkbox"
                :value="r.name"
                v-model="state.always"
              />常驻</label
            >
          </div>
        </section>
      </div>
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
      <div class="tools">
        <strong>响应连线 · {{ state.links.length }} / 32</strong
        ><span class="grow" /><button
          :disabled="
            state.links.length >= 32 ||
            !state.monitors.length ||
            !state.executors.length ||
            !state.modes.length
          "
          @click="add"
        >
          <Plus />添加
        </button>
      </div>
      <div class="link" v-for="(l, i) in state.links" :key="i">
        <select aria-label="识别插件" v-model="l.monitor">
          <option v-for="m in state.monitors">{{ m.name }}</option>
        </select>
        <select aria-label="模式" v-model="l.mode">
          <option v-for="mode in state.modes">{{ mode }}</option>
        </select>
        <span>→</span>
        <select aria-label="响应插件" v-model="l.exec">
          <option v-for="r in state.executors">{{ r.name }}</option>
        </select>
        <button title="删除连线" @click="state.links.splice(i, 1)">
          <Trash2 />
        </button>
      </div>
    </template>
    <div class="tools">
      <p class="grow" role="status">{{ status }}</p>
      <button class="primary" :disabled="!dirty" @click="run('save')">
        保存插件配置
      </button>
    </div>
  </fieldset>
</template>
<style scoped>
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
  border: none;
  padding: 0;
  margin: 0;
}
.tools,
.link {
  display: flex;
  align-items: center;
  gap: 8px;
  margin: 7px 0;
}
.pair {
  display: grid;
  grid-template-columns: 1fr 1fr;
  gap: 12px;
  margin: 14px 0;
}
section {
  background: #f6f5fb;
  border-radius: 12px;
  padding: 14px;
}
h4 {
  margin: 0 0 14px;
}
input[type="number"] {
  width: 86px;
}
input[type="checkbox"] {
  accent-color: var(--accent);
  width: auto;
}
select {
  flex: 1;
  width: 0;
}
p {
  font-size: 13px;
  color: #66598d;
  max-width: 480px;
}
</style>
