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
            @submit.prevent="createCronQuery">
            <v-row>
              <v-col
                cols="12"
                md="4">
                <div class="arkime-input-group arkime-input-group--fluid">
                  <span
                    id="newCronQueryName"
                    class="arkime-input-label cursor-help">
                    {{ $t('settings.cron.queryName') }}<sup>*</sup>
                  </span>
                  <input
                    type="text"
                    class="arkime-input-control"
                    maxlength="20"
                    :value="newCronQueryName"
                    @input="newCronQueryName = $event.target.value"
                    :placeholder="$t('settings.cron.queryNamePlaceholder')">
                </div>
              </v-col>
              <v-col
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
            </v-row>
            <v-row>
              <v-col cols="12">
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
                    :placeholder="$t('settings.cron.searchExpressionPlaceholder')" />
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
            </v-row>
            <v-row>
              <v-col
                cols="12"
                md="6">
                <div class="arkime-input-group arkime-input-group--fluid">
                  <span
                    id="newCronQueryProcess"
                    class="arkime-input-label cursor-help">
                    {{ $t('settings.cron.querySince') }}<sup>*</sup>
                    <v-tooltip activator="#newCronQueryProcess">
                      {{ $t('settings.cron.querySinceTip') }}
                    </v-tooltip>
                  </span>
                  <select
                    class="arkime-input-control"
                    :value="newCronQueryProcess"
                    @input="newCronQueryProcess = parseInt($event.target.value)">
                    <option
                      v-for="opt in cronProcessOptions"
                      :key="opt.value"
                      :value="opt.value">
                      {{ opt.text }}
                    </option>
                  </select>
                </div>
              </v-col>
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
                  <textarea
                    class="arkime-input-control"
                    :value="newCronQueryDescription"
                    @input="newCronQueryDescription = $event.target.value"
                    :placeholder="$t('settings.cron.queryDescriptionPlaceholder')" />
                </div>
              </v-col>
            </v-row>
            <RaiseDetectionSettings
              class="mb-3"
              kind="query"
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
                  size="large"
                  :roles="roles"
                  class="d-inline ms-1"
                  :display-text="$t('common.rolesCanEdit')"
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
        icon="mdi-magnify"
        class="me-2" />
      {{ $t('settings.cron.title') }}
    </h4>
    <v-row class="g-1 justify-start">
      <v-col cols="auto">
        <!-- search periodic queries -->
        <div class="arkime-input-group arkime-input-group--fluid">
          <span class="arkime-input-label arkime-input-label-fw">
            <v-icon icon="mdi-magnify" />
          </span>
          <input
            type="text"
            v-model="searchTerm"
            :placeholder="$t('settings.cron.searchPlaceholder')"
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
        v-if="user.roles.includes('arkimeAdmin')">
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
    </v-row>

    <!-- cron queries -->
    <table class="arkime-table">
      <thead>
        <tr>
          <th width="40px">
&nbsp;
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
          <th width="180px">
&nbsp;
          </th>
        </tr>
      </thead>
      <transition-group
        name="list"
        tag="tbody">
        <template
          v-for="query in displayedQueries"
          :key="`${query.key}-row`">
          <tr class="align-middle">
            <td>
              <toggle-btn
                :opened="!!expanded[query.key]"
                @toggle="toggleQuery(query)" />
            </td>
            <td class="no-wrap">
              <v-icon
                :id="`cronStatus-${query.key}`"
                :icon="query.enabled ? 'mdi-play-circle' : 'mdi-pause'"
                class="cursor-help" />
              <v-tooltip :activator="`[id='cronStatus-${query.key}']`">
                {{ query.enabled ? $t('settings.cron.enabled') : $t('settings.cron.disabled') }}
              </v-tooltip>
              <v-chip
                v-if="query.changed"
                size="x-small"
                variant="flat"
                color="warning"
                class="ms-1">
                <v-icon icon="mdi-pencil" />
              </v-chip>
            </td>
            <td>
              {{ commaString(query.count) }}
            </td>
            <td class="word-break">
              {{ query.name }}
            </td>
            <td>
              {{ query.creator }}
            </td>
            <td class="word-break">
              {{ query.query }}
            </td>
            <td class="word-break">
              {{ query.tags }}
            </td>
            <td class="no-wrap">
              <span v-if="query.created">
                {{ timezoneDateString(query.created * 1000, user.settings.timezone, false) }}
              </span>
            </td>
            <td class="no-wrap">
              <span v-if="query.lastRun">
                {{ timezoneDateString(query.lastRun * 1000, user.settings.timezone, false) }}
              </span>
            </td>
            <td class="no-wrap text-end">
              <template v-if="canEditCronQuery(query)">
                <v-btn
                  :id="`delete-${query.key}`"
                  @click="deleteCronQuery(query)"
                  :aria-label="$t('settings.cron.deleteTip')"
                  icon
                  color="error"
                  variant="flat"
                  size="small"
                  density="comfortable"
                  class="ms-1">
                  <v-icon icon="mdi-trash-can-outline" />
                  <v-tooltip :activator="`[id='delete-${query.key}']`">
                    {{ $t('settings.cron.deleteTip') }}
                  </v-tooltip>
                </v-btn>
              </template>
              <v-btn
                v-if="canTransfer(query)"
                :id="`transfer-${query.key}`"
                @click="openTransferQuery(query)"
                :aria-label="$t('settings.cron.transferTip')"
                icon
                color="info"
                variant="flat"
                size="small"
                density="comfortable"
                class="ms-1">
                <v-icon icon="mdi-share" />
                <v-tooltip :activator="`[id='transfer-${query.key}']`">
                  {{ $t('settings.cron.transferTip') }}
                </v-tooltip>
              </v-btn>
              <v-btn
                :id="`openMatches-${query.key}`"
                @click="openCronSessions(query)"
                :aria-label="$t('settings.cron.openMatches')"
                icon
                variant="flat"
                size="small"
                density="comfortable"
                :style="primaryBtnStyle"
                class="ms-1">
                <v-icon icon="mdi-folder-open" />
                <v-tooltip :activator="`[id='openMatches-${query.key}']`">
                  {{ $t('settings.cron.openMatchesTip') }}
                </v-tooltip>
              </v-btn>
              <template v-if="canEditCronQuery(query)">
                <v-btn
                  v-if="query.enabled"
                  :id="`disable-${query.key}`"
                  @click="toggleCronQueryEnabled(query)"
                  :aria-label="$t('settings.cron.disableTip')"
                  icon
                  color="warning"
                  variant="flat"
                  size="small"
                  density="comfortable"
                  class="ms-1">
                  <v-icon icon="mdi-pause" />
                  <v-tooltip :activator="`[id='disable-${query.key}']`">
                    {{ $t('settings.cron.disableTip') }}
                  </v-tooltip>
                </v-btn>
                <v-btn
                  v-else
                  :id="`enable-${query.key}`"
                  @click="toggleCronQueryEnabled(query)"
                  :aria-label="$t('settings.cron.enableTip')"
                  icon
                  variant="flat"
                  size="small"
                  density="comfortable"
                  :style="secondaryBtnStyle"
                  class="ms-1">
                  <v-icon icon="mdi-play" />
                  <v-tooltip :activator="`[id='enable-${query.key}']`">
                    {{ $t('settings.cron.enableTip') }}
                  </v-tooltip>
                </v-btn>
              </template>
            </td>
          </tr>
          <!-- periodic query detail -->
          <tr
            :key="`${query.key}-detail`"
            v-if="expanded[query.key]">
            <td colspan="10">
              <form
                class="cron-detail"
                @keyup.esc="getCronQueries"
                @submit.prevent="updateCronQuery(query)">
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
                        :value="query.name"
                        @input="query.name = $event.target.value; cronQueryChanged(query)"
                        :disabled="!canEditCronQuery(query)">
                    </div>
                    <div class="arkime-input-group arkime-input-group--fluid mb-2">
                      <span
                        :id="`queryAction-${query.key}`"
                        class="arkime-input-label cursor-help">
                        {{ $t('settings.cron.queryAction') }}<sup>*</sup>
                        <v-tooltip :activator="`[id='queryAction-${query.key}']`">
                          {{ $t('settings.cron.queryActionTip') }}
                        </v-tooltip>
                      </span>
                      <select
                        class="arkime-input-control"
                        :value="query.action"
                        @input="query.action = $event.target.value; cronQueryChanged(query)"
                        :disabled="!canEditCronQuery(query)">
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
                        :id="`queryTags-${query.key}`">
                        {{ $t('settings.cron.tags') }}<sup v-if="!query.detection?.enabled">*</sup>
                        <v-tooltip :activator="`[id='queryTags-${query.key}']`">
                          {{ $t('settings.cron.tagsTip') }}
                        </v-tooltip>
                      </span>
                      <input
                        type="text"
                        class="arkime-input-control"
                        :value="query.tags"
                        @input="query.tags = $event.target.value; cronQueryChanged(query)"
                        :disabled="!canEditCronQuery(query)">
                    </div>
                    <div class="arkime-input-group arkime-input-group--fluid mb-2">
                      <span
                        class="arkime-input-label cursor-help"
                        :id="`queryExpression-${query.key}`">
                        {{ $t('settings.cron.searchExpression') }}<sup>*</sup>
                        <v-tooltip :activator="`[id='queryExpression-${query.key}']`">
                          {{ $t('settings.cron.searchExpressionTip') }}
                        </v-tooltip>
                      </span>
                      <ExpressionAutocompleteInput
                        :model-value="query.query"
                        @update:model-value="query.query = $event; cronQueryChanged(query)"
                        :disabled="!canEditCronQuery(query)" />
                      <v-btn
                        v-if="canEditCronQuery(query)"
                        variant="text"
                        size="small"
                        density="comfortable"
                        icon
                        class="arkime-input-append-btn"
                        :aria-label="$t('search.bigTypeaheadBtnTip')"
                        @click="openBigExpression(query)">
                        <v-icon icon="mdi-arrow-expand" />
                        <v-tooltip activator="parent">
                          {{ $t('search.bigTypeaheadBtnTip') }}
                        </v-tooltip>
                      </v-btn>
                    </div>
                    <div class="arkime-input-group arkime-input-group--fluid mb-2">
                      <span
                        :id="`queryDescription-${query.key}`"
                        class="arkime-input-label cursor-help">
                        {{ $t('settings.cron.queryDescription') }}
                        <v-tooltip :activator="`[id='queryDescription-${query.key}']`">
                          {{ $t('settings.cron.queryDescriptionTip') }}
                        </v-tooltip>
                      </span>
                      <textarea
                        class="arkime-input-control"
                        :value="query.description"
                        @input="query.description = $event.target.value; cronQueryChanged(query)"
                        :disabled="!canEditCronQuery(query)" />
                    </div>
                  </v-col>
                  <v-col
                    cols="12"
                    md="6">
                    <RaiseDetectionSettings
                      class="mb-2"
                      kind="query"
                      :id-prefix="`cron-${query.key}`"
                      :name-placeholder="query.name"
                      :disabled="!canEditCronQuery(query)"
                      :model-value="query.detection"
                      @update:model-value="query.detection = $event; cronQueryChanged(query)" />
                    <template v-if="canEditCronQuery(query)">
                      <div class="arkime-input-group arkime-input-group--fluid mb-2">
                        <span
                          class="arkime-input-label cursor-help"
                          :id="`queryUsers-${query.key}`">
                          {{ $t('common.shareWithUsers') }}
                          <v-tooltip :activator="`[id='queryUsers-${query.key}']`">
                            {{ $t('settings.cron.shareWithUsersTip') }}
                          </v-tooltip>
                        </span>
                        <input
                          type="text"
                          class="arkime-input-control"
                          :value="query.users"
                          @input="query.users = $event.target.value; cronQueryChanged(query)">
                      </div>
                      <div class="mb-2 no-wrap">
                        <NotifierDropdown
                          class="d-inline"
                          :notifiers="notifiers"
                          :selected-notifiers="query.notifier || []"
                          @selected-notifiers-updated="query.notifier = $event; cronQueryChanged(query)"
                          :display-text="query.notifier?.length > 0 ? $t('common.notifierCount', query.notifier.length) : $t('settings.cron.selectNotifier')" />
                        <RoleDropdown
                          size="large"
                          :roles="roles"
                          :id="query.key"
                          class="d-inline ms-1"
                          :selected-roles="query.roles"
                          @selected-roles-updated="updateCronQueryRoles"
                          :display-text="query.roles && query.roles.length ? undefined : $t('common.rolesCanView')" />
                        <RoleDropdown
                          size="large"
                          :roles="roles"
                          :id="query.key"
                          class="d-inline ms-1"
                          :selected-roles="query.editRoles"
                          @selected-roles-updated="updateCronQueryEditRoles"
                          :display-text="query.editRoles && query.editRoles.length ? undefined : $t('common.rolesCanEdit')" />
                      </div>
                    </template>
                    <div class="cron-info">
                      <div class="cron-info-row">
                        <v-icon
                          icon="mdi-eye"
                          class="cron-info-icon" />
                        <span>
                          {{ $t('settings.cron.matches') }}:
                          <strong>{{ commaString(query.count) }}</strong>
                        </span>
                      </div>
                      <div
                        v-if="query.lastRun"
                        class="cron-info-row">
                        <v-icon
                          icon="mdi-magnify-plus"
                          class="cron-info-icon" />
                        <span>
                          {{ $t('settings.cron.lastMatches') }}:
                          <strong>{{ commaString(query.lastCount || 0) }}</strong>
                        </span>
                      </div>
                      <div
                        v-if="query.creator"
                        class="cron-info-row">
                        <v-icon
                          icon="mdi-account"
                          class="cron-info-icon" />
                        <span>
                          {{ $t('settings.cron.createdBy') }}:
                          <strong>{{ query.creator }}</strong>
                        </span>
                      </div>
                      <div
                        v-if="query.created"
                        class="cron-info-row">
                        <v-icon
                          icon="mdi-clock-outline"
                          class="cron-info-icon" />
                        <span>
                          {{ $t('settings.cron.createdAt') }}:
                          <strong>{{ timezoneDateString(query.created * 1000, user.settings.timezone, false) }}</strong>
                        </span>
                      </div>
                      <div
                        v-if="query.lastRun"
                        class="cron-info-row">
                        <v-icon
                          icon="mdi-clock-outline"
                          class="cron-info-icon" />
                        <span>
                          {{ $t('settings.cron.lastRun') }}:
                          <strong>{{ timezoneDateString(query.lastRun * 1000, user.settings.timezone, false) }}</strong>
                        </span>
                      </div>
                      <div
                        v-if="query.lastToggled"
                        class="cron-info-row">
                        <v-icon
                          :icon="query.enabled ? 'mdi-play-circle' : 'mdi-pause'"
                          class="cron-info-icon" />
                        <span>
                          {{ query.enabled ? $t('settings.cron.enabledAt') : $t('settings.cron.disabledAt') }}:
                          <strong>{{ timezoneDateString(query.lastToggled * 1000, user.settings.timezone, false) }}</strong>
                          <template v-if="query.lastToggledBy">
                            ({{ $t('settings.cron.lastToggledBy') }}: <strong>{{ query.lastToggledBy }}</strong>)
                          </template>
                        </span>
                      </div>
                    </div>
                  </v-col>
                </v-row>
                <div
                  v-if="canEditCronQuery(query) && query.changed"
                  class="d-flex justify-end">
                  <v-btn
                    :id="`cancel-${query.key}`"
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
                    <v-tooltip :activator="`[id='cancel-${query.key}']`">
                      {{ $t('settings.cron.cancelTip') }}
                    </v-tooltip>
                  </v-btn>
                  <v-btn
                    :id="`save-${query.key}`"
                    type="submit"
                    color="success"
                    variant="flat"
                    size="small"
                    density="comfortable">
                    <v-icon
                      icon="mdi-content-save"
                      class="me-1" />
                    {{ $t('common.save') }}
                    <v-tooltip :activator="`[id='save-${query.key}']`">
                      {{ $t('settings.cron.saveTip') }}
                    </v-tooltip>
                  </v-btn>
                </div>
              </form>
            </td>
          </tr> <!-- /periodic query detail -->
        </template>
      </transition-group>
    </table> <!-- /cron queries -->

    <!-- no results -->
    <div
      v-if="cronQueries && !displayedQueries.length"
      class="ms-1 me-1">
      <div class="mb-5 info-area horizontal-center">
        <div>
          <v-icon
            icon="mdi-folder-open"
            size="x-large"
            class="text-muted-more" />&nbsp;
          <span
            v-if="!searchTerm"
            v-html="$t('settings.cron.noPeriodicQueriesHtml')" />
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
import BigExpressionModal from '../search/BigExpressionModal.vue';
import RaiseDetectionSettings from '../detections/RaiseDetectionSettings.vue';
import ToggleBtn from '@common/ToggleBtn.vue';
// utils
import { commaString, timezoneDateString } from '@common/vueFilters.js';
import { resolveMessage } from '@common/resolveI18nMessage';

export default {
  name: 'PeriodicQueries',
  emits: ['display-message', 'update:createOpened'],
  components: {
    RoleDropdown,
    NotifierDropdown,
    TransferResource,
    ExpressionAutocompleteInput,
    BigExpressionModal,
    RaiseDetectionSettings,
    ToggleBtn
  },
  props: {
    userId: {
      type: String,
      default: ''
    }, // the setting user id
    createOpened: {
      type: Boolean,
      default: false
    } // whether the create form is open (toggled from the page toolbar)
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
      newCronQueryProcess: '0',
      newCronQueryAction: 'tag',
      newCronQueryUsers: '',
      newCronQueryRoles: [],
      newCronQueryEditRoles: [],
      newCronQueryDetection: { enabled: false },
      seeAll: false,
      searchTerm: '',
      sortField: 'created',
      desc: true,
      expanded: {}, // query key -> detail row open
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
    displayedQueries () {
      if (!this.cronQueries) { return []; }
      const term = this.searchTerm.trim().toLowerCase();
      const list = term
        ? this.cronQueries.filter((q) => {
          return [q.name, q.query, q.tags, q.description, q.creator]
            .some(v => v && String(v).toLowerCase().includes(term));
        })
        : this.cronQueries.slice();
      const field = this.sortField;
      const dir = this.desc ? -1 : 1;
      return list.sort((a, b) => {
        let av = a[field];
        let bv = b[field];
        if (typeof av === 'boolean' || typeof bv === 'boolean') { av = av ? 1 : 0; bv = bv ? 1 : 0; }
        if (av === undefined || av === null) { av = ''; }
        if (bv === undefined || bv === null) { bv = ''; }
        if (typeof av === 'string' || typeof bv === 'string') {
          return String(av).localeCompare(String(bv)) * dir;
        }
        return (av - bv) * dir;
      });
    },
    cronProcessOptions () {
      return [
        { value: 0, text: this.$t('common.now') },
        { value: 1, text: this.$t('common.hourAgoCount', 1) },
        { value: 6, text: this.$t('common.hourAgoCount', 6) },
        { value: 24, text: this.$t('common.hourAgoCount', 24) },
        { value: 48, text: this.$t('common.hourAgoCount', 48) },
        { value: 72, text: this.$t('common.hourAgoCount', 72) },
        { value: 168, text: this.$t('common.weekAgoCount', 1) },
        { value: 336, text: this.$t('common.weekAgoCount', 2) },
        { value: 720, text: this.$t('common.monthAgoCount', 1) },
        { value: 1440, text: this.$t('common.monthAgoCount', 2) },
        { value: 4380, text: this.$t('common.monthAgoCount', 6) },
        { value: 8760, text: this.$t('common.yearAgoCount', 1) },
        { value: -1, text: this.$t('common.allCareful') }
      ];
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
      this.newCronQueryProcess = this.$route.query.process;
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
    toggleQuery (query) {
      this.expanded[query.key] = !this.expanded[query.key];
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
        since: this.newCronQueryProcess,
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
        delete this.expanded[query.key];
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
    clearNewFormInputs () {
      this.cronQueryFormError = '';
      this.newCronQueryName = '';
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
</style>
