export const localHost =
  location.protocol === "http:" && location.hostname === "127.0.0.1";
export async function bridge<T>(op: string, args: object = {}): Promise<T> {
  const response = await fetch("/bridge", {
    method: "POST",
    headers: { "Content-Type": "application/json", "X-PlugPet": "1" },
    body: JSON.stringify({ ...args, op }),
    keepalive: op === "close",
    signal: AbortSignal.timeout(8000),
  });
  if (response.status === 404 || response.status === 403)
    throw Error("请通过 Start_WebUI.bat 打开本机地址");
  const data = await response.json();
  if (!response.ok) throw Error(data.error || "本地服务不可用");
  return data;
}
export type Port = { name: string; shared: boolean };
export function preferredPort(ports: Port[], verified: string) {
  return (ports.find(p => p.name === verified) ||
    ports.find(p => p.shared && p.name !== "COM1") ||
    ports.find(p => p.name !== "COM1") || ports[0])?.name || "";
}
export async function sharedPort(name: string) {
  const { lease } = await bridge<{ lease: string }>("open", { port: name });
  return streamPort(
    async (line) => {
      const { data } = await bridge<{ data: string }>("io", { lease, line });
      return Uint8Array.from(atob(data), (c) => c.charCodeAt(0));
    },
    async () => {
      await bridge("close", { lease }).catch(() => {});
    },
  );
}
function streamPort(
  exchange: (line: string) => Promise<Uint8Array>,
  shutdown: () => Promise<void>,
  wireless = false,
) {
  let closed = false,
    queue = Promise.resolve(),
    wake: (() => void) | undefined;
  const chunks: Uint8Array[] = [];
  function io(line: string) {
    const job = queue.then(async () => {
      if (closed) return;
      const bytes = await exchange(line);
      if (bytes.length) {
        chunks.push(bytes);
        // Drain bursts before returning to the low-frequency idle poll.
        if (bytes.length >= 128) fast = Math.max(fast, Date.now() + 500);
      }
    });
    queue = job.catch(() => {});
    return job;
  }
  async function close() {
    if (closed) return;
    closed = true;
    wake?.();
    window.removeEventListener("pagehide", leave);
    await shutdown();
  }
  function leave() {
    void close();
  }
  window.addEventListener("pagehide", leave);
  let fast = 0;
  const reader = {
    async read() {
      while (!closed) {
        if (chunks.length) return { value: chunks.shift(), done: false };
        await io("");
        if (!chunks.length && !closed)
          await new Promise<void>((resolve) => {
            const timer = setTimeout(
              resolve,
              Date.now() < fast ? (wireless ? 75 : 25) : wireless ? 900 : 400,
            );
            wake = () => {
              clearTimeout(timer);
              resolve();
            };
          });
      }
      return { done: true };
    },
    cancel: close,
    releaseLock() {},
  };
  return {
    close,
    readable: { getReader: () => reader },
    writable: {
      getWriter: () => ({
        async write(bytes: Uint8Array) {
          // Keep draining delayed replies through the entire acknowledgement window.
          const line = new TextDecoder().decode(bytes).trim();
          const wait =
            line === "cfg:end"
              ? 20000
              : /^(cfg:|cn:touch|cn:esp$)/.test(line)
                ? 6000
                : 1200;
          fast = Math.max(fast, Date.now() + wait);
          await io(line);
          wake?.();
        },
        releaseLock() {},
      }),
    },
  };
}

export async function deviceKey(ip: string) {
  if (
    !/^(?:\d{1,3}\.){3}\d{1,3}$/.test(ip) ||
    ip.split(".").some((x) => String(Number(x)) !== x || Number(x) > 255)
  )
    throw Error("请输入设备 IPv4 地址");
  const secret = localStorage.getItem("plugpet.ota.key");
  if (!secret || !/^[a-f0-9]{64}$/.test(secret)) throw Error("请先在网络与系统中进行屏幕配对或 USB 配对");
  if (!crypto.subtle) throw Error("请通过本机 127.0.0.1 打开 WebUI");
  const key = await crypto.subtle.importKey(
    "raw",
    Uint8Array.from(secret.match(/../g)!, (s) => parseInt(s, 16)),
    "AES-GCM",
    false,
    ["encrypt", "decrypt"],
  );
  return key;
}
export async function channel(
  ip: string,
  endpoint: "rpc" | "files" | "monitor",
) {
  const key = await deviceKey(ip);
  const url = "http://" + ip + "/" + endpoint;
  return async function request(data: Uint8Array<ArrayBuffer>) {
    const timeout = endpoint === "files" ? 20000 : 4500;
    const options = {
      cache: "no-store",
      credentials: "omit",
      redirect: "error",
    } as const;
    // A fresh GET is safe to repeat. Never replay an uncertain command POST.
    async function handshake() {
      const challenge = await fetch(url, {...options, signal: AbortSignal.timeout(timeout)});
      if (!challenge.ok) throw Error("设备握手失败 HTTP " + challenge.status + "，请检查配对和固件");
      return challenge.arrayBuffer();
    }
    const aad = await handshake().catch(async (error) => {
      if (!(error instanceof TypeError || error?.name === "TimeoutError")) throw error;
      await new Promise(resolve => setTimeout(resolve, 350));
      try { return await handshake(); }
      catch (e) {
        if (!(e instanceof TypeError || (e as Error)?.name === "TimeoutError")) throw e;
        throw Error(ip + " 无线握手失败，请检查局域网权限。若 USB 显示设备在线，请复位设备再连接");
      }
    });
    if (aad.byteLength !== 16) throw Error("设备响应异常");
    const iv = crypto.getRandomValues(new Uint8Array(12));
    const body = await crypto.subtle.encrypt(
      { name: "AES-GCM", iv, additionalData: aad },
      key,
      data,
    );
    const response = await fetch(url, {
      ...options,
      signal: AbortSignal.timeout(timeout),
      method: "POST",
      body: new Blob([iv, body], { type: "text/plain" }),
    }).catch(() => { throw Error(ip + " 无线应答中断，命令可能已执行，请先检查设备状态"); });
    if (response.status === 403)
      throw Error("配对失效或其他窗口正在连接，请关闭其他连接或重新配对");
    if (!response.ok) throw Error("设备忙或不支持此命令");
    const packet = await response.arrayBuffer();
    if (packet.byteLength < 28 || packet.byteLength > 16412)
      throw Error("无线回包长度异常");
    return new Uint8Array(
      await crypto.subtle.decrypt(
        { name: "AES-GCM", iv: packet.slice(0, 12), additionalData: iv },
        key,
        packet.slice(12),
      ),
    );
  };
}
export async function wirelessPort(ip: string) {
  const request = await channel(ip, "rpc");
  async function exchange(line: string) {
    const data = new TextEncoder().encode(line);
    if (data.length > 511 || /[\r\n\0]/.test(line))
      throw Error("无线指令限单行 511 字节");
    if (/^net:/.test(line) && !/^net:(status$|scan$|clock,|rotate,|mirror,|brightness,)/.test(line))
      throw Error("此命令仅支持 USB，请使用网络与系统中的配对选项");
    return request(data);
  }
  await exchange("");
  localStorage.setItem("plugpet.ota.ip", ip);
  return streamPort(exchange, async () => {}, true);
}

/** Monitor opens its transport at startup, not during DLL reload. */
export async function applyMonitorLink(ip:string, start:boolean) {
  const key=localStorage.getItem("plugpet.ota.key");
  if (ip && (localStorage.getItem("plugpet.ota.ip")!==ip || !/^[a-f0-9]{64}$/.test(key||"")))
    throw Error("请先连接已配对的无线设备");
  const running=async()=> (await bridge<{running:boolean}>("monitor")).running;
  const active=await running();
  const target=ip ? "Wi-Fi "+ip : "USB";
  const action=active?"将重启 Monitor":start?"将启动 Monitor":"下次启动生效";
  if (!confirm("将插件输出设置为 "+target+"？"+action+"，不会切换 WebUI 主连接。")) return;
  await bridge("wifiProfile",ip?{enable:true,ip,key}:{enable:false});
  if (active) {
    let stopped=!(await bridge<{running:boolean}>("stop")).running;
    for(let i=0; !stopped && i<12; i++){
      await new Promise(resolve=>setTimeout(resolve,250));
      stopped=!(await running());
    }
    if(!stopped) throw Error("连接方式已保存，但 Monitor 尚未退出，请稍后重启");
  }
  if (active || start) {
    await bridge("start");
    await new Promise(resolve=>setTimeout(resolve,500));
    if (!await running()) throw Error("连接方式已保存，但 Monitor 启动失败");
    return target+" 设置已保存，Monitor 已启动，请检查设备响应。";
  }
  return target+" 设置已保存，启动 Monitor 后生效。";
}
