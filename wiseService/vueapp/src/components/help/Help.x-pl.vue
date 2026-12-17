<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <div class="help-content">
    <!-- side navbar -->
    <v-list
      density="compact"
      nav
      class="help-nav">
      <v-list-item
        href="help#about"
        prepend-icon="mdi-help-circle"
        title="Aboutway" />
      <v-list-item
        href="help#links"
        prepend-icon="mdi-link"
        title="Inkslay" />
      <v-list-item
        href="help#getStarted"
        prepend-icon="mdi-play-circle"
        title="Etgay Artedstay" />
      <v-list-item
        href="help#query"
        prepend-icon="mdi-magnify"
        title="Ueryqay" />
      <v-list-item
        href="help#stats"
        prepend-icon="mdi-chart-bar"
        title="Atsstay" />
      <v-list-item
        href="help#sources"
        title="ourcessay"
        class="nested" />
      <v-list-item
        href="help#types"
        title="estypay"
        class="nested" />
      <v-list-item
        href="help#config"
        prepend-icon="mdi-cog"
        title="Onfigcay" />
      <v-list-item
        href="help#configWiseService"
        title="WISE Ervicesay"
        class="nested" />
      <v-list-item
        href="help#configCache"
        title="WISE Achecay"
        class="nested" />
      <v-list-item
        href="help#configSources"
        title="WISE Ourcessay"
        class="nested" />
      <v-list-item
        href="help#settings"
        prepend-icon="mdi-cog-outline"
        title="Ettingssay" />
    </v-list> <!-- /side navbar -->

    <!-- page content -->
    <div class="mt-5 ms-4 me-4 navbar-offset">
      <h3 id="about">
        <v-icon
          icon="mdi-help-circle"
          class="me-2" />
        Aboutway
      </h3>
      <p class="lead">
        <strong>
          WISE
        </strong>
      </p>
      <p class="lead">
        WISE isway a ameworkfray orfay integratingway ataday eedsfay intoway Arkime, erewhay eythay
        areway usedway otay enrichway ethay essionsay etamay ataday.
        Ethay ataday eedsfay ancay ebay ourcedsay omfray ocallay ilesfay, emoteray Urlsway, orway ommercialcay
        ervicessay uchsay asway OpenDNS, Emergingway Eatsthray Opray, andway othersway.
        Ethay ataday eedsfay ancay etsay almostway anyway Arkime ieldfay orway evenway eatecray ewnay Arkime ieldsfay.
        Inkthay ofway WISE asway ethay extnay andway etterbay ersionvay ofway ethay aggertay uginplay.
      </p>

      <v-divider class="my-3" />

      <h3 id="links">
        <v-icon
          icon="mdi-link"
          class="me-2" />
        Inkslay
      </h3>
      <div class="wise-help-links">
        <a href="https://arkime.com/wise">Allway Aboutway WISE</a> |
        <a href="https://arkime.com/wisesources">Uildingbay WISE Ourcessay</a> |
        <a href="https://arkime.com/wiseapi">WISE API</a>
      </div>

      <v-divider class="my-3" />

      <h3 id="getStarted">
        <v-icon
          icon="mdi-play-circle"
          class="me-2" />
        Etgay Artedstay
      </h3>

      <div>
        Ettingsay upway WISE otay useway ithway Arkime isway a ultimay epstay ocesspray.
        <ol>
          <li>
            Inway onfigcay.iniway ouyay'llay eednay otay akemay omesay angeschay.
            Addway iseway.osay otay uginsplay inelay.
            Etsay wiseURL otay ointpay otay ethay WISE osthay andway ortpay.
            Addway iseway.jsay otay ethay viewerPlugins inelay.
            Eesay <a
              href="https://arkime.com/wise"
              class="no-decoration"
              target="_blank">
              arkimeway.omcay/iseway</a> orfay oremay optionsway.
            Amplesay:
            <pre>
              plugins=wise.so
              viewerPlugins=wise.js
              wiseURL=http://localhost:8081
            </pre>
          </li>
          <li>
            Ouyay'llay eednay otay ovisionpray ourcessay intoway WISE ervicesay usingway eitherway ethay iseway.iniway ilefay orway ethay onfigcay uilderbay
          </li>
          <li>
            Ouyay'llay eednay otay estartray allway ethay apturecay andway iewervay ocessespray ithway ethay ewnay onfigcay.iniway
          </li>
        </ol>
      </div>

      <v-divider class="my-3" />

      <h3 id="query">
        <v-icon
          icon="mdi-magnify"
          class="me-2" />
        Ueryqay
      </h3>

      <p>
        Ethay Ueryqay agepay ofway ethay WISE UI isway orfay earchingsay orfay indicatorsway andway estingtay atwhay WISE owsknay aboutway emthay.
        Isthay isway asicallybay ethay amesay ingthay atthay apturecay isway oingday enwhay itway usesway ethay WISE uginplay, utbay inway a userway iendlyfray ayway.
      </p>
      <p>
        Oosechay a inglesay ourcesay orway earchsay emthay allway, oosechay ethay etypay ofway indicatorway (ipway, omainday, md5, andway osay onway),
        andway enterway ethay aluevay otay ooklay upway. Ethay esultsray ancay ebay iewedvay asway a abletay, JSON, orway CSV.
      </p>

      <v-divider class="my-3" />

      <h3 id="stats">
        <v-icon
          icon="mdi-chart-bar"
          class="me-2" />
        Atsstay
      </h3>

      <p>
        Ethay Atsstay agepay isplaysday atisticsstay aboutway ouryay WISE onfigurationcay.
      </p>

      <h6 id="sources">
        Ourcessay
      </h6>
      <p>
        Ethay Ourcessay abtay istslay ouryay WISE ourcessay ithway owhay anymay equestsray eachway ashay andledhay,
        owhay oftenway ethay achecay asway usedway, ethay ecentray averageway esponseray imetay, andway owhay anymay itemsway eachway oldshay.
      </p>

      <h6 id="types">
        Estypay
      </h6>
      <p>
        Ethay Estypay abtay owsshay ethay equestray, oundfay, andway achecay ountscay orfay eachway etypay ofway indicatorway (ipway, omainday, md5, andway osay onway).
      </p>

      <v-divider class="my-3" />

      <h3 id="config">
        <v-icon
          icon="mdi-cog"
          class="me-2" />
        Onfigcay
      </h3>

      <p>
        Ethay Onfigcay agepay allowsway ouyay otay onfigurecay ouryay WISE ervicesay, achecay, andway WISE ourcessay.
        <br>
        <strong>Otenay:</strong> WISE ustmay ebay artedstay ithway ethay <code>--webconfig</code> optionway
        orfay angeschay otay ebay avedsay omfray isthay agepay, andway ouyay ustmay enterway ethay onfigcay inpay odecay
        everyway imetay ouyay akemay a angechay. Isthay ancay ebay oundfay inway ethay ogslay eatedcray
        enwhay unningray WISE. Ooklay orfay <code>IMPORTANT - Config pin code is</code>
        <br>
        A ewnay orway angedchay urlway, osthay orway ilefay athpay ustmay ebay istedlay inway ethay usttray ilefay,
        <code>/opt/arkime/etc/wise.webconfig.yml</code>, orway ethay ilefay ivengay ithway <code>--webconfig-trust</code>.
        Ithoutway ethay ilefay onlyway ocalhostlay, 127.0.0.1, ::1 andway <code>/opt/arkime/etc/wise</code> areway ustedtray.
      </p>

      <h6 id="configWiseService">
        Onfiguringcay WISE Ervicesay
      </h6>
      <p>
        Ethay wiseService abtay allowsway ouyay otay onfigurecay ouryay WISE ervicesay.
        Ethay authway, usersway atabaseday andway sourcePath ettingssay avehay a ocklay, eythay ancay onlyway ebay angedchay inway ethay WISE onfigcay ilefay, otnay omfray isthay agepay.
      </p>

      <h6 id="configCache">
        Onfiguringcay WISE Achecay
      </h6>
      <p>
        Ethay achecay abtay allowsway ouyay otay onfigurecay owhay WISE ouldshay achecay esultsray
        omfray ourcessay atthay upportsay itway. Usingway a edisray etupsay isway especiallyway usefulway
        enwhay erethay areway ultiplemay WISE erverssay orway a argelay amountway ofway esultsray otay achecay.
      </p>

      <h6 id="configSources">
        Onfiguringcay WISE Ourcessay
      </h6>
      <p>
        Ethay estray ofway ethay abstay onway isthay agepay istlay ouryay WISE Ourcessay.
        Useway isthay ooltay insteadway ofway anuallymay eatingcray andway onfiguringcay emthay.
      </p>

      <div class="ms-4">
        <h6>
          <v-icon
            icon="mdi-plus"
            class="me-2" />
          Addway Ourcessay
        </h6>
        <p>
          Otay addway a ourcesay, implysay ickclay "Eatecray". Omfray erethay ouyay ancay
          ontinuecay otay onfigurecay itway orway anyway otherway ourcesay atthay ashay eenbay addedway.
        </p>
        <h6>
          <v-icon
            icon="mdi-download"
            class="me-2" />
          Importway Onfigcay
        </h6>
        <p>
          Ouyay ancay alsoway importway a JSON orway INI onfigcay byay ickingclay ethay "Importway"
          uttonbay. Astepay ouryay onfigurationcay ilefay intoway ethay exttay areaway andway ontinuecay
          otay onfigurecay itway.
        </p>
        <h6>
          <v-icon
            icon="mdi-pencil"
            class="me-2" />
          Editway Ourcesay
        </h6>
        <p>
          Orfay ourcessay atthay ancay ebay editedway (uchsay asway ilefay ourcessay), ickclay "Editway" otay editway ethay WISE ourcesay ilefay irectlyday. Ethay ilefay isway
          automaticallyway eloadedray ifway itway angeschay andway illway immediatelyway artstay oadinglay
          ethay appropriateway ataday intoway WISE.
        </p>
        <h6>
          <v-icon
            icon="mdi-eye"
            class="me-2" />
          Iewvay Ourcesay
        </h6>
        <p>
          Orfay ourcessay atthay upportsay itway, ickclay "Isplayday" otay iewvay ethay ataday ethay ourcesay ashay oadedlay.
        </p>
      </div>

      <v-divider class="my-3" />

      <h3 id="settings">
        <v-icon
          icon="mdi-cog-outline"
          class="me-2" />
        Ettingssay
      </h3>

      <p>
        Ethay Ettingssay agepay etslay ouyay oosechay a emethay orway uildbay ouryay ownway.
        Emesthay areway avedsay otay ouryay accountway andway applyway acrossway allway Arkime appsway.
      </p>
    </div> <!-- /page content -->
  </div>
</template>
