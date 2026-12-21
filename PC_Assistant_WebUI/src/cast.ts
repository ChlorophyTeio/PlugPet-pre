import { deviceKey } from "./bridge.ts";
export function viewport(
  w: number,
  h: number,
  fill: boolean,
  zoom: number,
  x: number,
  y: number,
) {
  const scale =
    (fill ? Math.max(240 / w, 240 / h) : Math.min(240 / w, 240 / h)) * zoom;
  const width = w * scale,
    height = h * scale;
  return {
    left: (240 - width) * (width > 240 ? x : 0.5),
    top: (240 - height) * (height > 240 ? y : 0.5),
    width,
    height,
  };
}
export async function castSession(ip: string, signal: AbortSignal) {
  const key = await deviceKey(ip);
  signal.throwIfAborted();
  const socket = new WebSocket("ws://" + ip + "/cast");
  socket.binaryType = "arraybuffer";
  function close() {
    socket.close();
  }
  signal.addEventListener("abort", close, { once: true });
  function wait(send: Uint8Array<ArrayBuffer>) {
    return new Promise<ArrayBuffer>((resolve, reject) => {
      const fail = () => {
        clearTimeout(timer);
        reject(Error("投屏连接中断，请检查网络、配对和 3.1 固件"));
      };
      const timer = setTimeout(fail, 4000);
      socket.onclose = socket.onerror = fail;
      socket.onmessage = (e) => {
        clearTimeout(timer);
        resolve(e.data);
      };
      if (socket.readyState === 0) socket.onopen = () => socket.send(send);
      else if (socket.readyState === 1) socket.send(send);
      else fail();
    });
  }
  try {
    let challenge = await wait(new Uint8Array([1]));
    if (challenge.byteLength !== 16) throw Error("投屏握手失败");
    return {
      close,
      async send(data: ArrayBuffer) {
        const iv = crypto.getRandomValues(new Uint8Array(12));
        const enc = await crypto.subtle.encrypt(
          { name: "AES-GCM", iv, additionalData: challenge },
          key,
          data,
        );
        const frame = new Uint8Array(12 + enc.byteLength);
        frame.set(iv);
        frame.set(new Uint8Array(enc), 12);
        const reply = await wait(frame);
        if (reply.byteLength !== 45) throw Error("投屏回包异常");
        const ack = await crypto.subtle.decrypt(
          { name: "AES-GCM", iv: reply.slice(0, 12), additionalData: iv },
          key,
          reply.slice(12),
        );
        challenge = ack.slice(0, 16);
        return new Uint8Array(ack)[16];
      },
    };
  } catch (e) {
    close();
    throw e;
  }
}
