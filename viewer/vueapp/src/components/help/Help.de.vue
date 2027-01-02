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
        Über Arkime
      </h3>
      <p class="lead">
        <strong>
          Arkime ist ein hochskalierbares Open-Source-System zur vollständigen Paketerfassung,
          Indizierung und Speicherung in einer Datenbank.
        </strong>
      </p>
      <p class="lead">
        Arkime ergänzt Ihre vorhandene Sicherheitsinfrastruktur, indem es Netzwerkverkehr im
        Standard-PCAP-Format speichert und indiziert und zugleich einen schnellen,
        indizierten Zugriff darauf bietet. Arkime verfügt über eine intuitive Benutzeroberfläche, die
        die Analysezeit bei vermuteten Vorfällen verkürzt.
        Arkime soll Intrusion-Detection-Systeme (IDS) nicht ersetzen, sondern mit ihnen zusammenarbeiten, um ein vollständigeres Bild des Netzwerkverkehrs zu liefern.
      </p>

      <hr>

      <!-- LINKS -->
      <h3 id="links">
        <v-icon icon="mdi-link" />&nbsp;
        Links
      </h3>
      <v-row>
        <v-col
          cols="12"
          sm="12">
          <a href="https://arkime.com"><v-icon
            icon="mdi-home"
            class="mr-1" />Arkime-Startseite</a> |
          <a href="https://arkime.com/faq"><v-icon
            icon="mdi-frequently-asked-questions"
            class="mr-1" />FAQ</a> |
          <a href="https://arkime.com/learn"><v-icon
            icon="mdi-book-open-variant"
            class="mr-1" />Dokumentation</a> |
          <a href="https://github.com/arkime/arkime"><v-icon
            icon="mdi-github"
            class="mr-1" />GitHub</a> |
          <a href="https://slackinvite.arkime.com/"><v-icon
            icon="mdi-slack"
            class="mr-1" />Auf Slack mitmachen</a> |
          <a href="https://arkime.com/sponsor"><v-icon
            icon="mdi-heart-outline"
            class="mr-1" />Arkime unterstützen</a>
        </v-col>
      </v-row>

      <hr>

      <!-- CREDITS -->
      <h3 id="credits">
        <v-icon icon="mdi-license" />&nbsp;
        Lizenzhinweise
      </h3>
      <p>
        Arkime steht unter der
        <a href="https://github.com/arkime/arkime/blob/main/LICENSE">Apache License 2.0</a>
        und baut auf vielen anderen Open-Source-Projekten auf.
        Deren Lizenzen sind in den
        <a :href="`${releaseDownloadUrl}/NOTICE.txt`">Hinweisen zu Drittanbietern</a>
        und in der
        <a :href="`${releaseDownloadUrl}/arkime-sbom.cdx.json`">Software-Stückliste (SBOM)</a>
        für diese Version (<a :href="releaseUrl">{{ releaseTag }}</a>) aufgeführt.
      </p>
      <p>
        Die Registerkarte „Shark“ der Sitzung führt tshark aus <a href="https://www.wireshark.org">Wireshark</a> aus,
        ein eigenständiges Programm, das unter der GPL-2.0-or-later lizenziert ist.
        Arkime ist nicht gegen tshark gelinkt.
        Die Arkime-Pakete (rpm, deb, apk, pkg, ...) enthalten es nicht; tshark stammt aus dem Betriebssystem oder aus dem optionalen
        Paket tshark-arkime, das das Arkime-Projekt aus unverändertem Wireshark-Quellcode baut.
        Die Docker-Images von Arkime enthalten tshark-arkime.
        Wireshark ist eine eingetragene Marke der Wireshark Foundation; Arkime steht in keiner Verbindung zu ihr.
      </p>
      <p v-if="tshark.admin && tshark.path">
        <v-icon
          icon="mdi-check-circle"
          color="success" />
        Dieser Viewer führt tshark {{ tshark.version }} aus <code>{{ tshark.path }}</code> aus.
        Arkime akzeptiert tshark {{ tsharkMinText }}, ältere Versionen werden wegen fehlender Sicherheitskorrekturen übersprungen.
      </p>
      <v-alert
        v-else-if="tshark.admin"
        type="warning"
        variant="tonal"
        density="compact"
        class="mb-4">
        <strong>Es wurde kein verwendbares tshark gefunden, daher ist die Registerkarte „Shark“ ausgeblendet.</strong>
        Installieren Sie tshark {{ tsharkMinText }}, zum Beispiel das Paket tshark-arkime, das es unter
        <code>/opt/arkime/bin/tshark</code> ablegt.
        Liegt es an einem anderen Ort, setzen Sie
        <a href="https://arkime.com/settings#tsharkPath"><code>tsharkPath</code></a>
        in der Konfiguration des Viewers auf diesen Pfad und starten Sie den Viewer anschließend neu.
        <div v-if="tshark.searched?.length">
          Gesucht in: <code>{{ tshark.searched.join(', ') }}</code>
        </div>
        <div
          v-for="reason in tshark.skipped"
          :key="reason">
          Übersprungen: {{ reason }}
        </div>
      </v-alert>
      <p>
        Die Registerkarte „Pakete“ kann Pakete in <a href="https://github.com/gchq/CyberChef">CyberChef</a> öffnen,
        das mit Arkime ausgeliefert wird und unter der Apache License 2.0 lizenziert ist.
      </p>
      <p>
        Andere Produktnamen wie Suricata, Zeek, OpenSearch, Elasticsearch, ClickHouse, PostgreSQL und SQLite
        können Marken ihrer jeweiligen Inhaber sein; ihre Verwendung bedeutet keine Verbindung oder Billigung.
      </p>

      <hr>

      <!-- NAVIGATION -->
      <h3 id="navigation">
        <v-icon icon="mdi-compass-outline" />&nbsp;
        Navigation
      </h3>
      <p>
        Die Navigationsleiste oben auf jeder Seite verlinkt die Seiten Arkime, Sitzungen, SPI-Ansicht, SPI-Grafik,
        Jagd, Erkennungen und Featherprint.
        Die übrigen Seiten befinden sich im Menü „System“, dem letzten nach diesen Links, und im Benutzermenü auf der rechten Seite der Leiste.
        Einige Einträge erscheinen nur, wenn Sie Zugriff darauf haben:
        Jagd erfordert die Berechtigung zur Paketsuche, Erkennungen, Featherprint, Dateien und Statistik können pro Benutzer ausgeblendet werden,
        und Hochladen erscheint nur, wenn der Administrator einen Upload-Befehl konfiguriert hat und Sie eine Upload-Rolle besitzen.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-help-circle" /> Hilfe</dt>
        <dd>Das Eulen-Logo und die Hilfe-Schaltfläche öffnen diese Hilfeseite im Abschnitt zu der Seite, auf der Sie sich gerade befinden.</dd>
        <dt>System</dt>
        <dd>
          Das Menü „System“ enthält die Seiten Dateien, Statistik und Hochladen
          sowie unter „Verwaltung“ die Seiten Benutzer, Rollen, Banner, Datenbank, Featherprint und Konfiguration anzeigen.
          Es erscheint nur, wenn Sie mindestens eine davon verwenden dürfen.
          Siehe den <a
            href="help#admin"
            class="no-decoration">Abschnitt „Verwaltung“</a>.
        </dd>
        <dt>Version</dt>
        <dd>Bewegen Sie den Mauszeiger darüber, um Build-Informationen zu sehen und zu prüfen, ob eine neuere Arkime-Version verfügbar ist.</dd>
        <dt><v-icon icon="mdi-account-circle" /> Benutzermenü</dt>
        <dd>Enthält die Seiten Einstellungen und Verlauf sowie die Sprachauswahl, mit der Sie die Sprache der Benutzeroberfläche ändern. Die gewählte Sprache wird in diesem Browser gespeichert.</dd>
        <dt><v-icon icon="mdi-information" /> App-Info</dt>
        <dd>Eingefärbt nach dem Zustand der Datenbank. Bewegen Sie den Mauszeiger darüber, um Ihren Benutzer sowie Version und Status der Datenbank zu sehen.</dd>
        <dt><v-icon icon="mdi-chevron-up-circle" /> Symbolleisten</dt>
        <dd>Blendet die Suchleiste, die Symbolleisten, den Graphen und die Karte auf der aktuellen Seite aus (oder ein), damit Sie mehr Platz haben.</dd>
        <dt>Fußzeile</dt>
        <dd>Zeigt, wie lange die langsamste Abfrage der letzten Suche oder Aktualisierung gedauert hat. Klicken Sie darauf, um die Dauer jeder einzelnen Abfrage zu sehen.</dd>
        <dt><v-icon icon="mdi-lightbulb-on-outline" /> Hilfehinweise</dt>
        <dd>
          Eine Karte in der linken unteren Ecke mit Tipps zu der Seite, auf der Sie sich befinden, und Links zu dieser Seite.
          Mit den Pfeilen blättern Sie durch die Tipps.
          <v-icon icon="mdi-close" /> blendet sie bis zum nächsten Laden der Seite aus,
          „Schließen“ zeigt die jeweilige Nachricht nie wieder an, und „Alle verwerfen“ zeigt keine dieser Nachrichten je wieder an.
        </dd>
      </dl>

      <hr>

      <!-- SEARCH BAR -->
      <h3 id="search">
        <v-icon icon="mdi-magnify" />&nbsp;
        Suchleiste
      </h3>
      <div>
        <p>
          Die Seiten Arkime, Sitzungen, SPI-Ansicht, SPI-Grafik und Jagd teilen sich eine Suchleiste oben auf der Seite.
          Arkime verwendet zum Erstellen von Suchen eine einfache Abfragesprache, die unten beschrieben wird.
          Andere Seiten haben ihre eigenen Filterfelder.
        </p>
        <h6 id="searchControls">
          <v-icon icon="mdi-magnify" />&nbsp;
          Bedienelemente der Suchleiste
        </h6>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-magnify" /> Suchausdruck</dt>
          <dd>
            Geben Sie Ihre Abfrage ein und drücken Sie die Eingabetaste oder klicken Sie auf „Suchen“.
            Während der Eingabe erscheinen Vorschläge für Feldnamen (die zuletzt von Ihnen verwendeten Felder stehen zuerst und sind mit <v-icon icon="mdi-history" /> markiert),
            Operatoren, Werte aus der Datenbank (ab zwei Zeichen), <code>EXISTS!</code>, Ländercodes, Ansichtsnamen und <code>$shortcuts</code>.
            Mit den Pfeiltasten nach oben und unten bewegen Sie sich durch die Vorschläge, Tab oder die Eingabetaste wählt einen aus, und Esc schließt die Liste.
          </dd>
          <dt><v-icon icon="mdi-arrow-expand" /> Erweitern</dt>
          <dd>Öffnet einen großen Textbereich zum Bearbeiten eines langen Suchausdrucks.</dd>
          <dt><v-icon icon="mdi-content-save" /> Speichern</dt>
          <dd>Speichert den Suchausdruck als neue <a href="help#views">Ansicht</a>.</dd>
          <dt><v-icon icon="mdi-close" /> Leeren</dt>
          <dd>Leert den Suchausdruck.</dd>
          <dt><v-icon icon="mdi-clock-outline" /> Zeitbereich</dt>
          <dd>Öffnet die Zeitsteuerung. Siehe <a href="help#timebounding">Zeitbereich</a>.</dd>
          <dt><v-icon icon="mdi-database" /> Cluster</dt>
          <dd>Nur in einem Multi-Viewer. Legt fest, welche Cluster durchsucht werden. Die Seite „Jagd“ kann jeweils nur einen Cluster durchsuchen.</dd>
          <dt><v-icon icon="mdi-eye" /> Ansichten</dt>
          <dd>Wendet Ansichten an, erstellt und bearbeitet sie. Siehe <a href="help#views">Ansichten</a>.</dd>
          <dt><v-icon icon="mdi-menu-down" /> Aktionen</dt>
          <dd>Nur auf der Seite „Sitzungen“. Exportiert, taggt, entfernt oder sendet Sitzungen. Siehe <a href="help#actions">Aktionen</a>.</dd>
          <dt><v-icon icon="mdi-cog" /> Visualisierungen</dt>
          <dd>
            Nur bei Sitzungen und SPI-Ansicht.
            „Graph und Karte anheften“ hält den Graphen und die Karte (und bei Sitzungen auch die Spaltenüberschriften) beim Scrollen oben auf der Seite.
            „Graph und Karte ausblenden“ ruft sie nicht mehr ab, was große Abfragen beschleunigt.
            Ist der Zeitbereich länger als der, für den Ihr Cluster standardmäßig Graphen abruft, wird die Schaltfläche zu „Viz-Daten abrufen“;
            damit rufen Sie den Graphen für diese Abfrage, für diese Browsersitzung oder immer in diesem Browser ab.
          </dd>
        </dl>
        <h6 id="basic">
          <v-icon icon="mdi-magnify" />&nbsp;
          Einfache Abfrage
        </h6>
        <p>
          Suchen bestehen aus Feldnamen, Operatoren und Werten.
          Das wird manchmal auch als Suchausdruck bezeichnet (z. B. <code>ip.src == 1.2.3.4</code>).
        </p>
        <dl class="dl-horizontal">
          <dt>Felder</dt>
          <dd>
            Die <a
              href="help#fields"
              class="no-decoration">Tabelle unten</a> listet alle unterstützten Felder und Operatoren auf.
          </dd>
          <dt>Gruppierung</dt>
          <dd>Mit Klammern können Sie Suchbegriffe gruppieren (z. B. <code>field1==value1 &amp;&amp; (field2==value2 || field3==value3)</code>).</dd>
          <dt>Logische Operatoren</dt>
          <dd>Verknüpfen Sie Suchbegriffe mit UND (&amp;&amp;) und ODER (||). Negieren Sie einen Begriff oder eine Gruppe mit <code>!</code> (z. B. <code>!(ip.dst == 10.0.0.0/8)</code>).</dd>
          <dt>ODER-Listenabfragen</dt>
          <dd>Suchen Sie nach EINEM BELIEBIGEN der aufgelisteten Werte in einem Feld, indem Sie eckige Klammern und kommagetrennte Werte verwenden (z. B. <code>field==[value1,value2,value3]</code>).</dd>
          <dt>UND-Listenabfragen</dt>
          <dd>Suchen Sie nach ALLEN aufgelisteten Werten in einem Feld, indem Sie umgekehrte eckige Klammern verwenden (z. B. <code>field==]value1,value2,value3[</code>).</dd>
        </dl>
      </div>
      <div>
        <h6 id="timebounding">
          <v-icon icon="mdi-clock-outline" />&nbsp;
          Zeitbereich
        </h6>
        <p>
          Alle Abfragen benötigen eine Start- und eine Endzeit.
          Klicken Sie auf die Zeit-Schaltfläche ( <v-icon icon="mdi-clock-outline" /> ), die den aktuellen Bereich anzeigt, etwa „Letzte Stunde“, um die Zeitsteuerung zu öffnen:
        </p>
        <dl class="dl-horizontal">
          <dt>Voreinstellungen</dt>
          <dd>
            Relative Bereiche von 15 Minuten bis 1 Jahr sowie „Alle (vorsichtig)“.
            Die Auswahl eines Bereichs startet sofort die Suche, und ein relativer Bereich wird bei jeder neuen Suche neu berechnet.
            Voreinstellungen, die länger als Ihr Abfragezeitlimit sind, werden nicht angezeigt.
          </dd>
          <dt>Start / Ende</dt>
          <dd>
            Geben Sie eine exakte Zeit als <code>YYYY/MM/DD HH:mm:ss</code> ein oder verwenden Sie die Kalender- und Zeitauswahl.
            ISO-8601-Zeiten und eine nachgestellte Zeitzone (<code>Z</code>, <code>+02:00</code>, <code>EDT</code>, <code>America/New_York</code>) werden akzeptiert.
            Die Schaltflächen <v-icon icon="mdi-skip-previous" /> und <v-icon icon="mdi-skip-next" /> springen zum Anfang oder Ende eines Tages.
            Exakte Zeiten werden wirksam, wenn Sie auf „Suchen“ klicken.
          </dd>
          <dt>Begrenzung</dt>
          <dd>Wie Sitzungen mit dem Zeitbereich abgeglichen werden, siehe unten.</dd>
          <dt>Intervall</dt>
          <dd>
            Wie viel Zeit jeder Balken oder Punkt in den Graphen darstellt: Auto, Sekunden, Minuten, Stunden, Tage oder Wochen.
            Auto wählt die Bucket-Größe anhand des Zeitbereichs.
          </dd>
        </dl>
        <p>
          Da jede Sitzung ein erstes Paket, ein letztes Paket und einen Datenbank-Zeitstempel hat, bietet Arkime
          eine Auswahl, wie Sitzungen abgeglichen werden:
        </p>
        <dl class="dl-horizontal">
          <dt>Erstes Paket</dt>
          <dd>Der Zeitstempel des ersten Pakets, das für die Sitzung empfangen wurde.</dd>
          <dt>Letztes Paket</dt>
          <dd>Der Zeitstempel des letzten Pakets, das für die Sitzung empfangen wurde. Dies ist die Standardeinstellung.</dd>
          <dt>Begrenzt</dt>
          <dd>Sowohl der Zeitstempel des ersten als auch der des letzten Pakets der Sitzung müssen innerhalb des Zeitfensters liegen.</dd>
          <dt>Sitzungsüberschneidungen</dt>
          <dd>Der Zeitstempel des ersten Pakets muss vor dem Ende des Zeitfensters liegen UND der Zeitstempel des letzten Pakets muss nach dem Beginn des Zeitfensters liegen.</dd>
          <dt>Datenbank</dt>
          <dd>Der Zeitstempel, zu dem die Sitzung in die Datenbank geschrieben wurde.  Dies kann bis zu mehrere Minuten NACH dem Empfang des letzten Pakets sein.</dd>
        </dl>
      </div>
      <div>
        <h6 id="stringSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Zeichenfolgensuche
        </h6>
        <p>
          In Arkime sind Zeichenfolgenfelder etwas Besonderes, da sie auf mehrere verschiedene Arten durchsucht werden können.
          Beim Indizieren der Felder wird ihre Groß-/Kleinschreibung je nach Feld normalisiert oder nicht; das ist in der
          <a
            href="help#fields"
            class="no-decoration">Feldtabelle unten</a> dokumentiert.
          Es gibt folgende Arten der Zeichenfolgensuche:
        </p>
        <dl class="dl-horizontal">
          <dt>Platzhalter</dt>
          <dd>
            Enthält ein Ausdruck ein <code>*</code>, wird davon ausgegangen, dass eine
            Platzhaltersuche gemeint ist. Unterstützte Platzhalter sind <code>*</code>, das
            auf jede beliebige Zeichenfolge passt (auch auf die leere), und
            <code>?</code>, das auf genau ein beliebiges Zeichen passt. Die Platzhalterabfrage
            wird auf die vollständigen Textzeichenfolgen angewendet, nach der Normalisierung der
            Groß-/Kleinschreibung, sofern diese für das Feld aktiviert ist. Zum Beispiel findet
            <code>http.uri == "www.f*k.com"</code> eine http.uri-Zeichenfolge,
            die entweder www.fork.com oder www.frack.com enthält.
          </dd>
          <dt>Regex</dt>
          <dd>
            Eine Regex-Abfrage muss von Schrägstrichen umschlossen sein und ist immer
            verankert. Das bedeutet, dass Sie fast immer ein führendes
            und ein abschließendes <code>.*</code> in Ihre Regex-Abfrage aufnehmen sollten. Die Regex-Abfrage
            wird auf die vollständigen Textzeichenfolgen angewendet, nach der Normalisierung der Groß-/Kleinschreibung (sofern aktiviert) für das Feld.
            Zum Beispiel <code>http.uri == /.*www\.f.*k\.com.*/</code>. Verwendet wird die
            Regex-Implementierung von Lucene, die die meisten PCRE-Funktionen nicht unterstützt.
            Sehen Sie sich die ES-Anleitung zur <a href="https://www.elastic.co/guide/en/elasticsearch/reference/current/regexp-syntax.html">Regexp-Syntax</a> an.
          </dd>
          <dt>ODER-Listen</dt>
          <dd>
            In Arkime dienen ODER-Listen als Kurzschreibweise für mehrere ODER-Abfragen.
            Eine Liste, die Platzhalter- oder Regex-Zeichenfolgen enthält, wird als Platzhalter/Regex verarbeitet.
            Verwenden Sie zum Beispiel statt <code>(protocols == http || protocols == s*)</code> einfach <code>protocols == [http,s*]</code>.
            Diese Abfrage sucht nach allen Sitzungen, deren Feld protocols entweder genau den Wert „http“ ODER Werte enthält, die mit „s“ beginnen.
            Eine ODER-Liste kann vom System oft schneller verarbeitet werden als <code>||</code>.
          </dd>
          <dt>UND-Listen</dt>
          <dd>
            In Arkime dienen UND-Listen als Kurzschreibweise für mehrere UND-Abfragen.
            Eine Liste, die Platzhalter- oder Regex-Zeichenfolgen enthält, wird als Platzhalter/Regex verarbeitet.
            Verwenden Sie zum Beispiel statt <code>(protocols == http &amp;&amp; protocols == s*)</code> einfach <code>protocols == ]http,s*[</code>.
            Diese Abfrage sucht nach allen Sitzungen, deren Feld protocols sowohl genau den Wert „http“ ALS AUCH einen Wert enthält, der mit „s“ beginnt.
            Eine UND-Liste kann vom System oft schneller verarbeitet werden als <code>&amp;&amp;</code>.
          </dd>
        </dl>
        <h6 id="ipSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          IP-Suche
        </h6>
        <p>
          Die IP-Suche ist sehr flexibel und kann mit der vollständigen IP-Adresse,
          einer teilweisen IP-Adresse oder in CIDR-Schreibweise erfolgen. Bei Feldern,
          die eine Portnummer enthalten, können Sie jeder dieser IP-Schreibweisen
          einen Doppelpunkt (ip4) oder Punkt (ip6) und dann die Portnummer folgen lassen, um eine Abfrage weiter einzugrenzen. Ports sind außerdem
          eigenständig durchsuchbar und können direkt gesucht werden. Zum Beispiel:
          <code>ip == 1.2.3.0/24:80</code>. Diese Abfrage sucht nach allen Sitzungen, die eine IP-Adresse im CIDR-Bereich 1.2.3.0/24 enthalten und in denen außerdem Port 80 verwendet wird.
          Eine IP-Suche ist auch mit einer Liste von IPs in gemischten Schreibweisen möglich, sowohl ODER-Listen als auch UND-Listen werden unterstützt: <code>ip == [1.2.3.4,5.6.7.8,1.3.0.0/16]</code>
          Wenn Sie nur IPv4- oder nur IPv6-Verkehr finden möchten, können Sie mit diesen Token suchen: <code>ip.src == ipv6</code>
        </p>
        <h6 id="numericSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Numerische Suche
        </h6>
        <p>
          Numerische Felder unterstützen neben den Standardabfragen „gleich“ und „ungleich“
          auch einfache Bereichsoperatoren. Um zum Beispiel Ereignisse anzuzeigen, bei denen weniger als 10000 Bytes übertragen wurden,
          verwenden Sie diese Abfrage: <code>bytes &lt;= 10000</code>.
          Numerische Felder unterstützen außerdem ODER-Listen und UND-Listen. Zum Beispiel <code>port == [80,443,23]</code>
        </p>
        <h6 id="dateSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Datumssuche
        </h6>
        <p>
          Datumsfelder unterstützen neben den Standardabfragen „gleich“ und „ungleich“
          auch einfache Bereichsoperatoren. Zum Beispiel: <code>starttime == "2004/07/31 05:33:41"</code>.
          Sie unterstützen außerdem ODER-Listen und UND-Listen für einfache ODER-/UND-Abfragen. Zum Beispiel:
          <code>stoptime == ["2004/07/31 05:33:41","2004/07/31 06:33:41"]</code>.
          Meist ist es jedoch deutlich einfacher, die Steuerung für den
          <a
            href="help#timebounding"
            class="no-decoration">Zeitbereich</a>
          in der Suchleiste zu verwenden.
          <strong>WICHTIG</strong>: Die Verwendung von starttime oder stoptime ändert <strong>NICHT</strong>
          den gesamten <a
            href="help#timebounding"
            class="no-decoration">Zeitbereich</a>
          der Abfrage.
          Schließlich werden relative Datumsangaben und optionales Einrasten in der
          Splunk-Syntax unterstützt:
        </p>
        <ul>
          <li>
            Beginnen Sie die Zeichenfolge mit einem Plus (+) oder Minus (-), um den Versatz zur
            aktuellen Zeit anzugeben.
          </li>
          <li>
            Geben Sie die Zeitspanne mit einer Zahl und einer Einheit an.
            Die unterstützten Zeiteinheiten sind:
            <ul>
              <li>
                <strong>Sekunde:</strong> s, sec, secs, second, seconds
              </li>
              <li>
                <strong>Minute:</strong> m, min, minute, minutes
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
                <strong>Monat:</strong> mon, month, months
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
        <h6 id="fieldExistsSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Suche nach vorhandenen Feldern
        </h6>
        <p>
          Ob ein Feld in der Sitzung gesetzt wurde oder nicht, lässt sich mit dem
          speziellen Vergleichswert <code>field == EXISTS!</code> ODER negiert <code>field != EXISTS!</code> prüfen.
          Um zum Beispiel zu prüfen, dass ein Zertifikat keinen Common Name des Ausstellers, aber
          einen Organisationsnamen des Ausstellers hat, könnte folgende Abfrage verwendet werden:
          <code>cert.issuer.cn != EXISTS! &amp;&amp; cert.issuer.on == EXISTS!</code>
        </p>
        <h6 id="shortcutSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Verknüpfungen
        </h6>
        <p>
          Eine Verknüpfung ist eine benannte Liste von Werten, etwa eine Liste von IPs, die Sie in einer Suche anstelle eines Werts verwenden können:
          <code>ip.src == $MY_IPS</code>. Geben Sie in der Suchleiste <code>$</code> ein, um die Verknüpfungen zu sehen, die Sie verwenden können.
          Eine Verknüpfung, die nicht existiert, führt zu einem Fehler.
          Verknüpfungen werden in den <a href="help#settings">Einstellungen</a> erstellt und geteilt.
        </p>
        <h6 id="examples">
          <v-icon icon="mdi-magnify" />&nbsp;
          Beispiele
        </h6>
        <div class="mt-2">
          Alle Sitzungen finden, an denen Russland (RU) oder China (CN) beteiligt ist, die
          Port 80 verwenden und zudem einen Hostnamen haben, der „com“ enthält:
          <pre>(country == RU || country == CN) &amp;&amp; port == 80 &amp;&amp; host == *com</pre>
        </div>
        <div class="mt-2">
          Alle Sitzungen vom Typ „text/plain“ finden, an denen Kanada (CA) beteiligt ist und
          die weniger als 20 Pakete enthalten:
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
        Die Seite „Arkime“ ist ein Dashboard: ein Raster aus Widgets, die jeweils die aktuelle Suche und den aktuellen Zeitbereich grafisch darstellen.
        Jedes Widget sucht mit dem Ausdruck der Suchleiste, zuzüglich des Dashboard-Filters und des eigenen Filters oder der eigenen Ansicht des Widgets.
        Soll der Viewer mit dieser Seite statt mit „Sitzungen“ starten, stellen Sie „Startseite“ auf Arkime ein, zu finden in den
        <a href="help#settings">Einstellungen</a>.
      </p>
      <p>
        <em>
          <strong>Hinweis:</strong>
          Dashboards können nur einen begrenzten Zeitraum auf einmal durchsuchen (7 Tage, sofern Ihr Administrator
          <code>dashboardMaxQueryDays</code> nicht geändert hat). Bei einem längeren Zeitbereich oder bei „Alle“ werden die Widgets nicht geladen, und eine Warnung erklärt den Grund.
        </em>
      </p>
      <div>
        <h6 id="dashboards">
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Dashboards
        </h6>
        <p>
          Arkime wird mit integrierten Dashboards ausgeliefert: Übersicht, Verbindungen, eines für jedes Protokoll
          sowie Zertifikate, Datenbanken, Dateien, Hosts, Multicast, OT, Routing, Sicherheit, Software und Tunnel im Ordner „Analyse“.
          Plugins wie Suricata und Zeek Intel fügen ihre eigenen hinzu, sobald ihre Felder vorhanden sind.
          Integrierte Dashboards können nicht geändert werden, Sie können aber eine Kopie speichern und diese ändern.
          Administratoren können weitere hinzufügen, indem sie exportierte <code>*.dashboard.json</code>-Dateien im Verzeichnis <code>dashboardsDir</code> ablegen.
        </p>
        <p>
          Die Seite öffnet das in der URL genannte Dashboard (<code>?dashboard=&lt;id&gt;</code>),
          andernfalls Ihr Standard-Dashboard, andernfalls „Übersicht“.
          Markieren Sie ein Dashboard im Dashboards-Menü mit einem Stern, um es zu Ihrem Standard zu machen.
        </p>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-palette" /> Palette</dt>
          <dd>Wählt die Farbpalette, die die Diagramme verwenden.</dd>
          <dt><v-icon icon="mdi-plus" /> Widget hinzufügen</dt>
          <dd>Fügt ein Widget hinzu und öffnet den Widget-Editor.</dd>
          <dt><v-icon icon="mdi-content-save" /> Dashboards</dt>
          <dd>
            Listet die integrierten und gespeicherten Dashboards auf (in Ordnern gruppiert) und lädt eines per Klick.
            Von hier aus können Sie außerdem ein neues Dashboard beginnen, das aktuelle speichern (oder als neues Dashboard speichern),
            ein Dashboard als JSON importieren oder exportieren, alle Diagramme als PNG exportieren, das Dashboard über den Druckdialog des Browsers als PDF speichern,
            Ihren Standard festlegen (<v-icon icon="mdi-star-outline" />) sowie Ihre eigenen Dashboards bearbeiten oder löschen.
            Dashboards können mit Rollen und Benutzern geteilt werden, jeweils mit Lese- oder Bearbeitungszugriff, und in Ordnern organisiert werden.
          </dd>
          <dt><v-icon icon="mdi-cog" /> Einstellungen</dt>
          <dd>
            Dashboard-Einstellungen. Der Dashboard-Filter ist ein Suchausdruck, der jedem Widget dieses Dashboards hinzugefügt wird.
            Ist er gesetzt, zeigt ihn ein <v-icon icon="mdi-filter-outline" />-Chip an.
          </dd>
          <dt><v-icon icon="mdi-tune-variant" /> Steuerungen</dt>
          <dd>Zeigt die Werte, die in den Filtersteuerungen des Dashboards ausgewählt sind. Das zugehörige <v-icon icon="mdi-close" /> setzt sie zurück.</dd>
          <dt><v-icon icon="mdi-cancel" /> Abbrechen</dt>
          <dd>Bricht das Laden ab. Widgets, die nicht fertig geworden sind, können danach mit „Alle fehlgeschlagenen wiederholen“ neu geladen werden.</dd>
          <dt><v-icon icon="mdi-refresh-auto" /> Automatisch aktualisieren</dt>
          <dd>Lädt alle Widgets zeitgesteuert neu, alle 30 Sekunden bis 1 Stunde. Solange die Seite nicht sichtbar ist, wird dies ausgesetzt.</dd>
        </dl>
        <p>
          Ihre Dashboards und die mit Ihnen geteilten lassen sich außerdem umbenennen, neu teilen, umsortieren und löschen, und zwar in den
          <a href="help#settings">Einstellungen</a>.
        </p>
        <h6 id="widgets">
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Widgets
        </h6>
        <ul>
          <li>Ziehen Sie ein Widget an <v-icon icon="mdi-drag-vertical" />, um es zu verschieben, und ziehen Sie an seinem rechten oder unteren Rand, um seine Größe zu ändern (1 bis 4 Spalten breit, 1 bis 8 Zeilen hoch).</li>
          <li>Klicken Sie auf den Titel eines Widgets, um denselben Graphen in der SPI-Grafik oder dieselben Sitzungen auf der Seite „Sitzungen“ zu öffnen.</li>
          <li><v-icon icon="mdi-information-outline" /> zeigt, wie das Widget konfiguriert ist.</li>
          <li>
            Über das Menü <v-icon icon="mdi-dots-vertical" /> bearbeiten Sie das Widget, öffnen es in SPI-Grafik oder Sitzungen, speichern es als
            <a href="help#savedGraphs">gespeicherten SPI-Grafik-Graphen</a>, laden es als PNG oder CSV herunter, sehen, wie lange seine Abfrage gedauert hat, oder entfernen es.
          </li>
          <li>Klicken Sie auf einen Wert in einem Diagramm, um das <a href="help#valueMenu">Wertmenü</a> zu öffnen. Ziehen Sie über eine Zeitleiste, um den Zeitbereich zu ändern.</li>
        </ul>
        <p>
          Die Diagramm-Widgets entsprechen den <a href="help#spigraphTypes">Graphentypen der SPI-Grafik</a>
          (wobei Tabelle in Tabelle (eindeutig) und Tabelle (Schnittmenge) aufgeteilt ist).
          Diese Widgets gibt es nur auf Dashboards:
        </p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Karte</dt>
          <dd>Die Weltkarte, auf der die Länder nach Sitzungen oder einer beliebigen Metrik eingefärbt sind.</dd>
          <dt>Metrik</dt>
          <dd>Eine große Zahl für die Suche oder eine pro Top-Wert eines Feldes, mit optionaler Trendlinie und Vergleich mit dem Vortag oder der Vorwoche.</dd>
          <dt>Messanzeige</dt>
          <dd>Eine Metrik, als Messanzeige dargestellt, mit Warn- und kritischen Schwellenwerten.</dd>
          <dt>Sitzungsliste</dt>
          <dd>Die passenden Sitzungen als kompakte Tabelle, mit Spalten, Sortierung und Zeilenanzahl Ihrer Wahl.</dd>
          <dt>Erfassungsstatistiken</dt>
          <dd>Die aktuellen Statistiken der Erfassungsknoten.</dd>
          <dt>Zeitinformationen</dt>
          <dd>Zeitbereich und Begrenzung der Suche.</dd>
          <dt>Markdown</dt>
          <dd>Notizen mit Überschriften, Fett- und Kursivschrift, Code, Listen und Links.</dd>
          <dt>Dashboards</dt>
          <dd>Links zu anderen Dashboards.</dd>
          <dt>Filtersteuerung</dt>
          <dd>Lässt Sie Werte auswählen, nach denen das Dashboard gefiltert wird, siehe unten.</dd>
        </dl>
        <p>
          Im Widget-Editor legen Sie Titel, Ansicht (Typ) sowie das Feld oder die Felder des Widgets fest und, je nach Typ,
          die Metrik und ihre Aggregation (Summe, Durchschnitt, Min, Max, eindeutige Anzahl, Median oder das 90., 95. oder 99. Perzentil),
          ein zweites Feld zum Aufteilen, gestapelte oder gruppierte Balken, die Ausrichtung, lineare, logarithmische oder prozentuale Achsen,
          einen Vergleich mit dem Vortag oder der Vorwoche, Warn- und kritische Schwellenwerte, numerische Buckets, wie viele Werte in welcher Reihenfolge angezeigt werden,
          die Widget-Größe und einen eigenen Filter oder eine eigene Ansicht. Er kann auch von einem gespeicherten SPI-Grafik-Graphen ausgehen.
        </p>
        <h6 id="dashboardVariables">
          <v-icon icon="mdi-tune-variant" />&nbsp;
          Filtersteuerungen &amp; Variablen
        </h6>
        <p>
          Ein Filtersteuerungs-Widget ist eine Liste der Top-Werte eines Feldes (mit ihren Sitzungsanzahlen), ein Bereichsschieberegler für ein numerisches Feld
          oder ein Textfeld (<code>*</code>-Platzhalter erlaubt).
          Die ausgewählten Werte filtern jedes Widget oder setzen nur eine Variable.
          Verwenden Sie eine Variable als <code>${name}</code> im Titel oder Filter eines Widgets oder im Dashboard-Filter; sie wird dann durch die ausgewählten Werte ersetzt.
          Ist nichts ausgewählt, zeigt ein Titel „Alle“ an, und der Teil eines Filters, der die Variable verwendet, wird weggelassen.
          Die Auswahl bleibt in der URL erhalten, sodass ein gefiltertes Dashboard als Link geteilt werden kann.
          Beim Klicken auf einen Wert in einem Diagramm kann außerdem „Dashboard danach filtern“ angeboten werden.
        </p>
      </div>

      <hr>

      <!-- SESSIONS -->
      <h3 id="sessions">
        <v-icon icon="mdi-swap-horizontal" />&nbsp;
        Sitzungen
      </h3>
      <p>
        Auf der Seite „Sitzungen“ von Arkime findet ein Analyst den Großteil der Details zu
        den untersuchten Sitzungen. Geben Sie eine Suche in die <a href="help#search">Suchleiste</a> ein
        und öffnen Sie dann eine Sitzung, um ihre Metadaten und Pakete zu sehen.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-swap-horizontal" />&nbsp;
          Seitennavigation
        </h6>
        <p>
          Mit den Blätter-Bedienelementen unter der Suchleiste bewegen Sie sich durch die zurückgegebenen Sitzungen, 10 bis 1.000 pro Seite (standardmäßig 50).
          Bewegen Sie den Mauszeiger über den Text „Zeige ... Einträgen“, um zu sehen, wie viele Sitzungen insgesamt durchsucht wurden.
        </p>
        <h6 id="views">
          <v-icon icon="mdi-eye" />&nbsp;
          Ansichten
        </h6>
        <p>
          Eine „Ansicht“ ist ein Suchausdruck, der zu bestehenden Abfragen hinzugefügt wird.
          Sie schränkt die Sitzungsmenge ein und ist mit einer Datenbanksicht (View) vergleichbar.
          Ansichten sollten für gängige Suchabfragen verwendet werden, die ein Analyst regelmäßig ausführt.
          Eine Ansicht kann mit anderen Benutzern und Rollen geteilt werden.
        </p>
        <p>
          Ein Benutzer kann die aktuelle Spaltenkonfiguration der Sitzungen zusammen mit einer Ansicht speichern.
          Wurde eine Ansicht mit einer Spaltenkonfiguration gespeichert, werden beim Anwenden der Ansicht
          auch die Spalten der Sitzungstabelle aktualisiert.
        </p>
        <p>
          Außerdem kann ein Benutzer einen Suchausdruck ganz einfach als Ansicht speichern, indem er auf die Speichern-Schaltfläche
          ( <v-icon icon="mdi-content-save" /> ) rechts neben dem Eingabefeld für den Suchausdruck klickt.
        </p>
        <div class="mt-2">
          Um Ihre Ansichten zu sehen, klicken Sie auf die Augen-Schaltfläche
          ( <v-icon icon="mdi-eye" /> ). Über dieses Menü kann ein Analyst:
          <ul>
            <li>
              Eine Ansicht durch Klicken auf ihren Namen anwenden. Dadurch wird die Ansicht über die aktuelle Abfrage gelegt und eine Suche ausgelöst.
              Wurden die Spalten der Sitzungstabelle mit der Ansicht gespeichert, werden die Tabellenspalten aktualisiert.
              Klicken Sie auf „Keine“, um keine Ansicht mehr zu verwenden. Geteilte Ansichten sind mit <v-icon icon="mdi-share-all" /> markiert.
            </li>
            <li>
              Auf „Neue Ansicht“ ( <v-icon icon="mdi-plus-circle" /> ) klicken, um die aktuelle Abfrage als neue Ansicht hinzuzufügen.
            </li>
            <li>
              Eine Ansicht durch Klicken auf die Bearbeiten-Schaltfläche aktualisieren.
              ( <v-icon icon="mdi-pencil-box" /> )
              Nur der Ersteller der Ansicht oder ein Administrator kann sie bearbeiten oder löschen.
            </li>
            <li>
              Eine Ansicht durch Klicken auf die Löschen-Schaltfläche löschen.
              ( <v-icon icon="mdi-trash-can-outline" /> )
            </li>
            <li>
              Den Suchausdruck der Ansicht in das Eingabefeld für den Suchausdruck übernehmen,
              indem er auf die Schaltfläche zum Anwenden des Ausdrucks klickt. ( <v-icon
                icon="mdi-share"
                class="mdi-flip-h" /> )
              Hinweis: Dies löst keine Suche aus.
            </li>
            <li>
              Die Spaltenkonfiguration dieser Ansicht auf die Sitzungstabelle anwenden, indem er auf
              die Schaltfläche zum Anwenden der Spalten klickt. ( <v-icon icon="mdi-view-column" /> )
              Hinweis: Dies löst eine Suche aus und aktualisiert die Spalten der Sitzungstabelle.
            </li>
          </ul>
        </div>
        <h6 id="actions">
          <v-icon icon="mdi-menu-down" />&nbsp;
          Aktionen
        </h6>
        <div>
          Die Aktionen-Schaltfläche ( <v-icon icon="mdi-menu-down" /> ) neben der Suchleiste enthält:
          <ol>
            <li>„PCAP exportieren“ oder „PCAPNG exportieren“ für die Pakete der Sitzungen. PCAPNG behält jede Schnittstelle und jeden Link-Typ bei; ein PCAP, das Link-Typen mischen würde, wird abgelehnt.</li>
            <li>„CSV exportieren“ für die Felder der Sitzungen.</li>
            <li>„Tags hinzufügen“ oder „Tags entfernen“. Getaggte Sitzungen lassen sich später mit <code>tags == "blah"</code> finden.</li>
            <li>„Daten entfernen“, was die Pakete bereinigt und/oder die SPI-Daten löscht (sofern Sie die Berechtigung zur Datenentfernung haben).</li>
            <li>Senden der Sitzungen an einen anderen Arkime-Cluster zur weiteren Analyse (ein Eintrag pro konfiguriertem Cluster).</li>
            <li>„Schnittmenge exportieren“, was die eindeutigen Kombinationen mehrerer Felder zählt und die Ergebnisse in einer neuen Registerkarte öffnet.</li>
            <li>„Periodische Abfrage erstellen“, was die Registerkarte „Periodische Abfragen“ der Seite „Jagd“ in einer neuen Registerkarte öffnet.</li>
          </ol>
          Die Aktionen zum Exportieren, Taggen, Entfernen und Senden können auf die geöffneten Sitzungen,
          die auf der aktuellen Seite sichtbaren Sitzungen oder alle zur Suche passenden Sitzungen angewendet werden.
          Sie können auch die übrigen Segmente langer Sitzungen einbeziehen, die in verknüpfte Segmente aufgeteilt wurden.
        </div>
        <h6 id="visualizations">
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Visualisierungen
        </h6>
        <div>
          Die Seiten „Sitzungen“ und „SPI-Ansicht“ zeigen über den Ergebnissen einen Zeitleistengraphen der Suche.
          Bewegen Sie den Mauszeiger über den Graphen, um seine Bedienelemente einzublenden:
          <ul>
            <li>
              Darstellung nach Sitzungen oder nach den Zeitleisten-Datenfiltern, die in den <a href="help#settings">Einstellungen</a> ausgewählt sind
              (standardmäßig Pakete, Bytes und Datenbytes).
              Pakete, Bytes und Datenbytes zeigen Quelle und Ziel in unterschiedlichen Farben.
            </li>
            <li>Linien oder Balken, mit linearer oder logarithmischer Skala.</li>
            <li>
              Klicken und ziehen Sie über den Graphen, um in diesen Zeitraum hineinzuzoomen.
              Hinweis: Dies löst eine neue Abfrage aus.
            </li>
            <li>
              <v-icon icon="mdi-magnify-plus" /> und <v-icon icon="mdi-magnify-minus" /> vergrößern und verkleinern,
              und <v-icon icon="mdi-chevron-left" /> und <v-icon icon="mdi-chevron-right" /> bewegen sich in der Zeit zurück und vor,
              jeweils um den im Dropdown ausgewählten Betrag. Hinweis: Diese lösen eine neue Abfrage aus.
            </li>
            <li>
              „Erfassungsneustarts“ zeichnet jedes Mal eine gestrichelte Linie, wenn ein Erfassungsknoten gestartet wurde,
              für etwa die letzten 10 Tage.
              Nutzen Sie diesen Indikator, um falsche Annahmen über Sitzungen zu vermeiden:
              Wenn ein Erfassungsprozess neu startet, geht die Kenntnis des Protokollzustands verloren,
              und die Segmentzähler beginnen von vorn.
            </li>
            <li>„Überspannend“ zählt jede Sitzung in jedem Zeit-Bucket, den sie überspannt, statt nur in einem.</li>
            <li>Eine gestrichelte Linie markiert die aktuelle Zeit, und die Geschäftszeiten sind schattiert, sofern Ihr Administrator sie konfiguriert hat.</li>
          </ul>
          Klicken Sie auf <v-icon icon="mdi-earth" />, um die Weltkarte mit den Ländern der Sitzungen zu öffnen.
          Schalten Sie Quell- (S), Ziel- (D) und XFF-Länder um, erweitern Sie die Karte mit <v-icon icon="mdi-arrow-expand" />, um die Top 10 zu sehen,
          und zoomen Sie mit den Schaltflächen oder dem Mausrad. Klicken Sie auf ein Land, um es zur Suche hinzuzufügen.
        </div>
        <h6 id="sessionsTable">
          <v-icon icon="mdi-table" />&nbsp;
          Sitzungstabelle
        </h6>
        <p>
          Die Schaltfläche für Tabellenoptionen ( <v-icon icon="mdi-table-cog" /> ) in der ersten Spaltenüberschrift kann:
        </p>
        <ul>
          <li>Alle sichtbaren Sitzungen öffnen (bis zu 50) oder alle offenen Sitzungen schließen.</li>
          <li>Die Tabelle an die Fenstergröße anpassen.</li>
          <li>Sichtbare Spalten umschalten ( <v-icon icon="mdi-view-column" /> ), mit einem Suchfeld zum Finden von Feldern.</li>
          <li>
            Die Spalten als Spaltenlayout speichern ( <v-icon icon="mdi-content-save-plus" /> ), das geladene Layout aktualisieren
            oder ein gespeichertes Layout laden ( <v-icon icon="mdi-folder-open" /> ), einschließlich der mit Ihnen geteilten Layouts
            ( <v-icon icon="mdi-account-multiple" /> ) und „Arkime Standard“.
            Layouts werden in den <a href="help#settings">Einstellungen</a> bearbeitet und geteilt.
          </li>
        </ul>
        <p>
          <em>
            <strong>Beispiel:</strong>
            Ein Analyst, der verdächtige IRC-Sitzungen untersucht, kann nur die Spalten Startzeit, Quell-IP, Ziel-IP, Zielport, IRC-Kanal und IRC-Nickname anzeigen,
            dies als Layout speichern und es für die nächste Untersuchung wieder laden.
          </em>
        </p>
        <p>
          Die Spalte „Info“, immer die letzte, zeigt für jede Sitzung einige interessante Felder.
          Über ihre eigene Schaltfläche <v-icon icon="mdi-table-cog" /> wählen, speichern und laden Sie, welche Felder sie anzeigt.
        </p>
        <div class="mt-2">
          Bewegen Sie den Mauszeiger über eine Spaltenüberschrift und klicken Sie auf die Schaltfläche für das Spaltenmenü ( <v-icon icon="mdi-menu-down" /> ), um:
          <ul>
            <li>Die Spalte auszublenden</li>
            <li>Die eindeutigen Werte der Spalte zu exportieren, mit oder ohne Zählungen (und bei IP-Feldern mit Ports)</li>
            <li>Das Feld in der <a href="help#spigraph">SPI-Grafik</a> zu öffnen</li>
            <li><code>field == EXISTS!</code> zur Suche hinzuzufügen</li>
            <li>Auf das Feld zu schwenken, was eine neue Sitzungsregisterkarte öffnet, die nach allen Werten auf dieser Seite sucht</li>
          </ul>
        </div>
        <p>
          Klicken Sie auf eine Spaltenüberschrift, um danach zu sortieren, und klicken Sie mit gedrückter Umschalttaste, um eine sekundäre Sortierung hinzuzufügen (oder zu entfernen).
          Ziehen Sie eine Spaltenüberschrift, um die Spalte zu verschieben, und ziehen Sie an ihrem Rand, um ihre Breite zu ändern.
        </p>
        <p>
          Solange Sitzungen geöffnet sind, listet der Reiter <v-icon icon="mdi-chevron-double-left" /> am rechten Seitenrand
          sie auf. Klicken Sie auf eine, um zu ihr zu scrollen.
        </p>
        <h6 id="sessionDetail">
          <v-icon icon="mdi-plus" />&nbsp;
          Sitzungsdetails
        </h6>
        <p>
          Klicken Sie auf die Plus-Schaltfläche links neben einer Sitzung, um sie zu öffnen.
          Die Sitzungsdetails haben bis zu drei Registerkarten; welche zuerst geöffnet wird, legen Sie in den <a href="help#settings">Einstellungen</a> fest.
        </p>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-information-outline" /> Details</dt>
          <dd>
            Alle Felder der Sitzung, in Karten für „Allgemein“ und danach für jedes Protokoll.
            Klicken Sie auf den Titel einer Karte, um sie einzuklappen, und verwenden Sie die Schaltfläche <v-icon icon="mdi-view-column" />, um eine, zwei oder drei Spalten anzuzeigen.
            Das Beschriftungsmenü neben jedem Feld exportiert dessen eindeutige Werte, öffnet es in der SPI-Grafik,
            schaltet es als Spalte oder in der Spalte „Info“ um oder fügt <code>EXISTS!</code> zur Suche hinzu.
          </dd>
          <dt><v-icon icon="mdi-package-variant-closed" /> Pakete</dt>
          <dd>
            Die Pakete der Sitzung. Wählen Sie, wie viele Pakete angezeigt werden, sowie das Format (natürlich, ascii, utf8 oder hex),
            und blenden Sie die Quell- und Zielpakete ein oder aus.
            Das Menü „Paketoptionen“ zeigt rohe oder zusammengesetzte Pakete, Paketinformationen (Zeitstempel) und Zeilennummern (hex) an,
            dekomprimiert Daten, zeigt Bilder und Dateien an (seien Sie damit vorsichtig, wenn Sie sensible Bilder untersuchen),
            wendet Dekodierungen an (UnXOR, Unbase64) und öffnet die Pakete in CyberChef.
            Ausgeblendet, wenn Sie PCAP nicht sehen dürfen.
          </dd>
          <dt><v-icon icon="mdi-magnify-scan" /> Shark</dt>
          <dd>
            Eine Zerlegung der Pakete im Stil von Wireshark, mit Paketliste, Protokollbaum und Hex-Bytes in Bereichen mit veränderbarer Größe.
            Der Viewer führt <a href="https://www.wireshark.org/docs/man-pages/tshark.html">tshark</a> aus
            <a href="https://www.wireshark.org">Wireshark</a> als eigenständiges Programm aus, um die Zerlegung vorzunehmen.
            Wird nur angezeigt, wenn auf dem Viewer tshark installiert ist.
            Siehe <a
              href="help#credits"
              class="no-decoration">Lizenzhinweise</a>.
          </dd>
        </dl>
        <p>
          Jede Registerkarte hat ein Suchfeld ( <v-icon icon="mdi-magnify" /> ). In „Pakete“ durchsucht es den Paketinhalt als ascii, hex oder Regex.
          Die Symbolleiste über den Registerkarten kann:
        </p>
        <ul>
          <li><v-icon icon="mdi-link" /> einen Permalink der Sitzung kopieren, öffnen oder dorthin schwenken</li>
          <li><v-icon icon="mdi-download" /> die Sitzung als PCAP oder PCAPNG herunterladen, bei segmentierten Sitzungen das Segment oder die gesamte Sitzung</li>
          <li><v-icon icon="mdi-arrow-up-circle" /> <v-icon icon="mdi-arrow-down-circle" /> die rohen Quell- oder Zieldaten herunterladen</li>
          <li><v-icon icon="mdi-source-branch" /> nach allen Segmenten einer langen Sitzung suchen</li>
          <li><v-icon icon="mdi-cog" /> diese Sitzung exportieren, taggen, entfernen oder senden</li>
        </ul>
        <h6 id="valueMenu">
          <v-icon icon="mdi-menu-down" />&nbsp;
          Wertmenüs
        </h6>
        <p>
          Klicken Sie fast überall in Arkime (Sitzungstabelle, Sitzungsdetails, SPI-Ansicht, SPI-Grafik, Featherprint) auf einen Feldwert, um sein Menü zu öffnen:
        </p>
        <ul>
          <li>Den Wert mit <strong>und</strong>, <strong>und nicht</strong>, <strong>oder</strong> bzw. <strong>oder nicht</strong> in die Suche übernehmen (bei IP-Feldern auch mit dem Port)</li>
          <li>„Sitzungen öffnen“, „Neue Sitzungsregisterkarte“ oder „Neue Sitzungsregisterkarte (nur mit diesem Wert)“</li>
          <li>„Wert kopieren“</li>
          <li>Alle Wertaktionen, die Ihr Administrator konfiguriert hat, etwa „Featherprint Lookup“ für IPs</li>
        </ul>
        <p>Ein Klick auf eine Start- oder Endzeit setzt die Start- oder Endzeit der Suche.</p>
      </div>

      <hr>

      <!-- SPI VIEW -->
      <h3 id="spiview">
        <v-icon icon="mdi-eyedropper" />&nbsp;
        SPI-Ansicht
      </h3>
      <p>
        Die SPI-Ansicht (Session Profile Information) dient dazu, in bestimmte Kennzahlen einer Sitzung einzutauchen, die ein Analyst genauer untersuchen möchte.
        Sie zeigt die Top-Werte der von Ihnen gewählten Felder mit ihren Anzahlen, sodass Sie auf einen Blick erfassen, was in Ihren Daten steckt.
        Statt eine Abfrage von Hand zu schreiben, kann ein Analyst auf einen Wert klicken und ihn über das <a href="help#valueMenu">Wertmenü</a> zur Suche hinzufügen.
        Um zum Beispiel alle im aktuellen Zeitfenster aufgezeichneten BASIC-Authorization-Header zu sehen, öffnen Sie die Kategorie http und aktivieren das
        Feld http.authorization. Die Suche kann dann um eine bestimmte Authorization-Zeichenfolge erweitert werden
        oder um einen Platzhalter, um alle Authorization-Header eines bestimmten Typs zu sehen (Basic *, BEARER * usw.).
      </p>
      <ul>
        <li>
          Felder sind in Kategorien gruppiert. Klicken Sie auf den Titel einer Kategorie, um sie zu öffnen oder zu schließen.
          Jede Kategorie listet ihre Protokolle mit Anzahlen auf, und „Alle laden“ und „Alle entladen“ blenden alle ihre Felder ein oder aus.
        </li>
        <li>
          Klicken Sie in der Kategorie auf den Namen eines Feldes, um es ein- oder auszublenden, oder suchen Sie nach Feldern in der Kategorie.
          <v-icon icon="mdi-chevron-double-down" /> zeigt alle Felder der Kategorie.
        </li>
        <li>
          Jedes angezeigte Feld listet seine Werte mit Anzahlen auf. Klicken Sie auf „mehr...“ oder „...weniger“, um 100 Werte mehr oder weniger anzuzeigen.
          Das Menü des Feldes blendet es aus, exportiert seine eindeutigen Werte, öffnet es in der SPI-Grafik oder schwenkt darauf
          (eine neue Sitzungsregisterkarte, die nach allen aufgelisteten Werten sucht).
        </li>
        <li>Der <a href="help#visualizations">Zeitleistengraph und die Karte</a> funktionieren genauso wie auf der Seite „Sitzungen“.</li>
      </ul>
      <p>
        <strong>Tipp:</strong>
        Der Analyst kann die Felder, die er auf der Seite „SPI-Ansicht“ ein- bzw. ausgeblendet hat, speichern oder laden, indem er auf die Schaltfläche zum Speichern/Laden der Feldkonfiguration
        ( <v-icon icon="mdi-view-column" /> ) klickt. Diese Layouts können in den <a href="help#settings">Einstellungen</a> geteilt und bearbeitet werden.
      </p>

      <hr>

      <!-- SPI GRAPH -->
      <h3 id="spigraph">
        <v-icon icon="mdi-chart-bar" />&nbsp;
        SPI-Grafik
      </h3>
      <p>
        Die Seite „SPI-Grafik“ stellt die Top-Werte eines beliebigen Feldes grafisch dar. Diese Seite ist sehr nützlich, sowohl für einen schnellen Überblick über die Aktivität
        als auch für tiefgehende Analysen. Um zum Beispiel die im aktuellen Zeitfenster gesehenen http.user-Werte darzustellen,
        geben Sie http.user in das Feld „SPI-Grafik“ ein.
        Wählen Sie einen Graphentyp; die Graphentypen Verbindungen, Verbindungsbaum und Verbindungskreis zeigen, wer mit wem kommuniziert.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Symbolleiste
        </h6>
        <dl class="dl-horizontal has-icons">
          <dt>Graphentyp</dt>
          <dd>Der Typ des Graphen, siehe <a href="help#spigraphTypes">unten</a>.</dd>
          <dt><v-icon icon="mdi-content-save" /> Gespeicherte Graphen</dt>
          <dd>Das Menü der <a href="help#savedGraphs">gespeicherten Graphen</a>.</dd>
          <dt><v-icon icon="mdi-cog" /> Einstellungen</dt>
          <dd>Alle Einstellungen des Graphen, siehe <a href="help#spigraphSettings">Graph-Einstellungen</a>.</dd>
          <dt>SPI-Grafik</dt>
          <dd>Das darzustellende Feld. Der Standard wird in den <a href="help#settings">Einstellungen</a> festgelegt.</dd>
          <dt>Max. Elemente</dt>
          <dd>Wie viele der Top-Werte des Feldes angezeigt werden. Erhöhen Sie den Wert, um mehr Werte eines Feldes mit vielen verschiedenen Werten zu sehen.</dd>
          <dt>Metrik</dt>
          <dd>Sitzungen oder einer Ihrer Zeitleisten-Datenfilter, bei den Typen, die das unterstützen.</dd>
          <dt>Weiteres Feld hinzufügen</dt>
          <dd>
            Balken, Donut, Waffel, Tabelle, Baumkarte, Sankey, Matrix und Mosaik können mehr als ein Feld darstellen.
            Jedes hinzugefügte Feld erscheint als Chip, der zum Umsortieren gezogen oder mit <v-icon icon="mdi-close" /> entfernt werden kann.
          </dd>
          <dt><v-icon icon="mdi-download" /> CSV exportieren</dt>
          <dd>Exportiert die Daten als CSV-Datei, bei den Typen, die das unterstützen.</dd>
        </dl>
        <h6 id="spigraphTypes">
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Graphentypen
        </h6>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Zeitachse</dt>
          <dd>
            Eine Zeitleiste für jeden Top-Wert. Die Option „Layout“ zeigt eine Zeitleiste (und Karte) pro Wert
            oder einen einzigen Graphen, in dem die Werte gestapelt, als Prozent oder überlagert dargestellt werden. Ziehen Sie darüber, um den Zeitbereich zu ändern.
          </dd>
          <dt>Fläche</dt>
          <dd>Die Zeitleisten der Werte als gefüllte Flächen, gestapelt, als Prozent oder überlagert.</dd>
          <dt>Tageszeit</dt>
          <dd>Eine Woche aus Stunden, eingefärbt nach der Metrik, für die gesamte Suche und für jeden Top-Wert, um Verkehr außerhalb der üblichen Zeiten zu erkennen.</dd>
          <dt>Heatmap</dt>
          <dd>Eine Zeile pro Wert und eine Spalte pro Zeit-Bucket, schattiert nach der Metrik. Bewegen Sie den Mauszeiger über eine Zelle, um ihre Anzahl zu sehen.</dd>
          <dt>Balken</dt>
          <dd>Ein Balken pro Wert. Ein zweites Feld teilt jeden Balken in gestapelte oder gruppierte Segmente. Balken können horizontal sein.</dd>
          <dt>Kombi</dt>
          <dd>Die Top-Werte als Balken einer Metrik mit einer Linie einer anderen Metrik auf einer eigenen Achse (etwa Sitzungen und Bytes).</dd>
          <dt>Streudiagramm</dt>
          <dd>Die Top-Werte, angeordnet nach zwei Metriken und in der Größe nach einer optionalen dritten, um Werte zu erkennen, die aus dem Rahmen fallen.</dd>
          <dt>Donut</dt>
          <dd>
            Verschachtelte Ringe, einer pro Feld, oder aufgeteilt in mehrere kleine Kreisdiagramme, eines pro Wert des ersten Feldes.
            „Andere anzeigen“ fügt ein Segment für alles außerhalb der Top-Werte hinzu. Scrollen Sie zum Zoomen und ziehen Sie zum Verschieben.
          </dd>
          <dt>Schlagwortwolke</dt>
          <dd>Die Werte des Feldes, in der Größe nach Anzahl. Klicken Sie auf ein Wort, um es zur Suche hinzuzufügen.</dd>
          <dt>Waffel</dt>
          <dd>100 Quadrate, jedes 1 % der Sitzungen, eingefärbt nach den Top-Werten. Ein zweites Feld zeichnet eine Waffel pro Wert.</dd>
          <dt>Tabelle</dt>
          <dd>
            Die Werte und Anzahlen. Bei mehreren Feldern listet „Schnittmenge“ ihre Kombinationen auf und „Eindeutig“ die Top-Werte jedes Feldes nebeneinander.
            Klicken Sie auf eine Überschrift, um zu sortieren, und blenden Sie Spalten aus oder ein.
          </dd>
          <dt>Baumkarte</dt>
          <dd>Verschachtelte Rechtecke, in der Größe nach Anzahl, eine Ebene pro Feld.</dd>
          <dt>Sankey</dt>
          <dd>Flüsse von den Werten jedes Feldes zu den Werten des nächsten Feldes.</dd>
          <dt>Matrix</dt>
          <dd>Die Werte eines Feldes an der Seite und die eines zweiten Feldes oben, jede Zelle schattiert nach den Sitzungen, die sie gemeinsam haben.</dd>
          <dt>Mosaik</dt>
          <dd>Die Werte des ersten Feldes als Spalten, so breit wie ihr Anteil an den Sitzungen, jeweils aufgeteilt nach den Werten des zweiten Feldes.</dd>
          <dt>Verbindungen</dt>
          <dd>Ein kräftebasierter Graph aus Quell- und Zielwerten, siehe <a href="help#connections">Verbindungen</a>.</dd>
          <dt>Verbindungsbaum</dt>
          <dd>Wer von einem Host aus was erreicht hat, Hop für Hop.</dd>
          <dt>Verbindungskreis</dt>
          <dd>Hosts auf einem Ring, mit einem Bogen zwischen jedem Paar, das miteinander kommuniziert hat, eingefärbt nach Protokoll oder einem Feld Ihrer Wahl.</dd>
        </dl>
        <p>
          Donut, Tabelle, Baumkarte, Sankey, Matrix, Mosaik sowie aufgeteilte Balken- und Waffel-Graphen zählen nur Sitzungen.
          Bewegen Sie den Mauszeiger über einen Wert, um ein Popup mit seiner Anzahl und seinem <a href="help#valueMenu">Wertmenü</a> zu erhalten;
          Esc oder <v-icon icon="mdi-close" /> schließt es.
        </p>
        <h6 id="spigraphSettings">
          <v-icon icon="mdi-cog" />&nbsp;
          Graph-Einstellungen
        </h6>
        <p>
          Die Schaltfläche <v-icon icon="mdi-cog" /> öffnet alle Einstellungen des Graphen, auch diejenigen, für die es in der Symbolleiste kein Bedienelement gibt.
          Es sind dieselben Einstellungen, die auch ein Dashboard-Widget hat, etwa wie die Metrik aggregiert wird
          (Summe, Durchschnitt, Min, Max, eindeutige Anzahl, Median oder ein Perzentil), Warn- und kritische Schwellenwerte, Ausrichtung, Achsenskalierung,
          numerische Buckets und Reihenfolge.
          Für Zeitachse, Fläche, Tageszeit, Heatmap, Kombi und Streudiagramm gibt es außerdem „Sortieren nach“ (Anzahl oder alphabetisch)
          und „Aktualisierung alle“, das den Graphen alle paar Sekunden neu lädt.
          Klicken Sie auf „Anwenden“, um den Graphen neu zu zeichnen.
        </p>
        <h6 id="savedGraphs">
          <v-icon icon="mdi-content-save" />&nbsp;
          Gespeicherte Graphen
        </h6>
        <p>
          Das Menü <v-icon icon="mdi-content-save" /> speichert den aktuellen Graphen (Typ, Felder, Optionen, Suche und Ansicht),
          aktualisiert den geladenen Graphen oder lädt einen gespeicherten Graphen, einschließlich der mit Ihnen geteilten Graphen ( <v-icon icon="mdi-share-all" /> ).
          Gespeicherte Graphen können mit Rollen und Benutzern geteilt und in Ordnern organisiert werden.
          „Aktuellen Graphen zum Dashboard hinzufügen“ fügt ihn einem <a href="help#arkime">Arkime-Dashboard</a> als Widget hinzu.
          Ihre gespeicherten Graphen können auch in den <a href="help#settings">Einstellungen</a> verwaltet werden.
        </p>
        <h6 id="connections">
          <v-icon icon="mdi-sitemap" />&nbsp;
          Verbindungsgraphen
        </h6>
        <p>
          Der Graphentyp „Verbindungen“ (der die alte Seite „Verbindungen“ ersetzt hat) zeichnet einen Graphen zwischen Quell- und Zielwerten Ihrer Wahl.
          Auf diese Weise lassen sich Beziehungen visuell erkennen.
          Setzen Sie zum Beispiel Quelle auf ip.src und Ziel auf ip.dst:port, um zu sehen, welche Quell-IPs mit welchen Kombinationen aus Ziel-IP und Port kommunizieren.
          Knoten, die nur Quelle, nur Ziel oder beides sind, werden unterschiedlich eingefärbt, wie die Chips „Quelle“, „Ziel“ und „Quelle &amp; Ziel“ zeigen.
          Die Graphentypen Verbindungsbaum und Verbindungskreis stellen dieselben Verbindungen anders dar.
        </p>
        <p>
          <em>
            <strong>Hinweis:</strong>
            Die Standardfelder für Quelle und Ziel können in den allgemeinen Einstellungen festgelegt werden (Verbindungen Quelle und Verbindungen Ziel).
          </em>
        </p>
        <dl class="dl-horizontal has-icons">
          <dt>Stichprobengröße</dt>
          <dd>Aus wie vielen Sitzungen der Graph erstellt wird.</dd>
          <dt>Min. Verbindungen</dt>
          <dd>Die Mindestanzahl von Sitzungen zwischen zwei Knoten, damit sie angezeigt werden.</dd>
          <dt>Gewicht</dt>
          <dd>Was die Größe der Knoten und Links bestimmt: Sitzungen, Pakete, Gesamte Rohbytes, Gesamte Datenbytes oder Keine.</dd>
          <dt><v-icon icon="mdi-circle-outline" /> Popup-Felder</dt>
          <dd>
            <v-icon icon="mdi-circle-outline" /> wählt die Felder, die in den Knoten-Popups angezeigt werden,
            und <v-icon icon="mdi-link" /> die Felder, die in den Link-Popups angezeigt werden.
          </dd>
          <dt>Wurzel &amp; Tiefe</dt>
          <dd>Nur Verbindungsbaum. Der Host, von dem der Baum ausgeht (standardmäßig die aktivste Quelle), und wie viele Hops verfolgt werden. Klicken Sie auf einen Knoten, um ihn zur Wurzel zu machen.</dd>
          <dt>Maximal angezeigt</dt>
          <dd>Nur Verbindungskreis. Wie viele der aktivsten Hosts auf dem Ring liegen. Bewegen Sie den Mauszeiger über einen Host oder eine Farbe in der Legende, um nur dessen Bögen hervorzuheben.</dd>
        </dl>
        <ul>
          <li>
            Bewegen Sie den Mauszeiger über einen Knoten oder Link, um ein Popup mit seinen Sitzungen, Links und den von Ihnen gewählten Feldern zu erhalten.
            Über das Popup können Sie den Knoten oder Link ausblenden, bis der Graph neu gezeichnet wird.
            Esc oder <v-icon icon="mdi-close" /> schließt es.
          </li>
          <li>Nur Verbindungen: Ziehen Sie einen Knoten, um ihn an seiner Position zu fixieren, und klicken Sie auf <v-icon icon="mdi-lock-open" />, um alle Knoten zu entsperren.</li>
          <li>Nur Verbindungen: <v-icon icon="mdi-plus-network" /> und <v-icon icon="mdi-minus-network" /> erhöhen oder verringern den Abstand zwischen den Knoten.</li>
          <li><v-icon icon="mdi-format-font-size-increase" /> und <v-icon icon="mdi-format-font-size-decrease" /> ändern die Größe der Knotenbeschriftungen.</li>
          <li>Scrollen Sie oder klicken Sie auf <v-icon icon="mdi-magnify-plus" /> und <v-icon icon="mdi-magnify-minus" />, um zu vergrößern und zu verkleinern.</li>
          <li><v-icon icon="mdi-download" /> lädt ein PNG des Graphen herunter.</li>
        </ul>
        <div class="mt-2">
          Legen Sie einen Zeitbereich als „Grundlinie“ fest, um Veränderungen im Netzwerk sichtbar zu machen:
          Neue oder alte Verbindungen, die im Netzwerk auftauchen oder daraus verschwinden, werden hervorgehoben.
          Neben jeder Knotenbeschriftung und in den Knoten-Popups sehen Sie Kennzeichnungen, die den Zustand jedes Knotens beschreiben:
          <ul>
            <li>Neue Knoten ( ✨) - in den aktuellen, aber nicht in den Grundlinien-Ergebnissen.</li>
            <li>Alte Knoten ( 🚫) - nur in den Grundlinien-Ergebnissen.</li>
            <li>Beides - sowohl in den aktuellen als auch in den Grundlinien-Ergebnissen.</li>
          </ul>
        </div>
        <div class="mt-2">
          Sobald Sie einen Zeitbereich als Grundlinie ausgewählt haben, zeigt „Grundlinien-Sichtbarkeit“:
          <ul>
            <li>Alle - alle Knoten</li>
            <li>Aktuell - Knoten, die in den Abfrageergebnissen des „aktuellen“ Zeitraums vorhanden sind</li>
            <li>Grundlinie - Knoten, die in den Abfrageergebnissen des „Grundlinien“-Zeitraums vorhanden sind</li>
            <li>Nur neu - Knoten, die im „aktuellen“, aber NICHT im „Grundlinien“-Zeitraum vorhanden sind</li>
            <li>Nur Grundlinie - Knoten, die im „Grundlinien“-Zeitraum, aber NICHT im „aktuellen“ Zeitraum vorhanden sind</li>
          </ul>
        </div>
      </div>

      <hr>

      <!-- HUNT -->
      <h3 id="hunt">
        <v-icon icon="mdi-eye" />&nbsp;
        Jagd
      </h3>
      <p>
        Die Seite „Jagd“ hat zwei Registerkarten, getrennt danach, wann sie sich Sitzungen ansehen:
        <strong>Einmal suchen</strong> ( <v-icon icon="mdi-eye" /> ) durchsucht die Pakete von Sitzungen, die Sie bereits haben,
        und <strong>Weiter beobachten</strong> ( <v-icon icon="mdi-autorenew" /> ) prüft fortlaufend neue Sitzungen, sobald sie eintreffen.
        „Einmal suchen“ und wiederkehrende Jagden erfordern die Jagd-Berechtigung (<code>packetSearch</code>), und periodische Abfragen werden durch <code>disableCron</code> ausgeblendet.
      </p>
      <table class="arkime-table mb-3">
        <thead>
          <tr>
            <th>&nbsp;</th>
            <th>Untersucht</th>
            <th>Wann</th>
            <th>Aufwand</th>
            <th>Was bei einem Treffer passiert</th>
          </tr>
        </thead>
        <tbody>
          <tr>
            <th><v-icon icon="mdi-eye" />&nbsp;Jagd (Einmal suchen)</th>
            <td>Paketinhalte: Text, Hex oder Regex</td>
            <td>Einmal, über den Zeitraum in der Suchleiste</td>
            <td>Hoch, liest die PCAP-Dateien, eine Jagd nach der anderen</td>
            <td>Fügt huntName und huntId hinzu, benachrichtigt, kann eine Erkennung auslösen</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-eye-refresh" />&nbsp;Wiederkehrende Jagd (Weiter beobachten)</th>
            <td>Paketinhalte von Sitzungen, die zu einem Ausdruck passen</td>
            <td>Alle paar Minuten, für neue Sitzungen</td>
            <td>Hoch, wechselt sich mit den anderen Jagden ab</td>
            <td>Wie bei einer Jagd</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-database-refresh" />&nbsp;Periodische Abfrage (Weiter beobachten)</th>
            <td>Von Arkime indizierte Sitzungsfelder, beliebiger Ausdruck</td>
            <td>Jede Minute, für neue Sitzungen mit 90 Sekunden Verzögerung</td>
            <td>Gering</td>
            <td>Taggt, exportiert in einen anderen Cluster, benachrichtigt, kann eine Erkennung auslösen</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-file-code" />&nbsp;Erkennungsregeln, Skripte und Plugins</th>
            <td>Die Sitzung, wie die Erfassung sie sieht</td>
            <td>Während die Pakete eintreffen</td>
            <td>Am geringsten</td>
            <td>Löst eine Erkennung aus</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-shield-alert" />&nbsp;Seite Erkennungen</th>
            <td colspan="4">
              Keine Suche: die zu sichtende Liste dessen, was all das oben Genannte ausgelöst hat.
            </td>
          </tr>
        </tbody>
      </table>
      <p>
        Eine periodische Abfrage, die Erkennungen auslöst, und eine Regel in einer Regeldatei können sich ähneln.
        Verwenden Sie eine Regel, wenn die benötigten Felder zum Zeitpunkt der Erfassung bekannt sind und die Regel in einer Datei liegen kann;
        verwenden Sie eine periodische Abfrage für später hinzugefügte Felder, etwa WISE-Felder oder Tags, oder wenn Benutzer ohne Zugriff auf die Regeldateien eine anlegen müssen.
      </p>
      <p>
        Auf der Registerkarte „Einmal suchen“ können Benutzer in den Paketen von Sitzungen nach Text suchen, um zu finden, was der Indizierung entgangen ist.
        Um eine Jagd zu beginnen, klicken Sie rechts neben den Registerkarten auf die Schaltfläche „Paket-Suchauftrag erstellen“.
        Das Formular beginnt mit den zu durchsuchenden Sitzungen: einem Ausdruck und einem Zeitraum.
        Beide übernehmen zunächst Ihre Suche auf der Seite „Sitzungen“, daher funktioniert es auch, die Sitzungen zuerst dort einzugrenzen.
        Darunter zeigt das Formular an, wie viele Sitzungen die Jagd durchsucht, und aktualisiert die Zahl, wenn Sie diese ändern.
        Der Rest des Formulars wird im Folgenden beschrieben:
      </p>
      <dl class="dl-horizontal dl-horizontal-wide">
        <dt>Name</dt>
        <dd>Der Name der Jagd (mehrere Jagden können denselben Namen haben)</dd>
        <dt>Maximale Anzahl zu untersuchender Pakete pro Sitzung</dt>
        <dd>Die maximale Anzahl von Paketen, die die Jagd in jeder Sitzung durchsucht</dd>
        <dt>Benachrichtigen</dt>
        <dd>Optionale Benachrichtiger, die ausgelöst werden, wenn ein Fehler auftritt, wenn es Treffer gibt (alle 10 Minuten) oder wenn die Jagd abgeschlossen ist.</dd>
        <dt>Beschreibung</dt>
        <dd>Die Beschreibung der Jagd (nützlich beim Teilen)</dd>
        <dt>Suchtext</dt>
        <dd>Der Text, nach dem gesucht wird, als ASCII, ASCII mit Beachtung der Groß-/Kleinschreibung, Hex, sicherer Regex oder sicherer Hex-Regex (RE2-Syntax)</dd>
        <dt>Quell-/Zielpakete durchsuchen</dt>
        <dd>Ob Quell- oder Zielpakete oder beide durchsucht werden. Mindestens eines muss ausgewählt sein.</dd>
        <dt>Rohe/zusammengesetzte Pakete durchsuchen</dt>
        <dd>Ob rohe oder zusammengesetzte Pakete durchsucht werden</dd>
        <dt>Mit Rollen teilen</dt>
        <dd>Die Rollen, die die Ergebnisse ansehen können.</dd>
        <dt>Benutzer</dt>
        <dd>Eine kommagetrennte Liste von Benutzern, die der Jagd hinzugefügt werden, damit sie die Ergebnisse ansehen können.</dd>
        <dt>Wiederkehrend</dt>
        <dd>
          Um neue Sitzungen fortlaufend statt nur einmal zu durchsuchen, erstellen Sie auf der Registerkarte „Weiter beobachten“ eine wiederkehrende Jagd.
        </dd>
        <dt>Erkennungen auslösen</dt>
        <dd>
          Löst für jede passende Sitzung eine Erkennung aus, mit dem angegebenen Namen, Schweregrad und den weiteren Einstellungen.
          Wird angezeigt, wenn die Datenbank aktualisiert wurde, und erfordert zum Einschalten oder Ändern eine der <code>detectionsCreateRoles</code> (Standard arkimeAdmin).
        </dd>
      </dl>
      <p>
        Sobald die Jagd erstellt wurde, wird sie in die <strong>Jagdauftragswarteschlange</strong> eingereiht. Jagden laufen nacheinander und
        können pausiert werden, damit eine andere Jagd laufen kann. Nachdem eine Jagd abgeschlossen ist, wird sie in den
        <strong>Jagdauftragsverlauf</strong> aufgenommen. Dort können Sie die Sitzungen öffnen, die zur Jagd passten,
        sie über einen von Ihnen gewählten Zeitraum erneut ausführen ( <v-icon icon="mdi-refresh" /> ) oder über ihren ursprünglichen Zeitbereich wiederholen ( <v-icon icon="mdi-repeat" /> ),
        ihre Beschreibung und die Freigaben ändern oder sie aus dem Verlauf löschen.
        Sie können eine Jagd auch abbrechen. Das stoppt lediglich die Paketsuche und verschiebt die Jagd in den Jagdverlauf.
      </p>
      <p>
        Jagden fügen den Sitzungen bei einem Treffer die Felder <code>huntName</code> und <code>huntId</code> hinzu.
        Nach diesen Feldern können Sie jederzeit in der Suchleiste der Sitzungen suchen. Das Löschen einer Jagd aus dem Verlauf
        entfernt diese Felder nicht aus den Sitzungen. Wenn es Treffer gibt und Sie die Berechtigung zum Entfernen haben, können
        Sie diese Felder durch Klicken auf die Schaltfläche <v-icon icon="mdi-close" /> entfernen.
      </p>
      <p>
        <strong>Info:</strong> Ein normaler Benutzer kann nur seine eigenen Jagden ansehen/pausieren/löschen (und die Ergebnisse der mit ihm geteilten Jagden sehen), ein Administrator dagegen alle Jagden.<br>
        <strong>Warnung:</strong> Die Paketsuche dauert lange und kann den Viewer verlangsamen, wenn Sie viele Sitzungen durchsuchen.
        Benutzer werden gewarnt, wenn sie versuchen, mehr als 100.000 Sitzungen zu durchsuchen. Normale Benutzer können nicht mehr als 1.000.000
        Sitzungen durchsuchen, Administratoren nicht mehr als 10.000.000 Sitzungen (diese Werte können in der Konfiguration überschrieben werden).
      </p>
      <h6 id="periodicQueries">
        <v-icon icon="mdi-autorenew" />&nbsp;
        Weiter beobachten
      </h6>
      <p>
        Die Registerkarte „Weiter beobachten“ listet die Beobachtungen auf: periodische Abfragen ( <v-icon icon="mdi-database-refresh" /> ), die Sitzungsfelder prüfen,
        und wiederkehrende Jagden ( <v-icon icon="mdi-eye-refresh" /> ), die zusätzlich Paketinhalte durchsuchen.
        „Neue Beobachtung“ fragt, welche davon angelegt werden soll. Klappen Sie eine Beobachtung auf, um sie zu ändern.
        <br>
        Eine wiederkehrende Jagd durchsucht alle paar Minuten fortlaufend neue Sitzungen, die zu ihrem Ausdruck passen, beginnend mit der für sie gewählten Startzeit.
        Sie läuft einige Minuten hinter der aktuellen Zeit her. Zwischen den Durchläufen wartet sie ( <v-icon icon="mdi-timer-sand" /> ),
        und sie läuft weiter, bis sie pausiert oder gestoppt wird. Eine gestoppte wiederkehrende Jagd wandert in den Jagdverlauf auf der Registerkarte „Einmal suchen“.
        <br>
        Periodische Abfragen können die passenden Sitzungen taggen oder sie taggen und an einen anderen Cluster senden,
        für jede passende Sitzung eine Erkennung auslösen (erfordert eine der <code>detectionsCreateRoles</code>, Standard arkimeAdmin)
        sowie Benachrichtiger auslösen. Die Abfrage läuft mit 90 Sekunden Verzögerung über die Sitzungen, damit sichergestellt ist, dass alle
        Aktualisierungen für die jeweilige Sitzung abgeschlossen sind.
      </p>

      <template v-if="!$constants.DISABLE_DETECTIONS_UI">
        <hr>

        <!-- DETECTIONS -->
        <h3 id="detections">
          <v-icon icon="mdi-shield-alert-outline" />&nbsp;
          Erkennungen
        </h3>
        <p>
          Die Seite Erkennungen listet die Erkennungsdatensätze auf, die von Regeldateien, Skripten, Plugins, Jagden und periodischen Abfragen ausgelöst wurden.
          Ein Datensatz ist eine Erkennung einer Regel; Wiederholungen, solange er noch offen ist, erhöhen seinen Zähler, statt neue Datensätze anzulegen.
          Die Seite durchsucht den in der Suchleiste gewählten Zeitraum.
          Wie man Erkennungen einschaltet, die Beispielregeln nutzt oder eigene schreibt, steht unter <a href="https://arkime.com/detections">arkime.com/detections</a>.
        </p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Suche</dt>
          <dd>
            Ein Ausdruck über die Datensätze, zum Beispiel <code>severity &gt;= medium &amp;&amp; ip == 10.0.0.0/8</code>.
            Felder werden beim Tippen automatisch ergänzt, und <v-icon icon="mdi-arrow-expand" /> öffnet einen größeren Editor.
            Sie beginnt mit <code>status != archived</code>, sodass archivierte Datensätze ausgeblendet sind; leeren Sie sie, um alle Datensätze zu sehen.
          </dd>
          <dt>Schweregrad</dt>
          <dd>
            Die Zähler für Hoch, Mittel, Niedrig und Info. Klicken Sie auf einen, um ihn zur Suche hinzuzufügen, zum Beispiel <code>severity == high</code>.
          </dd>
          <dt>Datensätze / Nach Regel</dt>
          <dd>
            Datensätze listet jeden Datensatz auf. Nach Regel gruppiert sie nach Regel mit der Anzahl der Datensätze und dem Gesamtzähler;
            klicken Sie auf eine Regel, um ihre Datensätze zu sehen, oder auf eine Spaltenüberschrift, um danach zu sortieren.
          </dd>
          <dt>Details</dt>
          <dd>
            Klappen Sie einen Datensatz auf, um Regel, Regeldefinition, Regelsatz, Kategorie, Referenzen, Schwachstellen, MITRE-ATT&amp;CK-Techniken,
            Geltungsbereich, Kennung, Community ID, Nachweis und Triage-Verlauf zu sehen.
            „Sitzungen anzeigen“ öffnet die Seite Sitzungen mit den Sitzungen, bei denen er ausgelöst wurde, und die Zahl daneben gibt an, wie viele es sind.
          </dd>
          <dt>Triage</dt>
          <dd>
            Wählen Sie Datensätze aus und eskalieren, archivieren oder markieren Sie sie als anpassungsbedürftig oder neu, optional mit einem Kommentar.
            Die Triage ist für alle gemeinsam und erfordert eine der <code>detectionsTriageRoles</code> (Standard arkimeAdmin).
          </dd>
        </dl>
        <p>
          Jagden und periodische Abfragen können ebenfalls Erkennungen auslösen, mit der Regel <code>hunt.&lt;id&gt;</code> oder <code>query.&lt;id&gt;</code>.
          Sie sind auf den Zeitpunkt der Sitzung datiert und bleiben erhalten, wenn die Jagd oder Abfrage gelöscht wird.
        </p>
        <p>
          Sitzungen mit einer Erkennung haben die Felder <code>detection.id</code>, <code>detection.rule</code> und
          <code>detection.severity</code>, und das Dashboard Erkennungen auf der Seite Arkime stellt sie grafisch dar.
        </p>
        <p>
          Ein Punkt im Menü Erkennungen bedeutet, dass es seit dem letzten Öffnen dieser Seite neue Erkennungen gibt, in der Farbe des höchsten Schweregrads.
          Der niedrigste Schweregrad, der ihn zeigt, wird mit Erkennungspunkt in den Einstellungen festgelegt, standardmäßig Mittel.
        </p>
      </template>

      <hr>

      <!-- FEATHERPRINT -->
      <h3 id="featherprint">
        <v-icon icon="mdi-fingerprint" />&nbsp;
        Featherprint
      </h3>
      <p>
        Featherprint ist passives Geräte-Fingerprinting. Es erstellt für jede IP einen Eintrag aus den ARP-, DHCP-, DNS/mDNS-, NBNS- und SSDP-Metadaten,
        die Arkime ohnehin erfasst: die MAC-Adresse des Geräts (und frühere MACs), Hostnamen, angekündigte Dienste,
        DHCP- und SSDP-Attribute, die Zeitpunkte, zu denen es zuerst und zuletzt gesehen wurde, und eine Klassifizierung (printer, chromecast, windows_pc und so weiter).
        Der Viewer hält die Einträge für die Subnetze, die Ihr Administrator konfiguriert hat, aktuell, zeichnet einen Verlauf der Änderungen auf
        und löst bei neuen oder geänderten Geräten eine <a href="help#detections">Erkennung</a> aus.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-format-list-bulleted" /> Verfolgte IPs</dt>
        <dd>
          Die Geräte in den überwachten Subnetzen mit IP, MAC, Name, Klassifizierung und dem Zeitpunkt, zu dem sie zuletzt gesehen wurden.
          Filtern Sie nach IP, MAC, Name, Klassifizierung oder DHCP-Hersteller, klicken Sie auf eine Überschrift, um zu sortieren,
          und klappen Sie eine Zeile auf, um die Details und den Änderungsverlauf des Geräts zu sehen.
          Klicken Sie auf eine IP, eine MAC oder einen Namen, um das zugehörige <a href="help#valueMenu">Wertmenü</a> zu öffnen.
          Diese Liste ist leer, wenn keine Subnetze konfiguriert sind.
          Bei mehr als 10.000 Geräten werden nur die 10.000 zuletzt gesehenen aufgelistet, und die Seite weist darauf hin.
        </dd>
        <dt><v-icon icon="mdi-magnify" /> Nachschlagen</dt>
        <dd>
          Erstellt bei Bedarf den Fingerabdruck einer beliebigen IP aus den Sitzungen im gewählten Zeitbereich (15 Minuten bis 30 Tage).
          IPs werden neu vergeben, daher liest es die neuesten Sitzungen zuerst und hört dort auf, wo die IP zuletzt zur MAC eines anderen Geräts gehörte; dieses Gerät wird als „Früheres Gerät“ angezeigt.
          Eine MAC, die neben der aktuellen für die IP antwortete, etwa bei ARP-Spoofing, wird als „Konkurrierendes Gerät“ angezeigt und beendet das Lesen nicht; ARP- und DHCP-MACs werden nur mit ihresgleichen verglichen, da eine Bridge oder Proxy-ARP ein Gerät mit zwei MACs zeigen kann.
          Eine solche Abfrage wird nicht gespeichert und löst keine Alarme aus.
          Das <a href="help#valueMenu">Wertmenü</a> jeder IP enthält den Eintrag „Featherprint Lookup“, der dies öffnet.
        </dd>
        <dt><v-icon icon="mdi-shield-alert-outline" /> Erkennungen</dt>
        <dd>
          Öffnet die Seite Erkennungen mit den offenen Erkennungen von Featherprint.
          Ein neues oder geändertes Gerät, etwa eine neue IP oder MAC oder eine geänderte MAC, ein geänderter Name oder Dienst, löst eine Erkennung
          auf der neuesten Sitzung aus, die die Änderung zeigt, mit einer Regel für jede Art von Änderung, etwa <code>featherprint.changeMac</code>.
          Führen Sie dort die Triage wie bei jeder anderen Erkennung durch; der Chip Quelle „Featherprint“ findet sie alle.
        </dd>
      </dl>
      <p>
        „Aktualisieren alle“ lädt die Seite zeitgesteuert neu, und wenn Sie den Mauszeiger über <v-icon icon="mdi-progress-clock" /> bewegen, sehen Sie, wie weit der
        Hintergrundscan gekommen ist. Verfolgte IPs setzen ein Upgrade der Datenbank auf Version 89 voraus und seine Erkennungen Version 92; Nachschlagen funktioniert auch ohne beides.
        Unter <a href="help#featherprintadmin">Featherprint-Verwaltung</a> ist beschrieben, wie es konfiguriert wird.
      </p>

      <hr>

      <!-- FILES -->
      <h3 id="files">
        <v-icon icon="mdi-file-multiple-outline" />&nbsp;
        Dateien
      </h3>
      <p>
        Die Seite „Dateien“ zeigt eine Tabellenansicht der geschriebenen PCAP-Dateien.
        Standardmäßig zeigt sie die Dateinummer, den Knoten, den Namen, ob die Datei gesperrt ist, das erste Datum und die Dateigröße.
        Über das Spaltenmenü können Sie weitere Spalten hinzufügen, etwa das letzte Datum, Pakete, Sitzungen, Kodierung und Komprimierung.
        Durchsuchen Sie die Dateien nach Namen.
      </p>

      <hr>

      <!-- STATS -->
      <h3 id="stats">
        <v-icon icon="mdi-chart-line" />&nbsp;
        Statistik
      </h3>
      <p>
        Mehrere Registerkarten enthalten Statistiken zu Ihren Erfassungsknoten und Ihrer Datenbank; sie sind im Folgenden aufgeführt.
        Die Datenbank-Registerkarten hängen davon ab, welche Datenbank Ihr Cluster verwendet.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-chart-areaspline" />&nbsp;
          Erfassungsgraphen
        </h6>
        <p>
          Die Registerkarte „Erfassungsgraphen“ zeigt Echtzeitgraphen, die darstellen, was der Erfassungsknoten gerade tut.
          Größere Werte werden in zunehmend dunkleren Farben übereinander gezeichnet.
          Bewegen Sie den Mauszeiger über den Graphen, um zu sehen, was jeder Erfassungsknoten zu einem bestimmten Zeitpunkt erfasst.
        </p>
        <p>
          <strong>Tipp:</strong>
          Diese Graphen sind 1440 Pixel breit (4 Stunden Daten in 10-Sekunden-Intervallen).
          Vergrößern Sie Ihr Browserfenster für die beste Darstellung auf mindestens 1500 Pixel Breite, sonst erscheint eine horizontale Bildlaufleiste (igitt).
        </p>
        <p>
          „Erfassungsneustarts“ zeichnet in den Graphen jedes Mal eine gestrichelte Linie, wenn der Erfassungsknoten gestartet wurde; bewegen Sie den Mauszeiger darüber, um die Zeit zu sehen.
          Die Option gibt es auch auf der Registerkarte „Erfassungsstatistik“, für die Graphen, die beim Öffnen einer Tabellenzeile erscheinen.
        </p>
        <h6>
          <v-icon icon="mdi-speedometer" />&nbsp;
          Erfassungsstatistik
        </h6>
        <p>
          Die Registerkarte „Erfassungsstatistik“ zeigt Informationen zu jedem Erfassungsknoten,
          entweder als Dashboard aus Knotenkarten ( <v-icon icon="mdi-view-dashboard-outline" /> ) oder als Tabelle ( <v-icon icon="mdi-table" /> ).
          In der Tabelle legen Sie über das Dropdown für die Spaltenkonfiguration fest, welche Spalten angezeigt werden.
        </p>
        <dl class="dl-horizontal">
          <dt>Knoten</dt>
          <dd>Der Name des Erfassungsknotens</dd>
          <dt>Zeit</dt>
          <dd>Die vom Erfassungsknoten gemeldete Zeit</dd>
          <dt>Sitzungen</dt>
          <dd>Die Anzahl der Sitzungen, die derzeit im Arbeitsspeicher überwacht werden</dd>
          <dt>Freier Speicherplatz</dt>
          <dd>Freier Speicherplatz über alle konfigurierten Festplatten hinweg</dd>
          <dt>CPU</dt>
          <dd>Der CPU-Anteil in Prozent, den Arkime verwendet</dd>
          <dt>Arbeitsspeicher</dt>
          <dd>Die Menge an Arbeitsspeicher, die Arkime verwendet</dd>
          <dt>Paket-Q</dt>
          <dd>Anzahl der Pakete, die auf ihre Verarbeitung warten</dd>
          <dt>Disk-Q</dt>
          <dd>Anzahl der Datenblöcke, die darauf warten, auf die Festplatte geschrieben zu werden</dd>
          <dt>ES-Q</dt>
          <dd>Anzahl der Datenbankanfragen, die darauf warten, gesendet zu werden</dd>
          <dt>Pakete/s</dt>
          <dd>Die Anzahl der empfangenen, nicht beschädigten Pakete, die wir pro Sekunde einer packetQ hinzuzufügen versuchen</dd>
          <dt>Bytes/s</dt>
          <dd>Die Größe aller empfangenen, nicht beschädigten Pakete, die wir pro Sekunde einer packetQ hinzuzufügen versuchen</dd>
          <dt>Sitzungen/s</dt>
          <dd>Anzahl der Sitzungen, die pro Sekunde an die Datenbank gesendet werden</dd>
          <dt>Paketverluste/s</dt>
          <dd>Anzahl der verworfenen Pakete pro Sekunde, wie vom Betriebssystem oder der Netzwerkkarte gemeldet (Arkime sieht diese nie)</dd>
          <dt>Bits/Sek</dt>
          <dd>Wie Bytes/s, aber in Bits pro Sekunde</dd>
          <dt>Geschriebene Bytes/s</dt>
          <dd>Die Größe aller Pakete, die Arkime pro Sekunde auf die Festplatte schreiben wird</dd>
          <dt>Ungeschriebene Bytes/s</dt>
          <dd>Die Größe aller Pakete pro Sekunde, die Arkime nicht auf die Festplatte schreiben wird, die wir aber verarbeitet haben</dd>
          <dt>Aktive TCP-/UDP-/ICMP-/SCTP-/ESP-Sitzungen</dt>
          <dd>Anzahl der Sitzungen jedes Protokolls, die Arkime derzeit überwacht</dd>
          <dt>Verwendeter Speicherplatz</dt>
          <dd>Belegter Speicherplatz über alle konfigurierten Festplatten hinweg</dd>
          <dt>ES-Zustandsantwort MS</dt>
          <dd>Wie lange die Zustandsprüfung der Datenbank gedauert hat</dd>
          <dt>Schließ-Q</dt>
          <dd>Anzahl der TCP-Sitzungen, die ein FIN empfangen haben und bei denen Arkime abwartet, ob sie tatsächlich geschlossen wurden</dd>
          <dt>Warte-Q</dt>
          <dd>Anzahl der Sitzungen, die zum Schreiben bereit sind, aber auf den Abschluss einer asynchronen Anfrage (wise, Plugins) warten</dd>
          <dt>Aktive Fragmente</dt>
          <dd>Anzahl der Pakete, die auf das Eintreffen der restlichen IP-Fragmente warten</dd>
          <dt>Verworfene Fragmente/Sek</dt>
          <dd>Anzahl der Pakete, die wegen Fragment-Überlastung oder Zeitüberschreitungen verworfen wurden</dd>
          <dt>Gesamt verworfen/Sek</dt>
          <dd>Summe der Metriken für verworfene Eingaben und Überlastung</dd>
          <dt>ES-Sitzungs-Bytes/Sek</dt>
          <dd>Die Größe der Sitzungsdokumente, die pro Sekunde an die Datenbank gesendet werden</dd>
          <dt>Überlastungsabwürfe/s</dt>
          <dd>Anzahl der Pakete, die verworfen wurden, weil keine Paketwarteschlange frei war, um sie zu verarbeiten</dd>
          <dt>Dup-Abwürfe/s</dt>
          <dd>Anzahl der pro Sekunde verworfenen doppelten Pakete</dd>
          <dt>ES-Abwürfe/s</dt>
          <dd>Anzahl der Datenbankanfragen, die pro Sekunde wegen eines Warteschlangenüberlaufs verworfen wurden</dd>
          <dt>ES-Sitzungsgröße/Sek</dt>
          <dd>Die durchschnittliche Größe der an die Datenbank gesendeten Sitzungsdokumente</dd>
          <dt>Aufbewahrung</dt>
          <dd>Wie weit das älteste PCAP des Knotens zurückreicht</dd>
          <dt>Startzeit / Laufzeit</dt>
          <dd>Wann der Erfassungsprozess gestartet wurde und wie lange er schon läuft</dd>
          <dt>Arkime-Version</dt>
          <dd>Die Arkime-Version, die auf dem Erfassungsknoten läuft</dd>
        </dl>
        <p>
          <em>
            <strong>Tipp:</strong>
            Klicken Sie auf die Schaltfläche <v-icon icon="mdi-plus" />, um Graphen zu den Tabelleninformationen anzuzeigen.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-server" />&nbsp;
          ES-Knoten
        </h6>
        <p>
          Die Registerkarte „ES-Knoten“ zeigt Informationen zu jedem OpenSearch/Elasticsearch-Knoten, als Dashboard oder als Tabelle.
          In der Tabelle legen Sie über das Dropdown für die Spaltenkonfiguration fest, welche Spalten angezeigt werden.
          Ein <code>dbAdmin</code> kann über das Zeilenmenü einen Knoten oder dessen IP von der Shard-Zuweisung ausschließen oder wieder einschließen.
        </p>
        <dl class="dl-horizontal">
          <dt>Name</dt>
          <dd>Der Name des ES-Knotens</dd>
          <dt>Dokumente</dt>
          <dd>Die Gesamtzahl der Dokumente, die dieser Knoten aufgenommen hat</dd>
          <dt>Verwendete Festplatte</dt>
          <dd>Der für den OpenSearch/Elasticsearch-Speicher belegte Festplattenplatz</dd>
          <dt>Freie Festplatte</dt>
          <dd>Der für den OpenSearch/Elasticsearch-Speicher freie Festplattenplatz</dd>
          <dt>Heap-Größe</dt>
          <dd>Belegter JVM-Heap in Bytes</dd>
          <dt>OS-Last</dt>
          <dd>Aktuell berechnete durchschnittliche Last des Systems</dd>
          <dt>CPU</dt>
          <dd>CPU-Auslastung in Prozent</dd>
          <dt>Lesen/s</dt>
          <dd>Die Anzahl der Bytes, die pro Sekunde über alle von OpenSearch/Elasticsearch verwendeten Geräte gelesen werden</dd>
          <dt>Schreiben/s</dt>
          <dd>Die Anzahl der Bytes, die pro Sekunde über alle von OpenSearch/Elasticsearch verwendeten Geräte geschrieben werden</dd>
          <dt>Suche/s</dt>
          <dd>Aktuelle Operationen der Abfragephase pro Sekunde</dd>
          <dt>Blättern/s</dt>
          <dd>Scroll-Operationen pro Sekunde</dd>
          <dt>IP</dt>
          <dd>IP des Knotens</dd>
          <dt>IP ausgeschlossen</dt>
          <dd>Ob der Knoten derzeit anhand der IP ausgeschlossen ist</dd>
          <dt>Knoten ausgeschlossen</dt>
          <dd>Ob der Knoten derzeit anhand des Knotennamens ausgeschlossen ist</dd>
          <dt>Non-Heap-Größe</dt>
          <dd>Verwendeter Speicher, der nicht auf dem Heap liegt</dd>
          <dt>Suchzeit</dt>
          <dd>Mit Suchen verbrachte Zeit</dd>
          <dt>Schreibaufgaben</dt>
          <dd>Abgeschlossene und abgelehnte Schreibaufgaben sowie das Limit der Schreibwarteschlange</dd>
          <dt>Heiß/Warm &amp; Zone</dt>
          <dd>Die Hot/Warm- und Zonen-Attribute des Knotens</dd>
          <dt>Shards &amp; Segmente</dt>
          <dd>Anzahl der Shards und Segmente auf dem Knoten</dd>
          <dt>Betriebszeit &amp; Version</dt>
          <dd>Wie lange der Knoten schon läuft, und seine Version</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-database" />&nbsp;
          ES-Indizes
        </h6>
        <p>
          Die Registerkarte „ES-Indizes“ zeigt eine Tabelle mit Informationen zu jedem OpenSearch/Elasticsearch-Index.
          Über das Dropdown für die Spaltenkonfiguration legen Sie fest, welche Felder angezeigt werden.
          Ein <code>dbAdmin</code> kann über das Zeilenmenü einen Index löschen (mit der Berechtigung zur Datenentfernung), optimieren, schließen oder öffnen und verkleinern.
        </p>
        <dl class="dl-horizontal">
          <dt>Name</dt>
          <dd>Der Name des Index</dd>
          <dt>Dokumente</dt>
          <dd>Die Anzahl der Dokumente im Index</dd>
          <dt>Festplattengröße</dt>
          <dd>Die Größe des OpenSearch/Elasticsearch-Speichers für diesen Index</dd>
          <dt>Shards</dt>
          <dd>Anzahl der für diesen Index erstellten Shards</dd>
          <dt>Segmente</dt>
          <dd>Anzahl der Segmente dieses Index</dd>
          <dt>Replikas</dt>
          <dd>Anzahl der Replikas für den primären Shard in diesem Index</dd>
          <dt>Arbeitsspeicher</dt>
          <dd>Wie viel Arbeitsspeicher für diesen Index verwendet wird</dd>
          <dt>Zustand</dt>
          <dd>Der Zustand des Index (grün, gelb oder rot)</dd>
          <dt>Status</dt>
          <dd>Ob ein Index geöffnet oder geschlossen ist</dd>
          <dt>Erstellungsdatum</dt>
          <dd>Wann der Index erstellt wurde</dd>
          <dt>Aktuelle Abfragephase-Ops</dt>
          <dd>Suchen, die derzeit auf den primären Shards des Index laufen</dd>
          <dt>UUID</dt>
          <dd>Die interne UUID des Index</dd>
          <dt>Heiß/Warm</dt>
          <dd>Ob der Index auf Hot- oder Warm-Knoten liegt</dd>
          <dt>Shards/Knoten</dt>
          <dd>Die maximale Anzahl von Shards des Index, die auf einem Knoten erlaubt sind</dd>
          <dt>ES-Version</dt>
          <dd>Die Version, mit der der Index erstellt wurde</dd>
          <dt>Festplatte pro Dokument</dt>
          <dd>Der durchschnittlich pro Dokument belegte Festplattenplatz</dd>
          <dt>Codec</dt>
          <dd>Der Komprimierungs-Codec des Index</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-format-list-checks" />&nbsp;
          ES-Aufgaben
        </h6>
        <p>
          Die Registerkarte „ES-Aufgaben“ zeigt eine Tabelle mit Informationen zu jeder OpenSearch/Elasticsearch-Aufgabe.
          Über das Dropdown für die Spaltenkonfiguration legen Sie fest, welche Felder angezeigt werden.
        </p>
        <p>
          Wenn Sitzungen in OpenSearch/Elasticsearch gespeichert werden, kann die Registerkarte auch die letzten 100 bzw. die 25 langsamsten Sitzungssuchen zeigen, die dieser Viewer seit seinem Start abgeschlossen hat.
          „Laufzeit“ gibt an, wie lange der Viewer gewartet hat, und „ES-Zeit“, wie lange die Suche laut OpenSearch/Elasticsearch gedauert hat.
          Das Abrufen weiterer Seiten einer großen Suche wird nur aufgeführt, wenn es zu den langsamsten gehört oder fehlschlägt.
          Nur ein <code>dbAdmin</code> sieht den Text und die Fehler der Suchen.
          Suchen, die der Viewer im Hintergrund ausführt, haben als Benutzer einen Namen in Klammern, etwa <code>(hunt:userid)</code>, <code>(cron:userid)</code> für eine periodische Abfrage oder <code>(featherprint)</code>.
        </p>
        <dl class="dl-horizontal">
          <dt>Aktion</dt>
          <dd>Die Aktion, die die Aufgabe ausführt</dd>
          <dt>Beschreibung</dt>
          <dd>Genauere Angaben zur ausgeführten Aktion</dd>
          <dt>Startzeit</dt>
          <dd>Der Zeitpunkt, zu dem die Aufgabe gestartet wurde (die Aufgabe wird nach Abschluss aus dieser Liste entfernt)</dd>
          <dt>Laufzeit</dt>
          <dd>Wie lange die Aufgabe bereits läuft</dd>
          <dt>Kinder</dt>
          <dd>Die Anzahl der untergeordneten Aufgaben, die zu dieser Aufgabe gehören</dd>
          <dt>Benutzer</dt>
          <dd>Der Arkime-Benutzer, der die Aufgabe gestartet hat</dd>
          <dt>Abbrechbar</dt>
          <dd>Ob die Aufgabe gestoppt werden kann</dd>
          <dt>ID</dt>
          <dd>Die ID der Aufgabe</dd>
          <dt>Typ</dt>
          <dd>Der Typ der Aufgabe</dd>
        </dl>
        <p>
          <em>
            <strong>Tipp:</strong>
            Ein <code>dbAdmin</code> kann eine Aufgabe durch Klicken auf die Schaltfläche
            <v-icon icon="mdi-delete" /> abbrechen, oder alle abbrechbaren Aufgaben mit „Alle Aufgaben abbrechen“.
            Das ist nützlich, wenn eine von Ihnen gestartete Abfrage länger dauert als beabsichtigt.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-sitemap" />&nbsp;
          ES-Shards
        </h6>
        <p>
          Die Registerkarte „ES-Shards“ zeigt eine Matrix aus den ES-Indizes und -Knoten.
          Jede Zelle gibt an, wie viele Shards der jeweilige Index auf dem jeweiligen Knoten hat.
          <span class="arkime-badge arkime-badge--grey">Grau</span> bedeutet, dass es sich um einen Replika-Shard handelt, und die
          <span
            class="arkime-badge"
            :style="{backgroundColor: 'rgb(var(--v-theme-primary))', color: 'rgb(var(--v-theme-button-fg))'}">andere Farbe</span> bedeutet, dass es sich um einen primären Shard handelt.
          Bewegen Sie den Mauszeiger über eine Zelle, um weitere Informationen zu erhalten.
          Ein <code>dbAdmin</code> kann sich erklären lassen, warum ein Shard nicht zugewiesen ist, oder nicht zugewiesene Shards löschen.
        </p>
        <h6>
          <v-icon icon="mdi-lifebuoy" />&nbsp;
          ES-Wiederherstellung
        </h6>
        <p>
          Die Registerkarte „ES-Wiederherstellung“ zeigt eine Tabelle mit Informationen zu jeder Wiederherstellung eines OpenSearch/Elasticsearch-Index.
          Standardmäßig zeigt sie nur Informationen zu Indizes, deren Wiederherstellung noch aussteht.
          Sie ist eine einfache Ansicht der OpenSearch/Elasticsearch-API <code>/_cat/recovery</code>.
        </p>
        <dl class="dl-horizontal">
          <dt>Index</dt>
          <dd>Der Name des Index</dd>
          <dt>Shard</dt>
          <dd>Die Nummer des Shards</dd>
          <dt>Zeit</dt>
          <dd>Die Dauer der Wiederherstellung</dd>
          <dt>Typ</dt>
          <dd>Der Typ der Wiederherstellung</dd>
          <dt>Phase</dt>
          <dd>Die Phase der Wiederherstellung</dd>
          <dt>Quell-Host</dt>
          <dd>Der Quell-Host</dd>
          <dt>Quell-Knoten</dt>
          <dd>Der Name des Quell-Knotens</dd>
          <dt>Ziel-Host</dt>
          <dd>Der Ziel-Host</dd>
          <dt>Ziel-Knoten</dt>
          <dd>Der Name des Ziel-Knotens</dd>
          <dt>Dateien</dt>
          <dd>Die Anzahl der wiederherzustellenden Dateien</dd>
          <dt>Wiederhergestellte Dateien</dt>
          <dd>Die bereits wiederhergestellten Dateien</dd>
          <dt>Dateien %</dt>
          <dd>Der Prozentsatz der wiederhergestellten Dateien</dd>
          <dt>Dateien insgesamt</dt>
          <dd>Die Gesamtzahl der Dateien</dd>
          <dt>Bytes</dt>
          <dd>Die Anzahl der wiederherzustellenden Bytes</dd>
          <dt>Wiederhergestellte Bytes</dt>
          <dd>Die bereits wiederhergestellten Bytes</dd>
          <dt>Bytes %</dt>
          <dd>Der Prozentsatz der wiederhergestellten Bytes</dd>
          <dt>Bytes insgesamt</dt>
          <dd>Die Gesamtzahl der Bytes</dd>
          <dt>Translog</dt>
          <dd>Die Anzahl der wiederherzustellenden Translog-Operationen</dd>
          <dt>Translog wiederhergestellt</dt>
          <dd>Die bereits wiederhergestellten Translog-Operationen</dd>
          <dt>Translog %</dt>
          <dd>Der Prozentsatz der wiederhergestellten Translog-Operationen</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-database" />&nbsp;
          Arkstore, ClickHouse, PostgreSQL &amp; SQLite
        </h6>
        <p>
          Wenn Sitzungen in arkstore gespeichert werden, zeigt die Registerkarte „AS-Statistiken“ dessen Größe auf der Festplatte, Speicher und Suchen des Viewers sowie,
          wie voll jeder Cache ist und wie oft er die Antwort enthält. Jeder Viewer hat seinen eigenen Speicher, eigene Suchen und eigene Caches.
          Die Registerkarte „AS-Indizes“ zeigt Sitzungen, Größe und Zeitraum jedes Index, die Registerkarte „AS-Abfragen“ die laufenden und wartenden Suchen.
          Ein <code>dbAdmin</code> kann eine Suche abbrechen und einen Index löschen (mit der Berechtigung zur Datenentfernung).
        </p>
        <p>
          Wenn Sitzungen in ClickHouse gespeichert werden, zeigen die Registerkarten „CH-Abfragen“ und „CH-Partitionen“ die laufenden Abfragen sowie
          Größe, Zeilen und Speicher jeder Partition. Wenn die Cluster- oder Benutzerdatenbank PostgreSQL ist, zeigen die Registerkarten „PG-Abfragen“ und „PG-Tabellen“
          dasselbe für deren Abfragen und Tabellen.
          Ein <code>dbAdmin</code> kann eine Abfrage abbrechen, eine Partition optimieren oder löschen (mit der Berechtigung zur Datenentfernung) und für eine Tabelle ein Vacuum ausführen.
        </p>
        <p>
          Die Registerkarten „AS-Abfragen“ und „CH-Abfragen“ können die laufenden Abfragen zeigen oder die letzten 100 bzw. die 25 langsamsten Abfragen, die dieser Viewer seit seinem Start abgeschlossen hat.
          Nur ein <code>dbAdmin</code> sieht den Text und die Fehler der Abfragen.
          Suchen, die der Viewer im Hintergrund ausführt, haben als Benutzer einen Namen in Klammern, etwa <code>(hunt:userid)</code>, <code>(cron:userid)</code> für eine periodische Abfrage oder <code>(featherprint)</code>.
        </p>
        <p>
          Wenn die Cluster- oder Benutzerdatenbank SQLite ist, zeigt die Registerkarte „SQLite“ die Größe jeder Datei, den freien Platz auf ihrer Festplatte sowie
          Zeilen und Größe jeder Tabelle. Die Tabellen werden höchstens einmal pro Minute gezählt, bei einer großen Datenbank seltener.
        </p>
      </div>

      <hr>

      <!-- HISTORY -->
      <h3 id="history">
        <v-icon icon="mdi-history" />&nbsp;
        Verlauf
      </h3>
      <p>
        Auf der Seite „Verlauf“ können Sie Arkime-Aktionen und -Abfragen einsehen.
        Sie dient sowohl als Verlauf für einen Benutzer als auch zur Überprüfung (Auditing)
        durch einen Administrator. Ein Benutzer ohne Administratorrechte kann nur seine eigenen Aktionen sehen. Ein
        Administrator kann die Aktionen aller Benutzer sehen.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-magnify" /> Suchen</dt>
        <dd>
          Einfacher Text ohne <code>==</code>, <code>!=</code>, <code>&lt;</code> oder <code>&gt;</code>
          findet die Verlaufseinträge, deren Ausdruck, Benutzer, API oder Ansicht ihn enthält.
          Alles andere ist ein Ausdruck über die Verlaufsfelder, zum Beispiel
          <code>api == /api/sessions &amp;&amp; query.time &gt; 1000</code> oder <code>records.filtered == 0</code>.
          Die Felder sind <code>user</code>, <code>api</code>, <code>method</code>, <code>page</code>,
          <code>expression</code>, <code>view</code>, <code>view.expression</code>, <code>query</code>,
          <code>range</code> (Sekunden), <code>query.time</code> (Millisekunden), <code>records.returned</code>,
          <code>records.filtered</code> und <code>records.total</code>; Admins können auch <code>forced.expression</code> durchsuchen.
          Kombinieren Sie sie mit <code>&amp;&amp;</code>, <code>||</code>, <code>!</code> und Klammern, und vergleichen Sie mit
          den Platzhaltern <code>*</code> und <code>?</code>, Listen wie <code>[GET,POST]</code>, <code>/regex/</code> und <code>EXISTS!</code>;
          in den Feldern für Ausdruck, Ansicht und Abfrage ignoriert <code>*text*</code> die Groß-/Kleinschreibung.
          Felder und Werte werden bei der Eingabe automatisch vervollständigt, und <v-icon icon="mdi-arrow-expand" /> öffnet einen größeren Editor.
        </dd>
        <dt><v-icon icon="mdi-clock-outline" /> Zeitbereich</dt>
        <dd>Filtern Sie den Verlauf über die Zeitsteuerung unter der Suchleiste nach einem Zeitbereich.</dd>
        <dt><v-icon icon="mdi-account-circle" /> Alle / Meine</dt>
        <dd>Administratoren können zwischen dem Verlauf aller Benutzer und nur ihrem eigenen umschalten. Eine Suche mit <code>user ==</code> oder <code>user !=</code> wählt die Benutzer selbst aus, daher ist die Schaltfläche dann deaktiviert.</dd>
        <dt><v-icon icon="mdi-sort" /> Sortieren</dt>
        <dd>Sortieren Sie den Verlauf durch Klicken auf eine beliebige Spaltenüberschrift.</dd>
        <dt><v-icon icon="mdi-plus" /> Erweitern</dt>
        <dd>Zeigt weitere Informationen zu einem Verlaufseintrag an.</dd>
        <dt><v-icon icon="mdi-folder-open" /> Öffnen</dt>
        <dd>
          „Springt“ zum Verlaufseintrag und öffnet die Seite, von der die Aktion/Abfrage ausgelöst wurde.
          Dies ist nur für die wichtigsten GET-Anfragen von einer Seite innerhalb der Anwendung verfügbar.
        </dd>
        <dt><v-icon icon="mdi-trash-can-outline" /> Löschen</dt>
        <dd>Administratoren mit der Berechtigung zur Datenentfernung können Verlaufseinträge löschen.</dd>
      </dl>

      <hr>

      <!-- UPLOAD -->
      <h3 id="upload">
        <v-icon icon="mdi-tray-arrow-up" />&nbsp;
        Hochladen
      </h3>
      <p>
        Die Seite „Hochladen“ lädt eine PCAP-Datei zur Verarbeitung durch Arkime hoch, optional mit kommagetrennten Tags, die ihren Sitzungen hinzugefügt werden.
        Sie erscheint nur, wenn Ihr Administrator einen <code>uploadCommand</code> konfiguriert hat und Sie eine der
        <code>uploadRoles</code> besitzen (standardmäßig arkimeUser).
      </p>

      <hr>

      <!-- SETTINGS -->
      <h3 id="settings">
        <v-icon icon="mdi-cog" />&nbsp;
        Einstellungen
      </h3>
      <p>
        Auf der Seite „Einstellungen“ werden allgemeine benutzerbezogene Einstellungen verwaltet; sie ist in mehrere Registerkarten unterteilt.
        Ein Administrator kann die Einstellungen jedes Benutzers ändern.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-cog" />&nbsp;
          Allgemein
        </h6>
        <div>
          Hier kann ein Benutzer:
          <ul>
            <li>Sein Zeitzonenformat (lokal, lokal mit Zeitzone oder UTC) verwalten und festlegen, ob Millisekunden angezeigt werden</li>
            <li>Seine Startseite festlegen (Arkime, Sitzungen oder Erkennungen)</li>
            <li>Den niedrigsten Schweregrad festlegen, der einen Punkt im Menü Erkennungen zeigt (Hoch, Mittel, Niedrig, Info oder Aus)</li>
            <li>Festlegen, welche Registerkarte der Sitzungsdetails zuerst geöffnet wird (Details, Pakete, Shark oder die zuletzt verwendete)</li>
            <li>Sein Standardformat für Pakete in den Sitzungsdetails festlegen</li>
            <li>Seine Standardanzahl zurückgegebener Pakete festlegen</li>
            <li>Den Standard für das Ein- oder Ausblenden der Paketinformationen (Zeitstempel) festlegen</li>
            <li>Verwalten, ob beim Laden der Seite „Sitzungen“ eine Abfrage ausgelöst wird</li>
            <li>Seine Standardsortierung der Sitzungstabelle festlegen</li>
            <li>Sein Standardfeld für die SPI-Grafik festlegen</li>
            <li>Seine Standard-Quell- und -Zielfelder für Verbindungen festlegen, die von den Verbindungsgraphen der SPI-Grafik verwendet werden</li>
            <li>Bis zu 4 Zeitleisten-Datenfilter auswählen, also die Metriken, die die Zeitleistengraphen und die SPI-Grafik anbieten</li>
            <li>Tags in den Sitzungen ausblenden</li>
          </ul>
        </div>
        <h6>
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Arkime-Dashboards
        </h6>
        <p>
          Hier kann ein Benutzer die von ihm erstellten oder mit ihm geteilten
          <a href="help#arkime">Dashboards</a> umbenennen, teilen, ihre Widgets umsortieren, sie als Standard festlegen und löschen.
          Die Widgets selbst werden auf der Seite „Arkime“ bearbeitet.
        </p>
        <h6>
          <v-icon icon="mdi-view-column" />&nbsp;
          Spalten-, Info-Feld- &amp; SPI-Ansicht-Layouts
        </h6>
        <p>
          Hier kann ein Benutzer seine gespeicherten Spaltenlayouts der Sitzungstabelle, Feld-Layouts der Spalte „Info“
          und Feld-Layouts der SPI-Ansicht bearbeiten, teilen und löschen, einschließlich der Feldreihenfolge (und bei Spaltenlayouts der Sortierung).
        </p>
        <h6>
          <v-icon icon="mdi-chart-bar" />&nbsp;
          SPI-Grafiken
        </h6>
        <p>
          Hier kann ein Benutzer die <a href="help#savedGraphs">auf der Seite „SPI-Grafik“ gespeicherten Graphen</a> öffnen, bearbeiten, teilen und löschen.
        </p>
        <h6>
          <v-icon icon="mdi-brush" />&nbsp;
          Themen
        </h6>
        <p>
          Hier kann ein Benutzer aus mehreren vordefinierten Themen für die Benutzeroberfläche sowie ein Logo auswählen.
          Das Thema wird in Ihrem Konto gespeichert und gilt für alle Arkime-Apps.
          Wer abenteuerlustig und vielleicht ein wenig waghalsig ist, kann ein eigenes benutzerdefiniertes Thema erstellen und teilen.
          <br>
          <em>
            <strong>Hinweis:</strong>
            Seien Sie mit dieser Funktion vorsichtig; die Benutzeroberfläche lässt sich leicht völlig unbrauchbar machen.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-lock" />&nbsp;
          Passwort
        </h6>
        <p>
          Hier kann ein Benutzer sein Passwort ändern.
        </p>
        <h6>
          <v-icon icon="mdi-two-factor-authentication" />&nbsp;
          Zwei-Faktor-Authentifizierung
        </h6>
        <p>
          Hier kann ein Administrator die Zwei-Faktor-Authentifizierung für sein Konto einschalten, indem er mit einer Authenticator-App
          einen QR-Code scannt, oder sie mit einem Code wieder ausschalten.
        </p>
        <h6>
          <v-icon icon="mdi-eye" />&nbsp;
          Ansichten
        </h6>
        <p>
          Hier kann ein Benutzer gespeicherte Ansichten verwalten: sie aktualisieren, löschen, kopieren, teilen oder an einen anderen Benutzer übertragen.
          In diesem Abschnitt kann ein Benutzer auch eine neue Ansicht erstellen.
          Weitere Informationen finden Sie im Abschnitt <a
            href="help#views"
            class="no-decoration">Ansichten</a>.
        </p>
        <h6>
          <v-icon icon="mdi-format-list-bulleted" />&nbsp;
          Verknüpfungen
        </h6>
        <p>
          Hier kann ein Benutzer Verknüpfungen erstellen, aktualisieren und löschen.
          Verknüpfungen sind Listen von IPs, Zeichenfolgen oder Zahlen, die in Suchabfragen verwendet werden können.
          Erstellen Sie zum Beispiel eine Liste von IPs und verwenden Sie sie in einem
          Abfrageausdruck <code>ip.src == $MY_IPS</code>. Benutzer können
          Verknüpfungen mit bestimmten Benutzern teilen, indem sie die userId jedes Benutzers angeben.
          Benutzer können Verknüpfungen mit mehreren Benutzern teilen, indem sie sie mit
          Rollen teilen. Wird zum Beispiel mit der Rolle „arkimeUser“ geteilt, steht
          die Verknüpfung jedem Benutzer zur Verfügung, der Zugriff auf Arkime hat.
          <br>
          <strong>Tipp:</strong> Verwenden Sie <code>$</code>, um Verknüpfungen
          in Suchausdrücken automatisch zu vervollständigen.
          <br>
          <strong>Hinweis:</strong> Wenn Ihre Cluster mit usersElasticsearch
          und cronQueries konfiguriert sind, werden Verknüpfungen clusterübergreifend synchronisiert und stehen
          auf allen Clustern zur Verfügung, die Zugriff auf das usersElasticsearch haben.
          <a
            href="https://arkime.com/settings#userselasticsearch"
            class="no-decoration">
            Weitere Informationen finden Sie in den Einstellungen.
          </a>
          Es kann bis zu einer Minute dauern, bis die Verknüpfungen auf alle Cluster synchronisiert sind.
        </p>
        <h6>
          <v-icon icon="mdi-bell" />&nbsp;
          Benachrichtiger
        </h6>
        <p>
          Hier kann ein <strong>Administrator</strong> Benachrichtiger erstellen, aktualisieren, testen, teilen und löschen.
          Verfügbar sind die Benachrichtiger Slack, Microsoft Teams, E-Mail, Twilio, Pushover, Syslog und SNMP.
          Mit Benachrichtigern können Benutzer darüber informiert werden, dass periodische Abfragen passende Sitzungen gefunden haben oder dass Jagden Treffer haben.
          Benachrichtiger melden sich alle <strong>10</strong> Minuten, wenn es <strong>neue</strong> Treffer gibt.
        </p>
      </div>

      <hr>

      <!-- ADMIN -->
      <h3 id="admin">
        <v-icon icon="mdi-shield-crown-outline" />&nbsp;
        Verwaltung
      </h3>
      <p>
        Der Bereich „Verwaltung“ des Menüs „System“ in der Navigationsleiste enthält die Verwaltungsseiten.
        Jede Seite wird nur den Benutzern angezeigt, die sie verwenden dürfen, und der Bereich ist ausgeblendet, wenn Sie keine davon verwenden dürfen.
      </p>
      <div>
        <h6 id="users">
          <v-icon icon="mdi-account-multiple" />&nbsp;
          Benutzer
        </h6>
        <p>
          Auf der Seite „Benutzer“ kann ein <code>usersAdmin</code> sowohl Benutzer als auch Rollen für das gesamte Arkime-Ökosystem hinzufügen, ändern und löschen.
          Arkime hat integrierte Rollen, die steuern, wie auf die verschiedenen Subsysteme zugegriffen wird.
          Sie können außerdem benutzerdefinierte Rollen erstellen, die zum Teilen verschiedener Elemente dienen.
          Für Rollen wird eine einfache Vererbung unterstützt: Wenn Sie also eine Rolle „team“ erstellen und ihr die Rolle cont3xtUser zuweisen,
          erhält jeder Benutzer, dem die neue Rolle „team“ zugewiesen wird, auch die Rolle „cont3xtUser“.
          Eine benutzerdefinierte Rolle kann Rollenzuweiser benennen, die auf der Seite „Rollen“ Benutzer zu dieser Rolle hinzufügen und daraus entfernen können.
        </p>

        <p>Systemrollen:</p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>superAdmin</dt>
          <dd>Hat alle Systemrollen zugewiesen. Kann nur von einem anderen superAdmin zugewiesen werden. Nur Benutzer mit der Rolle superAdmin können anderen Benutzern Admin-Rollen zuweisen.</dd>
          <dt>usersAdmin</dt>
          <dd>Kann über die Seite „Benutzer“ Benutzer hinzufügen/ändern/löschen, ausgenommen superAdmin-Benutzer. Benutzer mit der Rolle usersAdmin können Admin-Rollen entziehen, sie aber anderen Benutzern nicht zuweisen.</dd>
          <dt>arkimeAdmin</dt>
          <dd>Kann Arkime konfigurieren und Daten anderer Arkime-Benutzer einsehen und erhält automatisch die Rolle arkimeUser.</dd>
          <dt>arkimeUser</dt>
          <dd>Kann die Arkime-Viewer-Anwendung verwenden</dd>
          <dt>cont3xtAdmin</dt>
          <dd>Kann Cont3xt konfigurieren und Daten anderer Cont3xt-Benutzer einsehen und erhält automatisch die Rolle cont3xtUser.</dd>
          <dt>cont3xtUser</dt>
          <dd>Kann die Cont3xt-Anwendung verwenden</dd>
          <dt>parliamentAdmin</dt>
          <dd>Kann Parliament konfigurieren und erhält automatisch die Rolle parliamentUser.</dd>
          <dt>parliamentUser</dt>
          <dd>Kann Probleme und Benachrichtigungen in Parliament verwerfen. Anders als bei anderen Rollen ist für die Nutzung von Parliament als Dashboard keine Rolle erforderlich</dd>
          <dt>wiseAdmin</dt>
          <dd>Kann WISE konfigurieren und erhält automatisch die Rolle wiseUser.</dd>
          <dt>wiseUser</dt>
          <dd>Kann über die WISE-Oberfläche Abfragen ausführen und Statistiken ansehen</dd>
          <dt>dbAdmin</dt>
          <dd>Kann die Verwaltungsseite „Datenbank“ und die Aktionen für ES-Indizes, -Shards und -Aufgaben verwenden. Kombinieren Sie sie mit arkimeUser; diese Rolle verlangt der Viewer, um überhaupt jemanden hereinzulassen.</dd>
          <dt>mcpUser</dt>
          <dd>Kann den MCP-Endpunkt (Model Context Protocol) verwenden, zusammen mit der Benutzerrolle der jeweiligen App.</dd>
        </dl>

        <p>
          Bei jedem hinzugefügten Benutzer müssen Sie die Standardberechtigungen zuweisen und manchmal ändern.
          Bei einer Rolle kann jede Berechtigung geerbt, ein- oder ausgeschaltet sein.
        </p>

        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Aktiviert</dt>
          <dd>Ob dieser Benutzer/diese Rolle überhaupt verwendet werden kann</dd>
          <dt>Web-Oberfläche</dt>
          <dd>Ob dieser Benutzer die Web-Oberfläche verwenden kann oder nur API-Aufrufe</dd>
          <dt>Web-Authentifizierungs-Header</dt>
          <dd>Ob dieser Benutzer über die Einstellung für den Web-Authentifizierungs-Header authentifiziert werden kann oder nur per Digest</dd>
          <dt>Arkime E-Mail-Suche deaktivieren</dt>
          <dd>Ob der Benutzer die Suchkriterien email.* verwenden können soll; beim Öffnen einer Sitzung sieht er die E-Mail-Felder weiterhin, kann nur nicht danach suchen.</dd>
          <dt>Arkime Datenentfernung deaktivieren</dt>
          <dd>Ob der Benutzer Daten, etwa Tags, entfernen können soll</dd>
          <dt>Arkime Jagd deaktivieren</dt>
          <dd>Ob der Benutzer neue Arkime-Jagden erstellen können soll</dd>
          <dt>Arkime Statistikseite ausblenden</dt>
          <dd>Ob der Benutzer die Registerkarten der Arkime-Seite „Statistik“ sehen können soll</dd>
          <dt>Arkime Dateiseite ausblenden</dt>
          <dd>Ob der Benutzer die Arkime-Seite „Dateien“ sehen können soll</dd>
          <dt>Arkime Erkennungen ausblenden</dt>
          <dd>Ob der Benutzer die Seite „Erkennungen“ sehen können soll. Erkennungen werden nicht durch den erzwungenen Ausdruck gefiltert</dd>
          <dt>Featherprint ausblenden</dt>
          <dd>Ob der Benutzer die Seite „Featherprint“ sehen können soll. Featherprint-Geräte und -Warnungen werden nicht durch den erzwungenen Ausdruck gefiltert</dd>
          <dt>Arkime PCAP ausblenden</dt>
          <dd>Ob der Benutzer beim Öffnen einer Sitzung den PCAP-Abschnitt sehen soll</dd>
          <dt>Arkime PCAP-Download deaktivieren</dt>
          <dd>Ob der Benutzer PCAP-Dateien herunterladen können soll</dd>
          <dt>Erzwungener Ausdruck</dt>
          <dd>Ein Arkime-Suchausdruck, der stillschweigend allen Abfragen hinzugefügt wird. Nützlich, um einzuschränken, auf welche Sitzungen zugegriffen werden kann (z. B. welche Knoten oder IPs).</dd>
          <dt>Abfragezeitlimit</dt>
          <dd>Beschränkt das maximale Zeitfenster einer Abfrage</dd>
        </dl>
        <p>
          Ein <code>usersAdmin</code> kann außerdem den Verlauf eines Benutzers ansehen, die Benutzer als CSV herunterladen und (mit <code>arkimeAdmin</code>)
          die Einstellungen eines Benutzers ändern.
          Suchen Sie nach <code>!role</code>, um Benutzer ohne eine Rolle zu finden.
        </p>

        <h6 id="roles">
          <v-icon icon="mdi-account-key" />&nbsp;
          Rollen
        </h6>
        <p>
          Die Seite „Rollen“ listet die benutzerdefinierten Rollen auf, für die Sie Rollenzuweiser sind,
          und lässt Sie Benutzer zu ihnen hinzufügen und daraus entfernen.
        </p>

        <h6 id="banner">
          <v-icon icon="mdi-bullhorn" />&nbsp;
          Banner
        </h6>
        <p>
          Ein <code>arkimeAdmin</code> kann oben im Viewer ein Banner anzeigen: eine Info-, Warn- oder kritische Meldung,
          mit optionalem Laufschrift-, Blink- oder Regenbogeneffekt und einem optionalen Zeitpunkt, ab dem es nicht mehr angezeigt wird.
          „Mit allen Apps synchronisieren“ ( <v-icon icon="mdi-sync" /> ) kopiert das Banner nach Cont3xt, Parliament und WISE.
          Benutzer können das Banner schließen; es erscheint wieder, wenn es geändert wird.
        </p>

        <h6 id="esadmin">
          <v-icon icon="mdi-database-cog" />&nbsp;
          Datenbank
        </h6>
        <p>
          Ein <code>dbAdmin</code> kann hier Cluster-Einstellungen von OpenSearch/Elasticsearch ändern, etwa Festplatten-Watermarks, die Shard-Zuweisung,
          Limits für Wiederherstellung und Rebalancing sowie die Anzahl der Shards und Replikas für neue Sitzungsindizes,
          und kann fehlgeschlagene Shards erneut versuchen, einen Flush ausführen, den Cache leeren oder die Flood-Sperre des Clusters aufheben.
          Wird nur angezeigt, wenn der Cluster OpenSearch/Elasticsearch verwendet.
          <strong>Seien Sie vorsichtig</strong>, diese Einstellungen ändern den gesamten Cluster.
        </p>

        <h6 id="featherprintadmin">
          <v-icon icon="mdi-fingerprint" />&nbsp;
          Featherprint
        </h6>
        <p>
          Ein <code>arkimeAdmin</code> kann hier die Einstellungen, Standardwerte und überwachten Subnetze von <a href="help#featherprint">Featherprint</a> einsehen
          und mit „Jetzt scannen“ den Hintergrundscan sofort ausführen, statt auf den nächsten zu warten.
          Die Seite ist schreibgeschützt: Die Einstellungen stammen aus den <code>featherprint*</code>-Einstellungen und den
          Abschnitten <code>[featherprint-defaults]</code> und <code>[featherprint-subnet]</code> der Konfigurationsdatei,
          die die zu überwachenden Subnetze auflisten und festlegen, welche Änderungen Alarme auslösen.
          Der Scan läuft nur auf dem Viewer, der die periodischen Abfragen ausführt (<code>cronQueries</code>).
          Seine Alarme sind Erkennungen, und <code>detectionsTriageRoles</code> steuert, wer die Triage dafür durchführen kann.
        </p>

        <h6 id="viewconfig">
          <v-icon icon="mdi-cog-outline" />&nbsp;
          Konfiguration anzeigen
        </h6>
        <p>
          Zeigt die Konfiguration, mit der der Viewer tatsächlich läuft, einschließlich der <code>-o</code>-Überschreibungen von der Kommandozeile und der Einstellungen,
          die aus der Umgebung stammen; Geheimnisse sind dabei ausgeblendet.
          Filtern Sie nach Schlüssel oder Wert, und vergleichen Sie mit einem anderen Knoten, um nur die Unterschiede zu sehen.
          Wer sie sehen darf, legt <code>viewConfigMode</code> fest: superAdmin (der Standard), appAdmin (arkimeAdmin) oder off.
          Wenn Sie die Zwei-Faktor-Authentifizierung verwenden, werden Sie nach einem Code gefragt.
        </p>
      </div>

      <hr>

      <!-- HOT KEYS -->
      <h3 id="hotkeys">
        <v-icon icon="mdi-keyboard-outline" />&nbsp;
        Tastenkürzel
      </h3>
      <p>
        Halten Sie <code>shift</code> gedrückt und drücken Sie eine Taste. Tastenkürzel funktionieren nicht, während Sie in ein Eingabefeld tippen.
        Solange <code>shift</code> gedrückt ist, zeigen die Eulen-, Such- und Zeit-Symbole ihre Tasten an.
      </p>
      <p>
        <code>'shift + Q'</code> - setzt den Fokus auf die Abfrageleiste (oder auf das Filterfeld der Seiten Featherprint, Dateien, Verlauf und Statistik)
        <br>
        <code>'shift + T'</code> - öffnet die Zeitbereichsauswahl
        <br>
        <code>'shift + A'</code> - springt zur Seite „Arkime“
        <br>
        <code>'shift + S'</code> - springt zur Seite „Sitzungen“
        <br>
        <code>'shift + V'</code> - springt zur Seite „SPI-Ansicht“
        <br>
        <code>'shift + G'</code> - springt zur Seite „SPI-Grafik“
        <br>
        <code>'shift + C'</code> - springt zum Graphen „Verbindungen“ in der SPI-Grafik
        <br>
        <code>'shift + U'</code> - springt zur Seite „Jagd“
        <br>
        <code>'shift + I'</code> - springt zur Seite „Statistik“
        <br>
        <code>'shift + H'</code> - springt zu dieser Hilfeseite
        <br>
        <code>'shift + enter'</code> - löst die Suche/Aktualisierung aus
        <br>
        <code>'esc'</code> - entfernt den Fokus aus jedem Eingabefeld, schließt Popups und schließt den Hilfedialog zu den Tastenkürzeln
        <br>
        <code>'?'</code> - zeigt den Hilfedialog zu den Tastenkürzeln an
      </p>

      <hr>

      <!-- FIELDS -->
      <HelpFields :text="fieldsText">
        <v-icon icon="mdi-format-list-bulleted" />&nbsp;
        Felder
      </HelpFields>
    </div> <!-- End of page content -->
  </div> <!-- /help content -->
</template>

<script>
import helpPage from './helpPage.js';

export default {
  name: 'HelpDe',
  mixins: [helpPage],
  data () {
    return {
      // the side nav's text: one for every id in HelpNav.vue
      navTitles: {
        about: 'Über Arkime',
        links: 'Links',
        credits: 'Lizenzhinweise',
        navigation: 'Navigation',
        search: 'Suchleiste',
        searchControls: 'Bedienelemente',
        basic: 'Einfache Abfrage',
        timebounding: 'Zeitbereich',
        stringSearch: 'Zeichenfolgen',
        ipSearch: 'IP',
        numericSearch: 'Numerisch',
        dateSearch: 'Datum',
        fieldExistsSearch: 'Feld vorhanden',
        shortcutSearch: 'Verknüpfungen',
        examples: 'Beispiele',
        arkime: 'Arkime',
        dashboards: 'Dashboards',
        widgets: 'Widgets',
        dashboardVariables: 'Filtersteuerungen',
        sessions: 'Sitzungen',
        views: 'Ansichten',
        actions: 'Aktionen',
        visualizations: 'Visualisierungen',
        sessionsTable: 'Sitzungstabelle',
        sessionDetail: 'Sitzungsdetails',
        valueMenu: 'Wertmenüs',
        spiview: 'SPI-Ansicht',
        spigraph: 'SPI-Grafik',
        spigraphTypes: 'Graphentypen',
        spigraphSettings: 'Graph-Einstellungen',
        savedGraphs: 'Gespeicherte Graphen',
        connections: 'Verbindungsgraphen',
        hunt: 'Jagd',
        detections: 'Erkennungen',
        featherprint: 'Featherprint',
        files: 'Dateien',
        stats: 'Statistik',
        history: 'Verlauf',
        upload: 'Hochladen',
        settings: 'Einstellungen',
        admin: 'Verwaltung',
        users: 'Benutzer',
        roles: 'Rollen',
        banner: 'Banner',
        esadmin: 'Datenbank',
        featherprintadmin: 'Featherprint',
        viewconfig: 'Konfiguration anzeigen',
        hotkeys: 'Tastenkürzel',
        fields: 'Felder'
      },
      // the field list's text (HelpFields.vue)
      fieldsText: {
        name: 'Name',
        field: 'Feld',
        dbField: 'Datenbankfeld',
        operators: 'Operatoren',
        dataType: 'Datentyp',
        what: 'Was?',
        hideDbFields: 'Datenbankfelder ausblenden',
        displayDbFields: 'Datenbankfelder anzeigen',
        noResults: 'Keine Ergebnisse entsprechen Ihrer Suche',
        // a field's data type
        types: {
          ip: 'ip',
          lotermfield: 'Zeichenfolge in Kleinbuchstaben',
          termfield: 'Zeichenfolge mit Groß- und Kleinschreibung',
          uptermfield: 'Zeichenfolge in Großbuchstaben',
          integer: 'Ganzzahl',
          seconds: 'Datum und Uhrzeit'
        }
      },
      // the oldest tshark Arkime takes in each series, as tsharkMinText lists
      // them: keep {version} and {series}
      tsharkText: {
        min: '{version} oder neuer für {series}',
        minNewest: '{version} oder neuer für {series} und neuere Serien'
      }
    };
  }
};
</script>
