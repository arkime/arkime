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
        Teave
      </h3>
      <p class="lead">
        <strong>
          Arkime on suuremahuline avatud lähtekoodiga süsteem täielikuks pakettide püüdmiseks,
          indekseerimiseks ja andmebaasis hoidmiseks.
        </strong>
      </p>
      <p class="lead">
        Arkime täiendab sinu olemasolevat turbetaristut, salvestades ja
        indekseerides võrguliiklust standardses PCAP-vormingus ning pakkudes samal ajal
        kiiret indekseeritud juurdepääsu. Arkime'l on intuitiivne kasutajaliides ja kasutajakogemus, mis
        lühendab kahtlustatavate intsidentide analüüsiks kuluvat aega.
        Arkime ei ole mõeldud asendama sissetungituvastussüsteeme (IDS), vaid töötama koos nendega, et anda võrguliiklusest terviklikum pilt.
      </p>

      <hr>

      <!-- LINKS -->
      <h3 id="links">
        <v-icon icon="mdi-link" />&nbsp;
        Lingid
      </h3>
      <v-row>
        <v-col
          cols="12"
          sm="12">
          <a href="https://arkime.com"><v-icon
            icon="mdi-home"
            class="mr-1" />Arkime koduleht</a> |
          <a href="https://arkime.com/faq"><v-icon
            icon="mdi-frequently-asked-questions"
            class="mr-1" />KKK</a> |
          <a href="https://arkime.com/learn"><v-icon
            icon="mdi-book-open-variant"
            class="mr-1" />Dokumentatsioon</a> |
          <a href="https://github.com/arkime/arkime"><v-icon
            icon="mdi-github"
            class="mr-1" />GitHub</a> |
          <a href="https://slackinvite.arkime.com/"><v-icon
            icon="mdi-slack"
            class="mr-1" />Liitu meiega Slackis</a> |
          <a href="https://arkime.com/sponsor"><v-icon
            icon="mdi-heart-outline"
            class="mr-1" />Toeta Arkime't</a>
        </v-col>
      </v-row>

      <hr>

      <!-- CREDITS -->
      <h3 id="credits">
        <v-icon icon="mdi-license" />&nbsp;
        Tänuavaldused
      </h3>
      <p>
        Arkime kasutab litsentsi
        <a href="https://github.com/arkime/arkime/blob/main/LICENSE">Apache License 2.0</a>
        ja tugineb paljudele teistele avatud lähtekoodiga projektidele.
        Nende litsentsid on loetletud
        <a :href="`${releaseDownloadUrl}/NOTICE.txt`">kolmandate osapoolte teatistes</a>
        ja
        <a :href="`${releaseDownloadUrl}/arkime-sbom.cdx.json`">tarkvara koostisosade loendis (SBOM)</a>,
        mis kehtivad selle versiooni kohta (<a :href="releaseUrl">{{ releaseTag }}</a>).
      </p>
      <p>
        Seansi vahekaart Shark käivitab programmi tshark, mis pärineb projektist <a href="https://www.wireshark.org">Wireshark</a> –
        see on eraldiseisev programm, mille litsents on GPL-2.0-or-later.
        Arkime ei lingi tsharki enda külge.
        Arkime paketid (rpm, deb, apk, pkg, ...) ei sisalda seda; see pärineb operatsioonisüsteemist või valikulisest
        paketist tshark-arkime, mille Arkime projekt ehitab Wiresharki muutmata lähtekoodist.
        Arkime Dockeri tõmmised sisaldavad paketti tshark-arkime.
        Wireshark on Wireshark Foundationi registreeritud kaubamärk ja Arkime ei ole sellega seotud.
      </p>
      <p v-if="tshark.admin && tshark.path">
        <v-icon
          icon="mdi-check-circle"
          color="success" />
        See vaataja kasutab tsharki versiooni {{ tshark.version }} asukohast <code>{{ tshark.path }}</code>.
        Arkime aktsepteerib tsharki versiooni {{ tsharkMinText }}; vanemad jäetakse puuduvate turvaparanduste tõttu vahele.
      </p>
      <v-alert
        v-else-if="tshark.admin"
        type="warning"
        variant="tonal"
        density="compact"
        class="mb-4">
        <strong>Kasutatavat tsharki ei leitud, seega on vahekaart Shark peidetud.</strong>
        Paigalda tshark {{ tsharkMinText }}, näiteks pakett tshark-arkime, mis paigaldab selle asukohta
        <code>/opt/arkime/bin/tshark</code>.
        Kui see asub mujal, määra
        <a href="https://arkime.com/settings#tsharkPath"><code>tsharkPath</code></a>
        vaataja seadistuses selle asukohaks ja taaskäivita seejärel vaataja.
        <div v-if="tshark.searched?.length">
          Otsiti asukohtadest: <code>{{ tshark.searched.join(', ') }}</code>
        </div>
        <div
          v-for="reason in tshark.skipped"
          :key="reason">
          Vahele jäetud: {{ reason }}
        </div>
      </v-alert>
      <p>
        Vahekaart Paketid saab avada pakette rakenduses <a href="https://github.com/gchq/CyberChef">CyberChef</a>,
        mis tuleb Arkime'ga kaasa ja mille litsents on Apache License 2.0.
      </p>
      <p>
        Muud tootenimed, nagu Suricata, Zeek, OpenSearch, Elasticsearch, ClickHouse, PostgreSQL ja SQLite,
        võivad olla nende omanike kaubamärgid ning nende kasutamine ei tähenda seotust ega heakskiitu.
      </p>

      <hr>

      <!-- NAVIGATION -->
      <h3 id="navigation">
        <v-icon icon="mdi-compass-outline" />&nbsp;
        Navigeerimine
      </h3>
      <p>
        Iga lehe ülaosas asuv navigeerimisriba viib lehtedele Arkime, Seansid, SPI Vaade, SPI Graafik,
        Jaht, Tuvastused ja Featherprint.
        Ülejäänud lehed on menüüs Süsteem, mis on nende linkide järel viimane, ja riba paremas servas asuvas kasutajamenüüs.
        Mõned üksused kuvatakse ainult siis, kui sul on neile juurdepääs:
        Jaht nõuab paketiotsingu õigust, Tuvastused, Featherprint, Failid ja Statistika saab kasutajate kaupa peita
        ning Laadi üles kuvatakse ainult siis, kui administraator on seadistanud üleslaadimiskäsu ja sul on üleslaadimise roll.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-help-circle" /> Abi</dt>
        <dd>Öökulli logo ja abinupp avavad selle abilehe jaotisest, mis käsitleb lehte, millel parajasti oled.</dd>
        <dt>Süsteem</dt>
        <dd>
          Menüü Süsteem sisaldab lehti Failid, Statistika ja Laadi üles
          ning jaotises Haldus lehti Kasutajad, Rollid, Bänner, Andmebaas, Featherprint ja Vaata seadistust.
          See kuvatakse ainult siis, kui saad neist vähemalt üht kasutada.
          Vt <a
            href="help#admin"
            class="no-decoration">jaotist Haldus</a>.
        </dd>
        <dt>Versioon</dt>
        <dd>Hõljuta kursorit selle kohal, et näha järguteavet ja kontrollida, kas saadaval on uuem Arkime väljalase.</dd>
        <dt><v-icon icon="mdi-account-circle" /> Kasutajamenüü</dt>
        <dd>Sisaldab lehti Seaded ja Ajalugu ning keelevalijat, mis muudab kasutajaliidese keelt. Keelevalik salvestatakse selles brauseris.</dd>
        <dt><v-icon icon="mdi-information" /> Rakenduse info</dt>
        <dd>Värv näitab andmebaasi tervist. Hõljuta kursorit selle kohal, et näha oma kasutajat ning andmebaasi versiooni ja olekut.</dd>
        <dt><v-icon icon="mdi-chevron-up-circle" /> Tööriistaribad</dt>
        <dd>Peidab (või näitab) praegusel lehel otsinguriba, tööriistaribad, graafiku ja kaardi, et anda sulle rohkem ruumi.</dd>
        <dt>Jalus</dt>
        <dd>Näitab, kui kaua kestis viimase otsingu või värskenduse kõige aeglasem päring. Klõpsa sellel, et näha iga päringu aega.</dd>
        <dt><v-icon icon="mdi-lightbulb-on-outline" /> Abimärkmed</dt>
        <dd>
          Kaart vasakus alanurgas, mis sisaldab näpunäiteid praeguse lehe kohta ja linke sellele abilehele.
          Näpunäidete vahel liikumiseks kasuta nooli.
          <v-icon icon="mdi-close" /> peidab need järgmise lehe laadimiseni,
          „Lõpeta“ ei näita seda teadet enam kunagi ja „Loobu kõigist“ ei näita enam kunagi ühtegi neist.
        </dd>
      </dl>

      <hr>

      <!-- SEARCH BAR -->
      <h3 id="search">
        <v-icon icon="mdi-magnify" />&nbsp;
        Otsinguriba
      </h3>
      <div>
        <p>
          Lehtedel Arkime, Seansid, SPI Vaade, SPI Graafik ja Jaht on lehe ülaosas ühine otsinguriba.
          Arkime kasutab otsingute koostamiseks lihtsat päringukeelt, mida kirjeldatakse allpool.
          Teistel lehtedel on oma filtrikastid.
        </p>
        <h6 id="searchControls">
          <v-icon icon="mdi-magnify" />&nbsp;
          Otsinguriba juhtelemendid
        </h6>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-magnify" /> Otsingu avaldis</dt>
          <dd>
            Sisesta päring ja vajuta Enter või klõpsa „Otsi“.
            Tippimise ajal kuvatakse soovitusi: väljanimed (hiljuti kasutatud väljad on loetletud esimesena ja tähistatud ikooniga <v-icon icon="mdi-history" />),
            operaatorid, andmebaasist pärit väärtused (pärast kahte märki), <code>EXISTS!</code>, riigikoodid, vaadete nimed ja <code>$shortcuts</code>.
            Üles- ja allanoolega saab soovituste vahel liikuda, Tab või Enter valib soovituse ning Esc sulgeb loendi.
          </dd>
          <dt><v-icon icon="mdi-arrow-expand" /> Laienda</dt>
          <dd>Avab suure tekstiala pika otsingu avaldise muutmiseks.</dd>
          <dt><v-icon icon="mdi-content-save" /> Salvesta</dt>
          <dd>Salvestab otsingu avaldise uue <a href="help#views">vaatena</a>.</dd>
          <dt><v-icon icon="mdi-close" /> Puhasta</dt>
          <dd>Puhastab otsingu avaldise.</dd>
          <dt><v-icon icon="mdi-clock-outline" /> Ajavahemik</dt>
          <dd>Avab ajajuhtelemendid. Vt <a href="help#timebounding">Ajavahemik</a>.</dd>
          <dt><v-icon icon="mdi-database" /> Klastrid</dt>
          <dd>Ainult multivaatajas. Valib, millistest klastritest otsida. Leht Jaht saab korraga otsida ainult ühest klastrist.</dd>
          <dt><v-icon icon="mdi-eye" /> Vaated</dt>
          <dd>Rakendab, loob ja muudab vaateid. Vt <a href="help#views">Vaated</a>.</dd>
          <dt><v-icon icon="mdi-menu-down" /> Tegevused</dt>
          <dd>Ainult lehel Seansid. Ekspordib, sildistab, eemaldab või saadab seansse. Vt <a href="help#actions">Tegevused</a>.</dd>
          <dt><v-icon icon="mdi-cog" /> Visualiseeringud</dt>
          <dd>
            Ainult lehtedel Seansid ja SPI Vaade.
            „Kinnita graafik ja kaart“ hoiab graafiku ja kaardi (ning lehel Seansid ka veerupäised) kerimise ajal lehe ülaosas.
            „Peida graafik ja kaart“ lõpetab nende toomise, mis kiirendab suuri päringuid.
            Kui ajavahemik on pikem kui see, mille kohta sinu klaster vaikimisi graafikuid toob, saab nupust nupp „Too Viz Andmed“,
            mis toob graafiku selle päringu jaoks, selle brauseriseansi jaoks või selles brauseris alati.
          </dd>
        </dl>
        <h6 id="basic">
          <v-icon icon="mdi-magnify" />&nbsp;
          Lihtne päring
        </h6>
        <p>
          Otsinguid tehakse väljanimede, operaatorite ja väärtuste abil.
          Seda nimetatakse mõnikord ka otsingu avaldiseks. (nt <code>ip.src == 1.2.3.4</code>)
        </p>
        <dl class="dl-horizontal">
          <dt>Väljad</dt>
          <dd>
            Vt <a
              href="help#fields"
              class="no-decoration">allolevat tabelit</a>, kus on loetletud kõik toetatud väljad ja operaatorid.
          </dd>
          <dt>Rühmitamine</dt>
          <dd>Otsinguterminite rühmitamiseks saab kasutada sulge (nt <code>field1==value1 &amp;&amp; (field2==value2 || field3==value3)</code>).</dd>
          <dt>Loogikaoperaatorid</dt>
          <dd>Ühenda otsingutermineid operaatoritega AND (&amp;&amp;) ja OR (||). Termini või rühma eitamiseks kasuta märki <code>!</code> (nt <code>!(ip.dst == 10.0.0.0/8)</code>).</dd>
          <dt>OR-loendi päringud</dt>
          <dd>Otsi väljalt ÜKSKÕIK MILLIST loetletud väärtustest, kasutades nurksulge ja komadega eraldatud väärtusi (nt <code>field==[value1,value2,value3]</code>).</dd>
          <dt>AND-loendi päringud</dt>
          <dd>Otsi väljalt KÕIKI loetletud väärtusi, kasutades ümberpööratud nurksulge (nt <code>field==]value1,value2,value3[</code>).</dd>
        </dl>
      </div>
      <div>
        <h6 id="timebounding">
          <v-icon icon="mdi-clock-outline" />&nbsp;
          Ajavahemik
        </h6>
        <p>
          Kõik päringud vajavad algus- ja lõpuaega.
          Ajajuhtelementide avamiseks klõpsa ajanuppu ( <v-icon icon="mdi-clock-outline" /> ), mis näitab praegust vahemikku, näiteks „Viimane tund“:
        </p>
        <dl class="dl-horizontal">
          <dt>Eelseaded</dt>
          <dd>
            Suhtelised vahemikud 15 minutist 1 aastani ning lisaks „Kõik (ettevaatlikult)“.
            Eelseade valimisel käivitub otsing kohe ja suhteline vahemik arvutatakse iga uue otsingu jaoks uuesti.
            Eelseadeid, mis on pikemad kui sinu päringu aja piirang, ei kuvata.
          </dd>
          <dt>Algus / Lõpp</dt>
          <dd>
            Sisesta täpne aeg kujul <code>YYYY/MM/DD HH:mm:ss</code> või kasuta kalendrit ja kellaajavalijat.
            Sobivad ka ISO 8601 ajad ja lõpus olev ajavöönd (<code>Z</code>, <code>+02:00</code>, <code>EDT</code>, <code>America/New_York</code>).
            Nupud <v-icon icon="mdi-skip-previous" /> ja <v-icon icon="mdi-skip-next" /> hüppavad päeva algusesse või lõppu.
            Täpsed ajad jõustuvad, kui klõpsad „Otsi“.
          </dd>
          <dt>Piiramine</dt>
          <dd>Kuidas seansse ajavahemikuga sobitatakse, vt allpool.</dd>
          <dt>Intervall</dt>
          <dd>
            Kui palju aega iga graafiku tulp või punkt esindab: Automaatne, Sekundid, Minutid, Tunnid, Päevad või Nädalad.
            Automaatne valib ajalõigu suuruse ajavahemiku põhjal.
          </dd>
        </dl>
        <p>
          Kuna igal seansil on esimene pakett, viimane pakett ja andmebaasi ajatempel, pakub Arkime
          valikut, kuidas seansse sobitatakse:
        </p>
        <dl class="dl-horizontal">
          <dt>Esimene pakett</dt>
          <dd>Seansi esimese vastuvõetud paketi ajatempel.</dd>
          <dt>Viimane pakett</dt>
          <dd>Seansi viimase vastuvõetud paketi ajatempel. See on vaikeväärtus.</dd>
          <dt>Piiratud</dt>
          <dd>Seansi nii esimese kui ka viimase paketi ajatempel peab jääma ajaaknasse.</dd>
          <dt>Seansid kattuvad</dt>
          <dd>Esimese paketi ajatempel peab olema enne ajaakna lõppu JA viimase paketi ajatempel peab olema pärast ajaakna algust.</dd>
          <dt>Andmebaas</dt>
          <dd>Ajatempel, millal seanss andmebaasi kirjutati.  See võib olla kuni mitu minutit PÄRAST viimase paketi vastuvõtmist.</dd>
        </dl>
      </div>
      <div>
        <h6 id="stringSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Stringiotsing
        </h6>
        <p>
          Arkime's on stringiväljad erilised, sest neist saab otsida mitmel eri viisil.
          Väljade indekseerimisel võidakse nende tähesuurus normaliseerida või mitte; see on kirjas
          <a
            href="help#fields"
            class="no-decoration">allolevas väljade tabelis</a>.
          Stringiotsingu tüübid on:
        </p>
        <dl class="dl-horizontal">
          <dt>Metamärk</dt>
          <dd>
            Kui avaldises esineb <code>*</code>, eeldatakse, et kasutatakse metamärgiga
            vastet. Toetatud metamärgid on <code>*</code>, mis
            vastab mis tahes märgijadale (sealhulgas tühjale), ja
            <code>?</code>, mis vastab ühele mis tahes märgile. Metamärgiga päring
            käivitatakse täistekstistringide peal, pärast tähesuuruse normaliseerimist, kui
            see on välja jaoks lubatud. Näiteks
            <code>http.uri == "www.f*k.com"</code> leiab http.uri stringi,
            mis sisaldab kas www.fork.com või www.frack.com.
          </dd>
          <dt>Regex</dt>
          <dd>
            Regex-päring peab olema ümbritsetud kaldkriipsudega ja on alati
            ankurdatud. See tähendab, et peaaegu alati tuleb regex-päringu algusesse
            ja lõppu lisada <code>.*</code>. Regex-päring
            käivitatakse täistekstistringide peal, pärast välja tähesuuruse normaliseerimist (kui see on lubatud).
            Näiteks <code>http.uri == /.*www\.f.*k\.com.*/</code>. Kasutatakse
            Lucene'i regex-teostust, mis ei toeta enamikku PCRE võimalustest.
            Vaata ES-i juhendit <a href="https://www.elastic.co/guide/en/elasticsearch/reference/current/regexp-syntax.html">regulaaravaldiste süntaksi</a> kohta.
          </dd>
          <dt>OR-loendid</dt>
          <dd>
            Arkime's kasutatakse OR-loendeid mitme OR-päringu lühivormina.
            Metamärke või regex-stringe sisaldavat loendit töödeldakse metamärkide/regexitena.
            Näiteks avaldise <code>(protocols == http || protocols == s*)</code> asemel kasuta <code>protocols == [http,s*]</code>.
            See päring otsib kõiki seansse, mille väli protocols sisaldab kas täpset väärtust 'http' VÕI tähega 's' algavaid väärtusi.
            OR-loendi kasutamine võib süsteemi jaoks sageli olla kiirem kui <code>||</code> kasutamine.
          </dd>
          <dt>AND-loendid</dt>
          <dd>
            Arkime's kasutatakse AND-loendeid mitme AND-päringu lühivormina.
            Metamärke või regex-stringe sisaldavat loendit töödeldakse metamärkide/regexitena.
            Näiteks avaldise <code>(protocols == http &amp;&amp; protocols == s*)</code> asemel kasuta <code>protocols == ]http,s*[</code>.
            See päring otsib kõiki seansse, mille väli protocols sisaldab nii täpset väärtust 'http' KUI KA tähega 's' algavat väärtust.
            AND-loendi kasutamine võib süsteemi jaoks sageli olla kiirem kui <code>&amp;&amp;</code> kasutamine.
          </dd>
        </dl>
        <h6 id="ipSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          IP-otsing
        </h6>
        <p>
          IP-otsing on väga paindlik ja seda saab teha täieliku IP-aadressi,
          osalise IP-aadressi või CIDR-esituse abil. Väljade puhul,
          mis sisaldavad pordinumbrit, saab päringu täpsustamiseks lisada mis tahes IP-esituse
          järele kooloni (ip4) või punkti (ip6) ja seejärel pordinumbri. Pordid on ka
          iseseisvalt otsitavad ja neid saab otsida otse. Näiteks:
          <code>ip == 1.2.3.0/24:80</code>. See päring otsib kõiki seansse, mis sisaldavad IP-aadressi CIDR-vahemikus 1.2.3.0/24 ja kasutavad seansi jooksul porti 80.
          IP-otsingut saab teha ka IP-de loendiga, mis võivad olla eri esitustes; toetatud on nii OR- kui ka AND-loendid: <code>ip == [1.2.3.4,5.6.7.8,1.3.0.0/16]</code>
          Kui soovid leida ainult ipv4 või ipv6 liiklust, saad otsida nende märksõnadega: <code>ip.src == ipv6</code>
        </p>
        <h6 id="numericSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Arvuotsing
        </h6>
        <p>
          Arvuväljad toetavad lisaks vaikimisi võrdub- ja ei võrdu-päringutele ka
          lihtsaid vahemikuoperaatoreid. Näiteks selleks, et kuvada sündmused, mille edastatud baitide arv on väiksem kui 10000,
          kasuta päringut <code>bytes &lt;= 10000</code>.
          Arvuväljad toetavad ka nii OR- kui ka AND-loendeid. Näiteks <code>port == [80,443,23]</code>
        </p>
        <h6 id="dateSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Kuupäevaotsing
        </h6>
        <p>
          Kuupäevaväljad toetavad lisaks vaikimisi võrdub- ja ei võrdu-päringutele ka
          lihtsaid vahemikuoperaatoreid. Näiteks: <code>starttime == "2004/07/31 05:33:41"</code>.
          Need toetavad ka nii OR- kui ka AND-loendeid lihtsate OR/AND-päringute jaoks. Näiteks:
          <code>stoptime == ["2004/07/31 05:33:41","2004/07/31 06:33:41"]</code>.
          Tavaliselt on siiski palju lihtsam kasutada otsinguriba
          <a
            href="help#timebounding"
            class="no-decoration">ajavahemiku</a>
          juhtelemente.
          <strong>TÄHTIS</strong>: välja starttime või stoptime kasutamine <strong>EI</strong>
          muuda <a
            href="help#timebounding"
            class="no-decoration">ajavahemikku</a>,
          mis kehtib päringule tervikuna.
          Lisaks toetatakse Splunki süntaksi abil
          suhtelisi kuupäevi ja valikulist ümardamist (snap):
        </p>
        <ul>
          <li>
            Alusta stringi plussiga (+) või miinusega (-), et näidata nihet
            praegusest ajast.
          </li>
          <li>
            Määra ajahulk arvu ja ühikuga.
            Toetatud ajaühikud on:
            <ul>
              <li>
                <strong>sekund:</strong> s, sec, secs, second, seconds
              </li>
              <li>
                <strong>minut:</strong> m, min, minute, minutes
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
                <strong>kuu:</strong> mon, month, months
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
        <h6 id="fieldExistsSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Välja olemasolu otsing
        </h6>
        <p>
          Seda, kas väli on seansis määratud või mitte, saab kontrollida
          spetsiaalse võrdlusväärtusega <code>field == EXISTS!</code> VÕI eitatult: <code>field != EXISTS!</code>.
          Näiteks selleks, et kontrollida, et sertifikaadil pole väljaandja üldnime (common name), kuid on
          väljaandja organisatsiooni nimi, võib kasutada järgmist päringut:
          <code>cert.issuer.cn != EXISTS! &amp;&amp; cert.issuer.on == EXISTS!</code>
        </p>
        <h6 id="shortcutSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Otseteed
        </h6>
        <p>
          Otsetee on nimega väärtuste loend, näiteks IP-de loend, mida saad otsingus kasutada väärtuse asemel:
          <code>ip.src == $MY_IPS</code>. Kasutatavate otseteede nägemiseks tipi otsinguribale <code>$</code>.
          Olematu otsetee kasutamine annab vea.
          Otseteid luuakse ja jagatakse lehel <a href="help#settings">Seaded</a>.
        </p>
        <h6 id="examples">
          <v-icon icon="mdi-magnify" />&nbsp;
          Näited
        </h6>
        <div class="mt-2">
          Leia kõik seansid, mis on seotud Venemaa (RU) või Hiinaga (CN),
          kasutavad porti 80 ja mille hostinimi sisaldab stringi "com":
          <pre>(country == RU || country == CN) &amp;&amp; port == 80 &amp;&amp; host == *com</pre>
        </div>
        <div class="mt-2">
          Leia kõik seansid tüübiga "text/plain", mis on seotud Kanadaga (CA) ja
          sisaldavad vähem kui 20 paketti:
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
        Leht Arkime on töölaud: vidinate ruudustik, kus iga vidin kuvab praeguse otsingu ja ajavahemiku kohta diagrammi.
        Iga vidin otsib otsinguriba avaldise järgi, millele lisanduvad töölaua filter ning vidina enda filter või vaade.
        Selleks et vaataja avaneks lehe Seansid asemel sellel lehel, määra seade Avaleht väärtuseks Arkime lehel
        <a href="help#settings">Seaded</a>.
      </p>
      <p>
        <em>
          <strong>Märkus:</strong>
          Töölauad saavad korraga otsida ainult piiratud ajavahemikust (7 päeva, kui administraator pole muutnud seadet
          <code>dashboardMaxQueryDays</code>). Pikema ajavahemiku või valiku Kõik korral vidinaid ei laadita ja hoiatus selgitab põhjust.
        </em>
      </p>
      <div>
        <h6 id="dashboards">
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Töölauad
        </h6>
        <p>
          Arkime'ga on kaasas sisseehitatud töölauad: Ülevaade, Ühendused, üks iga protokolli jaoks
          ning kaustas Analüüs töölauad Sertifikaadid, Andmebaasid, Failid, Hostid, Multiedastus, OT, Marsruutimine, Turvalisus, Tarkvara ja Tunnelid.
          Pluginad, nagu Suricata ja Zeek Intel, lisavad oma töölauad, kui nende väljad on olemas.
          Sisseehitatud töölaudu ei saa muuta, kuid saad salvestada koopia ja muuta seda.
          Administraatorid saavad töölaudu juurde lisada, pannes eksporditud <code>*.dashboard.json</code> failid kataloogi <code>dashboardsDir</code>.
        </p>
        <p>
          Leht avab URL-is nimetatud töölaua (<code>?dashboard=&lt;id&gt;</code>),
          selle puudumisel sinu vaiketöölaua ja selle puudumisel töölaua Ülevaade.
          Töölaua määramiseks oma vaiketöölauaks märgi see töölaudade menüüs tärniga.
        </p>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-palette" /> Palett</dt>
          <dd>Valib diagrammides kasutatava värvipaleti.</dd>
          <dt><v-icon icon="mdi-plus" /> Lisa vidin</dt>
          <dd>Lisab vidina ja avab vidinaredaktori.</dd>
          <dt><v-icon icon="mdi-content-save" /> Töölauad</dt>
          <dd>
            Loetleb sisseehitatud ja salvestatud töölauad (kaustadesse rühmitatuna) ning laadib töölaua, kui sellel klõpsata.
            Siit saad ka alustada uut töölauda, salvestada praeguse (või salvestada selle uue töölauana),
            importida või eksportida töölaua JSON-ina, eksportida iga diagrammi PNG-na, salvestada töölaua PDF-ina brauseri printimisdialoogi abil,
            määrata oma vaiketöölaua (<v-icon icon="mdi-star-outline" />) ning muuta või kustutada enda töölaudu.
            Töölaudu saab jagada rollide ja kasutajatega, kummalegi kas vaatamis- või muutmisõigusega, ning korraldada kaustadesse.
          </dd>
          <dt><v-icon icon="mdi-cog" /> Seaded</dt>
          <dd>
            Töölaua seaded. Töölaua filter on otsingu avaldis, mis lisatakse selle töölaua igale vidinale.
            Kui see on määratud, näitab seda <v-icon icon="mdi-filter-outline" /> kiip.
          </dd>
          <dt><v-icon icon="mdi-tune-variant" /> Juhtelemendid</dt>
          <dd>Näitab töölaua filtri juhtelementides valitud väärtusi. Selle <v-icon icon="mdi-close" /> tühjendab need.</dd>
          <dt><v-icon icon="mdi-cancel" /> Tühista</dt>
          <dd>Tühistab laadimise. Lõpetamata jäänud vidinad saab seejärel uuesti laadida valikuga „Proovi kõiki ebaõnnestunuid uuesti“.</dd>
          <dt><v-icon icon="mdi-refresh-auto" /> Automaatne värskendus</dt>
          <dd>Laadib iga vidina taimeri alusel uuesti, 30 sekundist 1 tunnini. Kui leht on peidetud, jäetakse see vahele.</dd>
        </dl>
        <p>
          Oma töölaudu ja sinuga jagatud töölaudu saab ümber nimetada, uuesti jagada, ümber järjestada ja kustutada ka lehel
          <a href="help#settings">Seaded</a>.
        </p>
        <h6 id="widgets">
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Vidinad
        </h6>
        <ul>
          <li>Vidina teisaldamiseks lohista seda ikoonist <v-icon icon="mdi-drag-vertical" /> ja suuruse muutmiseks lohista selle paremat või alumist serva (laius 1 kuni 4 veergu, kõrgus 1 kuni 8 rida).</li>
          <li>Klõpsa vidina pealkirjal, et avada sama graafik lehel SPI Graafik või samad seansid lehel Seansid.</li>
          <li><v-icon icon="mdi-information-outline" /> näitab, kuidas vidin on seadistatud.</li>
          <li>
            Menüü <v-icon icon="mdi-dots-vertical" /> kaudu saab vidinat muuta, avada selle lehel SPI Graafik või Seansid, salvestada selle
            <a href="help#savedGraphs">SPI Graafiku salvestatud graafikuna</a>, laadida selle alla PNG- või CSV-failina, vaadata, kui kaua selle päring kestis, või selle eemaldada.
          </li>
          <li>Klõpsa diagrammis väärtusel, et avada <a href="help#valueMenu">väärtuse menüü</a>. Ajavahemiku muutmiseks lohista üle ajajoone.</li>
        </ul>
        <p>
          Diagrammividinad on samad mis <a href="help#spigraphTypes">SPI Graafiku graafikutüübid</a>
          (kusjuures Tabel on jagatud kaheks: Tabel (unikaalne) ja Tabel (ühisosa)).
          Järgmised vidinad on ainult töölaudadel:
        </p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Kaart</dt>
          <dd>Maailmakaart, kus riigid on toonitud seansside või mis tahes mõõdiku järgi.</dd>
          <dt>Mõõdik</dt>
          <dd>Üks suur arv otsingu kohta või üks arv välja iga populaarseima väärtuse kohta, valikulise trendijoone ja võrdlusega eelmise päeva või nädalaga.</dd>
          <dt>Näidik</dt>
          <dd>Näidikuna joonistatud mõõdik koos hoiatus- ja kriitilise tasemega.</dd>
          <dt>Seansside loend</dt>
          <dd>Otsingule vastavad seansid kompaktse tabelina, kus veerud, sortimise ja ridade arvu valid ise.</dd>
          <dt>Hõive statistika</dt>
          <dd>Püügisõlmede praegune statistika.</dd>
          <dt>Ajateave</dt>
          <dd>Otsingu ajavahemik ja piiramine.</dd>
          <dt>Markdown</dt>
          <dd>Märkmed pealkirjade, paksu ja kaldkirja, koodi, loendite ja linkidega.</dd>
          <dt>Töölauad</dt>
          <dd>Lingid teistele töölaudadele.</dd>
          <dt>Filtri juhtelement</dt>
          <dd>Võimaldab valida väärtusi, mille järgi töölauda filtreerida, vt allpool.</dd>
        </dl>
        <p>
          Vidinaredaktoris määratakse vidina pealkiri, vaade (tüüp), väli või väljad ning olenevalt tüübist
          mõõdik ja selle agregeerimisviis (summa, keskmine, min, maks, unikaalsete arv, mediaan või 90., 95. või 99. protsentiil),
          teine väli, mille järgi jaotada, virnastatud või rühmitatud tulbad, suund, lineaarne, logaritmiline või protsenditelg,
          võrdlus eelmise päeva või nädalaga, hoiatus- ja kriitiline tase, arvuvahemikud, kuvatavate väärtuste arv ja järjestus,
          vidina suurus ning vidina enda filter või vaade. Aluseks võib võtta ka SPI Graafiku salvestatud graafiku.
        </p>
        <h6 id="dashboardVariables">
          <v-icon icon="mdi-tune-variant" />&nbsp;
          Filtri juhtelemendid ja muutujad
        </h6>
        <p>
          Filtri juhtelemendi vidin on välja populaarseimate väärtuste loend (koos seansside arvuga), arvuvälja vahemiku liugur
          või tekstiväli (lubatud on <code>*</code> metamärgid).
          Valitud väärtused filtreerivad kõiki vidinaid või määravad ainult muutuja.
          Kasuta muutujat kujul <code>${name}</code> vidina pealkirjas või filtris või töölaua filtris ning see asendatakse valitud väärtustega.
          Kui midagi pole valitud, kuvatakse pealkirjas „Kõik“ ja muutujat kasutav filtriosa jäetakse välja.
          Valikud säilitatakse URL-is, nii et filtreeritud töölauda saab lingina jagada.
          Diagrammis väärtusel klõpsamine võib pakkuda ka valikut „Filtreeri töölauda selle järgi“.
        </p>
      </div>

      <hr>

      <!-- SESSIONS -->
      <h3 id="sessions">
        <v-icon icon="mdi-swap-horizontal" />&nbsp;
        Seansid
      </h3>
      <p>
        Arkime leht Seansid on koht, kust analüütik leiab suurema osa uuritavate seansside
        üksikasjadest. Sisesta otsing <a href="help#search">otsinguribale</a>
        ja ava seejärel seanss, et näha selle metaandmeid ja pakette.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-swap-horizontal" />&nbsp;
          Lehitsemine
        </h6>
        <p>
          Otsinguriba all olevate lehitsemise juhtelementidega saab liikuda tagastatud seansside vahel, 10 kuni 1000 seanssi lehe kohta (vaikimisi 50).
          Hõljuta kursorit teksti „Näitan ... kirjest ...“ kohal, et näha, mitmest seansist kokku otsiti.
        </p>
        <h6 id="views">
          <v-icon icon="mdi-eye" />&nbsp;
          Vaated
        </h6>
        <p>
          „Vaade“ on otsingu avaldis, mis lisatakse olemasolevatele päringutele.
          See piirab seansside hulka ja sarnaneb andmebaasi vaatega.
          Vaateid tasub kasutada levinud otsingupäringute jaoks, mida analüütik regulaarselt käivitab.
          Vaadet saab jagada teiste kasutajate ja rollidega.
        </p>
        <p>
          Kasutaja saab koos vaatega salvestada lehe Seansid praeguse veergude seadistuse.
          Kui vaade on salvestatud koos veergude seadistusega, uuendatakse vaate rakendamisel
          ka seansside tabeli veerud.
        </p>
        <p>
          Lisaks saab kasutaja otsingu avaldise hõlpsasti vaatena salvestada, klõpsates otsingu avaldise sisestusväljast
          paremal asuvat salvestusnuppu ( <v-icon icon="mdi-content-save" /> ).
        </p>
        <div class="mt-2">
          Oma vaadete nägemiseks klõpsa silmanuppu
          ( <v-icon icon="mdi-eye" /> ). See menüü võimaldab analüütikul:
          <ul>
            <li>
              Rakendada vaadet, klõpsates selle nimel. See lisab vaate praegusele päringule ja käivitab otsingu.
              Kui koos vaatega salvestati seansside tabeli veerud, uuendatakse tabeli veerud.
              Vaate kasutamise lõpetamiseks klõpsa „Mitte ükski“. Jagatud vaated on tähistatud ikooniga <v-icon icon="mdi-share-all" />.
            </li>
            <li>
              Klõpsata „Uus vaade“ ( <v-icon icon="mdi-plus-circle" /> ), et lisada praegune päring uue vaatena.
            </li>
            <li>
              Uuendada vaadet, klõpsates muutmisnuppu.
              ( <v-icon icon="mdi-pencil-box" /> )
              Vaadet saab muuta või kustutada ainult selle looja või administraator.
            </li>
            <li>
              Kustutada vaate, klõpsates kustutamisnuppu.
              ( <v-icon icon="mdi-trash-can-outline" /> )
            </li>
            <li>
              Panna vaate otsingu avaldise otsingu avaldise sisestusväljale,
              klõpsates avaldise rakendamise nuppu. ( <v-icon
                icon="mdi-share"
                class="mdi-flip-h" /> )
              Märkus: see ei käivita otsingut.
            </li>
            <li>
              Rakendada selle vaate veergude seadistuse seansside tabelile, klõpsates
              veergude rakendamise nuppu. ( <v-icon icon="mdi-view-column" /> )
              Märkus: see käivitab otsingu ja uuendab seansside tabeli veerud.
            </li>
          </ul>
        </div>
        <h6 id="actions">
          <v-icon icon="mdi-menu-down" />&nbsp;
          Tegevused
        </h6>
        <div>
          Otsinguriba kõrval asuv tegevuste nupp ( <v-icon icon="mdi-menu-down" /> ) sisaldab järgmist:
          <ol>
            <li>Ekspordi PCAP või Ekspordi PCAPNG, mis ekspordib seansside paketid. PCAPNG säilitab kõik liidesed ja lingitüübid; PCAP-i, milles lingitüübid seguneksid, ei looda.</li>
            <li>Ekspordi CSV, mis ekspordib seansside väljad.</li>
            <li>Lisa sildid või Eemalda sildid. Sildistatud seansse saab hiljem leida päringuga <code>tags == "blah"</code>.</li>
            <li>Eemalda andmed, mis puhastab paketid ja/või kustutab SPI andmed (kui sul on andmete eemaldamise õigus).</li>
            <li>Seansside saatmine teise Arkime klastrisse edasiseks analüüsiks (üks üksus iga seadistatud klastri kohta).</li>
            <li>Ekspordi lõikepunkt, mis loendab mitme välja unikaalsed kombinatsioonid ja avab tulemused uuel vahelehel.</li>
            <li>Loo perioodiline päring, mis avab uuel vahelehel lehe Jaht vahelehe Perioodilised päringud.</li>
          </ol>
          Eksportimise, sildistamise, eemaldamise ja saatmise tegevusi saab rakendada avatud seanssidele,
          praegusel lehel nähtavatele seanssidele või kõigile otsingule vastavatele seanssidele.
          Need võivad hõlmata ka pikkade, seotud segmentideks jagatud seansside teisi segmente.
        </div>
        <h6 id="visualizations">
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Visualiseeringud
        </h6>
        <div>
          Lehed Seansid ja SPI Vaade näitavad tulemuste kohal otsingu ajajoone graafikut.
          Juhtelementide kuvamiseks hõljuta kursorit graafiku kohal:
          <ul>
            <li>
              Vaata Seansside või lehel <a href="help#settings">Seaded</a> valitud ajajoone andmete filtrite järgi
              (vaikimisi Paketid, Baidid ja Andmebaidid).
              Paketid, Baidid ja Andmebaidid näitavad allikat ja sihtkohta eri värvidega.
            </li>
            <li>Jooned või Tulbad, skaalaga Lineaarne või Logaritm.</li>
            <li>
              Klõpsa ja lohista üle graafiku, et süveneda sellesse ajavahemikku.
              Märkus: see käivitab uue päringu.
            </li>
            <li>
              <v-icon icon="mdi-magnify-plus" /> ja <v-icon icon="mdi-magnify-minus" /> suumivad sisse ja välja
              ning <v-icon icon="mdi-chevron-left" /> ja <v-icon icon="mdi-chevron-right" /> liiguvad ajas tagasi ja edasi
              rippmenüüs valitud ulatuse võrra. Märkus: need käivitavad uue päringu.
            </li>
            <li>
              „Püügi taaskäivitused“ joonistab katkendjoone iga kord, kui püügisõlm käivitus,
              umbes viimase 10 päeva kohta.
              Kasuta seda näidikut, et vältida valesid järeldusi seansside kohta:
              püügiprotsessi taaskäivitumisel kaob teadmine protokolli olekust
              ja segmentide loendamine algab uuesti.
            </li>
            <li>„Ulatudes“ loendab iga seansi igas ajalõigus, mida see hõlmab, mitte ainult ühes.</li>
            <li>Katkendjoon tähistab praegust aega ja tööaeg on varjutatud, kui administraator on selle seadistanud.</li>
          </ul>
          Klõpsa <v-icon icon="mdi-earth" />, et avada seansside riikide maailmakaart.
          Lülita sisse või välja allika (S), sihtkoha (D) ja XFF riigid, laienda kaarti ikooniga <v-icon icon="mdi-arrow-expand" />, et näha top 10,
          ning suumi nuppude või hiirerattaga. Klõpsa riigil, et lisada see otsingusse.
        </div>
        <h6 id="sessionsTable">
          <v-icon icon="mdi-table" />&nbsp;
          Seansside tabel
        </h6>
        <p>
          Esimese veeru päises asuv tabeli valikute nupp ( <v-icon icon="mdi-table-cog" /> ) võimaldab:
        </p>
        <ul>
          <li>Avada kõik nähtavad seansid (kuni 50) või sulgeda kõik avatud seansid.</li>
          <li>Sobitada tabeli akna suurusega.</li>
          <li>Lülitada nähtavaid veerge ( <v-icon icon="mdi-view-column" /> ); väljade leidmiseks on otsingukast.</li>
          <li>
            Salvestada veerud veerupaigutusena ( <v-icon icon="mdi-content-save-plus" /> ), uuendada laaditud paigutust
            või laadida salvestatud paigutuse ( <v-icon icon="mdi-folder-open" /> ), sealhulgas sinuga jagatud paigutused
            ( <v-icon icon="mdi-account-multiple" /> ) ja paigutuse „Arkime Vaikeseade“.
            Paigutusi muudetakse ja jagatakse lehel <a href="help#settings">Seaded</a>.
          </li>
        </ul>
        <p>
          <em>
            <strong>Näide:</strong>
            Kahtlasi IRC seansse uuriv analüütik saab kuvada ainult veerud Algusaeg, Allika IP, Sihtkoha IP, Sihtkoha port, IRC kanal ja IRC hüüdnimi,
            salvestada selle paigutusena ja laadida selle järgmise uurimise jaoks uuesti.
          </em>
        </p>
        <p>
          Veerg Info, mis on alati viimane, näitab iga seansi kohta mõnda huvitavat välja.
          Selle oma <v-icon icon="mdi-table-cog" /> nupuga saab valida, salvestada ja laadida, milliseid välju see näitab.
        </p>
        <div class="mt-2">
          Hõljuta kursorit veerupäise kohal ja klõpsa veerumenüü ( <v-icon icon="mdi-menu-down" /> ) nuppu, et:
          <ul>
            <li>Peita veerg</li>
            <li>Eksportida veeru unikaalsed väärtused koos loendusega või ilma (IP-väljade puhul ka koos portidega)</li>
            <li>Avada väli lehel <a href="help#spigraph">SPI Graafik</a></li>
            <li>Lisada otsingusse <code>field == EXISTS!</code></li>
            <li>Pöörata välja järgi, mis avab uue Seansside vahelehe ja otsib kõiki sellel lehel olevaid väärtusi</li>
          </ul>
        </div>
        <p>
          Klõpsa veerupäisel, et selle järgi sortida, ja klõpsa Shift-klahvi all hoides, et lisada (või eemaldada) teisene sortimine.
          Veeru teisaldamiseks lohista veerupäist ja suuruse muutmiseks lohista selle serva.
        </p>
        <p>
          Kui seansid on avatud, loetleb lehe paremas servas olev sakk <v-icon icon="mdi-chevron-double-left" />
          need. Klõpsa ühel, et selle juurde kerida.
        </p>
        <h6 id="sessionDetail">
          <v-icon icon="mdi-plus" />&nbsp;
          Seansi detailid
        </h6>
        <p>
          Seansi avamiseks klõpsa sellest vasakul asuvat plussnuppu.
          Seansi detailides on kuni kolm vahekaarti; see, milline neist avaneb esimesena, määratakse lehel <a href="help#settings">Seaded</a>.
        </p>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-information-outline" /> Detailid</dt>
          <dd>
            Seansi kõik väljad kaartidel: esmalt Üldine ja seejärel iga protokoll.
            Kaardi ahendamiseks klõpsa selle pealkirjal ning nupuga <v-icon icon="mdi-view-column" /> saad kuvada ühe, kaks või kolm veergu.
            Iga välja kõrval olev sildimenüü ekspordib selle unikaalsed väärtused, avab selle lehel SPI Graafik,
            lülitab selle veeruks või Info veergu või lisab otsingusse <code>EXISTS!</code>.
          </dd>
          <dt><v-icon icon="mdi-package-variant-closed" /> Paketid</dt>
          <dd>
            Seansi paketid. Vali, mitu paketti kuvada ja millises vormingus (loomulik, ascii, utf8 või kuuskant),
            ning näita või peida allika ja sihtkoha paketid.
            Menüü Paketi valikud näitab tooreid või uuesti kokku pandud pakette, paketi infot (ajatemplid) ja reanumbreid (kuuskant),
            pakib andmed lahti, näitab pilte ja faile (ole sellega ettevaatlik, kui uurid tundlikke pilte),
            rakendab dekodeerimisi (UnXOR, Unbase64) ja avab paketid CyberChefis.
            Peidetud, kui sul pole lubatud PCAP-i näha.
          </dd>
          <dt><v-icon icon="mdi-magnify-scan" /> Shark</dt>
          <dd>
            Pakettide Wiresharki-laadne dissektsioon pakettide loendi, protokollipuu ja kuueteistkümnendbaitidega muudetava suurusega paanidel.
            Dissektsiooni tegemiseks käivitab vaataja eraldi programmina <a href="https://www.wireshark.org/docs/man-pages/tshark.html">tshark</a>, mis pärineb projektist
            <a href="https://www.wireshark.org">Wireshark</a>.
            Kuvatakse ainult siis, kui vaatajale on tshark paigaldatud.
            Vt <a
              href="help#credits"
              class="no-decoration">Tänuavaldused</a>.
          </dd>
        </dl>
        <p>
          Igal vahekaardil on otsingukast ( <v-icon icon="mdi-magnify" /> ). Vahekaardil Paketid otsib see pakettide sisust ascii, hexi või regexina.
          Vahekaartide kohal olev tööriistariba võimaldab:
        </p>
        <ul>
          <li><v-icon icon="mdi-link" /> kopeerida seansi püsilingi, avada selle või pöörata selle järgi</li>
          <li><v-icon icon="mdi-download" /> laadida seansi alla PCAP- või PCAPNG-failina ning segmenteeritud seansside puhul kas segmendi või kogu seansi</li>
          <li><v-icon icon="mdi-arrow-up-circle" /> <v-icon icon="mdi-arrow-down-circle" /> laadida alla allika või sihtkoha toorandmed</li>
          <li><v-icon icon="mdi-source-branch" /> otsida pika seansi kõiki segmente</li>
          <li><v-icon icon="mdi-cog" /> eksportida, sildistada, eemaldada või saata see seanss</li>
        </ul>
        <h6 id="valueMenu">
          <v-icon icon="mdi-menu-down" />&nbsp;
          Väärtuste menüüd
        </h6>
        <p>
          Klõpsa välja väärtusel peaaegu kõikjal Arkime's (seansside tabel, seansi detailid, SPI Vaade, SPI Graafik, Featherprint), et avada selle menüü:
        </p>
        <ul>
          <li><strong>ja</strong>, <strong>ja mitte</strong>, <strong>või</strong> või <strong>või mitte</strong> lisab väärtuse vastava operaatoriga otsingusse (IP-väljade puhul ka koos pordiga)</li>
          <li>Ava seansid, Uus seansside vaheleht või Uus seansside vaheleht (ainult selle väärtusega)</li>
          <li>Kopeeri väärtus</li>
          <li>Kõik administraatori seadistatud väärtustoimingud, näiteks Featherprint Lookup IP-de jaoks</li>
        </ul>
        <p>Algus- või lõpuajal klõpsamine määrab otsingu algus- või lõpuaja.</p>
      </div>

      <hr>

      <!-- SPI VIEW -->
      <h3 id="spiview">
        <v-icon icon="mdi-eyedropper" />&nbsp;
        SPI Vaade
      </h3>
      <p>
        SPI (Session Profile Information ehk seansi profiiliteave) Vaadet kasutatakse selleks, et süveneda seansi konkreetsetesse mõõdikutesse, mida analüütik soovib lähemalt uurida.
        See näitab sinu valitud väljade populaarseimaid väärtusi koos loendustega, nii et näed ühe pilguga, mis sinu andmetes on.
        Päringu käsitsi kirjutamise asemel saab analüütik klõpsata väärtusel, et lisada see <a href="help#valueMenu">väärtuse menüü</a> kaudu otsingusse.
        Näiteks selleks, et näha kõiki praeguses ajaaknas salvestatud BASIC-autoriseerimispäiseid, ava kategooria http ja luba
        väli http.authorization. Seejärel saab otsingut täiendada konkreetse autoriseerimisstringiga
        või metamärgiga, et näha kõiki teatud tüüpi autoriseerimispäiseid (Basic *, BEARER * jne).
      </p>
      <ul>
        <li>
          Väljad on rühmitatud kategooriatesse. Kategooria avamiseks või sulgemiseks klõpsa selle pealkirjal.
          Iga kategooria loetleb oma protokollid koos loendustega ning „Laadi kõik“ ja „Laadi kõik maha“ näitavad või peidavad kõik selle väljad.
        </li>
        <li>
          Klõpsa kategoorias välja nimel, et seda näidata või peita, või otsi kategooriast välju.
          <v-icon icon="mdi-chevron-double-down" /> näitab kõiki kategooria välju.
        </li>
        <li>
          Iga kuvatav väli loetleb oma väärtused koos loendustega. Klõpsa „rohkem...“ või „...vähem“, et näha 100 väärtust rohkem või vähem.
          Välja menüü peidab selle, ekspordib selle unikaalsed väärtused, avab selle lehel SPI Graafik või pöörab selle järgi
          (uus Seansside vaheleht, mis otsib kõiki selle loetletud väärtusi).
        </li>
        <li><a href="help#visualizations">Ajajoone graafik ja kaart</a> töötavad samamoodi nagu lehel Seansid.</li>
      </ul>
      <p>
        <strong>Nõuanne:</strong>
        Analüütik saab lehel SPI Vaade kuvatud/peidetud väljad salvestada või laadida, klõpsates väljade seadistuse salvestamise/laadimise
        ( <v-icon icon="mdi-view-column" /> ) nuppu. Neid paigutusi saab jagada ja muuta lehel <a href="help#settings">Seaded</a>.
      </p>

      <hr>

      <!-- SPI GRAPH -->
      <h3 id="spigraph">
        <v-icon icon="mdi-chart-bar" />&nbsp;
        SPI Graafik
      </h3>
      <p>
        Leht SPI Graafik kuvab mis tahes välja populaarseimad väärtused diagrammina. See leht on väga kasulik nii tegevusest kiire ülevaate saamiseks
        kui ka süvaanalüüsiks. Näiteks praeguses ajaaknas nähtud http.user väärtuste kuvamiseks
        tipi SPI Graafiku väljakasti http.user.
        Vali graafiku tüüp; graafikutüübid Ühendused, Ühenduste puu ja Ühenduste ring näitavad, kes kellega suhtleb.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Tööriistariba
        </h6>
        <dl class="dl-horizontal has-icons">
          <dt>Graafiku tüüp</dt>
          <dd>Graafiku tüüp, vt <a href="help#spigraphTypes">allpool</a>.</dd>
          <dt><v-icon icon="mdi-content-save" /> Salvestatud graafikud</dt>
          <dd><a href="help#savedGraphs">Salvestatud graafikute</a> menüü.</dd>
          <dt><v-icon icon="mdi-cog" /> Seaded</dt>
          <dd>Graafiku kõik seaded, vt <a href="help#spigraphSettings">Graafiku seaded</a>.</dd>
          <dt>SPI Graafik</dt>
          <dd>Väli, mille kohta graafik koostatakse. Vaikeväärtus määratakse lehel <a href="help#settings">Seaded</a>.</dd>
          <dt>Maksimaalne elementide arv</dt>
          <dd>Mitu välja populaarseimat väärtust kuvada. Suurenda seda, et näha mürarikka välja rohkem väärtusi.</dd>
          <dt>Mõõdik</dt>
          <dd>Seansid või üks sinu ajajoone andmete filtritest, tüüpide puhul, mis seda toetavad.</dd>
          <dt>Lisa veel üks väli</dt>
          <dd>
            Tulp, Sõõrik, Vahvel, Tabel, Puukaart, Sankey, Maatriks ja Mosaiik saavad kuvada rohkem kui üht välja.
            Iga lisatud väli kuvatakse kiibina, mida saab järjestuse muutmiseks lohistada või ikooniga <v-icon icon="mdi-close" /> eemaldada.
          </dd>
          <dt><v-icon icon="mdi-download" /> Ekspordi CSV</dt>
          <dd>Ekspordib andmed CSV-failina, tüüpide puhul, mis seda toetavad.</dd>
        </dl>
        <h6 id="spigraphTypes">
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Graafikutüübid
        </h6>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Ajajoon</dt>
          <dd>
            Ajajoon iga populaarseima väärtuse kohta. Valik Paigutus kuvab ühe ajajoone (ja kaardi) väärtuse kohta
            või ühe graafiku, kus väärtused on virnastatud, protsentidena või ülekattes. Ajavahemiku muutmiseks lohista üle graafiku.
          </dd>
          <dt>Pindala</dt>
          <dd>Väärtuste ajajooned täidetud aladena: virnastatult, protsentidena või ülekattes.</dd>
          <dt>Kellaaeg</dt>
          <dd>Nädala tunnid, mis on värvitud mõõdiku järgi, kogu otsingu ja iga populaarseima väärtuse kohta, et märgata töövälise aja liiklust.</dd>
          <dt>Soojuskaart</dt>
          <dd>Üks rida väärtuse ja üks veerg ajalõigu kohta, toonitud mõõdiku järgi. Loenduse nägemiseks hõljuta kursorit lahtri kohal.</dd>
          <dt>Tulp</dt>
          <dd>Üks tulp väärtuse kohta. Teine väli jagab iga tulba virnastatud või rühmitatud osadeks. Tulbad võivad olla horisontaalsed.</dd>
          <dt>Kombineeritud</dt>
          <dd>Populaarseimad väärtused ühe mõõdiku tulpadena ja teise mõõdiku joon eraldi teljel (näiteks seansid ja baidid).</dd>
          <dt>Hajuvus</dt>
          <dd>Populaarseimad väärtused, mille asukoha määravad kaks mõõdikut ja suuruse valikuline kolmas, et märgata teistest eristuvaid väärtusi.</dd>
          <dt>Sõõrik</dt>
          <dd>
            Pesastatud rõngad, üks iga välja kohta, või jagatuna mitmeks väikeseks sektordiagrammiks, üks esimese välja iga väärtuse kohta.
            „Näita muud“ lisab sektori kõige jaoks, mis jääb populaarseimatest väärtustest välja. Suumimiseks keri ja nihutamiseks lohista.
          </dd>
          <dt>Sõnapilv</dt>
          <dd>Välja väärtused, mille suurus sõltub loendusest. Klõpsa sõnal, et lisada see otsingusse.</dd>
          <dt>Vahvel</dt>
          <dd>100 ruutu, igaüks 1% seanssidest, värvitud populaarseimate väärtuste järgi. Teine väli joonistab ühe vahvli väärtuse kohta.</dd>
          <dt>Tabel</dt>
          <dd>
            Väärtused ja loendused. Mitme välja korral loetleb Ühisosa nende kombinatsioonid ja Unikaalne iga välja populaarseimad väärtused kõrvuti.
            Sortimiseks klõpsa päisel; veerge saab peita ja näidata.
          </dd>
          <dt>Puukaart</dt>
          <dd>Pesastatud kastid, mille suurus sõltub loendusest, üks tase välja kohta.</dd>
          <dt>Sankey</dt>
          <dd>Vood iga välja väärtustest järgmise välja väärtusteni.</dd>
          <dt>Maatriks</dt>
          <dd>Ühe välja väärtused vasakus servas ülalt alla ja teise välja väärtused ülaservas; iga lahter on toonitud nende ühiste seansside arvu järgi.</dd>
          <dt>Mosaiik</dt>
          <dd>Esimese välja väärtused veergudena, mille laius vastab nende osakaalule seanssides, igaüks jagatud teise välja väärtuste järgi.</dd>
          <dt>Ühendused</dt>
          <dd>Allika- ja sihtkohaväärtuste jõugraaf, vt <a href="help#connections">Ühendused</a>.</dd>
          <dt>Ühenduste puu</dt>
          <dd>Kes milleni ühest hostist jõudis, hüpe hüppe haaval.</dd>
          <dt>Ühenduste ring</dt>
          <dd>Hostid ringil, kus iga omavahel suhelnud paari vahel on kaar, värvitud protokolli või sinu valitud välja järgi.</dd>
        </dl>
        <p>
          Sõõrik, Tabel, Puukaart, Sankey, Maatriks, Mosaiik ning jaotatud Tulp ja Vahvel loendavad ainult seansse.
          Hõljuta kursorit väärtuse kohal, et näha hüpikakent selle loenduse ja <a href="help#valueMenu">väärtuse menüüga</a>;
          Esc või <v-icon icon="mdi-close" /> sulgeb selle.
        </p>
        <h6 id="spigraphSettings">
          <v-icon icon="mdi-cog" />&nbsp;
          Graafiku seaded
        </h6>
        <p>
          Nupp <v-icon icon="mdi-cog" /> avab graafiku kõik seaded, sealhulgas need, millel pole tööriistaribal juhtelementi.
          Need on samad seaded, mis on töölaua vidinal, näiteks mõõdiku agregeerimisviis
          (summa, keskmine, min, maks, unikaalsete arv, mediaan või protsentiil), hoiatus- ja kriitiline tase, suund, telje skaala,
          arvuvahemikud ja järjestus.
          Tüüpide Ajajoon, Pindala, Kellaaeg, Soojuskaart, Kombineeritud ja Hajuvus puhul on seal ka „Sorteeri“ (loenduse järgi või tähestikuliselt)
          ja „Värskenda iga“, mis laadib graafiku iga mõne sekundi järel uuesti.
          Graafiku uuesti joonistamiseks klõpsa Rakenda.
        </p>
        <h6 id="savedGraphs">
          <v-icon icon="mdi-content-save" />&nbsp;
          Salvestatud graafikud
        </h6>
        <p>
          Menüü <v-icon icon="mdi-content-save" /> salvestab praeguse graafiku (selle tüübi, väljad, valikud, otsingu ja vaate),
          uuendab laaditud graafikut või laadib salvestatud graafiku, sealhulgas sinuga jagatud graafikud ( <v-icon icon="mdi-share-all" /> ).
          Salvestatud graafikuid saab jagada rollide ja kasutajatega ning korraldada kaustadesse.
          „Lisa praegune graafik töölauale“ lisab selle vidinana <a href="help#arkime">Arkime töölauale</a>.
          Oma salvestatud graafikuid saab hallata ka lehel <a href="help#settings">Seaded</a>.
        </p>
        <h6 id="connections">
          <v-icon icon="mdi-sitemap" />&nbsp;
          Ühenduste graafikud
        </h6>
        <p>
          Graafikutüüp Ühendused (mis asendas vana lehe Ühendused) joonistab graafi sinu valitud allika- ja sihtkohaväärtuste vahele.
          Selle meetodiga saab seoseid visuaalselt tuvastada.
          Näiteks määra Allikas väärtuseks ip.src ja Sihtkoht väärtuseks ip.dst:port, et näha, millised allika IP-d suhtlevad milliste sihtkoha IP ja pordi kombinatsioonidega.
          Sõlmed, mis on ainult allikas, ainult sihtkoht või mõlemad, on eri värvi, nagu näitavad kiibid Allikas, Sihtkoht ja „Allikas ja sihtkoht“.
          Graafikutüübid Ühenduste puu ja Ühenduste ring joonistavad samad ühendused teisiti.
        </p>
        <p>
          <em>
            <strong>Märkus:</strong>
            Vaikimisi allika- ja sihtkohavälja saab määrata üldistes seadetes (Ühendused allikas ja Ühendused sihtkoht).
          </em>
        </p>
        <dl class="dl-horizontal has-icons">
          <dt>Valimi suurus</dt>
          <dd>Mitme seansi põhjal graafik koostatakse.</dd>
          <dt>Min ühendusi</dt>
          <dd>Minimaalne seansside arv kahe sõlme vahel, et neid kuvataks.</dd>
          <dt>Kaal</dt>
          <dd>Mis määrab sõlmede ja linkide suuruse: Seansid, Paketid, Toores baitide koguarv, Andmebaitide koguarv või Puudub.</dd>
          <dt><v-icon icon="mdi-circle-outline" /> Hüpikakna väljad</dt>
          <dd>
            <v-icon icon="mdi-circle-outline" /> valib sõlmede hüpikakendes kuvatavad väljad
            ja <v-icon icon="mdi-link" /> linkide hüpikakendes kuvatavad väljad.
          </dd>
          <dt>Juur ja Sügavus</dt>
          <dd>Ainult Ühenduste puu. Host, millest puu algab (vaikimisi aktiivseim allikas), ja mitu hüpet järgida. Klõpsa sõlmel, et teha sellest juur.</dd>
          <dt>Maksimaalselt kuvatud</dt>
          <dd>Ainult Ühenduste ring. Mitu aktiivseimat hosti on ringil. Hõljuta kursorit hosti või legendi värvi kohal, et tõsta esile ainult selle kaared.</dd>
        </dl>
        <ul>
          <li>
            Hõljuta kursorit sõlme või lingi kohal, et näha hüpikakent selle seansside, linkide ja sinu valitud väljadega.
            Hüpikaknast saab sõlme või lingi peita, kuni graafik uuesti joonistatakse.
            Esc või <v-icon icon="mdi-close" /> sulgeb selle.
          </li>
          <li>Ainult Ühendused: lohista sõlme, et lukustada see paigale, ja klõpsa <v-icon icon="mdi-lock-open" />, et vabastada kõik sõlmed.</li>
          <li>Ainult Ühendused: <v-icon icon="mdi-plus-network" /> ja <v-icon icon="mdi-minus-network" /> suurendavad või vähendavad sõlmedevahelist kaugust.</li>
          <li><v-icon icon="mdi-format-font-size-increase" /> ja <v-icon icon="mdi-format-font-size-decrease" /> muudavad sõlmede siltide suurust.</li>
          <li>Sisse ja välja suumimiseks keri või klõpsa <v-icon icon="mdi-magnify-plus" /> ja <v-icon icon="mdi-magnify-minus" />.</li>
          <li><v-icon icon="mdi-download" /> laadib alla graafiku PNG-pildi.</li>
        </ul>
        <div class="mt-2">
          Määra ajavahemik „Baasjoon“, et näha võrgus toimunud muutusi:
          esile tõstetakse võrku ilmuvad uued ja sealt kaduvad vanad ühendused.
          Iga sõlme sildi kõrval ja sõlmede hüpikakendes on märgid, mis kirjeldavad sõlme olekut:
          <ul>
            <li>Uued sõlmed ( ✨) - tegelikes tulemustes, kuid mitte baasjoone tulemustes.</li>
            <li>Vanad sõlmed ( 🚫) - ainult baasjoone tulemustes.</li>
            <li>Mõlemas esinevad sõlmed - nii tegelikes kui ka baasjoone tulemustes.</li>
          </ul>
        </div>
        <div class="mt-2">
          Kui oled valinud baasjooneks ajavahemiku, näitab „Baasjoone nähtavus“:
          <ul>
            <li>Kõik - kõik sõlmed</li>
            <li>Tegelik - sõlmed, mis esinevad „praeguse“ ajavahemiku päringu tulemustes</li>
            <li>Baasjoon - sõlmed, mis esinevad „baasjoone“ ajavahemiku päringu tulemustes</li>
            <li>Ainult uus - sõlmed, mis esinevad „praeguses“, kuid MITTE „baasjoone“ ajavahemikus</li>
            <li>Ainult baasjoon - sõlmed, mis esinevad „baasjoone“, kuid MITTE „praeguses“ ajavahemikus</li>
          </ul>
        </div>
      </div>

      <hr>

      <!-- HUNT -->
      <h3 id="hunt">
        <v-icon icon="mdi-eye" />&nbsp;
        Jaht
      </h3>
      <p>
        Lehel Jaht on kaks vahelehte, mis erinevad selle poolest, millal nad seansse vaatavad:
        <strong>Otsi üks kord</strong> ( <v-icon icon="mdi-eye" /> ) otsib juba olemasolevate seansside pakettidest
        ja <strong>Jälgi pidevalt</strong> ( <v-icon icon="mdi-autorenew" /> ) kontrollib pidevalt uusi seansse nende saabumisel.
        Otsi üks kord ja korduvad jahid vajavad jahiõigust (<code>packetSearch</code>) ja perioodilised päringud peidab <code>disableCron</code>.
      </p>
      <table class="arkime-table mb-3">
        <thead>
          <tr>
            <th>&nbsp;</th>
            <th>Mida vaatab</th>
            <th>Millal</th>
            <th>Kulu</th>
            <th>Mida teeb vastega</th>
          </tr>
        </thead>
        <tbody>
          <tr>
            <th><v-icon icon="mdi-eye" />&nbsp;Jaht (Otsi üks kord)</th>
            <td>Pakettide sisu: tekst, hex või regex</td>
            <td>Üks kord, otsinguribal valitud ajavahemiku kohta</td>
            <td>Suur, loeb pcap-faile, üks jaht korraga</td>
            <td>Lisab huntName ja huntId, teavitab, võib tekitada tuvastuse</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-eye-refresh" />&nbsp;Korduv jaht (Jälgi pidevalt)</th>
            <td>Avaldisele vastavate seansside pakettide sisu</td>
            <td>Iga mõne minuti järel, uute seansside kohta</td>
            <td>Suur, vaheldub teiste jahtidega</td>
            <td>Sama mis jahil</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-database-refresh" />&nbsp;Perioodiline päring (Jälgi pidevalt)</th>
            <td>Arkime indekseeritud seansiväljad, mis tahes avaldis</td>
            <td>Iga minuti järel, uute seansside kohta 90 sekundit tagapool</td>
            <td>Väike</td>
            <td>Sildistab, ekspordib teise klastrisse, teavitab, võib tekitada tuvastuse</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-file-code" />&nbsp;Tuvastusreeglid, skriptid ja pluginad</th>
            <td>Seanss sellisena, nagu püügiprotsess seda näeb</td>
            <td>Pakettide saabumisel</td>
            <td>Kõige väiksem</td>
            <td>Tekitab tuvastuse</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-shield-alert" />&nbsp;Tuvastuste leht</th>
            <td colspan="4">
              See pole otsing: läbivaatamiseks mõeldud loend kõigest, mida ülaltoodu on tekitanud.
            </td>
          </tr>
        </tbody>
      </table>
      <p>
        Tuvastusi tekitav perioodiline päring ja reeglifailis olev reegel võivad sarnaneda.
        Kasuta reeglit, kui vajalikud väljad on teada juba püügi ajal ja reegel võib olla failis;
        kasuta perioodilist päringut hiljem lisatud väljade jaoks, nagu WISE väljad või sildid, või kui seda peavad looma kasutajad, kellel pole reeglifailidele ligipääsu.
      </p>
      <p>
        Vaheleht Otsi üks kord võimaldab kasutajatel otsida seansside pakettidest teksti, et leida seda, mis indekseerimisel märkamata jäi.
        Jahi alustamiseks klõpsa vahelehtedest paremal nuppu „Loo paketiotsingu töö“.
        Vorm algab sellest, milliseid seansse otsida: avaldis ja ajavahemik.
        Need on alguses sinu otsing lehel Seansid, nii et seansside kitsendamine kõigepealt seal töötab samuti.
        Nende all näitab vorm, mitmest seansist jaht otsib, ja uuendab seda, kui sa neid muudad.
        Ülejäänud vormi kirjeldatakse allpool:
      </p>
      <dl class="dl-horizontal dl-horizontal-wide">
        <dt>Nimi</dt>
        <dd>Jahi nimi (mitmel jahil võib olla sama nimi)</dd>
        <dt>Maksimaalne pakettide arv seansi kohta, mida uurida</dt>
        <dd>Maksimaalne pakettide arv, mille seest jaht igas seansis otsib</dd>
        <dt>Teavitajad</dt>
        <dd>Valikulised teavitajad, mis käivituvad vea korral, vastete leidmisel (iga 10 minuti järel) või jahi lõppemisel.</dd>
        <dt>Kirjeldus</dt>
        <dd>Jahi kirjeldus (kasulik jagamisel)</dd>
        <dt>Otsing</dt>
        <dd>Otsitav tekst: ascii, tõstutundlik ascii, hex, ohutu regex või ohutu hex-regex (RE2 süntaks)</dd>
        <dt>Otsi allika/sihtkoha pakette</dt>
        <dd>Kas otsida allika või sihtkoha pakettidest või mõlemast. Valida tuleb vähemalt üks.</dd>
        <dt>Otsi tooreid / uuesti kokku pandud pakette</dt>
        <dd>Kas otsida toorestest või uuesti kokku pandud pakettidest</dd>
        <dt>Jaga rollidega</dt>
        <dd>Rollid, mis saavad tulemusi vaadata.</dd>
        <dt>Kasutajad</dt>
        <dd>Komaga eraldatud loend kasutajatest, kes lisatakse jahile, et nad saaksid tulemusi vaadata.</dd>
        <dt>Korduv</dt>
        <dd>
          Kui soovid ühekordse otsingu asemel uusi seansse pidevalt otsida, loo vahelehel Jälgi pidevalt korduv jaht.
        </dd>
        <dt>Tekita tuvastusi</dt>
        <dd>
          Tekitab iga vastanud seansi kohta tuvastuse, kasutades antud nime, tõsidust ja muid seadeid.
          Kuvatakse, kui andmebaas on uuendatud, ning sisselülitamiseks või muutmiseks on vaja ühte rollidest <code>detectionsCreateRoles</code> (vaikimisi arkimeAdmin).
        </dd>
      </dl>
      <p>
        Kui jaht on loodud, lisatakse see <strong>jahi tööde järjekorda</strong>. Jahid töötavad ükshaaval ja
        neid saab peatada, et mõni teine jaht saaks töötada. Kui jaht on lõppenud, lisatakse see
        <strong>jahi tööde ajalukku</strong>. Seal saad avada jahile vastanud seansid,
        käivitada selle uuesti sinu valitud ajavahemiku kohta ( <v-icon icon="mdi-refresh" /> ) või korrata seda algse ajavahemiku kohta ( <v-icon icon="mdi-repeat" /> ),
        muuta selle kirjeldust ja seda, kellega seda jagatakse, või kustutada selle ajaloost.
        Jahi saab ka tühistada. See lihtsalt peatab pakettide otsimise ja teisaldab jahi jahi ajalukku.
      </p>
      <p>
        Jahid lisavad vastavatele seanssidele väljad <code>huntName</code> ja <code>huntId</code>.
        Nende väljade järgi saad seansside otsinguribal igal ajal otsida. Jahi kustutamine ajaloost
        ei eemalda neid välju seanssidest. Kui vasteid on ja sul on eemaldamisõigus,
        saad need väljad eemaldada, klõpsates nuppu <v-icon icon="mdi-close" />.
      </p>
      <p>
        <strong>Teave:</strong> tavakasutaja saab vaadata/peatada/kustutada ainult enda jahte (ja näha temaga jagatud jahtide tulemusi), kuid administraator saab vaadata/peatada/kustutada kõiki jahte.<br>
        <strong>Hoiatus:</strong> pakettide otsing võtab kaua aega ja võib vaatajat aeglustada, kui otsid paljudest seanssidest.
        Kasutajaid hoiatatakse, kui nad üritavad otsida rohkem kui 100 000 seansist. Tavakasutajad ei saa otsida rohkem kui 1 000 000
        seansist ja administraatorid rohkem kui 10 000 000 seansist (neid väärtusi saab seadistuses muuta).
      </p>
      <h6 id="periodicQueries">
        <v-icon icon="mdi-autorenew" />&nbsp;
        Jälgi pidevalt
      </h6>
      <p>
        Vaheleht Jälgi pidevalt loetleb jälgimised: perioodilised päringud ( <v-icon icon="mdi-database-refresh" /> ), mis kontrollivad seansivälju,
        ja korduvad jahid ( <v-icon icon="mdi-eye-refresh" /> ), mis otsivad ka pakettide sisust.
        „Uus jälgimine“ küsib, kumba luua. Jälgimise muutmiseks laienda see.
        <br>
        Korduv jaht otsib iga mõne minuti järel pidevalt uusi seansse, mis vastavad selle avaldisele, alates sellele valitud algusajast.
        See töötab praegusest hetkest mõne minuti võrra tagapool. Kontrollide vahel see ootab ( <v-icon icon="mdi-timer-sand" /> )
        ja jätkab, kuni see peatatakse või lõpetatakse. Lõpetatud korduv jaht liigub vahelehe Otsi üks kord jahi ajalukku.
        <br>
        Perioodilised päringud saavad vastavaid seansse sildistada või sildistada ja saata teise klastrisse,
        tekitada iga vastava seansi kohta tuvastuse (vaja on ühte rollidest <code>detectionsCreateRoles</code>, vaikimisi arkimeAdmin)
        ning teavitada teavitajaid. Päring käivitatakse seansside peal 90-sekundilise viivitusega, et kõik
        selle seansi uuendused oleksid kindlasti lõpule viidud.
      </p>

      <template v-if="!$constants.DISABLE_DETECTIONS_UI">
        <hr>

        <!-- DETECTIONS -->
        <h3 id="detections">
          <v-icon icon="mdi-shield-alert-outline" />&nbsp;
          Tuvastused
        </h3>
        <p>
          Tuvastuste leht loetleb tuvastuskirjed, mille on tekitanud reeglifailid, skriptid, pluginad, jahid ja perioodilised päringud.
          Kirje on ühe reegli üks tuvastus; selle kordused, kuni kirje on veel avatud, suurendavad selle loendurit uute kirjete loomise asemel.
          Leht otsib otsinguribal valitud ajavahemikust.
          Tuvastuste sisselülitamise, näidisreeglite kasutamise või oma reeglite kirjutamise kohta vaata <a href="https://arkime.com/detections">arkime.com/detections</a>.
        </p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Otsing</dt>
          <dd>
            Avaldis kirjete kohta, näiteks <code>severity &gt;= medium &amp;&amp; ip == 10.0.0.0/8</code>.
            Väljad täienevad tippimisel automaatselt ja <v-icon icon="mdi-arrow-expand" /> avab suurema redaktori.
            See algab väärtusega <code>status != archived</code>, nii et arhiveeritud kirjed on peidetud; tühjendage see, et näha kõiki kirjeid.
          </dd>
          <dt>Tõsidus</dt>
          <dd>
            Loendurid Kõrge, Keskmine, Madal ja Info. Klõpsake ühel, et lisada see otsingusse, näiteks <code>severity == high</code>.
          </dd>
          <dt>Kirjed / Reegli järgi</dt>
          <dd>
            Kirjed loetleb iga kirje. Reegli järgi rühmitab need reegli kaupa koos kirjete arvu ja kogu loenduriga;
            klõpsake reeglil, et näha selle kirjeid, või veeru päisel, et selle järgi sortida.
          </dd>
          <dt>Üksikasjad</dt>
          <dd>
            Laiendage kirjet, et näha selle reeglit, reegli definitsiooni, reeglistikku, kategooriat, viiteid, haavatavusi, MITRE ATT&amp;CK tehnikaid,
            ulatust, identifikaatorit, Community ID-d, tõendeid ja triaaži ajalugu.
            „Kuva seansid“ avab Seansside lehe seanssidega, millel see tekkis, ja selle kõrval olev number näitab, mitu neid on.
          </dd>
          <dt>Triaaž</dt>
          <dd>
            Valige kirjed ning eskaleerige, märkige häälestamist vajavaks, arhiveerige või märkige need uueks, soovi korral kommentaariga.
            Triaaž on kõigile ühine ja nõuab ühte rollidest <code>detectionsTriageRoles</code> (vaikimisi arkimeAdmin).
          </dd>
        </dl>
        <p>
          Ka jahid ja perioodilised päringud saavad tekitada tuvastusi, reegliga <code>hunt.&lt;id&gt;</code> või <code>query.&lt;id&gt;</code>.
          Need dateeritakse seansi toimumise ajaga ning jahi või päringu kustutamisel jäävad need alles.
        </p>
        <p>
          Tuvastusega seanssidel on väljad <code>detection.id</code>, <code>detection.rule</code> ja
          <code>detection.severity</code> ning Arkime lehe armatuurlaud Tuvastused kuvab neid graafikutena.
        </p>
        <p>
          Täpp menüüs Tuvastused tähendab, et pärast seda, kui kasutaja selle lehe viimati avas, on uusi tuvastusi, kõrgeima raskusastme värvis.
          Madalaima raskusastme, mis seda näitab, määrab Seadetes valik Tuvastuste täpp, vaikimisi Keskmine.
        </p>
      </template>

      <hr>

      <!-- FEATHERPRINT -->
      <h3 id="featherprint">
        <v-icon icon="mdi-fingerprint" />&nbsp;
        Featherprint
      </h3>
      <p>
        Featherprint on seadmete passiivne sõrmejäljestamine. See koostab iga IP kohta kirje ARP, DHCP, DNS/mDNS, NBNS ja SSDP
        metaandmetest, mida Arkime juba kogub: seadme MAC-aadress (ja varasemad MAC-id), hostinimed, kuulutatud teenused,
        DHCP ja SSDP atribuudid, esmakordse ja viimase nägemise ajad ning klassifikatsioon (printer, chromecast, windows_pc jne).
        Vaataja hoiab kirjed ajakohasena administraatori seadistatud alamvõrkude kohta, salvestab muudatuste ajaloo
        ja tekitab uute või muutunud seadmete kohta <a href="help#detections">tuvastuse</a>.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-format-list-bulleted" /> Jälgitavad IP-d</dt>
        <dd>
          Jälgitavates alamvõrkudes olevad seadmed koos IP, MAC-i, nime, klassifikatsiooni ja viimase nägemise ajaga.
          Filtreeri IP, MAC-i, nime, klassifikatsiooni või DHCP tootja järgi, klõpsa sortimiseks päisel
          ja laienda rida, et näha seadme üksikasju ja muudatuste ajalugu.
          Klõpsa IP-l, MAC-il või nimel, et avada selle <a href="help#valueMenu">väärtuse menüü</a>.
          See loend on tühi, kui ühtegi alamvõrku pole seadistatud.
          Kui seadmeid on üle 10 000, loetletakse ainult 10 000 kõige hiljutisemalt nähtud seadet ja leht annab sellest teada.
        </dd>
        <dt><v-icon icon="mdi-magnify" /> Päring</dt>
        <dd>
          Tuvastab nõudmisel mis tahes IP sõrmejälje sinu valitud ajavahemiku (15 minutit kuni 30 päeva) seansside põhjal.
          IP-sid jagatakse ümber, seega loetakse kõigepealt uusimad seansid ja peatutakse seal, kus IP kuulus viimati teise seadme MAC-ile; see seade kuvatakse kui Varasem seade.
          MAC, mis vastas IP eest koos praegusega, näiteks ARP-võltsingu korral, kuvatakse kui Konfliktne seade ega peata lugemist; ARP ja DHCP MAC-e võrreldakse ainult sama liigiga, sest sild või puhverserveri ARP võib näidata ühte seadet kahe MAC-iga.
          Päringut ei salvestata ja see ei tekita hoiatusi.
          Iga IP <a href="help#valueMenu">väärtuse menüüs</a> on üksus „Featherprint Lookup“, mis selle avab.
        </dd>
        <dt><v-icon icon="mdi-shield-alert-outline" /> Tuvastused</dt>
        <dd>
          Avab Tuvastuste lehe Featherprinti avatud tuvastustega.
          Uus või muutunud seade, näiteks uus IP või MAC, muutunud MAC, nimi või teenus, tekitab tuvastuse
          uusimal seansil, mis muudatust näitab, iga muudatuse liigi jaoks oma reegliga, näiteks <code>featherprint.changeMac</code>.
          Tee nende triaaž seal nagu iga teise tuvastuse puhul; kiip Allikas „Featherprint“ leiab need kõik.
        </dd>
      </dl>
      <p>
        „Värskenda iga“ laadib lehe taimeri alusel uuesti ning kursori hõljutamine ikooni <v-icon icon="mdi-progress-clock" /> kohal näitab, kui kaugele
        taustaskannimine on jõudnud. Jälgitavad IP-d eeldavad, et andmebaas on uuendatud versioonile 89, ja selle tuvastused versioonile 92; Päring töötab ka ilma nendeta.
        Seadistamise kohta vt <a href="help#featherprintadmin">Featherprinti haldus</a>.
      </p>

      <hr>

      <!-- FILES -->
      <h3 id="files">
        <v-icon icon="mdi-file-multiple-outline" />&nbsp;
        Failid
      </h3>
      <p>
        Leht Failid näitab tabelina kirjutatud PCAP-faile.
        Vaikimisi kuvatakse faili number, sõlm, nimi, kas fail on lukustatud, esimene kuupäev ja faili suurus.
        Veerumenüü abil saab lisada veel veerge, näiteks viimane kuupäev, paketid, seansid, kodeering ja tihendamine.
        Faile saab otsida nime järgi.
      </p>

      <hr>

      <!-- STATS -->
      <h3 id="stats">
        <v-icon icon="mdi-chart-line" />&nbsp;
        Statistika
      </h3>
      <p>
        Sinu püügisõlmede ja andmebaasi statistikat sisaldab mitu vahekaarti, mida kirjeldatakse allpool.
        Andmebaasi vahekaardid sõltuvad sellest, millist andmebaasi sinu klaster kasutab.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-chart-areaspline" />&nbsp;
          Püügi graafikud
        </h6>
        <p>
          Vahekaart Püügi graafikud kuvab reaalajas graafikuid selle kohta, mida püügisõlm teeb.
          Suuremad väärtused joonistatakse üksteise peale järjest tumedamate värvidega.
          Hõljuta kursorit graafiku kohal, et näha, mida iga püügisõlm konkreetsel ajahetkel püüab.
        </p>
        <p>
          <strong>Nõuanne:</strong>
          Need graafikud on 1440 pikslit laiad (4 tundi andmeid 10-sekundiliste intervallidega).
          Parimaks vaatamiseks tee brauseriaken vähemalt 1500 piksli laiuseks, muidu kuvatakse horisontaalne kerimisriba (väkk).
        </p>
        <p>
          „Püügi taaskäivitused“ joonistab graafikutele katkendjoone iga kord, kui püügisõlm käivitus; aja nägemiseks hõljuta kursorit selle kohal.
          See on olemas ka vahekaardil Püügi statistika nende graafikute jaoks, mis kuvatakse tabeli rea avamisel.
        </p>
        <h6>
          <v-icon icon="mdi-speedometer" />&nbsp;
          Püügi statistika
        </h6>
        <p>
          Vahekaart Püügi statistika kuvab teavet iga püügisõlme kohta
          kas sõlmekaartide armatuurlauana ( <v-icon icon="mdi-view-dashboard-outline" /> ) või tabelina ( <v-icon icon="mdi-table" /> ).
          Tabelis saad veergude seadistuse rippmenüü abil muuta, milliseid veerge kuvatakse.
        </p>
        <dl class="dl-horizontal">
          <dt>Sõlm</dt>
          <dd>Püügisõlme nimi</dd>
          <dt>Aeg</dt>
          <dd>Püügisõlme teatatud aeg</dd>
          <dt>Seansid</dt>
          <dd>Praegu mälus jälgitavate seansside arv</dd>
          <dt>Vaba ruum</dt>
          <dd>Vaba ruum kõigil seadistatud ketastel kokku</dd>
          <dt>CPU</dt>
          <dd>Protsessori kasutus protsentides, mida Arkime kasutab</dd>
          <dt>Mälu</dt>
          <dd>Mälumaht, mida Arkime kasutab</dd>
          <dt>Pakettide J</dt>
          <dd>Töötlemist ootavate pakettide arv</dd>
          <dt>Ketta J</dt>
          <dd>Kettale kirjutamist ootavate andmeplokkide arv</dd>
          <dt>ES J</dt>
          <dd>Saatmist ootavate andmebaasipäringute arv</dd>
          <dt>Pakette/s</dt>
          <dd>Vastuvõetud rikkumata pakettide arv sekundis, mida proovime lisada pakettide järjekorda (packetQ)</dd>
          <dt>Baite/s</dt>
          <dd>Kõigi vastuvõetud rikkumata pakettide maht sekundis, mida proovime lisada pakettide järjekorda (packetQ)</dd>
          <dt>Seansse/s</dt>
          <dd>Andmebaasi saadetud seansside arv sekundis</dd>
          <dt>Pakettide kadusid/s</dt>
          <dd>Operatsioonisüsteemi või võrgukaardi teatatud hüljatud pakettide arv sekundis (Arkime ei näe neid kunagi)</dd>
          <dt>Bitte/sek</dt>
          <dd>Sama mis Baite/s, kuid bittides sekundis</dd>
          <dt>Kirjutatud baite/s</dt>
          <dd>Kõigi pakettide maht sekundis, mille Arkime kettale kirjutab</dd>
          <dt>Kirjutamata baite/s</dt>
          <dd>Kõigi pakettide maht sekundis, mida Arkime kettale ei kirjuta, kuid mida me töötlesime</dd>
          <dt>Aktiivsed TCP/UDP/ICMP/SCTP/ESP seansid</dt>
          <dd>Iga protokolli seansside arv, mida Arkime praegu jälgib</dd>
          <dt>Kasutatud ruum</dt>
          <dd>Kasutatud ruum kõigil seadistatud ketastel kokku</dd>
          <dt>ES tervise vastus MS</dt>
          <dd>Kui kaua andmebaasi tervisekontroll kestis</dd>
          <dt>Sulgemise J</dt>
          <dd>TCP seansside arv, mis on saanud FIN-i ja mille puhul Arkime ootab, kas seanss tegelikult sulgus</dd>
          <dt>Ootamise J</dt>
          <dd>Seansside arv, mis on kirjutamiseks valmis, kuid ootavad asünkroonse päringu (wise, pluginad) lõppemist</dd>
          <dt>Aktiivsed fragmendid</dt>
          <dd>Pakettide arv, mis ootavad ülejäänud IP-fragmentide saabumist</dd>
          <dt>Fragmente hüljatud/sek</dt>
          <dd>Pakettide arv, mis hüljati fragmentide ülekoormuse või ajalõppude tõttu</dd>
          <dt>Kokku hüljatud/sek</dt>
          <dd>Sisendi hülgamiste ja ülekoormuse mõõdikute summa</dd>
          <dt>ES seansi baite/sek</dt>
          <dd>Andmebaasi saadetud seansidokumentide maht sekundis</dd>
          <dt>Ülekoormuse hülgamised/s</dt>
          <dd>Pakettide arv, mis hüljati, sest nende töötlemiseks polnud ühtegi vaba pakettide järjekorda</dd>
          <dt>Dup hülgamised/s</dt>
          <dd>Hüljatud duplikaatpakettide arv sekundis</dd>
          <dt>ES hülgamised/s</dt>
          <dd>Järjekorra ületäitumise tõttu hüljatud andmebaasipäringute arv sekundis</dd>
          <dt>ES seansi suurus/sek</dt>
          <dd>Andmebaasi saadetud seansidokumentide keskmine suurus</dd>
          <dt>Säilitamine</dt>
          <dd>Kui kaugele minevikku sõlme vanim PCAP ulatub</dd>
          <dt>Algusaeg / Töötamise aeg</dt>
          <dd>Millal püügiprotsess käivitus ja kui kaua see on töötanud</dd>
          <dt>Arkime versioon</dt>
          <dd>Arkime versioon, mida püügisõlm kasutab</dd>
        </dl>
        <p>
          <em>
            <strong>Nõuanne:</strong>
            Klõpsa nuppu <v-icon icon="mdi-plus" />, et kuvada tabeli teabe kohta graafikuid.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-server" />&nbsp;
          ES Sõlmed
        </h6>
        <p>
          Vahekaart ES Sõlmed kuvab teavet iga OpenSearchi/Elasticsearchi sõlme kohta armatuurlaua või tabelina.
          Tabelis saad veergude seadistuse rippmenüü abil muuta, milliseid veerge kuvatakse.
          <code>dbAdmin</code> saab reamenüü abil sõlme või selle IP kildude jaotamisest välja arvata või sinna tagasi lisada.
        </p>
        <dl class="dl-horizontal">
          <dt>Nimi</dt>
          <dd>ES-i sõlme nimi</dd>
          <dt>Dokumendid</dt>
          <dd>Selle sõlme vastu võetud dokumentide koguarv</dd>
          <dt>Kasutatud ketas</dt>
          <dd>OpenSearchi/Elasticsearchi andmehoidla kasutatud kettaruum</dd>
          <dt>Vaba ketas</dt>
          <dd>OpenSearchi/Elasticsearchi andmehoidla vaba kettaruum</dd>
          <dt>Huni suurus</dt>
          <dd>Kasutatud JVM-i kuhjamälu baitides</dd>
          <dt>OS koormus</dt>
          <dd>Süsteemi praegu arvutatud keskmine koormus</dd>
          <dt>CPU</dt>
          <dd>Protsessori kasutus protsentides</dd>
          <dt>Lugemine/s</dt>
          <dd>Kõigilt OpenSearchi/Elasticsearchi kasutatavatelt seadmetelt loetud baitide arv sekundis</dd>
          <dt>Kirjutamine/s</dt>
          <dd>Kõigile OpenSearchi/Elasticsearchi kasutatavatele seadmetele kirjutatud baitide arv sekundis</dd>
          <dt>Otsing/s</dt>
          <dd>Praegused päringu faasi toimingud sekundis</dd>
          <dt>Kerimised/s</dt>
          <dd>Kerimistoimingud sekundis</dd>
          <dt>IP</dt>
          <dd>Sõlme IP</dd>
          <dt>IP välistatud</dt>
          <dd>Kas sõlm on praegu IP järgi välistatud</dd>
          <dt>Sõlm välistatud</dt>
          <dd>Kas sõlm on praegu sõlme nime järgi välistatud</dd>
          <dt>Mitte-huni suurus</dt>
          <dd>Kasutatav mälu, mis ei asu kuhjas</dd>
          <dt>Otsingu aeg</dt>
          <dd>Otsimisele kulunud aeg</dd>
          <dt>Kirjutamise ülesanded</dt>
          <dd>Lõpetatud ja tagasi lükatud kirjutamisülesanded ning kirjutamisjärjekorra piirang</dd>
          <dt>Kuum/Soe &amp; Tsoon</dt>
          <dd>Sõlme kuum/soe ja tsooni atribuudid</dd>
          <dt>Kilde &amp; Segmendid</dt>
          <dd>Sõlmes olevate kildude ja segmentide arv</dd>
          <dt>Töötamise aeg &amp; Versioon</dt>
          <dd>Kui kaua sõlm on töötanud ja selle versioon</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-database" />&nbsp;
          ES Indeksid
        </h6>
        <p>
          Vahekaart ES Indeksid kuvab tabeli, mis sisaldab teavet iga OpenSearchi/Elasticsearchi indeksi kohta.
          Kuvatavate väljade muutmiseks kasuta veergude seadistuse rippmenüüd.
          <code>dbAdmin</code> saab reamenüü abil indeksi kustutada (andmete eemaldamise õigusega), optimeerida, sulgeda või avada ning kahandada.
        </p>
        <dl class="dl-horizontal">
          <dt>Nimi</dt>
          <dd>Indeksi nimi</dd>
          <dt>Dokumendid</dt>
          <dd>Indeksis olevate dokumentide arv</dd>
          <dt>Ketta suurus</dt>
          <dd>Selle indeksi OpenSearchi/Elasticsearchi andmehoidla suurus</dd>
          <dt>Kilde</dt>
          <dd>Selle indeksi jaoks loodud kildude arv</dd>
          <dt>Segmendid</dt>
          <dd>Selle indeksi segmentide arv</dd>
          <dt>Koopiad</dt>
          <dd>Selle indeksi primaarkillu koopiate arv</dd>
          <dt>Mälu</dt>
          <dd>Kui palju mälu selle indeksi jaoks kasutatakse</dd>
          <dt>Tervis</dt>
          <dd>Indeksi tervis (roheline, kollane või punane)</dd>
          <dt>Olek</dt>
          <dd>Kas indeks on avatud või suletud</dd>
          <dt>Loomise kuupäev</dt>
          <dd>Millal indeks loodi</dd>
          <dt>Praegused päringu faasi toimingud</dt>
          <dd>Indeksi primaarkildudel praegu töötavad otsingud</dd>
          <dt>UUID</dt>
          <dd>Indeksi sisemine UUID</dd>
          <dt>Kuum/Soe</dt>
          <dd>Kas indeks asub kuumadel või soojadel sõlmedel</dd>
          <dt>Kilde/Sõlm</dt>
          <dd>Indeksi kildude maksimaalne lubatud arv ühes sõlmes</dd>
          <dt>ES versioon</dt>
          <dd>Versioon, millega indeks loodi</dd>
          <dt>Ketas dokumendi kohta</dt>
          <dd>Keskmine kettakasutus dokumendi kohta</dd>
          <dt>Koodek</dt>
          <dd>Indeksi tihenduskoodek</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-format-list-checks" />&nbsp;
          ES Ülesanded
        </h6>
        <p>
          Vahekaart ES Ülesanded kuvab tabeli, mis sisaldab teavet iga OpenSearchi/Elasticsearchi ülesande kohta.
          Kuvatavate väljade muutmiseks kasuta veergude seadistuse rippmenüüd.
        </p>
        <p>
          Kui seansse hoitakse OpenSearchis/Elasticsearchis, saab vahekaart näidata ka viimast 100 või 25 aeglaseimat seansiotsingut, mille see vaatur on pärast käivitumist lõpetanud.
          Kestus näitab, kui kaua vaatur ootas, ja ES aeg seda, kui kaua otsing OpenSearchi/Elasticsearchi andmetel kestis.
          Suure otsingu järgmiste lehtede toomine on loendis ainult siis, kui see on üks aeglaseimatest või ebaõnnestub.
          Ainult <code>dbAdmin</code> näeb otsingute teksti ja vigu.
          Vaaturi taustal tehtavatel otsingutel on kasutajaks sulgudes nimi, näiteks <code>(hunt:userid)</code>, <code>(cron:userid)</code> perioodilise päringu puhul või <code>(featherprint)</code>.
        </p>
        <dl class="dl-horizontal">
          <dt>Tegevus</dt>
          <dd>Tegevus, mida ülesanne sooritab</dd>
          <dt>Kirjeldus</dt>
          <dd>Lisateave sooritatava tegevuse kohta</dd>
          <dt>Algusaeg</dt>
          <dd>Aeg, millal ülesanne algatati (lõppemisel eemaldatakse ülesanne sellest loendist)</dd>
          <dt>Töötamise aeg</dt>
          <dd>Aeg, mis ülesandele on kulunud</dd>
          <dt>Lapsed</dt>
          <dd>Selle ülesandega seotud alamülesannete arv</dd>
          <dt>Kasutaja</dt>
          <dd>Arkime kasutaja, kes ülesande käivitas</dd>
          <dt>Tühistatav</dt>
          <dd>Kas ülesannet saab peatada</dd>
          <dt>ID</dt>
          <dd>Ülesande ID</dd>
          <dt>Tüüp</dt>
          <dd>Ülesande tüüp</dd>
        </dl>
        <p>
          <em>
            <strong>Nõuanne:</strong>
            <code>dbAdmin</code> saab ülesande tühistada, klõpsates nuppu
            <v-icon icon="mdi-delete" />, või kõik tühistatavad ülesanded valikuga „Tühista kõik ülesanded“.
            See on kasulik, kui käivitad päringu, mis kestab kavandatust kauem.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-sitemap" />&nbsp;
          ES Kilde
        </h6>
        <p>
          Vahekaart ES Kilde kuvab maatriksi, mis sisaldab ES-i indekseid ja sõlmi.
          Iga lahter näitab kildude arvu, mis sellel indeksil selles konkreetses sõlmes on.
          <span class="arkime-badge arkime-badge--grey">Hall</span> tähendab, et tegemist on koopiakilluga, ja
          <span
            class="arkime-badge"
            :style="{backgroundColor: 'rgb(var(--v-theme-primary))', color: 'rgb(var(--v-theme-button-fg))'}">muu värv</span> tähendab, et tegemist on primaarkilluga.
          Lisateabe saamiseks hõljuta kursorit lahtri kohal.
          <code>dbAdmin</code> saab lasta selgitada, miks kild pole jaotatud, või kustutada määramata killud.
        </p>
        <h6>
          <v-icon icon="mdi-lifebuoy" />&nbsp;
          ES Taaste
        </h6>
        <p>
          Vahekaart ES Taaste kuvab tabeli, mis sisaldab teavet iga OpenSearchi/Elasticsearchi indeksi
          taaste kohta.  Vaikimisi näitab see teavet ainult indeksite kohta, mis alles ootavad taastamist.
          See on OpenSearchi/Elasticsearchi API <code>/_cat/recovery</code> lihtne vaade.
        </p>
        <dl class="dl-horizontal">
          <dt>Indeks</dt>
          <dd>Indeksi nimi</dd>
          <dt>Kild</dt>
          <dd>Killu number</dd>
          <dt>Aeg</dt>
          <dd>Taaste aeg</dd>
          <dt>Tüüp</dt>
          <dd>Taaste tüüp</dd>
          <dt>Faas</dt>
          <dd>Taaste faas</dd>
          <dt>Allika host</dt>
          <dd>Allikahost</dd>
          <dt>Allika sõlm</dt>
          <dd>Allikasõlme nimi</dd>
          <dt>Sihtkoha host</dt>
          <dd>Sihthost</dd>
          <dt>Sihtkoha sõlm</dt>
          <dd>Sihtsõlme nimi</dd>
          <dt>Failid</dt>
          <dd>Taastatavate failide arv</dd>
          <dt>Taastatud failid</dt>
          <dd>Taastatud failid</dd>
          <dt>Failid %</dt>
          <dd>Taastatud failide protsent</dd>
          <dt>Failide kokku</dt>
          <dd>Failide koguarv</dd>
          <dt>Baiti</dt>
          <dd>Taastatavate baitide arv</dd>
          <dt>Taastatud baiti</dt>
          <dd>Taastatud baidid</dd>
          <dt>Baiti %</dt>
          <dd>Taastatud baitide protsent</dd>
          <dt>Baite kokku</dt>
          <dd>Baitide koguarv</dd>
          <dt>Translog</dt>
          <dd>Taastatavate translogi toimingute arv</dd>
          <dt>Translog taastatud</dt>
          <dd>Taastatud translogi toimingud</dd>
          <dt>Translog %</dt>
          <dd>Taastatud translogi toimingute protsent</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-database" />&nbsp;
          Arkstore, ClickHouse, PostgreSQL &amp; SQLite
        </h6>
        <p>
          Kui seansse hoitakse arkstore'is, näitab vahekaart „AS statistika“ selle suurust kettal, vaaturi mälu ja otsinguid ning
          seda, kui täis iga vahemälu on ja kui sageli vastus sealt leitakse. Igal vaaturil on oma mälu, otsingud ja vahemälud.
          Vahekaart „AS indeksid“ näitab iga indeksi seansse, suurust ja ajavahemikku ning vahekaart „AS päringud“ töötavaid ja järjekorras olevaid otsinguid.
          <code>dbAdmin</code> saab otsingu katkestada ja indeksi kustutada (andmete eemaldamise õigusega).
        </p>
        <p>
          Kui seansse hoitakse ClickHouse'is, näitavad vahekaardid „CH päringud“ ja „CH partitsioonid“ töötavaid päringuid ning
          iga partitsiooni suurust, ridu ja mälu. Kui klastri või kasutajate andmebaas on PostgreSQL, näitavad vahekaardid „PG päringud“ ja „PG tabelid“
          sama selle päringute ja tabelite kohta.
          <code>dbAdmin</code> saab päringu katkestada, partitsiooni optimeerida või kustutada (andmete eemaldamise õigusega) ning tabelit vaakumida.
        </p>
        <p>
          Vahekaardid „AS päringud“ ja „CH päringud“ saavad näidata töötavaid päringuid või viimast 100 või 25 aeglaseimat päringut, mille see vaatur on pärast käivitumist lõpetanud.
          Ainult <code>dbAdmin</code> näeb päringute teksti ja vigu.
          Vaaturi taustal tehtavatel otsingutel on kasutajaks sulgudes nimi, näiteks <code>(hunt:userid)</code>, <code>(cron:userid)</code> perioodilise päringu puhul või <code>(featherprint)</code>.
        </p>
        <p>
          Kui klastri või kasutajate andmebaas on SQLite, näitab vahekaart „SQLite“ iga faili suurust, selle ketta vaba ruumi ning
          iga tabeli ridu ja suurust. Tabeleid loendatakse kõige rohkem kord minutis, suure andmebaasi puhul harvemini.
        </p>
      </div>

      <hr>

      <!-- HISTORY -->
      <h3 id="history">
        <v-icon icon="mdi-history" />&nbsp;
        Ajalugu
      </h3>
      <p>
        Leht Ajalugu võimaldab vaadata Arkime's tehtud tegevusi ja päringuid.
        Seda saab kasutada nii kasutaja ajaloona kui ka administraatori
        auditeerimisvahendina. Tavakasutaja näeb ainult enda tegevusi. Administraator
        näeb kõigi kasutajate tegevusi.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-magnify" /> Otsi</dt>
        <dd>
          Lihttekst, milles pole <code>==</code>, <code>!=</code>, <code>&lt;</code> ega <code>&gt;</code>,
          leiab ajalookirjed, mille avaldis, kasutaja, API või vaade seda sisaldab.
          Kõik muu on ajaloo väljade avaldis, näiteks
          <code>api == /api/sessions &amp;&amp; query.time &gt; 1000</code> või <code>records.filtered == 0</code>.
          Väljad on <code>user</code>, <code>api</code>, <code>method</code>, <code>page</code>,
          <code>expression</code>, <code>view</code>, <code>view.expression</code>, <code>query</code>,
          <code>range</code> (sekundites), <code>query.time</code> (millisekundites), <code>records.returned</code>,
          <code>records.filtered</code> ja <code>records.total</code>; administraatorid saavad otsida ka välja <code>forced.expression</code> järgi.
          Ühenda neid operaatoritega <code>&amp;&amp;</code>, <code>||</code>, <code>!</code> ja sulgudega ning võrdle
          metamärkide <code>*</code> ja <code>?</code>, loendite nagu <code>[GET,POST]</code>, <code>/regex/</code> ja <code>EXISTS!</code> abil;
          avaldise, vaate ja päringu väljadel ei arvesta <code>*text*</code> suur- ja väiketähti.
          Väljad ja väärtused täienevad kirjutamise ajal automaatselt ning <v-icon icon="mdi-arrow-expand" /> avab suurema redaktori.
        </dd>
        <dt><v-icon icon="mdi-clock-outline" /> Ajavahemik</dt>
        <dd>Filtreeri ajalugu ajavahemiku järgi, kasutades otsinguriba all olevaid ajajuhtelemente.</dd>
        <dt><v-icon icon="mdi-account-circle" /> Kogu / Minu</dt>
        <dd>Administraatorid saavad valida, kas näha kõigi ajalugu või ainult enda oma. Otsing, milles on <code>user ==</code> või <code>user !=</code>, valib kasutajad ise, seega on nupp sel ajal välja lülitatud.</dd>
        <dt><v-icon icon="mdi-sort" /> Sortimine</dt>
        <dd>Sordi ajalugu, klõpsates mis tahes veerupäisel.</dd>
        <dt><v-icon icon="mdi-plus" /> Laienda</dt>
        <dd>Kuvab ajalookirje kohta rohkem teavet.</dd>
        <dt><v-icon icon="mdi-folder-open" /> Ava</dt>
        <dd>
          „Läheb“ ajalookirje juurde, avades lehe, millelt tegevus/päring tehti.
          See on saadaval ainult rakenduse lehelt tehtud peamiste GET-päringute puhul.
        </dd>
        <dt><v-icon icon="mdi-trash-can-outline" /> Kustuta</dt>
        <dd>Andmete eemaldamise õigusega administraatorid saavad ajalookirjeid kustutada.</dd>
      </dl>

      <hr>

      <!-- UPLOAD -->
      <h3 id="upload">
        <v-icon icon="mdi-tray-arrow-up" />&nbsp;
        Laadi üles
      </h3>
      <p>
        Leht Laadi üles laadib üles PCAP-faili, mida Arkime töötleb; selle seanssidele saab lisada valikulised komaga eraldatud sildid.
        See kuvatakse ainult siis, kui administraator on seadistanud <code>uploadCommand</code> ja sul on üks rollidest
        <code>uploadRoles</code> (vaikimisi arkimeUser).
      </p>

      <hr>

      <!-- SETTINGS -->
      <h3 id="settings">
        <v-icon icon="mdi-cog" />&nbsp;
        Seaded
      </h3>
      <p>
        Leht Seaded võimaldab hallata üldisi kasutajapõhiseid seadeid ja on jagatud eri vahekaartideks.
        Administraator saab muuta mis tahes kasutaja seadeid.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-cog" />&nbsp;
          Üldine
        </h6>
        <div>
          Siin saab kasutaja:
          <ul>
            <li>Hallata oma ajavööndi formaati (kohalik, kohalik koos ajavööndiga või UTC) ja seda, kas kuvada millisekundeid</li>
            <li>Määrata oma avalehe (Arkime, Seansid või Tuvastused)</li>
            <li>Määrata madalaim raskusaste, mis näitab menüüs Tuvastused täppi (Kõrge, Keskmine, Madal, Info või Väljas)</li>
            <li>Määrata, milline seansi detailide vahekaart avaneb esimesena (Detailid, Paketid, Shark või viimati kasutatud)</li>
            <li>Määrata oma vaikimisi seansi detailide pakettide formaadi</li>
            <li>Määrata oma vaikimisi tagastatavate pakettide arvu</li>
            <li>Määrata, kas paketi infot (ajatempleid) vaikimisi näidatakse või peidetakse</li>
            <li>Hallata seda, kas lehe Seansid laadimisel esitatakse päring</li>
            <li>Määrata oma vaikimisi seansside tabeli sortimise</li>
            <li>Määrata oma vaikimisi SPI Graafiku välja</li>
            <li>Määrata oma vaikimisi ühenduste allika- ja sihtkohavälja, mida kasutavad SPI Graafiku ühenduste graafikud</li>
            <li>Valida kuni 4 ajajoone andmete filtrit ehk mõõdikut, mida pakuvad ajajoone graafikud ja SPI Graafik</li>
            <li>Peita sildid seanssidest</li>
          </ul>
        </div>
        <h6>
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Arkime töölauad
        </h6>
        <p>
          Siin saab kasutaja enda loodud või temaga jagatud <a href="help#arkime">töölaudu</a>
          ümber nimetada, jagada, nende vidinaid ümber järjestada, vaikimisi töölauaks määrata ja kustutada.
          Vidinaid endid muudetakse lehel Arkime.
        </p>
        <h6>
          <v-icon icon="mdi-view-column" />&nbsp;
          Veeru, Info välja &amp; SPI vaate paigutused
        </h6>
        <p>
          Siin saab kasutaja muuta, jagada ja kustutada oma salvestatud seansside tabeli veerupaigutusi, Info veeru väljapaigutusi
          ja SPI Vaate väljapaigutusi, sealhulgas väljade järjestust (ja veerupaigutuste puhul sortimist).
        </p>
        <h6>
          <v-icon icon="mdi-chart-bar" />&nbsp;
          SPI graafikud
        </h6>
        <p>
          Siin saab kasutaja avada, muuta, jagada ja kustutada <a href="help#savedGraphs">lehel SPI Graafik salvestatud graafikuid</a>.
        </p>
        <h6>
          <v-icon icon="mdi-brush" />&nbsp;
          Teemad
        </h6>
        <p>
          Siin saab kasutaja valida mitme eelmääratud kasutajaliidese teema hulgast ning valida logo.
          Teema salvestatakse sinu kontole ja kehtib kõigis Arkime rakendustes.
          Kui kasutaja tunneb end seiklushimulisena ja võib-olla veidi ohtlikuna, võib ta luua oma kohandatud teema ja seda jagada.
          <br>
          <em>
            <strong>Märkus:</strong>
            Ole selle funktsiooniga ettevaatlik, kasutajaliidese on lihtne täiesti kasutuskõlbmatuks muuta.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-lock" />&nbsp;
          Parool
        </h6>
        <p>
          Siin saab kasutaja oma parooli muuta.
        </p>
        <h6>
          <v-icon icon="mdi-two-factor-authentication" />&nbsp;
          Kaheastmeline autentimine
        </h6>
        <p>
          Siin saab administraator oma kontol kaheastmelise autentimise sisse lülitada, skannides QR-koodi
          autentimisrakendusega, või selle koodi abil välja lülitada.
        </p>
        <h6>
          <v-icon icon="mdi-eye" />&nbsp;
          Vaated
        </h6>
        <p>
          Siin saab kasutaja hallata salvestatud vaateid: neid uuendada, kustutada, kopeerida, jagada või teisele kasutajale üle anda.
          Selles jaotises saab kasutaja ka uue vaate luua.
          Lisateavet leiad jaotisest <a
            href="help#views"
            class="no-decoration">Vaated</a>.
        </p>
        <h6>
          <v-icon icon="mdi-format-list-bulleted" />&nbsp;
          Otseteed
        </h6>
        <p>
          Siin saab kasutaja otseteid luua, uuendada ja kustutada.
          Otseteed on IP-de, stringide või arvude loendid, mida saab kasutada otsingupäringutes.
          Näiteks loo IP-de loend ja kasuta seda päringu
          avaldises <code>ip.src == $MY_IPS</code>. Kasutajad saavad jagada
          otseteid kindlate kasutajatega, loetledes iga kasutaja userId.
          Mitme kasutajaga korraga saab otseteid jagada
          rollide kaudu. Näiteks rolliga "arkimeUser" jagamine jagab
          otseteed iga kasutajaga, kellel on juurdepääs Arkime'le.
          <br>
          <strong>Nõuanne:</strong> kasuta märki <code>$</code>, et otsingu avaldistes
          otseteid automaatselt lõpetada.
          <br>
          <strong>Märkus:</strong> kui sinu klastrid on seadistatud seadetega usersElasticsearch
          ja cronQueries, sünkroonitakse otseteed klastrite vahel ja need on
          kasutatavad kõigis klastrites, millel on juurdepääs usersElasticsearchile.
          <a
            href="https://arkime.com/settings#userselasticsearch"
            class="no-decoration">
            Lisateavet leiad seadete lehelt.
          </a>
          Otseteede sünkroonimine kõigisse klastritesse võib võtta kuni ühe minuti.
        </p>
        <h6>
          <v-icon icon="mdi-bell" />&nbsp;
          Teavitajad
        </h6>
        <p>
          Siin saab <strong>administraatorist</strong> kasutaja teavitajaid luua, uuendada, testida, jagada ja kustutada.
          Saadaolevad teavitajad on Slack, Microsoft Teams, e-post, Twilio, Pushover, Syslog ja SNMP.
          Teavitajate abil saab kasutajaid teavitada, et perioodilised päringud on leidnud vastavaid seansse või et jahtidel on vasteid.
          Teavitajad annavad märku iga <strong>10</strong> minuti järel, kui on <strong>uusi</strong> vasteid.
        </p>
      </div>

      <hr>

      <!-- ADMIN -->
      <h3 id="admin">
        <v-icon icon="mdi-shield-crown-outline" />&nbsp;
        Haldus
      </h3>
      <p>
        Navigeerimisribal asuva menüü Süsteem jaotis Haldus sisaldab halduslehti.
        Iga leht on loetletud ainult neile kasutajatele, kes saavad seda kasutada, ja jaotis on peidetud, kui sa ei saa neist ühtegi kasutada.
      </p>
      <div>
        <h6 id="users">
          <v-icon icon="mdi-account-multiple" />&nbsp;
          Kasutajad
        </h6>
        <p>
          Lehel Kasutajad saab <code>usersAdmin</code> lisada, muuta ja kustutada nii kasutajaid kui ka rolle kogu Arkime ökosüsteemi jaoks.
          Arkime'l on sisseehitatud rollid, mis määravad, kuidas eri alamsüsteemidele juurde pääsetakse.
          Lisaks saad luua kasutaja määratud rolle, mida kasutatakse eri üksuste jagamiseks.
          Rollide puhul toetatakse lihtsat pärimist: kui lood rolli 'team' ja määrad sellele rolli cont3xtUser,
          on igal kasutajal, kellele on määratud uus roll 'team', ühtlasi ka roll 'cont3xtUser'.
          Kasutaja määratud rollile saab nimetada rolli määrajad, kes saavad lehel Rollid kasutajaid sellesse rolli lisada ja sealt eemaldada.
        </p>

        <p>Süsteemirollid:</p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>superAdmin</dt>
          <dd>Omab kõiki süsteemirolle. Seda saab määrata ainult teine superAdmin. Ainult superAdmin-rolliga kasutajad saavad teistele kasutajatele Admin-rolle määrata.</dd>
          <dt>usersAdmin</dt>
          <dd>Saab lehel Kasutajad kasutajaid lisada/muuta/kustutada, välja arvatud superAdmin-kasutajaid. usersAdmin-rolliga kasutajad saavad Admin-rolle ära võtta, kuid mitte teistele kasutajatele määrata.</dd>
          <dt>arkimeAdmin</dt>
          <dd>Saab Arkime't seadistada ja vaadata teiste Arkime kasutajate andmeid; talle määratakse automaatselt roll arkimeUser.</dd>
          <dt>arkimeUser</dt>
          <dd>Saab kasutada Arkime vaataja rakendust</dd>
          <dt>cont3xtAdmin</dt>
          <dd>Saab Cont3xt'i seadistada ja vaadata teiste Cont3xt'i kasutajate andmeid; talle määratakse automaatselt roll cont3xtUser.</dd>
          <dt>cont3xtUser</dt>
          <dd>Saab kasutada Cont3xt'i rakendust</dd>
          <dt>parliamentAdmin</dt>
          <dd>Saab Parliamenti seadistada; talle määratakse automaatselt roll parliamentUser.</dd>
          <dt>parliamentUser</dt>
          <dd>Saab Parliamenti probleeme ja teavitusi lõpetada. Erinevalt teistest rollidest ei nõua Parliament armatuurlauana kasutamiseks rolli määramist</dd>
          <dt>wiseAdmin</dt>
          <dd>Saab WISE'i seadistada; talle määratakse automaatselt roll wiseUser.</dd>
          <dt>wiseUser</dt>
          <dd>Saab kasutada WISE'i kasutajaliidest päringute tegemiseks ja statistika vaatamiseks</dd>
          <dt>dbAdmin</dt>
          <dd>Saab kasutada halduslehte Andmebaas ning ES-i indeksi-, killu- ja ülesandetoiminguid. Kasuta seda koos rolliga arkimeUser, mida vaataja nõuab, et kedagi üldse sisse lasta.</dd>
          <dt>mcpUser</dt>
          <dd>Saab kasutada MCP (Model Context Protocol) lõpp-punkti, koos rakenduse enda kasutajarolliga.</dd>
        </dl>

        <p>
          Iga kasutaja lisamisel tuleb sul määrata ja mõnikord muuta vaikeõigusi.
          Rolli puhul võib iga õigus olla päritud, sees või väljas.
        </p>

        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Lubatud</dt>
          <dd>Kas seda kasutajat/rolli saab tegelikult kasutada</dd>
          <dt>Veebiliides</dt>
          <dd>Kas see kasutaja saab kasutada veebiliidest või ainult API-kutseid</dd>
          <dt>Veebi autentimise päis</dt>
          <dd>Kas seda kasutajat saab autentida veebi autentimise päise seade abil või ainult digest-autentimisega</dd>
          <dt>Keela Arkime e-posti otsing</dt>
          <dd>Kas kasutaja peaks saama kasutada otsingukriteeriume email.*; seansi avamisel näeb ta e-posti välju endiselt, kuid ei saa nende järgi otsida.</dd>
          <dt>Keela Arkime andmete eemaldamine</dt>
          <dd>Kas kasutaja peaks saama andmeid, näiteks silte, eemaldada</dd>
          <dt>Keela Arkime jaht</dt>
          <dd>Kas kasutaja peaks saama luua uusi Arkime jahte</dd>
          <dt>Peida Arkime statistika leht</dt>
          <dd>Kas kasutaja peaks saama vaadata Arkime statistika vahekaarte</dd>
          <dt>Peida Arkime failide leht</dt>
          <dd>Kas kasutaja peaks saama vaadata Arkime lehte Failid</dd>
          <dt>Peida Arkime tuvastused</dt>
          <dd>Kas kasutaja peaks saama vaadata lehte Tuvastused. Tuvastusi ei filtreerita sunnitud avaldise järgi</dd>
          <dt>Peida Featherprint</dt>
          <dd>Kas kasutaja peaks saama vaadata lehte Featherprint. Featherprinti seadmeid ja hoiatusi ei filtreerita sunnitud avaldise järgi</dd>
          <dt>Peida Arkime PCAP</dt>
          <dd>Kas kasutaja peaks seansi avamisel nägema PCAP-i jaotist</dd>
          <dt>Keela Arkime PCAP allalaadimine</dt>
          <dd>Kas kasutaja peaks saama PCAP-faile alla laadida</dd>
          <dt>Sunnitud avaldis</dt>
          <dd>Arkime otsingu avaldis, mis lisatakse vaikselt kõigile päringutele. Kasulik selleks, et piirata, millistele seanssidele juurde pääseb (nt millised sõlmed või IP-d).</dd>
          <dt>Päringu aja piirang</dt>
          <dd>Piirab päringu maksimaalset ajaakent</dd>
        </dl>
        <p>
          <code>usersAdmin</code> saab ka vaadata kasutaja ajalugu, laadida kasutajad alla CSV-failina ja (koos rolliga <code>arkimeAdmin</code>)
          muuta kasutaja seadeid.
          Rollita kasutajate leidmiseks otsi <code>!role</code>.
        </p>

        <h6 id="roles">
          <v-icon icon="mdi-account-key" />&nbsp;
          Rollid
        </h6>
        <p>
          Leht Rollid loetleb kasutaja määratud rollid, mille rolli määraja sa oled,
          ning võimaldab sul neisse kasutajaid lisada ja neist kasutajaid eemaldada.
        </p>

        <h6 id="banner">
          <v-icon icon="mdi-bullhorn" />&nbsp;
          Bänner
        </h6>
        <p>
          <code>arkimeAdmin</code> saab kuvada vaataja ülaservas bänneri: teabe-, hoiatus- või kriitilise teate
          valikulise marquee-, vilkumis- või vikerkaareefektiga ja valikulise ajaga, millal seda enam ei kuvata.
          „Sünkrooni kõigi rakendustega“ ( <v-icon icon="mdi-sync" /> ) kopeerib bänneri Cont3xt'i, Parliamenti ja WISE'i.
          Kasutajad saavad bänneri sulgeda ning see ilmub uuesti, kui seda muudetakse.
        </p>

        <h6 id="esadmin">
          <v-icon icon="mdi-database-cog" />&nbsp;
          Andmebaas
        </h6>
        <p>
          <code>dbAdmin</code> saab siin muuta OpenSearchi/Elasticsearchi klastri seadeid, näiteks ketta veemärke, kildude jaotamist,
          taaste ja tasakaalustamise piiranguid ning uute seansiindeksite kildude ja koopiate arvu,
          ning saab korrata ebaõnnestunud kilde, tühjendada (flush), puhastada vahemälu või eemaldada klastrilt üleujutuse (unflood).
          Kuvatakse ainult siis, kui klaster kasutab OpenSearchi/Elasticsearchi.
          <strong>Ole ettevaatlik</strong>, need seaded muudavad kogu klastrit.
        </p>

        <h6 id="featherprintadmin">
          <v-icon icon="mdi-fingerprint" />&nbsp;
          Featherprint
        </h6>
        <p>
          <code>arkimeAdmin</code> näeb siin <a href="help#featherprint">Featherprinti</a> seadeid, vaikeväärtusi ja jälgitavaid alamvõrke
          ning saab klõpsata „Skanni kohe“, et käivitada taustaskannimine kohe, selle asemel et oodata järgmist.
          Leht on kirjutuskaitstud: seaded pärinevad seadistusfaili <code>featherprint*</code> seadetest ning
          jaotistest <code>[featherprint-defaults]</code> ja <code>[featherprint-subnet]</code>,
          mis loetlevad jälgitavad alamvõrgud ja selle, millised muudatused tekitavad hoiatusi.
          Skannimine töötab ainult vaatajas, mis käitab perioodilisi päringuid (<code>cronQueries</code>).
          Selle hoiatused on tuvastused ja <code>detectionsTriageRoles</code> määrab, kes saab nende triaaži teha.
        </p>

        <h6 id="viewconfig">
          <v-icon icon="mdi-cog-outline" />&nbsp;
          Vaata seadistust
        </h6>
        <p>
          Näitab seadistust, millega vaataja tegelikult töötab, sealhulgas käsurea <code>-o</code> ülekirjutusi ja seadeid,
          mis pärinevad keskkonnast; saladused on peidetud.
          Filtreeri võtme või väärtuse järgi ja võrdle teise sõlmega, et näha ainult erinevusi.
          Selle, kes seda näha saab, määrab <code>viewConfigMode</code>: superAdmin (vaikimisi), appAdmin (arkimeAdmin) või off.
          Kui kasutad kaheastmelist autentimist, küsitakse sinult koodi.
        </p>
      </div>

      <hr>

      <!-- HOT KEYS -->
      <h3 id="hotkeys">
        <v-icon icon="mdi-keyboard-outline" />&nbsp;
        Kiirklahvid
      </h3>
      <p>
        Hoia all klahvi <code>shift</code> ja vajuta klahvi. Kiirklahvid ei tööta, kui tipid sisestusväljale.
        Kui <code>shift</code> on all, näitavad öökulli, otsingu ja aja ikoonid oma klahve.
      </p>
      <p>
        <code>'shift + Q'</code> - viib fookuse päringuribale (või filtrikasti lehtedel Featherprint, Failid, Ajalugu ja Statistika)
        <br>
        <code>'shift + T'</code> - avab ajavahemiku valija
        <br>
        <code>'shift + A'</code> - hüppab lehele Arkime
        <br>
        <code>'shift + S'</code> - hüppab lehele Seansid
        <br>
        <code>'shift + V'</code> - hüppab lehele SPI Vaade
        <br>
        <code>'shift + G'</code> - hüppab lehele SPI Graafik
        <br>
        <code>'shift + C'</code> - hüppab SPI Graafiku graafikule Ühendused
        <br>
        <code>'shift + U'</code> - hüppab lehele Jaht
        <br>
        <code>'shift + I'</code> - hüppab lehele Statistika
        <br>
        <code>'shift + H'</code> - hüppab sellele abilehele
        <br>
        <code>'shift + enter'</code> - käivitab otsingu/värskenduse
        <br>
        <code>'esc'</code> - eemaldab fookuse mis tahes sisestusväljalt, sulgeb hüpikaknad ja sulgeb klaviatuuri otseteede abi dialoogi
        <br>
        <code>'?'</code> - kuvab klaviatuuri otseteede abi dialoogi
      </p>

      <hr>

      <!-- FIELDS -->
      <HelpFields :text="fieldsText">
        <v-icon icon="mdi-format-list-bulleted" />&nbsp;
        Väljad
      </HelpFields>
    </div> <!-- End of page content -->
  </div> <!-- /help content -->
</template>

<script>
import helpPage from './helpPage.js';

export default {
  name: 'HelpEt',
  mixins: [helpPage],
  data () {
    return {
      // the side nav's text: one for every id in HelpNav.vue
      navTitles: {
        about: 'Teave',
        links: 'Lingid',
        credits: 'Tänuavaldused',
        navigation: 'Navigeerimine',
        search: 'Otsinguriba',
        searchControls: 'Juhtelemendid',
        basic: 'Lihtne päring',
        timebounding: 'Ajavahemik',
        stringSearch: 'String',
        ipSearch: 'IP',
        numericSearch: 'Arv',
        dateSearch: 'Kuupäev',
        fieldExistsSearch: 'Välja olemasolu',
        shortcutSearch: 'Otseteed',
        examples: 'Näited',
        arkime: 'Arkime',
        dashboards: 'Töölauad',
        widgets: 'Vidinad',
        dashboardVariables: 'Filtri juhtelemendid',
        sessions: 'Seansid',
        views: 'Vaated',
        actions: 'Tegevused',
        visualizations: 'Visualiseeringud',
        sessionsTable: 'Seansside tabel',
        sessionDetail: 'Seansi detailid',
        valueMenu: 'Väärtuste menüüd',
        spiview: 'SPI Vaade',
        spigraph: 'SPI Graafik',
        spigraphTypes: 'Graafikutüübid',
        spigraphSettings: 'Graafiku seaded',
        savedGraphs: 'Salvestatud graafikud',
        connections: 'Ühenduste graafikud',
        hunt: 'Jaht',
        detections: 'Tuvastused',
        featherprint: 'Featherprint',
        files: 'Failid',
        stats: 'Statistika',
        history: 'Ajalugu',
        upload: 'Laadi üles',
        settings: 'Seaded',
        admin: 'Haldus',
        users: 'Kasutajad',
        roles: 'Rollid',
        banner: 'Bänner',
        esadmin: 'Andmebaas',
        featherprintadmin: 'Featherprint',
        viewconfig: 'Vaata seadistust',
        hotkeys: 'Kiirklahvid',
        fields: 'Väljad'
      },
      // the field list's text (HelpFields.vue)
      fieldsText: {
        name: 'Nimi',
        field: 'Väli',
        dbField: 'Andmebaasi väli',
        operators: 'Operaatorid',
        dataType: 'Andmetüüp',
        what: 'Mis see on?',
        hideDbFields: 'Peida andmebaasi väljad',
        displayDbFields: 'Kuva andmebaasi väljad',
        noResults: 'Ükski tulemus ei vasta teie otsingule',
        // a field's data type
        types: {
          ip: 'ip',
          lotermfield: 'väiketähtedega string',
          termfield: 'suur- ja väiketähtedega string',
          uptermfield: 'suurtähtedega string',
          integer: 'täisarv',
          seconds: 'kuupäev ja kellaaeg'
        }
      },
      // the oldest tshark Arkime takes in each series, as tsharkMinText lists
      // them: keep {version} and {series}
      tsharkText: {
        min: '{version} või uuem seerias {series}',
        minNewest: '{version} või uuem seerias {series} ja uuemates'
      }
    };
  }
};
</script>
