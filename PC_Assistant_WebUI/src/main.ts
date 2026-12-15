import appIcon from "../../PC_Assistant/app/plugpet.ico?inline";
import { createApp } from "vue";
import App from "./App.vue";
import "./style.css";
const favicon = document.createElement("link");
favicon.rel = "icon";
favicon.href = appIcon;
document.head.append(favicon);
createApp(App).mount("#app");
