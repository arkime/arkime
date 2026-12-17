<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<!--
The Help page's field list: every field with its expression, database field,
operators and type. Each language's page passes the heading text as the slot.
-->
<template>
  <h3
    id="fields"
    class="d-flex align-center gap-2">
    <span class="flex-grow-1">
      <slot />
    </span>
    <div class="arkime-input-group header-input">
      <span class="arkime-input-label arkime-input-label-fw">
        <v-icon icon="mdi-magnify" />
      </span>
      <input
        type="text"
        v-model="searchFields"
        class="arkime-input-control"
        :placeholder="$t('common.searchForFields')">
    </div>
    <v-btn
      color="primary"
      variant="flat"
      size="small"
      density="comfortable"
      @click="toggleDBFields">
      {{ showDBFields ? text.hideDbFields : text.displayDbFields }}
    </v-btn>
  </h3>

  <div
    v-if="fields"
    class="fields-table-scroll">
    <table
      class="arkime-table fields-table">
      <thead>
        <tr>
          <th
            class="cursor-pointer"
            @click="sortFields('friendlyName')">
            {{ text.name }}
            <v-icon
              icon="mdi-chevron-up"
              v-show="fieldQuery.sortField === 'friendlyName' && !fieldQuery.desc" />
            <v-icon
              icon="mdi-chevron-down"
              v-show="fieldQuery.sortField === 'friendlyName' && fieldQuery.desc" />
          </th>
          <th
            class="cursor-pointer"
            @click="sortFields('exp')">
            {{ text.field }}
            <v-icon
              icon="mdi-chevron-up"
              v-show="fieldQuery.sortField === 'exp' && !fieldQuery.desc" />
            <v-icon
              icon="mdi-chevron-down"
              v-show="fieldQuery.sortField === 'exp' && fieldQuery.desc" />
          </th>
          <th
            v-if="showDBFields"
            class="cursor-pointer"
            @click="sortFields('dbField')">
            {{ text.dbField }}
            <v-icon
              icon="mdi-chevron-up"
              v-show="fieldQuery.sortField === 'dbField' && !fieldQuery.desc" />
            <v-icon
              icon="mdi-chevron-down"
              v-show="fieldQuery.sortField === 'dbField' && fieldQuery.desc" />
          </th>
          <th>
            {{ text.operators }}
          </th>
          <th>
            {{ text.dataType }}
          </th>
          <th>
            {{ text.what }}
          </th>
        </tr>
      </thead>
      <!-- a plain tbody: animating 1,000+ rows made every filter, sort and
           language change take seconds -->
      <tbody>
        <tr
          v-for="field in filteredFields"
          :key="field.exp">
          <td class="field-name">
            {{ field.friendlyName }}
          </td>
          <td class="field-exp">
            <template
              v-for="(part, i) in breakable(field.exp)"
              :key="i">
              <wbr v-if="i">{{ part }}
            </template>
          </td>
          <td
            class="field-exp"
            v-if="showDBFields">
            <template
              v-for="(part, i) in breakable(field.dbField)"
              :key="i">
              <wbr v-if="i">{{ part }}
            </template>
          </td>
          <td class="no-wrap">
            {{ fieldOperator(field) }}
          </td>
          <td class="no-wrap">
            {{ fieldType(field) }}
          </td>
          <td class="field-help">
            {{ field.help }}
          </td>
        </tr>
      </tbody>
    </table>
  </div>
  <div
    v-if="!filteredFields || !filteredFields.length"
    class="text-danger text-center mb-4">
    <v-icon icon="mdi-alert" />&nbsp;
    {{ text.noResults }}
  </div>
</template>

<script>
import { searchFields } from '@common/vueFilters.js';

let timeout;

// the operators a field type takes; its name is the page's fieldsText.types
const operators = {
  ip: '==, !=',
  lotermfield: '==, !=',
  termfield: '==, !=',
  uptermfield: '==, !=',
  integer: '<, <=, ==, >=, >, !=',
  seconds: '<, <=, ==, >=, >, !='
};

export default {
  name: 'HelpFields',
  props: {
    // the page's words for the list: fieldsText in Help.<language>.vue
    text: { type: Object, required: true }
  },
  data: function () {
    return {
      searchFields: '',
      showDBFields: true,
      filteredFields: [],
      fieldQuery: {
        sortField: 'exp',
        desc: false
      }
    };
  },
  watch: {
    searchFields: function () {
      this.debounceGetFilteredFields();
    },
    // the field names follow the page's language
    fields: function () {
      this.getFilteredFields();
    }
  },
  computed: {
    fields () {
      return this.fixFields(this.$store.state.fieldsArr);
    }
  },
  created: function () {
    this.getFilteredFields();
  },
  beforeUnmount: function () {
    if (timeout) { clearTimeout(timeout); }
  },
  methods: {
    /* exposed page functions ------------------------------------ */
    debounceGetFilteredFields: function () {
      if (timeout) { clearTimeout(timeout); }
      // debounce the input so it only filters after keyups cease for 400ms
      timeout = setTimeout(() => {
        timeout = null;
        this.getFilteredFields();
      }, 400);
    },
    /* the fields that match the search, in the chosen order */
    getFilteredFields: function () {
      const { sortField, desc } = this.fieldQuery;
      const direction = desc ? -1 : 1;
      this.filteredFields = searchFields(this.searchFields, this.fields).sort((a, b) => {
        return direction * String(a[sortField] ?? '').localeCompare(String(b[sortField] ?? ''));
      });
    },
    toggleDBFields: function () {
      this.showDBFields = !this.showDBFields;
    },
    sortFields: function (field) {
      // the same column again reverses it
      this.fieldQuery.desc = this.fieldQuery.sortField === field ? !this.fieldQuery.desc : false;
      this.fieldQuery.sortField = field;
      this.getFilteredFields();
    },
    fieldOperator: function (field) {
      return operators[field.type];
    },
    fieldType: function (field) {
      if (!operators[field.type]) { return; }
      return this.text.types[field.type];
    },
    /* A field expression or db field in the pieces a narrow column may break
     * it between, each ending with its . or _ (http.request. / authorization) */
    breakable: function (str) {
      return String(str ?? '').match(/[^._]+[._]*|[._]+/g) || [];
    },
    /* helper functions ------------------------------------------ */
    // copies, so the store's fields stay as they are
    fixFields: function (fields) {
      return fields.map((item) => {
        let dbField = item.dbField;
        if (item.regex || dbField === 'ipall') {
          dbField = '';
        } else if (item.rawField) {
          dbField = dbField + ', ' + item.rawField;
        }
        return { ...item, dbField };
      });
    }
  }
};
</script>
