<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<!--
Shows an app's Help page in the page's language. Each app keeps one Vue file
per language (help/Help.en.vue, help/Help.de.vue, ...) and hands them all to
this component, which loads only the one that is needed. A language without
a file gets the English page. See INTERNATIONALIZATION.md.
-->
<template>
  <component
    :is="page"
    v-if="page"
    :lang="pageLang"
    @vue:mounted="pageMounted" />
</template>

<script setup>
import { shallowRef, watch } from 'vue';
import { useI18n } from 'vue-i18n';

const props = defineProps({
  // every language's page: import.meta.glob('./help/Help.*.vue')
  pages: { type: Object, required: true }
});

const { locale } = useI18n({ useScope: 'global' });
const page = shallowRef(null);
// the language the page is written in, which is English when the page's
// language has no file: a lang attribute on the page, and for its lists
const pageLang = shallowRef('en');
let request = 0;
let scrolled = false;

function pathFor (lang) {
  return Object.keys(props.pages).find(path => path.endsWith(`/Help.${lang}.vue`));
}

async function load (lang) {
  const mine = ++request;
  for (const [path, pathLang] of [[pathFor(lang), lang], [pathFor('en'), 'en']]) {
    if (!path) { continue; }
    try {
      const loaded = await props.pages[path]();
      // the language changed again while this one was loading
      if (mine === request) {
        pageLang.value = pathLang;
        page.value = loaded.default;
      }
      return;
    } catch (err) {
      console.error('Failed to load help page', path, err);
    }
  }
}

// The page arrives after the browser has given up on the url's #anchor, so
// go there once the first page is in. A language switch keeps its place.
function pageMounted () {
  if (scrolled) { return; }
  scrolled = true;

  let id = window.location.hash.slice(1);
  try { id = decodeURIComponent(id); } catch { /* use it as is */ }
  const target = id ? document.getElementById(id) : null;
  if (target) { target.scrollIntoView(); }
}

watch(locale, load, { immediate: true });
</script>
