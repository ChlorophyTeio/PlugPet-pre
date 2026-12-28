// Estimate the most frequent colour at the actual content border (ignore letterboxing).
export function borderColor(p: Uint8ClampedArray): string | undefined {
  const bins = new Map<number, number[]>();
  function sample(i: number) {
    const r=p[i], g=p[i+1], b=p[i+2];
    const id=(r>>5)*64+(g>>5)*8+(b>>5);
    const bin=bins.get(id) || [0,0,0,0];
    bin[0]++; bin[1]+=r; bin[2]+=g; bin[3]+=b;
    bins.set(id,bin);
  }
  for (let k=0;k<240;k+=3) {
    for (const step of [1,240,-1,-240]) {
      const start=(Math.abs(step)===1?k*240:k)+(step<0?-239*step:0);
      for (let d=0;d<240;d++) {
        const i=(start+d*step)*4;
        if (p[i+3]>=200) {sample(i);break;}
      }
    }
  }
  const best=[...bins.values()].sort((a,b)=>b[0]-a[0])[0];
  if (!best) return;
  return "#"+best.slice(1).map(v=>Math.round(v/best[0]).toString(16).padStart(2,"0")).join("");
}

export function keyFrame(p: Uint8ClampedArray, color: string, tolerance: number, feather: number) {
  const mask=new Uint8Array(p.length/16);
  const rgb=parseInt(color.slice(1),16), r=rgb>>16,g=(rgb>>8)&255,b=rgb&255;
  for (let i=0;i<p.length;i+=4) {
    const d=Math.max(Math.abs(p[i]-r),Math.abs(p[i+1]-g),Math.abs(p[i+2]-b));
    const weight=d<=tolerance?0:d>=tolerance+feather?1:(d-tolerance)/feather;
    const alpha=Math.round(p[i+3]*weight/85);
    p[i+3]=85*alpha;
    mask[i>>4]|=alpha<<((i>>2 & 3)*2);
  }
  return mask;
}
