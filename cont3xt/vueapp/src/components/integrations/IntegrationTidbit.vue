<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <span
    style="display: contents"
    class="cursor-help d-flex flex-row align-center overflow-hidden">

    <id-tooltip :target="id">
      <span class="text-primary">{{ tidbit.integration }}</span><span v-if="tidbit.tooltip">: {{ tidbit.tooltip }}</span>
    </id-tooltip>

    <label
      v-if="labeled"
      :for="id"
      class="text-warning ma-0">
      {{ tidbit.label }}
    </label>

    <template v-if="tidbit.display === 'badge'">
      <c3-badge
        variant="light"
        class="mw-100 overflow-hidden me-1 mb-1"
        style="font-size:100%"
        :id="id">
        {{ tidbit.displayValue || tidbit.value }}
      </c3-badge>
    </template>

    <template v-else-if="tidbit.display === 'cont3xtField'">
      <cont3xt-field
        class="me-1 align-self-center"
        :id="id"
        :value="tidbit.value"
        :display="tidbit.displayValue" />
    </template>

    <template v-else-if="tidbit.display === 'cont3xtCopyLink'">
      <cont3xt-field
        class="me-1 align-self-center"
        :id="id"
        :options="{ copy: $t('cont3xt.card.copyLink') }"
        :value="tidbit.value"
        :display="tidbit.displayValue" />
    </template>

    <template v-else-if="groupColorNames.includes(tidbit.display)">
      <c3-badge
        :id="id"
        variant="light"
        style="font-size:100%"
        class="d-inline-flex flex-wrap group-container mw-100 overflow-auto text-wrap mb-1"
        :class="groupClassMap(tidbit.display)">
        <c3-badge
          v-for="(element, index) in (tidbit.displayValue || tidbit.value)"
          v-tooltip:close-on-content-click="element"
          :key="index"
          class="group-member"
          variant="light">
          {{ element }}
        </c3-badge>
      </c3-badge>
    </template>

    <template v-else>
      {{ $t('cont3xt.card.noDisplay', { display: tidbit.display, value: tidbit.value }) }}
    </template>

  </span>
</template>

<script>
import Cont3xtField from '@/utils/Field.vue';
import IdTooltip from '@/utils/IdTooltip.vue';

export default {
  name: 'IntegrationTidbit',
  components: {
    Cont3xtField,
    IdTooltip
  },
  props: {
    tidbit: {
      type: Object,
      required: true
    },
    id: {
      type: String,
      required: true
    }
  },
  data () {
    return {
      groupColorNames: ['dangerGroup', 'warningGroup', 'successGroup', 'primaryGroup', 'secondaryGroup', 'infoGroup']
    };
  },
  computed: {
    labeled () {
      return this.tidbit.label?.length;
    }
  },
  methods: {
    groupClassMap (display) {
      return {
        'bg-error': display === 'dangerGroup',
        'bg-warning': display === 'warningGroup',
        'bg-success': display === 'successGroup',
        'bg-primary': display === 'primaryGroup',
        'bg-secondary': display === 'secondaryGroup',
        'bg-info': display === 'infoGroup'
      };
    }
  }
};
</script>

<style scoped>
.group-container {
  padding: 2px 2px 0 0;
}

.group-member {
  margin: 0 0 2px 2px;
  overflow: hidden;
  text-overflow: ellipsis;
}
</style>
