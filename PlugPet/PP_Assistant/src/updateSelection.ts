import type { Release } from "./releases.ts";

export type UpdateChannel = "main" | "pre";

export function tagVersion(tag: string) {
  return /^firmware-(?:main|pre)-([0-9]{6})$/.exec(tag)?.[1] || "";
}

export function deviceFirmwareVersion(raw: string) {
  return /^ppnet-([0-9]{6})$/.exec(raw.trim())?.[1] || "";
}

function newest(
  list: Release[],
  channel: UpdateChannel,
  accepts: (release: Release) => boolean,
) {
  return list
    .filter((release) => {
      const version = tagVersion(release.tag_name);
      return (
        version &&
        !release.draft &&
        release.prerelease === release.tag_name.startsWith("firmware-pre-") &&
        (channel === "pre" || !release.prerelease) &&
        accepts(release)
      );
    })
    .sort(
      (a, b) =>
        Number(tagVersion(b.tag_name)) - Number(tagVersion(a.tag_name)) ||
        Number(a.prerelease) - Number(b.prerelease),
    )[0];
}

// The pre channel also accepts stable releases. For the same number stable wins,
// matching both the documented release rule and the WebUI updater.
export function selectWebUiRelease(list: Release[], channel: UpdateChannel) {
  return newest(list, channel, (release) =>
    release.assets.some(
      (asset) =>
        asset.name === "manifest.json" &&
        asset.digest?.startsWith("sha256:"),
    ),
  );
}

export function selectFirmwareRelease(
  list: Release[],
  channel: UpdateChannel,
) {
  return newest(list, channel, (release) =>
    release.assets.some(
      (asset) =>
        asset.name === "firmware.bin" &&
        asset.size > 0 &&
        asset.size <= 0x1f0000 &&
        asset.digest?.startsWith("sha256:"),
    ),
  );
}
