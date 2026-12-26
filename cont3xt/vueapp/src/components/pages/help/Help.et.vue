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
          Lingid
        </h3>
        <p>
          <a
            class="no-decoration"
            href="https://arkime.com"><v-icon
              icon="mdi-home"
              class="mr-1" />Arkime koduleht</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/faq"><v-icon
              icon="mdi-frequently-asked-questions"
              class="mr-1" />KKK</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/learn"><v-icon
              icon="mdi-book-open-variant"
              class="mr-1" />Dokumentatsioon</a> |
          <a
            class="no-decoration"
            href="https://github.com/arkime/arkime"><v-icon
              icon="mdi-github"
              class="mr-1" />GitHub</a> |
          <a
            class="no-decoration"
            href="https://slackinvite.arkime.com/"><v-icon
              icon="mdi-slack"
              class="mr-1" />Liitu meiega Slackis</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/sponsor"><v-icon
              icon="mdi-heart-outline"
              class="mr-1" />Toeta Arkime't</a>
        </p>

        <hr class="w-100 my-4">

        <h3 id="search">
          <v-icon
            icon="mdi-magnify"
            class="me-2" />
          Otsing
        </h3>
        <p>
          Cont3xt'i otsinguriba võimaldab otsida indikaatoreid kõigist sinu seadistatud
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">integratsioonidest</a>
          ja tõsta tulemustes esile kindlaid mustreid.
        </p>

        <h4 id="searchModes">
          Otsingurežiimid
        </h4>
        <p>
          Kahe režiimi vahel lülitumiseks klõpsa otsinguriba ikooninuppu:
        </p>
        <ul class="mb-4">
          <li>
            <v-icon icon="mdi-magnify" /> <strong>Päringurežiim</strong> - otsi indikaatoreid kõigist seadistatud integratsioonidest
          </li>
          <li>
            <v-icon icon="mdi-marker" /> <strong>Esiletõsturežiim</strong> - määra mustrid, mida integratsioonide tulemustes esile tõsta
          </li>
        </ul>

        <h4 id="queryMode">
          Päringurežiim
        </h4>
        <p>
          Sisesta indikaator (IP-aadress, domeen, räsi vms) ja vajuta Enter või klõpsa otsingunuppu, et teha päring oma seadistatud
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">integratsioonidele</a>.
          Tulemused kuvatakse integratsioonikaartidel ja ülevaatepaneelil.
        </p>

        <h4 id="highlightMode">
          Esiletõsturežiim
        </h4>
        <p>
          Esiletõsturežiim võimaldab otsingutulemustes kindlaid märksõnu või mustreid visuaalselt märgistada.
          Esiletõstud kuvatakse <strong style="background-color: #ff1493; color: white; padding: 2px 4px;">roosa taustaga</strong>
          ja uuenevad tippimise ajal automaatselt.
        </p>

        <h5>Mustrite tüübid</h5>
        <p><strong>Lihtsad märksõnad:</strong></p>
        <ul class="mb-4">
          <li>Sisesta komadega eraldatud märksõnad: <code>malware,trojan,suspicious</code></li>
          <li>Vasted on tõstutundetud</li>
          <li>Regexi erimärgid varjestatakse automaatselt</li>
        </ul>

        <p><strong>Regex-mustrid:</strong></p>
        <ul class="mb-4">
          <li>Kasuta vormingut <code>/pattern/flags</code>: <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li>Alternatiivne süntaks: <code>regex:/pattern/flags</code></li>
          <li>
            Levinud lipud:
            <ul>
              <li><code>g</code> - globaalne (leia kõik vasted)</li>
              <li><code>i</code> - tõstutundetu</li>
              <li><code>m</code> - mitmerealine</li>
              <li><code>s</code> - dotAll (. vastab ka reavahetustele)</li>
            </ul>
          </li>
          <li><strong>Märkus:</strong> regex-mustrites ei saa kasutada komasid, sest nendega eraldatakse mitu mustrit üksteisest</li>
        </ul>

        <h5>Näited</h5>
        <ul class="mb-4">
          <li><strong>IP-aadresside esiletõstmine:</strong> <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li><strong>Vigade esiletõstmine:</strong> <code>/ERROR|WARN/i</code></li>
          <li><strong>E-posti aadresside esiletõstmine:</strong> <code>/[\w._%+-]+@[\w.-]+\.[A-Za-z]{2,}/gi</code></li>
          <li><strong>CVE ID-de esiletõstmine:</strong> <code>/CVE-\d{4}-\d+/gi</code></li>
          <li><strong>Märksõnade ja regexi kombineerimine:</strong> <code>suspicious,/port \d+/gi</code></li>
        </ul>

        <h5>Esiletõstu värvid</h5>
        <ul class="mb-4">
          <li>
            <strong style="background-color: #ff1493; color: white; padding: 2px 4px;">Roosa (#ff1493)</strong>
            - URL-i parameetri esiletõstud (otsinguribalt või URL-ist)
          </li>
          <li>
            <strong style="background-color: #ffff00; color: black; padding: 2px 4px;">Kollane (#ffff00)</strong>
            - tabeliotsingu esiletõstud (kui otsid kindla tabeli seest)
          </li>
        </ul>

        <p>
          <strong>Märkus:</strong> esiletõstu mustrid salvestatakse URL-i parameetris <code>?highlight=</code>,
          nii et neid saab linkidega jagada.
        </p>

        <h4 id="searchOptions">
          Otsingu valikud
        </h4>
        <p>
          Otsinguriba lõpus olevas toimingute menüüs on praeguse otsingu valikud:
        </p>
        <ul class="mb-4">
          <li><strong>Jäta vahemälu vahele</strong> - eira vahemällu salvestatud tulemusi ja tee integratsioonidele uus päring</li>
          <li><strong>Jäta alampäringud vahele</strong> - tee päring ainult sisestatud indikaatorite kohta, mitte nende tulemustest leitud indikaatorite kohta</li>
          <li><strong>Laadi aruanne alla</strong> - laadi alla praeguste tulemuste aruanne</li>
          <li><strong>Kopeeri jagamislink</strong> - kopeeri selle otsingu link lõikelauale</li>
        </ul>

        <h4 id="views">
          Vaated
        </h4>
        <p>
          Vaade on integratsioonide salvestatud valik.
          Vali vasakul asuval integratsioonide paneelil integratsioonid, millele soovid päringu teha, ja salvesta need vaatena.
          Vaate valimisel valitakse need integratsioonid uuesti.
          Vaateid saab jagada teiste kasutajate ja rollidega ning neid hallatakse
          <a
            class="no-decoration"
            href="settings#views">seadete lehel</a>.
        </p>

        <h4 id="tags">
          Sildid
        </h4>
        <p>
          Otsinguriba kõrvale sisestatud sildid salvestatakse koos iga otsinguga
          <a
            class="no-decoration"
            href="history">ajalukku</a>,
          kus nende järgi saab otsida.
        </p>

        <h4 id="shortcuts">
          Kiirklahvid
        </h4>
        <p>
          Kiirklahvide loendi nägemiseks vajuta mis tahes lehel <code>?</code>.
        </p>

        <hr class="w-100 my-4">

        <h3 id="dateInputs">
          <v-icon
            icon="mdi-calendar"
            class="me-2" />
          Kuupäevad
        </h3>
        <p>
          Otsinguriba all kuvatavaid kuupäevavälju kasutatakse
          kohatäiteväärtuste täitmiseks
          <a
            @click="openView('linkgroups')"
            class="no-decoration cursor-pointer">linkides</a>.
        </p>
        <p>
          Suhtelisi kuupäevi ja valikulist ümardamist (snap) toetatakse
          Splunki süntaksi abil:
        </p>
        <ul class="mb-4">
          <li>
            Alusta stringi plussiga (+) või miinusega (-), et näidata nihet
            praegusest ajast.
          </li>
          <li>
            Määra ajahulk arvu ja ühikuga.
            Toetatud ajaühikud on:
            <ul class="mb-4">
              <li>
                <strong>sekund:</strong> s, sec, secs, second, seconds
              </li>
              <li>
                <strong>minut:</strong> m, min, mins, minute, minutes
              </li>
              <li>
                <strong>tund:</strong> h, hr, hrs, hour, hours
              </li>
              <li>
                <strong>päev:</strong> d, day, days
              </li>
              <li>
                <strong>nädal:</strong> w, week, weeks
              </li>
              <li>
                <strong>kuu:</strong> M, mon, mons, month, months
              </li>
              <li>
                <strong>kvartal:</strong> q, qtr, qtrs, quarter, quarters
              </li>
              <li>
                <strong>aasta:</strong> y, yr, yrs, year, years
              </li>
            </ul>
          </li>
          <li>
            Soovi korral määra ümardamise („snap to“) ajaühik, mis näitab lähimat
            või viimast aega, milleni ajahulk allapoole ümardatakse. Eralda
            ajahulk ümardamise ajaühikust märgiga "@".
          </li>
        </ul>

        <hr class="w-100 my-4">

        <h3 id="history">
          <v-icon
            icon="mdi-history"
            class="me-2" />
          Ajalugu
        </h3>
        <p>
          Ajaloo leht loetleb tehtud otsingud koos aja, indikaatori, iType'i,
          siltide, vaate, tulemuste arvu ja kestusega.
          Otsingut saab korrata või ajaloost kustutada.
          Administraatorid näevad kõigi kasutajate ajalugu.
        </p>

        <hr class="w-100 my-4">

        <h3 id="stats">
          <v-icon
            icon="mdi-chart-bar"
            class="me-2" />
          Statistika
        </h3>
        <p>
          Statistika leht näitab, mitu päringut iga integratsioon ja iga iType on käsitlenud,
          mitmele vastati vahemälust või otse integratsioonist,
          mitu ebaõnnestus ning millised on hiljutised keskmised vastamisajad.
        </p>
      </div> <!-- /general -->

      <!-- integrations -->
      <div v-if="visibleTab === 'integrations'">
        <h3>
          <v-icon
            icon="mdi-key"
            class="me-2" />
          Integratsioonid
        </h3>
        <p>
          Integratsioonide seadistamiseks tuleb kasutada
          <a
            class="no-decoration"
            href="settings#integrations">seadete lehe</a>
          integratsioonide jaotist.
          Enamik integratsioone vajab kasutamiseks API võtmeid (ja mõni ka lisaandmeid).
          Integratsioonid seadistatakse kasutaja, mitte Cont3xt'i rakenduse kohta.
          Seetõttu <strong>peab iga kasutaja oma integratsiooniseadeid uuendama, et rakendus töötaks ettenähtud viisil.</strong>
          Teise võimalusena saab võtmed määrata globaalselt seadistusfailis (<code>cont3xt.ini</code>).
          Sel juhul kuvatakse integratsioon jagatud kontona (<v-icon icon="mdi-earth" />).
          Seda meetodit ei soovitata, sest mõnel integratsioonil on API päringute arvu ülempiir
          ja suure kasutajate arvu korral võib see kiiresti täis saada.
        </p>
        <p>
          Iga integratsiooni juures kuvatakse selle olek:
        </p>
        <ul class="mb-4">
          <li><v-icon icon="mdi-key-alert-outline" /> <strong>Võti puudub</strong> - vajab mandaate, mida pole seadistatud</li>
          <li><v-icon icon="mdi-check-circle" /> <strong>Seadistatud</strong> - seadistatud sinu mandaatidega</li>
          <li><v-icon icon="mdi-earth" /> <strong>Jagatud konto</strong> - administraator on selle globaalselt seadistanud. Oma konto kasutamiseks täida seaded</li>
          <li><v-icon icon="mdi-key-alert" /> <strong>Poolik võti</strong> - mandaadiseadetest on täidetud osa, kuid mitte kõik</li>
          <li><v-icon icon="mdi-key-outline" /> <strong>Võti valikuline</strong> - töötab ka mandaatideta, kuid võti võib anda kõrgemad piirmäärad või rohkem andmeid</li>
          <li><v-icon icon="mdi-check" /> <strong>Võtit pole vaja</strong> - kasutusvalmis</li>
          <li><v-icon icon="mdi-cancel" /> <strong>Keelatud</strong> - oled selle integratsiooni keelanud</li>
          <li><v-icon icon="mdi-lock" /> <strong>Lukustatud</strong> - administraator on selle lukustanud (vt allpool)</li>
        </ul>
        <p>
          Seadete täitmiseks laienda integratsioon.
          Integratsiooni keelamiseks märgi keelamise märkeruut.
          Keelatud integratsioone ei kuvata Cont3xt'i pealehe integratsioonide paneelil
          ja nende kohta ei tehta kunagi ühtegi API päringut.
        </p>
        <p>
          Nupp Toorredaktor võimaldab muuta kõiki oma integratsiooniseadeid korraga INI-vormingus.
        </p>
        <p>
          Kodulehe (<v-icon icon="mdi-home" />) nupp viib integratsiooni kodulehele
          (kui see on olemas). See aitab pakkuda dokumentatsiooni ja selgitusi
          kasutajatele, kes ei pruugi integratsiooni tunda.
        </p>
        <p>
          Integratsioonide nime järgi otsimiseks kasuta otsinguriba.
        </p>
        <p>
          Administraator saab integratsioone seadistusfailis lukustada (<v-icon icon="mdi-lock" />).
          Integratsiooni lukustamiseks määra selle sektsioonis <code>locked = true</code>.
          Lukustatud integratsioonid kasutavad globaalselt seadistatud seadeid (vt <v-icon icon="mdi-earth" /> eespool).
          Kasutajad ei saa lukustatud integratsioone uuendada.
          Lukustatud integratsioonide varem seadistatud seadeid eiratakse ja nende asemel kasutatakse globaalset seadistust.
        </p>
      </div> <!-- /integrations -->

      <!-- overviews -->
      <div v-if="visibleTab === 'overviews'">
        <!-- this page should be updated if the card format section of descriptions.txt is changed -->
        <h3>
          <v-icon
            class="me-2"
            icon="mdi-file" />
          Ülevaated
        </h3>

        <p>Ülevaated võimaldavad näha kõiki oma lemmikvälju ühes kohas!</p>

        <p>
          Võid kasutada üht kaasasolevatest süsteemi vaikeülevaadetest või <a
            class="no-decoration"
            href="settings#overviews">luua enda oma</a>!
        </p>

        <p>Tüübi <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />itype</span> jaoks valitud vaikeülevaade on esimene asi, mida otsingu käivitamisel kaardipaneelil kuvatakse.</p>

        <p>
          Oma <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />itype</span> vaikeväärtuste muutmiseks vajuta <v-icon
            icon="mdi-star"
            class="text-warning" /> ikoone kas lehel <a
              class="no-decoration"
              href="settings#overviews">Ülevaadete seaded</a> või otsingu ajal menüüs
          <v-btn
            size="small"
            color="secondary"
            flat
            disabled>
            <v-icon
              icon="mdi-file"
              class="me-1" /> Ülevaate valija <v-icon
                icon="mdi-menu-down"
                class="ms-1" />
          </v-btn>.
        </p>

        <p>Ülevaate väljad kuvatakse alati, kui nende kuvamiseks vajalik integratsioon ja andmed on saadaval.</p>
        <hr class="w-100">
        <h5>Olemasolevate väljade seadistamine</h5>
        <p>Lihtsalt määra integratsioon, millest väli pärineb, ja välja silt.</p>

        <h5>Kohandatud väljade seadistamine</h5>
        <p>Kohandatud välja loomiseks määra integratsiooni nimeks ja väljaks <code>Custom</code>. See avab kohandatud seadistuse jaoks JSON-i redigeerimiskasti... kasuta järgmist vormingut:</p>

        <h6>Kohandatud välja JSON-vorming</h6>
        <ul>
          <li><strong>"label"</strong>: kasutajale kuvatav välja silt</li>
          <li><strong>"field"</strong>: tee (võib sisaldada punkte) välja andmeteni; kui pole määratud, on väli sama mis <code>"label"</code>. Tüübi <span class="text-success">"table"</span> puhul on see tee objektide massiivini.</li>
          <li><strong class="text-secondary">"path"</strong>: alternatiiv omadusele field: välja tee, mis on juba stringimassiiviks jaotatud (nt <code>"field": "foo.bar"</code> on samaväärne väärtusega <code>"path": ["foo", "bar"]</code>)</li>
          <li>
            <strong>"type"</strong>: määrab kuvamise tüübi, vaikimisi <span class="text-success">"string"</span>
            <ul>
              <li><span class="text-success">"string"</span>: kuvatakse tavalise stringina</li>
              <li><span class="text-success">"url"</span>: URL, mis tehakse klõpsatavaks</li>
              <li><span class="text-success">"externalLink"</span>: nupp, mis viib välisele lingile</li>
              <li><span class="text-success">"table"</span>: omadus <code>"field"</code> osutab objektide massiivile; sellel peab olema omadus <code>"fields"</code></li>
              <li><span class="text-success">"array"</span>: omadus <code>"field"</code> osutab massiivile; kuvatakse 1 element rea kohta, välja arvatud juhul, kui <code>"join"</code> on true</li>
              <li><span class="text-success">"json"</span>: kuvatakse toor-JSON</li>
              <li><span class="text-success">"date"</span>: kuupäevaväärtus</li>
              <li><span class="text-success">"ms"</span>: ajaväärtus millisekundites</li>
              <li><span class="text-success">"seconds"</span>: ajaväärtus sekundites</li>
              <li><span class="text-success">"dnsRecords"</span>: mitte-A/AAAA DNS-kirjete kuva (kasutamiseks DNS-integratsiooniga; vt allpool jaotist <i>Näited</i>)</li>
            </ul>
          </li>
          <li>
            <strong>"fields"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: loend väljadest, mille jaoks veerud luuakse; vorming on sama mis siin
          </li>
          <li><strong>"defang"</strong>: kui väärtus on true, siis string kahjutustatakse (defang): "http" asendatakse väärtusega "hXXp" ja "." väärtusega "[.]"</li>
          <li>
            <strong>"pivot"</strong> <c3-badge variant="primary">
              element-of: table
            </c3-badge>: kui väärtus on true, lisatakse see väli tabelikirje toimingute menüüsse, kust saab päringu selle väärtusega asendada
          </li>
          <li>
            <strong>"join"</strong> <c3-badge variant="success">
              type: array
            </c3-badge>: kuvatakse ühel real, eraldajaks see väärtus (nt <code>", "</code>)
          </li>
          <li>
            <strong>"fieldRoot"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: tee (võib sisaldada punkte) massiivi igast objektist soovitud väljani. Sisuliselt teisendab objektide juurmassiivi väärtuste/alamobjektide massiiviks.
          </li>
          <li>
            <strong class="text-secondary">"fieldRootPath"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: alternatiiv omadusele fieldRoot: fieldRoot tee, mis on juba stringimassiiviks jaotatud (nt <code>"fieldRoot": "foo.bar"</code> on samaväärne väärtusega <code>"fieldRootPath": ["foo", "bar"]</code>)
          </li>
          <li>
            <strong>"filterEmpty"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: kui väärtus on true, eemaldab tühjad (nullilaadsed ning tühja stringi/massiiviga) read/elemendid (vaikimisi true)
          </li>
          <li>
            <strong>"defaultSortField"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: sorteerib read selle välja järgi
          </li>
          <li>
            <strong>"defaultSortDirection"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: koos omadusega <code>"defaultSortField"</code> sorteerib read selles suunas (<code>"asc"</code> või <code>"desc"</code>)
          </li>
          <li>
            <strong>"altText"</strong> <c3-badge variant="success">
              type: externalLink
            </c3-badge>: valikuline tekst, mis kuvatakse kohtspikris URL-i asemel
          </li>
          <li>
            <strong>"noSearch"</strong> <c3-badge variant="primary">
              element-of: table
            </c3-badge>: tõeväärtus veeru otsitavuse väljalülitamiseks, vaikimisi false (kuid tüübi <span class="text-success">"externalLink"</span> puhul true)
          </li>
          <li><strong>"postProcess"</strong>: massiiv järeltöötlejatest (<span class="text-info cursor-help"><html-tooltip :html="postProcessorTip" />postProcessors</span>), mis muudavad andmeväärtust</li>
        </ul>
        <h6>Kohandatud välja JSON-lühivorm</h6>
        <p>Objekti asemel võid anda ühe stringi, mida kasutatakse nii <code>"label"</code> kui ka <code>"field"</code> väärtusena.</p>

        <p class="ma-0">
          seega
        </p>
        <textarea
          class="w-50"
          :value="overviewShorthandExample"
          :disabled="true"
          size="sm"
          rows="1" />
        <p class="ma-0">
          on samaväärne järgmisega:
        </p>
        <textarea
          class="w-50"
          :value="JSON.stringify(overviewShorthandExampleExpanded, undefined, 2)"
          :disabled="true"
          size="sm"
          rows="4" />

        <hr class="w-100">
        <h6>Näited</h6>

        <p>Siin on mõned väljaseadistused inspiratsiooniks!</p>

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
          Lingirühmad
        </h3>
        <p>
          Loo lingid, et liikuda edasi teistesse tööriistadesse!
          Lingirühmi saab seadistada seadete lehel ja need
          kuvatakse Cont3xt'i tulemustest paremal.
        </p>
        <p class="mb-0">
          Kasuta linkides kohatäiteväärtusi, mis täidetakse
          Cont3xt'i tulemuste andmetega.
          <a
            @click="openView('general')"
            class="no-decoration cursor-pointer">Kuupäevaväljade</a>
          uuendamine uuendab linkides kuupäevade kohatäiteväärtusi.
        </p>
        <dl class="dl-horizontal">
          <dt>${indicator}</dt>
          <dd>Sinu otsingupäring (kahjutustamine eemaldatakse ehk refang)</dd>
          <dt>${type}</dt>
          <dd>Otsingu tüüp (ip, url jne)</dd>
          <dt>${numDays}</dt>
          <dd>Päevade arv väljade „Algus“ ja „Lõpp“ vahel</dd>
          <dt>${numHours}</dt>
          <dd>Tundide arv väljade „Algus“ ja „Lõpp“ vahel</dd>
          <dt>${endTS}</dt>
          <dd>Väljal „Lõpp“ määratud lõppkuupäeva ajatempel (YYYY-MM-DDTHH:mm:ssZ)</dd>
          <dt>${startTS}</dt>
          <dd>Väljal „Algus“ määratud alguskuupäeva ajatempel (YYYY-MM-DDTHH:mm:ssZ)</dd>
          <dt>${endDate}</dt>
          <dd>Väljal „Lõpp“ määratud lõppkuupäev (YYYY-MM-DD)</dd>
          <dt>${startDate}</dt>
          <dd>Väljal „Algus“ määratud alguskuupäev (YYYY-MM-DD)</dd>
          <dt>${endEpoch}</dt>
          <dd>Väljal „Lõpp“ määratud lõppkuupäeva ajatempel epohhi algusest (sekundites)</dd>
          <dt>${startEpoch}</dt>
          <dd>Väljal „Algus“ määratud alguskuupäeva ajatempel epohhi algusest (sekundites)</dd>
          <dt>${endSplunk}</dt>
          <dd>Väljal „Lõpp“ määratud lõppkuupäeva ajatempel (MM/DD/YYYY:HH:mm:ss)</dd>
          <dt>${startSplunk}</dt>
          <dd>Väljal „Algus“ määratud alguskuupäeva ajatempel (MM/DD/YYYY:HH:mm:ss)</dd>
          <dt>${start|end, ...}</dt>
          <dd>
            Linkides saab kuupäevi vormindada. Kuupäeva vormindamiseks kasuta <code>start</code> või <code>end</code>. <strong>(vt allpool JSON-i reegleid)</strong>
            <p class="m-0">
              <strong class="text-info">format</strong>
              Kuupäevavorming, mida soovid kasutada, sinu brauseri ajavööndis. Vaikimisi "YYYY-MM-DD"
            </p>
            <p class="m-0">
              <strong class="text-info">timeSnap</strong>
              Valikuline ajanihe kuupäeva/kellaaja suhteliseks kohandamiseks. Vaikimisi tühi. (nt "+1d" tähendab 1 päev hiljem, "-1w" 1 nädal varem jne)
            </p>
            <p class="m-0">
              <strong>Näited (brauser UTC ajavööndis):</strong>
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
              Linkides saab luua väärtuste massiive. Massiivid on erilised ja neid saab mitmeti kohandada.
              <ul class="ma-0">
                <li>Ära kasuta massiivi valikute JSON-is tühikuid</li>
                <li>Varjesta jutumärgid kurakaldkriipsuga <code>\"</code></li>
                <li>Varjesta kurakaldkriipsud kurakaldkriipsuga <code>\\</code></li>
                <li>JSON-i võtmed peavad olema jutumärkides</li>
                <li>JSON-i väärtused peavad olema jutumärkides</li>
                <li>JSON-i väärtused peavad olema stringid</li>
                <li>JSON-i väärtused peavad olema komadega eraldatud</li>
                <li>Võtmesõna <code>array</code> ja massiivi valikute JSON-i vahel peab olema koma (<code>,</code>)</li>
                <li>Kui massiivi valikute JSON-i ei õnnestu parsida, eemaldatakse kohatäide lingist. Ava brauseri arendajakonsool, et näha täpselt, kus JSON-i parsimine ebaõnnestub.</li>
              </ul>
            </div>
            <p class="ma-0">
              <strong class="text-info">iType<sup>*</sup></strong>
              Millised iType'i väärtused massiivi kaasata. KOHUSTUSLIK (ip, domain, url, email, hash, phone, text)
            </p>
            <p class="ma-0">
              <strong class="text-info">include</strong>
              "all" või "top". "all" = kõik määratud iType'i väärtused. "top" = määratud iType'i ülemise taseme väärtused. Vaikimisi "all"
            </p>
            <p class="ma-0">
              <strong class="text-info">sep</strong>
              Väärtuste eraldaja. Vaikimisi koma (",")
            </p>
            <p class="ma-0">
              <strong class="text-info">quote</strong>
              Jutumärk, millega väärtused ümbritsetakse. Vaikimisi puudub ("")
            </p>
            <p class="ma-0">
              <strong>Näited:</strong>
              <br>
              <code>${array,{"iType":"ip"}}</code> = 10.0.0.1,10.0.0.2,10.0.0.3
              <br>
              <code>${array,{"iType":"ip","include":"top","sep":" OR ","quote":"\""}}</code> = "10.0.0.1" OR "10.0.0.2"
              <br>
              <code>${array,{"iType":"domain","include":"all","sep":"|","quote":"'"}}</code> = 'example.com'|'test.org'|'arkime.com'
            </p>
          </dd>
        </dl>

        <h5>JSON-i reeglid</h5>
        <p class="mb-0">
          JSON-i kasutatakse linkides kuupäeva ja massiivi valikute vormindamiseks.
          JSON peab olema kehtiv ja järgima neid reegleid:
        </p>
        <ul>
          <li>Ära kasuta massiivi valikute JSON-is tühikuid</li>
          <li>Varjesta jutumärgid kurakaldkriipsuga <code>\"</code></li>
          <li>Varjesta kurakaldkriipsud kurakaldkriipsuga <code>\\</code></li>
          <li>JSON-i võtmed peavad olema jutumärkides</li>
          <li>JSON-i väärtused peavad olema jutumärkides</li>
          <li>JSON-i väärtused peavad olema stringid</li>
          <li>JSON-i väärtused peavad olema komadega eraldatud</li>
          <li>Võtmesõna <code>array</code> ja massiivi valikute JSON-i vahel peab olema koma (<code>,</code>)</li>
          <li>Kui massiivi valikute JSON-i ei õnnestu parsida, eemaldatakse kohatäide lingist. Ava brauseri arendajakonsool, et näha täpselt, kus JSON-i parsimine ebaõnnestub.</li>
        </ul>

        <h5>Näited</h5>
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
  name: 'Cont3xtHelpEt',
  mixins: [helpPage],
  data () {
    return {
      tabTitles: {
        general: 'Üldine',
        integrations: 'Integratsioonid',
        overviews: 'Ülevaated',
        linkgroups: 'Lingirühmad'
      },
      itypeTip: 'Indikaatori tüüp (<code>domain</code>, <code>ip</code>, <code>url</code>, <code>email</code>, <code>phone</code>, <code>hash</code> või <code>text</code>)',
      postProcessorTip: 'Lisateavet leiad failist <code>cont3xt/descriptions.txt</code> <a class="no-decoration" href="https://github.com/arkime/arkime">Arkime GitHubis</a>',
      // one for each of the examples in helpPage.js, in the same order
      exampleDescriptions: [
        'DNS-kirjed',
        'Shodani siltide massiiv',
        'URL Scani aruande link',
        'Censyse teenuste tabel'
      ]
    };
  }
};
</script>
