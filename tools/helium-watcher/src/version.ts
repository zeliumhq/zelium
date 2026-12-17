// Helium versions are tags of four numbers, such as 0.23.3.1.

export type Version = readonly [number, number, number, number];

/** The version a tag names, or null when the tag is not of the form a.b.c.d. */
export function parseVersion(tag: string): Version | null {
  const match = /^(\d{1,9})\.(\d{1,9})\.(\d{1,9})\.(\d{1,9})$/.exec(tag);
  if (!match) return null;
  return [Number(match[1]), Number(match[2]), Number(match[3]), Number(match[4])];
}

/** Negative when a is older than b, positive when it is newer, 0 when they are the same. */
export function compareVersions(a: Version, b: Version): number {
  for (let i = 0; i < 4; i++) {
    if (a[i] !== b[i]) return a[i]! < b[i]! ? -1 : 1;
  }
  return 0;
}
