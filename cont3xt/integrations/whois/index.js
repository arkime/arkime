/******************************************************************************/
/* Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
const Integration = require('../../integration.js');
const whois = require('whois-json');

class WhoisIntegration extends Integration {
  name = 'Whois';
  icon = 'integrations/whois/icon.png';
  order = 100;
  itypes = {
    domain: 'fetchDomain'
  };

  card = {
    title: 'Whois for %{query}',
    searchUrls: [{
      url: 'https://whois.com/whois/%{query}',
      itypes: ['ip', 'domain', 'url'],
      name: 'Search Whois for %{query}'
    }],
    fields: [
      {
        label: 'updatedDate',
        type: 'date'
      },
      {
        label: 'creationDate',
        type: 'date'
      },
      {
        label: 'createdDate',
        type: 'date'
      },
      'registrar',
      'registrantOrganization',
      'adminCountry'
    ]
  };

  tidbits = {
    fields: [
      {
        field: 'creationDate',
        postProcess: 'removeTime',
        tooltipTemplate: '<value>',
        purpose: 'registered',
        precedence: 3,
        order: 100
      },
      {
        field: 'createdDate',
        postProcess: 'removeTime',
        tooltipTemplate: '<value>',
        purpose: 'registered',
        precedence: 3,
        order: 100
      },
      {
        field: 'registrar',
        purpose: 'registrar',
        precedence: 3,
        order: 110
      }
    ]
  };

  constructor () {
    super();

    Integration.register(this);
  }

  async fetchDomain (user, domain) {
    try {
      // the whois lib looks the tld up in a plain object, so constructor and friends would pick a server
      if (domain.split('.').pop().toLowerCase() in Object.prototype) { return undefined; }

      // follow at most one referral, and only from its own line, so answer text can't pick hosts
      let data = await whois(domain, { follow: 0 });
      const referral = data.registrarWhoisServer ?? data.whoisServer ?? data.refer;
      if (typeof referral === 'string' && /^([a-z0-9-]+\.)+[a-z]{2,}$/i.test(referral.trim())) {
        try {
          data = await whois(domain, { server: referral.trim(), follow: 0 });
        } catch (err) {
          console.log(this.name, domain, 'referral to', referral.trim(), err.message);
        }
      }
      data._cont3xt = { count: 1 };
      return data;
    } catch (err) {
      this.logError(domain, err);
      return undefined;
    }
  }
}

new WhoisIntegration();
