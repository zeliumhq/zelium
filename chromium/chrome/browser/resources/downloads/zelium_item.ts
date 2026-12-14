// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview zelium: what a row of chrome://downloads shows beyond
 * Chromium's: the extension on the file's tile, the muted line under the name
 * and the icon of the pause button.
 */

import type {MojomData} from './data.js';
import {State} from './downloads.mojom-webui.js';

/**
 * `bytes` as the browser writes sizes in a download's progress line
 * ("176 KB", "2.3 MB"), in the user's locale. The units are powers of 1024,
 * and a number under 100 keeps one decimal.
 */
function formatFileSize(bytes: number): string {
  const units = ['byte', 'kilobyte', 'megabyte', 'gigabyte', 'terabyte'];
  let value = bytes;
  let unit = 0;
  while (value >= 1024 && unit < units.length - 1) {
    value /= 1024;
    unit++;
  }
  // Intl writes "kB" where the browser's own sizes say "KB".
  return new Intl
      .NumberFormat(undefined, {
        style: 'unit',
        unit: units[unit],
        unitDisplay: 'short',
        maximumFractionDigits: unit > 0 && value < 100 ? 1 : 0,
      })
      .format(value)
      .replace('kB', 'KB');
}

/**
 * The file name's extension in lower case, for the tag on the file's tile.
 * Empty when the name has none or it is longer than four characters.
 */
export function fileExtension(data: MojomData|undefined): string {
  const name = data?.fileName || '';
  const dot = name.lastIndexOf('.');
  const extension = dot > 0 ? name.slice(dot + 1) : '';
  return extension.length <= 4 ? extension.toLowerCase() : '';
}

/**
 * Whether nothing is left of the download: it was cancelled, or its file is
 * no longer on disk. Such a row is struck through and faded.
 */
export function isGone(data: MojomData|undefined): boolean {
  return !!data &&
      (data.fileExternallyRemoved || data.state === State.kCancelled);
}

/** Whether the download stopped on an error, which its meta line shows red. */
export function isInterrupted(data: MojomData|undefined): boolean {
  return data?.state === State.kInterrupted;
}

/** The icon of the quick button that pauses or resumes. */
export function pauseOrResumeIcon(data: MojomData|undefined): string {
  return data?.state === State.kInProgress ? 'zl:pause' : 'zl:play';
}

/**
 * The muted line under the file name. It is `tag`, the download's status
 * ("Deleted", "Network error"), when there is one, else the size of a
 * finished file and the host it came from.
 */
export function metaLine(data: MojomData|undefined, tag: string): string {
  if (!data) {
    return '';
  }
  if (tag) {
    return tag;
  }
  const parts: string[] = [];
  const total = Number(data.total);
  if (data.state === State.kComplete && total > 0) {
    parts.push(formatFileSize(total));
  }
  try {
    const host = new URL(data.url || '').hostname;
    if (host) {
      parts.push(host);
    }
  } catch {
    // A download without a URL shows only its size.
  }
  return parts.join(' · ');
}
