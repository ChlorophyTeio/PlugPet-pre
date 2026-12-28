let lastActivity = Date.now();

if (typeof window !== "undefined") {
  for (const event of ["pointerdown", "pointermove", "keydown", "wheel", "input", "touchstart"]) {
    window.addEventListener(event, () => (lastActivity = Date.now()), {
      passive: true,
    });
  }
}

export function isIdle(ms: number) {
  return Date.now() - lastActivity >= ms;
}

