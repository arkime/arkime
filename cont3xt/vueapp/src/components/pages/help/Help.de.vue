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
              class="mr-1" />Arkime-Startseite</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/faq"><v-icon
              icon="mdi-frequently-asked-questions"
              class="mr-1" />FAQ</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/learn"><v-icon
              icon="mdi-book-open-variant"
              class="mr-1" />Dokumentation</a> |
          <a
            class="no-decoration"
            href="https://github.com/arkime/arkime"><v-icon
              icon="mdi-github"
              class="mr-1" />GitHub</a> |
          <a
            class="no-decoration"
            href="https://slackinvite.arkime.com/"><v-icon
              icon="mdi-slack"
              class="mr-1" />Auf Slack mitmachen</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/sponsor"><v-icon
              icon="mdi-heart-outline"
              class="mr-1" />Arkime unterstützen</a>
        </p>

        <hr class="w-100 my-4">

        <h3 id="search">
          <v-icon
            icon="mdi-magnify"
            class="me-2" />
          Suche
        </h3>
        <p>
          Mit der Suchleiste von Cont3xt suchen Sie nach Indikatoren in Ihren konfigurierten
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">Integrationen</a>
          und heben bestimmte Muster in den Ergebnissen hervor.
        </p>

        <h4 id="searchModes">
          Suchmodi
        </h4>
        <p>
          Klicken Sie auf die Symbolschaltfläche in der Suchleiste, um zwischen zwei Modi zu wechseln:
        </p>
        <ul class="mb-4">
          <li>
            <v-icon icon="mdi-magnify" /> <strong>Abfragemodus</strong> - Nach Indikatoren in Ihren konfigurierten Integrationen suchen
          </li>
          <li>
            <v-icon icon="mdi-marker" /> <strong>Hervorhebungsmodus</strong> - Muster festlegen, die in den Integrationsergebnissen hervorgehoben werden
          </li>
        </ul>

        <h4 id="queryMode">
          Abfragemodus
        </h4>
        <p>
          Geben Sie einen Indikator ein (IP-Adresse, Domain, Hash usw.) und drücken Sie die Eingabetaste oder klicken Sie auf die Suchschaltfläche, um Ihre konfigurierten
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">Integrationen</a> abzufragen.
          Die Ergebnisse werden in Integrationskarten und im Übersichtsbereich angezeigt.
        </p>

        <h4 id="highlightMode">
          Hervorhebungsmodus
        </h4>
        <p>
          Im Hervorhebungsmodus können Sie bestimmte Schlüsselwörter oder Muster in Ihren Suchergebnissen optisch markieren.
          Hervorhebungen erscheinen mit einem <strong style="background-color: #ff1493; color: white; padding: 2px 4px;">pinkfarbenen Hintergrund</strong>
          und werden während der Eingabe automatisch aktualisiert.
        </p>

        <h5>Mustertypen</h5>
        <p><strong>Einfache Schlüsselwörter:</strong></p>
        <ul class="mb-4">
          <li>Geben Sie kommagetrennte Schlüsselwörter ein: <code>malware,trojan,suspicious</code></li>
          <li>Bei Treffern wird die Groß-/Kleinschreibung nicht beachtet</li>
          <li>Regex-Sonderzeichen werden automatisch maskiert</li>
        </ul>

        <p><strong>Regex-Muster:</strong></p>
        <ul class="mb-4">
          <li>Verwenden Sie das Format <code>/pattern/flags</code>: <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li>Alternative Syntax: <code>regex:/pattern/flags</code></li>
          <li>
            Gängige Flags:
            <ul>
              <li><code>g</code> - global (alle Treffer finden)</li>
              <li><code>i</code> - Groß-/Kleinschreibung nicht beachten</li>
              <li><code>m</code> - mehrzeilig</li>
              <li><code>s</code> - dotAll (. passt auch auf Zeilenumbrüche)</li>
            </ul>
          </li>
          <li><strong>Hinweis:</strong> Kommas können in Regex-Mustern nicht verwendet werden, da sie mehrere Muster voneinander trennen</li>
        </ul>

        <h5>Beispiele</h5>
        <ul class="mb-4">
          <li><strong>IP-Adressen hervorheben:</strong> <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li><strong>Fehler hervorheben:</strong> <code>/ERROR|WARN/i</code></li>
          <li><strong>E-Mail-Adressen hervorheben:</strong> <code>/[\w._%+-]+@[\w.-]+\.[A-Za-z]{2,}/gi</code></li>
          <li><strong>CVE-IDs hervorheben:</strong> <code>/CVE-\d{4}-\d+/gi</code></li>
          <li><strong>Schlüsselwörter und Regex mischen:</strong> <code>suspicious,/port \d+/gi</code></li>
        </ul>

        <h5>Hervorhebungsfarben</h5>
        <ul class="mb-4">
          <li>
            <strong style="background-color: #ff1493; color: white; padding: 2px 4px;">Pink (#ff1493)</strong>
            - Hervorhebungen aus dem URL-Parameter (aus der Suchleiste oder der URL)
          </li>
          <li>
            <strong style="background-color: #ffff00; color: black; padding: 2px 4px;">Gelb (#ffff00)</strong>
            - Hervorhebungen der Tabellensuche (beim Suchen innerhalb einer bestimmten Tabelle)
          </li>
        </ul>

        <p>
          <strong>Hinweis:</strong> Hervorhebungsmuster werden im Parameter <code>?highlight=</code> der URL gespeichert
          und lassen sich so per Link teilen.
        </p>

        <h4 id="searchOptions">
          Suchoptionen
        </h4>
        <p>
          Das Aktionsmenü am Ende der Suchleiste enthält Optionen für die aktuelle Suche:
        </p>
        <ul class="mb-4">
          <li><strong>Cache überspringen</strong> - Zwischengespeicherte Ergebnisse ignorieren und die Integrationen erneut abfragen</li>
          <li><strong>Kindabfragen überspringen</strong> - Nur die von Ihnen eingegebenen Indikatoren abfragen, nicht die in deren Ergebnissen gefundenen Indikatoren</li>
          <li><strong>Bericht herunterladen</strong> - Einen Bericht der aktuellen Ergebnisse herunterladen</li>
          <li><strong>Freigabelink kopieren</strong> - Einen Link zu dieser Suche in die Zwischenablage kopieren</li>
        </ul>

        <h4 id="views">
          Ansichten
        </h4>
        <p>
          Eine Ansicht ist eine gespeicherte Auswahl von Integrationen.
          Wählen Sie im Integrationsbereich links die Integrationen aus, die Sie abfragen möchten, und speichern Sie sie als Ansicht.
          Wenn Sie eine Ansicht wählen, werden diese Integrationen wieder ausgewählt.
          Ansichten können mit anderen Benutzern und Rollen geteilt werden und werden auf der
          <a
            class="no-decoration"
            href="settings#views">Einstellungsseite</a> verwaltet.
        </p>

        <h4 id="tags">
          Tags
        </h4>
        <p>
          Tags, die neben der Suchleiste eingegeben werden, werden mit jeder Suche im
          <a
            class="no-decoration"
            href="history">Verlauf</a> gespeichert,
          wo nach ihnen gesucht werden kann.
        </p>

        <h4 id="shortcuts">
          Tastenkürzel
        </h4>
        <p>
          Drücken Sie auf einer beliebigen Seite <code>?</code>, um die Liste der Tastenkürzel zu sehen.
        </p>

        <hr class="w-100 my-4">

        <h3 id="dateInputs">
          <v-icon
            icon="mdi-calendar"
            class="me-2" />
          Datumsangaben
        </h3>
        <p>
          Die unter der Suchleiste angezeigten Datumsfelder dienen dazu,
          Platzhalterwerte in
          <a
            @click="openView('linkgroups')"
            class="no-decoration cursor-pointer">Links</a> zu füllen.
        </p>
        <p>
          Relative Datumsangaben und optionales Einrasten werden in der
          Splunk-Syntax unterstützt:
        </p>
        <ul class="mb-4">
          <li>
            Beginnen Sie die Zeichenfolge mit einem Plus (+) oder Minus (-), um den Versatz zur
            aktuellen Zeit anzugeben.
          </li>
          <li>
            Geben Sie die Zeitspanne mit einer Zahl und einer Einheit an.
            Die unterstützten Zeiteinheiten sind:
            <ul class="mb-4">
              <li>
                <strong>Sekunde:</strong> s, sec, secs, second, seconds
              </li>
              <li>
                <strong>Minute:</strong> m, min, mins, minute, minutes
              </li>
              <li>
                <strong>Stunde:</strong> h, hr, hrs, hour, hours
              </li>
              <li>
                <strong>Tag:</strong> d, day, days
              </li>
              <li>
                <strong>Woche:</strong> w, week, weeks
              </li>
              <li>
                <strong>Monat:</strong> M, mon, mons, month, months
              </li>
              <li>
                <strong>Quartal:</strong> q, qtr, qtrs, quarter, quarters
              </li>
              <li>
                <strong>Jahr:</strong> y, yr, yrs, year, years
              </li>
            </ul>
          </li>
          <li>
            Geben Sie optional eine Zeiteinheit zum „Einrasten“ an; sie legt fest, auf welchen nächstgelegenen
            oder letzten Zeitpunkt die Zeitspanne abgerundet wird. Trennen Sie die
            Zeitspanne von der Einrast-Zeiteinheit durch ein „@“-Zeichen.
          </li>
        </ul>

        <hr class="w-100 my-4">

        <h3 id="history">
          <v-icon
            icon="mdi-history"
            class="me-2" />
          Verlauf
        </h3>
        <p>
          Die Verlaufsseite listet die ausgeführten Suchen auf, mit Zeit, Indikator, iType,
          Tags, Ansicht, Anzahl der Ergebnisse und der jeweiligen Dauer.
          Sie können eine Suche wiederholen oder aus dem Verlauf löschen.
          Administratoren können den Verlauf aller Benutzer sehen.
        </p>

        <hr class="w-100 my-4">

        <h3 id="stats">
          <v-icon
            icon="mdi-chart-bar"
            class="me-2" />
          Statistik
        </h3>
        <p>
          Die Statistikseite zeigt, wie viele Abfragen jede Integration und jeder iType verarbeitet hat,
          wie viele aus dem Cache oder direkt von der Integration beantwortet wurden,
          wie viele fehlgeschlagen sind und die durchschnittlichen Antwortzeiten der letzten Zeit.
        </p>
      </div> <!-- /general -->

      <!-- integrations -->
      <div v-if="visibleTab === 'integrations'">
        <h3>
          <v-icon
            icon="mdi-key"
            class="me-2" />
          Integrationen
        </h3>
        <p>
          Sie müssen den Abschnitt „Integrationen“ der
          <a
            class="no-decoration"
            href="settings#integrations">Einstellungsseite</a>
          verwenden, um Ihre Integrationen zu konfigurieren.
          Die meisten Integrationen benötigen API-Schlüssel (und manche weitere Angaben), damit sie verwendet werden können.
          Integrationen werden pro Benutzer konfiguriert, nicht pro Cont3xt-Anwendung.
          Deshalb <strong>muss jeder Benutzer seine Integrationseinstellungen anpassen, damit die Anwendung wie vorgesehen funktioniert.</strong>
          Alternativ können Schlüssel global in der Konfigurationsdatei (<code>cont3xt.ini</code>) gesetzt werden.
          In diesem Fall wird die Integration als gemeinsames Konto angezeigt (<v-icon icon="mdi-earth" />).
          Diese Methode wird nicht empfohlen, da manche Integrationen eine maximale Anzahl von API-Anfragen haben
          und diese bei vielen Benutzern schnell aufgebraucht sein könnte.
        </p>
        <p>
          Jede Integration zeigt ihren Status an:
        </p>
        <ul class="mb-4">
          <li><v-icon icon="mdi-key-alert-outline" /> <strong>Schlüssel fehlt</strong> - Benötigt Zugangsdaten, die noch nicht konfiguriert wurden</li>
          <li><v-icon icon="mdi-check-circle" /> <strong>Konfiguriert</strong> - Mit Ihren Zugangsdaten konfiguriert</li>
          <li><v-icon icon="mdi-earth" /> <strong>Gemeinsames Konto</strong> - Von Ihrem Administrator global konfiguriert. Füllen Sie die Einstellungen aus, um stattdessen Ihr eigenes Konto zu verwenden</li>
          <li><v-icon icon="mdi-key-alert" /> <strong>Unvollständiger Schlüssel</strong> - Einige, aber nicht alle Einstellungen für die Zugangsdaten sind ausgefüllt</li>
          <li><v-icon icon="mdi-key-outline" /> <strong>Optionaler Schlüssel</strong> - Funktioniert ohne Zugangsdaten, ein Schlüssel kann aber höhere Limits oder mehr Daten ermöglichen</li>
          <li><v-icon icon="mdi-check" /> <strong>Kein Schlüssel nötig</strong> - Einsatzbereit</li>
          <li><v-icon icon="mdi-cancel" /> <strong>Deaktiviert</strong> - Sie haben diese Integration deaktiviert</li>
          <li><v-icon icon="mdi-lock" /> <strong>Gesperrt</strong> - Von Ihrem Administrator gesperrt (siehe unten)</li>
        </ul>
        <p>
          Klappen Sie eine Integration auf, um ihre Einstellungen auszufüllen.
          Aktivieren Sie das Kontrollkästchen „disabled“, um eine Integration zu deaktivieren.
          Deaktivierte Integrationen erscheinen nicht im Integrationsbereich auf der Cont3xt-Hauptseite,
          und für diese Integrationen werden niemals API-Anfragen gestellt.
        </p>
        <p>
          Mit der Schaltfläche „Rohbearbeitung“ können Sie alle Ihre Integrationseinstellungen auf einmal im INI-Format bearbeiten.
        </p>
        <p>
          Die Home-Schaltfläche (<v-icon icon="mdi-home" />) führt zur Startseite
          der Integration (sofern vorhanden). Das bietet Dokumentation und Orientierung
          für Benutzer, die mit der Integration vielleicht nicht vertraut sind.
        </p>
        <p>
          Über die Suchleiste können Sie Integrationen nach Namen suchen.
        </p>
        <p>
          Ein Administrator kann Integrationen in der Konfigurationsdatei sperren (<v-icon icon="mdi-lock" />).
          Setzen Sie dazu im Abschnitt der Integration <code>locked = true</code>, um die Integration zu sperren.
          Gesperrte Integrationen verwenden die global konfigurierten Einstellungen (siehe <v-icon icon="mdi-earth" /> oben).
          Benutzer können gesperrte Integrationen nicht ändern.
          Zuvor konfigurierte Einstellungen für gesperrte Integrationen werden zugunsten der globalen Konfiguration ignoriert.
        </p>
      </div> <!-- /integrations -->

      <!-- overviews -->
      <div v-if="visibleTab === 'overviews'">
        <!-- this page should be updated if the card format section of descriptions.txt is changed -->
        <h3>
          <v-icon
            class="me-2"
            icon="mdi-file" />
          Übersichten
        </h3>

        <p>Mit Übersichten sehen Sie alle Ihre Lieblingsfelder an einem Ort!</p>

        <p>
          Sie können eine der mitgelieferten Systemvorgaben verwenden oder <a
            class="no-decoration"
            href="settings#overviews">Ihre eigene erstellen</a>!
        </p>

        <p>Die als Standard gewählte Übersicht eines <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />iType</span> wird als Erstes im Kartenbereich angezeigt, wenn eine Suche ausgeführt wird.</p>

        <p>
          Ändern Sie Ihre <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />iType</span>-Standards, indem Sie auf die <v-icon
            icon="mdi-star"
            class="text-warning" />-Symbole klicken, entweder auf der Seite <a
              class="no-decoration"
              href="settings#overviews">Übersichtseinstellungen</a> oder während einer Suche in der
          <v-btn
            size="small"
            color="secondary"
            flat
            disabled>
            <v-icon
              icon="mdi-file"
              class="me-1" /> Übersichtsauswahl <v-icon
                icon="mdi-menu-down"
                class="ms-1" />
          </v-btn>.
        </p>

        <p>Übersichtsfelder erscheinen immer dann, wenn die Integration und die Daten verfügbar sind, die zu ihrer Darstellung nötig sind.</p>
        <hr class="w-100">
        <h5>Vorhandene Felder konfigurieren</h5>
        <p>Geben Sie einfach die Integration an, aus der das Feld stammt, und die Bezeichnung des Feldes.</p>

        <h5>Benutzerdefinierte Felder konfigurieren</h5>
        <p>Setzen Sie den Integrationsnamen und das Feld auf <code>Custom</code>, um ein benutzerdefiniertes Feld zu erstellen. Dadurch öffnet sich ein JSON-Bearbeitungsfeld für die benutzerdefinierte Konfiguration... verwenden Sie das folgende Format:</p>

        <h6>JSON-Format für benutzerdefinierte Felder</h6>
        <ul>
          <li><strong>"label"</strong>: die Feldbezeichnung, die dem Benutzer angezeigt wird</li>
          <li><strong>"field"</strong>: der Pfad (er kann Punkte enthalten) zu den Daten des Feldes; ist er nicht gesetzt, entspricht das Feld <code>"label"</code>. Beim Typ <span class="text-success">"table"</span> ist dies der Pfad zum Objekt-Array.</li>
          <li><strong class="text-secondary">"path"</strong>: Alternative zu field; dies ist der Feldpfad, bereits in ein String-Array zerlegt (z. B. entspricht <code>"field": "foo.bar"</code> dem Wert <code>"path": ["foo", "bar"]</code>)</li>
          <li>
            <strong>"type"</strong>: legt die Art der Darstellung fest, Standard ist <span class="text-success">"string"</span>
            <ul>
              <li><span class="text-success">"string"</span>: Darstellung als normale Zeichenfolge</li>
              <li><span class="text-success">"url"</span>: eine URL, die anklickbar gemacht werden soll</li>
              <li><span class="text-success">"externalLink"</span>: eine Schaltfläche, die zu einem externen Link führt</li>
              <li><span class="text-success">"table"</span>: die Eigenschaft <code>"field"</code> verweist auf ein Array von Objekten; dafür ist eine Eigenschaft <code>"fields"</code> erforderlich</li>
              <li><span class="text-success">"array"</span>: die Eigenschaft <code>"field"</code> verweist auf ein Array; ein Element pro Zeile, sofern <code>"join"</code> nicht true ist</li>
              <li><span class="text-success">"json"</span>: rohes JSON anzeigen</li>
              <li><span class="text-success">"date"</span>: ein Datumswert</li>
              <li><span class="text-success">"ms"</span>: ein Zeitwert in Millisekunden</li>
              <li><span class="text-success">"seconds"</span>: ein Zeitwert in Sekunden</li>
              <li><span class="text-success">"dnsRecords"</span>: Darstellung von DNS-Einträgen außer A/AAAA (zur Verwendung mit der DNS-Integration; siehe unten unter <i>Beispiele</i>)</li>
            </ul>
          </li>
          <li>
            <strong>"fields"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: die Liste der Felder, für die Spalten erstellt werden, im selben Format wie dieses
          </li>
          <li><strong>"defang"</strong>: bei true wird die Zeichenfolge entschärft (defang): "http" wird zu "hXXp" und "." zu "[.]"</li>
          <li>
            <strong>"pivot"</strong> <c3-badge variant="primary">
              element-of: table
            </c3-badge>: bei true wird dieses Feld in das Aktionsmenü des Tabelleneintrags aufgenommen, sodass Sie die Abfrage damit ersetzen können
          </li>
          <li>
            <strong>"join"</strong> <c3-badge variant="success">
              type: array
            </c3-badge>: Darstellung in einer Zeile mit diesem Wert als Trennzeichen (z. B. <code>", "</code>)
          </li>
          <li>
            <strong>"fieldRoot"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: der Pfad (er kann Punkte enthalten) von jedem Objekt im Array zum gewünschten Feld. Bildet praktisch das Wurzel-Array von Objekten auf ein Array von Werten/Unterobjekten ab.
          </li>
          <li>
            <strong class="text-secondary">"fieldRootPath"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: Alternative zu fieldRoot; dies ist der fieldRoot-Pfad, bereits in ein String-Array zerlegt (z. B. entspricht <code>"fieldRoot": "foo.bar"</code> dem Wert <code>"fieldRootPath": ["foo", "bar"]</code>)
          </li>
          <li>
            <strong>"filterEmpty"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: entfernt bei true leere Zeilen/Elemente (nullish & leere Zeichenfolge/leeres Array) (Standard ist true)
          </li>
          <li>
            <strong>"defaultSortField"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: sortiert die Zeilen nach diesem Feld
          </li>
          <li>
            <strong>"defaultSortDirection"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: sortiert die Zeilen zusammen mit <code>"defaultSortField"</code> in dieser Richtung (<code>"asc"</code> oder <code>"desc"</code>)
          </li>
          <li>
            <strong>"altText"</strong> <c3-badge variant="success">
              type: externalLink
            </c3-badge>: optionaler Text, der im Tooltip anstelle der URL angezeigt wird
          </li>
          <li>
            <strong>"noSearch"</strong> <c3-badge variant="primary">
              element-of: table
            </c3-badge>: boolescher Wert, der die Durchsuchbarkeit einer Spalte abschaltet, Standard false (aber true für Typen <span class="text-success">"externalLink"</span>)
          </li>
          <li><strong>"postProcess"</strong>: Array von <span class="text-info cursor-help"><html-tooltip :html="postProcessorTip" />postProcessors</span>, die den Datenwert verändern</li>
        </ul>
        <h6>JSON-Kurzform für benutzerdefinierte Felder</h6>
        <p>Statt eines Objekts können Sie eine einzelne Zeichenfolge angeben, die sowohl als <code>"label"</code> als auch als <code>"field"</code> verwendet wird.</p>

        <p class="ma-0">
          somit ist
        </p>
        <textarea
          class="w-50"
          :value="overviewShorthandExample"
          :disabled="true"
          size="sm"
          rows="1" />
        <p class="ma-0">
          gleichbedeutend mit:
        </p>
        <textarea
          class="w-50"
          :value="JSON.stringify(overviewShorthandExampleExpanded, undefined, 2)"
          :disabled="true"
          size="sm"
          rows="4" />

        <hr class="w-100">
        <h6>Beispiele</h6>

        <p>Hier sind einige Feldkonfigurationen als Anregung!</p>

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
          Linkgruppen
        </h3>
        <p>
          Erstellen Sie Links, um in andere Werkzeuge zu wechseln!
          Linkgruppen können auf der Einstellungsseite konfiguriert werden und
          werden rechts neben den Cont3xt-Ergebnissen angezeigt.
        </p>
        <p class="mb-0">
          Verwenden Sie in Ihren Links Platzhalterwerte, die mit
          den Daten aus den Cont3xt-Ergebnissen gefüllt werden. Wenn Sie die
          <a
            @click="openView('general')"
            class="no-decoration cursor-pointer">Datumsfelder</a>
          ändern, ändern sich auch die Datumsplatzhalter in den Links.
        </p>
        <dl class="dl-horizontal">
          <dt>${indicator}</dt>
          <dd>Ihre Suchabfrage (eine Entschärfung wird rückgängig gemacht)</dd>
          <dt>${type}</dt>
          <dd>Der Suchtyp (ip, url usw.)</dd>
          <dt>${numDays}</dt>
          <dd>Die Anzahl der Tage zwischen den Eingaben „Start“ und „Ende“</dd>
          <dt>${numHours}</dt>
          <dd>Die Anzahl der Stunden zwischen den Eingaben „Start“ und „Ende“</dd>
          <dt>${endTS}</dt>
          <dd>Der Zeitstempel des Enddatums aus der Eingabe „Ende“ (YYYY-MM-DDTHH:mm:ssZ)</dd>
          <dt>${startTS}</dt>
          <dd>Der Zeitstempel des Startdatums aus der Eingabe „Start“ (YYYY-MM-DDTHH:mm:ssZ)</dd>
          <dt>${endDate}</dt>
          <dd>Das Enddatum aus der Eingabe „Ende“ (YYYY-MM-DD)</dd>
          <dt>${startDate}</dt>
          <dd>Das Startdatum aus der Eingabe „Start“ (YYYY-MM-DD)</dd>
          <dt>${endEpoch}</dt>
          <dd>Der Zeitstempel des Enddatums seit der Epoche (in Sekunden) aus der Eingabe „Ende“</dd>
          <dt>${startEpoch}</dt>
          <dd>Der Zeitstempel des Startdatums seit der Epoche (in Sekunden) aus der Eingabe „Start“</dd>
          <dt>${endSplunk}</dt>
          <dd>Der Zeitstempel des Enddatums aus der Eingabe „Ende“ (MM/DD/YYYY:HH:mm:ss)</dd>
          <dt>${startSplunk}</dt>
          <dd>Der Zeitstempel des Startdatums aus der Eingabe „Start“ (MM/DD/YYYY:HH:mm:ss)</dd>
          <dt>${start|end, ...}</dt>
          <dd>
            Sie können Datumsangaben in Links formatieren. Verwenden Sie <code>start</code> oder <code>end</code>, um das Datum zu formatieren. <strong>(siehe JSON-Regeln unten)</strong>
            <p class="m-0">
              <strong class="text-info">format</strong>
              Das gewünschte Datumsformat, in der Zeitzone Ihres Browsers. Standard ist "YYYY-MM-DD"
            </p>
            <p class="m-0">
              <strong class="text-info">timeSnap</strong>
              Optionaler Zeitversatz, um Datum/Uhrzeit relativ anzupassen. Standard ist leer. (z. B. "+1d" für 1 Tag später, "-1w" für 1 Woche früher usw.)
            </p>
            <p class="m-0">
              <strong>Beispiele (Browser in UTC):</strong>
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
              Sie können in Links Arrays von Werten erzeugen. Arrays sind etwas Besonderes und lassen sich umfangreich anpassen.
              <ul class="ma-0">
                <li>Verwenden Sie keine Leerzeichen im JSON der Array-Optionen</li>
                <li>Maskieren Sie doppelte Anführungszeichen mit einem Backslash <code>\"</code></li>
                <li>Maskieren Sie Backslashes mit einem Backslash <code>\\</code></li>
                <li>JSON-Schlüssel müssen in doppelten Anführungszeichen stehen</li>
                <li>JSON-Werte müssen in doppelten Anführungszeichen stehen</li>
                <li>JSON-Werte müssen Zeichenfolgen sein</li>
                <li>JSON-Werte müssen durch Kommas getrennt sein</li>
                <li>Zwischen dem Schlüsselwort <code>array</code> und dem JSON der Array-Optionen muss ein Komma (<code>,</code>) stehen</li>
                <li>Kann das JSON der Array-Optionen nicht geparst werden, wird der Platzhalter aus dem Link entfernt. Öffnen Sie die Entwicklerkonsole des Browsers, um genau zu sehen, an welcher Stelle das JSON nicht geparst werden kann.</li>
              </ul>
            </div>
            <p class="ma-0">
              <strong class="text-info">iType<sup>*</sup></strong>
              Welche iType-Werte in das Array aufgenommen werden. ERFORDERLICH (ip, domain, url, email, hash, phone, text)
            </p>
            <p class="ma-0">
              <strong class="text-info">include</strong>
              "all" oder "top". "all" = alle Werte des angegebenen iType. "top" = Werte der obersten Ebene des angegebenen iType. Standard ist "all"
            </p>
            <p class="ma-0">
              <strong class="text-info">sep</strong>
              Trennzeichen zwischen den Werten. Standard ist ein Komma (",")
            </p>
            <p class="ma-0">
              <strong class="text-info">quote</strong>
              Anführungszeichen, das die Werte umschließt. Standard ist keines ("")
            </p>
            <p class="ma-0">
              <strong>Beispiele:</strong>
              <br>
              <code>${array,{"iType":"ip"}}</code> = 10.0.0.1,10.0.0.2,10.0.0.3
              <br>
              <code>${array,{"iType":"ip","include":"top","sep":" OR ","quote":"\""}}</code> = "10.0.0.1" OR "10.0.0.2"
              <br>
              <code>${array,{"iType":"domain","include":"all","sep":"|","quote":"'"}}</code> = 'example.com'|'test.org'|'arkime.com'
            </p>
          </dd>
        </dl>

        <h5>JSON-Regeln</h5>
        <p class="mb-0">
          Mit JSON werden die Datums- und Array-Optionen in den Links formatiert.
          Das JSON muss gültig sein und diese Regeln einhalten:
        </p>
        <ul>
          <li>Verwenden Sie keine Leerzeichen im JSON der Array-Optionen</li>
          <li>Maskieren Sie doppelte Anführungszeichen mit einem Backslash <code>\"</code></li>
          <li>Maskieren Sie Backslashes mit einem Backslash <code>\\</code></li>
          <li>JSON-Schlüssel müssen in doppelten Anführungszeichen stehen</li>
          <li>JSON-Werte müssen in doppelten Anführungszeichen stehen</li>
          <li>JSON-Werte müssen Zeichenfolgen sein</li>
          <li>JSON-Werte müssen durch Kommas getrennt sein</li>
          <li>Zwischen dem Schlüsselwort <code>array</code> und dem JSON der Array-Optionen muss ein Komma (<code>,</code>) stehen</li>
          <li>Kann das JSON der Array-Optionen nicht geparst werden, wird der Platzhalter aus dem Link entfernt. Öffnen Sie die Entwicklerkonsole des Browsers, um genau zu sehen, an welcher Stelle das JSON nicht geparst werden kann.</li>
        </ul>

        <h5>Beispiele</h5>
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
  name: 'Cont3xtHelpDe',
  mixins: [helpPage],
  data () {
    return {
      tabTitles: {
        general: 'Allgemein',
        integrations: 'Integrationen',
        overviews: 'Übersichten',
        linkgroups: 'Linkgruppen'
      },
      itypeTip: 'Indikatortyp (<code>domain</code>, <code>ip</code>, <code>url</code>, <code>email</code>, <code>phone</code>, <code>hash</code> oder <code>text</code>)',
      postProcessorTip: 'Weitere Informationen finden Sie in <code>cont3xt/descriptions.txt</code> im <a class="no-decoration" href="https://github.com/arkime/arkime">GitHub-Repository von Arkime</a>',
      // one for each of the examples in helpPage.js, in the same order
      exampleDescriptions: [
        'DNS-Einträge',
        'Array der Shodan-Tags',
        'Link zum URL-Scan-Bericht',
        'Tabelle der Censys-Dienste'
      ]
    };
  }
};
</script>
