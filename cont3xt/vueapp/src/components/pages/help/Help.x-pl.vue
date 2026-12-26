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
          Inkslay
        </h3>
        <p>
          <a
            class="no-decoration"
            href="https://arkime.com"><v-icon
              icon="mdi-home"
              class="mr-1" />Arkime Omehay</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/faq"><v-icon
              icon="mdi-frequently-asked-questions"
              class="mr-1" />FAQ</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/learn"><v-icon
              icon="mdi-book-open-variant"
              class="mr-1" />Ocsday</a> |
          <a
            class="no-decoration"
            href="https://github.com/arkime/arkime"><v-icon
              icon="mdi-github"
              class="mr-1" />GitHub</a> |
          <a
            class="no-decoration"
            href="https://slackinvite.arkime.com/"><v-icon
              icon="mdi-slack"
              class="mr-1" />Oinjay usway onway Slack</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/sponsor"><v-icon
              icon="mdi-heart-outline"
              class="mr-1" />Onsorspay Arkime</a>
        </p>

        <hr class="w-100 my-4">

        <h3 id="search">
          <v-icon
            icon="mdi-magnify"
            class="me-2" />
          Earchsay
        </h3>
        <p>
          Cont3xt's earchsay arbay allowsway ouyay otay earchsay orfay indicatorsway acrossway ouryay onfiguredcay
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">integrationsway</a>
          andway ighlighthay ecificspay atternspay ithinway ethay esultsray.
        </p>

        <h4 id="searchModes">
          Earchsay Odesmay
        </h4>
        <p>
          Ickclay ethay iconway uttonbay inway ethay earchsay arbay otay itchsway etweenbay otway odesmay:
        </p>
        <ul class="mb-4">
          <li>
            <v-icon icon="mdi-magnify" /> <strong>Ueryqay Odemay</strong> - Earchsay orfay indicatorsway acrossway ouryay onfiguredcay integrationsway
          </li>
          <li>
            <v-icon icon="mdi-marker" /> <strong>Ighlighthay Odemay</strong> - Etsay atternspay otay ighlighthay ithinway integrationway esultsray
          </li>
        </ul>

        <h4 id="queryMode">
          Ueryqay Odemay
        </h4>
        <p>
          Enterway anway indicatorway (IP addressway, omainday, ashhay, etcway.) andway esspray Enterway orway ickclay ethay earchsay uttonbay otay ueryqay ouryay onfiguredcay
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">integrationsway</a>.
          Esultsray illway ebay isplayedday inway integrationway ardscay andway ethay overviewway anelpay.
        </p>

        <h4 id="highlightMode">
          Ighlighthay Odemay
        </h4>
        <p>
          Ighlighthay odemay allowsway ouyay otay isuallyvay arkmay ecificspay eywordskay orway atternspay ithinway ouryay earchsay esultsray.
          Ighlightshay appearway ithway a <strong style="background-color: #ff1493; color: white; padding: 2px 4px;">inkpay ackgroundbay</strong>
          andway updateway automaticallyway asway ouyay etypay.
        </p>

        <h5>Atternpay Estypay</h5>
        <p><strong>Ainplay Eywordskay:</strong></p>
        <ul class="mb-4">
          <li>Enterway ommacay-eparatedsay eywordskay: <code>malware,trojan,suspicious</code></li>
          <li>Atchesmay areway asecay-insensitiveway</li>
          <li>Ecialspay egexray aracterschay areway automaticallyway escapedway</li>
        </ul>

        <p><strong>Egexray Atternspay:</strong></p>
        <ul class="mb-4">
          <li>Useway <code>/pattern/flags</code> ormatfay: <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li>Alternativeway axsyntay: <code>regex:/pattern/flags</code></li>
          <li>
            Ommoncay agsflay:
            <ul>
              <li><code>g</code> - obalglay (indfay allway atchesmay)</li>
              <li><code>i</code> - asecay-insensitiveway</li>
              <li><code>m</code> - ultilinemay</li>
              <li><code>s</code> - dotAll (. atchesmay ewlinesnay)</li>
            </ul>
          </li>
          <li><strong>Otenay:</strong> Ommascay annotcay ebay usedway insideway egexray atternspay asway eythay areway usedway otay eparatesay ultiplemay atternspay</li>
        </ul>

        <h5>Examplesway</h5>
        <ul class="mb-4">
          <li><strong>Ighlighthay IP addressesway:</strong> <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li><strong>Ighlighthay errorsway:</strong> <code>/ERROR|WARN/i</code></li>
          <li><strong>Ighlighthay emailway addressesway:</strong> <code>/[\w._%+-]+@[\w.-]+\.[A-Za-z]{2,}/gi</code></li>
          <li><strong>Ighlighthay CVE Idsway:</strong> <code>/CVE-\d{4}-\d+/gi</code></li>
          <li><strong>Ixmay eywordskay andway egexray:</strong> <code>suspicious,/port \d+/gi</code></li>
        </ul>

        <h5>Ighlighthay Olorscay</h5>
        <ul class="mb-4">
          <li>
            <strong style="background-color: #ff1493; color: white; padding: 2px 4px;">Inkpay (#ff1493)</strong>
            - URL arameterpay ighlightshay (omfray earchsay arbay orway URL)
          </li>
          <li>
            <strong style="background-color: #ffff00; color: black; padding: 2px 4px;">Ellowyay (#ffff00)</strong>
            - Abletay earchsay ighlightshay (enwhay earchingsay ithinway a ecificspay abletay)
          </li>
        </ul>

        <p>
          <strong>Otenay:</strong> Ighlighthay atternspay areway oredstay inway ethay URL's <code>?highlight=</code> arameterpay,
          akingmay emthay areableshay iavay inkslay.
        </p>

        <h4 id="searchOptions">
          Earchsay Optionsway
        </h4>
        <p>
          Ethay actionsway enumay atway ethay endway ofway ethay earchsay arbay ashay optionsway orfay ethay urrentcay earchsay:
        </p>
        <ul class="mb-4">
          <li><strong>Ipskay Achecay</strong> - Ignoreway achedcay esultsray andway ueryqay ethay integrationsway againway</li>
          <li><strong>Ipskay Ildrenchay</strong> - Onlyway ueryqay ethay indicatorsway ouyay enteredway, otnay ethay indicatorsway oundfay ithinway eirthay esultsray</li>
          <li><strong>Ownloadday Eportray</strong> - Ownloadday a eportray ofway ethay urrentcay esultsray</li>
          <li><strong>Opycay Areshay Inklay</strong> - Opycay a inklay otay isthay earchsay otay ethay ipboardclay</li>
        </ul>

        <h4 id="views">
          Iewsvay
        </h4>
        <p>
          A iewvay isway a avedsay electionsay ofway integrationsway.
          Electsay ethay integrationsway ouyay antway otay ueryqay inway ethay integrationway anelpay onway ethay eftlay andway avesay emthay asway a iewvay.
          Oosingchay a iewvay electssay osethay integrationsway againway.
          Iewsvay ancay ebay aredshay ithway otherway usersway andway olesray, andway areway anagedmay onway ethay
          <a
            class="no-decoration"
            href="settings#views">ettingssay agepay</a>.
        </p>

        <h4 id="tags">
          Agstay
        </h4>
        <p>
          Agstay enteredway extnay otay ethay earchsay arbay areway avedsay ithway eachway earchsay inway ethay
          <a
            class="no-decoration"
            href="history">istoryhay</a>,
          erewhay eythay ancay ebay earchedsay.
        </p>

        <h4 id="shortcuts">
          Eyboardkay Ortcutsshay
        </h4>
        <p>
          Esspray <code>?</code> onway anyway agepay otay eesay ethay istlay ofway eyboardkay ortcutsshay.
        </p>

        <hr class="w-100 my-4">

        <h3 id="dateInputs">
          <v-icon
            icon="mdi-calendar"
            class="me-2" />
          Atesday
        </h3>
        <p>
          Ethay ateday ieldsfay isplayedday underway ethay earchsay arbay areway usedway otay illfay
          inway aceholderplay aluesvay ithinway
          <a
            @click="openView('linkgroups')"
            class="no-decoration cursor-pointer">inkslay</a>.
        </p>
        <p>
          Elativeray atesday andway optionalway appingsnay areway upportedsay usingway ethay
          Splunk axsyntay:
        </p>
        <ul class="mb-4">
          <li>
            Eginbay ethay ingstray ithway a usplay (+) orway inusmay (-) otay indicateway ethay offsetway omfray
            ethay urrentcay imetay.
          </li>
          <li>
            Efineday ethay imetay amountway ithway a umbernay andway a unitway.
            Ethay upportedsay imetay unitsway areway:
            <ul class="mb-4">
              <li>
                <strong>econdsay:</strong> s, ecsay, ecssay, econdsay, econdssay
              </li>
              <li>
                <strong>inutemay:</strong> m, inmay, insmay, inutemay, inutesmay
              </li>
              <li>
                <strong>ourhay:</strong> h, hray, hrsay, ourhay, ourshay
              </li>
              <li>
                <strong>ayday:</strong> d, ayday, aysday
              </li>
              <li>
                <strong>eekway:</strong> w, eekway, eeksway
              </li>
              <li>
                <strong>onthmay:</strong> M, onmay, onsmay, onthmay, onthsmay
              </li>
              <li>
                <strong>uarterqay:</strong> q, qtray, qtrsay, uarterqay, uartersqay
              </li>
              <li>
                <strong>earyay:</strong> y, yray, yrsay, earyay, earsyay
              </li>
            </ul>
          </li>
          <li>
            Optionallyway, ecifyspay a "apsnay otay" imetay unitway atthay indicatesway ethay earestnay
            orway atestlay imetay otay ichwhay ethay imetay amountway oundsray ownday. Eparatesay ethay imetay
            amountway omfray ethay "apsnay otay" imetay unitway ithway anway "@" aracterchay.
          </li>
        </ul>

        <hr class="w-100 my-4">

        <h3 id="history">
          <v-icon
            icon="mdi-history"
            class="me-2" />
          Istoryhay
        </h3>
        <p>
          Ethay istoryhay agepay istslay ethay earchessay atthay avehay eenbay issuedway, ithway ethay imetay, indicatorway, iType,
          agstay, iewvay, umbernay ofway esultsray, andway owhay onglay eachway ooktay.
          Ouyay ancay epeatray a earchsay orway eleteday itway omfray ethay istoryhay.
          Administratorsway ancay eesay ethay istoryhay ofway allway usersway.
        </p>

        <hr class="w-100 my-4">

        <h3 id="stats">
          <v-icon
            icon="mdi-chart-bar"
            class="me-2" />
          Atsstay
        </h3>
        <p>
          Ethay atsstay agepay owsshay owhay anymay ookupslay eachway integrationway andway eachway iType ashay andledhay,
          owhay anymay ereway answeredway omfray ethay achecay orway irectlyday omfray ethay integrationway,
          owhay anymay ailedfay, andway ethay ecentray averageway esponseray imestay.
        </p>
      </div> <!-- /general -->

      <!-- integrations -->
      <div v-if="visibleTab === 'integrations'">
        <h3>
          <v-icon
            icon="mdi-key"
            class="me-2" />
          Integrationsway
        </h3>
        <p>
          Ouyay ustmay useway ethay integrationsway ectionsay ofway ethay
          <a
            class="no-decoration"
            href="settings#integrations">ettingssay agepay</a>
          otay onfigurecay ouryay integrationsway.
          Ostmay integrationsway equireray API eyskay (andway omesay equireray oremay ataday) inway orderway otay useway emthay.
          Integrationsway areway onfiguredcay erpay userway, otnay erpay Cont3xt applicationway.
          Ereforethay <strong>everyway userway ustmay updateway eirthay integrationway ettingssay orfay ethay applicationway otay orkway asway intendedway.</strong>
          Alternativelyway, itway isway ossiblepay otay etsay eyskay oballyglay inway ethay onfigcay ilefay (<code>cont3xt.ini</code>).
          Inway atthay asecay ethay integrationway isway ownshay asway a aredshay accountway (<v-icon icon="mdi-earth" />).
          Isthay ethodmay isway otnay ecommendedray asway omesay integrationsway avehay a aximummay umbernay ofway API equestsray
          andway isthay ouldcay urnbay oughthray emthay uicklyqay ifway ouyay avehay anymay usersway.
        </p>
        <p>
          Eachway integrationway owsshay itsway atusstay:
        </p>
        <ul class="mb-4">
          <li><v-icon icon="mdi-key-alert-outline" /> <strong>Eedsnay eykay</strong> - Equiresray edentialscray atthay avehay otnay eenbay onfiguredcay</li>
          <li><v-icon icon="mdi-check-circle" /> <strong>Onfiguredcay</strong> - Onfiguredcay ithway ouryay edentialscray</li>
          <li><v-icon icon="mdi-earth" /> <strong>Aredshay accountway</strong> - Onfiguredcay oballyglay byay ouryay administratorway. Illfay inway ethay ettingssay otay useway ouryay ownway accountway insteadway</li>
          <li><v-icon icon="mdi-key-alert" /> <strong>Artialpay eykay</strong> - Omesay utbay otnay allway ofway ethay edentialcray ettingssay areway illedfay inway</li>
          <li><v-icon icon="mdi-key-outline" /> <strong>Optionalway eykay</strong> - Orksway ithoutway edentialscray, utbay a eykay aymay allowway igherhay imitslay orway oremay ataday</li>
          <li><v-icon icon="mdi-check" /> <strong>Onay eykay eedednay</strong> - Eadyray otay useway</li>
          <li><v-icon icon="mdi-cancel" /> <strong>Isabledday</strong> - Ouyay avehay isabledday isthay integrationway</li>
          <li><v-icon icon="mdi-lock" /> <strong>Ockedlay</strong> - Ockedlay byay ouryay administratorway (eesay elowbay)</li>
        </ul>
        <p>
          Expandway anway integrationway otay illfay inway itsway ettingssay.
          Eckchay ethay isabledday eckboxchay otay isableday anway integrationway.
          Isabledday integrationsway illway otnay owshay upway inway ethay integrationsway anelpay onway ethay ainmay Cont3xt agepay
          andway onay API equestsray illway everway ebay issuedway orfay esethay integrationsway.
        </p>
        <p>
          Ethay Awray Editway uttonbay etslay ouyay editway allway ofway ouryay integrationway ettingssay atway onceway inway INI ormatfay.
        </p>
        <p>
          Ethay omehay (<v-icon icon="mdi-home" />) uttonbay avigatesnay otay ethay omehay agepay
          ofway ethay integrationway (ifway applicableway). Isthay elpshay ovidepray ocumentationday andway understandingway
          orfay usersway owhay ightmay otnay ebay amiliarfay ithway ethay integrationway.
        </p>
        <p>
          Useway ethay earchsay arbay otay earchsay orfay integrationsway byay amenay.
        </p>
        <p>
          Anway administratorway ancay ocklay (<v-icon icon="mdi-lock" />) integrationsway inway ethay onfigurationcay ilefay.
          Underway ethay integrationway ectionsay, etsay <code>locked = true</code> otay ocklay ethay integrationway.
          Ockedlay integrationsway useway ethay oballyglay onfiguredcay ettingssay (eesay <v-icon icon="mdi-earth" /> aboveway).
          Usersway annotcay updateway ockedlay integrationsway.
          Anyway eviouslypray onfiguredcay ettingssay orfay ockedlay integrationsway illway ebay ignoredway inway avorfay ofway ethay obalglay onfigurationcay.
        </p>
      </div> <!-- /integrations -->

      <!-- overviews -->
      <div v-if="visibleTab === 'overviews'">
        <!-- this page should be updated if the card format section of descriptions.txt is changed -->
        <h3>
          <v-icon
            class="me-2"
            icon="mdi-file" />
          Overviewsway
        </h3>

        <p>Overviewsway etlay ouyay eesay allway ofway ouryay avoritefay ieldsfay inway oneway aceplay!</p>

        <p>
          Ouyay ancay useway oneway ofway ethay ovidedpray emsystay efaultsday orway <a
            class="no-decoration"
            href="settings#overviews">eatecray ouryay ownway</a>!
        </p>

        <p>Anway <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />itypeway</span>'s electedsay efaultday Overviewway illway ebay ethay irstfay ingthay isplayedday inway ethay ardcay anelpay enwhay a earchsay isway executedway.</p>

        <p>
          Angechay ouryay <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />itypeway</span> efaultsday byay essingpray ethay <v-icon
            icon="mdi-star"
            class="text-warning" /> iconsway onway eitherway ethay <a
              class="no-decoration"
              href="settings#overviews">Overviewway Ettingssay</a> agepay orway ethay
          <v-btn
            size="small"
            color="secondary"
            flat
            disabled>
            <v-icon
              icon="mdi-file"
              class="me-1" /> Overviewway Electorsay <v-icon
                icon="mdi-menu-down"
                class="ms-1" />
          </v-btn> uringday a earchsay.
        </p>

        <p>Overviewway ieldsfay illway appearway eneverwhay ethay integrationway andway ataday ecessarynay otay enderray emthay isway availableway.</p>
        <hr class="w-100">
        <h5>Onfiguringcay Existingway Ieldsfay</h5>
        <p>Implysay ovidepray ethay integrationway ethay ieldfay isway omfray andway ethay abellay ofway ethay ieldfay.</p>

        <h5>Onfiguringcay Ustomcay Ieldsfay</h5>
        <p>Etsay ethay integrationway amenay andway ieldfay asway <code>Custom</code> otay eatecray a ustomcay ieldfay. Isthay illway openway a JSON-editway oxbay orfay ustomcay onfigurationcay... useway ethay ollowingfay ormatfay:</p>

        <h6>JSON Ustomcay Ieldfay Ormatfay</h6>
        <ul>
          <li><strong>"abellay"</strong>: ethay ieldfay abellay otay owshay ethay userway</li>
          <li><strong>"ieldfay"</strong>: ethay athpay (itway ancay avehay otsday) otay ethay ataday orfay ethay ieldfay, ifway otnay etsay ethay ieldfay isway ethay amesay asway <code>"label"</code>. Orfay <span class="text-success">"abletay"</span> etypay isthay illway ebay ethay athpay otay ethay objectway arrayway.</li>
          <li><strong class="text-secondary">"athpay"</strong>: alternativeway otay ieldfay, isthay isway ethay ieldfay athpay epray-eparatedsay intoway a ingstray arrayway (egway. <code>"field": "foo.bar"</code> isway equivalentway otay <code>"path": ["foo", "bar"]</code>)</li>
          <li>
            <strong>"etypay"</strong>: ecifyspay ethay etypay ofway isplayday, efaultday isway <span class="text-success">"ingstray"</span>
            <ul>
              <li><span class="text-success">"ingstray"</span>: isplayday asway a egularray ingstray</li>
              <li><span class="text-success">"urlway"</span>: a urlway atthay ouldshay ebay ademay ickableclay</li>
              <li><span class="text-success">"externalLink"</span>: a uttonbay atthay eadslay outway otay anway externalway inklay</li>
              <li><span class="text-success">"abletay"</span>: ethay <code>"field"</code> opertypray illway ointpay otay anway arrayway ofway objectsway, isthay ustmay avehay a <code>"fields"</code> opertypray</li>
              <li><span class="text-success">"arrayway"</span>: ethay <code>"field"</code> opertypray illway ointpay otay anway arrayway, isplayday 1 itemway erpay inelay unlessway <code>"join"</code> isway uetray</li>
              <li><span class="text-success">"onjsay"</span>: isplayday awray onjsay</li>
              <li><span class="text-success">"ateday"</span>: a ateday aluevay</li>
              <li><span class="text-success">"msay"</span>: a msay imetay aluevay</li>
              <li><span class="text-success">"econdssay"</span>: a econdsay imetay aluevay</li>
              <li><span class="text-success">"dnsRecords"</span>: isplayday ofway onnay-A/AAAA dnsay ecordsray (orfay useway ithway DNS integrationway; eesay elowbay <i>Examplesway</i>)</li>
            </ul>
          </li>
          <li>
            <strong>"ieldsfay"</strong> <c3-badge variant="success">
              etypay: abletay
            </c3-badge>: ethay istlay ofway ieldsfay otay eatecray olumnscay orfay, amesay ormatfay asway isthay
          </li>
          <li><strong>"efangday"</strong>: enwhay uetray efangday ethay ingstray, angechay "httpay" otay "hXXp" andway angechay "." otay "[.]"</li>
          <li>
            <strong>"ivotpay"</strong> <c3-badge variant="primary">
              elementway-ofway: abletay
            </c3-badge>: enwhay uetray isthay ieldfay ouldshay ebay addedway otay actionway enumay orfay abletay entryway atthay ouyay ancay eplaceray ueryqay ithway
          </li>
          <li>
            <strong>"oinjay"</strong> <c3-badge variant="success">
              etypay: arrayway
            </c3-badge>: isplayday onway oneway inelay ithway isthay aluevay asway ethay eparatorsay (egway. <code>", "</code>)
          </li>
          <li>
            <strong>"fieldRoot"</strong> <c3-badge variant="success">
              etypay: abletay/arrayway
            </c3-badge>: ethay athpay (itway ancay avehay otsday) omfray eachway objectway inway ethay arrayway otay itsway esiredday ieldfay. Effectivelyway apsmay ethay ootray arrayway ofway objectsway otay anway arrayway ofway aluesvay/ubsay-objectsway.
          </li>
          <li>
            <strong class="text-secondary">"fieldRootPath"</strong> <c3-badge variant="success">
              etypay: abletay/arrayway
            </c3-badge>: alternativeway otay fieldRoot, isthay isway ethay fieldRoot athpay epray-eparatedsay intoway a ingstray arrayway (egway. <code>"fieldRoot": "foo.bar"</code> isway equivalentway otay <code>"fieldRootPath": ["foo", "bar"]</code>)
          </li>
          <li>
            <strong>"filterEmpty"</strong> <c3-badge variant="success">
              etypay: abletay/arrayway
            </c3-badge>: emovesray emptyway (ullishnay & emptyway ingstray/arrayway) owsray/elementsway enwhay uetray (efaultday isway uetray)
          </li>
          <li>
            <strong>"defaultSortField"</strong> <c3-badge variant="success">
              etypay: abletay
            </c3-badge>: ortssay ethay owsray byay isthay ieldfay
          </li>
          <li>
            <strong>"defaultSortDirection"</strong> <c3-badge variant="success">
              etypay: abletay
            </c3-badge>: ithway <code>"defaultSortField"</code>, ortssay ethay owsray inway isthay irectionday (<code>"asc"</code> orway <code>"desc"</code>)
          </li>
          <li>
            <strong>"altText"</strong> <c3-badge variant="success">
              etypay: externalLink
            </c3-badge>: optionalway exttay otay ebay isplayedday inway ooltiptay insteadway ofway URL
          </li>
          <li>
            <strong>"noSearch"</strong> <c3-badge variant="primary">
              elementway-ofway: abletay
            </c3-badge>: ooleanbay otay urntay offway earchsay-abilityway ofway a olumncay, efaultday alsefay (utbay uetray orfay <span class="text-success">"externalLink"</span> estypay)
          </li>
          <li><strong>"postProcess"</strong>: arrayway ofway <span class="text-info cursor-help"><html-tooltip :html="postProcessorTip" />postProcessors</span> otay odifymay ethay ataday aluevay</li>
        </ul>
        <h6>JSON Ustomcay Ieldfay Orthandshay</h6>
        <p>Insteadway ofway anway objectway, ouyay ancay ovidepray a inglesay ingstray otay ebay usedway asway othbay ethay <code>"label"</code> andway <code>"field"</code>.</p>

        <p class="ma-0">
          osay
        </p>
        <textarea
          class="w-50"
          :value="overviewShorthandExample"
          :disabled="true"
          size="sm"
          rows="1" />
        <p class="ma-0">
          isway equivalentway otay:
        </p>
        <textarea
          class="w-50"
          :value="JSON.stringify(overviewShorthandExampleExpanded, undefined, 2)"
          :disabled="true"
          size="sm"
          rows="4" />

        <hr class="w-100">
        <h6>Examplesway</h6>

        <p>Erehay areway omesay ieldfay onfigurationscay otay ivegay ouyay inspirationway!</p>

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
          Inklay Oupsgray
        </h3>
        <p>
          Eatecray inkslay otay ivotpay intoway ifferentday oolstay!
          Inklay oupsgray ancay ebay onfiguredcay onway ethay ettingssay agepay andway areway
          isplayedday onway ethay ightray ofway ethay Cont3xt esultsray.
        </p>
        <p class="mb-0">
          Useway aceholderplay aluesvay inway ouryay inkslay atthay illway ebay illedfay inway ithway
          ethay ataday omfray ethay Cont3xt esultsray. Updatingway ethay
          <a
            @click="openView('general')"
            class="no-decoration cursor-pointer">ateday ieldsfay</a>
          updatesway ethay ateday aceholderplay aluesvay inway ethay inkslay.
        </p>
        <dl class="dl-horizontal">
          <dt>${indicator}</dt>
          <dd>Ouryay earchsay ueryqay (illway ebay efangedray)</dd>
          <dt>${type}</dt>
          <dd>Ethay earchsay etypay (ipway, urlway, etcway)</dd>
          <dt>${numDays}</dt>
          <dd>Ethay umbernay ofway aysday etweenbay ethay "Artstay" andway "Endway" inputsway</dd>
          <dt>${numHours}</dt>
          <dd>Ethay umbernay ofway ourshay etweenbay ethay "Artstay" andway "Endway" inputsway</dd>
          <dt>${endTS}</dt>
          <dd>Ethay endway ateday imestamptay efinedday inway ethay "Endway" inputway (YYYY-MM-DDTHH:mmay:ssZ)</dd>
          <dt>${startTS}</dt>
          <dd>Ethay artstay ateday imestamptay efinedday inway ethay "Artstay" inputway (YYYY-MM-DDTHH:mmay:ssZ)</dd>
          <dt>${endDate}</dt>
          <dd>Ethay endway ateday efinedday inway ethay "Endway" inputway (YYYY-MM-DD)</dd>
          <dt>${startDate}</dt>
          <dd>Ethay artstay ateday efinedday inway ethay "Artstay" inputway (YYYY-MM-DD)</dd>
          <dt>${endEpoch}</dt>
          <dd>Ethay endway ateday imestamptay incesay epochway (inway econdssay) efinedday inway ethay "Endway" inputway</dd>
          <dt>${startEpoch}</dt>
          <dd>Ethay artstay ateday imestamptay incesay epochway (inway econdssay) efinedday inway ethay "Artstay" inputway</dd>
          <dt>${endSplunk}</dt>
          <dd>Ethay endway ateday imestamptay efinedday inway ethay "Endway" inputway (MM/DD/YYYY:HH:mmay:ssay)</dd>
          <dt>${startSplunk}</dt>
          <dd>Ethay artstay ateday imestamptay efinedday inway ethay "Artstay" inputway (MM/DD/YYYY:HH:mmay:ssay)</dd>
          <dt>${start|end, ...}</dt>
          <dd>
            Ouyay ancay ormatfay atesday inway inkslay. Useway <code>start</code> orway <code>end</code> otay ormatfay ethay ateday. <strong>(eesay JSON Ulesray elowbay)</strong>
            <p class="m-0">
              <strong class="text-info">ormatfay</strong>
              Ethay ateday ormatfay atthay ouyay antway otay useway, inway ouryay owserbray's imezonetay. Efaultsday otay "YYYY-MM-DD"
            </p>
            <p class="m-0">
              <strong class="text-info">timeSnap</strong>
              Optionalway imetay apsnay otay elativelyray adjustway ethay ateday/imetay. Efaultday isway emptyway. (egway. "+1d" orfay 1 ayday aterlay, "-1w" orfay 1 eekway agoway, etcway.)
            </p>
            <p class="m-0">
              <strong>Examplesway (owserbray inway UTC):</strong>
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
              Ouyay ancay eatecray arraysway ofway aluesvay inway inkslay. Arraysway areway ecialspay andway includeway a otlay ofway ustomizationcay.
              <ul class="ma-0">
                <li>Oday otnay includeway acesspay inway ouryay arrayway optionsway JSON</li>
                <li>Escapeway oubleday uotesqay ithway a ackslashbay <code>\"</code></li>
                <li>Escapeway ackslashesbay ithway a ackslashbay <code>\\</code></li>
                <li>JSON eyskay ustmay ebay oubleday uotedqay</li>
                <li>JSON aluesvay ustmay ebay oubleday uotedqay</li>
                <li>JSON aluesvay ustmay ebay ingsstray</li>
                <li>JSON aluesvay ustmay ebay ommacay eparatedsay</li>
                <li>Erethay ustmay ebay a ommacay (<code>,</code>) eparatingsay ethay <code>array</code> eywordkay andway ethay arrayway optionsway JSON</li>
                <li>Ifway ethay arrayway optionsway JSON annotcay ebay arsedpay, ethay aceholderplay isway emovedray omfray ethay inklay. Openway ethay owserbray's evelopmentday onsolecay otay eesay exactlyway erewhay ethay JSON ancay't ebay arsedpay.</li>
              </ul>
            </div>
            <p class="ma-0">
              <strong class="text-info">iType<sup>*</sup></strong>
              Ichwhay iType aluesvay otay includeway inway ethay arrayway. REQUIRED (ipway, omainday, urlway, emailway, ashhay, onephay, exttay)
            </p>
            <p class="ma-0">
              <strong class="text-info">includeway</strong>
              "allway" orway "optay". "allway" = allway aluesvay ofway ethay ecifiedspay iType. "optay" = optay evellay aluesvay ofway ethay ecifiedspay iType. Efaultsday otay "allway"
            </p>
            <p class="ma-0">
              <strong class="text-info">epsay</strong>
              Eparatorsay etweenbay aluesvay. Efaultsday otay ommacay (",")
            </p>
            <p class="ma-0">
              <strong class="text-info">uoteqay</strong>
              Uoteqay aracterchay otay apwray aluesvay. Efaultsday otay onenay ("")
            </p>
            <p class="ma-0">
              <strong>Examplesway:</strong>
              <br>
              <code>${array,{"iType":"ip"}}</code> = 10.0.0.1,10.0.0.2,10.0.0.3
              <br>
              <code>${array,{"iType":"ip","include":"top","sep":" OR ","quote":"\""}}</code> = "10.0.0.1" OR "10.0.0.2"
              <br>
              <code>${array,{"iType":"domain","include":"all","sep":"|","quote":"'"}}</code> = 'exampleway.omcay'|'esttay.orgway'|'arkimeway.omcay'
            </p>
          </dd>
        </dl>

        <h5>JSON Ulesray</h5>
        <p class="mb-0">
          JSON isway usedway otay ormatfay ethay ateday andway arrayway optionsway inway ethay inkslay.
          Ethay JSON ustmay ebay alidvay andway ollowfay esethay ulesray:
        </p>
        <ul>
          <li>Oday otnay includeway acesspay inway ouryay arrayway optionsway JSON</li>
          <li>Escapeway oubleday uotesqay ithway a ackslashbay <code>\"</code></li>
          <li>Escapeway ackslashesbay ithway a ackslashbay <code>\\</code></li>
          <li>JSON eyskay ustmay ebay oubleday uotedqay</li>
          <li>JSON aluesvay ustmay ebay oubleday uotedqay</li>
          <li>JSON aluesvay ustmay ebay ingsstray</li>
          <li>JSON aluesvay ustmay ebay ommacay eparatedsay</li>
          <li>Erethay ustmay ebay a ommacay (<code>,</code>) eparatingsay ethay <code>array</code> eywordkay andway ethay arrayway optionsway JSON</li>
          <li>Ifway ethay arrayway optionsway JSON annotcay ebay arsedpay, ethay aceholderplay isway emovedray omfray ethay inklay. Openway ethay owserbray's evelopmentday onsolecay otay eesay exactlyway erewhay ethay JSON ancay't ebay arsedpay.</li>
        </ul>

        <h5>Examplesway</h5>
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
  name: 'Cont3xtHelpXPl',
  mixins: [helpPage],
  data () {
    return {
      tabTitles: {
        general: 'Eneralgay',
        integrations: 'Integrationsway',
        overviews: 'Overviewsway',
        linkgroups: 'Inklay Oupsgray'
      },
      itypeTip: 'Indicatorway etypay (<code>domain</code>, <code>ip</code>, <code>url</code>, <code>email</code>, <code>phone</code>, <code>hash</code>, orway <code>text</code>)',
      postProcessorTip: 'Eesay <code>cont3xt/descriptions.txt</code> onway ethay <a class="no-decoration" href="https://github.com/arkime/arkime">Arkime GitHub</a> orfay oremay infoway',
      // one for each of the examples in helpPage.js, in the same order
      exampleDescriptions: [
        'DNS ecordsray',
        'Shodan Agstay arrayway',
        'URL Anscay eportray inklay',
        'Censys Ervicessay abletay'
      ]
    };
  }
};
</script>
