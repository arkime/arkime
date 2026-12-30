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
              title="Über Parliament" />
            <v-list-item
              href="help#dashboard"
              prepend-icon="mdi-speedometer"
              title="Dashboard" />
            <v-list-item
              href="help#issues"
              prepend-icon="mdi-alert"
              title="Probleme" />
            <v-list-item
              href="help#settings"
              prepend-icon="mdi-cog-outline"
              title="Einstellungen" />
            <v-list-item
              href="help#general"
              title="Allgemein"
              class="nested" />
            <v-list-item
              href="help#notifiers"
              title="Benachrichtigungen"
              class="nested" />
            <v-list-item
              href="help#themes"
              title="Themen"
              class="nested" />
            <v-list-item
              href="help#admin"
              prepend-icon="mdi-shield-crown-outline"
              title="Verwaltung" />
          </v-list>
        </v-col>

        <v-col class="mt-2 mb-3">
          <!-- about -->
          <h2 id="about">
            <v-icon icon="mdi-help-circle" />&nbsp;
            Über Parliament
          </h2>
          <p class="lead">
            <strong>
              Parliament enthält eine gruppierte Liste Ihrer Arkime-Cluster.
            </strong>
          </p>
          <p class="lead">
            Mit Parliament können Benutzer den Status jedes Arkime-Clusters einsehen und
            zu jedem Cluster navigieren.
          </p>
          <!-- /about -->

          <v-divider class="my-3" />

          <!-- dashboard -->
          <h2 id="dashboard">
            <v-icon icon="mdi-speedometer" />&nbsp;
            Parliament-Dashboard
          </h2>
          <p class="lead">
            Das Parliament-Dashboard enthält Links, den ES-Zustand und die Probleme jedes Arkime-Clusters.
          </p>
          <p>
            Auf der Dashboard-Seite können Benutzer die Arkime-Cluster in Ihrem Parliament ansehen und mit ihnen interagieren.
            Sie können nach Arkime-Clustern in Ihrem Parliament suchen, das Aktualisierungsintervall der Daten ändern
            (Standard sind 15 Sekunden)
            und den Mauszeiger über Probleme und ES-Zustandsanzeigen bewegen, um weitere Informationen zu erhalten.
          </p>
          <p>
            <strong>Nach der Anmeldung</strong> kann ein parliamentUser Probleme für jeden Cluster bestätigen und ignorieren.
            Ein parliamentAdmin kann das Parliament im Bearbeitungsmodus ändern. Um in diesen Modus zu wechseln, betätigen Sie den Schalter oben rechts
            (unterhalb der Navigationsleiste). Nun können Sie Gruppen und Cluster in Ihrem Parliament hinzufügen, ändern, löschen und neu anordnen.
          </p>
          <p>
            Jeder Cluster kann zwei URLs haben, eine für Menschen und eine für Parliament:
          </p>
          <ul>
            <li>
              <strong>Cluster-URL (für Benutzer):</strong>
              Die Adresse, die Benutzer im Browser öffnen, um dieses Arkime zu erreichen. Die Links im Parliament führen hierhin. Verwenden Sie daher die Adresse des Reverse-Proxys, falls es einen gibt.
            </li>
            <li>
              <strong>Lokale URL (für Parliament):</strong>
              Die Adresse, über die Parliament selbst Zustand und Statistiken direkt vom Viewer abruft, ohne Reverse-Proxy dazwischen. Benutzer sehen sie nie. Leer lassen, um die Cluster-URL zu verwenden.
            </li>
          </ul>
          <p>
            Mit der Schaltfläche <strong>Testen</strong> neben jeder URL können Sie sie prüfen. Bei der Cluster-URL wird die Adresse in einem neuen Tab geöffnet, bei der lokalen URL stellt Parliament selbst die Verbindung her und zeigt das Ergebnis an.
          </p>
          <p>
            Jeder Cluster hat einen Typ, der steuert, was das Parliament mit ihm macht:
          </p>
          <ul>
            <li>
              <strong>Normal:</strong>
              Warnungen, Statistiken, Zustand und ein Link zum Cluster.
            </li>
            <li>
              <strong>Keine Warnungen:</strong>
              Statistiken, Zustand und ein Link zum Cluster, aber keine Warnungen.
            </li>
            <li>
              <strong>Multiviewer:</strong>
              Zustand und ein Link zum Cluster, aber keine Warnungen oder Statistiken.
            </li>
            <li>
              <strong>Deaktiviert:</strong>
              keine Warnungen, keine Statistiken, kein Zustand und kein Link zum Cluster.
            </li>
          </ul>
          <!-- /dashboard -->

          <v-divider class="my-3" />

          <!-- issues -->
          <h2 id="issues">
            <v-icon icon="mdi-alert" />&nbsp;
            Probleme
          </h2>
          <p class="lead">
            Die Seite „Probleme“ enthält eine Liste der Probleme, die in Ihrem Parliament auftreten.
          </p>
          <p>
            <strong>Nach der Anmeldung</strong> können ein parliamentUser und ein parliamentAdmin
            Probleme für jeden Cluster ignorieren, bestätigen und bestätigte Probleme entfernen.
          </p>
          <p>
            <v-icon icon="mdi-check" />&nbsp;
            <strong>Bestätigte Probleme</strong> erscheinen nicht auf der Parliament-Hauptseite,
            bleiben aber hier (ausgegraut) stehen, bis sie entfernt werden
            (über die Papierkorb-Schaltfläche oder indem Sie abwarten, bis sie nach der eingestellten Zeit automatisch entfernt werden).
          </p>
          <p>
            <v-icon icon="mdi-eye-off" />&nbsp;
            <strong>Ignorierte Probleme</strong> erscheinen nicht auf der Parliament-Hauptseite,
            bleiben aber hier (ausgegraut) stehen, bis das Ignorieren aufgehoben wird
            (über die Dropdown-Schaltfläche zum Ignorieren oder automatisch, nachdem die eingestellte Ignorierzeit abgelaufen ist).
          </p>

          <p>
            Es gibt unter anderem folgende Problemtypen:
          </p>
          <ul>
            <li>
              <strong>ES Ausfall:</strong>
              OpenSearch/Elasticsearch war nicht erreichbar
              <em class="text-medium-emphasis">(in den Einstellungen konfigurierbar)</em>.
            </li>
            <li>
              <strong>Veraltet:</strong>
              Der Capture-Knoten hat sich nicht gemeldet
              <em class="text-medium-emphasis">(in den Einstellungen konfigurierbar)</em>.
            </li>
            <li>
              <strong>Wenig Pakete:</strong>
              Der Capture-Knoten empfängt nur wenige Pakete
              <em class="text-medium-emphasis">(in den Einstellungen konfigurierbar)</em>.
            </li>
            <li>
              <strong>ES Rot:</strong>
              Der von der Zustandsprüfung des Clusters zurückgegebene OpenSearch/Elasticsearch-Status war ROT.
            </li>
            <li>
              <strong>ES Verloren:</strong>
              Der Capture-Knoten überlastet OpenSearch/Elasticsearch und verwirft nun Bulk-Inserts.
            </li>
            <li>
              <strong>Wenig Speicherplatz:</strong>
              Der Capture-Knoten hat wenig Speicherplatz. Kann als Prozentwert oder als Schwellenwert in GB konfiguriert werden. Standard sind 4 %.
              <em class="text-medium-emphasis">(in den Einstellungen konfigurierbar)</em>.
            </li>
            <li>
              <strong>Wenig ES-Speicherplatz:</strong>
              Ein OpenSearch/Elasticsearch-Knoten hat wenig Speicherplatz. Kann als Prozentwert oder als Schwellenwert in GB konfiguriert werden. Standard sind 15 %.
              <em class="text-medium-emphasis">(in den Einstellungen konfigurierbar)</em>.
            </li>
          </ul>
          <!-- /issues -->

          <v-divider class="my-3" />

          <!-- settings -->
          <h2 id="settings">
            <v-icon icon="mdi-cog-outline" />&nbsp;
            Einstellungen
          </h2>
          <p class="lead">
            Auf der Einstellungsseite, die Sie im Menü „System“ unter „Verwaltung“ finden, konfigurieren Sie Ihr Parliament nach Ihren Anforderungen.
          </p>
          <p>
            <em>
              <strong>Hinweis:</strong> Um diese Seite zu sehen, müssen Sie als parliamentAdmin angemeldet sein.
            </em>
          </p>

          <div class="ms-4">
            <!-- general -->
            <h4 id="general">
              <v-icon icon="mdi-cog" />&nbsp;
              Allgemein
            </h4>
            <p>
              Der Abschnitt „Allgemein“ enthält einige Einstellungen, die die Probleme in Ihrem Parliament betreffen:
            </p>
            <ul>
              <li>
                <strong>Capture-Knoten müssen sich so oft melden</strong>
                legt fest, wie weit der Zeitstempel eines Knotens im Cluster hinter der aktuellen Zeit zurückliegen darf.
                Überschreitet der Zeitstempel diese Zeitvorgabe, wird dem Cluster ein Problem vom Typ <strong>Veraltet</strong>
                hinzugefügt.
                <br>
                <em class="text-medium-emphasis">
                  Der Standardwert dieser Einstellung ist <strong>30 Sekunden</strong>.
                </em>
              </li>
              <li>
                <strong>OpenSearch/Elasticsearch-Abfrage-Timeout</strong> legt die maximale Dauer der OpenSearch/Elasticsearch-Statusabfrage
                fest. Überschreitet die Abfrage diese Zeitvorgabe, wird dem Cluster ein Problem vom Typ
                <strong>ES Ausfall</strong> hinzugefügt.
                <br>
                <em class="text-medium-emphasis">
                  Der Standardwert dieser Einstellung ist <strong>5 Sekunden</strong>.
                </em>
              </li>
              <li>
                <strong>Schwellenwert für wenige Pakete</strong> legt die Mindestanzahl von Paketen fest, die
                der Capture-Knoten empfangen muss. Empfängt der Capture-Knoten nicht genügend Pakete,
                wird dem Cluster ein Problem vom Typ <strong>Wenig Pakete</strong> hinzugefügt. Sie können diesen Wert
                auf <strong>-1</strong> setzen, um dieses Problem ganz zu ignorieren. Zu dieser Einstellung gehört außerdem ein
                Zeitraum, der angibt, wie lange der Zustand anhalten muss, bevor dem Cluster ein Problem hinzugefügt wird.
                <br>
                <em class="text-medium-emphasis">
                  Der Standardwert dieser Einstellung ist <strong>0 Pakete</strong> für
                  <strong>10 Sekunden</strong>.
                </em>
              </li>
              <li>
                <strong>Alle Probleme entfernen nach</strong> legt fest, wann ein Problem entfernt wird, wenn es
                nicht erneut aufgetreten ist. Das Problem wird nach Ablauf dieser Zeit aus dem Cluster entfernt,
                sofern es nicht erneut aufgetreten ist.
                <br>
                <em class="text-medium-emphasis">
                  Der Standardwert dieser Einstellung ist <strong>60 Minuten</strong>.
                </em>
              </li>
              <li>
                <strong>Bestätigte Probleme entfernen nach</strong> legt fest, wann ein bestätigtes Problem
                entfernt wird. Das Problem wird nach Ablauf dieser Zeit aus dem Cluster entfernt
                (damit Sie Probleme nicht von Hand mit der Papierkorb-Schaltfläche entfernen müssen).
                <br>
                <em class="text-medium-emphasis">
                  Der Standardwert dieser Einstellung ist <strong>15 Minuten</strong>.
                </em>
              </li>
              <li>
                <strong>Schwellenwert für wenig Capture-Knoten-Speicherplatz</strong> legt fest, wie wenig freien Speicherplatz
                ein Capture-Knoten haben darf, als Prozentwert oder in GB. Liegt der freie Speicherplatz bei oder unter diesem
                Schwellenwert, wird dem Cluster ein Problem vom Typ <strong>Wenig Speicherplatz</strong> hinzugefügt.
                <br>
                <em class="text-medium-emphasis">
                  Der Standardwert dieser Einstellung ist <strong>4 %</strong>.
                </em>
              </li>
              <li>
                <strong>Schwellenwert für wenig ES-Knoten-Speicherplatz</strong> legt fest, wie wenig freien Speicherplatz
                ein OpenSearch/Elasticsearch-Knoten haben darf, als Prozentwert oder in GB. Liegt der freie Speicherplatz bei oder unter diesem
                Schwellenwert, wird dem Cluster ein Problem vom Typ <strong>Wenig ES-Speicherplatz</strong> hinzugefügt.
                <br>
                <em class="text-medium-emphasis">
                  Der Standardwert dieser Einstellung ist <strong>15 %</strong>.
                </em>
              </li>
              <li>
                <strong>WISE-URL</strong> und <strong>Cont3xt-URL</strong> fügen der Navigationsleiste Schaltflächen hinzu,
                die WISE und Cont3xt öffnen.
              </li>
              <li>
                <strong>Parliament-Hostname</strong> ist der Hostname, mit dem auf das
                Parliament-Dashboard zurückverlinkt wird. Aktivieren Sie das Kontrollkästchen daneben, um diesen Link in jede Warnung aufzunehmen.
              </li>
            </ul>
            <!-- /general -->

            <!-- notifiers -->
            <h4 id="notifiers">
              <v-icon
                icon="mdi-bell"
                class="me-2" />
              Benachrichtigungen
            </h4>
            <p>
              Im Abschnitt „Benachrichtigungen“ können Sie Warnungen für Ihr Parliament konfigurieren.
              Benutzer können benachrichtigt werden über:
            </p>
            <ol>
              <li>
                Slack
              </li>
              <li>
                Twilio
              </li>
              <li>
                E-Mail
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
              <strong>Hinweis:</strong>
              Jeder Benachrichtiger kann so konfiguriert werden, dass er bei unterschiedlichen Problemtypen warnt.
            </p>
            <!-- /notifiers -->

            <!-- themes -->
            <h4 id="themes">
              <v-icon
                icon="mdi-brush"
                class="me-2" />
              Themen
            </h4>
            <p>
              Im Abschnitt „Themen“ können Sie ein Thema auswählen oder Ihr eigenes erstellen.
              Themen werden in Ihrem Konto gespeichert und gelten für alle Arkime-Apps.
            </p>
            <!-- /themes -->
          </div>
          <!-- /settings -->

          <v-divider class="my-3" />

          <!-- admin -->
          <h2 id="admin">
            <v-icon icon="mdi-shield-crown-outline" />&nbsp;
            Verwaltung
          </h2>
          <p class="lead">
            Der Bereich „Verwaltung“ des Menüs „System“ in der Navigationsleiste enthält die Seiten zur Verwaltung des Parliament.
          </p>
          <ul>
            <li>
              <strong>Benutzer:</strong>
              Benutzer erstellen und verwalten. Erfordert die Rolle usersAdmin.
            </li>
            <li>
              <strong>Rollen:</strong>
              verwalten, wer den Rollen zugewiesen ist, die Sie zuweisen dürfen.
            </li>
            <li>
              <strong>Banner:</strong>
              eine Meldung oben auf jeder Seite anzeigen. Erfordert die Rolle parliamentAdmin.
            </li>
            <li>
              <strong>Konfiguration anzeigen:</strong>
              die Konfiguration ansehen, mit der das Parliament läuft.
            </li>
          </ul>
          <p>
            Es werden nur die Seiten aufgeführt, auf die Sie Zugriff haben.
          </p>
          <!-- /admin -->
        </v-col>
      </v-row>
    </v-container>
  </div> <!-- /help content -->
</template>
