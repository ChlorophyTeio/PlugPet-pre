// An ephemeral screen code authenticates the request. Neither it nor the
// long-lived control key is sent in clear text.
export function normalizeCode(value: string) {
  return value.toUpperCase().replace(/[\s-]/g, "").replace(/O/g,"0").replace(/[IL]/g,"1");
}

export async function pairOverWifi(ip: string, input: string) {
  if (!/^\d{1,3}(\.\d{1,3}){3}$/.test(ip) ||
      ip.split(".").some(n => String(Number(n)) !== n || Number(n) > 255))
    throw Error("请先选择设备或填写 IPv4 地址");
  const code = normalizeCode(input);
  if (!/^[0-9A-HJKMNP-TV-Z]{20}$/.test(code))
    throw Error("请输入屏幕上的 5 组配对码，每组 4 位");
  if (!crypto.subtle) throw Error("请通过本机 127.0.0.1 打开 WebUI");
  const secret = new TextEncoder().encode(code);
  const nonce = crypto.getRandomValues(new Uint8Array(16));
  const sign = await crypto.subtle.importKey("raw", secret, {name:"HMAC",hash:"SHA-256"},false,["sign"]);
  const proof = await crypto.subtle.sign("HMAC",sign,nonce);
  const response = await fetch("http://"+ip+"/pair", {
    method:"POST", body:new Blob([nonce,proof.slice(0,16)],{type:"text/plain"}),
    credentials:"omit", cache:"no-store", redirect:"error", signal:AbortSignal.timeout(7000)
  }).catch(()=>{throw Error("无法连接，请检查同一局域网、设备 IP 和浏览器本地网络权限")});
  if (response.status===409) throw Error("配对码已失效，请同时长按设备左右键 3 秒生成新码");
  if (response.status===403) throw Error("配对码不正确，请核对屏幕。连续 5 次错误后需重新生成");
  if (!response.ok) throw Error("设备不支持无线配对或服务繁忙，可使用 USB 配对");
  const packet = await response.arrayBuffer();
  if (packet.byteLength!==60) throw Error("设备配对应答不完整");
  const key = await crypto.subtle.importKey("raw",await crypto.subtle.digest("SHA-256",secret),"AES-GCM",false,["decrypt"]);
  const raw = await crypto.subtle.decrypt({name:"AES-GCM",iv:packet.slice(0,12),additionalData:nonce},key,packet.slice(12))
    .catch(()=>{throw Error("无法验证设备应答，请重新生成配对码")});
  return Array.from(new Uint8Array(raw),b=>b.toString(16).padStart(2,"0")).join("");
}
