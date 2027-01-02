<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <div class="periodic-queries-content">
    <!-- create new periodic query -->
    <div class="mb-3">
      <transition name="slide">
        <v-card
          v-if="createOpened"
          variant="outlined">
          <form
            class="pa-3"
            @submit.prevent="createWatch">
            <!-- what this watch checks -->
            <div
              v-if="canCron && canHunt"
              class="d-flex align-center flex-wrap ga-3 mb-3">
              <v-btn-toggle
                v-model="newWatchKind"
                mandatory
                divided
                variant="outlined"
                density="compact"
                color="primary">
                <v-btn value="query">
                  <v-icon
                    :icon="KIND_ICONS.query"
                    start />
                  {{ $t('hunts.kindFields') }}
                </v-btn>
                <v-btn value="hunt">
                  <v-icon
                    :icon="KIND_ICONS.recurring"
                    start />
                  {{ $t('hunts.kindPackets') }}
                </v-btn>
              </v-btn-toggle>
              <v-icon
                id="newWatchKindInfo"
                icon="mdi-information-outline"
                class="text-muted cursor-help"
                :aria-label="newWatchKind === 'query' ? $t('hunts.kindFieldsExplain') : $t('hunts.kindPacketsExplain')" />
              <v-tooltip
                activator="#newWatchKindInfo"
                location="bottom"
                max-width="400">
                {{ newWatchKind === 'query' ? $t('hunts.kindFieldsExplain') : $t('hunts.kindPacketsExplain') }}
              </v-tooltip>
            </div> <!-- /what this watch checks -->
            <v-row>
              <v-col
                cols="12"
                md="4">
                <div class="arkime-input-group arkime-input-group--fluid">
                  <span
                    id="newCronQueryName"
                    class="arkime-input-label cursor-help">
                    {{ newWatchKind === 'query' ? $t('settings.cron.queryName') : $t('hunts.jobName') }}<sup>*</sup>
                  </span>
                  <input
                    type="text"
                    class="arkime-input-control"
                    maxlength="20"
                    :value="newCronQueryName"
                    @input="newCronQueryName = $event.target.value"
                    :placeholder="newWatchKind === 'query' ? $t('settings.cron.queryNamePlaceholder') : $t('hunts.jobNamePlaceholder')">
                </div>
              </v-col>
              <v-col
                v-if="newWatchKind === 'query'"
                cols="12"
                md="4">
                <div class="arkime-input-group arkime-input-group--fluid">
                  <span
                    id="newCronQueryAction"
                    class="arkime-input-label cursor-help">
                    {{ $t('settings.cron.queryAction') }}<sup>*</sup>
                    <v-tooltip activator="#newCronQueryAction">
                      {{ $t('settings.cron.queryActionTip') }}
                    </v-tooltip>
                  </span>
                  <select
                    class="arkime-input-control"
                    :value="newCronQueryAction"
                    @input="newCronQueryAction = $event.target.value">
                    <option value="tag">
                      {{ $t('settings.cron.queryAction-tag') }}
                    </option>
                    <option
                      v-for="(cluster, key) in clusters"
                      :key="key"
                      :value="`forward:${key}`">
                      {{ $t('settings.cron.queryAction-forward', { cluster: cluster.name }) }}
                    </option>
                  </select>
                </div>
              </v-col>
              <v-col
                v-if="newWatchKind === 'query'"
                cols="12"
                md="4">
                <div class="arkime-input-group arkime-input-group--fluid">
                  <span
                    id="newCronQueryTags"
                    class="arkime-input-label cursor-help">
                    {{ $t('settings.cron.tags') }}<sup v-if="!newCronQueryDetection?.enabled">*</sup>
                    <v-tooltip activator="#newCronQueryTags">
                      {{ $t('settings.cron.tagsTip') }}
                    </v-tooltip>
                  </span>
                  <input
                    type="text"
                    class="arkime-input-control"
                    :value="newCronQueryTags"
                    @input="newCronQueryTags = $event.target.value"
                    :placeholder="$t('settings.cron.tagsPlaceholder')">
                </div>
              </v-col>
              <template v-if="newWatchKind === 'hunt'">
                <v-col
                  cols="12"
                  md="4">
                  <div class="arkime-input-group arkime-input-group--fluid">
                    <span class="arkime-input-label">
                      {{ $t('hunts.jobInterval') }}
                    </span>
                    <input
                      type="number"
                      min="1"
                      max="1440"
                      class="arkime-input-control"
                      v-model.number="newHuntInterval">
                  </div>
                </v-col>
                <v-col
                  cols="12"
                  md="4">
                  <div class="arkime-input-group arkime-input-group--fluid">
                    <span class="arkime-input-label">
                      {{ $t('hunts.jobSize') }}
                    </span>
                    <select
                      class="arkime-input-control"
                      v-model.number="newHuntSize">
                      <option
                        v-for="size in [50, 500, 5000, 10000]"
                        :key="size"
                        :value="size">
                        {{ size }}
                      </option>
                    </select>
                  </div>
                </v-col>
              </template>
            </v-row>
            <v-row>
              <v-col class="flex-grow-1">
                <div class="arkime-input-group arkime-input-group--fluid">
                  <span
                    id="newCronQueryExpression"
                    class="arkime-input-label cursor-help">
                    {{ $t('settings.cron.searchExpression') }}<sup>*</sup>
                    <v-tooltip activator="#newCronQueryExpression">
                      {{ $t('settings.cron.searchExpressionTip') }}
                    </v-tooltip>
                  </span>
                  <ExpressionAutocompleteInput
                    :model-value="newCronQueryExpression"
                    @update:model-value="newCronQueryExpression = $event"
                    :placeholder="newWatchKind === 'query' ? $t('settings.cron.searchExpressionPlaceholder') : $t('hunts.watchExpressionPlaceholder')" />
                  <v-btn
                    variant="text"
                    size="small"
                    density="comfortable"
                    icon
                    class="arkime-input-append-btn"
                    :aria-label="$t('search.bigTypeaheadBtnTip')"
                    @click="openBigExpression('new')">
                    <v-icon icon="mdi-arrow-expand" />
                    <v-tooltip activator="parent">
                      {{ $t('search.bigTypeaheadBtnTip') }}
                    </v-tooltip>
                  </v-btn>
                </div>
              </v-col>
              <v-col cols="auto">
                <RangePicker
                  v-model="newWatchStart"
                  start-only />
              </v-col>
            </v-row>
            <!-- packet search, for a recurring hunt -->
            <v-row
              v-if="newWatchKind === 'hunt'"
              class="align-center">
              <v-col
                cols="12"
                md="6">
                <div class="arkime-input-group arkime-input-group--fluid">
                  <span
                    id="newHuntSearch"
                    class="arkime-input-label cursor-help">
                    {{ $t('hunts.jobSearch') }}<sup>*</sup>
                    <v-tooltip activator="#newHuntSearch">
                      {{ $t('hunts.jobSearchTip') }}
                    </v-tooltip>
                  </span>
                  <input
                    type="text"
                    class="arkime-input-control"
                    v-model="newHuntSearch"
                    :placeholder="$t('hunts.jobSearchPlaceholder')">
                </div>
              </v-col>
              <v-col
                cols="12"
                md="6">
                <v-btn-toggle
                  class="d-inline-flex"
                  density="compact"
                  divided
                  variant="outlined"
                  color="secondary"
                  v-model="newHuntSearchType"
                  mandatory>
                  <v-btn
                    v-for="t in ['ascii', 'asciicase', 'hex', 'regex', 'hexregex']"
                    :key="t"
                    :value="t">
                    {{ $t(`hunts.searchType-${t}`) }}
                  </v-btn>
                </v-btn-toggle>
              </v-col>
              <v-col
                cols="12"
                md="6"
                class="d-flex ga-4">
                <v-checkbox
                  v-model="newHuntSrc"
                  :label="$t('hunts.jobSrc')"
                  density="compact"
                  hide-details
                  color="primary" />
                <v-checkbox
                  v-model="newHuntDst"
                  :label="$t('hunts.jobDst')"
                  density="compact"
                  hide-details
                  color="primary" />
              </v-col>
              <v-col
                cols="12"
                md="6">
                <v-radio-group
                  v-model="newHuntType"
                  inline
                  density="compact"
                  hide-details>
                  <v-radio
                    :label="$t('hunts.jobType-raw')"
                    value="raw"
                    color="primary" />
                  <v-radio
                    :label="$t('hunts.jobType-reassembled')"
                    value="reassembled"
                    color="primary" />
                </v-radio-group>
              </v-col>
            </v-row> <!-- /packet search -->
            <v-row>
              <v-col
                cols="12"
                md="6">
                <NotifierDropdown
                  :notifiers="notifiers"
                  :selected-notifiers="newCronQueryNotifier"
                  @selected-notifiers-updated="newCronQueryNotifier = $event"
                  :display-text="newCronQueryNotifier.length > 0 ? $t('common.notifierCount', newCronQueryNotifier.length) : $t('settings.cron.selectNotifier')" />
              </v-col>
            </v-row>
            <v-row>
              <v-col cols="12">
                <div class="arkime-input-group arkime-input-group--fluid">
                  <span
                    id="newCronQueryDescription"
                    class="arkime-input-label cursor-help">
                    {{ $t('settings.cron.queryDescription') }}
                    <v-tooltip activator="#newCronQueryDescription">
                      {{ $t('settings.cron.queryDescriptionTip') }}
                    </v-tooltip>
                  </span>
                  <input
                    type="text"
                    class="arkime-input-control"
                    :value="newCronQueryDescription"
                    @input="newCronQueryDescription = $event.target.value"
                    :placeholder="newWatchKind === 'query' ? $t('settings.cron.queryDescriptionPlaceholder') : $t('hunts.jobDescriptionPlaceholder')">
                </div>
              </v-col>
            </v-row>
            <RaiseDetectionSettings
              class="mb-3"
              :kind="newWatchKind"
              id-prefix="newCron"
              :name-placeholder="newCronQueryName"
              v-model="newCronQueryDetection" />
            <div class="d-flex">
              <div class="me-3 flex-grow-1 no-wrap">
                <RoleDropdown
                  size="large"
                  :roles="roles"
                  class="d-inline"
                  :display-text="$t('common.rolesCanView')"
                  :selected-roles="newCronQueryRoles"
                  @selected-roles-updated="updateNewCronQueryRoles" />
                <RoleDropdown
                  v-if="newWatchKind === 'query'"
                  size="large"
                  :roles="roles"
                  class="d-inline ms-1"
                  :display-text="$t('common.rolesCanEdit')"
                  :tooltip="$t('settings.cron.editRolesTip')"
                  :selected-roles="newCronQueryEditRoles"
                  @selected-roles-updated="updateNewCronQueryEditRoles" />
              </div>
              <div class="arkime-input-group arkime-input-group--fluid flex-grow-1">
                <span
                  id="newCronQueryUsers"
                  class="arkime-input-label cursor-help">
                  {{ $t('common.shareWithUsers') }}
                  <v-tooltip activator="#newCronQueryUsers">
                    {{ $t('settings.cron.shareWithUsersTip') }}
                  </v-tooltip>
                </span>
                <input
                  type="text"
                  class="arkime-input-control"
                  :value="newCronQueryUsers"
                  @input="newCronQueryUsers = $event.target.value"
                  :placeholder="$t('settings.cron.shareWithUsersPlaceholder')">
              </div>
            </div>
            <!-- create error -->
            <v-alert
              v-if="cronQueryFormError"
              type="error"
              variant="tonal"
              density="compact"
              class="mt-2 mb-0">
              <v-icon
                icon="mdi-alert"
                class="me-1" />
              {{ cronQueryFormError }}
            </v-alert> <!-- /create error -->
            <div class="d-flex justify-end mt-3">
              <!-- cancel create query button -->
              <v-btn
                color="warning"
                variant="flat"
                size="small"
                density="comfortable"
                class="me-1"
                :title="$t('common.cancel')"
                @click="closeCreateForm">
                <v-icon
                  icon="mdi-cancel"
                  class="me-1" />
                {{ $t('common.cancel') }}
              </v-btn> <!-- /cancel create query button -->
              <!-- create query button -->
              <v-btn
                type="submit"
                color="success"
                variant="flat"
                size="small"
                density="comfortable"
                :disabled="cronLoading">
                <template v-if="!cronLoading">
                  <v-icon
                    icon="mdi-plus-circle"
                    class="me-1" />
                  {{ $t('common.create') }}
                </template>
                <template v-else>
                  <v-icon
                    icon="mdi-loading"
                    class="mdi-spin me-1" />
                  {{ $t('common.creating') }}
                </template>
              </v-btn> <!-- /create query button -->
            </div>
          </form>
        </v-card>
      </transition>
    </div> <!-- /create new periodic query -->

    <!-- query list error -->
    <v-alert
      v-if="cronQueryListError"
      type="error"
      variant="tonal"
      density="compact">
      <v-icon
        icon="mdi-alert"
        class="me-2" />
      {{ cronQueryListError }}
    </v-alert> <!-- /query list error -->

    <h4>
      <v-icon
        :icon="KIND_ICONS.watch"
        class="me-2" />
      {{ $t('hunts.watchesTitle') }}
    </h4>
    <v-row class="g-1 justify-start">
      <v-col
        cols="auto"
        class="list-search-col">
        <!-- search periodic queries -->
        <div class="arkime-input-group arkime-input-group--fluid">
          <span class="arkime-input-label arkime-input-label-fw">
            <v-icon icon="mdi-magnify" />
          </span>
          <input
            type="text"
            v-model="searchTerm"
            :placeholder="$t('hunts.watchSearchPlaceholder')"
            class="arkime-input-control">
          <v-btn
            v-if="searchTerm"
            variant="text"
            size="x-small"
            density="comfortable"
            icon
            class="arkime-input-append-btn"
            @click="searchTerm = ''">
            <v-icon icon="mdi-close" />
          </v-btn>
        </div> <!-- /search periodic queries -->
      </v-col>
      <v-col
        cols="auto"
        v-if="canCron && user.roles.includes('arkimeAdmin')">
        <!-- see all periodic queries -->
        <v-btn
          id="seeAllPeriodicQueries"
          variant="outlined"
          size="small"
          :active="seeAll"
          @click="updateSeeAll(!seeAll)">
          {{ $t(seeAll ? 'settings.cron.allPeriodicQueries' : 'settings.cron.myPeriodicQueries') }}
          <v-tooltip activator="#seeAllPeriodicQueries">
            {{ $t(seeAll ? 'settings.cron.allPeriodicQueriesTip' : 'settings.cron.myPeriodicQueriesTip') }}
          </v-tooltip>
        </v-btn> <!-- /see all periodic queries -->
      </v-col>
      <v-col
        cols="auto"
        v-if="canCron && canHunt">
        <!-- show one kind of watch -->
        <v-btn-toggle
          v-model="kindFilter"
          mandatory
          divided
          variant="outlined"
          density="compact"
          color="secondary">
          <v-btn
            value="all"
            size="small">
            {{ $t('common.all') }}
          </v-btn>
          <v-btn
            value="query"
            size="small">
            <v-icon
              :icon="KIND_ICONS.query"
              start />
            {{ $t('hunts.kindFields') }}
          </v-btn>
          <v-btn
            value="hunt"
            size="small">
            <v-icon
              :icon="KIND_ICONS.recurring"
              start />
            {{ $t('hunts.kindPackets') }}
          </v-btn>
        </v-btn-toggle> <!-- /show one kind of watch -->
      </v-col>
    </v-row>

    <!-- cron queries -->
    <table class="arkime-table">
      <thead>
        <tr>
          <th width="40px">
&nbsp;
          </th>
          <th
            class="cursor-pointer no-wrap"
            @click="columnClick('kind')">
            {{ $t('hunts.kindColumn') }}
            <v-icon
              icon="mdi-chevron-up"
              v-show="sortField === 'kind' && !desc" />
            <v-icon
              icon="mdi-chevron-down"
              v-show="sortField === 'kind' && desc" />
          </th>
          <th
            class="cursor-pointer"
            @click="columnClick('enabled')">
            {{ $t('hunts.jobStatus') }}
            <v-icon
              icon="mdi-chevron-up"
              v-show="sortField === 'enabled' && !desc" />
            <v-icon
              icon="mdi-chevron-down"
              v-show="sortField === 'enabled' && desc" />
          </th>
          <th
            class="cursor-pointer"
            @click="columnClick('count')">
            {{ $t('settings.cron.matches') }}
            <v-icon
              icon="mdi-chevron-up"
              v-show="sortField === 'count' && !desc" />
            <v-icon
              icon="mdi-chevron-down"
              v-show="sortField === 'count' && desc" />
          </th>
          <th
            class="cursor-pointer"
            @click="columnClick('name')">
            {{ $t('hunts.jobName') }}
            <v-icon
              icon="mdi-chevron-up"
              v-show="sortField === 'name' && !desc" />
            <v-icon
              icon="mdi-chevron-down"
              v-show="sortField === 'name' && desc" />
          </th>
          <th
            class="cursor-pointer no-wrap"
            @click="columnClick('creator')">
            {{ $t('hunts.jobUser') }}
            <v-icon
              icon="mdi-chevron-up"
              v-show="sortField === 'creator' && !desc" />
            <v-icon
              icon="mdi-chevron-down"
              v-show="sortField === 'creator' && desc" />
          </th>
          <th>
            {{ $t('settings.cron.searchExpression') }}
          </th>
          <th>
            {{ $t('hunts.jobSearch') }}
          </th>
          <th>
            {{ $t('settings.cron.tags') }}
          </th>
          <th
            class="cursor-pointer"
            @click="columnClick('created')">
            {{ $t('common.created') }}
            <v-icon
              icon="mdi-chevron-up"
              v-show="sortField === 'created' && !desc" />
            <v-icon
              icon="mdi-chevron-down"
              v-show="sortField === 'created' && desc" />
          </th>
          <th
            class="cursor-pointer"
            @click="columnClick('lastRun')">
            {{ $t('settings.cron.lastRun') }}
            <v-icon
              icon="mdi-chevron-up"
              v-show="sortField === 'lastRun' && !desc" />
            <v-icon
              icon="mdi-chevron-down"
              v-show="sortField === 'lastRun' && desc" />
          </th>
          <th width="200px">
&nbsp;
          </th>
        </tr>
      </thead>
      <transition-group
        name="list"
        tag="tbody">
        <template
          v-for="w in displayedWatches"
          :key="w.key">
          <template v-if="w.kind === 'query'">
            <tr
              :key="`${w.key}-row`"
              class="align-middle">
              <td>
                <toggle-btn
                  :opened="!!expanded[w.key]"
                  @toggle="toggleWatch(w)" />
              </td>
              <td class="no-wrap">
                <v-chip
                  size="x-small"
                  variant="tonal">
                  <v-icon
                    :icon="KIND_ICONS.query"
                    start />
                  {{ $t('hunts.kindFields') }}
                </v-chip>
              </td>
              <td class="no-wrap">
                <v-icon
                  :id="`cronStatus-${w.item.key}`"
                  :icon="w.item.enabled ? 'mdi-play-circle' : 'mdi-pause'"
                  class="cursor-help" />
                <v-tooltip :activator="`[id='cronStatus-${w.item.key}']`">
                  {{ w.item.enabled ? $t('settings.cron.enabled') : $t('settings.cron.disabled') }}
                </v-tooltip>
                <v-chip
                  v-if="w.item.changed"
                  size="x-small"
                  variant="flat"
                  color="warning"
                  class="ms-1">
                  <v-icon icon="mdi-pencil" />
                </v-chip>
              </td>
              <td>
                {{ commaString(w.item.count) }}
              </td>
              <td class="word-break">
                {{ w.item.name }}
                <v-chip
                  v-if="w.item.detection?.enabled"
                  size="x-small"
                  variant="outlined"
                  color="error"
                  class="ms-1"
                  :to="detectionsLink('query', w.item.key)"
                  :title="$t('hunts.detectionsChipTip')">
                  <v-icon
                    :icon="KIND_ICONS.detection"
                    start />
                  {{ $t('detections.title') }}
                </v-chip>
              </td>
              <td>
                {{ w.item.creator }}
              </td>
              <td class="word-break">
                {{ w.item.query }}
              </td>
              <td class="text-muted-more">
                &mdash;
              </td>
              <td class="word-break">
                {{ w.item.tags }}
              </td>
              <td class="no-wrap">
                <span v-if="w.item.created">
                  {{ timezoneDateString(w.item.created * 1000, user.settings.timezone, false) }}
                </span>
              </td>
              <td class="no-wrap">
                <span v-if="w.item.lastRun">
                  {{ timezoneDateString(w.item.lastRun * 1000, user.settings.timezone, false) }}
                </span>
              </td>
              <td class="no-wrap text-end">
                <template v-if="canEditCronQuery(w.item)">
                  <v-btn
                    :id="`delete-${w.item.key}`"
                    @click="deleteCronQuery(w.item)"
                    :aria-label="$t('settings.cron.deleteTip')"
                    icon
                    color="error"
                    variant="flat"
                    size="small"
                    density="comfortable"
                    class="ms-1">
                    <v-icon icon="mdi-trash-can-outline" />
                    <v-tooltip :activator="`[id='delete-${w.item.key}']`">
                      {{ $t('settings.cron.deleteTip') }}
                    </v-tooltip>
                  </v-btn>
                </template>
                <v-btn
                  v-if="canTransfer(w.item)"
                  :id="`transfer-${w.item.key}`"
                  @click="openTransferQuery(w.item)"
                  :aria-label="$t('settings.cron.transferTip')"
                  icon
                  color="info"
                  variant="flat"
                  size="small"
                  density="comfortable"
                  class="ms-1">
                  <v-icon icon="mdi-share" />
                  <v-tooltip :activator="`[id='transfer-${w.item.key}']`">
                    {{ $t('settings.cron.transferTip') }}
                  </v-tooltip>
                </v-btn>
                <v-btn
                  :id="`openMatches-${w.item.key}`"
                  @click="openCronSessions(w.item)"
                  :aria-label="$t('settings.cron.openMatches')"
                  icon
                  variant="flat"
                  size="small"
                  density="comfortable"
                  :style="primaryBtnStyle"
                  class="ms-1">
                  <v-icon icon="mdi-folder-open" />
                  <v-tooltip :activator="`[id='openMatches-${w.item.key}']`">
                    {{ $t('settings.cron.openMatchesTip') }}
                  </v-tooltip>
                </v-btn>
                <template v-if="canEditCronQuery(w.item)">
                  <v-btn
                    v-if="w.item.enabled"
                    :id="`disable-${w.item.key}`"
                    @click="toggleCronQueryEnabled(w.item)"
                    :aria-label="$t('settings.cron.disableTip')"
                    icon
                    color="warning"
                    variant="flat"
                    size="small"
                    density="comfortable"
                    class="ms-1">
                    <v-icon icon="mdi-pause" />
                    <v-tooltip :activator="`[id='disable-${w.item.key}']`">
                      {{ $t('settings.cron.disableTip') }}
                    </v-tooltip>
                  </v-btn>
                  <v-btn
                    v-else
                    :id="`enable-${w.item.key}`"
                    @click="toggleCronQueryEnabled(w.item)"
                    :aria-label="$t('settings.cron.enableTip')"
                    icon
                    variant="flat"
                    size="small"
                    density="comfortable"
                    :style="secondaryBtnStyle"
                    class="ms-1">
                    <v-icon icon="mdi-play" />
                    <v-tooltip :activator="`[id='enable-${w.item.key}']`">
                      {{ $t('settings.cron.enableTip') }}
                    </v-tooltip>
                  </v-btn>
                </template>
              </td>
            </tr>
            <!-- periodic query detail -->
            <tr
              :key="`${w.key}-detail`"
              v-if="expanded[w.key]">
              <td colspan="12">
                <form
                  class="cron-detail"
                  @keyup.esc="getCronQueries"
                  @submit.prevent="updateCronQuery(w.item)">
                  <v-row>
                    <v-col
                      cols="12"
                      md="6">
                      <div class="arkime-input-group arkime-input-group--fluid mb-2">
                        <span class="arkime-input-label">
                          {{ $t('settings.cron.queryName') }}<sup>*</sup>
                        </span>
                        <input
                          type="text"
                          class="arkime-input-control"
                          maxlength="20"
                          :value="w.item.name"
                          @input="w.item.name = $event.target.value; cronQueryChanged(w.item)"
                          :disabled="!canEditCronQuery(w.item)">
                      </div>
                      <div class="arkime-input-group arkime-input-group--fluid mb-2">
                        <span
                          :id="`queryAction-${w.item.key}`"
                          class="arkime-input-label cursor-help">
                          {{ $t('settings.cron.queryAction') }}<sup>*</sup>
                          <v-tooltip :activator="`[id='queryAction-${w.item.key}']`">
                            {{ $t('settings.cron.queryActionTip') }}
                          </v-tooltip>
                        </span>
                        <select
                          class="arkime-input-control"
                          :value="w.item.action"
                          @input="w.item.action = $event.target.value; cronQueryChanged(w.item)"
                          :disabled="!canEditCronQuery(w.item)">
                          <option value="tag">
                            {{ $t('settings.cron.queryAction-tag') }}
                          </option>
                          <option
                            v-for="(cluster, key) in clusters"
                            :key="key"
                            :value="`forward:${key}`">
                            {{ $t('settings.cron.queryAction-forward', { cluster: cluster.name }) }}
                          </option>
                        </select>
                      </div>
                      <div class="arkime-input-group arkime-input-group--fluid mb-2">
                        <span
                          class="arkime-input-label cursor-help"
                          :id="`queryTags-${w.item.key}`">
                          {{ $t('settings.cron.tags') }}<sup v-if="!w.item.detection?.enabled">*</sup>
                          <v-tooltip :activator="`[id='queryTags-${w.item.key}']`">
                            {{ $t('settings.cron.tagsTip') }}
                          </v-tooltip>
                        </span>
                        <input
                          type="text"
                          class="arkime-input-control"
                          :value="w.item.tags"
                          @input="w.item.tags = $event.target.value; cronQueryChanged(w.item)"
                          :disabled="!canEditCronQuery(w.item)">
                      </div>
                      <div class="arkime-input-group arkime-input-group--fluid mb-2">
                        <span
                          class="arkime-input-label cursor-help"
                          :id="`queryExpression-${w.item.key}`">
                          {{ $t('settings.cron.searchExpression') }}<sup>*</sup>
                          <v-tooltip :activator="`[id='queryExpression-${w.item.key}']`">
                            {{ $t('settings.cron.searchExpressionTip') }}
                          </v-tooltip>
                        </span>
                        <ExpressionAutocompleteInput
                          :model-value="w.item.query"
                          @update:model-value="w.item.query = $event; cronQueryChanged(w.item)"
                          :disabled="!canEditCronQuery(w.item)" />
                        <v-btn
                          v-if="canEditCronQuery(w.item)"
                          variant="text"
                          size="small"
                          density="comfortable"
                          icon
                          class="arkime-input-append-btn"
                          :aria-label="$t('search.bigTypeaheadBtnTip')"
                          @click="openBigExpression(w.item)">
                          <v-icon icon="mdi-arrow-expand" />
                          <v-tooltip activator="parent">
                            {{ $t('search.bigTypeaheadBtnTip') }}
                          </v-tooltip>
                        </v-btn>
                      </div>
                      <div class="arkime-input-group arkime-input-group--fluid mb-2">
                        <span
                          :id="`queryDescription-${w.item.key}`"
                          class="arkime-input-label cursor-help">
                          {{ $t('settings.cron.queryDescription') }}
                          <v-tooltip :activator="`[id='queryDescription-${w.item.key}']`">
                            {{ $t('settings.cron.queryDescriptionTip') }}
                          </v-tooltip>
                        </span>
                        <textarea
                          class="arkime-input-control"
                          :value="w.item.description"
                          @input="w.item.description = $event.target.value; cronQueryChanged(w.item)"
                          :disabled="!canEditCronQuery(w.item)" />
                      </div>
                    </v-col>
                    <v-col
                      cols="12"
                      md="6">
                      <RaiseDetectionSettings
                        class="mb-2"
                        kind="query"
                        :id-prefix="`cron-${w.item.key}`"
                        :name-placeholder="w.item.name"
                        :disabled="!canEditCronQuery(w.item)"
                        :model-value="w.item.detection"
                        @update:model-value="w.item.detection = $event; cronQueryChanged(w.item)" />
                      <template v-if="canEditCronQuery(w.item)">
                        <div class="arkime-input-group arkime-input-group--fluid mb-2">
                          <span
                            class="arkime-input-label cursor-help"
                            :id="`queryUsers-${w.item.key}`">
                            {{ $t('common.shareWithUsers') }}
                            <v-tooltip :activator="`[id='queryUsers-${w.item.key}']`">
                              {{ $t('settings.cron.shareWithUsersTip') }}
                            </v-tooltip>
                          </span>
                          <input
                            type="text"
                            class="arkime-input-control"
                            :value="w.item.users"
                            @input="w.item.users = $event.target.value; cronQueryChanged(w.item)">
                        </div>
                        <div class="mb-2 no-wrap">
                          <NotifierDropdown
                            class="d-inline"
                            :notifiers="notifiers"
                            :selected-notifiers="w.item.notifier || []"
                            @selected-notifiers-updated="w.item.notifier = $event; cronQueryChanged(w.item)"
                            :display-text="w.item.notifier?.length > 0 ? $t('common.notifierCount', w.item.notifier.length) : $t('settings.cron.selectNotifier')" />
                          <RoleDropdown
                            size="large"
                            :roles="roles"
                            :id="w.item.key"
                            class="d-inline ms-1"
                            :selected-roles="w.item.roles"
                            @selected-roles-updated="updateCronQueryRoles"
                            :display-text="w.item.roles && w.item.roles.length ? undefined : $t('common.rolesCanView')" />
                          <RoleDropdown
                            size="large"
                            :roles="roles"
                            :id="w.item.key"
                            class="d-inline ms-1"
                            :selected-roles="w.item.editRoles"
                            @selected-roles-updated="updateCronQueryEditRoles"
                            :tooltip="$t('settings.cron.editRolesTip')"
                            :display-text="w.item.editRoles && w.item.editRoles.length ? undefined : $t('common.rolesCanEdit')" />
                        </div>
                      </template>
                      <div class="cron-info">
                        <div class="cron-info-row">
                          <v-icon
                            icon="mdi-eye"
                            class="cron-info-icon" />
                          <span>
                            {{ $t('settings.cron.matches') }}:
                            <strong>{{ commaString(w.item.count) }}</strong>
                          </span>
                        </div>
                        <div
                          v-if="w.item.lastRun"
                          class="cron-info-row">
                          <v-icon
                            icon="mdi-magnify-plus"
                            class="cron-info-icon" />
                          <span>
                            {{ $t('settings.cron.lastMatches') }}:
                            <strong>{{ commaString(w.item.lastCount || 0) }}</strong>
                          </span>
                        </div>
                        <div
                          v-if="w.item.creator"
                          class="cron-info-row">
                          <v-icon
                            icon="mdi-account"
                            class="cron-info-icon" />
                          <span>
                            {{ $t('settings.cron.createdBy') }}:
                            <strong>{{ w.item.creator }}</strong>
                          </span>
                        </div>
                        <div
                          v-if="w.item.created"
                          class="cron-info-row">
                          <v-icon
                            icon="mdi-clock-outline"
                            class="cron-info-icon" />
                          <span>
                            {{ $t('settings.cron.createdAt') }}:
                            <strong>{{ timezoneDateString(w.item.created * 1000, user.settings.timezone, false) }}</strong>
                          </span>
                        </div>
                        <div
                          v-if="w.item.lastRun"
                          class="cron-info-row">
                          <v-icon
                            icon="mdi-clock-outline"
                            class="cron-info-icon" />
                          <span>
                            {{ $t('settings.cron.lastRun') }}:
                            <strong>{{ timezoneDateString(w.item.lastRun * 1000, user.settings.timezone, false) }}</strong>
                          </span>
                        </div>
                        <div
                          v-if="w.item.lastToggled"
                          class="cron-info-row">
                          <v-icon
                            :icon="w.item.enabled ? 'mdi-play-circle' : 'mdi-pause'"
                            class="cron-info-icon" />
                          <span>
                            {{ w.item.enabled ? $t('settings.cron.enabledAt') : $t('settings.cron.disabledAt') }}:
                            <strong>{{ timezoneDateString(w.item.lastToggled * 1000, user.settings.timezone, false) }}</strong>
                            <template v-if="w.item.lastToggledBy">
                              ({{ $t('settings.cron.lastToggledBy') }}: <strong>{{ w.item.lastToggledBy }}</strong>)
                            </template>
                          </span>
                        </div>
                      </div>
                    </v-col>
                  </v-row>
                  <div
                    v-if="canEditCronQuery(w.item) && w.item.changed"
                    class="d-flex justify-end">
                    <v-btn
                      :id="`cancel-${w.item.key}`"
                      color="warning"
                      variant="flat"
                      size="small"
                      density="comfortable"
                      class="me-1"
                      @click="getCronQueries">
                      <v-icon
                        icon="mdi-cancel"
                        class="me-1" />
                      {{ $t('common.cancel') }}
                      <v-tooltip :activator="`[id='cancel-${w.item.key}']`">
                        {{ $t('settings.cron.cancelTip') }}
                      </v-tooltip>
                    </v-btn>
                    <v-btn
                      :id="`save-${w.item.key}`"
                      type="submit"
                      color="success"
                      variant="flat"
                      size="small"
                      density="comfortable">
                      <v-icon
                        icon="mdi-content-save"
                        class="me-1" />
                      {{ $t('common.save') }}
                      <v-tooltip :activator="`[id='save-${w.item.key}']`">
                        {{ $t('settings.cron.saveTip') }}
                      </v-tooltip>
                    </v-btn>
                  </div>
                </form>
              </td>
            </tr> <!-- /periodic query detail -->
          </template>
          <template v-else>
            <tr
              :key="`${w.key}-row`"
              class="align-middle">
              <td>
                <toggle-btn
                  v-if="canViewHunt(w.item)"
                  :opened="!!expanded[w.key]"
                  @toggle="toggleWatch(w)" />
              </td>
              <td class="no-wrap">
                <v-chip
                  size="x-small"
                  variant="tonal"
                  color="primary">
                  <v-icon
                    :icon="KIND_ICONS.recurring"
                    start />
                  {{ $t('hunts.kindPackets') }}
                </v-chip>
              </td>
              <td class="no-wrap">
                <hunt-status
                  :id="w.item.id"
                  :status="w.item.status"
                  :queue-count="w.item.queueCount"
                  :hide-text="true" />
              </td>
              <td>
                {{ commaString(w.item.matchedSessions) }}
              </td>
              <td class="word-break">
                {{ w.item.name }}
                <v-chip
                  v-if="w.item.detection?.enabled && w.item.id"
                  size="x-small"
                  variant="outlined"
                  color="error"
                  class="ms-1"
                  :to="detectionsLink('hunt', w.item.id)"
                  :title="$t('hunts.detectionsChipTip')">
                  <v-icon
                    :icon="KIND_ICONS.detection"
                    start />
                  {{ $t('detections.title') }}
                </v-chip>
              </td>
              <td>
                {{ w.item.userId }}
              </td>
              <td class="word-break">
                {{ w.item.query?.expression }}
              </td>
              <td class="word-break">
                <span v-if="w.item.search">
                  {{ w.item.search }} ({{ w.item.searchType }})
                </span>
              </td>
              <td class="text-muted-more">
                &mdash;
              </td>
              <td class="no-wrap">
                <span v-if="w.item.created">
                  {{ timezoneDateString(w.item.created * 1000, user.settings.timezone, false) }}
                </span>
              </td>
              <td class="no-wrap">
                <span v-if="w.item.lastUpdated">
                  {{ timezoneDateString(w.item.lastUpdated * 1000, user.settings.timezone, false) }}
                </span>
              </td>
              <td class="no-wrap text-end">
                <template v-if="canEditHunt(w.item)">
                  <v-btn
                    :id="`huntDelete-${w.item.id}`"
                    @click="$emit('remove-job', w.item)"
                    :disabled="w.item.loading"
                    :aria-label="$t('hunts.removeHuntTip')"
                    icon
                    color="error"
                    variant="flat"
                    size="small"
                    density="comfortable"
                    class="ms-1">
                    <v-icon icon="mdi-trash-can-outline" />
                    <v-tooltip :activator="`[id='huntDelete-${w.item.id}']`">
                      {{ $t('hunts.removeHuntTip') }}
                    </v-tooltip>
                  </v-btn>
                  <v-btn
                    :id="`huntStop-${w.item.id}`"
                    @click="$emit('cancel-job', w.item)"
                    :disabled="w.item.loading"
                    :aria-label="$t('hunts.stopWatchingTip')"
                    icon
                    color="error"
                    variant="flat"
                    size="small"
                    density="comfortable"
                    class="ms-1">
                    <v-icon icon="mdi-stop" />
                    <v-tooltip :activator="`[id='huntStop-${w.item.id}']`">
                      {{ $t('hunts.stopWatchingTip') }}
                    </v-tooltip>
                  </v-btn>
                </template>
                <v-btn
                  v-if="canViewHunt(w.item)"
                  :id="`huntOpen-${w.item.id}`"
                  @click="$emit('open-sessions', w.item)"
                  :disabled="!w.item.matchedSessions"
                  :aria-label="$t('common.open')"
                  icon
                  variant="flat"
                  size="small"
                  density="comfortable"
                  :style="primaryBtnStyle"
                  class="ms-1">
                  <v-icon icon="mdi-folder-open" />
                  <v-tooltip :activator="`[id='huntOpen-${w.item.id}']`">
                    <span v-html="$t('hunts.openSessionsTipHtml')" />
                  </v-tooltip>
                </v-btn>
                <template v-if="canEditHunt(w.item)">
                  <v-btn
                    v-if="w.item.status === 'paused'"
                    :id="`huntPlay-${w.item.id}`"
                    @click="$emit('play-job', w.item)"
                    :disabled="w.item.loading"
                    :aria-label="$t('hunts.resumeTip')"
                    icon
                    variant="flat"
                    size="small"
                    density="comfortable"
                    :style="secondaryBtnStyle"
                    class="ms-1">
                    <v-icon icon="mdi-play" />
                    <v-tooltip :activator="`[id='huntPlay-${w.item.id}']`">
                      {{ $t('hunts.resumeTip') }}
                    </v-tooltip>
                  </v-btn>
                  <v-btn
                    v-else
                    :id="`huntPause-${w.item.id}`"
                    @click="$emit('pause-job', w.item)"
                    :disabled="w.item.loading"
                    :aria-label="$t('hunts.pauseTip')"
                    icon
                    color="warning"
                    variant="flat"
                    size="small"
                    density="comfortable"
                    class="ms-1">
                    <v-icon icon="mdi-pause" />
                    <v-tooltip :activator="`[id='huntPause-${w.item.id}']`">
                      {{ $t('hunts.pauseTip') }}
                    </v-tooltip>
                  </v-btn>
                </template>
              </td>
            </tr>
            <!-- recurring hunt detail -->
            <tr
              :key="`${w.key}-detail`"
              v-if="expanded[w.key]">
              <td colspan="12">
                <hunt-data
                  :job="w.item"
                  :user="user"
                  @remove-user="(...args) => $emit('remove-user', ...args)"
                  @add-users="(...args) => $emit('add-users', ...args)"
                  @update-hunt="(...args) => $emit('update-hunt', ...args)" />
              </td>
            </tr> <!-- /recurring hunt detail -->
          </template>
        </template>
      </transition-group>
    </table> <!-- /cron queries -->

    <!-- no results -->
    <div
      v-if="cronQueries && !displayedWatches.length"
      class="ms-1 me-1">
      <div class="mb-5 info-area horizontal-center">
        <div>
          <v-icon
            icon="mdi-folder-open"
            size="x-large"
            class="text-muted-more" />&nbsp;
          <span
            v-if="!searchTerm && kindFilter === 'all'"
            v-html="$t('hunts.noWatchesHtml')" />
          <span v-else>
            {{ $t('settings.cron.noMatch') }}
          </span>
        </div>
      </div>
    </div> <!-- /no results -->

    <transfer-resource
      :show-modal="showTransferModal"
      :message="$t('settings.cron.transferDisabledWarning')"
      @transfer-resource="submitTransferQuery" />

    <!-- shared expanded-expression modal -- bound to whichever expression
         input fired the expand button (either the new-cron form or a
         per-row edit form via bigExpressionTarget). -->
    <BigExpressionModal
      v-model="showBigExpression"
      v-model:expression="bigExpressionValue"
      :placeholder="$t('settings.cron.searchExpressionPlaceholder')" />
  </div>
</template>

<script>
// services
import SettingsService from './SettingsService.js';
import UserService from '@common/UserService.js';
// components
import RoleDropdown from '@common/RoleDropdown.vue';
import NotifierDropdown from '@common/NotifierDropdown.vue';
import TransferResource from '@common/TransferResource.vue';
import ExpressionAutocompleteInput from '../search/ExpressionAutocompleteInput.vue';
import RangePicker from '../hunt/RangePicker.vue';
import { rangeTimes, rangeCronStart } from '../hunt/range.js';
import BigExpressionModal from '../search/BigExpressionModal.vue';
import RaiseDetectionSettings from '../detections/RaiseDetectionSettings.vue';
import ToggleBtn from '@common/ToggleBtn.vue';
import HuntData from '../hunt/HuntData.vue';
import HuntStatus from '../hunt/HuntStatus.vue';
import HuntService from '../hunt/HuntService';
import { KIND_ICONS, detectionsLink } from '../hunt/kinds.js';
// utils
import { commaString, timezoneDateString } from '@common/vueFilters.js';
import { resolveMessage } from '@common/resolveI18nMessage';

export default {
  name: 'PeriodicQueries',
  emits: [
    'display-message', 'update:createOpened', 'hunt-created',
    // recurring hunt actions, handled by the Hunt page like its other hunts
    'pause-job', 'play-job', 'cancel-job', 'remove-job', 'open-sessions', 'update-hunt', 'add-users', 'remove-user'
  ],
  components: {
    RoleDropdown,
    NotifierDropdown,
    TransferResource,
    ExpressionAutocompleteInput,
    RangePicker,
    BigExpressionModal,
    RaiseDetectionSettings,
    ToggleBtn,
    HuntData,
    HuntStatus
  },
  props: {
    userId: {
      type: String,
      default: ''
    }, // the setting user id
    createOpened: {
      type: Boolean,
      default: false
    }, // whether the create form is open (toggled from the page toolbar)
    canCron: {
      type: Boolean,
      default: true
    }, // the user can have periodic queries
    canHunt: {
      type: Boolean,
      default: false
    }, // the user can have recurring hunts
    recurringHunts: {
      type: Array,
      default: () => []
    }, // the recurring hunts still watching, loaded by the Hunt page
    huntCluster: {
      type: String,
      default: undefined
    } // the cluster recurring hunts are created on
  },
  data () {
    return {
      cronLoading: false,
      cronQueries: undefined,
      cronQueryListError: '',
      cronQueryFormError: '',
      newCronQueryName: '',
      newCronQueryDescription: '',
      newCronQueryExpression: '',
      newCronQueryTags: '',
      newCronQueryNotifier: [],
      newWatchStart: { range: 'now' }, // where a new watch starts, it keeps going from there
      newCronQueryAction: 'tag',
      newCronQueryUsers: '',
      newCronQueryRoles: [],
      newCronQueryEditRoles: [],
      newCronQueryDetection: { enabled: false },
      // what a new watch checks: session fields (periodic query) or packet contents (recurring hunt)
      newWatchKind: this.canCron ? 'query' : 'hunt',
      newHuntSearch: '',
      newHuntSearchType: 'ascii',
      newHuntType: 'reassembled',
      newHuntSrc: true,
      newHuntDst: true,
      newHuntSize: 50,
      newHuntInterval: 5,
      kindFilter: 'all',
      KIND_ICONS,
      seeAll: false,
      searchTerm: '',
      sortField: 'created',
      desc: true,
      expanded: {}, // watch key -> detail row open
      transferQuery: undefined,
      showTransferModal: false,
      // Big-expression modal state: target is either the literal 'new'
      // (binds to newCronQueryExpression) or a query object (binds to
      // its .query field + fires cronQueryChanged on update).
      showBigExpression: false,
      bigExpressionTarget: null,
      // Arkime theme-color v-btn styles. Vuetify :color can't take CSS vars.
      primaryBtnStyle: {
        backgroundColor: 'rgb(var(--v-theme-primary))',
        color: 'rgb(var(--v-theme-button-fg))'
      },
      secondaryBtnStyle: {
        backgroundColor: 'rgb(var(--v-theme-secondary))',
        color: 'rgb(var(--v-theme-button-fg))'
      }
    };
  },
  computed: {
    user () {
      return this.$store.state.user;
    },
    roles () {
      return this.$store.state.roles;
    },
    notifiers () {
      return this.$store.state.notifiers;
    },
    clusters () {
      return this.$store.state.remoteclusters;
    },
    /* the queries filtered by the search term and sorted by the selected column */
    /* periodic queries and recurring hunts in one list, filtered and sorted */
    displayedWatches () {
      const list = [];
      if (this.kindFilter !== 'hunt') {
        for (const q of this.cronQueries || []) { list.push({ kind: 'query', key: `q-${q.key}`, item: q }); }
      }
      if (this.kindFilter !== 'query') {
        for (const h of this.recurringHunts) { list.push({ kind: 'hunt', key: `h-${h.id}`, item: h }); }
      }
      const term = this.searchTerm.trim().toLowerCase();
      const shown = term
        ? list.filter(({ kind, item }) => {
          const values = kind === 'query'
            ? [item.name, item.query, item.tags, item.description, item.creator]
            : [item.name, item.query?.expression, item.search, item.description, item.userId];
          return values.some(v => v && String(v).toLowerCase().includes(term));
        })
        : list;
      const dir = this.desc ? -1 : 1;
      return shown.sort((a, b) => {
        let av = this.watchValue(a, this.sortField);
        let bv = this.watchValue(b, this.sortField);
        if (typeof av === 'boolean' || typeof bv === 'boolean') { av = av ? 1 : 0; bv = bv ? 1 : 0; }
        if (av === undefined || av === null) { av = ''; }
        if (bv === undefined || bv === null) { bv = ''; }
        if (typeof av === 'string' || typeof bv === 'string') {
          return String(av).localeCompare(String(bv)) * dir;
        }
        return (av - bv) * dir;
      });
    },
    /* Writable computed bound to BigExpressionModal's v-model:expression.
       Reads/writes from whichever expression input fired the expand
       button (new-cron-form vs per-card edit row); per-card writes also
       fire cronQueryChanged so the save-button enables. */
    bigExpressionValue: {
      get () {
        if (!this.bigExpressionTarget) { return ''; }
        if (this.bigExpressionTarget === 'new') { return this.newCronQueryExpression; }
        return this.bigExpressionTarget.query;
      },
      set (v) {
        if (this.bigExpressionTarget === 'new') {
          this.newCronQueryExpression = v;
        } else if (this.bigExpressionTarget) {
          this.bigExpressionTarget.query = v;
          this.cronQueryChanged(this.bigExpressionTarget);
        }
      }
    }
  },
  watch: {
    '$route.query.expression' (expression) {
      if (expression) {
        this.newCronQueryExpression = expression;
        this.$emit('update:createOpened', true);
      }
    }
  },
  mounted () {
    this.getCronQueries();

    if (this.$route.query.expression) {
      this.newCronQueryExpression = this.$route.query.expression;
      this.$emit('update:createOpened', true);
    }

    if (this.$route.query.process) {
      // from Settings or a link: hours back, -1 for all
      const process = String(this.$route.query.process);
      const hours = parseInt(process);
      this.newWatchStart = hours === -1 ? { range: '-1' } : hours > 0 ? { range: String(hours) } : { range: 'now' };
      this.$router.replace({ // remove process query param as nothing else uses it
        query: {
          ...this.$route.query,
          process: undefined
        }
      });
    }
  },
  methods: {
    commaString,
    timezoneDateString,
    // EXPOSED PAGE FUNCTIONS ---------------------------------------------- //
    openBigExpression (target) {
      this.bigExpressionTarget = target;
      this.showBigExpression = true;
    },
    detectionsLink,
    toggleWatch (w) {
      this.expanded[w.key] = !this.expanded[w.key];
    },
    /* the value a column sorts a periodic query or recurring hunt by */
    watchValue ({ kind, item }, field) {
      if (field === 'kind') { return kind; }
      if (kind === 'query') { return item[field]; }
      switch (field) {
      case 'enabled': return item.status !== 'paused';
      case 'count': return item.matchedSessions;
      case 'creator': return item.userId;
      case 'lastRun': return item.lastUpdated;
      default: return item[field];
      }
    },
    canEditHunt (hunt) {
      return HuntService.canEditHunt(this.user, hunt);
    },
    canViewHunt (hunt) {
      return HuntService.canViewHunt(this.user, hunt);
    },
    createWatch () {
      if (this.newWatchKind === 'hunt') {
        this.createRecurringHunt();
      } else {
        this.createCronQuery();
      }
    },
    /* a recurring hunt is a live hunt that starts at "process since" and keeps going */
    createRecurringHunt () {
      this.cronQueryFormError = '';
      if (!this.newCronQueryName) {
        this.cronQueryFormError = this.$t('hunts.jobNameMissing');
        return;
      }
      if (!this.newCronQueryExpression) {
        this.cronQueryFormError = this.$t('api.hunts.liveNeedsExpression');
        return;
      }
      if (!this.newHuntSearch) {
        this.cronQueryFormError = this.$t('hunts.jobSearchMissing');
        return;
      }
      if (!this.newHuntSrc && !this.newHuntDst) {
        this.cronQueryFormError = this.$t('hunts.jobSrcDstMissing');
        return;
      }

      const now = Math.floor(Date.now() / 1000);
      const { startTime } = rangeTimes(this.newWatchStart);
      const hunt = {
        name: this.newCronQueryName,
        size: this.newHuntSize,
        search: this.newHuntSearch,
        searchType: this.newHuntSearchType,
        type: this.newHuntType,
        src: this.newHuntSrc,
        dst: this.newHuntDst,
        totalSessions: 0,
        query: { expression: this.newCronQueryExpression, startTime, stopTime: now },
        notifier: this.newCronQueryNotifier,
        users: this.newCronQueryUsers,
        description: this.newCronQueryDescription,
        roles: this.newCronQueryRoles,
        live: true,
        interval: this.newHuntInterval
      };
      if (this.newCronQueryDetection?.enabled) { hunt.detection = this.newCronQueryDetection; }

      this.cronLoading = true;
      HuntService.create(hunt, this.huntCluster).then((response) => {
        this.cronLoading = false;
        this.clearNewFormInputs();
        this.newHuntSearch = '';
        this.$emit('update:createOpened', false);
        this.$emit('hunt-created');
        this.$emit('display-message', { msg: resolveMessage(response, this.$t) || this.$t('hunts.recurringCreated') });
      }).catch((error) => {
        this.cronLoading = false;
        this.cronQueryFormError = resolveMessage(error, this.$t);
      });
    },
    columnClick (field) {
      if (this.sortField === field) {
        this.desc = !this.desc;
      } else {
        this.sortField = field;
        this.desc = field !== 'name' && field !== 'creator';
      }
    },
    closeCreateForm () {
      this.cronQueryFormError = '';
      this.$emit('update:createOpened', false);
    },
    updateSeeAll (newSeeAll) {
      this.seeAll = newSeeAll;
      this.getCronQueries();
    },
    canEditCronQuery (query) {
      return this.user.roles.includes('arkimeAdmin') ||
        (query.creator && query.creator === this.user.userId) ||
        (query.editRoles && UserService.hasRole(this.user, query.editRoles.join(',')));
    },
    canTransfer (query) {
      return this.user.roles.includes('arkimeAdmin') ||
        (query.creator && query.creator === this.user.userId);
    },
    updateNewCronQueryRoles (roles) {
      this.newCronQueryRoles = roles;
    },
    updateNewCronQueryEditRoles (roles) {
      this.newCronQueryEditRoles = roles;
    },
    /* creates a cron query given the name, expression, process, and tags */
    createCronQuery () {
      if (!this.newCronQueryName || this.newCronQueryName === '') {
        this.cronQueryFormError = this.$t('settings.cron.queryNameEmpty');
        return;
      }

      if (!this.newCronQueryExpression || this.newCronQueryExpression === '') {
        this.cronQueryFormError = this.$t('settings.cron.searchExpressionEmpty');
        return;
      }

      if (!this.newCronQueryTags && !this.newCronQueryDetection?.enabled) {
        this.cronQueryFormError = this.$t('settings.cron.tagsEmpty');
        return;
      }

      this.cronLoading = true;

      const data = {
        enabled: true,
        tags: this.newCronQueryTags,
        name: this.newCronQueryName,
        users: this.newCronQueryUsers,
        roles: this.newCronQueryRoles,
        ...rangeCronStart(this.newWatchStart),
        action: this.newCronQueryAction,
        query: this.newCronQueryExpression,
        editRoles: this.newCronQueryEditRoles,
        description: this.newCronQueryDescription
      };

      if (this.newCronQueryDetection?.enabled) {
        data.detection = this.newCronQueryDetection;
      }

      if (this.newCronQueryNotifier && this.newCronQueryNotifier.length > 0) {
        data.notifier = this.newCronQueryNotifier;
      }

      SettingsService.createCronQuery(data, this.userId).then((response) => {
        // add the cron query to the view
        this.cronQueries.push(response.query);
        // reset fields and remove form error
        this.newForm = false;
        this.clearNewFormInputs();
        this.cronLoading = false;
        this.$emit('update:createOpened', false);
        // display success message to user
        let msg = resolveMessage(response, this.$t) || this.$t('api.crons.created');
        if (response.invalidUsers && response.invalidUsers.length) {
          msg += ' ' + this.$t('settings.invalidUsers', { users: response.invalidUsers.join(',') });
        }
        this.$emit('display-message', { msg });
      }).catch((error) => {
        // display error message to user
        this.cronLoading = false;
        this.cronQueryFormError = resolveMessage(error, this.$t);
      });
    },
    /**
     * Opens the matching sessions in a new tab
     * @param {object} query The query object to open sessions for
     */
    openCronSessions (query) {
      if (query.tags) {
        const tags = query.tags.split(',');
        let url = 'sessions?expression=';
        for (let t = 0, tlen = tags.length; t < tlen; t++) {
          const tag = tags[t];
          url += `tags%20%3D%3D%20${tag}`; // encoded ' == '
          if (t !== tlen - 1) { url += '%20%26%26%20'; } // encoded ' && '
        }
        window.open(url, '_blank'); // open in new tab
      } else if (query.detection?.enabled) {
        window.open(`sessions?expression=${encodeURIComponent(`detection.rule == query.${query.key}`)}`, '_blank');
      } else {
        this.$emit('display-message', { msg: this.$t('settings.cron.queryNotTagged'), type: 'danger' });
      }
    },
    /**
     * Deletes a query
     * @param {object} query The query object to delete
     */
    deleteCronQuery (query) {
      SettingsService.deleteCronQuery(query.key, this.userId).then((response) => {
        // remove the query from the list
        const index = this.cronQueries.findIndex(q => q.key === query.key);
        if (index >= 0) { this.cronQueries.splice(index, 1); }
        delete this.expanded[`q-${query.key}`];
        // display success message to user
        this.$emit('display-message', { msg: resolveMessage(response, this.$t) });
      }).catch((error) => {
        // display error message to user
        this.$emit('display-message', { msg: resolveMessage(error, this.$t), type: 'danger' });
      });
    },
    /**
     * Opens the transfer resource modal
     * @param {Object} query The periodic query to transfer
     */
    openTransferQuery (query) {
      this.transferQuery = query;
      this.showTransferModal = true;
    },
    /**
     * Submits the transfer resource modal contents and updates the periodic query
     * @param {Object} userId The user id to transfer the periodic query to
     */
    submitTransferQuery ({ userId }) {
      if (!userId) {
        this.transferQuery = undefined;
        return;
      }

      const data = JSON.parse(JSON.stringify(this.transferQuery));
      data.creator = userId;

      SettingsService.updateCronQuery(data, this.userId).then((response) => {
        this.getCronQueries();
        this.transferQuery = undefined;
        this.$emit('display-message', { msg: resolveMessage(response, this.$t) });
        this.showTransferModal = false;
      }).catch((error) => {
        // display error message to user
        this.$emit('display-message', { msg: resolveMessage(error, this.$t), type: 'danger' });
      });
    },
    /**
     * Enables/Disables a query given its key and updates the query
     * @param {object} query The query to enable/disable
     */
    toggleCronQueryEnabled (query) {
      query.enabled = !query.enabled;
      this.cronQueryChanged(query);
      this.updateCronQuery(query);
    },
    cronQueryNotifierChanged (query) {
      this.cronQueryChanged(query);
    },
    /* updates the roles on a cron query from the RoleDropdown component */
    updateCronQueryRoles (roles, id) {
      for (const query of this.cronQueries) {
        if (query.key === id) {
          query.roles = roles;
          this.cronQueryChanged(query);
          return;
        }
      }
    },
    /* updates the edit roles on a cron query from the RoleDropdown component */
    updateCronQueryEditRoles (roles, id) {
      for (const query of this.cronQueries) {
        if (query.key === id) {
          query.editRoles = roles;
          this.cronQueryChanged(query);
          return;
        }
      }
    },
    /**
     * Sets a cron query as having been changed
     * @param {object} query The query object that changed
     */
    cronQueryChanged (query) {
      query.changed = true;
    },
    /**
     * Updates a cron query
     * @param {object} query The query to update
     */
    updateCronQuery (query) {
      if (!this.canEditCronQuery(query)) {
        this.$emit('display-message', { msg: this.$t('api.users.permissionDenied'), type: 'danger' });
        return;
      }

      if (!query.name) {
        this.$emit('display-message', { msg: this.$t('api.crons.missingName'), type: 'warning' });
        return;
      }

      if (!query.query) {
        this.$emit('display-message', { msg: this.$t('api.crons.missingExpression'), type: 'warning' });
        return;
      }

      if (!query.tags && !query.detection?.enabled) {
        this.$emit('display-message', { msg: this.$t('api.crons.missingTags'), type: 'warning' });
        return;
      }

      if (!query.changed) {
        this.$emit('display-message', { msg: this.$t('settings.cron.notChanged'), type: 'warning' });
        return;
      }

      SettingsService.updateCronQuery(query, this.userId).then((response) => {
        const index = this.cronQueries.findIndex(q => q.key === query.key);
        if (index >= 0) { this.cronQueries[index] = response.query; }
        // display success message to user
        let msg = resolveMessage(response, this.$t) || this.$t('api.crons.updated');
        if (response.invalidUsers && response.invalidUsers.length) {
          msg += ' ' + this.$t('settings.invalidUsers', { users: response.invalidUsers.join(',') });
        }
        this.$emit('display-message', { msg });
      }).catch((error) => {
        // display error message to user
        this.$emit('display-message', { msg: resolveMessage(error, this.$t), type: 'danger' });
      });
    },
    /* retrieves the specified user's cron queries */
    getCronQueries () {
      if (!this.canCron) { // only recurring hunts
        this.cronQueries = [];
        return;
      }

      const queryParams = {};

      if (this.seeAll) { queryParams.all = true; }
      if (this.userId) { queryParams.userId = this.userId; }

      SettingsService.getCronQueries(queryParams).then((response) => {
        this.cronQueries = response;
      }).catch((error) => {
        this.cronQueryListError = resolveMessage(error, this.$t);
      });
    },
    // HELPER FUNCTIONS ---------------------------------------------------- //
    // open the new watch form as a recurring hunt, filled in from the Search once box
    startRecurringHunt (job) {
      this.clearNewFormInputs();
      this.newWatchKind = 'hunt';
      this.newCronQueryName = job.name || '';
      this.newCronQueryExpression = job.expression || '';
      this.newCronQueryDescription = job.description || '';
      this.newHuntSearch = job.search || '';
      this.newHuntSearchType = job.searchType || 'ascii';
      this.newHuntType = job.type || 'reassembled';
      this.newHuntSrc = job.src ?? true;
      this.newHuntDst = job.dst ?? true;
      this.newHuntSize = job.size || 50;
      this.$emit('update:createOpened', true);
    },
    clearNewFormInputs () {
      this.cronQueryFormError = '';
      this.newCronQueryName = '';
      this.newWatchStart = { range: 'now' };
      this.newCronQueryTags = '';
      this.newCronQueryUsers = '';
      this.newCronQueryRoles = [];
      this.newCronQueryEditRoles = [];
      this.newCronQueryExpression = '';
      this.newCronQueryDescription = '';
      this.newCronQueryNotifier = [];
      this.newCronQueryDetection = { enabled: false };
    }
  }
};
</script>

<style scoped>
.periodic-queries-content {
  margin-top: 10px;
}

.info-area {
  font-size: var(--px-xxlg);
}

.cron-detail {
  padding: 0.5rem 0.25rem;
}

.cron-info-row {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  gap: 0 0.25rem;
  min-height: 2rem;
}
.cron-info-icon {
  width: 1.5rem;
  margin-right: 0.25rem;
}

/* slide create form in/out animation */
.slide-leave-active {
  transition: all .3s;
}
.slide-enter-active {
  max-height: 800px;
  transition: max-height .8s;
}
.slide-enter-from,
.slide-leave-active {
  max-height: 0px;
}
.slide-leave-from {
  max-height: 800px;
}
.slide-leave-to {
  transform: translateY(-500px);
}

/* query list animation */
.list-enter-active, .list-leave-active {
  transition: all .8s;
}
.list-enter-from {
  opacity: 0;
  transform: translateX(30px);
}
.list-leave-to {
  opacity: 0;
  transform: translateY(-30px);
}
.list-move {
  transition: transform .8s;
}
/* room to read the placeholder and what's typed */
.list-search-col {
  width: 380px;
  max-width: 100%;
}
</style>
