<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <!-- the last row of the account menu, set off by a divider -->
  <template v-if="logoutUrl">
    <v-divider class="my-1" />
    <v-list-item
      prepend-icon="mdi-logout"
      @click="logout">
      {{ $t('common.logout') }}
    </v-list-item>
  </template>
</template>

<script>
export default {
  name: 'Logout',
  data () {
    return {
      logoutUrl: this.$constants.LOGOUT_URL
    };
  },
  methods: {
    logout () {
      if (this.$constants.LOGOUT_URL_METHOD === 'GET') {
        window.location = this.$constants.LOGOUT_URL;
      } else {
        fetch(this.$constants.LOGOUT_URL, {
          method: 'POST',
          credentials: 'include'
        }).finally(() => {
          location.reload();
        });
      }
    }
  }
};
</script>
