export function validCastIp(value: string) {
  return (
    /^(?:\d{1,3}\.){3}\d{1,3}$/.test(value) &&
    value.split(".").every((part) => String(Number(part)) === part && Number(part) <= 255)
  );
}

// A Wi-Fi control session may choose its own target; otherwise keep the last
// saved cast target (or the last device IP) so a USB control link stays intact.
export function pickCastTarget(
  primary: string,
  saved: string | null | undefined,
  previous: string | null | undefined,
) {
  for (const candidate of [primary.trim(), saved?.trim(), previous?.trim()]) {
    if (candidate && validCastIp(candidate)) return candidate;
  }
  return "";
}
