type Viewport = { left: number; top: number; width: number; height: number };

// Only allocate the visible square, even for panoramic sources. At most 8x
// (1920px) before the half-size passes; the initial filter handles larger ratios.
export function castScaleFactor(sourceWidth: number, width: number) {
  const ratio = sourceWidth / width;
  return ratio > 8 ? 8 : ratio > 4 ? 4 : ratio > 2 ? 2 : 1;
}

export function createCastScaler() {
  const levels = new Map<number, CanvasRenderingContext2D>();
  function draw(target: CanvasRenderingContext2D, source: CanvasImageSource,
                sourceWidth: number, view: Viewport) {
    let { left, top, width, height } = view;
    let factor = castScaleFactor(sourceWidth, width);
    let first = true;
    for (;;) {
      const size = 240 * factor;
      let ctx = factor === 1 ? target : levels.get(size);
      if (!ctx) {
        const canvas = document.createElement("canvas");
        canvas.width = canvas.height = size;
        ctx = canvas.getContext("2d")!;
        levels.set(size, ctx);
      }
      if (factor > 1) ctx.clearRect(0, 0, size, size);
      ctx.imageSmoothingEnabled = true;
      // Half-size bilinear filtering averages each aligned 2x2 pixel block.
      ctx.imageSmoothingQuality = first && sourceWidth > width * factor ? "high" : "low";
      ctx.drawImage(source, left * factor, top * factor, width * factor, height * factor);
      if (factor === 1) return;
      source = ctx.canvas;
      factor /= 2;
      left = top = 0;
      width = height = 240;
      first = false;
    }
  }
  return { draw, clear: () => levels.clear() };
}
