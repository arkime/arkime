/**
 * Copyright Yahoo Inc.
 * SPDX-License-Identifier: Apache-2.0
 *
 * The b query parameter holds the search text as base64. Text made of latin1 characters is plain
 * btoa, which can't encode anything else, so other text (emoji) is u. and its UTF-8 bytes. No
 * base64 has a . in it. apiMcp.js builds the same links.
 */
export const encodeSearch = (text) => {
  text = String(text);
  if (!/[^\u0000-\u00ff]/.test(text)) { return btoa(text); }
  return 'u.' + btoa(Array.from(new TextEncoder().encode(text), c => String.fromCharCode(c)).join(''));
};

export const decodeSearch = (b) => {
  if (!b.startsWith('u.')) { return atob(b); }
  return new TextDecoder().decode(Uint8Array.from(atob(b.slice(2)), c => c.charCodeAt(0)));
};
