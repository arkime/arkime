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
        title="Über WISE" />
      <v-list-item
        href="help#links"
        prepend-icon="mdi-link"
        title="Links" />
      <v-list-item
        href="help#getStarted"
        prepend-icon="mdi-play-circle"
        title="Erste Schritte" />
      <v-list-item
        href="help#query"
        prepend-icon="mdi-magnify"
        title="Abfrage" />
      <v-list-item
        href="help#stats"
        prepend-icon="mdi-chart-bar"
        title="Statistik" />
      <v-list-item
        href="help#sources"
        title="Quellen"
        class="nested" />
      <v-list-item
        href="help#types"
        title="Typen"
        class="nested" />
      <v-list-item
        href="help#config"
        prepend-icon="mdi-cog"
        title="Konfiguration" />
      <v-list-item
        href="help#configWiseService"
        title="WISE-Dienst"
        class="nested" />
      <v-list-item
        href="help#configCache"
        title="WISE-Cache"
        class="nested" />
      <v-list-item
        href="help#configSources"
        title="WISE-Quellen"
        class="nested" />
      <v-list-item
        href="help#settings"
        prepend-icon="mdi-cog-outline"
        title="Einstellungen" />
    </v-list> <!-- /side navbar -->

    <!-- page content -->
    <div class="mt-5 ms-4 me-4 navbar-offset">
      <h3 id="about">
        <v-icon
          icon="mdi-help-circle"
          class="me-2" />
        Über WISE
      </h3>
      <p class="lead">
        <strong>
          WISE
        </strong>
      </p>
      <p class="lead">
        WISE ist ein Framework zur Einbindung von Datenfeeds in Arkime, wo sie
        dazu dienen, die Sitzungsmetadaten anzureichern.
        Die Datenfeeds können aus lokalen Dateien, entfernten URLs oder kommerziellen
        Diensten wie OpenDNS, Emerging Threats Pro und anderen stammen.
        Die Datenfeeds können nahezu jedes Arkime-Feld setzen oder sogar neue Arkime-Felder anlegen.
        Betrachten Sie WISE als die nächste und bessere Version des tagger-Plugins.
      </p>

      <v-divider class="my-3" />

      <h3 id="links">
        <v-icon
          icon="mdi-link"
          class="me-2" />
        Links
      </h3>
      <div class="wise-help-links">
        <a href="https://arkime.com/wise">Alles über WISE</a> |
        <a href="https://arkime.com/wisesources">WISE-Quellen erstellen</a> |
        <a href="https://arkime.com/wiseapi">WISE-API</a>
      </div>

      <v-divider class="my-3" />

      <h3 id="getStarted">
        <v-icon
          icon="mdi-play-circle"
          class="me-2" />
        Erste Schritte
      </h3>

      <div>
        Die Einrichtung von WISE für die Verwendung mit Arkime erfolgt in mehreren Schritten.
        <ol>
          <li>
            In config.ini müssen Sie einige Änderungen vornehmen.
            Fügen Sie wise.so zur Zeile plugins hinzu.
            Setzen Sie wiseURL so, dass sie auf Host und Port von WISE verweist.
            Fügen Sie wise.js zur Zeile viewerPlugins hinzu.
            Weitere Optionen finden Sie unter <a
              href="https://arkime.com/wise"
              class="no-decoration"
              target="_blank">
              arkime.com/wise</a>.
            Beispiel:
            <pre>
              plugins=wise.so
              viewerPlugins=wise.js
              wiseURL=http://localhost:8081
            </pre>
          </li>
          <li>
            Sie müssen im WISE-Dienst Quellen bereitstellen, entweder über die Datei wise.ini oder mit dem Konfigurations-Builder
          </li>
          <li>
            Sie müssen alle capture- und viewer-Prozesse mit der neuen config.ini neu starten
          </li>
        </ol>
      </div>

      <v-divider class="my-3" />

      <h3 id="query">
        <v-icon
          icon="mdi-magnify"
          class="me-2" />
        Abfrage
      </h3>

      <p>
        Auf der Seite „Abfrage“ der WISE-Oberfläche suchen Sie nach Indikatoren und testen, was WISE über sie weiß.
        Das ist im Grunde dasselbe, was capture mit dem WISE-Plugin tut, nur benutzerfreundlich.
      </p>
      <p>
        Wählen Sie eine einzelne Quelle oder durchsuchen Sie alle, wählen Sie den Typ des Indikators (ip, domain, md5 und so weiter)
        und geben Sie den nachzuschlagenden Wert ein. Die Ergebnisse können als Tabelle, JSON oder CSV angezeigt werden.
      </p>

      <v-divider class="my-3" />

      <h3 id="stats">
        <v-icon
          icon="mdi-chart-bar"
          class="me-2" />
        Statistik
      </h3>

      <p>
        Die Seite „Statistik“ zeigt Statistiken zu Ihrer WISE-Konfiguration.
      </p>

      <h6 id="sources">
        Quellen
      </h6>
      <p>
        Die Registerkarte „Quellen“ listet Ihre WISE-Quellen auf und zeigt, wie viele Anfragen jede verarbeitet hat,
        wie oft der Cache verwendet wurde, die durchschnittliche Antwortzeit der letzten Zeit und wie viele Elemente jede enthält.
      </p>

      <h6 id="types">
        Typen
      </h6>
      <p>
        Die Registerkarte „Typen“ zeigt für jeden Indikatortyp (ip, domain, md5 und so weiter) die Anzahl der Anfragen, der Funde und der Cache-Zugriffe.
      </p>

      <v-divider class="my-3" />

      <h3 id="config">
        <v-icon
          icon="mdi-cog"
          class="me-2" />
        Konfiguration
      </h3>

      <p>
        Auf der Seite „Konfiguration“ konfigurieren Sie Ihren WISE-Dienst, den Cache und die WISE-Quellen.
        <br>
        <strong>Hinweis:</strong> WISE muss mit der Option <code>--webconfig</code> gestartet werden,
        damit Änderungen von dieser Seite gespeichert werden können, und Sie müssen bei jeder Änderung
        den Konfigurations-PIN-Code eingeben. Er steht in den Logs, die beim Ausführen
        von WISE erzeugt werden. Suchen Sie nach <code>IMPORTANT - Config pin code is</code>
        <br>
        Eine neue oder geänderte URL, ein Host oder ein Dateipfad muss in der Vertrauensdatei stehen,
        <code>/opt/arkime/etc/wise.webconfig.yml</code> oder der mit <code>--webconfig-trust</code> angegebenen Datei.
        Ohne diese Datei gelten nur localhost, 127.0.0.1, ::1 und <code>/opt/arkime/etc/wise</code> als vertrauenswürdig.
      </p>

      <h6 id="configWiseService">
        WISE-Dienst konfigurieren
      </h6>
      <p>
        Auf der Registerkarte wiseService konfigurieren Sie Ihren WISE-Dienst.
        Die Einstellungen für Authentifizierung, Benutzerdatenbank und sourcePath haben ein Schloss, sie können nur in der WISE-Konfigurationsdatei geändert werden, nicht auf dieser Seite.
      </p>

      <h6 id="configCache">
        WISE-Cache konfigurieren
      </h6>
      <p>
        Auf der Registerkarte cache legen Sie fest, wie WISE die Ergebnisse von Quellen
        zwischenspeichert, die das unterstützen. Eine Redis-Installation ist besonders nützlich,
        wenn es mehrere WISE-Server gibt oder sehr viele Ergebnisse zwischenzuspeichern sind.
      </p>

      <h6 id="configSources">
        WISE-Quellen konfigurieren
      </h6>
      <p>
        Die übrigen Registerkarten auf dieser Seite führen Ihre WISE-Quellen auf.
        Verwenden Sie dieses Werkzeug, statt sie von Hand anzulegen und zu konfigurieren.
      </p>

      <div class="ms-4">
        <h6>
          <v-icon
            icon="mdi-plus"
            class="me-2" />
          Quellen hinzufügen
        </h6>
        <p>
          Um eine Quelle hinzuzufügen, klicken Sie einfach auf „Erstellen“. Anschließend können Sie
          sie oder jede andere bereits hinzugefügte Quelle weiter konfigurieren.
        </p>
        <h6>
          <v-icon
            icon="mdi-download"
            class="me-2" />
          Konfiguration importieren
        </h6>
        <p>
          Sie können auch eine JSON- oder INI-Konfiguration importieren, indem Sie auf die Schaltfläche „Importieren“
          klicken. Fügen Sie Ihre Konfigurationsdatei in den Textbereich ein und konfigurieren Sie
          sie dann weiter.
        </p>
        <h6>
          <v-icon
            icon="mdi-pencil"
            class="me-2" />
          Quelle bearbeiten
        </h6>
        <p>
          Bei Quellen, die bearbeitet werden können (etwa Dateiquellen), klicken Sie auf „Bearbeiten“, um die WISE-Quelldatei direkt zu bearbeiten. Die Datei wird
          bei Änderungen automatisch neu geladen, und die entsprechenden Daten werden
          sofort in WISE geladen.
        </p>
        <h6>
          <v-icon
            icon="mdi-eye"
            class="me-2" />
          Quelle ansehen
        </h6>
        <p>
          Bei Quellen, die das unterstützen, klicken Sie auf „Anzeigen“, um die Daten zu sehen, die die Quelle geladen hat.
        </p>
      </div>

      <v-divider class="my-3" />

      <h3 id="settings">
        <v-icon
          icon="mdi-cog-outline"
          class="me-2" />
        Einstellungen
      </h3>

      <p>
        Auf der Seite „Einstellungen“ können Sie ein Thema auswählen oder Ihr eigenes erstellen.
        Themen werden in Ihrem Konto gespeichert und gelten für alle Arkime-Apps.
      </p>
    </div> <!-- /page content -->
  </div>
</template>
