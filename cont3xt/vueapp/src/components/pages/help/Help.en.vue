<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <v-row
    no-gutters
    class="cont3xt-help d-flex flex-row flex-grow-1 overflow-hidden pt-3"
    style="font-size:1rem;">
    <!-- navigation -->
    <v-col
      xl="2"
      lg="3"
      md="3"
      sm="4"
      xs="12"
      role="tablist"
      aria-orientation="vertical"
      class="no-overflow">
      <div class="nav d-flex align-start flex-column px-4">
        <v-btn
          v-for="{ name, icon } in tabs"
          :key="name"
          role="link"
          color="primary"
          variant="text"
          @click="openView(name)"
          :active="visibleTab === name"
          class="cursor-pointer w-100 justify-start"
          :class="{'active':visibleTab === name}">
          <v-icon
            class="me-2"
            :icon="`${icon} mdi-fw`" />
          {{ tabTitles[name] }}
        </v-btn>
      </div>
    </v-col>

    <v-col
      xl="10"
      lg="9"
      md="9"
      sm="8"
      xs="12"
      class="overflow-auto h-100">
      <!-- general -->
      <div v-if="visibleTab === 'general'">
        <h3 id="links">
          <v-icon
            icon="mdi-link"
            class="mr-2" />
          Links
        </h3>
        <p>
          <a
            class="no-decoration"
            href="https://arkime.com"><v-icon
              icon="mdi-home"
              class="mr-1" />Arkime Home</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/faq"><v-icon
              icon="mdi-frequently-asked-questions"
              class="mr-1" />FAQ</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/learn"><v-icon
              icon="mdi-book-open-variant"
              class="mr-1" />Docs</a> |
          <a
            class="no-decoration"
            href="https://github.com/arkime/arkime"><v-icon
              icon="mdi-github"
              class="mr-1" />GitHub</a> |
          <a
            class="no-decoration"
            href="https://slackinvite.arkime.com/"><v-icon
              icon="mdi-slack"
              class="mr-1" />Join us on Slack</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/sponsor"><v-icon
              icon="mdi-heart-outline"
              class="mr-1" />Sponsor Arkime</a>
        </p>

        <hr class="w-100 my-4">

        <h3 id="search">
          <v-icon
            icon="mdi-magnify"
            class="me-2" />
          Search
        </h3>
        <p>
          Cont3xt's search bar allows you to search for indicators across your configured
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">integrations</a>
          and highlight specific patterns within the results.
        </p>

        <h4 id="searchModes">
          Search Modes
        </h4>
        <p>
          Click the icon button in the search bar to switch between two modes:
        </p>
        <ul class="mb-4">
          <li>
            <v-icon icon="mdi-magnify" /> <strong>Query Mode</strong> - Search for indicators across your configured integrations
          </li>
          <li>
            <v-icon icon="mdi-marker" /> <strong>Highlight Mode</strong> - Set patterns to highlight within integration results
          </li>
        </ul>

        <h4 id="queryMode">
          Query Mode
        </h4>
        <p>
          Enter an indicator (IP address, domain, hash, etc.) and press Enter or click the search button to query your configured
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">integrations</a>.
          Results will be displayed in integration cards and the overview panel.
        </p>

        <h4 id="highlightMode">
          Highlight Mode
        </h4>
        <p>
          Highlight mode allows you to visually mark specific keywords or patterns within your search results.
          Highlights appear with a <strong style="background-color: #ff1493; color: white; padding: 2px 4px;">pink background</strong>
          and update automatically as you type.
        </p>

        <h5>Pattern Types</h5>
        <p><strong>Plain Keywords:</strong></p>
        <ul class="mb-4">
          <li>Enter comma-separated keywords: <code>malware,trojan,suspicious</code></li>
          <li>Matches are case-insensitive</li>
          <li>Special regex characters are automatically escaped</li>
        </ul>

        <p><strong>Regex Patterns:</strong></p>
        <ul class="mb-4">
          <li>Use <code>/pattern/flags</code> format: <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li>Alternative syntax: <code>regex:/pattern/flags</code></li>
          <li>
            Common flags:
            <ul>
              <li><code>g</code> - global (find all matches)</li>
              <li><code>i</code> - case-insensitive</li>
              <li><code>m</code> - multiline</li>
              <li><code>s</code> - dotAll (. matches newlines)</li>
            </ul>
          </li>
          <li><strong>Note:</strong> Commas cannot be used inside regex patterns as they are used to separate multiple patterns</li>
        </ul>

        <h5>Examples</h5>
        <ul class="mb-4">
          <li><strong>Highlight IP addresses:</strong> <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li><strong>Highlight errors:</strong> <code>/ERROR|WARN/i</code></li>
          <li><strong>Highlight email addresses:</strong> <code>/[\w._%+-]+@[\w.-]+\.[A-Za-z]{2,}/gi</code></li>
          <li><strong>Highlight CVE IDs:</strong> <code>/CVE-\d{4}-\d+/gi</code></li>
          <li><strong>Mix keywords and regex:</strong> <code>suspicious,/port \d+/gi</code></li>
        </ul>

        <h5>Highlight Colors</h5>
        <ul class="mb-4">
          <li>
            <strong style="background-color: #ff1493; color: white; padding: 2px 4px;">Pink (#ff1493)</strong>
            - URL parameter highlights (from search bar or URL)
          </li>
          <li>
            <strong style="background-color: #ffff00; color: black; padding: 2px 4px;">Yellow (#ffff00)</strong>
            - Table search highlights (when searching within a specific table)
          </li>
        </ul>

        <p>
          <strong>Note:</strong> Highlight patterns are stored in the URL's <code>?highlight=</code> parameter,
          making them shareable via links.
        </p>

        <h4 id="searchOptions">
          Search Options
        </h4>
        <p>
          The actions menu at the end of the search bar has options for the current search:
        </p>
        <ul class="mb-4">
          <li><strong>Skip Cache</strong> - Ignore cached results and query the integrations again</li>
          <li><strong>Skip Children</strong> - Only query the indicators you entered, not the indicators found within their results</li>
          <li><strong>Download Report</strong> - Download a report of the current results</li>
          <li><strong>Copy Share Link</strong> - Copy a link to this search to the clipboard</li>
        </ul>

        <h4 id="views">
          Views
        </h4>
        <p>
          A view is a saved selection of integrations.
          Select the integrations you want to query in the integration panel on the left and save them as a view.
          Choosing a view selects those integrations again.
          Views can be shared with other users and roles, and are managed on the
          <a
            class="no-decoration"
            href="settings#views">settings page</a>.
        </p>

        <h4 id="tags">
          Tags
        </h4>
        <p>
          Tags entered next to the search bar are saved with each search in the
          <a
            class="no-decoration"
            href="history">history</a>,
          where they can be searched.
        </p>

        <h4 id="shortcuts">
          Keyboard Shortcuts
        </h4>
        <p>
          Press <code>?</code> on any page to see the list of keyboard shortcuts.
        </p>

        <hr class="w-100 my-4">

        <h3 id="dateInputs">
          <v-icon
            icon="mdi-calendar"
            class="me-2" />
          Dates
        </h3>
        <p>
          The date fields displayed under the search bar are used to fill
          in placeholder values within
          <a
            @click="openView('linkgroups')"
            class="no-decoration cursor-pointer">links</a>.
        </p>
        <p>
          Relative dates and optional snapping are supported using the
          Splunk syntax:
        </p>
        <ul class="mb-4">
          <li>
            Begin the string with a plus (+) or minus (-) to indicate the offset from
            the current time.
          </li>
          <li>
            Define the time amount with a number and a unit.
            The supported time units are:
            <ul class="mb-4">
              <li>
                <strong>second:</strong> s, sec, secs, second, seconds
              </li>
              <li>
                <strong>minute:</strong> m, min, mins, minute, minutes
              </li>
              <li>
                <strong>hour:</strong> h, hr, hrs, hour, hours
              </li>
              <li>
                <strong>day:</strong> d, day, days
              </li>
              <li>
                <strong>week:</strong> w, week, weeks
              </li>
              <li>
                <strong>month:</strong> M, mon, mons, month, months
              </li>
              <li>
                <strong>quarter:</strong> q, qtr, qtrs, quarter, quarters
              </li>
              <li>
                <strong>year:</strong> y, yr, yrs, year, years
              </li>
            </ul>
          </li>
          <li>
            Optionally, specify a "snap to" time unit that indicates the nearest
            or latest time to which the time amount rounds down. Separate the time
            amount from the "snap to" time unit with an "@" character.
          </li>
        </ul>

        <hr class="w-100 my-4">

        <h3 id="history">
          <v-icon
            icon="mdi-history"
            class="me-2" />
          History
        </h3>
        <p>
          The history page lists the searches that have been issued, with the time, indicator, iType,
          tags, view, number of results, and how long each took.
          You can repeat a search or delete it from the history.
          Administrators can see the history of all users.
        </p>

        <hr class="w-100 my-4">

        <h3 id="stats">
          <v-icon
            icon="mdi-chart-bar"
            class="me-2" />
          Stats
        </h3>
        <p>
          The stats page shows how many lookups each integration and each iType has handled,
          how many were answered from the cache or directly from the integration,
          how many failed, and the recent average response times.
        </p>
      </div> <!-- /general -->

      <!-- integrations -->
      <div v-if="visibleTab === 'integrations'">
        <h3>
          <v-icon
            icon="mdi-key"
            class="me-2" />
          Integrations
        </h3>
        <p>
          You must use the integrations section of the
          <a
            class="no-decoration"
            href="settings#integrations">settings page</a>
          to configure your integrations.
          Most integrations require API keys (and some require more data) in order to use them.
          Integrations are configured per user, not per Cont3xt application.
          Therefore <strong>every user must update their integration settings for the application to work as intended.</strong>
          Alternatively, it is possible to set keys globally in the config file (<code>cont3xt.ini</code>).
          In that case the integration is shown as a shared account (<v-icon icon="mdi-earth" />).
          This method is not recommended as some integrations have a maximum number of API requests
          and this could burn through them quickly if you have many users.
        </p>
        <p>
          Each integration shows its status:
        </p>
        <ul class="mb-4">
          <li><v-icon icon="mdi-key-alert-outline" /> <strong>Needs key</strong> - Requires credentials that have not been configured</li>
          <li><v-icon icon="mdi-check-circle" /> <strong>Configured</strong> - Configured with your credentials</li>
          <li><v-icon icon="mdi-earth" /> <strong>Shared account</strong> - Configured globally by your administrator. Fill in the settings to use your own account instead</li>
          <li><v-icon icon="mdi-key-alert" /> <strong>Partial key</strong> - Some but not all of the credential settings are filled in</li>
          <li><v-icon icon="mdi-key-outline" /> <strong>Optional key</strong> - Works without credentials, but a key may allow higher limits or more data</li>
          <li><v-icon icon="mdi-check" /> <strong>No key needed</strong> - Ready to use</li>
          <li><v-icon icon="mdi-cancel" /> <strong>Disabled</strong> - You have disabled this integration</li>
          <li><v-icon icon="mdi-lock" /> <strong>Locked</strong> - Locked by your administrator (see below)</li>
        </ul>
        <p>
          Expand an integration to fill in its settings.
          Check the disabled checkbox to disable an integration.
          Disabled integrations will not show up in the integrations panel on the main Cont3xt page
          and no API requests will ever be issued for these integrations.
        </p>
        <p>
          The Raw Edit button lets you edit all of your integration settings at once in INI format.
        </p>
        <p>
          The home (<v-icon icon="mdi-home" />) button navigates to the home page
          of the integration (if applicable). This helps provide documentation and understanding
          for users who might not be familiar with the integration.
        </p>
        <p>
          Use the search bar to search for integrations by name.
        </p>
        <p>
          An administrator can lock (<v-icon icon="mdi-lock" />) integrations in the configuration file.
          Under the integration section, set <code>locked = true</code> to lock the integration.
          Locked integrations use the globally configured settings (see <v-icon icon="mdi-earth" /> above).
          Users cannot update locked integrations.
          Any previously configured settings for locked integrations will be ignored in favor of the global configuration.
        </p>
      </div> <!-- /integrations -->

      <!-- overviews -->
      <div v-if="visibleTab === 'overviews'">
        <!-- this page should be updated if the card format section of descriptions.txt is changed -->
        <h3>
          <v-icon
            class="me-2"
            icon="mdi-file" />
          Overviews
        </h3>

        <p>Overviews let you see all of your favorite fields in one place!</p>

        <p>
          You can use one of the provided system defaults or <a
            class="no-decoration"
            href="settings#overviews">create your own</a>!
        </p>

        <p>An <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />itype</span>'s selected default Overview will be the first thing displayed in the card panel when a search is executed.</p>

        <p>
          Change your <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />itype</span> defaults by pressing the <v-icon
            icon="mdi-star"
            class="text-warning" /> icons on either the <a
              class="no-decoration"
              href="settings#overviews">Overview Settings</a> page or the
          <v-btn
            size="small"
            color="secondary"
            flat
            disabled>
            <v-icon
              icon="mdi-file"
              class="me-1" /> Overview Selector <v-icon
                icon="mdi-menu-down"
                class="ms-1" />
          </v-btn> during a search.
        </p>

        <p>Overview fields will appear whenever the integration and data necessary to render them is available.</p>
        <hr class="w-100">
        <h5>Configuring Existing Fields</h5>
        <p>Simply provide the integration the field is from and the label of the field.</p>

        <h5>Configuring Custom Fields</h5>
        <p>Set the integration name and field as <code>Custom</code> to create a custom field. This will open a JSON-edit box for custom configuration... use the following format:</p>

        <h6>JSON Custom Field Format</h6>
        <ul>
          <li><strong>"label"</strong>: the field label to show the user</li>
          <li><strong>"field"</strong>: the path (it can have dots) to the data for the field, if not set the field is the same as <code>"label"</code>. For <span class="text-success">"table"</span> type this will be the path to the object array.</li>
          <li><strong class="text-secondary">"path"</strong>: alternative to field, this is the field path pre-separated into a string array (eg. <code>"field": "foo.bar"</code> is equivalent to <code>"path": ["foo", "bar"]</code>)</li>
          <li>
            <strong>"type"</strong>: specify the type of display, default is <span class="text-success">"string"</span>
            <ul>
              <li><span class="text-success">"string"</span>: display as a regular string</li>
              <li><span class="text-success">"url"</span>: a url that should be made clickable</li>
              <li><span class="text-success">"externalLink"</span>: a button that leads out to an external link</li>
              <li><span class="text-success">"table"</span>: the <code>"field"</code> property will point to an array of objects, this must have a <code>"fields"</code> property</li>
              <li><span class="text-success">"array"</span>: the <code>"field"</code> property will point to an array, display 1 item per line unless <code>"join"</code> is true</li>
              <li><span class="text-success">"json"</span>: display raw json</li>
              <li><span class="text-success">"date"</span>: a date value</li>
              <li><span class="text-success">"ms"</span>: a ms time value</li>
              <li><span class="text-success">"seconds"</span>: a second time value</li>
              <li><span class="text-success">"dnsRecords"</span>: display of non-A/AAAA dns records (for use with DNS integration; see below <i>Examples</i>)</li>
            </ul>
          </li>
          <li>
            <strong>"fields"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: the list of fields to create columns for, same format as this
          </li>
          <li><strong>"defang"</strong>: when true defang the string, change "http" to "hXXp" and change "." to "[.]"</li>
          <li>
            <strong>"pivot"</strong> <c3-badge variant="primary">
              element-of: table
            </c3-badge>: when true this field should be added to action menu for table entry that you can replace query with
          </li>
          <li>
            <strong>"join"</strong> <c3-badge variant="success">
              type: array
            </c3-badge>: display on one line with this value as the separator (eg. <code>", "</code>)
          </li>
          <li>
            <strong>"fieldRoot"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: the path (it can have dots) from each object in the array to its desired field. Effectively maps the root array of objects to an array of values/sub-objects.
          </li>
          <li>
            <strong class="text-secondary">"fieldRootPath"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: alternative to fieldRoot, this is the fieldRoot path pre-separated into a string array (eg. <code>"fieldRoot": "foo.bar"</code> is equivalent to <code>"fieldRootPath": ["foo", "bar"]</code>)
          </li>
          <li>
            <strong>"filterEmpty"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: removes empty (nullish & empty string/array) rows/elements when true (default is true)
          </li>
          <li>
            <strong>"defaultSortField"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: sorts the rows by this field
          </li>
          <li>
            <strong>"defaultSortDirection"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: with <code>"defaultSortField"</code>, sorts the rows in this direction (<code>"asc"</code> or <code>"desc"</code>)
          </li>
          <li>
            <strong>"altText"</strong> <c3-badge variant="success">
              type: externalLink
            </c3-badge>: optional text to be displayed in tooltip instead of URL
          </li>
          <li>
            <strong>"noSearch"</strong> <c3-badge variant="primary">
              element-of: table
            </c3-badge>: boolean to turn off search-ability of a column, default false (but true for <span class="text-success">"externalLink"</span> types)
          </li>
          <li><strong>"postProcess"</strong>: array of <span class="text-info cursor-help"><html-tooltip :html="postProcessorTip" />postProcessors</span> to modify the data value</li>
        </ul>
        <h6>JSON Custom Field Shorthand</h6>
        <p>Instead of an object, you can provide a single string to be used as both the <code>"label"</code> and <code>"field"</code>.</p>

        <p class="ma-0">
          so
        </p>
        <textarea
          class="w-50"
          :value="overviewShorthandExample"
          :disabled="true"
          size="sm"
          rows="1" />
        <p class="ma-0">
          is equivalent to:
        </p>
        <textarea
          class="w-50"
          :value="JSON.stringify(overviewShorthandExampleExpanded, undefined, 2)"
          :disabled="true"
          size="sm"
          rows="4" />

        <hr class="w-100">
        <h6>Examples</h6>

        <p>Here are some field configurations to give you inspiration!</p>

        <div
          v-for="({ config, rows }, i) in overviewCustomConfigExamples"
          :key="i">
          <p class="ma-0">
            {{ exampleDescriptions[i] }}
          </p>
          <textarea
            class="w-50"
            :value="JSON.stringify(config, undefined, 2)"
            :disabled="true"
            size="sm"
            :rows="rows" />
        </div>
      </div> <!-- /overviews -->

      <!-- linkgroups -->
      <div v-if="visibleTab === 'linkgroups'">
        <h3>
          <v-icon
            icon="mdi-link"
            class="me-2" />
          Link Groups
        </h3>
        <p>
          Create links to pivot into different tools!
          Link groups can be configured on the settings page and are
          displayed on the right of the Cont3xt results.
        </p>
        <p class="mb-0">
          Use placeholder values in your links that will be filled in with
          the data from the Cont3xt results. Updating the
          <a
            @click="openView('general')"
            class="no-decoration cursor-pointer">date fields</a>
          updates the date placeholder values in the links.
        </p>
        <dl class="dl-horizontal">
          <dt>${indicator}</dt>
          <dd>Your search query (will be refanged)</dd>
          <dt>${type}</dt>
          <dd>The search type (ip, url, etc)</dd>
          <dt>${numDays}</dt>
          <dd>The number of days between the "Start" and "End" inputs</dd>
          <dt>${numHours}</dt>
          <dd>The number of hours between the "Start" and "End" inputs</dd>
          <dt>${endTS}</dt>
          <dd>The end date timestamp defined in the "End" input (YYYY-MM-DDTHH:mm:ssZ)</dd>
          <dt>${startTS}</dt>
          <dd>The start date timestamp defined in the "Start" input (YYYY-MM-DDTHH:mm:ssZ)</dd>
          <dt>${endDate}</dt>
          <dd>The end date defined in the "End" input (YYYY-MM-DD)</dd>
          <dt>${startDate}</dt>
          <dd>The start date defined in the "Start" input (YYYY-MM-DD)</dd>
          <dt>${endEpoch}</dt>
          <dd>The end date timestamp since epoch (in seconds) defined in the "End" input</dd>
          <dt>${startEpoch}</dt>
          <dd>The start date timestamp since epoch (in seconds) defined in the "Start" input</dd>
          <dt>${endSplunk}</dt>
          <dd>The end date timestamp defined in the "End" input (MM/DD/YYYY:HH:mm:ss)</dd>
          <dt>${startSplunk}</dt>
          <dd>The start date timestamp defined in the "Start" input (MM/DD/YYYY:HH:mm:ss)</dd>
          <dt>${start|end, ...}</dt>
          <dd>
            You can format dates in links. Use <code>start</code> or <code>end</code> to format the date. <strong>(see JSON Rules below)</strong>
            <p class="m-0">
              <strong class="text-info">format</strong>
              The date format that you want to use, in your browser's timezone. Defaults to "YYYY-MM-DD"
            </p>
            <p class="m-0">
              <strong class="text-info">timeSnap</strong>
              Optional time snap to relatively adjust the date/time. Default is empty. (eg. "+1d" for 1 day later, "-1w" for 1 week ago, etc.)
            </p>
            <p class="m-0">
              <strong>Examples (browser in UTC):</strong>
              <br>
              <code>${start,{"format":"YYYY-MM-DD"}}</code> = 2024-01-01
              <br>
              <code>${end,{"format":"YYYY-MM-DDTHH:mm:ssZ"}}</code> = 2024-01-01T00:00:00+00:00
              <br>
              <code>${start,{"format":"DD.MM.YYYY","timeSnap":"+1w"}}</code> = 08.01.2024
            </p>
          </dd>
          <dt>${array, ...}</dt>
          <dd>
            <div class="ma-0">
              You can create arrays of values in links. Arrays are special and include a lot of customization.
              <ul class="ma-0">
                <li>Do not include spaces in your array options JSON</li>
                <li>Escape double quotes with a backslash <code>\"</code></li>
                <li>Escape backslashes with a backslash <code>\\</code></li>
                <li>JSON keys must be double quoted</li>
                <li>JSON values must be double quoted</li>
                <li>JSON values must be strings</li>
                <li>JSON values must be comma separated</li>
                <li>There must be a comma (<code>,</code>) separating the <code>array</code> keyword and the array options JSON</li>
                <li>If the array options JSON cannot be parsed, the placeholder is removed from the link. Open the browser's development console to see exactly where the JSON can't be parsed.</li>
              </ul>
            </div>
            <p class="ma-0">
              <strong class="text-info">iType<sup>*</sup></strong>
              Which iType values to include in the array. REQUIRED (ip, domain, url, email, hash, phone, text)
            </p>
            <p class="ma-0">
              <strong class="text-info">include</strong>
              "all" or "top". "all" = all values of the specified iType. "top" = top level values of the specified iType. Defaults to "all"
            </p>
            <p class="ma-0">
              <strong class="text-info">sep</strong>
              Separator between values. Defaults to comma (",")
            </p>
            <p class="ma-0">
              <strong class="text-info">quote</strong>
              Quote character to wrap values. Defaults to none ("")
            </p>
            <p class="ma-0">
              <strong>Examples:</strong>
              <br>
              <code>${array,{"iType":"ip"}}</code> = 10.0.0.1,10.0.0.2,10.0.0.3
              <br>
              <code>${array,{"iType":"ip","include":"top","sep":" OR ","quote":"\""}}</code> = "10.0.0.1" OR "10.0.0.2"
              <br>
              <code>${array,{"iType":"domain","include":"all","sep":"|","quote":"'"}}</code> = 'example.com'|'test.org'|'arkime.com'
            </p>
          </dd>
        </dl>

        <h5>JSON Rules</h5>
        <p class="mb-0">
          JSON is used to format the date and array options in the links.
          The JSON must be valid and follow these rules:
        </p>
        <ul>
          <li>Do not include spaces in your array options JSON</li>
          <li>Escape double quotes with a backslash <code>\"</code></li>
          <li>Escape backslashes with a backslash <code>\\</code></li>
          <li>JSON keys must be double quoted</li>
          <li>JSON values must be double quoted</li>
          <li>JSON values must be strings</li>
          <li>JSON values must be comma separated</li>
          <li>There must be a comma (<code>,</code>) separating the <code>array</code> keyword and the array options JSON</li>
          <li>If the array options JSON cannot be parsed, the placeholder is removed from the link. Open the browser's development console to see exactly where the JSON can't be parsed.</li>
        </ul>

        <h5>Examples</h5>
        <div class="mt-1">
          <pre>https://othertool.com?q=${indicator}&startTime=${startTS}</pre>
          <pre>https://tooly.com?test=${array,{"iType":"ip"}}&stop=${endSplunk}</pre>
          <pre>https://toolymctoolface.com?start=${start,{"format":"YY-MM-DD"}}&stop=${end,{"format":"DD/MM/YYYY","timeSnap":"-1d"}}</pre>
        </div>
      </div> <!-- /linkgroups -->
    </v-col>
  </v-row>
</template>

<script>
import helpPage from './helpPage.js';

export default {
  name: 'Cont3xtHelpEn',
  mixins: [helpPage],
  data () {
    return {
      tabTitles: {
        general: 'General',
        integrations: 'Integrations',
        overviews: 'Overviews',
        linkgroups: 'Link Groups'
      },
      itypeTip: 'Indicator type (<code>domain</code>, <code>ip</code>, <code>url</code>, <code>email</code>, <code>phone</code>, <code>hash</code>, or <code>text</code>)',
      postProcessorTip: 'See <code>cont3xt/descriptions.txt</code> on the <a class="no-decoration" href="https://github.com/arkime/arkime">Arkime GitHub</a> for more info',
      // one for each of the examples in helpPage.js, in the same order
      exampleDescriptions: [
        'DNS records',
        'Shodan Tags array',
        'URL Scan report link',
        'Censys Services table'
      ]
    };
  }
};
</script>
