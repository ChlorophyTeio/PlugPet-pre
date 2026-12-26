// Match ESP-IDF esp_srp (SRP-6a, RFC 5054 3072-bit group, SHA-512).
// The decimal PIN is only an input to SRP, never the key for the device credential.
const N = BigInt("0x" +
  "ffffffffffffffffc90fdaa22168c234c4c6628b80dc1cd129024e088a67cc74020bbea63b139b22514a08798e3404dd" +
  "ef9519b3cd3a431b302b0a6df25f14374fe1356d6d51c245e485b576625e7ec6f44c42e9a637ed6b0bff5cb6f406b7ed" +
  "ee386bfb5a899fa5ae9f24117c4b1fe649286651ece45b3dc2007cb8a163bf0598da48361c55d39a69163fa8fd24cf5f" +
  "83655d23dca3ad961c62f356208552bb9ed529077096966d670c354e4abc9804f1746c08ca18217c32905e462e36ce3b" +
  "e39e772c180e86039b2783a2ec07a28fb5c55df06f4c52c9de2bcbf6955817183995497cea956ae515d2261898fa0510" +
  "15728e5a8aaac42dad33170d04507a33a85521abdf1cba64ecfb850458dbef0a8aea71575d060c7db3970f85a6e1e4c7" +
  "abf5ae8cdb0933d71e8c94e04a25619dcee3d2261ad2ee6bf12ffa06d98a0864d87602733ec86a64521f2b18177b200c" +
  "bbe117577a615d6c770988c0bad946e208e24fa074e5ab3143db5bfce0fd108e4b82d120a93ad2caffffffffffffffff");
const g = BigInt(5);
const encoder = new TextEncoder();
const identity = "PlugPet";

export function normalizeCode(value: string) {
  return value.trim().replace(/^(\d{4})[- ]?(\d{4})$/, "$1$2");
}

function hex(data: Uint8Array) {
  return Array.from(data, b => b.toString(16).padStart(2,"0")).join("");
}
function integer(data: Uint8Array) {
  return BigInt("0x"+hex(data));
}
function bytes(value: bigint, width=0) {
  const s=value.toString(16);
  const padded=s.padStart(Math.max(width*2,s.length+s.length%2),"0");
  return Uint8Array.from(padded.match(/../g)!, b=>parseInt(b,16));
}
async function hash(...parts: Uint8Array[]) {
  const buffer=new Uint8Array(parts.reduce((n,b)=>n+b.length,0));
  let offset=0;
  for (const part of parts) {
    buffer.set(part,offset);
    offset+=part.length;
  }
  return new Uint8Array(await crypto.subtle.digest("SHA-512",buffer));
}
function modPow(base: bigint, exponent: bigint) {
  let result=BigInt(1);
  for (const bit of exponent.toString(2)) {
    result=result*result%N;
    if (bit==="1") result=result*base%N;
  }
  return result;
}

async function exchange(ip: string, payload: Uint8Array<ArrayBuffer>) {
  const response=await fetch("http://"+ip+"/pair/pin",{
    method:"POST", body:new Blob([payload],{type:"text/plain"}),
    credentials:"omit", cache:"no-store", redirect:"error", signal:AbortSignal.timeout(12000)
  }).catch(()=>{throw Error("无法连接，请检查同一局域网、设备 IP 和浏览器本地网络权限")});
  if (response.status===409) throw Error("配对码已失效，请同时长按设备左右键 3 秒生成新码");
  if (response.status===403) throw Error("配对码不正确，请核对屏幕。连续 5 次错误后需重新生成");
  if (response.status===404) throw Error("8 位配对码需要 261219 或更新固件，也可以使用 USB 配对");
  if (!response.ok) throw Error("设备忙，请稍后重试或使用 USB 配对");
  return new Uint8Array(await response.arrayBuffer());
}

export async function pairOverWifi(ip: string, input: string) {
  if (!/^\d{1,3}(\.\d{1,3}){3}$/.test(ip) ||
      ip.split(".").some(n => String(Number(n)) !== n || Number(n) > 255))
    throw Error("请先选择设备或填写 IPv4 地址");
  const pin=normalizeCode(input);
  if (!/^\d{8}$/.test(pin)) throw Error("请输入屏幕上的 8 位数字配对码");
  if (!crypto.subtle) throw Error("请通过本机 127.0.0.1 打开 WebUI");

  let a: bigint, A: Uint8Array<ArrayBuffer>;
  do {
    a=integer(crypto.getRandomValues(new Uint8Array(32)));
    A=bytes(modPow(g,a));
  } while (A.length!==384);
  const challenge=await exchange(ip,A);
  if (challenge.length<=16 || challenge.length>400) throw Error("设备配对应答不完整");
  const salt=challenge.slice(0,16), publicB=challenge.slice(16);
  const B=integer(publicB);
  if (!publicB[0] || B>=N) throw Error("设备配对应答无效");
  const n=bytes(N), generator=bytes(g,384);
  const k=integer(await hash(n,generator));
  const u=integer(await hash(A,bytes(B,384)));
  const x=integer(await hash(salt,await hash(encoder.encode(identity+":"+pin))));
  const base=(B+N-k*modPow(g,x)%N)%N;
  if (!u || !base) throw Error("设备配对应答无效");
  const session=await hash(bytes(modPow(base,a+u*x)));
  const hn=await hash(n), hg=await hash(generator);
  const proof=await hash(hn.map((b,i)=>b^hg[i]),await hash(encoder.encode(identity)),salt,A,publicB,session);
  const expected=await hash(A,proof,session);
  const response=await exchange(ip,proof);
  if (response.length!==124 || !expected.every((v,i)=>v===response[i]))
    throw Error("无法验证设备应答，请重新生成配对码");
  const key=await crypto.subtle.importKey("raw",session.slice(0,32),"AES-GCM",false,["decrypt"]);
  const raw=await crypto.subtle.decrypt({name:"AES-GCM",iv:response.slice(64,76),additionalData:expected},key,response.slice(76))
    .catch(()=>{throw Error("无法验证设备应答，请重新生成配对码")});
  return hex(new Uint8Array(raw));
}
