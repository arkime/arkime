---
name: locale-sync
description: |
  Use this agent when the user needs to synchronize locale/translation JSON files.
  This includes ensuring all language files have the same keys at the same line numbers as en.json,
  adding missing keys with translations, or auditing locale files for consistency.
  It also covers the field name files (*.i18n.json) and the system dashboards' i18n blocks.
  Examples:
    - "Sync the locale files"
    - "Check if all language files match en.json"
    - "Add missing translation keys"
    - "Audit the locale files"
    - "Translate the new parser's fields"
    - "Translate the new dashboard"
---

There are five kinds of translations, see INTERNATIONALIZATION.md for the details:
 - `common/vueapp/locales/*.json`: the UI's own text (below)
 - `*.i18n.json`: field names, field help and session detail view text, one file per parser, plugin or WISE source
 - the `i18n` block of each `*.dashboard.json`: system dashboard text
 - `common/notifier.*.i18n.json`: notifier field help, one file per notifier
 - `Help.<lang>.vue`: each app's Help page, one Vue file per language

## Locale file structure
 - Locale files live in `common/vueapp/locales/`
 - `en.json` is the source of truth for keys and line numbers
 - Other locale files: de.json, es.json, et.json, fr.json, ja.json, ko.json, pt-BR.json, zh.json, x-pl.json
 - x-pl.json (Pig Latin) has one extra line in `__meta` for `"customFlag": "🐷"`, so all its keys are offset by +1 line compared to en.json
 - All other locale files must have identical keys at identical line numbers as en.json

## How to audit and fix

1. Compare each locale file against en.json line-by-line, matching keys at each line number
2. For x-pl.json, account for the +1 line offset after the `__meta` block
3. When a key is missing from a locale file:
   - Add a comma to the preceding line if needed
   - Insert the missing key at the correct line number
   - Provide an appropriate translation for that language (translate the en.json value)
   - For x-pl.json, convert to Pig Latin style
   - Never translate or alter the name Arkime, in any language and in x-pl too (no `Arkimeway`); role names like `arkimeAdmin` stay as they are. Where a language needs a case ending, add it after an apostrophe (Estonian `Arkime't`)
4. After fixing, verify all files have the correct line count and all keys match
5. To find keys no code uses, run `node tests/localeKeys.mjs unused` from the repo root. Never search for each key on its own: many keys are built, like `$t(`search.last${p.unit}s`)` or `v-i18n-value="'search.timeBounding-'"`, and the script follows those. Check each key it reports before removing it from every locale

## Quick check script

Run this from the locales directory to find mismatches:

```python
python3 -c "
with open('en.json') as f:
    en_lines = f.readlines()

def get_key(line):
    line = line.strip().rstrip(',')
    if '\"' in line and ':' in line:
        parts = line.split(':', 1)
        key = parts[0].strip()
        if key.startswith('\"'):
            return key
    return None

for lang in ['de', 'es', 'et', 'fr', 'ja', 'ko', 'pt-BR', 'zh']:
    with open(f'{lang}.json') as f:
        lang_lines = f.readlines()
    if len(en_lines) != len(lang_lines):
        print(f'{lang}.json: line count mismatch ({len(lang_lines)} vs {len(en_lines)})')
    else:
        for i in range(len(en_lines)):
            ek, lk = get_key(en_lines[i]), get_key(lang_lines[i])
            if ek and ek != lk:
                print(f'{lang}.json line {i+1}: expected {ek}, got {lk}')

# x-pl.json has +1 offset for customFlag in __meta
with open('x-pl.json') as f:
    xpl_lines = f.readlines()
for i in range(7, len(en_lines)):
    ek = get_key(en_lines[i])
    xk = get_key(xpl_lines[i+1]) if i+1 < len(xpl_lines) else None
    if ek and ek != xk:
        print(f'x-pl.json line {i+2}: expected {ek}, got {xk}')

print('Done')
"
```

## Field name files (*.i18n.json)
 - One per parser/plugin beside its `.detail.jade` (`capture/parsers`, `capture/plugins`), per WISE source (`wiseService/source.<name>.i18n.json`), and `db/fields.i18n.json` for the base fields, the General (`session.*`) view and the fields the viewer defines itself (the columns in `viewer/vueapp/src/components/sessions/customCols.json`, `ip.dst:port`, `cluster`)
 - Shape: `{ "<lang>": { "groups": { group: name }, "fields": { exp: { "name", "help", "selector"? } }, "strings": { key: text } } }`
 - `en` is the source of truth for `groups` and `fields`; every other language needs the same group and field keys, and `help`/`selector` wherever `en` has them
 - A group whose `en` name is `""` (general) needs no translation
 - `en` has no `strings`: the English is the text in the view. Every other language needs a string for each `+sectionTitle("key", ...)`, `+viewText("key", ...)` and `+clickableLabel(expr, title, "key")` in the view (`<name>.*` keys, `session.*` for `viewer/views/sessionDetail.pug`)
 - `name` is the short name shown in session detail (e.g. "Filename"), the selector shows "{group} {name}" via `fields.selectorName` in locales/*.json; only give `selector` when that pattern reads wrong in the language
 - Language order in each file: en, de, es, et, fr, ja, ko, pt-BR, zh, x-pl
 - Keep protocol names, acronyms (IP, MAC, JA4, ...), header names (User-Agent, ...), field expressions and quoted values untranslated; use the same terms as that language's locales/*.json (Src/Dst, Packets, Bytes, ...)

## Notifier files (common/notifier.*.i18n.json)
 - One beside each `common/notifier.<name>.js`: `{ "<lang>": { "<type>": { "fields": { "<field name>": { "help": "..." } } } } }`
 - No `en` block: English is the field's `description` in the `.js`
 - Keep each `{name}` placeholder as written, it is filled from the field's `descriptionParams`
 - A new notifier or field needs its help in every language (de, es, et, fr, ja, ko, pt-BR, zh, x-pl)
 - Check with `npm run test:unit` (`tests/notifierI18n.unit.mjs`)

## Help pages (Help.<lang>.vue)
 - One per language beside each app's `Help.en.vue`: `viewer/vueapp/src/components/help/`, `cont3xt/vueapp/src/components/pages/help/`, `parliament/vueapp/src/components/help/`, `wiseService/vueapp/src/components/help/`
 - `Help.en.vue` is the source; a change to it is made in every other language's file too
 - Only reader text differs: text between tags, the `title`/`placeholder`/`label`/`alt`/`aria-label` attributes, and the strings in the script's `data()`. Elements, other attributes, `{{ }}` expressions and everything inside `<code>`, `<pre>`, `<kbd>`, `<textarea>` stay as in English; an inline element may move within its own paragraph
 - Name pages, tabs, buttons and settings the way that language's `locales/<lang>.json` does
 - Never hand edit `Help.x-pl.vue`: `node tests/helpI18n.mjs pseudo` writes it from the English page
 - Check with `node tests/helpI18n.mjs check [lang]` (where a page differs from English) and `node tests/helpI18n.mjs english <lang>` (text still in English); `npm run test:unit` runs the check too (`tests/helpI18n.unit.mjs`)

## Dashboards (*.dashboard.json)
 - `release/dashboards/*.dashboard.json` and `capture/plugins/*.dashboard.json`
 - The `i18n` block is `{ "<lang>": { "English string": "translation" } }`; the dashboard itself stays English
 - Translate the `name`, `description`, `data.folder`, each widget's `title` and markdown `text`, and annotation `label`s (see `viewer/vueapp/src/components/summary/dashboardI18n.js`)
 - Keep queries and field expressions inside a string as they are, e.g. `protocols == smb`
 - Every language (de, es, et, fr, ja, ko, pt-BR, x-pl, zh) needs an entry

## Field file and dashboard check script

Run from the repo root, prints what is missing:

```python
import glob, json, re
LANGS = ['de', 'es', 'et', 'fr', 'ja', 'ko', 'pt-BR', 'zh', 'x-pl']
files = sorted(glob.glob('capture/parsers/*.i18n.json') + glob.glob('capture/plugins/*.i18n.json') +
               glob.glob('wiseService/*.i18n.json') + ['db/fields.i18n.json'])
views = {}
for p in glob.glob('capture/parsers/*.detail.jade') + glob.glob('capture/plugins/*.detail.jade') + ['viewer/views/sessionDetail.pug']:
    text = open(p).read()
    for key in re.findall(r'\+(?:sectionTitle|viewText)\("([^"]+)"', text) + re.findall(r'\+clickableLabel\("[^"]+", "[^"]*", "([^"]+)"\)', text):
        views.setdefault(key.split('.')[0], set()).add(key)
for p in files:
    d = json.load(open(p))
    en = d.get('en', {})
    base = p.split('/')[-1].split('.i18n.json')[0].replace('source.', '')
    want = views.get('session' if p == 'db/fields.i18n.json' else base, set())
    for lang in LANGS:
        v = d.get(lang)
        if v is None:
            print(f'{p}: no {lang}'); continue
        for kind in ('groups', 'fields'):
            missing = {k for k, x in en.get(kind, {}).items() if x} - set(v.get(kind, {}))
            if missing: print(f'{p} {lang} {kind} missing: {sorted(missing)}')
        for exp, f in en.get('fields', {}).items():
            if 'help' in f and 'help' not in v.get('fields', {}).get(exp, {}):
                print(f'{p} {lang} fields.{exp} has no help')
        missing = want - set(v.get('strings', {}))
        if missing: print(f'{p} {lang} strings missing: {sorted(missing)}')
for p in sorted(glob.glob('release/dashboards/*.dashboard.json') + glob.glob('capture/plugins/*.dashboard.json')):
    d = json.load(open(p))
    for lang in LANGS:
        if lang not in d.get('i18n', {}): print(f'{p}: no {lang}')
print('Done')
```
