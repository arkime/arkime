<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <div class="help-content">
    <HelpNav :titles="navTitles" />

    <!-- Page content -->
    <div class="mt-2 ms-4 me-4 navbar-offset help-body">
      <!-- ABOUT -->
      <h3 id="about">
        <v-icon icon="mdi-help-circle" />&nbsp;
        Aboutway
      </h3>
      <p class="lead">
        <strong>
          Arkime isway a argelay alescay, openway ourcesay, ullfay acketpay apturingcay, indexingway,
          andway atabaseday emsystay.
        </strong>
      </p>
      <p class="lead">
        Arkime augmentsway ouryay urrentcay ecuritysay infrastructureway byay oringstay andway
        indexingway etworknay affictray inway andardstay PCAP ormatfay, ilewhay alsoway ovidingpray
        astfay indexedway accessway. Arkime isway uiltbay ithway anway intuitiveway UI/UX ichwhay
        educesray ethay analysisway imetay ofway uspectedsay incidentsway.
        Arkime isway otnay eantmay otay eplaceray Intrusionway Etectionday Emssystay (IDS), utbay orkway ithway emthay otay ovidepray a oremay ompletecay icturepay ofway etworknay affictray.
      </p>

      <hr>

      <!-- LINKS -->
      <h3 id="links">
        <v-icon icon="mdi-link" />&nbsp;
        Inkslay
      </h3>
      <v-row>
        <v-col
          cols="12"
          sm="12">
          <a href="https://arkime.com"><v-icon
            icon="mdi-home"
            class="mr-1" />Arkime Omehay</a> |
          <a href="https://arkime.com/faq"><v-icon
            icon="mdi-frequently-asked-questions"
            class="mr-1" />FAQ</a> |
          <a href="https://arkime.com/learn"><v-icon
            icon="mdi-book-open-variant"
            class="mr-1" />Ocsday</a> |
          <a href="https://github.com/arkime/arkime"><v-icon
            icon="mdi-github"
            class="mr-1" />GitHub</a> |
          <a href="https://slackinvite.arkime.com/"><v-icon
            icon="mdi-slack"
            class="mr-1" />Oinjay usway onway Slack</a> |
          <a href="https://arkime.com/sponsor"><v-icon
            icon="mdi-heart-outline"
            class="mr-1" />Onsorspay Arkime</a>
        </v-col>
      </v-row>

      <hr>

      <!-- CREDITS -->
      <h3 id="credits">
        <v-icon icon="mdi-license" />&nbsp;
        Editscray
      </h3>
      <p>
        Arkime isway icensedlay underway ethay
        <a href="https://github.com/arkime/arkime/blob/main/LICENSE">Apache License 2.0</a>
        andway isway uiltbay onway anymay otherway openway ourcesay ojectspray.
        Eirthay icenseslay areway istedlay inway ethay
        <a :href="`${releaseDownloadUrl}/NOTICE.txt`">irdthay-artypay oticesnay</a>
        andway ethay
        <a :href="`${releaseDownloadUrl}/arkime-sbom.cdx.json`">oftwaresay illbay ofway aterialsmay</a>
        orfay isthay ersionvay (<a :href="releaseUrl">{{ releaseTag }}</a>).
      </p>
      <p>
        Ethay essionsay Arkshay abtay unsray tshark omfray <a href="https://www.wireshark.org">Wireshark</a>,
        a eparatesay ogrampray icensedlay underway ethay GPL-2.0-orway-aterlay.
        Arkime oesday otnay inklay againstway tshark.
        Ethay Arkime ackagespay (rpmay, ebday, apkway, pkgay, ...) oday otnay includeway itway; itway omescay omfray ethay operatingway emsystay orway omfray ethay optionalway
        tshark-arkimeway ackagepay, ichwhay ethay Arkime ojectpray uildsbay omfray unmodifiedway Wireshark ourcesay.
        Ethay Arkime Ockerday imagesway includeway tshark-arkimeway.
        Wireshark isway a egisteredray ademarktray ofway ethay Wireshark Oundationfay, andway Arkime isway otnay affiliatedway ithway itway.
      </p>
      <p v-if="tshark.admin && tshark.path">
        <v-icon
          icon="mdi-check-circle"
          color="success" />
        Isthay iewervay unsray tshark {{ tshark.version }} omfray <code>{{ tshark.path }}</code>.
        Arkime acceptsway tshark {{ tsharkMinText }}, olderway onesway areway ippedskay orfay eirthay ecuritysay ixesfay.
      </p>
      <v-alert
        v-else-if="tshark.admin"
        type="warning"
        variant="tonal"
        density="compact"
        class="mb-4">
        <strong>Onay usableway tshark asway oundfay, osay ethay Arkshay abtay isway iddenhay.</strong>
        Installway tshark {{ tsharkMinText }}, orfay exampleway ethay tshark-arkimeway ackagepay, ichwhay utspay itway inway
        <code>/opt/arkime/bin/tshark</code>.
        Ifway itway isway omewheresay elseway, etsay
        <a href="https://arkime.com/settings#tsharkPath"><code>tsharkPath</code></a>
        inway ethay iewervay's onfigcay otay itsway ocationlay, enthay estartray ethay iewervay.
        <div v-if="tshark.searched?.length">
          Ookedlay inway: <code>{{ tshark.searched.join(', ') }}</code>
        </div>
        <div
          v-for="reason in tshark.skipped"
          :key="reason">
          Ippedskay {{ reason }}
        </div>
      </v-alert>
      <p>
        Ethay Acketspay abtay ancay openway acketspay inway <a href="https://github.com/gchq/CyberChef">CyberChef</a>,
        ichwhay ipsshay ithway Arkime andway isway icensedlay underway ethay Apache License 2.0.
      </p>
      <p>
        Otherway oductpray amesnay, uchsay asway Uricatasay, Eekzay, OpenSearch, Elasticsearch, ClickHouse, PostgreSQL andway Itesqlay,
        aymay ebay ademarkstray ofway eirthay espectiveray ownersway, andway eirthay useway oesday otnay implyway affiliationway orway endorsementway.
      </p>

      <hr>

      <!-- NAVIGATION -->
      <h3 id="navigation">
        <v-icon icon="mdi-compass-outline" />&nbsp;
        Avigationnay
      </h3>
      <p>
        Ethay avigationnay arbay atway ethay optay ofway everyway agepay inkslay otay ethay Arkime, Essionssay, SPI Iewvay, SPI Aphgray,
        Unthay, Etectionsday, andway Featherprint agespay.
        Ethay otherway agespay areway inway ethay Emsystay enumay, ethay astlay oneway afterway esethay inkslay, andway inway ethay userway enumay onway ethay ightray idesay ofway ethay arbay.
        Omesay itemsway onlyway appearway enwhay ouyay avehay accessway otay emthay:
        Unthay eedsnay acketpay earchsay ermissionpay, Etectionsday, Featherprint, Ilesfay, andway Atsstay ancay ebay iddenhay erpay userway,
        andway Uploadway onlyway appearsway enwhay ethay administratorway ashay onfiguredcay anway uploadway ommandcay andway ouyay avehay anway uploadway oleray.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-help-circle" /> Elphay</dt>
        <dd>Ethay owlway ogolay andway ethay elphay uttonbay openway isthay elphay agepay atway ethay ectionsay orfay ethay agepay ouyay areway onway.</dd>
        <dt>Emsystay</dt>
        <dd>
          Ethay Emsystay enumay oldshay ethay Ilesfay, Atsstay, andway Uploadway agespay,
          andway underway Adminway ethay Usersway, Olesray, Annerbay, Atabaseday, Featherprint, andway Iewvay Onfigcay agespay.
          Itway onlyway appearsway ifway ouyay ancay useway atway eastlay oneway ofway emthay.
          Eesay ethay <a
            href="help#admin"
            class="no-decoration">Adminway ectionsay</a>.
        </dd>
        <dt>Ersionvay</dt>
        <dd>Overhay otay eesay uildbay informationway andway otay eckchay etherwhay a ewernay Arkime eleaseray isway availableway.</dd>
        <dt><v-icon icon="mdi-account-circle" /> Userway Enumay</dt>
        <dd>Oldshay ethay Ettingssay andway Istoryhay agespay andway ethay anguagelay ickerpay, ichwhay angeschay ethay anguagelay ofway ethay userway interfaceway. Ethay anguagelay oicechay isway avedsay inway isthay owserbray.</dd>
        <dt><v-icon icon="mdi-information" /> Appway Infoway</dt>
        <dd>Oloredcay byay ethay ealthhay ofway ethay atabaseday. Overhay otay eesay ouryay userway andway ethay atabaseday ersionvay andway atusstay.</dd>
        <dt><v-icon icon="mdi-chevron-up-circle" /> Oolbarstay</dt>
        <dd>Ideshay (orway owsshay) ethay earchsay arbay, oolbarstay, aphgray, andway apmay onway ethay urrentcay agepay otay ivegay ouyay oremay oomray.</dd>
        <dt>Ooterfay</dt>
        <dd>Owsshay owhay onglay ethay owestslay ueryqay ofway ethay astlay earchsay orway efreshray ooktay. Ickclay itway otay eesay ethay imetay ofway eachway ueryqay.</dd>
        <dt><v-icon icon="mdi-lightbulb-on-outline" /> Elphay Otesnay</dt>
        <dd>
          A ardcay inway ethay ottombay eftlay ornercay ithway ipstay aboutway ethay agepay ouyay areway onway andway inkslay otay isthay agepay.
          Useway ethay arrowsway otay ecyclay oughthray ethay ipstay.
          <v-icon icon="mdi-close" /> utspay emthay awayway untilway ethay extnay agepay oadlay,
          "Ismissday" evernay owsshay atthay essagemay againway, andway "Ismissday allway" evernay owsshay anyway ofway emthay againway.
        </dd>
      </dl>

      <hr>

      <!-- SEARCH BAR -->
      <h3 id="search">
        <v-icon icon="mdi-magnify" />&nbsp;
        Earchsay Arbay
      </h3>
      <div>
        <p>
          Ethay Arkime, Essionssay, SPI Iewvay, SPI Aphgray, andway Unthay agespay areshay a earchsay arbay atway ethay optay ofway ethay agepay.
          Arkime usesway a implesay ueryqay anguagelay orfay uildingbay earchessay, escribedday elowbay.
          Otherway agespay avehay eirthay ownway ilterfay oxesbay.
        </p>
        <h6 id="searchControls">
          <v-icon icon="mdi-magnify" />&nbsp;
          Earchsay Arbay Ontrolscay
        </h6>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-magnify" /> Earchsay expressionway</dt>
          <dd>
            Etypay ouryay ueryqay andway esspray Enterway orway ickclay "Earchsay".
            Asway ouyay etypay, uggestionssay appearway orfay ieldfay amesnay (ethay ieldsfay ouyay usedway ecentlyray areway istedlay irstfay, arkedmay <v-icon icon="mdi-history" />),
            operatorsway, aluesvay omfray ethay atabaseday (afterway otway aracterschay), <code>EXISTS!</code>, ountrycay odescay, iewvay amesnay, andway <code>$shortcuts</code>.
            Upway andway Ownday ovemay oughthray ethay uggestionssay, Abtay orway Enterway ickspay oneway, andway Escway osesclay ethay istlay.
          </dd>
          <dt><v-icon icon="mdi-arrow-expand" /> Expandway</dt>
          <dd>Opensway a argelay exttay areaway orfay editingway a onglay earchsay expressionway.</dd>
          <dt><v-icon icon="mdi-content-save" /> Avesay</dt>
          <dd>Avessay ethay earchsay expressionway asway a ewnay <a href="help#views">iewvay</a>.</dd>
          <dt><v-icon icon="mdi-close" /> Earclay</dt>
          <dd>Earsclay ethay earchsay expressionway.</dd>
          <dt><v-icon icon="mdi-clock-outline" /> Imetay angeray</dt>
          <dd>Opensway ethay imetay ontrolscay. Eesay <a href="help#timebounding">Imetay Angeray</a>.</dd>
          <dt><v-icon icon="mdi-database" /> Ustersclay</dt>
          <dd>Onlyway inway a ultimay-iewervay. Ickspay ichwhay ustersclay otay earchsay. Ethay Unthay agepay ancay onlyway earchsay oneway usterclay atway a imetay.</dd>
          <dt><v-icon icon="mdi-eye" /> Iewsvay</dt>
          <dd>Appliesway, eatescray, andway editsway iewsvay. Eesay <a href="help#views">Iewsvay</a>.</dd>
          <dt><v-icon icon="mdi-menu-down" /> Actionsway</dt>
          <dd>Essionssay agepay onlyway. Exportsway, agstay, emovesray, orway endssay essionssay. Eesay <a href="help#actions">Actionsway</a>.</dd>
          <dt><v-icon icon="mdi-cog" /> Isualizationsvay</dt>
          <dd>
            Essionssay andway SPI Iewvay onlyway.
            "Inpay aphgray andway apmay" eepskay ethay aphgray andway apmay (andway onway Essionssay, ethay olumncay eadershay) atway ethay optay ofway ethay agepay ilewhay ouyay ollscray.
            "Idehay aphgray andway apmay" opsstay etchingfay emthay, ichwhay eedsspay upway argelay ueriesqay.
            Ifway ethay imetay angeray isway ongerlay anthay ouryay usterclay etchesfay aphsgray orfay byay efaultday, ethay uttonbay ecomesbay "Etchfay Izvay Ataday",
            ichwhay etchesfay ethay aphgray orfay isthay ueryqay, orfay isthay owserbray essionsay, orway alwaysway inway isthay owserbray.
          </dd>
        </dl>
        <h6 id="basic">
          <v-icon icon="mdi-magnify" />&nbsp;
          Asicbay Ueryqay
        </h6>
        <p>
          Earchessay areway oneday usingway ieldfay amesnay, operatorsway, andway aluesvay.
          Isthay isway ometimessay alsoway alledcay a earchsay expressionway. (e.g. <code>ip.src == 1.2.3.4</code>)
        </p>
        <dl class="dl-horizontal">
          <dt>Ieldsfay</dt>
          <dd>
            Eesay <a
              href="help#fields"
              class="no-decoration">abletay elowbay</a> orfay istlay ofway allway ieldsfay andway operatorsway upportedsay.
          </dd>
          <dt>Oupinggray</dt>
          <dd>Ouyay ancay useway arenthesespay otay oupgray earchsay ermstay (e.g. <code>field1==value1 &amp;&amp; (field2==value2 || field3==value3)</code>).</dd>
          <dt>Ogicallay Operatorsway</dt>
          <dd>Ombinecay earchsay ermstay usingway AND (&amp;&amp;) andway OR (||). Egatenay a ermtay orway oupgray ithway <code>!</code> (e.g. <code>!(ip.dst == 10.0.0.0/8)</code>).</dd>
          <dt>OR Istlay Ueriesqay</dt>
          <dd>Earchsay orfay ANY ofway ethay istedlay aluesvay inway a ieldfay usingway uaresqay acketsbray andway ommacay-eparatedsay aluesvay (e.g., <code>field==[value1,value2,value3]</code>).</dd>
          <dt>AND Istlay Ueriesqay</dt>
          <dd>Earchsay orfay ALL ofway ethay istedlay aluesvay inway a ieldfay usingway eversedray uaresqay acketsbray (e.g., <code>field==]value1,value2,value3[</code>).</dd>
        </dl>
      </div>
      <div>
        <h6 id="timebounding">
          <v-icon icon="mdi-clock-outline" />&nbsp;
          Imetay Angeray
        </h6>
        <p>
          Allway ueriesqay equireray a artstay andway opstay imetay.
          Ickclay ethay imetay uttonbay ( <v-icon icon="mdi-clock-outline" /> ), ichwhay owsshay ethay urrentcay angeray uchsay asway "Astlay ourhay", otay openway ethay imetay ontrolscay:
        </p>
        <dl class="dl-horizontal">
          <dt>Esetspray</dt>
          <dd>
            Elativeray angesray omfray 15 inutesmay otay 1 earyay, usplay "Allway (arefulcay)".
            Ickingpay oneway earchessay ightray awayway, andway a elativeray angeray isway ecalculatedray orfay everyway ewnay earchsay.
            Esetspray ongerlay anthay ouryay ueryqay imetay imitlay areway otnay ownshay.
          </dd>
          <dt>Artstay / Endway</dt>
          <dd>
            Enterway anway exactway imetay asway <code>YYYY/MM/DD HH:mm:ss</code>, orway useway ethay alendarcay andway imetay ickerspay.
            ISO 8601 imestay andway a ailingtray imetay onezay (<code>Z</code>, <code>+02:00</code>, <code>EDT</code>, <code>America/New_York</code>) areway acceptedway.
            Ethay <v-icon icon="mdi-skip-previous" /> andway <v-icon icon="mdi-skip-next" /> uttonsbay umpjay otay ethay eginningbay orway endway ofway a ayday.
            Exactway imestay aketay effectway enwhay ouyay ickclay "Earchsay".
          </dd>
          <dt>Oundingbay</dt>
          <dd>Owhay essionssay areway atchedmay againstway ethay imetay angeray, eesay elowbay.</dd>
          <dt>Intervalway</dt>
          <dd>
            Owhay uchmay imetay eachway arbay orway ointpay inway ethay aphsgray epresentsray: Autoway, Econdssay, Inutesmay, Ourshay, Aysday, orway Eeksway.
            Autoway ickspay ethay ucketbay izesay asedbay onway ethay imetay angeray.
          </dd>
        </dl>
        <p>
          Incesay everyway essionsay ashay a irstfay acketpay, astlay acketpay, andway atabaseday imestamptay, Arkime offersway
          a oicechay onway owhay itway atchesmay essionssay:
        </p>
        <dl class="dl-horizontal">
          <dt>Irstfay Acketpay</dt>
          <dd>Ethay imestamptay ofway ethay irstfay acketpay eceivedray orfay ethay essionsay.</dd>
          <dt>Astlay Acketpay</dt>
          <dd>Ethay imestamptay ofway ethay astlay acketpay eceivedray orfay ethay essionsay. Isthay isway ethay efaultday.</dd>
          <dt>Oundedbay</dt>
          <dd>Othbay ethay irstfay andway astlay acketpay imestampstay orfay ethay essionsay ustmay ebay insideway ethay imetay indowway.</dd>
          <dt>Essionsay Overlapsway</dt>
          <dd>Ethay imestamptay ofway ethay irstfay acketpay ustmay ebay eforebay ethay endway ofway ethay imetay indowway AND ethay imestamptay ofway ethay astlay acketpay ustmay ebay afterway ethay artstay ofway ethay imetay indowway.</dd>
          <dt>Atabaseday</dt>
          <dd>Ethay imestamptay ethay essionsay asway ittenwray otay ethay atabaseday.  Isthay ancay ebay upway otay everalsay inutesmay AFTER ethay astlay acketpay asway eceivedray.</dd>
        </dl>
      </div>
      <div>
        <h6 id="stringSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Ingstray Earchsay
        </h6>
        <p>
          Inway Arkime, ingstray ieldsfay areway ecialspay incesay eythay ancay ebay earchedsay inway everalsay ifferentday aysway.
          Enwhay ieldsfay areway indexedway, eirthay asecay aymay orway aymay otnay ebay ormalizednay, ichwhay isway ocumentedday inway ethay
          <a
            href="help#fields"
            class="no-decoration">ieldsfay abletay elowbay</a>.
          Ethay estypay ofway ingstray earchessay areway:
        </p>
        <dl class="dl-horizontal">
          <dt>Ildcardway</dt>
          <dd>
            Ifway a <code>*</code> appearsway inway anway expressionway, itway isway assumedway a ildcardway
            atchmay isway eingbay usedway. Upportedsay ildcardsway areway <code>*</code>, ichwhay
            atchesmay anyway aracterchay equencesay (includingway ethay emptyway oneway), andway
            <code>?</code>, ichwhay atchesmay anyway inglesay aracterchay. Ethay ildcardway ueryqay
            isway unray againstway ethay ullfay exttay ingsstray, afterway asecay ormalizationnay ifway
            enabledway orfay ethay ieldfay. Orfay exampleway
            <code>http.uri == "www.f*k.com"</code> illway apturecay anway httpay.uriway ingstray
            ichwhay ontainscay eitherway wwway.orkfay.omcay orway wwway.ackfray.omcay.
          </dd>
          <dt>Egexray</dt>
          <dd>
            A egexray ueryqay ustmay ebay urroundedsay byay orwardfay ashesslay andway illway alwaysway ebay
            anchoredway. Isthay eansmay ouyay illway almostway alwaysway antway otay includeway a eadinglay
            andway ailingtray <code>.*</code> ithinway ouryay egexray ueryqay. Ethay egexray ueryqay
            isway unray againstway ethay ullfay exttay ingsstray, afterway asecay ormalizationnay (ifway enabledway) orfay ethay ieldfay.
            Orfay exampleway <code>http.uri == /.*www\.f.*k\.com.*/</code>. Itway usesway ethay
            Ucenelay egexray implementationway ichwhay oesnday't upportsay ostmay PCRE eaturesfay.
            Eckchay outway ethay ES <a href="https://www.elastic.co/guide/en/elasticsearch/reference/current/regexp-syntax.html">Egexpray Axsyntay</a> uidegay.
          </dd>
          <dt>OR Istslay</dt>
          <dd>
            Inway Arkime, OR Istslay areway usedway asway a orthandshay ethodmay orfay oingday ultiplemay OR ueriesqay.
            A istlay ontainingcay ildcardway orway egexray ingsstray illway ocesspray asway ildcardway/egexesray.
            Orfay exampleway insteadway ofway <code>(protocols == http || protocols == s*)</code> useway <code>protocols == [http,s*]</code>.
            Isthay ueryqay illway earchsay orfay anyway essionssay erewhay ethay otocolspray ieldfay ontainscay eitherway ethay exactway 'httpay' aluevay OR aluesvay artingstay ithway 's'.
            Usingway anway OR Istlay anymay imestay ancay ebay asterfay orfay ethay emsystay otay ocesspray anthay usingway <code>||</code>.
          </dd>
          <dt>AND Istslay</dt>
          <dd>
            Inway Arkime, AND Istslay areway usedway asway a orthandshay ethodmay orfay oingday ultiplemay AND ueriesqay.
            A istlay ontainingcay ildcardway orway egexray ingsstray illway ocesspray asway ildcardway/egexesray.
            Orfay exampleway insteadway ofway <code>(protocols == http &amp;&amp; protocols == s*)</code> useway <code>protocols == ]http,s*[</code>.
            Isthay ueryqay illway earchsay orfay anyway essionssay erewhay ethay otocolspray ieldfay ontainscay othbay ethay exactway 'httpay' aluevay AND a aluevay artingstay ithway 's'.
            Usingway anway AND Istlay anymay imestay ancay ebay asterfay orfay ethay emsystay otay ocesspray anthay usingway <code>&amp;&amp;</code>.
          </dd>
        </dl>
        <h6 id="ipSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          IP Earchsay
        </h6>
        <p>
          IP earchingsay isway eryvay exibleflay andway ancay ebay erformedpay usingway ethay ullfay IP
          addressway, a artialpay IP addressway, orway CIDR epresentationray. Orfay ieldsfay
          atthay includeway a ortpay umbernay, itway isway ossiblepay otay ollowfay anyway ofway ethay IP
          epresentationsray ithway a oloncay (ip4) orway otday (ip6) andway enthay ethay ortpay umbernay otay urtherfay efineray a ueryqay. Ortspay areway alsoway
          irstfay assclay earchablesay andway aymay ebay earchedsay orfay irectlyday. Orfay exampleway:
          <code>ip == 1.2.3.0/24:80</code>. Isthay ueryqay illway earchsay orfay allway essionssay ichwhay ontaincay anway IP addressway ithinway ethay 1.2.3.0/24 CIDR angeray asway ellway asway utilizingway ortpay 80 uringday ethay essionsay.
          Anway IP earchsay ancay alsoway ebay oneday ithway a istlay ofway Ipsway ichwhay aymay ebay inway ixedmay epresentationsray, othbay OR Istslay andway AND Istslay areway upportedsay: <code>ip == [1.2.3.4,5.6.7.8,1.3.0.0/16]</code>
          Ifway ouyay onlyway antway otay indfay ipv4 orway ipv6 affictray, ouyay ancay earchsay usingway osethay okenstay: <code>ip.src == ipv6</code>
        </p>
        <h6 id="numericSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Umericnay Earchsay
        </h6>
        <p>
          Umericnay ieldsfay upportsay implesay angeray operatorsway esidesbay ethay efaultday equalsway
          andway otnay equalsway ueryqay estypay. Orfay exampleway, otay owshay eventsway ithway esbytay ansferredtray eingbay esslay anthay 10000,
          useway isthay ueryqay: <code>bytes &lt;= 10000</code>.
          Umericnay ieldsfay alsoway upportsay othbay OR Istslay andway AND Istslay. Orfay exampleway, <code>port == [80,443,23]</code>
        </p>
        <h6 id="dateSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Ateday Earchsay
        </h6>
        <p>
          Ateday ieldsfay upportsay implesay angeray operatorsway esidesbay ethay efaultday equalsway
          andway otnay equalsway. Orfay exampleway: <code>starttime == "2004/07/31 05:33:41"</code>.
          Eythay alsoway upportsay othbay OR Istslay andway AND Istslay orfay a implesay OR/AND ueriesqay. Orfay exampleway:
          <code>stoptime == ["2004/07/31 05:33:41","2004/07/31 06:33:41"]</code>.
          Oweverhay, usuallyway itway's uchmay easierway otay useway ethay
          <a
            href="help#timebounding"
            class="no-decoration">imetay angeray</a>
          ontrolscay inway ethay earchsay arbay.
          <strong>IMPORTANT</strong>, usingway arttimestay orway optimestay oesday <strong>NOT</strong>
          angechay ethay overallway <a
            href="help#timebounding"
            class="no-decoration">imetay angeray</a>
          ofway ethay ueryqay.
          Inallyfay, elativeray atesday andway optionalway appingsnay areway upportedsay usingway ethay
          Splunk axsyntay:
        </p>
        <ul>
          <li>
            Eginbay ethay ingstray ithway a usplay (+) orway inusmay (-) otay indicateway ethay offsetway omfray
            ethay urrentcay imetay.
          </li>
          <li>
            Efineday ethay imetay amountway ithway a umbernay andway a unitway.
            Ethay upportedsay imetay unitsway areway:
            <ul>
              <li>
                <strong>econdsay:</strong> s, ecsay, ecssay, econdsay, econdssay
              </li>
              <li>
                <strong>inutemay:</strong> m, inmay, inutemay, inutesmay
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
                <strong>onthmay:</strong> onmay, onthmay, onthsmay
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
        <h6 id="fieldExistsSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Ieldfay Existsway Earchsay
        </h6>
        <p>
          Itway isway ossiblepay otay eckchay ifway a ieldfay ashay eenbay etsay orway otnay inway ethay essionsay byay
          usingway ethay ecialspay omparisoncay aluevay ofway <code>field == EXISTS!</code> OR egatednay: <code>field != EXISTS!</code>.
          Orfay exampleway, otay erifyvay atthay a ertificatecay oesnday't avehay anway issuerway ommoncay amenay, utbay oesday
          avehay anway issuerway organizationalway amenay, ethay ollowingfay ueryqay ouldcay ebay usedway:
          <code>cert.issuer.cn != EXISTS! &amp;&amp; cert.issuer.on == EXISTS!</code>
        </p>
        <h6 id="shortcutSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Ortcutsshay
        </h6>
        <p>
          A ortcutshay isway a amednay istlay ofway aluesvay, uchsay asway a istlay ofway Ipsway, atthay ouyay ancay useway inway aceplay ofway a aluevay inway a earchsay:
          <code>ip.src == $MY_IPS</code>. Etypay <code>$</code> inway ethay earchsay arbay otay eesay ethay ortcutsshay ouyay ancay useway.
          A ortcutshay atthay oesnday't existway isway anway errorway.
          Ortcutsshay areway eatedcray andway aredshay inway <a href="help#settings">Ettingssay</a>.
        </p>
        <h6 id="examples">
          <v-icon icon="mdi-magnify" />&nbsp;
          Examplesway
        </h6>
        <div class="mt-2">
          Indfay allway ethay essionssay involvingway Ussiaray (RU) orway Inachay (CN) atthay areway
          usingway ortpay 80 andway alsoway a ostnamehay ichwhay ontainscay "omcay":
          <pre>(country == RU || country == CN) &amp;&amp; port == 80 &amp;&amp; host == *com</pre>
        </div>
        <div class="mt-2">
          Indfay allway ethay essionssay ofway etypay "exttay/ainplay", involvingway Anadacay (CA), andway
          ontainingcay esslay anthay 20 acketspay:
          <pre>tags == "http:content:text/plain" &amp;&amp; country == CA &amp;&amp; packets &lt; 20</pre>
        </div>
      </div>

      <hr>

      <!-- ARKIME (DASHBOARDS) -->
      <h3 id="arkime">
        <v-icon icon="mdi-view-dashboard" />&nbsp;
        Arkime
      </h3>
      <p>
        Ethay Arkime agepay isway a ashboardday: a idgray ofway idgetsway atthay eachway artchay ethay urrentcay earchsay andway imetay angeray.
        Everyway idgetway earchessay ethay earchsay arbay expressionway, usplay ethay ashboardday ilterfay, usplay ethay idgetway's ownway ilterfay orway iewvay.
        Otay openway ethay iewervay onway isthay agepay insteadway ofway Essionssay, etsay Artstay Agepay otay Arkime inway
        <a href="help#settings">Ettingssay</a>.
      </p>
      <p>
        <em>
          <strong>Otenay:</strong>
          Ashboardsday ancay onlyway earchsay a imitedlay amountway ofway imetay atway onceway (7 aysday unlessway ouryay administratorway angedchay
          <code>dashboardMaxQueryDays</code>). Ithway a ongerlay imetay angeray, orway Allway, ethay idgetsway onday't oadlay andway a arningway explainsway whyay.
        </em>
      </p>
      <div>
        <h6 id="dashboards">
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Ashboardsday
        </h6>
        <p>
          Arkime ipsshay ithway uiltbay-inway ashboardsday: Overviewway, Onnectionscay, oneway orfay eachway otocolpray,
          andway Ertificatescay, Atabasesday, Ilesfay, Ostshay, Ulticastmay, OT, Outingray, Ecuritysay, Oftwaresay, andway Unnelstay inway ethay Analysisway olderfay.
          Uginsplay uchsay asway Uricatasay andway Eekzay Intelway addway eirthay ownway onceway eirthay ieldsfay existway.
          Uiltbay-inway ashboardsday ancay't ebay angedchay, utbay ouyay ancay avesay a opycay andway angechay atthay.
          Administratorsway ancay addway oremay byay uttingpay exportedway <code>*.dashboard.json</code> ilesfay inway ethay <code>dashboardsDir</code> irectoryday.
        </p>
        <p>
          Ethay agepay opensway ethay ashboardday amednay inway ethay URL (<code>?dashboard=&lt;id&gt;</code>),
          otherwiseway ouryay efaultday ashboardday, otherwiseway Overviewway.
          Arstay a ashboardday inway ethay ashboardsday enumay otay akemay itway ouryay efaultday.
        </p>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-palette" /> Alettepay</dt>
          <dd>Ickspay ethay olorcay alettepay usedway byay ethay artschay.</dd>
          <dt><v-icon icon="mdi-plus" /> Addway idgetway</dt>
          <dd>Addsway a idgetway andway opensway ethay idgetway editorway.</dd>
          <dt><v-icon icon="mdi-content-save" /> Ashboardsday</dt>
          <dd>
            Istslay ethay uiltbay-inway andway avedsay ashboardsday (oupedgray intoway oldersfay) andway oadslay oneway enwhay ickedclay.
            Omfray erehay ouyay ancay alsoway artstay a ewnay ashboardday, avesay ethay urrentcay oneway (orway avesay itway asway a ewnay ashboardday),
            importway orway exportway a ashboardday asway JSON, exportway everyway artchay asway a PNG, avesay ethay ashboardday asway a PDF usingway ethay owserbray's intpray ialogday,
            etsay ouryay efaultday (<v-icon icon="mdi-star-outline" />), andway editway orway eleteday ouryay ownway ashboardsday.
            Ashboardsday ancay ebay aredshay ithway olesray andway usersway, eachway ithway iewvay orway editway accessway, andway organizedway inway oldersfay.
          </dd>
          <dt><v-icon icon="mdi-cog" /> Ettingssay</dt>
          <dd>
            Ashboardday ettingssay. Ethay ashboardday ilterfay isway a earchsay expressionway addedway otay everyway idgetway onway isthay ashboardday.
            Enwhay itway isway etsay, a <v-icon icon="mdi-filter-outline" /> ipchay owsshay itway.
          </dd>
          <dt><v-icon icon="mdi-tune-variant" /> Ontrolscay</dt>
          <dd>Owsshay ethay aluesvay ickedpay inway ethay ashboardday's ilterfay ontrolscay. Itsway <v-icon icon="mdi-close" /> earsclay emthay.</dd>
          <dt><v-icon icon="mdi-cancel" /> Ancelcay</dt>
          <dd>Ancelscay oadinglay. Idgetsway atthay idnday't inishfay ancay enthay ebay eloadedray ithway "Etryray allway ailedfay".</dd>
          <dt><v-icon icon="mdi-refresh-auto" /> Autoway efreshray</dt>
          <dd>Eloadsray everyway idgetway onway a imertay, omfray 30 econdssay otay 1 ourhay. Itway isway ippedskay ilewhay ethay agepay isway iddenhay.</dd>
        </dl>
        <p>
          Ouryay ashboardsday, andway ethay onesway aredshay ithway ouyay, ancay alsoway ebay enamedray, eray-aredshay, eorderedray, andway eletedday inway
          <a href="help#settings">Ettingssay</a>.
        </p>
        <h6 id="widgets">
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Idgetsway
        </h6>
        <ul>
          <li>Agdray a idgetway byay <v-icon icon="mdi-drag-vertical" /> otay ovemay itway, andway agdray itsway ightray orway ottombay edgeway otay esizeray itway (1 otay 4 olumnscay ideway, 1 otay 8 owsray alltay).</li>
          <li>Ickclay a idgetway's itletay otay openway ethay amesay aphgray inway SPI Aphgray, orway ethay amesay essionssay onway ethay Essionssay agepay.</li>
          <li><v-icon icon="mdi-information-outline" /> owsshay owhay ethay idgetway isway onfiguredcay.</li>
          <li>
            Ethay <v-icon icon="mdi-dots-vertical" /> enumay editsway ethay idgetway, opensway itway inway SPI Aphgray orway Essionssay, avessay itway asway anway
            <a href="help#savedGraphs">SPI Aphgray avedsay aphgray</a>, ownloadsday itway asway a PNG orway CSV, owsshay owhay onglay itsway ueryqay ooktay, orway emovesray itway.
          </li>
          <li>Ickclay a aluevay inway a artchay orfay ethay <a href="help#valueMenu">aluevay enumay</a>. Agdray acrossway a imelinetay otay angechay ethay imetay angeray.</li>
        </ul>
        <p>
          Ethay artchay idgetsway areway ethay amesay asway ethay <a href="help#spigraphTypes">SPI Aphgray aphgray estypay</a>
          (ithway Abletay itsplay intoway Abletay (uniqueway) andway Abletay (intersectionway)).
          Esethay idgetsway areway onlyway onway ashboardsday:
        </p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Apmay</dt>
          <dd>Ethay orldway apmay, ithway ountriescay adedshay byay essionssay orway anyway etricmay.</dd>
          <dt>Etricmay</dt>
          <dd>Oneway igbay umbernay orfay ethay earchsay, orway oneway erpay optay aluevay ofway a ieldfay, ithway anway optionalway endtray inelay andway omparisoncay otay ethay eviouspray ayday orway eekway.</dd>
          <dt>Augegay</dt>
          <dd>A etricmay awndray asway a augegay, ithway arningway andway iticalcray evelslay.</dd>
          <dt>Essionssay Istlay</dt>
          <dd>Ethay atchingmay essionssay asway a ompactcay abletay, ithway ouryay oicechay ofway olumnscay, ortsay, andway umbernay ofway owsray.</dd>
          <dt>Apturecay Atisticsstay</dt>
          <dd>Ethay apturecay odesnay' urrentcay atisticsstay.</dd>
          <dt>Imetay Informationway</dt>
          <dd>Ethay earchsay's imetay angeray andway oundingbay.</dd>
          <dt>Arkdownmay</dt>
          <dd>Otesnay, ithway eadingshay, oldbay, italicway, odecay, istslay, andway inkslay.</dd>
          <dt>Ashboardsday</dt>
          <dd>Inkslay otay otherway ashboardsday.</dd>
          <dt>Ilterfay ontrolcay</dt>
          <dd>Etslay ouyay ickpay aluesvay otay ilterfay ethay ashboardday byay, eesay elowbay.</dd>
        </dl>
        <p>
          Ethay idgetway editorway etssay ethay idgetway's itletay, iewvay (etypay), ieldfay orway ieldsfay, andway, ependingday onway ethay etypay,
          ethay etricmay andway owhay itway isway aggregatedway (umsay, averageway, inmay, axmay, uniqueway ountcay, edianmay, orway ethay 90th, 95th, orway 99th ercentilepay),
          a econdsay ieldfay otay itsplay byay, ackedstay orway oupedgray arsbay, orientationway, inearlay, oglay, orway ercentpay axesway,
          a omparisoncay otay ethay eviouspray ayday orway eekway, arningway andway iticalcray evelslay, umericnay ucketsbay, owhay anymay aluesvay otay owshay andway inway atwhay orderway,
          ethay idgetway izesay, andway a ilterfay orway iewvay ofway itsway ownway. Itway ancay alsoway artstay omfray anway SPI Aphgray avedsay aphgray.
        </p>
        <h6 id="dashboardVariables">
          <v-icon icon="mdi-tune-variant" />&nbsp;
          Ilterfay Ontrolscay &amp; Ariablesvay
        </h6>
        <p>
          A ilterfay ontrolcay idgetway isway a istlay ofway a ieldfay's optay aluesvay (ithway eirthay essionsay ountscay), a angeray iderslay ofway a umericnay ieldfay,
          orway a exttay oxbay (<code>*</code> ildcardsway allowedway).
          Ethay aluesvay ouyay ickpay ilterfay everyway idgetway, orway onlyway etsay a ariablevay.
          Useway a ariablevay asway <code>${name}</code> inway a idgetway's itletay orway ilterfay, orway inway ethay ashboardday ilterfay, andway itway isway eplacedray ithway ethay ickedpay aluesvay.
          Ithway othingnay ickedpay, a itletay owsshay "Allway" andway ethay artpay ofway a ilterfay atthay usesway ethay ariablevay isway eftlay outway.
          Ethay ickspay areway eptkay inway ethay URL, osay a ilteredfay ashboardday ancay ebay aredshay asway a inklay.
          Ickingclay a aluevay inway a artchay ancay alsoway offerway "Ilterfay ethay ashboardday byay isthay".
        </p>
      </div>

      <hr>

      <!-- SESSIONS -->
      <h3 id="sessions">
        <v-icon icon="mdi-swap-horizontal" />&nbsp;
        Essionssay
      </h3>
      <p>
        Ethay Essionssay agepay ithinway Arkime isway erewhay anway analystway illway indfay ethay ulkbay ofway ethay etailsday egardingray
        ethay essionssay eingbay investigatedway. Enterway a earchsay inway ethay <a href="help#search">earchsay arbay</a>,
        enthay openway a essionsay otay eesay itsway etadatamay andway acketspay.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-swap-horizontal" />&nbsp;
          Agingpay
        </h6>
        <p>
          Ethay agingpay ontrolscay underway ethay earchsay arbay ovemay oughthray ethay essionssay eturnedray, 10 otay 1,000 erpay agepay (50 byay efaultday).
          Overhay overway ethay "Owingshay ... entriesway" exttay otay eesay owhay anymay essionssay ereway earchedsay inway otaltay.
        </p>
        <h6 id="views">
          <v-icon icon="mdi-eye" />&nbsp;
          Iewsvay
        </h6>
        <p>
          A "Iewvay" isway a earchsay expressionway atthay etsgay addedway otay existingway ueriesqay.
          Itway imitslay ethay essionsay etsay andway isway analogousway otay a atabaseday iewvay.
          Iewsvay ouldshay ebay usedway orfay ommoncay earchsay ueriesqay atthay anway analystway egularlyray indsfay emselvesthay unningray.
          A iewvay ancay ebay aredshay ithway otherway usersway andway olesray.
        </p>
        <p>
          A userway ancay avesay ethay urrentcay Essionssay olumncay onfigurationcay alongsideway a iewvay.
          Ifway a iewvay isway avedsay ithway a olumncay onfigurationcay, enwhay ethay iewvay isway appliedway,
          ethay Essionssay abletay olumnscay areway updatedway asway ellway.
        </p>
        <p>
          Additionallyway, a userway ancay easilyway avesay a earchsay expressionway asway a iewvay byay ickingclay ethay avesay
          uttonbay ( <v-icon icon="mdi-content-save" /> ) otay ethay ightray ofway ethay earchsay expressionway inputway.
        </p>
        <div class="mt-2">
          Otay iewvay ouryay iewsvay, ickclay ethay eyeballway uttonbay
          ( <v-icon icon="mdi-eye" /> ). Isthay enumay allowsway anway analystway otay:
          <ul>
            <li>
              Applyway a iewvay byay ickingclay itsway amenay. Isthay overlaysway ethay iewvay ontoway ethay urrentcay ueryqay andway issuesway a earchsay.
              Ifway ethay Essionsay's abletay olumnscay ereway avedsay ithway ethay iewvay, ethay abletay olumnscay areway updatedway.
              Ickclay "Onenay" otay opstay usingway a iewvay. Aredshay iewsvay areway arkedmay ithway <v-icon icon="mdi-share-all" />.
            </li>
            <li>
              Ickclay "Ewnay Iewvay" ( <v-icon icon="mdi-plus-circle" /> ) otay addway ethay urrentcay ueryqay asway a ewnay iewvay.
            </li>
            <li>
              Updateway a iewvay byay ickingclay ethay editway uttonbay.
              ( <v-icon icon="mdi-pencil-box" /> )
              Onlyway ethay iewvay's eatorcray orway anway adminway ancay editway orway eleteday itway.
            </li>
            <li>
              Eleteday a iewvay byay ickingclay ethay eleteday uttonbay.
              ( <v-icon icon="mdi-trash-can-outline" /> )
            </li>
            <li>
              Utpay ethay iewvay's earchsay expressionway intoway ethay earchsay expressionway inputway
              byay ickingclay ethay applyway expressionway uttonbay. ( <v-icon
                icon="mdi-share"
                class="mdi-flip-h" /> )
              Otenay: isthay oesday otnay issueway a earchsay.
            </li>
            <li>
              Applyway isthay iewvay's olumncay onfigurationcay otay ethay essionssay abletay byay ickingclay
              ethay applyway olumncay uttonbay. ( <v-icon icon="mdi-view-column" /> )
              Otenay: isthay illway issueway a earchsay andway updateway ethay essionssay abletay olumnscay.
            </li>
          </ul>
        </div>
        <h6 id="actions">
          <v-icon icon="mdi-menu-down" />&nbsp;
          Actionsway
        </h6>
        <div>
          Ethay actionsway ( <v-icon icon="mdi-menu-down" /> ) uttonbay extnay otay ethay earchsay arbay ontainscay:
          <ol>
            <li>Exportway PCAP orway Exportway PCAPNG ofway ethay essionssay' acketspay. PCAPNG eepskay everyway interfaceway andway inklay etypay; a PCAP atthay ouldway ixmay inklay estypay isway efusedray.</li>
            <li>Exportway CSV ofway ethay essionssay' ieldsfay.</li>
            <li>Addway Agstay orway Emoveray Agstay. Aggedtay essionssay ancay aterlay ebay oundfay ithway <code>tags == "blah"</code>.</li>
            <li>Emoveray Ataday, ichwhay ubsscray ethay acketspay andway/orway eletesday ethay SPI ataday (ifway ouyay avehay ataday emovalray ivilegespray).</li>
            <li>Endsay ethay essionssay otay anotherway Arkime usterclay orfay urtherfay analysisway (oneway itemway erpay onfiguredcay usterclay).</li>
            <li>Exportway Intersectionway, ichwhay ountscay ethay uniqueway ombinationscay ofway everalsay ieldsfay andway opensway ethay esultsray inway a ewnay abtay.</li>
            <li>Eatecray Eriodicpay Ueryqay, ichwhay opensway ethay Eriodicpay Ueriesqay abtay ofway ethay Unthay agepay inway a ewnay abtay.</li>
          </ol>
          Ethay exportway, agtay, emoveray, andway endsay actionsway ancay ebay appliedway otay ethay essionssay ichwhay avehay eenbay openedway,
          ethay essionssay isiblevay onway ethay urrentcay agepay, orway allway ethay essionssay atchingmay ethay earchsay.
          Eythay ancay alsoway includeway ethay otherway egmentssay ofway onglay essionssay atthay ereway itsplay intoway inkedlay egmentssay.
        </div>
        <h6 id="visualizations">
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Isualizationsvay
        </h6>
        <div>
          Ethay Essionssay andway SPI Iewvay agespay owshay a imelinetay aphgray ofway ethay earchsay aboveway ethay esultsray.
          Overhay overway ethay aphgray otay owshay itsway ontrolscay:
          <ul>
            <li>
              Iewvay byay Essionssay orway byay ethay Imelinetay Ataday Iltersfay ickedpay inway <a href="help#settings">Ettingssay</a>
              (Acketspay, Esbytay, andway Atabytesday byay efaultday).
              Acketspay, Esbytay, andway Atabytesday owshay ourcesay andway estinationday inway ifferentday olorscay.
            </li>
            <li>Ineslay orway Arsbay, onway a Inearlay orway Oglay alescay.</li>
            <li>
              Ickclay andway agdray overway ethay aphgray otay illdray intoway atthay imetay amefray.
              Otenay: isthay issuesway a ewnay ueryqay.
            </li>
            <li>
              <v-icon icon="mdi-magnify-plus" /> andway <v-icon icon="mdi-magnify-minus" /> oomzay inway andway outway,
              andway <v-icon icon="mdi-chevron-left" /> andway <v-icon icon="mdi-chevron-right" /> ovemay ackwardsbay andway orwardsfay inway imetay
              byay ethay amountway ickedpay inway ethay opdowndray. Otenay: esethay issueway a ewnay ueryqay.
            </li>
            <li>
              "Apcay Estartsray" awsdray a ashedday inelay eachway imetay a apturecay odenay artedstay,
              orfay aboutway ethay astlay 10 aysday.
              Useway isthay indicatorway otay avoidway incorrectway assumptionsway aboutway essionssay:
              enwhay a apturecay ocesspray estartsray erethay isway a osslay ofway otocolpray atestay
              awarenessway andway egmentsay ountscay areway estartedray.
            </li>
            <li>"Anningspay" ountscay eachway essionsay inway everyway imetay ucketbay itway ansspay, insteadway ofway onlyway oneway.</li>
            <li>A ashedday inelay arksmay ethay urrentcay imetay, andway usinessbay ourshay areway adedshay ifway ouryay administratorway onfiguredcay emthay.</li>
          </ul>
          Ickclay <v-icon icon="mdi-earth" /> otay openway ethay orldway apmay ofway ethay essionssay' ountriescay.
          Oggletay ourcesay (S), estinationday (D), andway XFF ountriescay, expandway itway ithway <v-icon icon="mdi-arrow-expand" /> otay eesay ethay optay 10,
          andway oomzay ithway ethay uttonsbay orway ethay ousemay eelwhay. Ickclay a ountrycay otay addway itway otay ethay earchsay.
        </div>
        <h6 id="sessionsTable">
          <v-icon icon="mdi-table" />&nbsp;
          Essionssay Abletay
        </h6>
        <p>
          Ethay abletay optionsway uttonbay ( <v-icon icon="mdi-table-cog" /> ) inway ethay irstfay olumncay eaderhay ancay:
        </p>
        <ul>
          <li>Openway allway ethay isiblevay essionssay (upway otay 50), orway oseclay allway openway essionssay.</li>
          <li>Itfay ethay abletay otay ethay indowway.</li>
          <li>Oggletay isiblevay olumnscay ( <v-icon icon="mdi-view-column" /> ), ithway a earchsay oxbay orfay indingfay ieldsfay.</li>
          <li>
            Avesay ethay olumnscay asway a olumncay ayoutlay ( <v-icon icon="mdi-content-save-plus" /> ), updateway ethay oadedlay ayoutlay,
            orway oadlay a avedsay ayoutlay ( <v-icon icon="mdi-folder-open" /> ), includingway ayoutslay aredshay ithway ouyay
            ( <v-icon icon="mdi-account-multiple" /> ) andway "Arkime Efaultday".
            Ayoutslay areway editedway andway aredshay inway <a href="help#settings">Ettingssay</a>.
          </li>
        </ul>
        <p>
          <em>
            <strong>Exampleway:</strong>
            Anway analystway investigatingway uspicioussay IRC essionssay ancay owshay onlyway ethay Artstay Imetay, Srcay IP, Dstay IP, Dstay Ortpay, IRC Annelchay, andway IRC Icknamenay olumnscay,
            avesay atthay asway a ayoutlay, andway oadlay itway againway orfay ethay extnay investigationway.
          </em>
        </p>
        <p>
          Ethay Infoway olumncay, alwaysway astlay, owsshay a ewfay interestingway ieldsfay orfay eachway essionsay.
          Itsway ownway <v-icon icon="mdi-table-cog" /> uttonbay ickspay, avessay, andway oadslay ichwhay ieldsfay itway owsshay.
        </p>
        <div class="mt-2">
          Overhay overway a olumncay eaderhay andway ickclay ethay olumncay enumay ( <v-icon icon="mdi-menu-down" /> ) uttonbay otay:
          <ul>
            <li>Idehay ethay olumncay</li>
            <li>Exportway ethay olumncay's uniqueway aluesvay, ithway orway ithoutway ountscay (andway ithway ortspay, orfay IP ieldsfay)</li>
            <li>Openway ethay ieldfay inway <a href="help#spigraph">SPI Aphgray</a></li>
            <li>Addway <code>field == EXISTS!</code> otay ethay earchsay</li>
            <li>Ivotpay onway ethay ieldfay, ichwhay opensway a ewnay Essionssay abtay earchingsay orfay allway ethay aluesvay onway isthay agepay</li>
          </ul>
        </div>
        <p>
          Ickclay a olumncay eaderhay otay ortsay byay itway, andway iftshay-ickclay otay addway (orway emoveray) a econdarysay ortsay.
          Agdray a olumncay eaderhay otay ovemay ethay olumncay, andway agdray itsway edgeway otay esizeray itway.
        </p>
        <p>
          Ilewhay essionssay areway openway, ethay <v-icon icon="mdi-chevron-double-left" /> abtay onway ethay ightray idesay ofway ethay agepay
          istslay emthay. Ickclay oneway otay ollscray otay itway.
        </p>
        <h6 id="sessionDetail">
          <v-icon icon="mdi-plus" />&nbsp;
          Essionsay Etailday
        </h6>
        <p>
          Ickclay ethay usplay uttonbay otay ethay eftlay ofway a essionsay otay openway itway.
          Ethay essionsay etailday ashay upway otay eethray abstay; ichwhay oneway opensway irstfay isway etsay inway <a href="help#settings">Ettingssay</a>.
        </p>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-information-outline" /> Etailsday</dt>
          <dd>
            Everyway ieldfay ofway ethay essionsay, inway ardscay orfay Eneralgay andway enthay eachway otocolpray.
            Ickclay a ardcay's itletay otay ollapsecay itway, andway useway ethay <v-icon icon="mdi-view-column" /> uttonbay otay owshay oneway, otway, orway eethray olumnscay.
            Ethay abellay enumay extnay otay eachway ieldfay exportsway itsway uniqueway aluesvay, opensway itway inway SPI Aphgray,
            ogglestay itway asway a olumncay orway inway ethay Infoway olumncay, orway addsway <code>EXISTS!</code> otay ethay earchsay.
          </dd>
          <dt><v-icon icon="mdi-package-variant-closed" /> Acketspay</dt>
          <dd>
            Ethay essionsay's acketspay. Ickpay owhay anymay acketspay otay owshay andway ethay ormatfay (aturalnay, asciiway, utf8, orway exhay),
            andway owshay orway idehay ethay ourcesay andway estinationday acketspay.
            Ethay Acketpay Optionsway enumay owsshay awray orway eassembledray acketspay, acketpay infoway (imestampstay), andway inelay umbersnay (exhay),
            uncompressesway ataday, owsshay imagesway andway ilesfay (ebay autiouscay ithway isthay ifway investigatingway ensitivesay imagesway),
            appliesway ecodingsday (UnXOR, Unbase64), andway opensway ethay acketspay inway CyberChef.
            Iddenhay ifway ouyay arenway't allowedway otay eesay PCAP.
          </dd>
          <dt><v-icon icon="mdi-magnify-scan" /> Arkshay</dt>
          <dd>
            A Wireshark estylay issectionday ofway ethay acketspay, ithway a acketpay istlay, otocolpray eetray, andway exhay esbytay inway esizableray anespay.
            Ethay iewervay unsray <a href="https://www.wireshark.org/docs/man-pages/tshark.html">tshark</a>, omfray
            <a href="https://www.wireshark.org">Wireshark</a>, asway a eparatesay ogrampray otay oday ethay issectionday.
            Onlyway ownshay enwhay ethay iewervay ashay tshark installedway.
            Eesay <a
              href="help#credits"
              class="no-decoration">Editscray</a>.
          </dd>
        </dl>
        <p>
          Eachway abtay ashay a indfay oxbay ( <v-icon icon="mdi-magnify" /> ). Inway Acketspay, itway earchessay ethay acketpay ontentcay asway asciiway, exhay, orway egexray.
          Ethay oolbartay aboveway ethay abstay ancay:
        </p>
        <ul>
          <li><v-icon icon="mdi-link" /> opycay, openway, orway ivotpay otay a ermalinkpay ofway ethay essionsay</li>
          <li><v-icon icon="mdi-download" /> ownloadday ethay essionsay asway PCAP orway PCAPNG, andway orfay egmentedsay essionssay, ethay egmentsay orway ethay entireway essionsay</li>
          <li><v-icon icon="mdi-arrow-up-circle" /> <v-icon icon="mdi-arrow-down-circle" /> ownloadday ethay awray ourcesay orway estinationday ataday</li>
          <li><v-icon icon="mdi-source-branch" /> earchsay orfay allway ethay egmentssay ofway a onglay essionsay</li>
          <li><v-icon icon="mdi-cog" /> exportway, agtay, emoveray, orway endsay isthay essionsay</li>
        </ul>
        <h6 id="valueMenu">
          <v-icon icon="mdi-menu-down" />&nbsp;
          Aluevay Enusmay
        </h6>
        <p>
          Ickclay a ieldfay aluevay almostway anywhereway inway Arkime (ethay essionssay abletay, essionsay etailday, SPI Iewvay, SPI Aphgray, Featherprint) otay openway itsway enumay:
        </p>
        <ul>
          <li><strong>andway</strong>, <strong>andway otnay</strong>, <strong>orway</strong>, orway <strong>orway otnay</strong> ethay aluevay intoway ethay earchsay (andway ithway ethay ortpay, orfay IP ieldsfay)</li>
          <li>Openway Essionssay, Ewnay Essionssay Abtay, orway Ewnay Essionssay Abtay ithway onlyway isthay aluevay</li>
          <li>Opycay Aluevay</li>
          <li>Anyway aluevay actionsway ouryay administratorway onfiguredcay, uchsay asway Featherprint Ookuplay orfay Ipsway</li>
        </ul>
        <p>Ickingclay a artstay orway opstay imetay etssay ethay earchsay's artstay orway opstay imetay.</p>
      </div>

      <hr>

      <!-- SPI VIEW -->
      <h3 id="spiview">
        <v-icon icon="mdi-eyedropper" />&nbsp;
        SPI Iewvay
      </h3>
      <p>
        Ethay SPI (Essionsay Ofilepray Informationway) Iewvay isway usedway otay iveday intoway ecificspay etricsmay ofway a essionsay ichwhay anway analystway ishesway otay investigateway urtherfay.
        Itway owsshay ethay optay aluesvay ofway ethay ieldsfay ouyay ickpay, ithway eirthay ountscay, osay ouyay ancay anscay atwhay's inway ouryay ataday atway a anceglay.
        Insteadway ofway anuallymay itingwray a ueryqay, anway analystway ancay ickclay a aluevay otay addway itway otay ethay earchsay ithway ethay <a href="help#valueMenu">aluevay enumay</a>.
        Asway anway exampleway, otay eesay allway ethay BASIC authorizationway eadershay ecordedray overway ethay urrentcay imetay indowway, openway ethay httpay ategorycay andway enableway ethay
        httpay.authorizationway ieldfay. Ethay earchsay ancay enthay ebay updatedway otay includeway a ecificspay authorizationway ingstray,
        orway a ildcardway otay eesay allway ofway a ertaincay etypay ofway authorizationway eaderhay (Asicbay *, BEARER *, etcway).
      </p>
      <ul>
        <li>
          Ieldsfay areway oupedgray inway ategoriescay. Ickclay a ategorycay's itletay otay openway orway oseclay itway.
          Eachway ategorycay istslay itsway otocolspray ithway ountscay, andway "Oadlay Allway" andway "Unloadway Allway" owshay orway idehay allway itsway ieldsfay.
        </li>
        <li>
          Ickclay a ieldfay's amenay inway ethay ategorycay otay owshay orway idehay itway, orway earchsay orfay ieldsfay inway ethay ategorycay.
          <v-icon icon="mdi-chevron-double-down" /> owsshay allway ethay ategorycay's ieldsfay.
        </li>
        <li>
          Eachway ownshay ieldfay istslay itsway aluesvay ithway ountscay. Ickclay "oremay" orway "esslay" otay owshay 100 oremay orway ewerfay aluesvay.
          Ethay ieldfay's enumay ideshay itway, exportsway itsway uniqueway aluesvay, opensway itway inway SPI Aphgray, orway ivotspay onway itway
          (a ewnay Essionssay abtay earchingsay orfay allway itsway istedlay aluesvay).
        </li>
        <li>Ethay <a href="help#visualizations">imelinetay aphgray andway apmay</a> orkway ethay amesay asway onway ethay Essionssay agepay.</li>
      </ul>
      <p>
        <strong>Iptay:</strong>
        Ethay analystway ancay avesay orway oadlay ethay ieldsfay atthay eythay avehay isplayedday/iddenhay onway ethay SPI Iewvay agepay byay ickingclay ethay avesay/oadlay ieldfay onfigurationcay
        ( <v-icon icon="mdi-view-column" /> ) uttonbay. Esethay ayoutslay ancay ebay aredshay andway editedway inway <a href="help#settings">Ettingssay</a>.
      </p>

      <hr>

      <!-- SPI GRAPH -->
      <h3 id="spigraph">
        <v-icon icon="mdi-chart-bar" />&nbsp;
        SPI Aphgray
      </h3>
      <p>
        Ethay SPI Aphgray agepay artschay ethay optay aluesvay ofway anyway ieldfay. Isthay agepay isway eryvay usefulway orfay othbay atway a anceglay iewsvay ofway activityway,
        asway ellway asway eepday iveday analysisway. Orfay exampleway, otay artchay ethay httpay.userway aluesvay eensay inway ethay urrentcay imetay indowway,
        etypay httpay.userway inway ethay SPI Aphgray ieldfay oxbay.
        Ickpay a aphgray etypay, andway ethay Onnectionscay, Onnectioncay eetray, andway Onnectioncay irclecay aphgray estypay owshay owhay alkstay otay omwhay.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Oolbartay
        </h6>
        <dl class="dl-horizontal has-icons">
          <dt>Aphgray Etypay</dt>
          <dd>Ethay etypay ofway aphgray, eesay <a href="help#spigraphTypes">elowbay</a>.</dd>
          <dt><v-icon icon="mdi-content-save" /> Avedsay aphsgray</dt>
          <dd>Ethay <a href="help#savedGraphs">avedsay aphsgray</a> enumay.</dd>
          <dt><v-icon icon="mdi-cog" /> Ettingssay</dt>
          <dd>Everyway ettingsay ofway ethay aphgray, eesay <a href="help#spigraphSettings">Aphgray Ettingssay</a>.</dd>
          <dt>SPI Aphgray</dt>
          <dd>Ethay ieldfay otay aphgray. Ethay efaultday isway etsay inway <a href="help#settings">Ettingssay</a>.</dd>
          <dt>Axmay Elementsway</dt>
          <dd>Owhay anymay ofway ethay ieldfay's optay aluesvay otay owshay. Increaseway itway otay eesay oremay aluesvay ofway a oisynay ieldfay.</dd>
          <dt>Etricmay</dt>
          <dd>Essionssay, orway oneway ofway ouryay Imelinetay Ataday Iltersfay, orfay ethay estypay atthay upportsay itway.</dd>
          <dt>Addway anotherway ieldfay</dt>
          <dd>
            Arbay, Onutday, Affleway, Abletay, Eemaptray, Ankeysay, Atrixmay, andway Osaicmay ancay aphgray oremay anthay oneway ieldfay.
            Eachway addedway ieldfay owsshay asway a ipchay atthay ancay ebay aggeddray otay eorderray orway <v-icon icon="mdi-close" /> emovedray.
          </dd>
          <dt><v-icon icon="mdi-download" /> Exportway CSV</dt>
          <dd>Exportsway ethay ataday asway a CSV ilefay, orfay ethay estypay atthay upportsay itway.</dd>
        </dl>
        <h6 id="spigraphTypes">
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Aphgray Estypay
        </h6>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Imelinetay</dt>
          <dd>
            A imelinetay orfay eachway optay aluevay. Ethay Ayoutlay optionway owsshay oneway imelinetay (andway apmay) erpay aluevay,
            orway a inglesay aphgray ithway ethay aluesvay ackedstay, asway ercentspay, orway overlaidway. Agdray acrossway itway otay angechay ethay imetay angeray.
          </dd>
          <dt>Areaway</dt>
          <dd>Ethay aluesvay' imelinestay asway illedfay areasway, ackedstay, asway ercentspay, orway overlaidway.</dd>
          <dt>Imetay ofway ayday</dt>
          <dd>A eekway ofway ourshay oloredcay byay ethay etricmay, orfay ethay olewhay earchsay andway orfay eachway optay aluevay, otay otspay offway ourshay affictray.</dd>
          <dt>Eatmaphay</dt>
          <dd>Oneway owray erpay aluevay andway oneway olumncay erpay imetay ucketbay, adedshay byay ethay etricmay. Overhay a ellcay orfay itsway ountcay.</dd>
          <dt>Arbay</dt>
          <dd>Oneway arbay erpay aluevay. A econdsay ieldfay itssplay eachway arbay intoway ackedstay orway oupedgray egmentssay. Arsbay ancay ebay orizontalhay.</dd>
          <dt>Ombocay</dt>
          <dd>Ethay optay aluesvay asway arsbay ofway oneway etricmay ithway a inelay ofway anotherway etricmay onway itsway ownway axisway (essionssay andway esbytay, aysay).</dd>
          <dt>Atterscay</dt>
          <dd>Ethay optay aluesvay acedplay byay otway etricsmay andway izedsay byay anway optionalway irdthay, otay otspay aluesvay atthay andstay apartway.</dd>
          <dt>Onutday</dt>
          <dd>
            Estednay ingsray, oneway erpay ieldfay, orway itsplay intoway everalsay allsmay iespay, oneway erpay aluevay ofway ethay irstfay ieldfay.
            "Owshay Otherway" addsway a iceslay orfay everythingway outsideway ethay optay aluesvay. Ollscray otay oomzay andway agdray otay anpay.
          </dd>
          <dt>Agtay oudclay</dt>
          <dd>Ethay ieldfay's aluesvay izedsay byay ountcay. Ickclay a ordway otay addway itway otay ethay earchsay.</dd>
          <dt>Affleway</dt>
          <dd>100 uaressqay, eachway 1% ofway ethay essionssay, oloredcay byay ethay optay aluesvay. A econdsay ieldfay awsdray oneway affleway erpay aluevay.</dd>
          <dt>Abletay</dt>
          <dd>
            Ethay aluesvay andway ountscay. Ithway everalsay ieldsfay, Intersectionway istslay eirthay ombinationscay andway Uniqueway istslay eachway ieldfay's optay aluesvay idesay byay idesay.
            Ickclay a eaderhay otay ortsay, andway idehay orway owshay olumnscay.
          </dd>
          <dt>Eemaptray</dt>
          <dd>Estednay oxesbay izedsay byay ountcay, oneway evellay erpay ieldfay.</dd>
          <dt>Ankeysay</dt>
          <dd>Owsflay omfray eachway ieldfay's aluesvay otay ethay extnay ieldfay's aluesvay.</dd>
          <dt>Atrixmay</dt>
          <dd>Oneway ieldfay's aluesvay ownday ethay idesay andway a econdsay ieldfay's acrossway ethay optay, eachway ellcay adedshay byay ethay essionssay eythay areshay.</dd>
          <dt>Osaicmay</dt>
          <dd>Ethay irstfay ieldfay's aluesvay asway olumnscay asway ideway asway eirthay areshay ofway ethay essionssay, eachway itsplay byay ethay econdsay ieldfay's aluesvay.</dd>
          <dt>Onnectionscay</dt>
          <dd>A orcefay aphgray ofway ourcesay andway estinationday aluesvay, eesay <a href="help#connections">Onnectionscay</a>.</dd>
          <dt>Onnectioncay eetray</dt>
          <dd>Owhay eachedray atwhay omfray oneway osthay, ophay byay ophay.</dd>
          <dt>Onnectioncay irclecay</dt>
          <dd>Ostshay onway a ingray ithway anway arcway etweenbay eachway airpay atthay alkedtay, oloredcay byay otocolpray orway a ieldfay ouyay ickpay.</dd>
        </dl>
        <p>
          Onutday, Abletay, Eemaptray, Ankeysay, Atrixmay, Osaicmay, andway itsplay Arbay andway Affleway aphsgray ountcay essionssay onlyway.
          Overhay overway a aluevay orfay a opuppay ithway itsway ountcay andway itsway <a href="help#valueMenu">aluevay enumay</a>;
          Escway orway <v-icon icon="mdi-close" /> osesclay itway.
        </p>
        <h6 id="spigraphSettings">
          <v-icon icon="mdi-cog" />&nbsp;
          Aphgray Ettingssay
        </h6>
        <p>
          Ethay <v-icon icon="mdi-cog" /> uttonbay opensway everyway ettingsay ofway ethay aphgray, includingway ethay onesway atthay onday't avehay a ontrolcay inway ethay oolbartay.
          Esethay areway ethay amesay ettingssay a ashboardday idgetway ashay, uchsay asway owhay ethay etricmay isway aggregatedway
          (umsay, averageway, inmay, axmay, uniqueway ountcay, edianmay, orway a ercentilepay), arningway andway iticalcray evelslay, orientationway, axisway alescay,
          umericnay ucketsbay, andway orderway.
          Orfay Imelinetay, Areaway, Imetay ofway ayday, Eatmaphay, Ombocay, andway Atterscay itway alsoway ashay "Ortsay byay" (ountcay orway alphabeticallyway)
          andway "Efreshray everyway", ichwhay eloadsray ethay aphgray everyway ewfay econdssay.
          Ickclay Applyway otay edrawray ethay aphgray.
        </p>
        <h6 id="savedGraphs">
          <v-icon icon="mdi-content-save" />&nbsp;
          Avedsay Aphsgray
        </h6>
        <p>
          Ethay <v-icon icon="mdi-content-save" /> enumay avessay ethay urrentcay aphgray (itsway etypay, ieldsfay, optionsway, earchsay, andway iewvay),
          updatesway ethay oadedlay aphgray, orway oadslay a avedsay aphgray, includingway aphsgray aredshay ithway ouyay ( <v-icon icon="mdi-share-all" /> ).
          Avedsay aphsgray ancay ebay aredshay ithway olesray andway usersway andway organizedway inway oldersfay.
          "Addway urrentcay aphgray otay ashboardday" addsway itway otay anway <a href="help#arkime">Arkime ashboardday</a> asway a idgetway.
          Ouryay avedsay aphsgray ancay alsoway ebay anagedmay inway <a href="help#settings">Ettingssay</a>.
        </p>
        <h6 id="connections">
          <v-icon icon="mdi-sitemap" />&nbsp;
          Onnectioncay Aphsgray
        </h6>
        <p>
          Ethay Onnectionscay aphgray etypay (ichwhay eplacedray ethay oldway Onnectionscay agepay) awsdray a aphgray etweenbay ourcesay andway estinationday aluesvay ofway ouryay oosingchay.
          Elationshipsray aymay ebay isuallyvay eterminedday usingway isthay ethodmay.
          Orfay exampleway, etsay Srcay otay ipway.srcay andway Dstay otay ipway.dstay:ortpay otay eesay ichwhay ourcesay Ipsway alktay otay ichwhay estinationday IP andway ortpay ombinationscay.
          Odesnay atthay areway onlyway a ourcesay, onlyway a estinationday, orway othbay areway oloredcay ifferentlyday, asway ethay Srcay, Dstay, andway "Srcay &amp; dstay" ipschay owshay.
          Ethay Onnectioncay eetray andway Onnectioncay irclecay aphgray estypay awdray ethay amesay onnectionscay ifferentlyday.
        </p>
        <p>
          <em>
            <strong>Otenay:</strong>
            Ethay efaultday Srcay andway Dstay ieldsfay aymay ebay etsay inway ethay eneralgay ettingssay (Onnectionscay Srcay andway Onnectionscay Dstay).
          </em>
        </p>
        <dl class="dl-horizontal has-icons">
          <dt>Amplesay izesay</dt>
          <dd>Owhay anymay essionssay ethay aphgray isway uiltbay omfray.</dd>
          <dt>Inmay onnectionscay</dt>
          <dd>Ethay inimummay umbernay ofway essionssay etweenbay otway odesnay orfay emthay otay ebay ownshay.</dd>
          <dt>Eightway</dt>
          <dd>Atwhay izessay ethay odesnay andway inkslay: Essionssay, Acketspay, Otaltay Awray Esbytay, Otaltay Ataday Esbytay, orway Onenay.</dd>
          <dt><v-icon icon="mdi-circle-outline" /> Opuppay ieldsfay</dt>
          <dd>
            <v-icon icon="mdi-circle-outline" /> ickspay ethay ieldsfay ownshay inway ethay odenay opupspay,
            andway <v-icon icon="mdi-link" /> ethay ieldsfay ownshay inway ethay inklay opupspay.
          </dd>
          <dt>Ootray &amp; Epthday</dt>
          <dd>Onnectioncay eetray onlyway. Ethay osthay ethay eetray artsstay omfray (ethay usiestbay ourcesay byay efaultday), andway owhay anymay opshay otay ollowfay. Ickclay a odenay otay akemay itway ethay ootray.</dd>
          <dt>Axmay ownshay</dt>
          <dd>Onnectioncay irclecay onlyway. Owhay anymay ofway ethay usiestbay ostshay areway onway ethay ingray. Overhay a osthay orway a olorcay inway ethay egendlay otay ightlay upway onlyway itsway arcsway.</dd>
        </dl>
        <ul>
          <li>
            Overhay overway a odenay orway inklay orfay a opuppay ithway itsway essionssay, inkslay, andway ethay ieldsfay ouyay ickedpay.
            Ethay opuppay ancay idehay ethay odenay orway inklay untilway ethay aphgray isway edrawnray.
            Escway orway <v-icon icon="mdi-close" /> osesclay itway.
          </li>
          <li>Onnectionscay onlyway: agdray a odenay otay ocklay itway inway aceplay, andway ickclay <v-icon icon="mdi-lock-open" /> otay unlockway allway odesnay.</li>
          <li>Onnectionscay onlyway: <v-icon icon="mdi-plus-network" /> andway <v-icon icon="mdi-minus-network" /> increaseway orway ecreaseday ethay istanceday etweenbay odesnay.</li>
          <li><v-icon icon="mdi-format-font-size-increase" /> andway <v-icon icon="mdi-format-font-size-decrease" /> angechay ethay izesay ofway ethay odenay abelslay.</li>
          <li>Ollscray, orway ickclay <v-icon icon="mdi-magnify-plus" /> andway <v-icon icon="mdi-magnify-minus" />, otay oomzay inway andway outway.</li>
          <li><v-icon icon="mdi-download" /> ownloadsday a PNG ofway ethay aphgray.</li>
        </ul>
        <div class="mt-2">
          Etsay a "Aselinebay" imetay angeray otay owshay angeschay inway ethay etworknay byay
          ighlightinghay ewnay orway oldway onnectionscay appearingway inway andway isappearingday omfray ethay etworknay.
          Ouyay'llay eesay indicationsway extnay otay eachway odenay abellay andway inway odenay opupspay otay escribeday ethay atestay ofway eachway odenay:
          <ul>
            <li>Ewnay odesnay ( ✨) - inway actualway utbay otnay aselinebay esultsray.</li>
            <li>Oldway odesnay ( 🚫) - onlyway inway aselinebay esultsray.</li>
            <li>Othbay odesnay - inway othbay actualway andway aselinebay esultsray.</li>
          </ul>
        </div>
        <div class="mt-2">
          Onceway ouyay avehay electedsay a imetay angeray asway ouryay aselinebay, "Aselinebay Isibilityvay" owsshay:
          <ul>
            <li>Allway - allway odesnay</li>
            <li>Actualway - odesnay esentpray inway ethay "urrentcay" imeframetay ueryqay esultsray</li>
            <li>Aselinebay - odesnay esentpray inway ethay "aselinebay" imeframetay ueryqay esultsray</li>
            <li>Ewnay onlyway - odesnay esentpray inway ethay "urrentcay" utbay NOT ethay "aselinebay" imeframetay</li>
            <li>Aselinebay onlyway - odesnay esentpray inway ethay "aselinebay" utbay NOT ethay "urrentcay" imeframetay</li>
          </ul>
        </div>
      </div>

      <hr>

      <!-- HUNT -->
      <h3 id="hunt">
        <v-icon icon="mdi-eye" />&nbsp;
        Unthay
      </h3>
      <p>
        Ethay Unthay agepay ashay otway abstay, itsplay byay enwhay eythay ooklay atway essionssay:
        <strong>Earchsay onceway</strong> ( <v-icon icon="mdi-eye" /> ) earchessay ethay acketspay ofway essionssay ouyay alreadyway avehay,
        andway <strong>Eepkay atchingway</strong> ( <v-icon icon="mdi-autorenew" /> ) eepskay eckingchay ewnay essionssay asway eythay arriveway.
        Earchsay onceway andway ecurringray untshay eednay ethay Unthay ermissionpay (<code>packetSearch</code>), andway eriodicpay ueriesqay areway iddenhay byay <code>disableCron</code>.
      </p>
      <table class="arkime-table mb-3">
        <thead>
          <tr>
            <th>&nbsp;</th>
            <th>Ookslay atway</th>
            <th>Enwhay</th>
            <th>Ostcay</th>
            <th>Atwhay itway oesday ithway a atchmay</th>
          </tr>
        </thead>
        <tbody>
          <tr>
            <th><v-icon icon="mdi-eye" />&nbsp;Unthay (Earchsay onceway)</th>
            <td>Acketpay ontentscay: exttay, exhay orway egexray</td>
            <td>Onceway, overway ethay imetay angeray inway ethay earchsay arbay</td>
            <td>Eavyhay, eadsray ethay appcay, oneway unthay atway a imetay</td>
            <td>Addsway huntName andway huntId, otifiesnay, ancay aiseray a etectionday</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-eye-refresh" />&nbsp;Ecurringray unthay (Eepkay atchingway)</th>
            <td>Acketpay ontentscay ofway essionssay atthay atchmay anway expressionway</td>
            <td>Everyway ewfay inutesmay, onway ewnay essionssay</td>
            <td>Eavyhay, akestay urnstay ithway ethay otherway untshay</td>
            <td>Amesay asway a unthay</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-database-refresh" />&nbsp;Eriodicpay ueryqay (Eepkay atchingway)</th>
            <td>Essionsay ieldsfay Arkime indexedway, anyway expressionway</td>
            <td>Everyway inutemay, onway ewnay essionssay 90 econdssay ehindbay</td>
            <td>Eapchay</td>
            <td>Agstay, exportsway otay anotherway usterclay, otifiesnay, ancay aiseray a etectionday</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-file-code" />&nbsp;Etectionday ulesray, iptsscray andway uginsplay</th>
            <td>Ethay essionsay asway apturecay eessay itway</td>
            <td>Asway ethay acketspay arriveway</td>
            <td>Eapestchay</td>
            <td>Aisesray a etectionday</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-shield-alert" />&nbsp;Etectionsday agepay</th>
            <td colspan="4">
              Otnay a earchsay: ethay istlay otay iagetray ofway atwhay allway ofway ethay aboveway aisedray.
            </td>
          </tr>
        </tbody>
      </table>
      <p>
        A eriodicpay ueryqay atthay aisesray etectionsday andway a uleray inway a ulesray ilefay ancay ooklay alikeway.
        Useway a uleray enwhay ethay ieldsfay itway eedsnay areway ownknay atway apturecay imetay andway ethay uleray ancay ivelay inway a ilefay;
        useway a eriodicpay ueryqay orfay ieldsfay addedway aterlay, ikelay WISE ieldsfay orway agstay, orway enwhay usersway ithoutway accessway otay ethay ulesray ilesfay eednay otay akemay oneway.
      </p>
      <p>
        Ethay Earchsay onceway abtay allowsway usersway otay earchsay ithinway essionsay acketspay orfay exttay, otay indfay atwhay indexingway issedmay.
        Otay eginbay a unthay, ickclay ethay "Eatecray a acketpay earchsay objay" uttonbay otay ethay ightray ofway ethay abstay.
        Ethay ormfay artsstay ithway ichwhay essionssay otay earchsay: anway expressionway andway a imetay angeray.
        Eythay artstay asway ouryay earchsay onway ethay Essionssay agepay, osay arrowingnay ownday ethay essionssay erethay irstfay orksway ootay.
        Underway emthay, ethay ormfay owsshay owhay anymay essionssay ethay unthay illway earchsay, andway updatesway asway ouyay angechay emthay.
        Ethay estray ofway ethay ormfay isway escribedday elowbay:
      </p>
      <dl class="dl-horizontal dl-horizontal-wide">
        <dt>Amenay</dt>
        <dd>Ethay amenay ofway ethay unthay (ultiplemay untshay ancay avehay ethay amesay amenay)</dd>
        <dt>Axmay umbernay ofway acketspay otay examineway erpay essionsay</dt>
        <dd>Ethay aximummay umbernay ofway acketspay atthay ethay unthay illway earchsay ithinway eachway essionsay</dd>
        <dt>Otifiersnay</dt>
        <dd>Optionalway otifiersnay otay irefay enwhay erethay isway anway errorway, orway erethay areway atchesmay (everyway 10 inutesmay), orway enwhay ethay unthay isway ompletecay.</dd>
        <dt>Escriptionday</dt>
        <dd>Ethay escriptionday ofway ethay unthay (usefulway enwhay aringshay)</dd>
        <dt>Earchsay</dt>
        <dd>Ethay exttay otay earchsay orfay, asway asciiway, asecay ensitivesay asciiway, exhay, afesay egexray, orway afesay exhay egexray (RE2 axsyntay)</dd>
        <dt>Earchsay srcay/dstay acketspay</dt>
        <dd>Etherwhay otay earchsay ourcesay orway estinationday acketspay, orway othbay. Ustmay electsay atway eastlay oneway.</dd>
        <dt>Earchsay awray/eassembledray acketspay</dt>
        <dd>Etherwhay otay earchsay awray orway eassembledray acketspay</dd>
        <dt>Areshay ithway olesray</dt>
        <dd>Ethay olesray atthay ancay iewvay ethay esultsray.</dd>
        <dt>Usersway</dt>
        <dd>A ommacay eparatedsay istlay ofway usersway otay ebay addedway otay ethay unthay osay eythay ancay iewvay ethay esultsray.</dd>
        <dt>Ecurringray</dt>
        <dd>
          Otay eepkay earchingsay ewnay essionssay insteadway ofway earchingsay onceway, eatecray a ecurringray unthay onway ethay Eepkay atchingway abtay.
        </dd>
        <dt>Aiseray etectionsday</dt>
        <dd>
          Aiseray a etectionday orfay eachway atchedmay essionsay, ithway ethay amenay, everitysay andway otherway ettingssay ivengay.
          Ownshay enwhay ethay atabaseday ashay eenbay upgradedway, andway eedsnay oneway ofway ethay <code>detectionsCreateRoles</code> (efaultday arkimeAdmin) otay urntay onway orway angechay.
        </dd>
      </dl>
      <p>
        Onceway ethay unthay ashay eenbay eatedcray, itway illway ebay addedway otay ethay <strong>unthay objay ueueqay</strong>. Untshay unray oneway atway a imetay andway
        ancay ebay ausedpay osay atthay anotherway unthay ancay unray. Afterway a unthay ashay ompletedcay, itway illway ebay addedway otay
        ethay <strong>unthay objay istoryhay</strong>. Erehay, ouyay ancay openway ethay essionssay atthay atchedmay ethay unthay,
        erunray itway onway a imetay angeray ouyay ickpay ( <v-icon icon="mdi-refresh" /> ) orway epeatray itway overway itsway originalway imetay angeray ( <v-icon icon="mdi-repeat" /> ),
        angechay itsway escriptionday andway owhay itway isway aredshay ithway, orway eleteday itway omfray ethay istoryhay.
        Ouyay ancay alsoway ancelcay a unthay. Isthay implysay opsstay ethay acketpay earchingsay andway ovesmay ethay unthay otay ethay unthay istoryhay.
      </p>
      <p>
        Untshay addway <code>huntName</code> andway <code>huntId</code> ieldsfay otay ethay essionssay asway eythay atchmay.
        Ouyay ancay earchsay orfay esethay ieldsfay inway ethay essionssay earchsay arbay atway anyway imetay. Eletingday a unthay omfray ethay istoryhay
        oesday otnay emoveray esethay ieldsfay omfray ethay essionssay. Ifway erethay areway atchesmay andway ouyay avehay emoveray ivilegespray, ouyay
        ancay emoveray esethay ieldsfay byay ickingclay ethay <v-icon icon="mdi-close" /> uttonbay.
      </p>
      <p>
        <strong>Infoway:</strong> A ormalnay userway ancay onlyway iewvay/ausepay/eleteday eirthay ownway untshay (andway eesay ethay esultsray ofway untshay aredshay ithway emthay), utbay anway adminway ancay iewvay/ausepay/eleteday allway untshay.<br>
        <strong>Arningway:</strong> Ethay acketpay earchsay illway aketay a onglay imetay andway ossiblypay owslay ownday ethay iewervay ifway ouyay earchsay anymay essionssay.
        Usersway illway ebay alertedway ifway eythay areway ingtryay otay earchsay orfay oremay anthay 100,000 essionssay. Ormalnay usersway annotcay earchsay oremay anthay 1,000,000
        essionssay, andway adminsway annotcay earchsay oremay anthay 10,000,000 essionssay (esethay aluesvay ancay ebay overwrittenway inway ethay onfigcay).
      </p>
      <h6 id="periodicQueries">
        <v-icon icon="mdi-autorenew" />&nbsp;
        Eepkay atchingway
      </h6>
      <p>
        Ethay Eepkay atchingway abtay istslay ethay atchesway: eriodicpay ueriesqay ( <v-icon icon="mdi-database-refresh" /> ), ichwhay eckchay essionsay ieldsfay,
        andway ecurringray untshay ( <v-icon icon="mdi-eye-refresh" /> ), ichwhay alsoway earchsay acketpay ontentscay.
        "Ewnay atchway" asksway ichwhay oneway otay akemay. Expandway a atchway otay angechay itway.
        <br>
        A ecurringray unthay eepskay earchingsay ewnay essionssay atthay atchmay itsway expressionway, everyway osay anymay inutesmay, artingstay omfray ethay artstay imetay ickedpay orfay itway.
        Itway unsray a ewfay inutesmay ehindbay ownay. Etweenbay ookslay itway aitsway ( <v-icon icon="mdi-timer-sand" /> ),
        andway itway eepskay oinggay untilway ausedpay orway oppedstay. A oppedstay ecurringray unthay ovesmay otay ethay unthay istoryhay onway ethay Earchsay onceway abtay.
        <br>
        Eriodicpay Ueriesqay ancay agtay ethay essionssay atthay atchmay, orway agtay emthay andway endsay emthay otay anotherway usterclay,
        aiseray a etectionday orfay eachway essionsay atthay atchesmay (eedsnay oneway ofway ethay <code>detectionsCreateRoles</code>, efaultday arkimeAdmin),
        andway otifynay otifiersnay. Ethay ueryqay unsray againstway essionssay elayedday byay 90 econdssay otay akemay uresay allway
        updatesway avehay eenbay ompletedcay orfay atthay essionsay.
      </p>

      <template v-if="!$constants.DISABLE_DETECTIONS_UI">
        <hr>

        <!-- DETECTIONS -->
        <h3 id="detections">
          <v-icon icon="mdi-shield-alert-outline" />&nbsp;
          Etectionsday
        </h3>
        <p>
          Ethay Etectionsday agepay istslay ethay etectionday ecordsray aisedray byay ulesray ilesfay, iptsscray, uginsplay, untshay, andway eriodicpay ueriesqay.
          A ecordray isway oneway etectionday ofway a uleray; epeatsray ofway itway ilewhay itway isway illstay openway addway otay itsway ountcay insteadway ofway akingmay ewnay ecordsray.
          Ethay agepay earchessay ethay imetay angeray ickedpay inway ethay earchsay arbay.
          Otay urntay etectionsday onway, useway ethay amplesay ulesray, orway itewray ouryay ownway, eesay <a href="https://arkime.com/detections">arkimeway.omcay/etectionsday</a>.
        </p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Earchsay</dt>
          <dd>
            Anway expressionway overway ethay ecordsray, orfay exampleway <code>severity &gt;= medium &amp;&amp; ip == 10.0.0.0/8</code>.
            Ieldsfay autocompleteway asway ouyay etypay, andway <v-icon icon="mdi-arrow-expand" /> opensway a iggerbay editorway.
            Itway artsstay asway <code>status != archived</code> osay archivedway ecordsray areway iddenhay; earclay itway otay eesay everyway ecordray.
          </dd>
          <dt>Everitysay</dt>
          <dd>
            Ethay Ighhay, Ediummay, Owlay, andway Infoway ountscay. Ickclay oneway otay addway itway otay ethay earchsay, orfay exampleway <code>severity == high</code>.
          </dd>
          <dt>Ecordsray / Byay Uleray</dt>
          <dd>
            Ecordsray istslay eachway ecordray. Byay Uleray oupsgray emthay byay uleray ithway owhay anymay ecordsray andway ethay otaltay ountcay;
            ickclay a uleray otay eesay itsway ecordsray, orway a olumncay eaderhay otay ortsay byay itway.
          </dd>
          <dt>Etailsday</dt>
          <dd>
            Expandway a ecordray otay eesay itsway uleray, itsway efinitionday, ulesetray, ategorycay, eferencesray, ulnerabilitiesvay, MITRE ATT&amp;CK echniquestay,
            opescay, identifierway, ommunitycay ID, evidenceway, andway iagetray istoryhay.
            "Iewvay essionssay" opensway ethay Essionssay agepay atway ethay essionssay itway asway aisedray onway, andway ethay umbernay esidebay itway isway owhay anymay erethay areway.
          </dd>
          <dt>Iagetray</dt>
          <dd>
            Electsay ecordsray andway Escalateway, arkmay emthay Eedsnay Uningtay, Archiveway, orway Arkmay Ewnay emthay, ithway anway optionalway ommentcay.
            Iagetray isway aredshay byay everyoneway andway eedsnay oneway ofway ethay <code>detectionsTriageRoles</code> (efaultday arkimeAdmin).
          </dd>
        </dl>
        <p>
          Untshay andway Eriodicpay Ueriesqay ancay aiseray etectionsday ootay, ithway ethay uleray <code>hunt.&lt;id&gt;</code> orway <code>query.&lt;id&gt;</code>.
          Eythay areway atedday enwhay ethay essionsay appenedhay, andway eletingday ethay unthay orway ueryqay eepskay emthay.
        </p>
        <p>
          Essionssay ithway a etectionday avehay ethay <code>detection.id</code>, <code>detection.rule</code>, andway
          <code>detection.severity</code> ieldsfay, andway ethay Etectionsday ashboardday onway ethay Arkime agepay artschay emthay.
        </p>
        <p>
          A otday onway ethay Etectionsday enumay eansmay erethay areway ewnay etectionsday incesay ethay userway astlay openedway isthay agepay, inway ethay olorcay ofway ethay ighesthay everitysay.
          Etsay ethay owestlay everitysay atthay owsshay itway ithway Etectionsday Otday inway Ettingssay, Ediummay byay efaultday.
        </p>
      </template>

      <hr>

      <!-- FEATHERPRINT -->
      <h3 id="featherprint">
        <v-icon icon="mdi-fingerprint" />&nbsp;
        Featherprint
      </h3>
      <p>
        Featherprint isway assivepay eviceday ingerprintingfay. Itway uildsbay a ecordray orfay eachway IP omfray ethay ARP, DHCP, DNS/mDNS, NBNS, andway SSDP
        etadatamay Arkime alreadyway apturescay: ethay eviceday's MAC addressway (andway eviouspray Acsmay), osthay amesnay, advertisedway ervicessay,
        DHCP andway SSDP attributesway, irstfay andway astlay eensay imestay, andway a assificationclay (interpray, omecastchray, indowsway_pcay, andway osay onway).
        Ethay iewervay eepskay ethay ecordsray upway otay ateday orfay ethay ubnetssay ouryay administratorway onfiguredcay, ecordsray a istoryhay ofway angeschay,
        andway aisesray a <a href="help#detections">etectionday</a> orfay ewnay orway angedchay evicesday.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-format-list-bulleted" /> Ackedtray Ipsway</dt>
        <dd>
          Ethay evicesday inway ethay atchedway ubnetssay, ithway eirthay IP, MAC, amenay, assificationclay, andway astlay eensay imetay.
          Ilterfay byay IP, MAC, amenay, assificationclay, orway DHCP endorvay, ickclay a eaderhay otay ortsay,
          andway expandway a owray otay eesay ethay eviceday's etailsday andway angechay istoryhay.
          Ickclay anway IP, MAC, orway amenay orfay itsway <a href="help#valueMenu">aluevay enumay</a>.
          Isthay istlay isway emptyway ifway onay ubnetssay areway onfiguredcay.
          Ithway oremay anthay 10,000 evicesday, onlyway ethay 10,000 ostmay ecentlyray eensay areway istedlay, andway ethay agepay ayssay osay.
        </dd>
        <dt><v-icon icon="mdi-magnify" /> Ookuplay</dt>
        <dd>
          Ingerprintsfay anyway IP onway emandday omfray ethay essionssay inway ethay imetay angeray ouyay ickpay (15 inutesmay otay 30 aysday).
          Ipsway etgay eassignedray, osay itway eadsray ethay ewestnay essionssay irstfay andway opsstay erewhay ethay IP asway astlay onway anotherway eviceday's MAC; atthay eviceday isway ownshay asway Earlierway Eviceday.
          A MAC atthay answeredway orfay ethay IP alongsideway ethay urrentcay oneway, uchsay asway anway ARP oofspay, isway ownshay asway Onflictingcay Eviceday andway oesnday't opstay itway; ARP andway DHCP Acsmay areway onlyway omparedcay ithway eirthay ownway indkay, incesay a idgebray orway oxypray ARP ancay owshay oneway eviceday ithway otway.
          A ookuplay isway otnay avedsay andway oesnday't aiseray alertsway.
          Everyway IP's <a href="help#valueMenu">aluevay enumay</a> ashay a "Featherprint Ookuplay" itemway atthay opensway isthay.
        </dd>
        <dt><v-icon icon="mdi-shield-alert-outline" /> Etectionsday</dt>
        <dd>
          Opensway ethay Etectionsday agepay onway Featherprint's openway etectionsday.
          A ewnay orway angedchay eviceday, uchsay asway a ewnay IP orway MAC, orway a angedchay MAC, amenay, orway ervicesay, aisesray a etectionday
          onway ethay ewestnay essionsay atthay owsshay ethay angechay, ithway a uleray orfay eachway indkay ofway angechay, ikelay <code>featherprint.changeMac</code>.
          Iagetray emthay erethay ikelay anyway otherway etectionday; ethay Omfray "Featherprint" ipchay indsfay emthay allway.
        </dd>
      </dl>
      <p>
        "Efreshray Everyway" eloadsray ethay agepay onway a imertay, andway overinghay <v-icon icon="mdi-progress-clock" /> owsshay owhay arfay ethay
        ackgroundbay anscay ashay ottengay. Ackedtray Ipsway eednay ethay atabaseday upgradedway otay ersionvay 89, andway itsway etectionsday eednay ersionvay 92; Ookuplay orksway ithoutway eitherway.
        Eesay <a href="help#featherprintadmin">Featherprint adminway</a> orfay owhay itway isway onfiguredcay.
      </p>

      <hr>

      <!-- FILES -->
      <h3 id="files">
        <v-icon icon="mdi-file-multiple-outline" />&nbsp;
        Ilesfay
      </h3>
      <p>
        Ethay Ilesfay agepay owsshay a abletay iewvay ofway ethay PCAP ilesfay ichwhay avehay eenbay ittenwray.
        Byay efaultday itway owsshay ethay ilefay umbernay, odenay, amenay, etherwhay ethay ilefay isway ockedlay, ethay irstfay ateday, andway ethay ilefay izesay.
        Useway ethay olumncay enumay otay addway oremay olumnscay, uchsay asway ethay astlay ateday, acketspay, essionssay, encodingway, andway ompressioncay.
        Earchsay ethay ilesfay byay amenay.
      </p>

      <hr>

      <!-- STATS -->
      <h3 id="stats">
        <v-icon icon="mdi-chart-line" />&nbsp;
        Atsstay
      </h3>
      <p>
        Erethay areway everalsay abstay atthay ontaincay atisticsstay aboutway ouryay apturecay odesnay andway atabaseday andway areway enumeratedway elowbay.
        Ethay atabaseday abstay ependday onway ichwhay atabaseday ouryay usterclay usesway.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-chart-areaspline" />&nbsp;
          Apturecay Aphsgray
        </h6>
        <p>
          Ethay Apturecay Aphsgray abtay isplaysday ealray imetay aphsgray epresentingray atwhay ethay apturecay odenay isway oingday.
          Argerlay aluesvay areway overplottedway inway uccessivelysay arkerday olorscay.
          Overhay overway ethay aphgray otay eesay atwhay eachway apturecay odenay isway apturingcay atway anyway ecificspay imetay.
        </p>
        <p>
          <strong>Iptay:</strong>
          Esethay aphsgray areway 1440 ixelspay ideway (4 ourshay ofway ataday atway 10 econdsay intervalsway).
          Expandway ouryay owserbray indowway otay atway eastlay 1500 ixelspay ideway orfay estbay iewingvay orway ouyay illway ebay ownshay a orizontalhay ollscray arbay (ewway).
        </p>
        <p>
          "Apcay Estartsray" awsdray a ashedday inelay onway ethay aphsgray eachway imetay ethay apturecay odenay artedstay, overhay overway itway orfay ethay imetay.
          Itway isway alsoway onway ethay Apturecay Atisticsstay abtay, orfay ethay aphsgray ownshay enwhay a owray ofway ethay abletay isway openedway.
        </p>
        <h6>
          <v-icon icon="mdi-speedometer" />&nbsp;
          Apturecay Atisticsstay
        </h6>
        <p>
          Ethay Apturecay Atisticsstay abtay isplaysday informationway orfay eachway apturecay odenay,
          eitherway asway a ashboardday ofway odenay ardscay ( <v-icon icon="mdi-view-dashboard-outline" /> ) orway asway a abletay ( <v-icon icon="mdi-table" /> ).
          Inway ethay abletay, useway ethay olumncay onfigcay opdray ownday otay angechay ichwhay olumnscay areway ownshay.
        </p>
        <dl class="dl-horizontal">
          <dt>Odenay</dt>
          <dd>Ethay amenay ofway ethay apturecay odenay</dd>
          <dt>Imetay</dt>
          <dd>Ethay imetay eportedray byay ethay apturecay odenay</dd>
          <dt>Essionssay</dt>
          <dd>Ethay umbernay ofway essionssay urrentlycay eingbay onitoredmay inway emorymay</dd>
          <dt>Eefray Acespay</dt>
          <dd>Eefray acespay acrossway allway onfiguredcay isksday</dd>
          <dt>CPU</dt>
          <dd>CPU ercentagepay atthay Arkime isway usingway</dd>
          <dt>Emorymay</dt>
          <dd>Amountway ofway emorymay atthay Arkime isway usingway</dd>
          <dt>Acketpay Q</dt>
          <dd>Umbernay ofway acketspay atthay areway aitingway otay ebay ocessedpray</dd>
          <dt>Iskday Q</dt>
          <dd>Umbernay ofway ocksblay ofway ataday atthay areway aitingway otay ebay ittenwray otay iskday</dd>
          <dt>ES Q</dt>
          <dd>Umbernay ofway atabaseday equestsray atthay areway aitingway otay ebay entsay</dd>
          <dt>Acketpay/s</dt>
          <dd>Ethay umbernay ofway acketspay atthay eway'evay eceivedray atthay arenway't orruptcay atthay eway tryay otay addway otay a packetQ erpay econdsay</dd>
          <dt>Esbytay/s</dt>
          <dd>Ethay izesay ofway allway ethay acketspay atthay eway'evay eceivedray atthay arenway't orruptcay atthay eway tryay otay addway otay a packetQ erpay econdsay</dd>
          <dt>Essionssay/s</dt>
          <dd>Umbernay ofway essionssay entsay otay ethay atabaseday erpay econdsay</dd>
          <dt>Acketpay Opsdray/s</dt>
          <dd>Umbernay ofway oppeddray acketspay asway eportedray byay ethay OS orway etworknay ardcay (Arkime evernay eessay esethay) erpay econdsay</dd>
          <dt>Itsbay/Ecsay</dt>
          <dd>Amesay asway Esbytay/s utbay inway itsbay erpay econdsay</dd>
          <dt>Ittenwray Esbytay/s</dt>
          <dd>Ethay izesay ofway allway ethay acketspay atthay Arkime isway oinggay otay itewray otay iskday erpay econdsay</dd>
          <dt>Unwrittenway Esbytay/s</dt>
          <dd>Ethay izesay ofway allway ethay acketspay atthay Arkime isnway't oinggay otay itewray otay iskday, utbay atthay eway ocessedpray, erpay econdsay</dd>
          <dt>Activeway TCP/UDP/ICMP/SCTP/ESP Essionssay</dt>
          <dd>Umbernay ofway essionssay ofway eachway otocolpray Arkime isway urrentlycay onitoringmay</dd>
          <dt>Usedway Acespay</dt>
          <dd>Acespay usedway acrossway allway onfiguredcay isksday</dd>
          <dt>ES Ealthhay Esponseray MS</dt>
          <dd>Owhay onglay ethay atabaseday ealthhay eckchay ooktay</dd>
          <dt>Osingclay Q</dt>
          <dd>Umbernay ofway TCP essionssay atthay avehay eceivedray a FIN andway Arkime isway aitingway otay eesay ifway itway actuallyway osedclay</dd>
          <dt>Aitingway Q</dt>
          <dd>Umbernay ofway essionssay atthay areway eadyray otay ebay ittenwray utbay areway aitingway onway anway asynchronousway equestray (iseway, uginsplay) otay inishfay</dd>
          <dt>Activeway Agmentsfray</dt>
          <dd>Umbernay ofway acketspay atthay areway aitingway onway emainingray IP agmentsfray otay owshay upway</dd>
          <dt>Agmentsfray Oppeddray/Ecsay</dt>
          <dd>Umbernay ofway acketspay atthay ereway oppeddray ecausebay agfray overloadway orway imeoutstay</dd>
          <dt>Otaltay Oppeddray/Ecsay</dt>
          <dd>Umsay ofway ethay inputsway oppeddray andway overloadway etricsmay</dd>
          <dt>ES Essionsay Esbytay/Ecsay</dt>
          <dd>Ethay izesay ofway ethay essionsay ocumentsday entsay otay ethay atabaseday erpay econdsay</dd>
          <dt>Overloadway Opsdray/s</dt>
          <dd>Umbernay ofway acketspay oppeddray ecausebay erethay asway onay acketpay ueueqay atthay asway eefray otay ocesspray emthay onway</dd>
          <dt>Upday Opsdray/s</dt>
          <dd>Umbernay ofway uplicateday acketspay oppeddray erpay econdsay</dd>
          <dt>ES Opsdray/s</dt>
          <dd>Umbernay ofway atabaseday equestsray atthay ereway oppeddray ecausebay ofway ueueqay overflowway erpay econdsay</dd>
          <dt>ES Essionsay Izesay/Ecsay</dt>
          <dd>Ethay averageway izesay ofway ethay essionsay ocumentsday entsay otay ethay atabaseday</dd>
          <dt>Etentionray</dt>
          <dd>Owhay arfay ackbay ethay odenay's oldestway PCAP oesgay</dd>
          <dt>Artstay Imetay / Unningray Imetay</dt>
          <dd>Enwhay ethay apturecay ocesspray artedstay, andway owhay onglay itway ashay eenbay unningray</dd>
          <dt>Arkime Ersionvay</dt>
          <dd>Ethay ersionvay ofway Arkime ethay apturecay odenay isway unningray</dd>
        </dl>
        <p>
          <em>
            <strong>Iptay:</strong>
            Ickclay ethay <v-icon icon="mdi-plus" /> uttonbay otay isplayday aphsgray aboutway ethay abletay informationway.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-server" />&nbsp;
          ES Odesnay
        </h6>
        <p>
          Ethay ES Odesnay abtay isplaysday informationway orfay eachway OpenSearch/Elasticsearch odenay, asway a ashboardday orway a abletay.
          Inway ethay abletay, useway ethay olumncay onfigcay opdray ownday otay angechay ichwhay olumnscay areway ownshay.
          A <code>dbAdmin</code> ancay excludeway orway includeway a odenay orway itsway IP omfray ardshay allocationway usingway ethay owray enumay.
        </p>
        <dl class="dl-horizontal">
          <dt>Amenay</dt>
          <dd>Ethay amenay ofway ethay ES odenay</dd>
          <dt>Ocumentsday</dt>
          <dd>Ethay otaltay umbernay ofway ocumentsday atthay isthay odenay ashay ingestedway</dd>
          <dt>Iskday Usedway</dt>
          <dd>Ethay iskday usedway orfay OpenSearch/Elasticsearch orestay</dd>
          <dt>Iskday Eefray</dt>
          <dd>Ethay iskday eefray orfay OpenSearch/Elasticsearch orestay</dd>
          <dt>Eaphay Izesay</dt>
          <dd>JVM eaphay usedway inway esbytay</dd>
          <dt>OS Oadlay</dt>
          <dd>Urrentlycay alculatedcay averageway oadlay ofway ethay emsystay</dd>
          <dt>CPU</dt>
          <dd>CPU usageway inway ercentpay</dd>
          <dt>Eadray/s</dt>
          <dd>Ethay umbernay ofway esbytay eadray acrossway allway evicesday usedway byay OpenSearch/Elasticsearch erpay econdsay</dd>
          <dt>Itewray/s</dt>
          <dd>Ethay umbernay ofway esbytay ittenwray acrossway allway evicesday usedway byay OpenSearch/Elasticsearch erpay econdsay</dd>
          <dt>Earchsay/s</dt>
          <dd>Urrentcay ueryqay asephay operationsway erpay econdsay</dd>
          <dt>Ollsscray/s</dt>
          <dd>Ollscray operationsway erpay econdsay</dd>
          <dt>IP</dt>
          <dd>IP ofway ethay odenay</dd>
          <dt>IP Excludedway</dt>
          <dd>Isway ethay odenay urrentlycay excludedway byay IP</dd>
          <dt>Odenay Excludedway</dt>
          <dd>Isway ethay odenay urrentlycay excludedway byay odenay amenay</dd>
          <dt>Onnay Eaphay Izesay</dt>
          <dd>Emorymay eingbay usedway atthay isnway't onway ethay eaphay</dd>
          <dt>Earchsay Imetay</dt>
          <dd>Imetay entspay earchingsay</dd>
          <dt>Itewray Askstay</dt>
          <dd>Ompletedcay andway ejectedray itewray askstay, andway ethay itewray ueueqay imitlay</dd>
          <dt>Othay/Armway &amp; Onezay</dt>
          <dd>Ethay odenay's othay/armway andway onezay attributesway</dd>
          <dt>Ardsshay &amp; Egmentssay</dt>
          <dd>Umbernay ofway ardsshay andway egmentssay onway ethay odenay</dd>
          <dt>Uptimeway &amp; Ersionvay</dt>
          <dd>Owhay onglay ethay odenay ashay eenbay unningray, andway itsway ersionvay</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-database" />&nbsp;
          ES Indicesway
        </h6>
        <p>
          Ethay ES Indicesway abtay isplaysday a abletay ontainingcay informationway orfay eachway OpenSearch/Elasticsearch indexway.
          Easeplay useway ethay olumncay onfigcay opdray ownday otay angechay ichwhay ieldsfay areway ownshay.
          A <code>dbAdmin</code> ancay eleteday (ithway ataday emovalray ivilegespray), optimizeway, oseclay orway openway, andway inkshray anway indexway usingway ethay owray enumay.
        </p>
        <dl class="dl-horizontal">
          <dt>Amenay</dt>
          <dd>Ethay amenay ofway ethay indexway</dd>
          <dt>Ocumentsday</dt>
          <dd>Ethay umbernay ofway ocumentsday inway ethay indexway</dd>
          <dt>Iskday Izesay</dt>
          <dd>Ethay izesay ofway ethay OpenSearch/Elasticsearch orestay orfay isthay indexway</dd>
          <dt>Ardsshay</dt>
          <dd>Umbernay ofway ardsshay eatedcray orfay isthay indexway</dd>
          <dt>Egmentssay</dt>
          <dd>Umbernay ofway egmentssay orfay isthay indexway</dd>
          <dt>Eplicasray</dt>
          <dd>Umbernay ofway eplicasray orfay ethay imarypray ardshay inway isthay indexway</dd>
          <dt>Emorymay</dt>
          <dd>Owhay uchmay emorymay isway usedway orfay isthay indexway</dd>
          <dt>Ealthhay</dt>
          <dd>Ethay ealthhay ofway ethay indexway (eengray, ellowyay, orway edray)</dd>
          <dt>Atusstay</dt>
          <dd>Etherwhay anway indexway isway openway orway osedclay</dd>
          <dt>Eatedcray Ateday</dt>
          <dd>Enwhay ethay indexway asway eatedcray</dd>
          <dt>Urrentcay Ueryqay Asephay Opsway</dt>
          <dd>Earchessay urrentlycay unningray onway ethay indexway's imarypray ardsshay</dd>
          <dt>UUID</dt>
          <dd>Ethay internalway UUID orfay ethay indexway</dd>
          <dt>Othay/Armway</dt>
          <dd>Etherwhay ethay indexway isway onway othay orway armway odesnay</dd>
          <dt>Ardsshay/Odenay</dt>
          <dd>Ethay aximummay umbernay ofway ethay indexway's ardsshay allowedway onway oneway odenay</dd>
          <dt>ES Ersionvay</dt>
          <dd>Ethay ersionvay ethay indexway asway eatedcray ithway</dd>
          <dt>Iskday Erpay Ocday</dt>
          <dd>Ethay averageway iskday usedway erpay ocumentday</dd>
          <dt>Odeccay</dt>
          <dd>Ethay indexway's ompressioncay odeccay</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-format-list-checks" />&nbsp;
          ES Askstay
        </h6>
        <p>
          Ethay ES Asktay abtay isplaysday a abletay ontainingcay informationway orfay eachway OpenSearch/Elasticsearch asktay.
          Easeplay useway ethay olumncay onfigcay opdray ownday otay angechay ichwhay ieldsfay areway ownshay.
        </p>
        <p>
          Enwhay essionssay areway oredstay inway OpenSearch/Elasticsearch, ethay abtay ancay alsoway owshay ethay astlay 100 orway 25 owestslay essionsay earchessay isthay iewervay inishedfay incesay itway artedstay.
          Elapsedway isway owhay onglay ethay iewervay aitedway, andway ES Imetay isway owhay onglay OpenSearch/Elasticsearch ayssay ethay earchsay ooktay.
          Etchingfay ethay extnay agespay ofway a igbay earchsay isway onlyway istedlay enwhay itway isway oneway ofway ethay owestslay orway ailsfay.
          Onlyway a <code>dbAdmin</code> eessay ethay exttay andway errorsway ofway ethay earchessay.
          Earchessay ethay iewervay unsray inway ethay ackgroundbay avehay a amenay inway arenthesespay asway ethay userway, ikelay <code>(hunt:userid)</code>, <code>(cron:userid)</code> orfay a eriodicpay ueryqay, orway <code>(featherprint)</code>.
        </p>
        <dl class="dl-horizontal">
          <dt>Actionway</dt>
          <dd>Ethay actionway atthay ethay asktay isway erformingpay</dd>
          <dt>Escriptionday</dt>
          <dd>Oremay etailday aboutway ethay actionway atthay isway eingbay erformedpay</dd>
          <dt>Artstay Imetay</dt>
          <dd>Ethay imetay atthay ethay asktay asway initiatedway (ethay asktay isway emovedray omfray isthay istlay uponway ompletioncay)</dd>
          <dt>Unningray Imetay</dt>
          <dd>Ethay amountway ofway imetay atthay ethay asktay ashay akentay</dd>
          <dt>Ildrenchay</dt>
          <dd>Ethay umbernay ofway ildchay askstay associatedway ithway isthay asktay</dd>
          <dt>Userway</dt>
          <dd>Ethay Arkime userway atthay artedstay ethay asktay</dd>
          <dt>Ancellablecay</dt>
          <dd>Ancay ethay asktay ebay oppedstay</dd>
          <dt>ID</dt>
          <dd>Ethay asktay idway</dd>
          <dt>Etypay</dt>
          <dd>Ethay etypay ofway asktay</dd>
        </dl>
        <p>
          <em>
            <strong>Iptay:</strong>
            A <code>dbAdmin</code> ancay ancelcay a asktay byay ickingclay ethay
            <v-icon icon="mdi-delete" /> uttonbay, orway everyway ancellablecay asktay ithway "Ancelcay Allway Askstay".
            Isthay isway usefulway enwhay ouyay unray a ueryqay atthay isway akingtay ongerlay anthay intendedway.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-sitemap" />&nbsp;
          ES Ardsshay
        </h6>
        <p>
          Ethay ES Ardsshay abtay isplaysday a atrixmay ontainingcay ethay ES indicesway andway odesnay.
          Eachway ellcay escribesday ethay umbernay ofway ardsshay atthay atthay indexway ashay inway atthay articularpay odenay.
          <span class="arkime-badge arkime-badge--grey">Aygray</span> eansmay itway's anway alternateway ardshay andway ethay
          <span
            class="arkime-badge"
            :style="{backgroundColor: 'rgb(var(--v-theme-primary))', color: 'rgb(var(--v-theme-button-fg))'}">otherway olorcay</span> eansmay itway's a imarypray ardshay.
          Overhay overway a ellcay otay etgay oremay informationway.
          A <code>dbAdmin</code> ancay explainway whyay a ardshay isnway't allocatedway, orway eleteday unassignedway ardsshay.
        </p>
        <h6>
          <v-icon icon="mdi-lifebuoy" />&nbsp;
          ES Ecoveryray
        </h6>
        <p>
          Ethay ES Ecoveryray abtay isplaysday a abletay ontainingcay informationway orfay eachway OpenSearch/Elasticsearch indexway
          ecoveryray.  Byay efaultday itway onlyway owsshay informationway aboutway indicesway illstay aitingway otay ebay ecoveredray.
          Itway isway a implesay iewvay ofway ethay <code>/_cat/recovery</code> OpenSearch/Elasticsearch API.
        </p>
        <dl class="dl-horizontal">
          <dt>Indexway</dt>
          <dd>Ethay indexway amenay</dd>
          <dt>Ardshay</dt>
          <dd>Ethay ardshay umbernay</dd>
          <dt>Imetay</dt>
          <dd>Ethay ecoveryray imetay</dd>
          <dt>Etypay</dt>
          <dd>Ethay ecoveryray etypay</dd>
          <dt>Agestay</dt>
          <dd>Ethay ecoveryray agestay</dd>
          <dt>Srcay Osthay</dt>
          <dd>Ethay ourcesay osthay</dd>
          <dt>Srcay Odenay</dt>
          <dd>Ethay ourcesay odenay amenay</dd>
          <dt>Dstay Osthay</dt>
          <dd>Ethay argettay osthay</dd>
          <dt>Dstay Odenay</dt>
          <dd>Ethay argettay odenay amenay</dd>
          <dt>Ilesfay</dt>
          <dd>Ethay umbernay ofway ilesfay otay ecoverray</dd>
          <dt>Ilesfay Ecoveredray</dt>
          <dd>Ethay ilesfay ecoveredray</dd>
          <dt>Ilesfay %</dt>
          <dd>Ethay ercentpay ofway ilesfay ecoveredray</dd>
          <dt>Ilesfay otaltay</dt>
          <dd>Ethay otaltay umbernay ofway ilesfay</dd>
          <dt>Esbytay</dt>
          <dd>Ethay umbernay ofway esbytay otay ecoverray</dd>
          <dt>Esbytay Ecoveredray</dt>
          <dd>Ethay esbytay ecoveredray</dd>
          <dt>Esbytay %</dt>
          <dd>Ethay ercentpay ofway esbytay ecoveredray</dd>
          <dt>Esbytay otaltay</dt>
          <dd>Ethay otaltay umbernay ofway esbytay</dd>
          <dt>Anslogtray</dt>
          <dd>Ethay umbernay ofway anslogtray opsway otay ecoverray</dd>
          <dt>Anslogtray Ecoveredray</dt>
          <dd>Ethay anslogtray opsway ecoveredray</dd>
          <dt>Anslogtray %</dt>
          <dd>Ethay ercentpay ofway anslogtray opsway ecoveredray</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-database" />&nbsp;
          Arkstoreway, ClickHouse, PostgreSQL &amp; Itesqlay
        </h6>
        <p>
          Enwhay essionssay areway oredstay inway arkstoreway, ethay AS Atsstay abtay owsshay itsway izesay onway iskday, ethay iewervay's emorymay andway earchessay, andway
          owhay ullfay eachway achecay isway andway owhay oftenway itway ashay ethay answerway. Eachway iewervay ashay itsway ownway emorymay, earchessay, andway achescay.
          Ethay AS Indicesway abtay owsshay ethay essionssay, izesay, andway imetay angeray ofway eachway indexway, andway ethay AS Ueriesqay abtay ethay unningray andway ueuedqay earchessay.
          A <code>dbAdmin</code> ancay illkay a earchsay andway opdray (ithway ataday emovalray ivilegespray) anway indexway.
        </p>
        <p>
          Enwhay essionssay areway oredstay inway ClickHouse, ethay CH Ueriesqay andway CH Artitionspay abstay owshay ethay unningray ueriesqay andway ethay
          izesay, owsray, andway emorymay ofway eachway artitionpay. Enwhay ethay usterclay orway usersway atabaseday isway PostgreSQL, ethay PG Ueriesqay andway PG Ablestay
          abstay owshay ethay amesay orfay itsway ueriesqay andway ablestay.
          A <code>dbAdmin</code> ancay illkay a ueryqay, optimizeway orway opdray (ithway ataday emovalray ivilegespray) a artitionpay, andway acuumvay a abletay.
        </p>
        <p>
          Ethay AS Ueriesqay andway CH Ueriesqay abstay ancay owshay ethay unningray ueriesqay, orway ethay astlay 100 orway 25 owestslay ueriesqay isthay iewervay inishedfay incesay itway artedstay.
          Onlyway a <code>dbAdmin</code> eessay ethay exttay andway errorsway ofway ethay ueriesqay.
          Earchessay ethay iewervay unsray inway ethay ackgroundbay avehay a amenay inway arenthesespay asway ethay userway, ikelay <code>(hunt:userid)</code>, <code>(cron:userid)</code> orfay a eriodicpay ueryqay, orway <code>(featherprint)</code>.
        </p>
        <p>
          Enwhay ethay usterclay orway usersway atabaseday isway Itesqlay, ethay Itesqlay abtay owsshay ethay izesay ofway eachway ilefay, ethay acespay eftlay onway itsway iskday, andway ethay
          owsray andway izesay ofway eachway abletay. Ethay ablestay areway ountedcay atway ostmay onceway a inutemay, esslay oftenway orfay a igbay atabaseday.
        </p>
      </div>

      <hr>

      <!-- HISTORY -->
      <h3 id="history">
        <v-icon icon="mdi-history" />&nbsp;
        Istoryhay
      </h3>
      <p>
        Ethay Istoryhay agepay ovidespray ethay abilityway otay iewvay Arkime actionsway andway ueriesqay.
        Itway isway usableway othbay asway a istoryhay orfay a userway andway orfay auditingway abilitiesway
        orfay anway adminway. A onnay-adminway userway ancay onlyway iewvay eirthay ownway actionsway. Anway adminway
        userway ancay iewvay allway usersway' actionsway.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-magnify" /> Earchsay</dt>
        <dd>
          Ainplay exttay, ithway onay <code>==</code>, <code>!=</code>, <code>&lt;</code> orway <code>&gt;</code>,
          indsfay ethay istoryhay itemsway osewhay expressionway, userway, API orway iewvay ontainscay itway.
          Anythingway elseway isway anway expressionway ofway ethay istoryhay ieldsfay, orfay exampleway
          <code>api == /api/sessions &amp;&amp; query.time &gt; 1000</code> orway <code>records.filtered == 0</code>.
          Ethay ieldsfay areway <code>user</code>, <code>api</code>, <code>method</code>, <code>page</code>,
          <code>expression</code>, <code>view</code>, <code>view.expression</code>, <code>query</code>,
          <code>range</code> (econdssay), <code>query.time</code> (illisecondsmay), <code>records.returned</code>,
          <code>records.filtered</code> andway <code>records.total</code>; adminsway ancay alsoway earchsay <code>forced.expression</code>.
          Ombinecay emthay ithway <code>&amp;&amp;</code>, <code>||</code>, <code>!</code> andway arenthesespay, andway atchmay ithway
          <code>*</code> andway <code>?</code> ildcardsway, istslay ikelay <code>[GET,POST]</code>, <code>/regex/</code> andway <code>EXISTS!</code>;
          onway ethay expressionway, iewvay andway ueryqay ieldsfay <code>*text*</code> ignoresway asecay.
          Ieldsfay andway aluesvay autocompleteway asway ouyay etypay, andway <v-icon icon="mdi-arrow-expand" /> opensway a iggerbay editorway.
        </dd>
        <dt><v-icon icon="mdi-clock-outline" /> Imetay angeray</dt>
        <dd>Ilterfay istoryhay byay a imetay angeray usingway ethay imetay ontrolscay underway ethay earchsay arbay.</dd>
        <dt><v-icon icon="mdi-account-circle" /> Allway / Myay</dt>
        <dd>Adminsway ancay itchsway etweenbay eeingsay everyoneway's istoryhay andway onlyway eirthay ownway. A earchsay ithway <code>user ==</code> orway <code>user !=</code> ickspay ethay usersway itselfway, osay ethay uttonbay isway offway ilewhay itway oesday.</dd>
        <dt><v-icon icon="mdi-sort" /> Ortsay</dt>
        <dd>Ortsay istoryhay byay ickingclay anyway olumncay eaderhay.</dd>
        <dt><v-icon icon="mdi-plus" /> Expandway</dt>
        <dd>Isplaysday oremay informationway aboutway a istoryhay itemway.</dd>
        <dt><v-icon icon="mdi-folder-open" /> Openway</dt>
        <dd>
          "Oesgay otay" ethay istoryhay itemway, openingway ethay agepay atthay ethay actionway/ueryqay asway issuedway omfray.
          Isthay isway onlyway availableway orfay ethay ainmay GET equestsray omfray a agepay ithinway ethay applicationway.
        </dd>
        <dt><v-icon icon="mdi-trash-can-outline" /> Eleteday</dt>
        <dd>Adminsway ithway ataday emovalray ivilegespray ancay eleteday istoryhay itemsway.</dd>
      </dl>

      <hr>

      <!-- UPLOAD -->
      <h3 id="upload">
        <v-icon icon="mdi-tray-arrow-up" />&nbsp;
        Uploadway
      </h3>
      <p>
        Ethay Uploadway agepay uploadsway a PCAP ilefay otay ebay ocessedpray byay Arkime, ithway optionalway ommacay eparatedsay agstay addedway otay itsway essionssay.
        Itway onlyway appearsway enwhay ouryay administratorway ashay onfiguredcay anway <code>uploadCommand</code> andway ouyay avehay oneway ofway ethay
        <code>uploadRoles</code> (arkimeUser byay efaultday).
      </p>

      <hr>

      <!-- SETTINGS -->
      <h3 id="settings">
        <v-icon icon="mdi-cog" />&nbsp;
        Ettingssay
      </h3>
      <p>
        Ethay Ettingssay agepay allowsway orfay eneralgay userway asedbay ettingssay otay ebay anagedmay andway isway eparatedsay intoway ifferentday abstay.
        Anway adminway ancay updateway ethay ettingssay ofway anyway userway.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-cog" />&nbsp;
          Eneralgay
        </h6>
        <div>
          Erehay, a userway ancay:
          <ul>
            <li>Anagemay eirthay imezonetay ormatfay (ocallay, ocallay ithway imetay onezay, orway UTC) andway etherwhay otay owshay illisecondsmay</li>
            <li>Etsay eirthay artstay agepay (Arkime, Essionssay orway Etectionsday)</li>
            <li>Etsay ethay owestlay everitysay atthay owsshay a otday onway ethay Etectionsday enumay (Ighhay, Ediummay, Owlay, Infoway, orway Offway)</li>
            <li>Etsay ichwhay essionsay etailday abtay opensway irstfay (Etailsday, Acketspay, Arkshay, orway ethay astlay oneway usedway)</li>
            <li>Etsay eirthay efaultday essionsay etailday acketspay ormatfay</li>
            <li>Etsay eirthay efaultday umbernay ofway acketspay eturnedray</li>
            <li>Etsay ethay efaultday orfay owingshay orway idinghay acketpay infoway (imestampstay)</li>
            <li>Anagemay etherwhay otay issueway a ueryqay onway Essionssay agepay oadlay</li>
            <li>Etsay eirthay efaultday Essionssay abletay ortsay</li>
            <li>Etsay eirthay efaultday SPI Aphgray ieldfay</li>
            <li>Etsay eirthay efaultday Onnectionscay ourcesay andway estinationday ieldsfay, usedway byay ethay SPI Aphgray onnectionscay aphsgray</li>
            <li>Ickpay upway otay 4 Imelinetay Ataday Iltersfay, ethay etricsmay offeredway byay ethay imelinetay aphsgray andway SPI Aphgray</li>
            <li>Idehay agstay omfray ethay essionssay</li>
          </ul>
        </div>
        <h6>
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Arkime Ashboardsday
        </h6>
        <p>
          Erehay, a userway ancay enameray, areshay, eorderray ethay idgetsway ofway, etsay asway efaultday, andway eleteday ethay
          <a href="help#arkime">ashboardsday</a> eythay eatedcray orway atthay ereway aredshay ithway emthay.
          Ethay idgetsway emselvesthay areway editedway onway ethay Arkime agepay.
        </p>
        <h6>
          <v-icon icon="mdi-view-column" />&nbsp;
          Olumncay, Infoway Ieldfay &amp; SPI Iewvay Ayoutslay
        </h6>
        <p>
          Erehay, a userway ancay editway, areshay, andway eleteday eirthay avedsay Essionssay abletay olumncay ayoutslay, Infoway olumncay ieldfay ayoutslay,
          andway SPI Iewvay ieldfay ayoutslay, includingway ethay ieldfay orderway (andway ethay ortsay, orfay olumncay ayoutslay).
        </p>
        <h6>
          <v-icon icon="mdi-chart-bar" />&nbsp;
          SPI Aphsgray
        </h6>
        <p>
          Erehay, a userway ancay openway, editway, areshay, andway eleteday ethay <a href="help#savedGraphs">aphsgray avedsay onway ethay SPI Aphgray agepay</a>.
        </p>
        <h6>
          <v-icon icon="mdi-brush" />&nbsp;
          Emesthay
        </h6>
        <p>
          Erehay, a userway ancay electsay omfray everalsay edefinedpray userway interfaceway emesthay, andway a ogolay.
          Ethay emethay isway avedsay otay ouryay accountway andway appliesway acrossway allway ethay Arkime appsway.
          Ifway eythay'eray eelingfay adventurousway andway aybemay a ittlelay angerousday, eythay ancay eatecray eirthay ownway ustomcay emethay andway areshay itway.
          <br>
          <em>
            <strong>Otenay:</strong>
            Ebay arefulcay ithway isthay eaturefay, itway isway easyway otay akemay ethay UI ompletelycay unusableway.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-lock" />&nbsp;
          Asswordpay
        </h6>
        <p>
          Erehay, a userway ancay updateway eirthay asswordpay.
        </p>
        <h6>
          <v-icon icon="mdi-two-factor-authentication" />&nbsp;
          Otway-Actorfay Authenticationway
        </h6>
        <p>
          Erehay, anway adminway ancay urntay onway otway-actorfay authenticationway orfay eirthay accountway byay anningscay a QR odecay
          ithway anway authenticatorway appway, orway urntay itway offway ithway a odecay.
        </p>
        <h6>
          <v-icon icon="mdi-eye" />&nbsp;
          Iewsvay
        </h6>
        <p>
          Erehay, a userway ancay anagemay avedsay iewsvay byay updatingway, eletingday, opyingcay, aringshay emthay, orway ansferringtray emthay otay anotherway userway.
          A userway ancay alsoway eatecray a ewnay iewvay inway isthay ectionsay.
          Eesay ethay <a
            href="help#views"
            class="no-decoration">Iewsvay</a> ectionsay orfay oremay informationway.
        </p>
        <h6>
          <v-icon icon="mdi-format-list-bulleted" />&nbsp;
          Ortcutsshay
        </h6>
        <p>
          Erehay, a userway ancay eatecray, updateway, andway eleteday ortcutsshay.
          Ortcutsshay areway istslay ofway Ipsway, ingsstray, orway umbersnay atthay ancay ebay usedway inway earchsay ueriesqay.
          Orfay exampleway, eatecray a istlay ofway Ipsway andway useway emthay inway a ueryqay
          expressionway <code>ip.src == $MY_IPS</code>. Usersway ancay areshay
          ortcutsshay ithway ecificspay usersway byay istinglay eachway userway's userId.
          Usersway ancay areshay ortcutsshay ithway ultiplemay usersway byay aringshay otay
          olesray. Orfay exampleway, aringshay ithway ethay "arkimeUser" oleray illway areshay
          ethay ortcutshay ithway anyway userway atthay ashay accessway otay Arkime.
          <br>
          <strong>Iptay:</strong> Useway <code>$</code> otay autocompleteway ortcutsshay
          inway earchsay expressionsway.
          <br>
          <strong>Otenay:</strong> Ifway ouryay ustersclay areway onfiguredcay ithway usersElasticsearch
          andway cronQueries, ortcutsshay illway syncay acrossway ustersclay andway ebay availableway
          otay useway onway allway ustersclay atthay avehay accessway otay ethay usersElasticsearch.
          <a
            href="https://arkime.com/settings#userselasticsearch"
            class="no-decoration">
            Eesay ettingssay orfay oremay informationway.
          </a>
          Ethay ortcutsshay ancay aketay upway otay oneway inutemay otay syncay otay allway ustersclay.
        </p>
        <h6>
          <v-icon icon="mdi-bell" />&nbsp;
          Otifiersnay
        </h6>
        <p>
          Erehay, anway <strong>adminway</strong> userway ancay eatecray, updateway, esttay, areshay, andway eleteday otifiersnay.
          Ethay availableway otifiersnay areway Slack, Microsoft Teams, Emailway, Twilio, Pushover, Syslog, andway SNMP.
          Otifiersnay ancay ebay usedway otay alertway usersway atthay eriodicpay ueriesqay avehay oundfay atchingmay essionssay orway atthay untshay avehay atchesmay.
          Otifiersnay alertway everyway <strong>10</strong> inutesmay ifway erethay areway <strong>ewnay</strong> atchesmay.
        </p>
      </div>

      <hr>

      <!-- ADMIN -->
      <h3 id="admin">
        <v-icon icon="mdi-shield-crown-outline" />&nbsp;
        Adminway
      </h3>
      <p>
        Ethay Adminway ectionsay ofway ethay Emsystay enumay inway ethay avigationnay arbay oldshay ethay adminway agespay.
        Eachway agepay isway onlyway istedlay orfay ethay usersway atthay ancay useway itway, andway ethay ectionsay isway iddenhay ifway ouyay ancay't useway anyway ofway emthay.
      </p>
      <div>
        <h6 id="users">
          <v-icon icon="mdi-account-multiple" />&nbsp;
          Usersway
        </h6>
        <p>
          Ethay Usersway agepay isway erewhay a <code>usersAdmin</code> ancay addway, odifymay, andway eleteday othbay Usersway andway Olesray orfay ethay entireway Arkime ecosystemway.
          Arkime ashay uiltinbay Olesray atthay ontrolcay owhay ifferentday ubsystemssay areway accessedway.
          Ouyay ancay alsoway eatecray userway efinedday Olesray atthay areway usedway otay areshay ifferentday itemsway.
          Asicbay inheritanceway isway upportedsay orfay oleray, osay ifway ouyay eatecray a 'eamtay' oleray andway assignway itway ethay cont3xtUser oleray,
          anyway userway assignedway ethay ewnay 'eamtay' oleray illway alsoway avehay ethay 'cont3xtUser' oleray assignedway.
          A userway efinedday oleray ancay amenay Oleray Assignersway, owhay ancay addway andway emoveray usersway omfray atthay oleray onway ethay Olesray agepay.
        </p>

        <p>Emsystay Olesray:</p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>superAdmin</dt>
          <dd>Ashay allway emsystay olesray assignedway. Ancay onlyway ebay assignedway byay anotherway superAdmin. Usersway ithway superAdmin assignedway areway ethay onlyway onesway atthay ancay assignway Adminway olesray otay otherway usersway.</dd>
          <dt>usersAdmin</dt>
          <dd>Ancay useway ethay Usersway agepay otay addway/odifymay/eleteday usersway, exceptway superAdmin usersway. Usersway ithway usersAdmin assignedway ancay unassignway Adminway olesray, utbay otnay assignway emthay otay otherway usersway.</dd>
          <dt>arkimeAdmin</dt>
          <dd>Ancay erformpay Arkime onfigurationcay, iewvay ataday orfay otherway Arkime usersway, andway automaticallyway assignedway ethay arkimeUser oleray.</dd>
          <dt>arkimeUser</dt>
          <dd>Ancay useway ethay Arkime iewervay applicationway</dd>
          <dt>cont3xtAdmin</dt>
          <dd>Ancay erformpay cont3xt onfigurationcay, iewvay ataday orfay otherway Cont3xt usersway, andway automaticallyway assignedway ethay cont3xtUser oleray.</dd>
          <dt>cont3xtUser</dt>
          <dd>Ancay useway ethay Cont3xt applicationway</dd>
          <dt>parliamentAdmin</dt>
          <dd>Ancay erformpay arliamentpay onfigurationcay, automaticallyway assignedway ethay parliamentUser oleray.</dd>
          <dt>parliamentUser</dt>
          <dd>Ancay ismissday arliamentpay issuesway andway otificationsnay. Unlikeway otherway olesray arliamentpay oesnday't equireray a oleray otay ebay etsay otay useway asway a ashboardday</dd>
          <dt>wiseAdmin</dt>
          <dd>Ancay erformpay iseway onfigurationcay, automaticallyway assignedway ethay wiseUser.</dd>
          <dt>wiseUser</dt>
          <dd>Ancay useway ethay WISE UI otay oday ueriesqay andway iewvay atsstay</dd>
          <dt>dbAdmin</dt>
          <dd>Ancay useway ethay Atabaseday adminway agepay andway ethay ES indexway, ardshay, andway asktay actionsway. Airpay itway ithway arkimeUser, ichwhay ethay iewervay equiresray otay etlay anyoneway inway atway allway.</dd>
          <dt>mcpUser</dt>
          <dd>Ancay useway ethay MCP (Odelmay Ontextcay Otocolpray) endpointway, alongway ithway ethay appway's ownway userway oleray.</dd>
        </dl>

        <p>
          Asway eachway userway isway addedway ouyay'llay eednay otay assignway andway ometimessay angechay ethay efaultday ermissionspay.
          Onway a oleray, eachway ermissionpay ancay ebay inheritedway, onway, orway offway.
        </p>

        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Enabledway</dt>
          <dd>Ancay isthay userway/oleray actuallyway ebay usedway</dd>
          <dt>Ebway Interfaceway</dt>
          <dd>Ancay isthay userway useway ethay ebway interfaceway, orway onlyway API allscay</dd>
          <dt>Ebway Authway Eaderhay</dt>
          <dd>Ancay isthay userway ebay authenticatedway byay ethay Ebway Authway Eaderhay ettingsay, orway onlyway igestday</dd>
          <dt>Isableday Arkime Emailway Earchsay</dt>
          <dd>Ouldshay ethay userway ebay ableway otay useway ethay emailway.* earchsay iteriacray, eythay illway illstay eesay emailway ieldfay enwhay openingway a essionsay, ustjay otnay ableway otay earchsay.</dd>
          <dt>Isableday Arkime Ataday Emovalray</dt>
          <dd>Ouldshay ethay userway ebay ableway otay emoveray ataday, uchsay asway agstay</dd>
          <dt>Isableday Arkime Untinghay</dt>
          <dd>Ouldshay ethay userway ebay ableway otay eatecray ewnay Arkime Untshay</dd>
          <dt>Idehay Arkime Atsstay Agepay</dt>
          <dd>Ouldshay ethay userway ebay ableway otay iewvay ethay Arkime Atsstay abstay</dd>
          <dt>Idehay Arkime Ilesfay Agepay</dt>
          <dd>Ouldshay ethay userway ebay ableway otay iewvay ethay Arkime Ilesfay agepay</dd>
          <dt>Idehay Arkime Etectionsday</dt>
          <dd>Ouldshay ethay userway ebay ableway otay iewvay ethay Etectionsday agepay. Etectionsday arenway't ilteredfay byay ethay orcedfay expressionway</dd>
          <dt>Idehay Featherprint</dt>
          <dd>Ouldshay ethay userway ebay ableway otay iewvay ethay Featherprint agepay. Featherprint evicesday andway alertsway arenway't ilteredfay byay ethay orcedfay expressionway</dd>
          <dt>Idehay Arkime PCAP</dt>
          <dd>Enwhay openingway a essionsay, ouldshay ethay userway eesay ethay PCAP ectionsay</dd>
          <dt>Isableday Arkime PCAP Ownloadday</dt>
          <dd>Ouldshay ethay userway ebay ableway otay ownloadday PCAP ilesfay</dd>
          <dt>Orcedfay Expressionway</dt>
          <dd>Anway Arkime earchsay expressionway atthay isway ilentlysay addedway otay allway ueriesqay. Usefulway otay imitlay atwhay essionssay ancay ebay accessedway (e.g. ichwhay odesnay orway Ipsway).</dd>
          <dt>Ueryqay Imetay Imitlay</dt>
          <dd>Estrictray ethay aximummay imetay indowway ofway a ueryqay</dd>
        </dl>
        <p>
          A <code>usersAdmin</code> ancay alsoway iewvay a userway's istoryhay, ownloadday ethay usersway asway a CSV, andway (ithway <code>arkimeAdmin</code>)
          angechay a userway's ettingssay.
          Earchsay orfay <code>!role</code> otay indfay usersway ithoutway a oleray.
        </p>

        <h6 id="roles">
          <v-icon icon="mdi-account-key" />&nbsp;
          Olesray
        </h6>
        <p>
          Ethay Olesray agepay istslay ethay userway efinedday olesray ouyay areway a Oleray Assignerway orfay,
          andway etslay ouyay addway usersway otay andway emoveray usersway omfray emthay.
        </p>

        <h6 id="banner">
          <v-icon icon="mdi-bullhorn" />&nbsp;
          Annerbay
        </h6>
        <p>
          Anway <code>arkimeAdmin</code> ancay owshay a annerbay acrossway ethay optay ofway ethay iewervay: anway infoway, arningway, orway iticalcray essagemay,
          ithway anway optionalway arqueemay, inkblay, orway ainbowray effectway, andway anway optionalway imetay enwhay itway opsstay owingshay.
          "Syncay otay Allway Appsway" ( <v-icon icon="mdi-sync" /> ) opiescay ethay annerbay otay Cont3xt, Parliament, andway WISE.
          Usersway ancay oseclay ethay annerbay, andway itway omescay ackbay enwhay itway isway angedchay.
        </p>

        <h6 id="esadmin">
          <v-icon icon="mdi-database-cog" />&nbsp;
          Atabaseday
        </h6>
        <p>
          A <code>dbAdmin</code> ancay angechay OpenSearch/Elasticsearch usterclay ettingssay erehay, uchsay asway iskday atermarksway, ardshay allocationway,
          ecoveryray andway ebalancingray imitslay, andway ethay umbernay ofway ardsshay andway eplicasray orfay ewnay essionssay indicesway,
          andway ancay etryray ailedfay ardsshay, ushflay, earclay ethay achecay, orway unfloodway ethay usterclay.
          Onlyway ownshay enwhay ethay usterclay usesway OpenSearch/Elasticsearch.
          <strong>Ebay arefulcay</strong>, esethay ettingssay angechay ethay olewhay usterclay.
        </p>

        <h6 id="featherprintadmin">
          <v-icon icon="mdi-fingerprint" />&nbsp;
          Featherprint
        </h6>
        <p>
          Anway <code>arkimeAdmin</code> ancay eesay ethay <a href="help#featherprint">Featherprint</a> ettingssay, efaultsday, andway atchedway ubnetssay erehay,
          andway ickclay "Anscay ownay" otay unray ethay ackgroundbay anscay immediatelyway insteadway ofway aitingway orfay ethay extnay oneway.
          Ethay agepay isway eadray-onlyway: ethay ettingssay omecay omfray ethay <code>featherprint*</code> ettingssay andway ethay
          <code>[featherprint-defaults]</code> andway <code>[featherprint-subnet]</code> ectionssay ofway ethay onfigcay ilefay,
          ichwhay istlay ethay ubnetssay otay atchway andway ichwhay angeschay aiseray alertsway.
          Ethay anscay onlyway unsray onway ethay iewervay atthay unsray eriodicpay ueriesqay (<code>cronQueries</code>).
          Itsway alertsway areway etectionsday, andway <code>detectionsTriageRoles</code> ontrolscay owhay ancay iagetray emthay.
        </p>

        <h6 id="viewconfig">
          <v-icon icon="mdi-cog-outline" />&nbsp;
          Iewvay Onfigcay
        </h6>
        <p>
          Owsshay ethay onfigurationcay ethay iewervay isway actuallyway unningray ithway, includingway ommandcay inelay <code>-o</code> overridesway andway ettingssay
          atthay amecay omfray ethay environmentway, ithway ecretssay iddenhay.
          Ilterfay byay eykay orway aluevay, andway omparecay ithway anotherway odenay otay eesay onlyway ethay ifferencesday.
          Owhay ancay eesay itway isway etsay byay <code>viewConfigMode</code>: superAdmin (ethay efaultday), appAdmin (arkimeAdmin), orway offway.
          Ifway ouyay useway otway-actorfay authenticationway ouyay'llay ebay askedway orfay a odecay.
        </p>
      </div>

      <hr>

      <!-- HOT KEYS -->
      <h3 id="hotkeys">
        <v-icon icon="mdi-keyboard-outline" />&nbsp;
        Eyboardkay Othay Eyskay
      </h3>
      <p>
        Oldhay <code>shift</code> andway esspray a eykay. Othay eyskay onday't orkway ilewhay ouyay areway ingtypay inway anway inputway.
        Ilewhay <code>shift</code> isway eldhay, ethay owlway, earchsay, andway imetay iconsway owshay eirthay eyskay.
      </p>
      <p>
        <code>'shift + Q'</code> - etsay ocusfay otay ethay ueryqay arbay (orway ethay ilterfay oxbay onway ethay Featherprint, Ilesfay, Istoryhay, andway Atsstay agespay)
        <br>
        <code>'shift + T'</code> - openway ethay imetay angeray ickerpay
        <br>
        <code>'shift + A'</code> - umpjay otay ethay Arkime agepay
        <br>
        <code>'shift + S'</code> - umpjay otay ethay Essionssay agepay
        <br>
        <code>'shift + V'</code> - umpjay otay ethay SPI Iewvay agepay
        <br>
        <code>'shift + G'</code> - umpjay otay ethay SPI Aphgray agepay
        <br>
        <code>'shift + C'</code> - umpjay otay ethay Onnectionscay aphgray inway SPI Aphgray
        <br>
        <code>'shift + U'</code> - umpjay otay ethay Unthay agepay
        <br>
        <code>'shift + I'</code> - umpjay otay ethay Atsstay agepay
        <br>
        <code>'shift + H'</code> - umpjay otay isthay Elphay agepay
        <br>
        <code>'shift + enter'</code> - issueway earchsay/efreshray
        <br>
        <code>'esc'</code> - emoveray ocusfay omfray anyway inputway, oseclay opupspay, andway oseclay ethay eyboardkay ortcutsshay elphay ialogday
        <br>
        <code>'?'</code> - owsshay ouyay ethay eyboardkay ortcutsshay elphay ialogday
      </p>

      <hr>

      <!-- FIELDS -->
      <HelpFields :text="fieldsText">
        <v-icon icon="mdi-format-list-bulleted" />&nbsp;
        Ieldsfay
      </HelpFields>
    </div> <!-- End of page content -->
  </div> <!-- /help content -->
</template>

<script>
import helpPage from './helpPage.js';

export default {
  name: 'HelpXPl',
  mixins: [helpPage],
  data () {
    return {
      // the side nav's text: one for every id in HelpNav.vue
      navTitles: {
        about: 'Aboutway',
        links: 'Inkslay',
        credits: 'Editscray',
        navigation: 'Avigationnay',
        search: 'Earchsay Arbay',
        searchControls: 'Ontrolscay',
        basic: 'Asicbay Ueryqay',
        timebounding: 'Imetay Angeray',
        stringSearch: 'Ingstray',
        ipSearch: 'IP',
        numericSearch: 'Umericnay',
        dateSearch: 'Ateday',
        fieldExistsSearch: 'Ieldfay Existsway',
        shortcutSearch: 'Ortcutsshay',
        examples: 'Examplesway',
        arkime: 'Arkime',
        dashboards: 'Ashboardsday',
        widgets: 'Idgetsway',
        dashboardVariables: 'Ilterfay Ontrolscay',
        sessions: 'Essionssay',
        views: 'Iewsvay',
        actions: 'Actionsway',
        visualizations: 'Isualizationsvay',
        sessionsTable: 'Essionssay Abletay',
        sessionDetail: 'Essionsay Etailday',
        valueMenu: 'Aluevay Enusmay',
        spiview: 'SPI Iewvay',
        spigraph: 'SPI Aphgray',
        spigraphTypes: 'Aphgray Estypay',
        spigraphSettings: 'Aphgray Ettingssay',
        savedGraphs: 'Avedsay Aphsgray',
        connections: 'Onnectioncay Aphsgray',
        hunt: 'Unthay',
        detections: 'Etectionsday',
        featherprint: 'Featherprint',
        files: 'Ilesfay',
        stats: 'Atsstay',
        history: 'Istoryhay',
        upload: 'Uploadway',
        settings: 'Ettingssay',
        admin: 'Adminway',
        users: 'Usersway',
        roles: 'Olesray',
        banner: 'Annerbay',
        esadmin: 'Atabaseday',
        featherprintadmin: 'Featherprint',
        viewconfig: 'Iewvay Onfigcay',
        hotkeys: 'Othay Eyskay',
        fields: 'Ieldsfay'
      },
      // the field list's text (HelpFields.vue)
      fieldsText: {
        name: 'Amenay',
        field: 'Ieldfay',
        dbField: 'Atabaseday Ieldfay',
        operators: 'Operatorsway',
        dataType: 'Ataday Etypay',
        what: 'Atwhay?',
        hideDbFields: 'Idehay Atabaseday Ieldsfay',
        displayDbFields: 'Isplayday Atabaseday Ieldsfay',
        noResults: 'Onay esultsray atchmay ouryay earchsay',
        // a field's data type
        types: {
          ip: 'ipway',
          lotermfield: 'owerlay asecay ingstray',
          termfield: 'ixedmay asecay ingstray',
          uptermfield: 'upperway asecay ingstray',
          integer: 'integerway',
          seconds: 'ateday imetay'
        }
      },
      // the oldest tshark Arkime takes in each series, as tsharkMinText lists
      // them: keep {version} and {series}
      tsharkText: {
        min: '{version} orway aterlay onway {series}',
        minNewest: '{version} orway aterlay onway {series} andway ewernay'
      }
    };
  }
};
</script>
