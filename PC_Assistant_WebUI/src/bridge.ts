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
export async function sharedPort(name: string) {
  const { lease } = await bridge<{ lease: string }>("open", { port: name });
  let closed = false,
    queue = Promise.resolve(),
    wake: (() => void) | undefined;
  const chunks: Uint8Array[] = [];
  function io(line: string) {
    const job = queue.then(async () => {
      if (closed) return;
      const { data } = await bridge<{ data: string }>("io", { lease, line });
      if (data) {
        const bytes = Uint8Array.from(atob(data), (c) => c.charCodeAt(0));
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
    await bridge("close", { lease }).catch(() => {});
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
            const timer = setTimeout(resolve, Date.now() < fast ? 25 : 400);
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
