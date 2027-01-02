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
              title="À propos" />
            <v-list-item
              href="help#dashboard"
              prepend-icon="mdi-speedometer"
              title="Tableau de bord" />
            <v-list-item
              href="help#issues"
              prepend-icon="mdi-alert"
              title="Problèmes" />
            <v-list-item
              href="help#settings"
              prepend-icon="mdi-cog-outline"
              title="Paramètres" />
            <v-list-item
              href="help#general"
              title="Général"
              class="nested" />
            <v-list-item
              href="help#notifiers"
              title="Notificateurs"
              class="nested" />
            <v-list-item
              href="help#themes"
              title="Thèmes"
              class="nested" />
            <v-list-item
              href="help#admin"
              prepend-icon="mdi-shield-crown-outline"
              title="Administration" />
          </v-list>
        </v-col>

        <v-col class="mt-2 mb-3">
          <!-- about -->
          <h2 id="about">
            <v-icon icon="mdi-help-circle" />&nbsp;
            À propos
          </h2>
          <p class="lead">
            <strong>
              Le Parliament contient la liste, organisée en groupes, de vos clusters Arkime.
            </strong>
          </p>
          <p class="lead">
            Le Parliament permet aux utilisateurs de voir l'état de chaque cluster Arkime et
            d'accéder à chacun d'eux.
          </p>
          <!-- /about -->

          <v-divider class="my-3" />

          <!-- dashboard -->
          <h2 id="dashboard">
            <v-icon icon="mdi-speedometer" />&nbsp;
            Tableau de bord du Parliament
          </h2>
          <p class="lead">
            Le tableau de bord du Parliament présente, pour chaque cluster Arkime, des liens, la santé d'ES et les problèmes.
          </p>
          <p>
            La page du tableau de bord permet aux utilisateurs de consulter les Arkime de votre Parliament et d'interagir avec eux.
            Vous pouvez rechercher des Arkime dans votre Parliament, modifier la fréquence d'actualisation des données
            (15 secondes par défaut)
            et survoler les problèmes et les statuts de santé d'ES pour obtenir plus d'informations.
          </p>
          <p>
            <strong>Une fois connecté</strong>, un parliamentUser peut acquitter et ignorer les problèmes de chaque cluster.
            Un parliamentAdmin peut modifier le Parliament lorsqu'il est en Mode Édition. Pour passer dans ce mode, actionnez l'interrupteur en haut à droite
            (sous la barre de navigation). Vous pouvez alors ajouter, modifier, supprimer et réordonner les groupes et les clusters de votre Parliament.
          </p>
          <p>
            Chaque cluster peut avoir deux URL, une pour les personnes et une pour Parliament :
          </p>
          <ul>
            <li>
              <strong>URL du cluster (pour les utilisateurs) :</strong>
              L'adresse que les utilisateurs ouvrent dans leur navigateur pour accéder à cet Arkime. Les liens de Parliament mènent ici, utilisez donc l'adresse du proxy inverse s'il y en a un.
            </li>
            <li>
              <strong>URL locale (pour Parliament) :</strong>
              L'adresse que Parliament utilise lui-même pour obtenir la santé et les statistiques directement auprès du viewer, sans proxy inverse intermédiaire. Les utilisateurs ne la voient jamais. Laissez vide pour utiliser l'URL du cluster.
            </li>
          </ul>
          <p>
            Utilisez le bouton <strong>Tester</strong> à côté de chaque URL pour la vérifier. Pour l'URL du cluster, il ouvre l'adresse dans un nouvel onglet ; pour l'URL locale, Parliament se connecte lui-même et affiche le résultat.
          </p>
          <p>
            Chaque cluster a un type qui détermine ce que le Parliament en fait :
          </p>
          <ul>
            <li>
              <strong>Normal :</strong>
              alertes, statistiques, santé et lien vers le cluster.
            </li>
            <li>
              <strong>Sans Alertes :</strong>
              statistiques, santé et lien vers le cluster, mais pas d'alertes.
            </li>
            <li>
              <strong>Multivisionneur :</strong>
              santé et lien vers le cluster, mais ni alertes ni statistiques.
            </li>
            <li>
              <strong>Désactivé :</strong>
              ni alertes, ni statistiques, ni santé, ni lien vers le cluster.
            </li>
          </ul>
          <!-- /dashboard -->

          <v-divider class="my-3" />

          <!-- issues -->
          <h2 id="issues">
            <v-icon icon="mdi-alert" />&nbsp;
            Problèmes
          </h2>
          <p class="lead">
            La page des problèmes contient la liste des problèmes que rencontre votre Parliament.
          </p>
          <p>
            <strong>Une fois connectés</strong>, un parliamentUser et un parliamentAdmin
            peuvent ignorer, acquitter et supprimer les problèmes acquittés de chaque cluster.
          </p>
          <p>
            <v-icon icon="mdi-check" />&nbsp;
            <strong>Les problèmes acquittés</strong> n'apparaissent plus sur la page principale du Parliament,
            mais restent ici (grisés) jusqu'à leur suppression
            (avec le bouton corbeille, ou automatiquement une fois le délai défini écoulé).
          </p>
          <p>
            <v-icon icon="mdi-eye-off" />&nbsp;
            <strong>Les problèmes ignorés</strong> n'apparaissent plus sur la page principale du Parliament,
            mais restent ici (grisés) jusqu'à ce qu'ils ne soient plus ignorés
            (avec le menu déroulant du bouton Ignorer, ou automatiquement une fois la durée d'ignorance choisie écoulée).
          </p>

          <p>
            Les types de problèmes sont les suivants :
          </p>
          <ul>
            <li>
              <strong>ES Hors Ligne :</strong>
              OpenSearch/Elasticsearch était injoignable
              <em class="text-medium-emphasis">(configurable dans les paramètres)</em>.
            </li>
            <li>
              <strong>Obsolète :</strong>
              Le nœud de capture ne s'est pas enregistré
              <em class="text-medium-emphasis">(configurable dans les paramètres)</em>.
            </li>
            <li>
              <strong>Peu de Paquets :</strong>
              Le nœud de capture ne reçoit pas beaucoup de paquets
              <em class="text-medium-emphasis">(configurable dans les paramètres)</em>.
            </li>
            <li>
              <strong>ES Rouge :</strong>
              Le statut OpenSearch/Elasticsearch renvoyé par le contrôle de santé du cluster était RED.
            </li>
            <li>
              <strong>ES Perdus :</strong>
              Le nœud de capture surcharge OpenSearch/Elasticsearch, qui abandonne désormais des insertions en masse.
            </li>
            <li>
              <strong>Faible Espace Disque :</strong>
              Le nœud de capture manque d'espace disque. Le seuil peut être configuré en pourcentage ou en Go. 4 % par défaut.
              <em class="text-medium-emphasis">(configurable dans les paramètres)</em>.
            </li>
            <li>
              <strong>Faible Espace Disque ES :</strong>
              Un nœud OpenSearch/Elasticsearch manque d'espace disque. Le seuil peut être configuré en pourcentage ou en Go. 15 % par défaut.
              <em class="text-medium-emphasis">(configurable dans les paramètres)</em>.
            </li>
          </ul>
          <!-- /issues -->

          <v-divider class="my-3" />

          <!-- settings -->
          <h2 id="settings">
            <v-icon icon="mdi-cog-outline" />&nbsp;
            Paramètres
          </h2>
          <p class="lead">
            La page des paramètres, sous Administration dans le menu Système, vous permet de configurer votre Parliament selon vos besoins.
          </p>
          <p>
            <em>
              <strong>Note :</strong> Pour voir cette page, vous devez être connecté en tant que parliamentAdmin.
            </em>
          </p>

          <div class="ms-4">
            <!-- general -->
            <h4 id="general">
              <v-icon icon="mdi-cog" />&nbsp;
              Général
            </h4>
            <p>
              La section Général regroupe quelques paramètres relatifs aux problèmes de votre Parliament :
            </p>
            <ul>
              <li>
                <strong>Les nœuds de capture doivent s'enregistrer à cette fréquence</strong>
                détermine le retard maximal que l'horodatage d'un nœud du cluster peut avoir par rapport à l'heure actuelle.
                Si le retard dépasse cette durée, un problème <strong>Obsolète</strong>
                est ajouté au cluster.
                <br>
                <em class="text-medium-emphasis">
                  La valeur par défaut de ce paramètre est <strong>30 secondes</strong>.
                </em>
              </li>
              <li>
                <strong>Délai d'expiration de requête OpenSearch/Elasticsearch</strong> détermine la durée maximale de la requête
                d'état OpenSearch/Elasticsearch. Si la requête dépasse cette durée, un problème
                <strong>ES Hors Ligne</strong> est ajouté au cluster.
                <br>
                <em class="text-medium-emphasis">
                  La valeur par défaut de ce paramètre est <strong>5 secondes</strong>.
                </em>
              </li>
              <li>
                <strong>Seuil de paquets faibles</strong> détermine le nombre minimal de paquets que
                le nœud de capture doit recevoir. Si le nœud de capture ne reçoit pas assez de paquets,
                un problème <strong>Peu de Paquets</strong> est ajouté au cluster. Vous pouvez régler cette valeur
                sur <strong>-1</strong> pour ignorer complètement ce problème. Ce paramètre comprend aussi une
                durée pendant laquelle la situation doit persister avant qu'un problème ne soit ajouté au cluster.
                <br>
                <em class="text-medium-emphasis">
                  La valeur par défaut de ce paramètre est <strong>0 paquets</strong> pendant
                  <strong>10 secondes</strong>.
                </em>
              </li>
              <li>
                <strong>Supprimer tous les problèmes après</strong> détermine quand un problème est supprimé s'il ne s'est
                pas reproduit. Le problème est supprimé du cluster une fois ce délai écoulé, à
                condition qu'il ne se soit pas reproduit.
                <br>
                <em class="text-medium-emphasis">
                  La valeur par défaut de ce paramètre est <strong>60 minutes</strong>.
                </em>
              </li>
              <li>
                <strong>Supprimer les problèmes acquittés après</strong> détermine quand un problème acquitté
                est supprimé. Le problème est supprimé du cluster une fois ce délai écoulé
                (vous n'avez donc pas à supprimer les problèmes à la main avec le bouton corbeille).
                <br>
                <em class="text-medium-emphasis">
                  La valeur par défaut de ce paramètre est <strong>15 minutes</strong>.
                </em>
              </li>
              <li>
                <strong>Seuil de faible espace disque du Nœud de Capture</strong> détermine l'espace disque libre minimal
                d'un nœud de capture, en pourcentage ou en Go. Si l'espace libre est inférieur ou égal à ce
                seuil, un problème <strong>Faible Espace Disque</strong> est ajouté au cluster.
                <br>
                <em class="text-medium-emphasis">
                  La valeur par défaut de ce paramètre est <strong>4 %</strong>.
                </em>
              </li>
              <li>
                <strong>Seuil de faible espace disque du Nœud ES</strong> détermine l'espace disque libre minimal
                d'un nœud OpenSearch/Elasticsearch, en pourcentage ou en Go. Si l'espace libre est inférieur ou égal à ce
                seuil, un problème <strong>Faible Espace Disque ES</strong> est ajouté au cluster.
                <br>
                <em class="text-medium-emphasis">
                  La valeur par défaut de ce paramètre est <strong>15 %</strong>.
                </em>
              </li>
              <li>
                <strong>URL WISE</strong> et <strong>URL Cont3xt</strong> ajoutent à la barre de navigation
                des boutons qui ouvrent WISE et Cont3xt.
              </li>
              <li>
                <strong>Nom d'Hôte du Parliament</strong> est le nom d'hôte utilisé pour créer un lien de retour vers le
                tableau de bord du Parliament. Cochez la case située à côté pour inclure ce lien dans chaque alerte.
              </li>
            </ul>
            <!-- /general -->

            <!-- notifiers -->
            <h4 id="notifiers">
              <v-icon
                icon="mdi-bell"
                class="me-2" />
              Notificateurs
            </h4>
            <p>
              La section Notificateurs permet de configurer des alertes pour votre Parliament.
              Les utilisateurs peuvent être alertés via :
            </p>
            <ol>
              <li>
                Slack
              </li>
              <li>
                Twilio
              </li>
              <li>
                E-mail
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
              <strong>Note :</strong>
              Chaque notificateur peut être configuré pour alerter sur des types de problèmes différents.
            </p>
            <!-- /notifiers -->

            <!-- themes -->
            <h4 id="themes">
              <v-icon
                icon="mdi-brush"
                class="me-2" />
              Thèmes
            </h4>
            <p>
              La section Thèmes vous permet de choisir un thème ou de créer le vôtre.
              Les thèmes sont enregistrés dans votre compte et s'appliquent à toutes les applications Arkime.
            </p>
            <!-- /themes -->
          </div>
          <!-- /settings -->

          <v-divider class="my-3" />

          <!-- admin -->
          <h2 id="admin">
            <v-icon icon="mdi-shield-crown-outline" />&nbsp;
            Administration
          </h2>
          <p class="lead">
            La section Administration du menu Système de la barre de navigation regroupe les pages servant à administrer le Parliament.
          </p>
          <ul>
            <li>
              <strong>Utilisateurs :</strong>
              créer et gérer les utilisateurs. Nécessite le rôle usersAdmin.
            </li>
            <li>
              <strong>Rôles :</strong>
              gérer les membres des rôles que vous êtes autorisé à attribuer.
            </li>
            <li>
              <strong>Bannière :</strong>
              afficher un message en haut de chaque page. Nécessite le rôle parliamentAdmin.
            </li>
            <li>
              <strong>Voir la configuration :</strong>
              voir la configuration avec laquelle le Parliament fonctionne.
            </li>
          </ul>
          <p>
            Seules les pages auxquelles vous avez accès sont listées.
          </p>
          <!-- /admin -->
        </v-col>
      </v-row>
    </v-container>
  </div> <!-- /help content -->
</template>
