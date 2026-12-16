# Arkime Internationalization Guide

This guide explains how to use and contribute to internationalization (i18n) in the Arkime viewer application using [Vue I18n v11](https://github.com/intlify/vue-i18n).

> **Contributing to translations?** See the [Contributing Guide](CONTRIBUTING.md#internationalization-i18n-globe_with_meridians) for information on how to add new languages or improve existing translations.

## 🚀 Quick Start

Vue I18n is already configured and ready to use! The setup includes:

- **Smart locale detection**: localStorage → browser language → fallback to English
- **9 supported languages**: English, Spanish, French, German, Japanese, Korean, Chinese, Estonian, Brazilian Portuguese
- **Composition API**: Modern Vue 3 approach with `useI18n()`
- **Global injection**: Use `$t()` in templates
- **Language persistence**: User preferences saved in localStorage
- **Shared components**: LanguageSwitcher and translation files available across all Arkime applications

## 📝 Using Translations in Components

### 1. Template Usage (Global `$t` function)

```vue
<template>
  <div>
    <!-- Simple translation -->
    <h1>{{ $t('navigation.sessions') }}</h1>

    <!-- In attributes -->
    <input :placeholder="$t('search.expression')" />

    <!-- In directives -->
    <button :title="$t('common.search')">Search</button>
  </div>
</template>
```

### 2. Composition API Usage

```vue
<script setup>
import { useI18n } from 'vue-i18n';

const { t, locale } = useI18n();

// Use in computed properties
const buttonText = computed(() => t('common.save'));

// Use in methods
const showMessage = () => {
  alert(t('errors.networkError'));
};

// Access current locale
console.log('Current language:', locale.value);
</script>
```

### 3. Options API Usage

```vue
<script>
export default {
  computed: {
    title() {
      return this.$t('sessions.title');
    }
  },
  methods: {
    handleError() {
      console.error(this.$t('errors.loadingFailed'));
    }
  }
};
</script>
```

## 🔧 Adding New Translations

### 1. Add to Translation Files

Update all locale files in `common/vueapp/locales/`:

```json
// en.json
{
  "newFeature": {
    "title": "New Feature",
    "description": "This is a new feature"
  }
}

// es.json
{
  "newFeature": {
    "title": "Nueva Funcionalidad",
    "description": "Esta es una nueva funcionalidad"
  }
}
```

### 2. Use in Components

```vue
<template>
  <div>
    <h2>{{ $t('newFeature.title') }}</h2>
    <p>{{ $t('newFeature.description') }}</p>
  </div>
</template>
```

## 🌐 Language Switching

### Automatic Language Detection

The LanguageSwitcher component automatically detects and sets the best language using this priority order:

1. **Saved preference** (localStorage): If user previously selected a language
2. **Browser language**: Detects browser's default language (`navigator.language`)
   - Handles locale variants (e.g., `en-US` → `en`, `es-MX` → `es`)
   - Only sets if we support the base language code
3. **Fallback to English**: If no saved preference and browser language not supported

### Using the Language Switcher Component

The LanguageSwitcher component uses the `country-code-emoji` package to generate flag emojis dynamically based on country codes.

```vue
<template>
  <div>
    <!-- Add anywhere in your template -->
    <LanguageSwitcher />
  </div>
</template>

<script setup>
import LanguageSwitcher from '@common/LanguageSwitcher.vue';
</script>
```

## 🔄 Using i18n in Other Arkime Applications

The internationalization system is designed to be shared across all Arkime applications (viewer, cont3xt, parliament, wiseService).

### Setting up i18n in Other Apps

1. **Import shared translation files**:
```javascript
import { createI18n } from 'vue-i18n';
import english from '@common/locales/en.json';
import spanish from '@common/locales/es.json';
// ... other languages

const i18n = createI18n({
  messages: { en: english, es: spanish, /* ... */ }
});
```

2. **Use the shared LanguageSwitcher component**:
```vue
<template>
  <div>
    <LanguageSwitcher />
  </div>
</template>

<script setup>
import LanguageSwitcher from '@common/LanguageSwitcher.vue';
</script>
```

3. **Use translations in your components**:
```vue
<template>
  <h1>{{ $t('navigation.stats') }}</h1>
  <button>{{ $t('common.search') }}</button>
</template>
```

### Application-Specific Translations

If an application needs specific translations not shared across all apps:

1. **Create app-specific locale files** (e.g., `cont3xt-specific.json`)
2. **Merge with common translations**:
```javascript
import commonEnglish from '@common/locales/en.json';
import cont3xtEnglish from './locales/cont3xt-en.json';

const englishMessages = { ...commonEnglish, ...cont3xtEnglish };
```

## 📚 Translation Key Organization

Our translations are organized hierarchically:

```
common.*        - Universal UI elements (save, cancel, etc.)
navigation.*    - Menu items and navigation
sessions.*      - Session-related terms
search.*        - Search functionality
stats.*         - Statistics and metrics
errors.*        - Error messages
```

### Examples:

```javascript
$t('common.search')           // "Search"
$t('navigation.sessions')     // "Sessions"
$t('sessions.startTime')      // "Start Time"
$t('search.expression')       // "Search Expression"
$t('stats.captureStats')      // "Capture Statistics"
$t('errors.loadingFailed')    // "Failed to load data"
```

## 🎯 Best Practices

### 1. Always Use Translation Keys

❌ **Don't do this:**
```vue
<button>Search Sessions</button>
```

✅ **Do this:**
```vue
<button>{{ $t('search.searchSessions') }}</button>
```

### 2. Keep Keys Descriptive

❌ **Don't do this:**
```javascript
$t('btn1')  // unclear
$t('text')  // too generic
```

✅ **Do this:**
```javascript
$t('sessions.exportButton')
$t('search.timeRangeLabel')
```

### 3. Group Related Translations

```json
{
  "sessions": {
    "title": "Sessions",
    "export": "Export Sessions",
    "filter": "Filter Sessions",
    "columns": {
      "startTime": "Start Time",
      "endTime": "End Time",
      "protocol": "Protocol"
    }
  }
}
```

### 4. Handle Missing Translations Gracefully

Vue I18n will automatically fall back to English if a translation is missing.

### 5. Never Translate the Name Arkime

Arkime stays Arkime in every language, including the x-pl test locale, and so do role names like `arkimeAdmin`. Where a language needs a case ending, add it after an apostrophe (Estonian `Arkime't`).

### 6. Removing Unused Keys

`node tests/localeKeys.mjs unused` lists the `en.json` keys no code uses. A search for each key misses the ones the code builds, like `` $t(`search.last${p.unit}s`) ``, so use the script, and check each key it lists before removing it from every locale.

## 🔍 Advanced Usage

### 1. Pluralization (when needed)

```json
{
  "sessions": {
    "count": "no sessions | {count} session | {count} sessions"
  }
}
```

```vue
<template>
  <p>{{ $t('sessions.count', sessionCount) }}</p>
</template>
```

### 2. Variable Interpolation

```json
{
  "welcome": "Welcome {username} to Arkime!"
}
```

```vue
<template>
  <h1>{{ $t('welcome', { username: user.name }) }}</h1>
</template>
```

## 🏷️ Field Names and Session Detail Views

Field names, field help and the text in session detail views don't live in
`locales/*.json`. Each parser, plugin or WISE source ships a `<name>.i18n.json`
next to its `<name>.detail.jade` (or `source.<name>.js`), and the base fields'
are in `db/fields.i18n.json`. That way a parser or plugin from outside this repo
adds its own the same way. `db/fields.i18n.json` also names the fields the
viewer defines itself, by their `exp`: the sessions table's multi-field columns
(`viewer/vueapp/src/components/sessions/customCols.json`: `info`, `src`,
`dbby`, ...), `ip.dst:port` and multi-viewer's `cluster`.

```json
{
  "en": {
    "groups": { "smb": "SMB" },
    "fields": { "smb.fn": { "name": "Filename", "help": "SMB files opened, created, deleted" } }
  },
  "de": {
    "groups": { "smb": "SMB" },
    "fields": { "smb.fn": { "name": "Dateiname", "help": "..." } },
    "strings": { "smb.title": "SMB" }
  }
}
```

- `name` is the field's short name, shown in the session detail. Pull-downs,
  columns and the Help page show `fields.selectorName` from `locales/*.json`,
  `{group} {name}` in English, or the field's `selector` if it has one.
- `help` is the tooltip and Help page text.
- `strings` is a view's other text, by the key the view gives `+viewText` or
  `+sectionTitle` (`viewer/views/mixins.pug`). A view's own text is the English.
- Anything a file leaves out falls back to the English, then to the
  `friendlyName` and `help` in the fields db, which is what v6 shows.
- `.cnt`, GEO, ASN and RIR field names are built from their base field with
  the `fields.*Name` and `fields.*Help` messages in `locales/*.json`.
- The viewer reads the files from `pluginsDir`, then `parsersDir`, the first
  one to give a string wins, so a site can drop a file in `pluginsDir` that
  renames only the fields it lists. WISE serves its sources' files on `/i18n`,
  a WISE section can point at one with `i18n=`.

### Adding a parser, plugin or WISE source

1. Give each section of the view a title with `+sectionTitle("<name>.title", "Title")`,
   and each label with `+fieldText("<exp>", "Label")` when it is the field's name,
   or `+viewText("<name>.<key>", "Text")` for any other text. A label inside a
   row, like DNS's `Query: Type .. Class ..`, keeps the view's word with
   `+clickableLabel("<exp>", "Type", "<name>.type")`. `+viewText` takes `{name}`s
   to fill, `+viewText("key", "By {user} at {time}", { user: .., time: .. })`, so
   each language can put them in its own word order.
2. Write `<name>.i18n.json` with an `en` block naming every field the parser
   defines (`groups`, `fields`), then a block per language with the same
   `groups` and `fields` keys plus the view's `strings`. A group whose English
   name is `""` (general) has no prefix and needs no translation.
3. Install it beside the `.detail.jade` (the `Makefile.in` rules in
   `capture/parsers`, `capture/plugins` and `wiseService` already do this for
   `*.i18n.json`).

## 📊 Dashboards

System dashboards (`release/dashboards/*.dashboard.json`, a plugin's
`<name>.dashboard.json`, or any file in a `dashboardsDir`) carry their own
translations in an `i18n` block, keyed by the English text itself:

```json
{
  "name": "SMB",
  "description": "SMB sessions: protocols == smb",
  "data": { "widgets": [ { "title": "Files", "...": "..." } ] },
  "i18n": {
    "de": { "SMB sessions: protocols == smb": "SMB-Sitzungen: protocols == smb", "Files": "Dateien" }
  }
}
```

- What is translated: the dashboard's `name`, `description`, `data.folder`,
  each widget's `title` and markdown `text`, and annotation `label`s
  (`viewer/vueapp/src/components/summary/dashboardI18n.js`).
- The file stays English. A string with no translation stays English, and a
  language falls back to its base language (`pt` for `pt-BR`).
- Keep field expressions, queries and protocol names as they are inside a
  translated string, e.g. `protocols == smb`.
- Field names in widgets come from the field files above, not from here.
- Dashboards users save from the page are not translated.

## 🔔 Notifier Field Help and Messages

A notifier's field help isn't in `locales/*.json` either. Each notifier ships a
`notifier.<name>.i18n.json` next to its `common/notifier.<name>.js`, so one
dropped in brings its own translations and no shared file changes:

```json
{
  "de": {
    "syslog": {
      "fields": {
        "host": { "help": "Hostname oder IP-Adresse des Syslog-Servers" }
      }
    }
  }
}
```

- The second level is the notifier type the file registers (a file can register
  several, as `notifier.notifme.js` does) and the fields are keyed by field `name`
- English is the field's `description` in the `.js`, so the file has no `en` block
- A number the code defines goes in the field's `descriptionParams` and is
  written `{name}` in each help, which `common/notifier.js` fills when it loads
  the file (see `retry` in `notifier.pushover.js`)
- A type can instead set the same `{ "<lang>": { "fields": ... } }` block as
  `i18n` in its `api.register()` call when it wants to stay one file
- A language or field with no translation shows the English description
- What a type's own `validate` refuses goes beside `fields` as
  `"messages": { "<key>": "..." }`. English is the `messages` map the type
  registers, `validate` returns `{ key, params, text }`, the server answers with
  `notifierI18n: "<key>"` and `i18nParams`, and the page fills each `{name}`
  (see `notifier.pushover.js`). A `validate` that returns a plain string still
  works and shows in English
- `tests/notifierI18n.unit.mjs` (`npm run test:unit`) checks every shipped
  notifier covers every field and message in every language

## ❓ Help Pages

The Help pages are prose, so they are not in `locales/*.json`. Each app has one
Vue file per language, `Help.<lang>.vue`, next to `Help.en.vue`:

| App | Directory |
|---|---|
| Viewer | `viewer/vueapp/src/components/help/` |
| Cont3xt | `cont3xt/vueapp/src/components/pages/help/` |
| Parliament | `parliament/vueapp/src/components/help/` |
| WISE | `wiseService/vueapp/src/components/help/` |

- The app's `Help.vue` hands every language's file to `common/vueapp/HelpPage.vue`,
  which loads only the one for the page's language. A language with no file gets
  the English page
- `Help.en.vue` is the source. The other files are the same page with only the
  reader's text changed: the text between tags, the `title`, `placeholder`,
  `label`, `alt` and `aria-label` attributes, and the strings in the script's
  `data()` (the viewer's `navTitles`, Cont3xt's tab titles and tips)
- Everything else stays as it is in English: the elements and their order, every
  other attribute, `{{ }}` expressions, and what is inside `<code>`, `<pre>`,
  `<kbd>` and `<textarea>`. An inline element (a link, `<strong>`, an icon) may
  move within its own paragraph when the language's word order needs it
- Name things on screen (pages, tabs, buttons, settings) the way that language's
  `locales/<lang>.json` does
- Styles and anything computed are not in the language files: styles are in the
  app's `Help.vue`, shared logic in `helpPage.js`, and the viewer's side nav and
  field list in `HelpNav.vue` and `HelpFields.vue` (their text is `help.fields.*`
  in `locales/*.json`)

Changing a Help page means changing it in every language:

1. Edit `Help.en.vue`
2. Make the same change in each `Help.<lang>.vue`, translated
3. `node tests/helpI18n.mjs pseudo` rewrites the `x-pl` pages from the English ones
4. `node tests/helpI18n.mjs check` lists where a language's page no longer matches
   the English one, and `node tests/helpI18n.mjs english <lang>` lists text that
   language still has in English

`tests/helpI18n.unit.mjs` (`npm run test:unit`) runs the same check, so a section
added only to the English page fails the build instead of going missing in the
other languages.

## 🆕 Adding a Language

A new language needs more than `common/vueapp/locales/<lang>.json`:

1. `common/vueapp/locales/<lang>.json`, with every key in `en.json` at the same line
2. A `<lang>` block in every `*.i18n.json` (`capture/parsers`, `capture/plugins`,
   `wiseService`, `db/fields.i18n.json`, `common/notifier.*.i18n.json`,
   `tests/plugins/test.i18n.json` is optional), and the language in the `LANGS`
   list of `tests/notifierI18n.unit.mjs`
3. A `<lang>` entry in the `i18n` block of every `*.dashboard.json`
   (`release/dashboards`, `capture/plugins`)
4. The language in the LanguageSwitcher and each application's `main.js`
5. A `Help.<lang>.vue` for each of the four apps (see Help Pages), and the
   language in the `LANGS` list of `tests/helpI18n.mjs`

## 🐛 Troubleshooting

### Translation Not Showing?

1. **Check the key exists** in all locale files
2. **Verify the path** is correct (`sessions.title` not `session.title`)
3. **Check console** for i18n warnings
4. **Ensure i18n is imported** in main.js

### Language Not Persisting?

1. **Check localStorage** permissions
2. **Verify LanguageSwitcher** sets localStorage correctly
3. **Check browser** language detection logic

## 📁 File Structure

```
arkime/
├── INTERNATIONALIZATION.md              # This guide
├── CONTRIBUTING.md                      # Includes i18n contribution guidelines
├── common/vueapp/
│   ├── locales/                         # Shared translation files
│   │   ├── en.json                     # English (default)
│   │   ├── es.json                     # Spanish
│   │   ├── fr.json                     # French
│   │   ├── de.json                     # German
│   │   ├── ja.json                     # Japanese
│   │   ├── ko.json                     # Korean
│   │   ├── zh.json                     # Chinese
│   │   ├── et.json                     # Estonian
│   │   ├── pt-BR.json                  # Brazilian Portuguese
│   │   └── x-pl.json                   # Pig-Latin (testing)
│   ├── LanguageSwitcher.vue           # Shared language selector component
│   └── I18nExample.vue                # Shared usage examples
├── capture/parsers/*.i18n.json          # Field names, help and view text per parser
├── capture/plugins/*.i18n.json          # ... per plugin
├── wiseService/source.*.i18n.json       # ... per WISE source
├── db/fields.i18n.json                  # Base fields and the General view
├── common/notifier.*.i18n.json          # Notifier field help per notifier
├── common/vueapp/HelpPage.vue           # Loads an app's Help page in the page's language
├── */vueapp/src/components/**/help/Help.<lang>.vue # Each app's Help page, one file per language
├── tests/helpI18n.mjs                   # Checks the Help pages against Help.en.vue, writes the x-pl ones
├── tests/localeKeys.mjs                 # Lists the en.json keys no code uses, built keys included
├── release/dashboards/*.dashboard.json  # System dashboards, each with an i18n block
├── viewer/fieldI18n.js                  # Reads the *.i18n.json files, /api/fields/i18n
└── viewer/vueapp/src/
    ├── main.js                         # Vue I18n configuration
    ├── components/search/fieldI18n.js  # Applies field names in the page's language
    └── components/summary/dashboardI18n.js # Applies a dashboard's i18n block
```

## 🔄 Migration Guide

To add i18n to existing components:

1. **Replace hardcoded text** with `$t()` calls
2. **Add translation keys** to all locale files
3. **Test with different languages**
4. **Add LanguageSwitcher** where appropriate

### Example Migration:

**Before:**
```vue
<button>Save Changes</button>
```

**After:**
```vue
<button>{{ $t('common.save') }}</button>
```

And add to locale files:
```json
{
  "common": {
    "save": "Save"
  }
}
```

## 📞 Getting Help

- Check the [Vue I18n documentation](https://vue-i18n.intlify.dev/)
- Look at `common/vueapp/I18nExample.vue` for practical examples
- Test your translations with the LanguageSwitcher component

Happy internationalizing! 🌍
