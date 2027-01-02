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
        title="Teave" />
      <v-list-item
        href="help#links"
        prepend-icon="mdi-link"
        title="Lingid" />
      <v-list-item
        href="help#getStarted"
        prepend-icon="mdi-play-circle"
        title="Alustamine" />
      <v-list-item
        href="help#query"
        prepend-icon="mdi-magnify"
        title="Päring" />
      <v-list-item
        href="help#stats"
        prepend-icon="mdi-chart-bar"
        title="Statistika" />
      <v-list-item
        href="help#sources"
        title="allikad"
        class="nested" />
      <v-list-item
        href="help#types"
        title="tüübid"
        class="nested" />
      <v-list-item
        href="help#config"
        prepend-icon="mdi-cog"
        title="Seadistus" />
      <v-list-item
        href="help#configWiseService"
        title="WISE teenus"
        class="nested" />
      <v-list-item
        href="help#configCache"
        title="WISE vahemälu"
        class="nested" />
      <v-list-item
        href="help#configSources"
        title="WISE allikad"
        class="nested" />
      <v-list-item
        href="help#settings"
        prepend-icon="mdi-cog-outline"
        title="Seaded" />
    </v-list> <!-- /side navbar -->

    <!-- page content -->
    <div class="mt-5 ms-4 me-4 navbar-offset">
      <h3 id="about">
        <v-icon
          icon="mdi-help-circle"
          class="me-2" />
        Teave
      </h3>
      <p class="lead">
        <strong>
          WISE
        </strong>
      </p>
      <p class="lead">
        WISE on raamistik andmevoogude sidumiseks Arkime'ga, kus neid
        kasutatakse seansside metaandmete rikastamiseks.
        Andmevood võivad pärineda kohalikest failidest, kaug-URL-idelt või kommertsteenustest,
        nagu OpenDNS, Emerging Threats Pro ja teised.
        Andmevood saavad määrata peaaegu iga Arkime välja või isegi luua uusi Arkime välju.
        Mõelge WISE'ist kui tagger-plugina järgmisest ja paremast versioonist.
      </p>

      <v-divider class="my-3" />

      <h3 id="links">
        <v-icon
          icon="mdi-link"
          class="me-2" />
        Lingid
      </h3>
      <div class="wise-help-links">
        <a href="https://arkime.com/wise">Kõik WISE kohta</a> |
        <a href="https://arkime.com/wisesources">WISE allikate loomine</a> |
        <a href="https://arkime.com/wiseapi">WISE API</a>
      </div>

      <v-divider class="my-3" />

      <h3 id="getStarted">
        <v-icon
          icon="mdi-play-circle"
          class="me-2" />
        Alustamine
      </h3>

      <div>
        WISE seadistamine Arkime'ga kasutamiseks toimub mitmes etapis.
        <ol>
          <li>
            Failis config.ini tuleb teha mõned muudatused.
            Lisage wise.so reale plugins.
            Määrake wiseURL osutama WISE hostile ja pordile.
            Lisage wise.js reale viewerPlugins.
            Rohkem valikuid leiate aadressilt <a
              href="https://arkime.com/wise"
              class="no-decoration"
              target="_blank">
              arkime.com/wise</a>.
            Näidis:
            <pre>
              plugins=wise.so
              viewerPlugins=wise.js
              wiseURL=http://localhost:8081
            </pre>
          </li>
          <li>
            Allikad tuleb WISE teenusesse lisada kas faili wise.ini või seadistuse koostaja abil
          </li>
          <li>
            Kõik püügi- (capture) ja vaatajaprotsessid (viewer) tuleb uue config.ini failiga taaskäivitada
          </li>
        </ol>
      </div>

      <v-divider class="my-3" />

      <h3 id="query">
        <v-icon
          icon="mdi-magnify"
          class="me-2" />
        Päring
      </h3>

      <p>
        WISE kasutajaliidese leht Päring on mõeldud indikaatorite otsimiseks ja selle kontrollimiseks, mida WISE nende kohta teab.
        Sisuliselt teeb capture WISE pluginat kasutades sama asja, kuid siin on see kasutajasõbralikum.
      </p>
      <p>
        Valige üks allikas või otsige kõigist, valige indikaatori tüüp (ip, domain, md5 jne)
        ja sisestage otsitav väärtus. Tulemusi saab vaadata tabelina, JSON-ina või CSV-na.
      </p>

      <v-divider class="my-3" />

      <h3 id="stats">
        <v-icon
          icon="mdi-chart-bar"
          class="me-2" />
        Statistika
      </h3>

      <p>
        Leht Statistika kuvab statistikat teie WISE seadistuse kohta.
      </p>

      <h6 id="sources">
        Allikad
      </h6>
      <p>
        Vahekaart Allikad loetleb teie WISE allikad ning näitab, mitu päringut iga allikas on käsitlenud,
        kui sageli kasutati vahemälu, milline on hiljutine keskmine vastamisaeg ja mitu üksust igas allikas on.
      </p>

      <h6 id="types">
        Tüübid
      </h6>
      <p>
        Vahekaart Tüübid näitab iga indikaatoritüübi (ip, domain, md5 jne) päringute, leidude ja vahemälu kasutuse arvu.
      </p>

      <v-divider class="my-3" />

      <h3 id="config">
        <v-icon
          icon="mdi-cog"
          class="me-2" />
        Seadistus
      </h3>

      <p>
        Lehel Seadistus saate seadistada oma WISE teenust, vahemälu ja WISE allikaid.
        <br>
        <strong>Märkus:</strong> selleks et sellel lehel tehtud muudatusi saaks salvestada, tuleb WISE käivitada valikuga <code>--webconfig</code>
        ning iga muudatuse tegemisel tuleb sisestada seadistuse PIN-kood.
        Selle leiate logidest, mis tekivad WISE käivitamisel.
        Otsige rida <code>IMPORTANT - Config pin code is</code>
        <br>
        Uus või muudetud URL, host või failitee peab olema usaldusfailis
        <code>/opt/arkime/etc/wise.webconfig.yml</code> või failis, mille annab <code>--webconfig-trust</code>.
        Ilma selle failita usaldatakse ainult localhost'i, 127.0.0.1, ::1 ja kataloogi <code>/opt/arkime/etc/wise</code>.
      </p>

      <h6 id="configWiseService">
        WISE teenuse seadistamine
      </h6>
      <p>
        Vahekaardil wiseService saate seadistada oma WISE teenust.
        Autentimise, kasutajate andmebaasi ja sourcePath seadetel on lukk, neid saab muuta ainult WISE konfiguratsioonifailis, mitte sellel lehel.
      </p>

      <h6 id="configCache">
        WISE vahemälu seadistamine
      </h6>
      <p>
        Vahekaardil cache saate seadistada, kuidas WISE peaks vahemällu salvestama
        tulemusi allikatest, mis seda toetavad. Redise kasutamine on eriti kasulik siis,
        kui WISE servereid on mitu või vahemällu salvestatavaid tulemusi on palju.
      </p>

      <h6 id="configSources">
        WISE allikate seadistamine
      </h6>
      <p>
        Selle lehe ülejäänud vahekaardid loetlevad teie WISE allikad.
        Kasutage seda tööriista, selle asemel et allikaid käsitsi luua ja seadistada.
      </p>

      <div class="ms-4">
        <h6>
          <v-icon
            icon="mdi-plus"
            class="me-2" />
          Allikate lisamine
        </h6>
        <p>
          Allika lisamiseks klõpsake lihtsalt nuppu „Loo“. Seejärel saate
          jätkata selle või mõne muu juba lisatud allika seadistamist.
        </p>
        <h6>
          <v-icon
            icon="mdi-download"
            class="me-2" />
          Seadistuse importimine
        </h6>
        <p>
          JSON- või INI-seadistuse saate ka importida, klõpsates nuppu „Impordi“.
          Kleepige oma seadistusfail tekstialale ja jätkake
          selle seadistamist.
        </p>
        <h6>
          <v-icon
            icon="mdi-pencil"
            class="me-2" />
          Allika muutmine
        </h6>
        <p>
          Muudetavate allikate (näiteks failiallikate) puhul klõpsake „Muuda“, et muuta WISE allikafaili otse. Kui fail muutub, laaditakse see
          automaatselt uuesti ja vastavate andmete laadimine
          WISE'i algab kohe.
        </p>
        <h6>
          <v-icon
            icon="mdi-eye"
            class="me-2" />
          Allika vaatamine
        </h6>
        <p>
          Seda toetavate allikate puhul klõpsake „Kuva“, et näha allika laaditud andmeid.
        </p>
      </div>

      <v-divider class="my-3" />

      <h3 id="settings">
        <v-icon
          icon="mdi-cog-outline"
          class="me-2" />
        Seaded
      </h3>

      <p>
        Lehel Seaded saate valida teema või luua enda oma.
        Teemad salvestatakse teie kontole ja kehtivad kõigis Arkime rakendustes.
      </p>
    </div> <!-- /page content -->
  </div>
</template>
