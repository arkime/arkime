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
        title="À propos" />
      <v-list-item
        href="help#links"
        prepend-icon="mdi-link"
        title="Liens" />
      <v-list-item
        href="help#getStarted"
        prepend-icon="mdi-play-circle"
        title="Démarrage" />
      <v-list-item
        href="help#query"
        prepend-icon="mdi-magnify"
        title="Requête" />
      <v-list-item
        href="help#stats"
        prepend-icon="mdi-chart-bar"
        title="Statistiques" />
      <v-list-item
        href="help#sources"
        title="sources"
        class="nested" />
      <v-list-item
        href="help#types"
        title="types"
        class="nested" />
      <v-list-item
        href="help#config"
        prepend-icon="mdi-cog"
        title="Configuration" />
      <v-list-item
        href="help#configWiseService"
        title="Service WISE"
        class="nested" />
      <v-list-item
        href="help#configCache"
        title="Cache WISE"
        class="nested" />
      <v-list-item
        href="help#configSources"
        title="Sources WISE"
        class="nested" />
      <v-list-item
        href="help#settings"
        prepend-icon="mdi-cog-outline"
        title="Paramètres" />
    </v-list> <!-- /side navbar -->

    <!-- page content -->
    <div class="mt-5 ms-4 me-4 navbar-offset">
      <h3 id="about">
        <v-icon
          icon="mdi-help-circle"
          class="me-2" />
        À propos
      </h3>
      <p class="lead">
        <strong>
          WISE
        </strong>
      </p>
      <p class="lead">
        WISE est un framework qui intègre des flux de données dans Arkime, où ils
        servent à enrichir les métadonnées des sessions.
        Ces flux de données peuvent provenir de fichiers locaux, d'URL distantes ou de services
        commerciaux tels qu'OpenDNS, Emerging Threats Pro et d'autres.
        Ils peuvent renseigner presque n'importe quel champ Arkime, voire créer de nouveaux champs Arkime.
        Voyez WISE comme la version suivante, et améliorée, du plugin tagger.
      </p>

      <v-divider class="my-3" />

      <h3 id="links">
        <v-icon
          icon="mdi-link"
          class="me-2" />
        Liens
      </h3>
      <div class="wise-help-links">
        <a href="https://arkime.com/wise">Tout sur WISE</a> |
        <a href="https://arkime.com/wisesources">Créer des sources WISE</a> |
        <a href="https://arkime.com/wiseapi">API WISE</a>
      </div>

      <v-divider class="my-3" />

      <h3 id="getStarted">
        <v-icon
          icon="mdi-play-circle"
          class="me-2" />
        Démarrage
      </h3>

      <div>
        La mise en place de WISE avec Arkime se fait en plusieurs étapes.
        <ol>
          <li>
            Vous devez apporter quelques modifications à config.ini.
            Ajoutez wise.so à la ligne plugins.
            Définissez wiseURL pour qu'il pointe vers l'hôte et le port de WISE.
            Ajoutez wise.js à la ligne viewerPlugins.
            Consultez <a
              href="https://arkime.com/wise"
              class="no-decoration"
              target="_blank">
              arkime.com/wise</a> pour connaître les autres options.
            Exemple :
            <pre>
              plugins=wise.so
              viewerPlugins=wise.js
              wiseURL=http://localhost:8081
            </pre>
          </li>
          <li>
            Vous devez déclarer des sources dans le service WISE, soit avec le fichier wise.ini, soit avec l'outil de configuration
          </li>
          <li>
            Vous devez redémarrer tous les processus capture et viewer avec le nouveau config.ini
          </li>
        </ol>
      </div>

      <v-divider class="my-3" />

      <h3 id="query">
        <v-icon
          icon="mdi-magnify"
          class="me-2" />
        Requête
      </h3>

      <p>
        La page Requête de l'interface WISE sert à rechercher des indicateurs et à tester ce que WISE sait à leur sujet.
        C'est en somme ce que fait capture lorsqu'il utilise le plugin WISE, mais sous une forme conviviale.
      </p>
      <p>
        Choisissez une seule source ou recherchez dans toutes, choisissez le type d'indicateur (ip, domain, md5, etc.),
        puis saisissez la valeur à rechercher. Les résultats peuvent être affichés sous forme de tableau, de JSON ou de CSV.
      </p>

      <v-divider class="my-3" />

      <h3 id="stats">
        <v-icon
          icon="mdi-chart-bar"
          class="me-2" />
        Statistiques
      </h3>

      <p>
        La page Statistiques affiche des statistiques sur votre configuration WISE.
      </p>

      <h6 id="sources">
        Sources
      </h6>
      <p>
        L'onglet Sources liste vos sources WISE avec le nombre de requêtes traitées par chacune,
        la fréquence d'utilisation du cache, le temps de réponse moyen récent et le nombre d'éléments que chacune contient.
      </p>

      <h6 id="types">
        Types
      </h6>
      <p>
        L'onglet Types affiche le nombre de requêtes, de résultats trouvés et d'accès au cache pour chaque type d'indicateur (ip, domain, md5, etc.).
      </p>

      <v-divider class="my-3" />

      <h3 id="config">
        <v-icon
          icon="mdi-cog"
          class="me-2" />
        Configuration
      </h3>

      <p>
        La page Configuration vous permet de configurer votre service WISE, le cache et les sources WISE.
        <br>
        <strong>Note :</strong> WISE doit être démarré avec l'option <code>--webconfig</code>
        pour que les modifications faites sur cette page soient enregistrées, et vous devez saisir le code PIN de configuration
        à chaque modification. Vous le trouverez dans les journaux produits
        au lancement de WISE. Cherchez <code>IMPORTANT - Config pin code is</code>
        <br>
        Une URL, un hôte ou un chemin de fichier nouveau ou modifié doit figurer dans le fichier de confiance,
        <code>/opt/arkime/etc/wise.webconfig.yml</code>, ou dans le fichier indiqué avec <code>--webconfig-trust</code>.
        Sans ce fichier, seuls localhost, 127.0.0.1, ::1 et <code>/opt/arkime/etc/wise</code> sont de confiance.
      </p>

      <h6 id="configWiseService">
        Configurer le service WISE
      </h6>
      <p>
        L'onglet wiseService vous permet de configurer votre service WISE.
        Les paramètres d'authentification, de base des utilisateurs et sourcePath ont un cadenas, ils ne peuvent être modifiés que dans le fichier de configuration WISE, pas depuis cette page.
      </p>

      <h6 id="configCache">
        Configurer le cache WISE
      </h6>
      <p>
        L'onglet cache vous permet de configurer la façon dont WISE met en cache les résultats
        des sources qui le prennent en charge. Une installation redis est particulièrement utile
        lorsqu'il y a plusieurs serveurs WISE ou un grand nombre de résultats à mettre en cache.
      </p>

      <h6 id="configSources">
        Configurer les sources WISE
      </h6>
      <p>
        Les autres onglets de cette page listent vos sources WISE.
        Utilisez cet outil au lieu de les créer et de les configurer manuellement.
      </p>

      <div class="ms-4">
        <h6>
          <v-icon
            icon="mdi-plus"
            class="me-2" />
          Ajouter des sources
        </h6>
        <p>
          Pour ajouter une source, cliquez simplement sur « Créer ». Vous pouvez ensuite
          continuer à la configurer, ainsi que toute autre source déjà ajoutée.
        </p>
        <h6>
          <v-icon
            icon="mdi-download"
            class="me-2" />
          Importer la Configuration
        </h6>
        <p>
          Vous pouvez aussi importer une configuration JSON ou INI en cliquant sur le bouton
          « Importer ». Collez votre fichier de configuration dans la zone de texte, puis continuez
          à le configurer.
        </p>
        <h6>
          <v-icon
            icon="mdi-pencil"
            class="me-2" />
          Modifier une source
        </h6>
        <p>
          Pour les sources modifiables (comme les sources de type fichier), cliquez sur « Modifier » pour modifier directement le fichier de la source WISE. Le fichier est
          automatiquement rechargé lorsqu'il change et les données correspondantes commencent
          aussitôt à être chargées dans WISE.
        </p>
        <h6>
          <v-icon
            icon="mdi-eye"
            class="me-2" />
          Afficher une source
        </h6>
        <p>
          Pour les sources qui le prennent en charge, cliquez sur « Afficher » pour voir les données chargées par la source.
        </p>
      </div>

      <v-divider class="my-3" />

      <h3 id="settings">
        <v-icon
          icon="mdi-cog-outline"
          class="me-2" />
        Paramètres
      </h3>

      <p>
        La page Paramètres vous permet de choisir un thème ou de créer le vôtre.
        Les thèmes sont enregistrés dans votre compte et s'appliquent à toutes les applications Arkime.
      </p>
    </div> <!-- /page content -->
  </div>
</template>
