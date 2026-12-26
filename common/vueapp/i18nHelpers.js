/**
 * Copyright Yahoo Inc.
 * SPDX-License-Identifier: Apache-2.0
 **/

// For use with option menu items, e.g. v-i18n-value="'settings.something-.'" = settings.something-[value]
export const i18nValue = {
  mounted(el, binding) {
    const vm = binding.instance;
    if (vm && vm.$t) {
      el.textContent = vm.$t(binding.value + el.value.replace('.', ''));
    }
  },
  updated(el, binding) {
    const vm = binding.instance;
    if (vm && vm.$t) {
      el.textContent = vm.$t(binding.value + el.value.replace('.', ''));
    }
  }
};

// For use with b-dropdown-item items, e.g. v-i18n-bdd="'settings.options.'" = settings.options.[id]
export const i18nBDD = {
  mounted(el, binding, vnode) {
    const vm = binding.instance;
    let target = el.children[0];
    if (vm && vm.$t && target !== undefined) {
      target.textContent = vm.$t(binding.value + target.id);
    }
  },
  updated(el, binding) {
    const vm = binding.instance;
    let target = el.children[0];
    if (vm && vm.$t && target !== undefined) {
      target.textContent = vm.$t(binding.value + target.id);
    }
  }
};

// The page's language as a sorting locale: a tag the browser's Intl rejects
// (the x-pl pseudo language) sorts the browser's default way instead of
// throwing out of a render
const sortLocales = new Map();
export function sortLocale (locale) {
  if (!sortLocales.has(locale)) {
    let ok = locale;
    try { new Intl.Collator(locale); } catch (e) { ok = undefined; }
    sortLocales.set(locale, ok);
  }
  return sortLocales.get(locale);
}
