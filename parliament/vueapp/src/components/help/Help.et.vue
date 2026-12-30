<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <div class="help-content">
    <v-container fluid>
      <v-row class="ps-2">
        <v-col
          cols="12"
          sm="2"
          md="2"
          lg="1"
          class="help-nav-col">
          <v-list
            density="compact"
            nav
            class="help-nav">
            <v-list-item
              href="help#about"
              prepend-icon="mdi-help-circle"
              title="Teave" />
            <v-list-item
              href="help#dashboard"
              prepend-icon="mdi-speedometer"
              title="Armatuurlaud" />
            <v-list-item
              href="help#issues"
              prepend-icon="mdi-alert"
              title="Probleemid" />
            <v-list-item
              href="help#settings"
              prepend-icon="mdi-cog-outline"
              title="Seaded" />
            <v-list-item
              href="help#general"
              title="Üldine"
              class="nested" />
            <v-list-item
              href="help#notifiers"
              title="Teavitajad"
              class="nested" />
            <v-list-item
              href="help#themes"
              title="Teemad"
              class="nested" />
            <v-list-item
              href="help#admin"
              prepend-icon="mdi-shield-crown-outline"
              title="Haldus" />
          </v-list>
        </v-col>

        <v-col class="mt-2 mb-3">
          <!-- about -->
          <h2 id="about">
            <v-icon icon="mdi-help-circle" />&nbsp;
            Teave
          </h2>
          <p class="lead">
            <strong>
              Parliament sisaldab teie Arkime klastrite rühmitatud loendit.
            </strong>
          </p>
          <p class="lead">
            Parliament võimaldab kasutajatel vaadata iga Arkime klastri olekut ja
            liikuda iga klastri juurde.
          </p>
          <!-- /about -->

          <v-divider class="my-3" />

          <!-- dashboard -->
          <h2 id="dashboard">
            <v-icon icon="mdi-speedometer" />&nbsp;
            Parliamenti armatuurlaud
          </h2>
          <p class="lead">
            Parliamenti armatuurlaual on iga Arkime klastri lingid, ES-i tervis ja probleemid.
          </p>
          <p>
            Armatuurlaua lehel saavad kasutajad vaadata teie Parliamenti Arkime klastreid ja nendega töötada.
            Saate otsida oma Parliamentist Arkime klastreid, muuta andmete värskendamise aega
            (vaikimisi 15 sekundit)
            ning hõljutada kursorit probleemide ja ES-i tervise olekute kohal, et näha lisateavet.
          </p>
          <p>
            <strong>Pärast sisselogimist</strong> saab parliamentUser iga klastri probleeme kinnitada ja ignoreerida.
            parliamentAdmin saab Parliamenti muuta redigeerimisrežiimis. Sellesse režiimi sisenemiseks lülitage sisse üleval paremal
            (navigeerimisriba all) asuv lüliti. Nüüd saate oma Parliamentis gruppe ja klastreid lisada, uuendada, kustutada ning ümber järjestada.
          </p>
          <p>
            Igal klastril võib olla kaks URL-i, üks inimestele ja teine Parliamentile:
          </p>
          <ul>
            <li>
              <strong>Klastri URL (kasutajatele):</strong>
              Aadress, mille kasutajad selle Arkime'i kasutamiseks brauseris avavad. Parliamenti lingid viivad siia, seega kasutage pöördpuhverserveri aadressi, kui see on olemas.
            </li>
            <li>
              <strong>Kohalik URL (Parliamentile):</strong>
              Aadress, mille kaudu Parliament ise küsib tervise ja statistika otse viewer'ist, ilma vahepealse pöördpuhverserverita. Kasutajad seda kunagi ei näe. Klastri URL-i kasutamiseks jätke tühjaks.
            </li>
          </ul>
          <p>
            Iga URL-i kontrollimiseks kasutage selle kõrval olevat nuppu <strong>Testi</strong>. Klastri URL-i puhul avab see aadressi uuel kaardil, kohaliku URL-i puhul loob ühenduse Parliament ise ja näitab tulemust.
          </p>
          <p>
            Igal klastril on tüüp, mis määrab, mida Parliament sellega teeb:
          </p>
          <ul>
            <li>
              <strong>Tavaline:</strong>
              hoiatused, statistika, tervis ja link klastrile.
            </li>
            <li>
              <strong>Hoiatusteta:</strong>
              statistika, tervis ja link klastrile, kuid hoiatusi pole.
            </li>
            <li>
              <strong>Multivaataja:</strong>
              tervis ja link klastrile, kuid hoiatusi ega statistikat pole.
            </li>
            <li>
              <strong>Keelatud:</strong>
              hoiatusi, statistikat, tervist ega linki klastrile pole.
            </li>
          </ul>
          <!-- /dashboard -->

          <v-divider class="my-3" />

          <!-- issues -->
          <h2 id="issues">
            <v-icon icon="mdi-alert" />&nbsp;
            Probleemid
          </h2>
          <p class="lead">
            Probleemide leht sisaldab loendit probleemidest, mis teie Parliamentis esinevad.
          </p>
          <p>
            <strong>Pärast sisselogimist</strong> saavad parliamentUser ja parliamentAdmin
            iga klastri probleeme ignoreerida ja kinnitada ning kinnitatud probleeme eemaldada.
          </p>
          <p>
            <v-icon icon="mdi-check" />&nbsp;
            <strong>Kinnitatud probleeme</strong> ei kuvata Parliamenti pealehel,
            kuid need jäävad siia (hallina), kuni need eemaldatakse
            (prügikastinupuga või automaatselt pärast määratud aja möödumist).
          </p>
          <p>
            <v-icon icon="mdi-eye-off" />&nbsp;
            <strong>Ignoreeritud probleeme</strong> ei kuvata Parliamenti pealehel,
            kuid need jäävad siia (hallina), kuni ignoreerimine lõpetatakse
            (ignoreerimise rippmenüü nupuga või automaatselt pärast määratud ignoreerimisaja möödumist).
          </p>

          <p>
            Probleemide tüübid on järgmised:
          </p>
          <ul>
            <li>
              <strong>ES maas:</strong>
              OpenSearch/Elasticsearch ei olnud kättesaadav
              <em class="text-medium-emphasis">(seadistatav seadetes)</em>.
            </li>
            <li>
              <strong>Aegunud:</strong>
              Püüdmissõlm ei ole registreerunud
              <em class="text-medium-emphasis">(seadistatav seadetes)</em>.
            </li>
            <li>
              <strong>Vähe pakette:</strong>
              Püüdmissõlm ei saa palju pakette
              <em class="text-medium-emphasis">(seadistatav seadetes)</em>.
            </li>
            <li>
              <strong>ES punane:</strong>
              Klastri tervisekontrolli tagastatud OpenSearchi/Elasticsearchi olek oli RED.
            </li>
            <li>
              <strong>ES kaotatud:</strong>
              Püüdmissõlm koormab OpenSearchi/Elasticsearchi üle ja hulgisisestusi läheb nüüd kaduma.
            </li>
            <li>
              <strong>Vähe kettaruumi:</strong>
              Püüdmissõlmel on vähe kettaruumi. Läve saab seadistada protsendina või gigabaitides (GB). Vaikimisi 4%.
              <em class="text-medium-emphasis">(seadistatav seadetes)</em>.
            </li>
            <li>
              <strong>ES vähe kettaruumi:</strong>
              OpenSearchi/Elasticsearchi sõlmel on vähe kettaruumi. Läve saab seadistada protsendina või gigabaitides (GB). Vaikimisi 15%.
              <em class="text-medium-emphasis">(seadistatav seadetes)</em>.
            </li>
          </ul>
          <!-- /issues -->

          <v-divider class="my-3" />

          <!-- settings -->
          <h2 id="settings">
            <v-icon icon="mdi-cog-outline" />&nbsp;
            Seaded
          </h2>
          <p class="lead">
            Seadete lehel, mis asub menüü Süsteem jaotises Haldus, saate Parliamenti oma vajaduste järgi seadistada.
          </p>
          <p>
            <em>
              <strong>Märkus:</strong> selle lehe vaatamiseks peate olema sisse logitud rolliga parliamentAdmin.
            </em>
          </p>

          <div class="ms-4">
            <!-- general -->
            <h4 id="general">
              <v-icon icon="mdi-cog" />&nbsp;
              Üldine
            </h4>
            <p>
              Üldises jaotises on mõned seaded, mis puudutavad teie Parliamenti probleeme:
            </p>
            <ul>
              <li>
                <strong>Püüdmissõlmed peavad registreeruma nii tihti</strong>
                määrab, kui palju võib sõlme klastri ajatempel praegusest ajast maha jääda.
                Kui ajatempel ületab selle seade aja, lisatakse klastrile
                probleem <strong>Aegunud</strong>.
                <br>
                <em class="text-medium-emphasis">
                  Selle seade vaikeväärtus on <strong>30 sekundit</strong>.
                </em>
              </li>
              <li>
                <strong>OpenSearchi/Elasticsearchi päringu ajalõpp</strong> määrab OpenSearchi/Elasticsearchi
                olekupäringu maksimaalse kestuse. Kui päring ületab selle seade aja, lisatakse klastrile probleem
                <strong>ES maas</strong>.
                <br>
                <em class="text-medium-emphasis">
                  Selle seade vaikeväärtus on <strong>5 sekundit</strong>.
                </em>
              </li>
              <li>
                <strong>Väheste pakettide lävi</strong> määrab minimaalse pakettide arvu, mille
                püüdmissõlm peab saama. Kui püüdmissõlm ei saa piisavalt pakette,
                lisatakse klastrile probleem <strong>Vähe pakette</strong>. Selle probleemi täielikuks eiramiseks võite määrata
                väärtuseks <strong>-1</strong>. See seade sisaldab ka ajavahemikku,
                kui kaua peab probleem püsima, enne kui see klastrile lisatakse.
                <br>
                <em class="text-medium-emphasis">
                  Selle seade vaikeväärtus on <strong>0 paketti</strong>
                  <strong>10 sekundi</strong> jooksul.
                </em>
              </li>
              <li>
                <strong>Eemalda kõik probleemid pärast</strong> määrab, millal probleem eemaldatakse, kui see
                pole uuesti esinenud. Probleem eemaldatakse klastrist selle aja möödumisel,
                kui see pole vahepeal uuesti esinenud.
                <br>
                <em class="text-medium-emphasis">
                  Selle seade vaikeväärtus on <strong>60 minutit</strong>.
                </em>
              </li>
              <li>
                <strong>Eemalda kinnitatud probleemid pärast</strong> määrab, millal kinnitatud probleem
                eemaldatakse. Probleem eemaldatakse klastrist selle aja möödumisel
                (nii ei pea te probleeme prügikastinupuga käsitsi eemaldama).
                <br>
                <em class="text-medium-emphasis">
                  Selle seade vaikeväärtus on <strong>15 minutit</strong>.
                </em>
              </li>
              <li>
                <strong>Vähese püüdmissõlme kettaruumi lävi</strong> määrab, kui vähe vaba kettaruumi
                võib püüdmissõlmel olla, protsendina või gigabaitides (GB). Kui vaba ruumi on selle läve jagu või vähem,
                lisatakse klastrile probleem <strong>Vähe kettaruumi</strong>.
                <br>
                <em class="text-medium-emphasis">
                  Selle seade vaikeväärtus on <strong>4%</strong>.
                </em>
              </li>
              <li>
                <strong>Vähese ES sõlme kettaruumi lävi</strong> määrab, kui vähe vaba kettaruumi
                võib OpenSearchi/Elasticsearchi sõlmel olla, protsendina või gigabaitides (GB). Kui vaba ruumi on selle läve jagu või vähem,
                lisatakse klastrile probleem <strong>ES vähe kettaruumi</strong>.
                <br>
                <em class="text-medium-emphasis">
                  Selle seade vaikeväärtus on <strong>15%</strong>.
                </em>
              </li>
              <li>
                <strong>WISE URL</strong> ja <strong>Cont3xt URL</strong> lisavad navigeerimisribale nupud,
                mis avavad WISE'i ja Cont3xt'i.
              </li>
              <li>
                <strong>Parliamenti hostinimi</strong> on hostinimi, mida kasutatakse Parliamenti armatuurlauale
                tagasi linkimiseks. Märkige selle kõrval olev ruut, et lisada see link igale hoiatusele.
              </li>
            </ul>
            <!-- /general -->

            <!-- notifiers -->
            <h4 id="notifiers">
              <v-icon
                icon="mdi-bell"
                class="me-2" />
              Teavitajad
            </h4>
            <p>
              Teavitajate jaotises saate seadistada oma Parliamenti hoiatusi.
              Kasutajaid saab teavitada järgmiste kanalite kaudu:
            </p>
            <ol>
              <li>
                Slack
              </li>
              <li>
                Twilio
              </li>
              <li>
                E-post
              </li>
              <li>
                Microsoft Teams
              </li>
              <li>
                Pushover
              </li>
              <li>
                Syslog
              </li>
              <li>
                SNMP
              </li>
            </ol>
            <p>
              <strong>Märkus:</strong>
              Iga teavitaja saab seadistada hoiatama eri tüüpi probleemide korral.
            </p>
            <!-- /notifiers -->

            <!-- themes -->
            <h4 id="themes">
              <v-icon
                icon="mdi-brush"
                class="me-2" />
              Teemad
            </h4>
            <p>
              Teemade jaotises saate valida teema või luua enda oma.
              Teemad salvestatakse teie kontole ja kehtivad kõigis Arkime rakendustes.
            </p>
            <!-- /themes -->
          </div>
          <!-- /settings -->

          <v-divider class="my-3" />

          <!-- admin -->
          <h2 id="admin">
            <v-icon icon="mdi-shield-crown-outline" />&nbsp;
            Haldus
          </h2>
          <p class="lead">
            Navigeerimisriba menüü Süsteem jaotis Haldus sisaldab lehti, mida kasutatakse Parliamenti haldamiseks.
          </p>
          <ul>
            <li>
              <strong>Kasutajad:</strong>
              kasutajate loomine ja haldamine. Nõuab rolli usersAdmin.
            </li>
            <li>
              <strong>Rollid:</strong>
              nende rollide liikmete haldamine, mida teil on lubatud määrata.
            </li>
            <li>
              <strong>Bänner:</strong>
              teate kuvamine iga lehe ülaosas. Nõuab rolli parliamentAdmin.
            </li>
            <li>
              <strong>Vaata seadistust:</strong>
              seadistuse vaatamine, millega Parliament töötab.
            </li>
          </ul>
          <p>
            Loetletud on ainult need lehed, millele teil on juurdepääs.
          </p>
          <!-- /admin -->
        </v-col>
      </v-row>
    </v-container>
  </div> <!-- /help content -->
</template>
