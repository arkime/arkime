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
              title="Aboutway" />
            <v-list-item
              href="help#dashboard"
              prepend-icon="mdi-speedometer"
              title="Ashboardday" />
            <v-list-item
              href="help#issues"
              prepend-icon="mdi-alert"
              title="Issuesway" />
            <v-list-item
              href="help#settings"
              prepend-icon="mdi-cog-outline"
              title="Ettingssay" />
            <v-list-item
              href="help#general"
              title="Eneralgay"
              class="nested" />
            <v-list-item
              href="help#notifiers"
              title="Otifiersnay"
              class="nested" />
            <v-list-item
              href="help#themes"
              title="Emesthay"
              class="nested" />
            <v-list-item
              href="help#admin"
              prepend-icon="mdi-shield-crown-outline"
              title="Adminway" />
          </v-list>
        </v-col>

        <v-col class="mt-2 mb-3">
          <!-- about -->
          <h2 id="about">
            <v-icon icon="mdi-help-circle" />&nbsp;
            Aboutway
          </h2>
          <p class="lead">
            <strong>
              Parliament ontainscay a oupedgray istlay ofway ouryay Arkime ustersclay.
            </strong>
          </p>
          <p class="lead">
            Parliament allowsway usersway otay iewvay eachway Arkime usterclay's atusstay andway
            avigatenay otay eachway usterclay.
          </p>
          <!-- /about -->

          <v-divider class="my-3" />

          <!-- dashboard -->
          <h2 id="dashboard">
            <v-icon icon="mdi-speedometer" />&nbsp;
            Parliament Ashboardday
          </h2>
          <p class="lead">
            Ethay Parliament ashboardday includesway inkslay, ES ealthhay, andway issuesway orfay eachway Arkime usterclay.
          </p>
          <p>
            Ethay ashboardday agepay allowsway usersway otay iewvay andway interactway ithway ethay Arkimesway inway ouryay Parliament.
            Ouyay ancay earchsay orfay Arkimesway inway ouryay Parliament, angechay ethay ataday efreshray imetay
            (15 econdssay isway ethay efaultday),
            andway overhay overway issuesway andway ES ealthhay atusesstay orfay oremay informationway.
          </p>
          <p>
            <strong>Onceway oggedlay inway</strong>, a parliamentUser ancay acknowledgeway andway ignoreway issuesway orfay eachway usterclay.
            A parliamentAdmin ancay updateway ethay Parliament enwhay inway Editway Odemay. Otay enterway isthay odemay, oggletay ethay itchsway onway ethay optay ightray
            (elowbay ethay avbarnay). Ownay ouyay ancay addway, updateway, eleteday, andway eorderray oupsgray andway ustersclay inway ouryay Parliament.
          </p>
          <p>
            Eachway usterclay ancay avehay otway Urlsway, oneway orfay eoplepay andway oneway orfay Parliament:
          </p>
          <ul>
            <li>
              <strong>Usterclay URL (orfay usersway):</strong>
              Ethay addressway usersway openway inway eirthay owserbray otay eachray isthay Arkime. Parliament's inkslay ogay erehay, osay useway ethay everseray oxypray addressway ifway erethay isway oneway.
            </li>
            <li>
              <strong>Ocallay URL (orfay Parliament):</strong>
              Ethay addressway Parliament itselfway usesway otay etgay ealthhay andway atsstay irectlyday omfray ethay iewervay, ithoutway a everseray oxypray inway ethay iddlemay. Usersway evernay eesay itway. Eavelay ankblay otay useway ethay Usterclay URL.
            </li>
          </ul>
          <p>
            Useway ethay <strong>Esttay</strong> uttonbay extnay otay eachway URL otay eckchay itway. Orfay ethay Usterclay URL itway opensway ethay addressway inway a ewnay abtay, orfay ethay Ocallay URL Parliament itselfway onnectscay andway owsshay ethay esultray.
          </p>
          <p>
            Eachway usterclay ashay a etypay atthay ontrolscay atwhay ethay Parliament oesday ithway itway:
          </p>
          <ul>
            <li>
              <strong>Ormalnay:</strong>
              alertsway, atsstay, ealthhay, andway a inklay otay ethay usterclay.
            </li>
            <li>
              <strong>Onay Alertsway:</strong>
              atsstay, ealthhay, andway a inklay otay ethay usterclay, utbay onay alertsway.
            </li>
            <li>
              <strong>Ultiviewermay:</strong>
              ealthhay andway a inklay otay ethay usterclay, utbay onay alertsway orway atsstay.
            </li>
            <li>
              <strong>Isabledday:</strong>
              onay alertsway, atsstay, ealthhay, orway inklay otay ethay usterclay.
            </li>
          </ul>
          <!-- /dashboard -->

          <v-divider class="my-3" />

          <!-- issues -->
          <h2 id="issues">
            <v-icon icon="mdi-alert" />&nbsp;
            Issuesway
          </h2>
          <p class="lead">
            Ethay issuesway agepay ontainscay a istlay ofway issuesway atthay ouryay Parliament isway experiencingway.
          </p>
          <p>
            <strong>Onceway oggedlay inway</strong>, a parliamentUser andway a parliamentAdmin
            ancay ignoreway, acknowledgeway, andway emoveray acknowledgedway issuesway orfay everyway usterclay.
          </p>
          <p>
            <v-icon icon="mdi-check" />&nbsp;
            <strong>Acknowledgedway issuesway</strong> illway otnay owshay upway onway ethay ainmay Parliament agepay,
            utbay illway emainray erehay (ayedgray outway) otay ebay emovedray
            (iavay ethay ashcantray uttonbay orway byay aitingway orfay emthay otay ebay emovedray automaticallyway afterway ethay etsay imetay).
          </p>
          <p>
            <v-icon icon="mdi-eye-off" />&nbsp;
            <strong>Ignoredway issuesway</strong> illway otnay owshay upway onway ethay ainmay Parliament agepay,
            utbay illway emainray erehay (ayedgray outway) otay ebay unignoredway
            (iavay ethay ignoreway opdowndray uttonbay orway automaticallyway afterway ethay etsay ignoreway imetay ashay expiredway).
          </p>

          <p>
            Issueway estypay includeway:
          </p>
          <ul>
            <li>
              <strong>ES Ownday:</strong>
              OpenSearch/Elasticsearch asway unreachableway
              <em class="text-medium-emphasis">(onfigurablecay inway ettingssay)</em>.
            </li>
            <li>
              <strong>Outway ofway Ateday:</strong>
              Ethay apturecay odenay ashay otnay eckedchay inway
              <em class="text-medium-emphasis">(onfigurablecay inway ettingssay)</em>.
            </li>
            <li>
              <strong>Owlay Acketspay:</strong>
              Ethay apturecay odenay isway otnay eceivingray anymay acketspay
              <em class="text-medium-emphasis">(onfigurablecay inway ettingssay)</em>.
            </li>
            <li>
              <strong>ES Edray:</strong>
              Ethay OpenSearch/Elasticsearch atusstay eturnedray omfray ethay usterclay ealthhay eckchay asway RED.
            </li>
            <li>
              <strong>ES Oppeddray:</strong>
              Ethay apturecay odenay isway overloadingway OpenSearch/Elasticsearch andway isway ownay oppingdray ulkbay insertsway.
            </li>
            <li>
              <strong>Owlay Iskday Acespay:</strong>
              Ethay apturecay odenay ashay owlay iskday acespay. Ancay ebay onfiguredcay asway a ercentagepay orway GB esholdthray. 4% efaultday.
              <em class="text-medium-emphasis">(onfigurablecay inway ettingssay)</em>.
            </li>
            <li>
              <strong>ES Owlay Iskday Acespay:</strong>
              Anway OpenSearch/Elasticsearch odenay ashay owlay iskday acespay. Ancay ebay onfiguredcay asway a ercentagepay orway GB esholdthray. 15% efaultday.
              <em class="text-medium-emphasis">(onfigurablecay inway ettingssay)</em>.
            </li>
          </ul>
          <!-- /issues -->

          <v-divider class="my-3" />

          <!-- settings -->
          <h2 id="settings">
            <v-icon icon="mdi-cog-outline" />&nbsp;
            Ettingssay
          </h2>
          <p class="lead">
            Ethay ettingssay agepay, underway Adminway inway ethay Emsystay enumay, allowsway ouyay otay onfigurecay ouryay Parliament orfay ouryay eedsnay.
          </p>
          <p>
            <em>
              <strong>Otenay:</strong> Otay iewvay isthay agepay, ouyay ustmay ebay oggedlay inway asway a parliamentAdmin.
            </em>
          </p>

          <div class="ms-4">
            <!-- general -->
            <h4 id="general">
              <v-icon icon="mdi-cog" />&nbsp;
              Eneralgay
            </h4>
            <p>
              Ethay eneralgay ectionsay ashay a ewfay ettingssay atthay ertainpay otay issuesway inway ouryay Parliament:
            </p>
            <ul>
              <li>
                <strong>Apturecay odesnay ustmay eckchay inway isthay oftenway</strong>
                ontrolscay owhay ehindbay a odenay's usterclay's imestamptay ancay ebay omfray ethay urrentcay imetay.
                Ifway ethay imestamptay exceedsway isthay imetay ettingsay, anway <strong>Outway Ofway Ateday</strong>
                issueway isway addedway otay ethay usterclay.
                <br>
                <em class="text-medium-emphasis">
                  Ethay efaultday orfay isthay ettingsay isway <strong>30 econdssay</strong>.
                </em>
              </li>
              <li>
                <strong>OpenSearch/Elasticsearch ueryqay imeouttay</strong> ontrolscay ethay aximummay OpenSearch/Elasticsearch
                atusstay ueryqay urationday. Ifway ethay ueryqay exceedsway isthay imetay ettingsay, anway
                <strong>ES Ownday</strong> issueway isway addedway otay ethay usterclay.
                <br>
                <em class="text-medium-emphasis">
                  Ethay efaultday orfay isthay ettingsay isway <strong>5 econdssay</strong>.
                </em>
              </li>
              <li>
                <strong>Owlay Acketspay Esholdthray</strong> ontrolscay ethay inimummay umbernay ofway acketspay atthay
                ethay apturecay odenay ustmay eceiveray. Ifway ethay apturecay odenay isway otnay eceivingray enoughway acketspay,
                a <strong>Owlay Acketspay</strong> issueway isway addedway otay ethay usterclay. Ouyay ancay etsay isthay aluevay
                otay <strong>-1</strong> otay ignoreway isthay issueway altogetherway. Isthay ettingsay alsoway includesway a
                imetay angeray orfay owhay onglay isthay oblempray ustmay ersistpay eforebay addingway anway issueway otay ethay usterclay.
                <br>
                <em class="text-medium-emphasis">
                  Ethay efaultday orfay isthay ettingsay isway <strong>0 acketspay</strong> orfay
                  <strong>10 econdssay</strong>.
                </em>
              </li>
              <li>
                <strong>Emoveray allway issuesway afterway</strong> ontrolscay enwhay anway issueway isway emovedray ifway itway ashay
                otnay occurredway againway. Ethay issueway isway emovedray omfray ethay usterclay afterway isthay imetay expiresway asway
                onglay asway ethay issueway ashay otnay occurredway againway.
                <br>
                <em class="text-medium-emphasis">
                  Ethay efaultday orfay isthay ettingsay isway <strong>60 inutesmay</strong>.
                </em>
              </li>
              <li>
                <strong>Emoveray acknowledgedway issuesway afterway</strong> ontrolscay enwhay anway acknowledgedway issueway
                isway emovedray. Ethay issueway isway emovedray omfray ethay usterclay afterway isthay imetay expiresway
                (osay ouyay onday't avehay otay emoveray issuesway anuallymay ithway ethay ashcantray uttonbay).
                <br>
                <em class="text-medium-emphasis">
                  Ethay efaultday orfay isthay ettingsay isway <strong>15 inutesmay</strong>.
                </em>
              </li>
              <li>
                <strong>Owlay Apturecay Odenay Iskday Acespay esholdthray</strong> ontrolscay owhay ittlelay eefray iskday acespay
                a apturecay odenay ancay avehay, asway a ercentagepay orway inway GB. Ifway ethay eefray acespay isway atway orway elowbay isthay
                esholdthray, a <strong>Owlay Iskday Acespay</strong> issueway isway addedway otay ethay usterclay.
                <br>
                <em class="text-medium-emphasis">
                  Ethay efaultday orfay isthay ettingsay isway <strong>4%</strong>.
                </em>
              </li>
              <li>
                <strong>Owlay ES Odenay Iskday Acespay esholdthray</strong> ontrolscay owhay ittlelay eefray iskday acespay
                anway OpenSearch/Elasticsearch odenay ancay avehay, asway a ercentagepay orway inway GB. Ifway ethay eefray acespay isway atway orway elowbay isthay
                esholdthray, anway <strong>ES Owlay Iskday Acespay</strong> issueway isway addedway otay ethay usterclay.
                <br>
                <em class="text-medium-emphasis">
                  Ethay efaultday orfay isthay ettingsay isway <strong>15%</strong>.
                </em>
              </li>
              <li>
                <strong>WISE URL</strong> andway <strong>Cont3xt URL</strong> addway uttonsbay otay ethay avbarnay
                atthay openway WISE andway Cont3xt.
              </li>
              <li>
                <strong>Parliament Ostnamehay</strong> isway ethay ostnamehay usedway otay inklay ackbay otay ethay
                Parliament ashboardday. Eckchay ethay oxbay extnay otay itway otay includeway atthay inklay inway everyway alertway.
              </li>
            </ul>
            <!-- /general -->

            <!-- notifiers -->
            <h4 id="notifiers">
              <v-icon
                icon="mdi-bell"
                class="me-2" />
              Otifiersnay
            </h4>
            <p>
              Ethay otifiersnay ectionsay ovidespray ethay abilityway otay onfigurecay alertsway orfay ouryay Parliament.
              Usersway ancay ebay alertedway iavay:
            </p>
            <ol>
              <li>
                Slack
              </li>
              <li>
                Twilio
              </li>
              <li>
                Emailway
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
              <strong>Otenay:</strong>
              Eachway otifiernay ancay ebay onfiguredcay otay alertway onway ifferentday estypay ofway issuesway.
            </p>
            <!-- /notifiers -->

            <!-- themes -->
            <h4 id="themes">
              <v-icon
                icon="mdi-brush"
                class="me-2" />
              Emesthay
            </h4>
            <p>
              Ethay emesthay ectionsay etslay ouyay oosechay a emethay orway uildbay ouryay ownway.
              Emesthay areway avedsay otay ouryay accountway andway applyway acrossway allway Arkime appsway.
            </p>
            <!-- /themes -->
          </div>
          <!-- /settings -->

          <v-divider class="my-3" />

          <!-- admin -->
          <h2 id="admin">
            <v-icon icon="mdi-shield-crown-outline" />&nbsp;
            Adminway
          </h2>
          <p class="lead">
            Ethay Adminway ectionsay ofway ethay Emsystay enumay inway ethay avbarnay oldshay ethay agespay usedway otay administerway ethay Parliament.
          </p>
          <ul>
            <li>
              <strong>Usersway:</strong>
              eatecray andway anagemay usersway. Equiresray ethay usersAdmin oleray.
            </li>
            <li>
              <strong>Olesray:</strong>
              anagemay owhay isway assignedway otay ethay olesray ouyay areway allowedway otay assignway.
            </li>
            <li>
              <strong>Annerbay:</strong>
              owshay a essagemay atway ethay optay ofway everyway agepay. Equiresray ethay parliamentAdmin oleray.
            </li>
            <li>
              <strong>Iewvay Onfigcay:</strong>
              iewvay ethay onfigurationcay ethay Parliament isway unningray ithway.
            </li>
          </ul>
          <p>
            Onlyway ethay agespay ouyay avehay accessway otay areway istedlay.
          </p>
          <!-- /admin -->
        </v-col>
      </v-row>
    </v-container>
  </div> <!-- /help content -->
</template>
