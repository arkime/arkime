/*
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
*/

// What every language's Help page (Help.<language>.vue) shares: the tabs and
// the overview examples. The text is in the language pages.
import HtmlTooltip from '@common/HtmlTooltip.vue';

const tabs = [
  { name: 'general', icon: 'mdi-cog' },
  { name: 'integrations', icon: 'mdi-key' },
  { name: 'overviews', icon: 'mdi-file' },
  { name: 'linkgroups', icon: 'mdi-link' }
];

export default {
  components: {
    HtmlTooltip
  },
  data () {
    return {
      tabs,
      visibleTab: 'general',
      overviewShorthandExample: '"phone_number"',
      overviewShorthandExampleExpanded: { label: 'phone_number', field: 'phone_number' },
      overviewCustomConfigExamples: [
        {
          config: {
            label: 'DNS Records',
            type: 'dnsRecords',
            path: []
          },
          rows: 5
        },
        {
          config: {
            label: 'tags',
            type: 'array',
            join: ', '
          },
          rows: 5
        },
        {
          config: {
            label: 'report',
            field: 'task.uuid',
            type: 'externalLink',
            postProcess: { template: 'https://urlscan.io/result/<value>' }
          },
          rows: 8
        },
        {
          config: {
            label: 'Services',
            field: 'result.resource.services',
            defaultSortField: 'scan_time',
            defaultSortDirection: 'asc',
            type: 'table',
            fields: [
              {
                label: 'service',
                field: 'protocol'
              },
              {
                label: 'port',
                field: 'port'
              },
              {
                label: 'proto',
                field: 'transport_protocol'
              },
              {
                label: 'banner',
                field: 'banner'
              },
              {
                label: 'product',
                field: 'software',
                type: 'array',
                fieldRoot: 'cpe'
              },
              {
                label: 'scan_time',
                field: 'scan_time',
                type: 'date'
              }
            ]
          },
          rows: 20
        }
      ]
    };
  },
  created () {
    let tab = window.location.hash;
    if (tab) { // if there is a tab specified and it's a valid tab
      tab = tab.replace(/^#/, '');
      if (tabs.some(t => t.name === tab)) {
        this.visibleTab = tab;
      }
    }
  },
  methods: {
    /* opens a specific help tab */
    openView (tabName) {
      if (tabName === this.visibleTab) { return; }

      this.visibleTab = tabName;
      this.$router.push({
        hash: `#${tabName}`
      });
    }
  }
};
