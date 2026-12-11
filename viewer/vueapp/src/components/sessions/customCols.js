/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

The sessions table's built-in multi-field columns (Info, Src IP / Country,
...). Reactive, so a column header follows when the page's language changes
their names (fieldI18n.js); db/fields.i18n.json names them by exp.
*/
import { reactive } from 'vue';
import customCols from './customCols.json';

export default reactive(customCols);
