<script lang="ts">
import { shallowRef, watch, onUnmounted } from "vue";
const now = shallowRef(new Date());
const subscribers = new Map<symbol, number>();
let timer: number | undefined;
function update() {
  clearTimeout(timer);
  if (!document.hidden && subscribers.size) {
    now.value = new Date();
    const step = Math.min(...subscribers.values());
    timer = window.setTimeout(update, step + 10 - (now.value.getTime() % step));
  }
}
</script>
<script setup lang="ts">
const props = defineProps<{ text: string }>();
const token = Symbol();
watch(
  () => props.text,
  (text) => {
    if (!subscribers.size)
      document.addEventListener("visibilitychange", update);
    subscribers.set(token, text.includes("%S") ? 1000 : 60000);
    update();
  },
  { immediate: true },
);
onUnmounted(() => {
  subscribers.delete(token);
  if (!subscribers.size) {
    document.removeEventListener("visibilitychange", update);
    clearTimeout(timer);
  } else update();
});
function format(text: string) {
  const d = now.value;
  const parts: Record<string, number> = {
    H: d.getHours(),
    M: d.getMinutes(),
    S: d.getSeconds(),
    Y: d.getFullYear(),
    m: d.getMonth() + 1,
    d: d.getDate(),
  };
  return text.replace(/%([HMSYmd])/g, (_, k) =>
    String(parts[k]).padStart(2, "0"),
  );
}
</script>
<template>
  <span>{{ format(text) }}</span>
</template>
