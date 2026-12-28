<script setup lang="ts">
import { computed, onMounted, ref } from "vue";
import { ArrowUp, ArrowDown, Trash2, Unplug } from "lucide-vue-next";
import { pluginNames, validAction, type Action, type State } from "./pluginProfile";

const props = defineProps<{link: State["links"][number]; actions: Action[]; shared: number}>();
const emit = defineEmits<{close:[]; remove:[]; apply:[actions:Action[],openParams:boolean]}>();
const dialog = ref<HTMLDialogElement>();
const draft = ref<Action[]>(props.actions.map(a=>({...a})));
const invalid = computed(()=>draft.value.findIndex(a=>!validAction(a)));
const additions: {label:string; action:Action}[] = [
  {label:"串口指令",action:{type:"serial",cmd:""}},
  {label:"延时",action:{type:"delay",ms:100}},
  {label:"等待回包",action:{type:"wait_serial",match:"bk:esp",timeout_ms:2000}},
  {label:"日志",action:{type:"log",text:""}},
];
function move(i:number,by:number) {
  const [item]=draft.value.splice(i,1);
  draft.value.splice(i+by,0,item);
}
onMounted(()=>dialog.value?.showModal());
</script>

<template>
  <dialog ref="dialog" aria-labelledby="activationTitle" @cancel.prevent="emit('close')" @keydown.stop>
    <h2 id="activationTitle">进入状态 · {{ link.mode }}</h2>
    <strong>{{ pluginNames.get(link.monitor) || link.monitor }} → {{ pluginNames.get(link.exec) || link.exec }}</strong>
    <p>按顺序执行后启动响应插件。{{ link.monitor }} 的全部连线共用此序列（当前 {{ shared }} 条）。</p>
    <div class="steps">
      <p v-if="!draft.length">直接启动响应插件，无前置指令。</p>
      <div class="step" v-for="(a,i) in draft" :key="i">
        <small>{{ i+1 }}</small>
        <span>{{ additions.find(x=>x.action.type===a.type)?.label || '未知动作' }}</span>
        <input v-if="a.type==='serial'" aria-label="串口指令" v-model="a.cmd" placeholder="例如 sa:0" />
        <input v-if="a.type==='log'" aria-label="日志内容" v-model="a.text" placeholder="日志内容" />
        <input v-if="a.type==='wait_serial'" aria-label="匹配文本" v-model="a.match" placeholder="回包包含" />
        <template v-if="a.type==='delay' || a.type==='wait_serial'">
          <input v-if="a.type==='delay'" aria-label="延时毫秒" type="number" min="0" max="600000" v-model.number="a.ms" />
          <input v-else aria-label="超时毫秒" title="超时毫秒" type="number" min="0" max="600000" v-model.number="a.timeout_ms" />
          <small>ms</small>
        </template>
        <button title="上移" :disabled="!i" @click="move(i,-1)"><ArrowUp/></button>
        <button title="下移" :disabled="i===draft.length-1" @click="move(i,1)"><ArrowDown/></button>
        <button title="移除动作" @click="draft.splice(i,1)"><Trash2/></button>
      </div>
    </div>
    <div class="add">
      <button v-for="x in additions" :key="x.label" :disabled="draft.length>=16" class="outline" @click="draft.push({...x.action})">+ {{ x.label }}</button>
      <small>{{ draft.length }} / 16</small>
    </div>
    <p v-if="invalid>=0" role="alert">检查第 {{ invalid+1 }} 步。时间为 0–600000 整数毫秒，单行文本不能为空，最多 255 字节，回包最多 127 字节。</p>
    <p v-else>应用后点击「保存全部修改」写入本机。响应插件的参数对使用它的所有连线生效。</p>
    <footer>
      <button class="remove" @click="emit('remove')"><Unplug/>断开连线</button>
      <button @click="emit('close')">取消</button>
      <button class="outline" :disabled="invalid>=0" @click="emit('apply',draft,true)">应用并编辑响应参数</button>
      <button class="primary" :disabled="invalid>=0" @click="emit('apply',draft,false)">应用动作</button>
    </footer>
  </dialog>
</template>

<style scoped>
dialog {width:min(690px,95vw);max-height:90vh;padding:24px;color:inherit;background:var(--surface);border:1px solid var(--line);border-radius:12px}
dialog::backdrop {background:#0009}
h2 {font-size:18px;margin:0 0 14px}
p {font-size:13px;line-height:1.6;opacity:.85}
.steps {max-height:40vh;overflow:auto;margin:16px 0;border-block:1px solid var(--line)}
.step,.add,footer {display:flex;align-items:center;gap:7px;flex-wrap:wrap}
.step {padding:6px 0}
.step span {width:60px}
.step small:first-child {width:18px;text-align:center}
.step input {flex:1;min-width:95px;width:0}
.step input[type=number] {flex:0 0 96px;margin-left:auto}
.step button {padding:7px}
footer {margin-top:20px}
.remove {margin-right:auto;color:#e87566}
</style>
