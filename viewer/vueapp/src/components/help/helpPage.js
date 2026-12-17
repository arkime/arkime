/*
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
*/

// What every language's Help page (Help.<language>.vue) shares. The text is
// in the language pages; anything computed for them is here.
import { isDevBuild } from '@common/UpdateCheckService.js';
import HelpNav from './HelpNav.vue';
import HelpFields from './HelpFields.vue';

export default {
  components: { HelpNav, HelpFields },
  computed: {
    // a release is tagged v<version>, a dev build (-GIT) is uploaded to last-commit<major>
    releaseTag () {
      const version = String(this.$constants.VERSION ?? '');
      if (isDevBuild(version)) { return `last-commit${version.split('.')[0]}`; }
      return `v${version}`;
    },
    releaseUrl () {
      return `https://github.com/arkime/arkime/releases/tag/${this.releaseTag}`;
    },
    releaseDownloadUrl () {
      return `https://github.com/arkime/arkime/releases/download/${this.releaseTag}`;
    },
    tshark () {
      return this.$constants.TSHARK_INFO || {};
    },
    // "4.4.19 or later on 4.4, 4.6.4 or later on 4.6, or 5.0.0 or later on 5.0
    // and newer", from the viewer's own per series floors and the page's
    // tsharkText
    tsharkMinText () {
      const parts = (this.tshark.minVersions || []).map((version, i, mins) => {
        const series = version.split('.').slice(0, 2).join('.');
        const text = i === mins.length - 1 ? this.tsharkText.minNewest : this.tsharkText.min;
        return text.replace('{version}', version).replace('{series}', series);
      });
      try {
        // in the language the page is written in (HelpPage.vue sets lang)
        return new Intl.ListFormat(this.$attrs.lang || 'en', { type: 'disjunction' }).format(parts);
      } catch { // a locale the browser does not know
        return new Intl.ListFormat('en', { type: 'disjunction' }).format(parts);
      }
    }
  }
};
