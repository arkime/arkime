/*
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
*/

// Vuetify's own text ("No data available", "Items per page", the date
// picker's month and day names) in the app's language, from the
// translations Vuetify ships

import { watch } from 'vue';
import { de, en, es, et, fr, ja, ko, pt, zhHans } from 'vuetify/locale';

const messages = { de, en, es, et, fr, ja, ko, pt, zhHans };

// Arkime's language codes that Vuetify names differently
const vuetifyCode = { 'pt-BR': 'pt', zh: 'zhHans' };

/**
 * The locale and date options for createVuetify
 * @returns {Object} The locale and date parts of Vuetify's options
 */
export function vuetifyLocaleOptions () {
  return {
    locale: { locale: 'en', fallback: 'en', messages },
    // Vuetify's dates take pt as Portugal's Portuguese
    date: { locale: { pt: 'pt-BR' } }
  };
}

/**
 * Keep Vuetify's language the app's language. One Vuetify has no
 * translation for, like the x-pl test language, shows Vuetify's English.
 * @param {Object} vuetify - The app's Vuetify instance
 * @param {Object} i18n - The app's vue-i18n instance
 */
export function followLanguage (vuetify, i18n) {
  watch(i18n.global.locale, (lang) => {
    // own keys only, a language like __proto__ is not one of them
    const code = Object.hasOwn(vuetifyCode, lang) ? vuetifyCode[lang] : lang;
    vuetify.locale.current.value = Object.hasOwn(messages, code) ? code : 'en';
  }, { immediate: true });
}
