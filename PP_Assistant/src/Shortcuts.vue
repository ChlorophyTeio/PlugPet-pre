<script setup lang="ts">
import { ref, onMounted, onUnmounted } from "vue";
import {
  actions,
  bindings,
  chord,
  conflict,
  defaults,
  storageKey,
  type Action,
  type Keys,
} from "./shortcuts";
const props = defineProps<{ keys: Keys }>();
const emit = defineEmits<{ apply: [Keys] }>();
const draft = ref({ ...props.keys }),
  recording = ref<Action>(),
  message = ref("");
const groups = [
  ["工程与预览", actions.slice(0, 7)],
  ["画布导航", actions.slice(7, 11).concat(actions.slice(23, 27))],
  ["编辑与图层", actions.slice(11, 23)],
  ["位置微调", actions.slice(27)],
] as const;
function record(e: KeyboardEvent | WheelEvent) {
  const id = recording.value;
  if (!id) return;
  e.preventDefault();
  e.stopImmediatePropagation();
  if ("key" in e && e.key === "Escape") {
    recording.value = undefined;
    message.value = "";
    return;
  }
  const next = chord(e);
  if (!next) return;
  const error = conflict(draft.value, id, next);
  if (error) {
    const other = actions.find((k) => draft.value[k] === next);
    if (other && next.endsWith("滚轮") && draft.value[id].endsWith("滚轮"))
      draft.value[other] = draft.value[id];
    else {
      message.value = error;
      return;
    }
  }
  draft.value[id] = next;
  recording.value = undefined;
  message.value = "";
}
onMounted(() => window.addEventListener("keydown", record, true));
onUnmounted(() => window.removeEventListener("keydown", record, true));
function save() {
  try {
    localStorage.setItem(storageKey, JSON.stringify(draft.value));
    emit("apply", draft.value);
  } catch {
    message.value = "无法保存浏览器设置。";
  }
}
</script>
<template>
  <p>
    点击组合键后按下新键。滚轮操作可互换，Esc 取消录入。按住 Shift 微调 10
    像素。
  </p>
  <div class="keylist">
    <div v-for="[title, ids] of groups" :key="title">
      <h4>{{ title }}</h4>
      <div v-for="id of ids" class="keyrow">
        {{ bindings[id][0] }}
        <button
          :class="{ primary: recording === id }"
          :aria-label="bindings[id][0]"
          @click="
            recording = id;
            message = '';
          "
          @wheel="record"
        >
          {{
            recording === id
              ? defaults[id].endsWith("滚轮")
                ? "请滚动滚轮"
                : "请按键…"
              : draft[id]
          }}
        </button>
      </div>
    </div>
  </div>
  <p role="status">
    {{ message || "中键拖动画布始终可用。部分系统快捷键可能被浏览器拦截。" }}
  </p>
  <div class="keyfoot">
    <button
      @click="
        draft = { ...defaults };
        recording = undefined;
        message = '';
      "
    >
      恢复默认</button
    ><button class="primary" @click="save" :disabled="!!recording">
      保存快捷键
    </button>
  </div>
</template>
<style scoped>
.keylist {
  max-height: 55vh;
  overflow: auto;
  display: grid;
  grid-template-columns: 1fr 1fr;
  gap: 12px 26px;
  padding-right: 10px;
}
h4 {
  margin: 12px 0;
  color: var(--accent);
}
.keyrow,
.keyfoot {
  display: flex;
  align-items: center;
  justify-content: space-between;
}
.keyrow {
  border-top: 1px solid var(--line);
  padding: 5px 0;
  font-size: 13px;
}
.keyrow button {
  min-width: 108px;
  font:
    13px Consolas,
    monospace;
  padding: 6px 9px;
  border: 1px solid var(--line);
}
</style>
