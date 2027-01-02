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
        À propos
      </h3>
      <p class="lead">
        <strong>
          Arkime est un système open source à grande échelle de capture intégrale de paquets, d'indexation
          et de base de données.
        </strong>
      </p>
      <p class="lead">
        Arkime complète votre infrastructure de sécurité existante en stockant et en
        indexant le trafic réseau au format PCAP standard, tout en offrant
        un accès indexé rapide. Arkime est doté d'une interface intuitive qui
        réduit le temps d'analyse des incidents suspectés.
        Arkime n'a pas vocation à remplacer les systèmes de détection d'intrusion (IDS), mais à fonctionner avec eux pour donner une image plus complète du trafic réseau.
      </p>

      <hr>

      <!-- LINKS -->
      <h3 id="links">
        <v-icon icon="mdi-link" />&nbsp;
        Liens
      </h3>
      <v-row>
        <v-col
          cols="12"
          sm="12">
          <a href="https://arkime.com"><v-icon
            icon="mdi-home"
            class="mr-1" />Accueil Arkime</a> |
          <a href="https://arkime.com/faq"><v-icon
            icon="mdi-frequently-asked-questions"
            class="mr-1" />FAQ</a> |
          <a href="https://arkime.com/learn"><v-icon
            icon="mdi-book-open-variant"
            class="mr-1" />Documentation</a> |
          <a href="https://github.com/arkime/arkime"><v-icon
            icon="mdi-github"
            class="mr-1" />GitHub</a> |
          <a href="https://slackinvite.arkime.com/"><v-icon
            icon="mdi-slack"
            class="mr-1" />Rejoignez-nous sur Slack</a> |
          <a href="https://arkime.com/sponsor"><v-icon
            icon="mdi-heart-outline"
            class="mr-1" />Sponsoriser Arkime</a>
        </v-col>
      </v-row>

      <hr>

      <!-- CREDITS -->
      <h3 id="credits">
        <v-icon icon="mdi-license" />&nbsp;
        Crédits
      </h3>
      <p>
        Arkime est distribué sous la licence
        <a href="https://github.com/arkime/arkime/blob/main/LICENSE">Apache License 2.0</a>
        et s'appuie sur de nombreux autres projets open source.
        Leurs licences sont listées dans les
        <a :href="`${releaseDownloadUrl}/NOTICE.txt`">mentions relatives aux composants tiers</a>
        et dans la
        <a :href="`${releaseDownloadUrl}/arkime-sbom.cdx.json`">nomenclature logicielle (SBOM)</a>
        de cette version (<a :href="releaseUrl">{{ releaseTag }}</a>).
      </p>
      <p>
        L'onglet Shark d'une session exécute tshark, issu de <a href="https://www.wireshark.org">Wireshark</a>,
        un programme distinct distribué sous licence GPL-2.0-or-later.
        Arkime n'est pas lié à tshark.
        Les paquets Arkime (rpm, deb, apk, pkg, ...) ne l'incluent pas ; il provient du système d'exploitation ou du paquet
        facultatif tshark-arkime, que le projet Arkime compile à partir du code source non modifié de Wireshark.
        Les images Docker d'Arkime incluent tshark-arkime.
        Wireshark est une marque déposée de la Wireshark Foundation, à laquelle Arkime n'est pas affilié.
      </p>
      <p v-if="tshark.admin && tshark.path">
        <v-icon
          icon="mdi-check-circle"
          color="success" />
        Ce viewer exécute tshark {{ tshark.version }} depuis <code>{{ tshark.path }}</code>.
        Arkime accepte tshark {{ tsharkMinText }} ; les versions plus anciennes sont écartées en raison de leurs correctifs de sécurité manquants.
      </p>
      <v-alert
        v-else-if="tshark.admin"
        type="warning"
        variant="tonal"
        density="compact"
        class="mb-4">
        <strong>Aucun tshark utilisable n'a été trouvé, l'onglet Shark est donc masqué.</strong>
        Installez tshark {{ tsharkMinText }}, par exemple avec le paquet tshark-arkime, qui le place dans
        <code>/opt/arkime/bin/tshark</code>.
        S'il se trouve ailleurs, indiquez son emplacement avec
        <a href="https://arkime.com/settings#tsharkPath"><code>tsharkPath</code></a>
        dans la configuration du viewer, puis redémarrez le viewer.
        <div v-if="tshark.searched?.length">
          Emplacements examinés : <code>{{ tshark.searched.join(', ') }}</code>
        </div>
        <div
          v-for="reason in tshark.skipped"
          :key="reason">
          Écarté : {{ reason }}
        </div>
      </v-alert>
      <p>
        L'onglet Paquets peut ouvrir les paquets dans <a href="https://github.com/gchq/CyberChef">CyberChef</a>,
        qui est livré avec Arkime et distribué sous la licence Apache License 2.0.
      </p>
      <p>
        Les autres noms de produits, tels que Suricata, Zeek, OpenSearch, Elasticsearch, ClickHouse, PostgreSQL et SQLite,
        peuvent être des marques de leurs propriétaires respectifs, et leur utilisation n'implique ni affiliation ni approbation.
      </p>

      <hr>

      <!-- NAVIGATION -->
      <h3 id="navigation">
        <v-icon icon="mdi-compass-outline" />&nbsp;
        Navigation
      </h3>
      <p>
        La barre de navigation, en haut de chaque page, mène aux pages Arkime, Sessions, Vue SPI, Graphique SPI,
        Chasse, Détections et Featherprint.
        Les autres pages se trouvent dans le menu Système, le dernier après ces liens, et dans le menu utilisateur, à droite de la barre.
        Certains éléments n'apparaissent que si vous y avez accès :
        Chasse nécessite l'autorisation de recherche dans les paquets, Détections, Featherprint, Fichiers et Statistiques peuvent être masqués par utilisateur,
        et Télécharger n'apparaît que si l'administrateur a configuré une commande d'envoi et que vous avez un rôle d'envoi.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-help-circle" /> Aide</dt>
        <dd>Le logo du hibou et le bouton d'aide ouvrent cette page d'aide à la section correspondant à la page où vous vous trouvez.</dd>
        <dt>Système</dt>
        <dd>
          Le menu Système regroupe les pages Fichiers, Statistiques et Télécharger,
          et, sous Administration, les pages Utilisateurs, Rôles, Bannière, Base de données, Featherprint et Voir la configuration.
          Il n'apparaît que si vous pouvez utiliser au moins l'une d'elles.
          Voir la <a
            href="help#admin"
            class="no-decoration">section Administration</a>.
        </dd>
        <dt>Version</dt>
        <dd>Survolez-la pour voir les informations de build et vérifier si une version plus récente d'Arkime est disponible.</dd>
        <dt><v-icon icon="mdi-account-circle" /> Menu utilisateur</dt>
        <dd>Regroupe les pages Paramètres et Historique ainsi que le sélecteur de langue, qui change la langue de l'interface utilisateur. Le choix de la langue est enregistré dans ce navigateur.</dd>
        <dt><v-icon icon="mdi-information" /> Infos App</dt>
        <dd>Sa couleur reflète la santé de la base de données. Survolez-le pour voir votre utilisateur ainsi que la version et le statut de la base de données.</dd>
        <dt><v-icon icon="mdi-chevron-up-circle" /> Barres d'outils</dt>
        <dd>Masque (ou affiche) la barre de recherche, les barres d'outils, le graphique et la carte de la page en cours pour vous laisser plus de place.</dd>
        <dt>Pied de page</dt>
        <dd>Indique la durée de la requête la plus lente de la dernière recherche ou actualisation. Cliquez dessus pour voir la durée de chaque requête.</dd>
        <dt><v-icon icon="mdi-lightbulb-on-outline" /> Notes d'aide</dt>
        <dd>
          Une fiche, dans le coin inférieur gauche, qui donne des astuces sur la page en cours et des liens vers cette page.
          Utilisez les flèches pour faire défiler les astuces.
          <v-icon icon="mdi-close" /> les range jusqu'au prochain chargement de page,
          « Rejeter » n'affiche plus jamais ce message et « Tout ignorer » n'en affiche plus jamais aucun.
        </dd>
      </dl>

      <hr>

      <!-- SEARCH BAR -->
      <h3 id="search">
        <v-icon icon="mdi-magnify" />&nbsp;
        Barre de recherche
      </h3>
      <div>
        <p>
          Les pages Arkime, Sessions, Vue SPI, Graphique SPI et Chasse partagent une barre de recherche située en haut de la page.
          Arkime utilise un langage de requête simple pour construire les recherches, décrit ci-dessous.
          Les autres pages ont leurs propres zones de filtre.
        </p>
        <h6 id="searchControls">
          <v-icon icon="mdi-magnify" />&nbsp;
          Contrôles de la barre de recherche
        </h6>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-magnify" /> Expression de recherche</dt>
          <dd>
            Saisissez votre requête puis appuyez sur Entrée ou cliquez sur « Rechercher ».
            Au fil de la saisie, des suggestions apparaissent pour les noms de champs (ceux que vous avez utilisés récemment sont listés en premier, marqués <v-icon icon="mdi-history" />),
            les opérateurs, les valeurs de la base de données (à partir de deux caractères), <code>EXISTS!</code>, les codes de pays, les noms de vues et les <code>$shortcuts</code>.
            Haut et Bas parcourent les suggestions, Tab ou Entrée en choisit une et Échap ferme la liste.
          </dd>
          <dt><v-icon icon="mdi-arrow-expand" /> Agrandir</dt>
          <dd>Ouvre une grande zone de texte pour modifier une longue expression de recherche.</dd>
          <dt><v-icon icon="mdi-content-save" /> Enregistrer</dt>
          <dd>Enregistre l'expression de recherche comme nouvelle <a href="help#views">vue</a>.</dd>
          <dt><v-icon icon="mdi-close" /> Effacer</dt>
          <dd>Efface l'expression de recherche.</dd>
          <dt><v-icon icon="mdi-clock-outline" /> Plage de temps</dt>
          <dd>Ouvre les contrôles de temps. Voir <a href="help#timebounding">Plage de temps</a>.</dd>
          <dt><v-icon icon="mdi-database" /> Clusters</dt>
          <dd>Uniquement dans un multi-viewer. Choisit les clusters dans lesquels rechercher. La page Chasse ne peut rechercher que dans un seul cluster à la fois.</dd>
          <dt><v-icon icon="mdi-eye" /> Vues</dt>
          <dd>Applique, crée et modifie des vues. Voir <a href="help#views">Vues</a>.</dd>
          <dt><v-icon icon="mdi-menu-down" /> Actions</dt>
          <dd>Page Sessions uniquement. Exporte, tague, supprime ou envoie des sessions. Voir <a href="help#actions">Actions</a>.</dd>
          <dt><v-icon icon="mdi-cog" /> Visualisations</dt>
          <dd>
            Sessions et Vue SPI uniquement.
            « Épingler le graphique et la carte » maintient le graphique et la carte (et, sur Sessions, les en-têtes de colonne) en haut de la page pendant le défilement.
            « Masquer le graphique et la carte » cesse de les récupérer, ce qui accélère les grandes requêtes.
            Si la plage de temps est plus longue que celle pour laquelle votre cluster récupère les graphiques par défaut, le bouton devient « Récupérer les données de visualisation »,
            qui récupère le graphique pour cette requête, pour cette session de navigateur ou toujours dans ce navigateur.
          </dd>
        </dl>
        <h6 id="basic">
          <v-icon icon="mdi-magnify" />&nbsp;
          Requête de base
        </h6>
        <p>
          Les recherches s'effectuent à l'aide de noms de champs, d'opérateurs et de valeurs.
          On parle aussi parfois d'expression de recherche. (par ex. <code>ip.src == 1.2.3.4</code>)
        </p>
        <dl class="dl-horizontal">
          <dt>Champs</dt>
          <dd>
            Voir le <a
              href="help#fields"
              class="no-decoration">tableau ci-dessous</a> pour la liste de tous les champs et opérateurs pris en charge.
          </dd>
          <dt>Regroupement</dt>
          <dd>Vous pouvez utiliser des parenthèses pour regrouper des termes de recherche (par ex. <code>field1==value1 &amp;&amp; (field2==value2 || field3==value3)</code>).</dd>
          <dt>Opérateurs logiques</dt>
          <dd>Combinez des termes de recherche avec ET (&amp;&amp;) et OU (||). Niez un terme ou un groupe avec <code>!</code> (par ex. <code>!(ip.dst == 10.0.0.0/8)</code>).</dd>
          <dt>Requêtes par liste OU</dt>
          <dd>Recherchez N'IMPORTE LAQUELLE des valeurs listées dans un champ à l'aide de crochets et de valeurs séparées par des virgules (par ex. <code>field==[value1,value2,value3]</code>).</dd>
          <dt>Requêtes par liste ET</dt>
          <dd>Recherchez TOUTES les valeurs listées dans un champ à l'aide de crochets inversés (par ex. <code>field==]value1,value2,value3[</code>).</dd>
        </dl>
      </div>
      <div>
        <h6 id="timebounding">
          <v-icon icon="mdi-clock-outline" />&nbsp;
          Plage de temps
        </h6>
        <p>
          Toutes les requêtes nécessitent une heure de début et une heure de fin.
          Cliquez sur le bouton de temps ( <v-icon icon="mdi-clock-outline" /> ), qui affiche la plage en cours, par exemple « Dernière heure », pour ouvrir les contrôles de temps :
        </p>
        <dl class="dl-horizontal">
          <dt>Préréglages</dt>
          <dd>
            Des plages relatives allant de 15 minutes à 1 an, plus « Tout (prudence) ».
            En choisir une lance aussitôt la recherche, et une plage relative est recalculée à chaque nouvelle recherche.
            Les préréglages plus longs que votre limite de temps de requête ne sont pas affichés.
          </dd>
          <dt>Début / Fin</dt>
          <dd>
            Saisissez une heure exacte au format <code>YYYY/MM/DD HH:mm:ss</code>, ou utilisez les sélecteurs de date et d'heure.
            Les heures ISO 8601 et un fuseau horaire final (<code>Z</code>, <code>+02:00</code>, <code>EDT</code>, <code>America/New_York</code>) sont acceptés.
            Les boutons <v-icon icon="mdi-skip-previous" /> et <v-icon icon="mdi-skip-next" /> passent au début ou à la fin d'une journée.
            Les heures exactes prennent effet lorsque vous cliquez sur « Rechercher ».
          </dd>
          <dt>Délimitation</dt>
          <dd>La façon dont les sessions sont rapprochées de la plage de temps, voir ci-dessous.</dd>
          <dt>Intervalle</dt>
          <dd>
            La durée que représente chaque barre ou chaque point des graphiques : Auto, Secondes, Minutes, Heures, Jours ou Semaines.
            Auto choisit la taille de l'intervalle en fonction de la plage de temps.
          </dd>
        </dl>
        <p>
          Comme chaque session possède un premier paquet, un dernier paquet et un horodatage de base de données, Arkime laisse
          le choix de la façon dont il sélectionne les sessions :
        </p>
        <dl class="dl-horizontal">
          <dt>Premier paquet</dt>
          <dd>L'horodatage du premier paquet reçu pour la session.</dd>
          <dt>Dernier paquet</dt>
          <dd>L'horodatage du dernier paquet reçu pour la session. C'est le choix par défaut.</dd>
          <dt>Délimité</dt>
          <dd>Les horodatages du premier et du dernier paquet de la session doivent tous deux se trouver dans la fenêtre de temps.</dd>
          <dt>Chevauchement de session</dt>
          <dd>L'horodatage du premier paquet doit être antérieur à la fin de la fenêtre de temps ET l'horodatage du dernier paquet doit être postérieur au début de la fenêtre de temps.</dd>
          <dt>Base de données</dt>
          <dd>L'horodatage de l'écriture de la session dans la base de données.  Il peut être postérieur de plusieurs minutes à la réception du dernier paquet.</dd>
        </dl>
      </div>
      <div>
        <h6 id="stringSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Recherche de chaînes
        </h6>
        <p>
          Dans Arkime, les champs de type chaîne sont particuliers, car ils peuvent être recherchés de plusieurs façons.
          Lors de l'indexation des champs, leur casse peut être normalisée ou non, ce qui est indiqué dans le
          <a
            href="help#fields"
            class="no-decoration">tableau des champs ci-dessous</a>.
          Les types de recherche de chaînes sont :
        </p>
        <dl class="dl-horizontal">
          <dt>Caractère générique</dt>
          <dd>
            Si un <code>*</code> apparaît dans une expression, on considère qu'il s'agit d'une
            recherche avec caractères génériques. Les caractères génériques pris en charge sont <code>*</code>, qui
            correspond à n'importe quelle suite de caractères (y compris la suite vide), et
            <code>?</code>, qui correspond à un seul caractère quelconque. La requête avec caractères génériques
            est exécutée sur les chaînes de texte complètes, après normalisation de la casse si
            elle est activée pour le champ. Par exemple,
            <code>http.uri == "www.f*k.com"</code> trouvera une chaîne http.uri
            qui contient www.fork.com ou www.frack.com.
          </dd>
          <dt>Regex</dt>
          <dd>
            Une requête regex doit être entourée de barres obliques et est toujours
            ancrée. Vous voudrez donc presque toujours placer un <code>.*</code> au début
            et à la fin de votre requête regex. La requête regex
            est exécutée sur les chaînes de texte complètes, après normalisation de la casse (si elle est activée) pour le champ.
            Par exemple <code>http.uri == /.*www\.f.*k\.com.*/</code>. Elle utilise
            l'implémentation regex de Lucene, qui ne prend pas en charge la plupart des fonctionnalités de PCRE.
            Consultez le guide <a href="https://www.elastic.co/guide/en/elasticsearch/reference/current/regexp-syntax.html">Regexp Syntax</a> d'ES.
          </dd>
          <dt>Listes OU</dt>
          <dd>
            Dans Arkime, les listes OU sont une façon abrégée d'effectuer plusieurs requêtes OU.
            Une liste contenant des chaînes avec caractères génériques ou regex est traitée comme telle.
            Par exemple, au lieu de <code>(protocols == http || protocols == s*)</code>, utilisez <code>protocols == [http,s*]</code>.
            Cette requête recherche toutes les sessions dont le champ protocols contient soit la valeur exacte 'http', SOIT des valeurs commençant par 's'.
            Une liste OU est bien souvent plus rapide à traiter pour le système que <code>||</code>.
          </dd>
          <dt>Listes ET</dt>
          <dd>
            Dans Arkime, les listes ET sont une façon abrégée d'effectuer plusieurs requêtes ET.
            Une liste contenant des chaînes avec caractères génériques ou regex est traitée comme telle.
            Par exemple, au lieu de <code>(protocols == http &amp;&amp; protocols == s*)</code>, utilisez <code>protocols == ]http,s*[</code>.
            Cette requête recherche toutes les sessions dont le champ protocols contient à la fois la valeur exacte 'http' ET une valeur commençant par 's'.
            Une liste ET est bien souvent plus rapide à traiter pour le système que <code>&amp;&amp;</code>.
          </dd>
        </dl>
        <h6 id="ipSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Recherche d'IP
        </h6>
        <p>
          La recherche d'IP est très souple et peut se faire avec l'adresse IP
          complète, une adresse IP partielle ou une notation CIDR. Pour les champs
          qui comportent un numéro de port, il est possible de faire suivre n'importe laquelle de ces notations
          d'IP par deux-points (ip4) ou un point (ip6) puis par le numéro de port, afin d'affiner la requête. Les ports sont aussi
          des éléments de recherche à part entière et peuvent être recherchés directement. Par exemple :
          <code>ip == 1.2.3.0/24:80</code>. Cette requête recherche toutes les sessions qui contiennent une adresse IP de la plage CIDR 1.2.3.0/24 et qui utilisent le port 80 au cours de la session.
          Une recherche d'IP peut aussi se faire avec une liste d'IP dont les notations peuvent être mélangées ; les listes OU comme les listes ET sont prises en charge : <code>ip == [1.2.3.4,5.6.7.8,1.3.0.0/16]</code>
          Si vous ne voulez trouver que le trafic ipv4 ou ipv6, vous pouvez rechercher avec ces mots-clés : <code>ip.src == ipv6</code>
        </p>
        <h6 id="numericSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Recherche numérique
        </h6>
        <p>
          Les champs numériques prennent en charge des opérateurs de plage simples, en plus des types de requête
          égal et différent par défaut. Par exemple, pour afficher les événements dont le nombre d'octets transférés est inférieur à 10000,
          utilisez cette requête : <code>bytes &lt;= 10000</code>.
          Les champs numériques prennent aussi en charge les listes OU et les listes ET. Par exemple, <code>port == [80,443,23]</code>
        </p>
        <h6 id="dateSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Recherche de dates
        </h6>
        <p>
          Les champs de date prennent en charge des opérateurs de plage simples, en plus de égal
          et différent par défaut. Par exemple : <code>starttime == "2004/07/31 05:33:41"</code>.
          Ils prennent aussi en charge les listes OU et les listes ET pour des requêtes OU/ET simples. Par exemple :
          <code>stoptime == ["2004/07/31 05:33:41","2004/07/31 06:33:41"]</code>.
          Il est toutefois généralement bien plus simple d'utiliser les contrôles de
          <a
            href="help#timebounding"
            class="no-decoration">plage de temps</a>
          de la barre de recherche.
          <strong>IMPORTANT</strong> : utiliser starttime ou stoptime ne change <strong>PAS</strong>
          la <a
            href="help#timebounding"
            class="no-decoration">plage de temps</a>
          globale de la requête.
          Enfin, les dates relatives et l'alignement facultatif sont pris en charge avec la
          syntaxe Splunk :
        </p>
        <ul>
          <li>
            Commencez la chaîne par un plus (+) ou un moins (-) pour indiquer le décalage par rapport à
            l'heure actuelle.
          </li>
          <li>
            Définissez la durée avec un nombre et une unité.
            Les unités de temps prises en charge sont :
            <ul>
              <li>
                <strong>seconde :</strong> s, sec, secs, second, seconds
              </li>
              <li>
                <strong>minute :</strong> m, min, minute, minutes
              </li>
              <li>
                <strong>heure :</strong> h, hr, hrs, hour, hours
              </li>
              <li>
                <strong>jour :</strong> d, day, days
              </li>
              <li>
                <strong>semaine :</strong> w, week, weeks
              </li>
              <li>
                <strong>mois :</strong> mon, month, months
              </li>
              <li>
                <strong>trimestre :</strong> q, qtr, qtrs, quarter, quarters
              </li>
              <li>
                <strong>année :</strong> y, yr, yrs, year, years
              </li>
            </ul>
          </li>
          <li>
            Vous pouvez aussi indiquer une unité de temps d'alignement (« snap to »), c'est-à-dire l'instant le plus proche
            ou le plus récent auquel la durée est arrondie vers le bas. Séparez la
            durée de l'unité de temps d'alignement par le caractère « @ ».
          </li>
        </ul>
        <h6 id="fieldExistsSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Recherche d'existence de champ
        </h6>
        <p>
          Il est possible de vérifier si un champ est renseigné ou non dans la session en
          utilisant la valeur de comparaison spéciale <code>field == EXISTS!</code> OU sa négation : <code>field != EXISTS!</code>.
          Par exemple, pour vérifier qu'un certificat n'a pas de nom commun d'émetteur mais qu'il a bien
          un nom d'organisation d'émetteur, on peut utiliser la requête suivante :
          <code>cert.issuer.cn != EXISTS! &amp;&amp; cert.issuer.on == EXISTS!</code>
        </p>
        <h6 id="shortcutSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Raccourcis
        </h6>
        <p>
          Un raccourci est une liste nommée de valeurs, par exemple une liste d'IP, que vous pouvez utiliser à la place d'une valeur dans une recherche :
          <code>ip.src == $MY_IPS</code>. Saisissez <code>$</code> dans la barre de recherche pour voir les raccourcis que vous pouvez utiliser.
          Un raccourci qui n'existe pas provoque une erreur.
          Les raccourcis se créent et se partagent dans les <a href="help#settings">Paramètres</a>.
        </p>
        <h6 id="examples">
          <v-icon icon="mdi-magnify" />&nbsp;
          Exemples
        </h6>
        <div class="mt-2">
          Trouver toutes les sessions impliquant la Russie (RU) ou la Chine (CN) qui
          utilisent le port 80 ainsi qu'un nom d'hôte contenant « com » :
          <pre>(country == RU || country == CN) &amp;&amp; port == 80 &amp;&amp; host == *com</pre>
        </div>
        <div class="mt-2">
          Trouver toutes les sessions de type « text/plain » impliquant le Canada (CA) et
          contenant moins de 20 paquets :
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
        La page Arkime est un tableau de bord : une grille de widgets qui représentent chacun la recherche et la plage de temps en cours.
        Chaque widget recherche l'expression de la barre de recherche, plus le filtre du tableau de bord, plus le filtre ou la vue propre au widget.
        Pour que le viewer s'ouvre sur cette page plutôt que sur Sessions, réglez Page de démarrage sur Arkime dans les
        <a href="help#settings">Paramètres</a>.
      </p>
      <p>
        <em>
          <strong>Note :</strong>
          Les tableaux de bord ne peuvent rechercher que sur une durée limitée à la fois (7 jours, sauf si votre administrateur a modifié
          <code>dashboardMaxQueryDays</code>). Avec une plage de temps plus longue, ou Tout, les widgets ne se chargent pas et un avertissement explique pourquoi.
        </em>
      </p>
      <div>
        <h6 id="dashboards">
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Tableaux de bord
        </h6>
        <p>
          Arkime est livré avec des tableaux de bord intégrés : Vue d'ensemble, Connexions, un pour chaque protocole,
          ainsi que Certificats, Bases de données, Fichiers, Hôtes, Multicast, OT, Routage, Sécurité, Logiciels et Tunnels dans le dossier Analyse.
          Les plugins tels que Suricata et Zeek Intel ajoutent les leurs dès que leurs champs existent.
          Les tableaux de bord intégrés ne peuvent pas être modifiés, mais vous pouvez en enregistrer une copie et modifier celle-ci.
          Les administrateurs peuvent en ajouter d'autres en plaçant des fichiers <code>*.dashboard.json</code> exportés dans le répertoire <code>dashboardsDir</code>.
        </p>
        <p>
          La page ouvre le tableau de bord indiqué dans l'URL (<code>?dashboard=&lt;id&gt;</code>),
          sinon votre tableau de bord par défaut, sinon Vue d'ensemble.
          Marquez un tableau de bord d'une étoile dans le menu des tableaux de bord pour en faire votre tableau de bord par défaut.
        </p>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-palette" /> Palette</dt>
          <dd>Choisit la palette de couleurs utilisée par les graphiques.</dd>
          <dt><v-icon icon="mdi-plus" /> Ajouter un widget</dt>
          <dd>Ajoute un widget et ouvre l'éditeur de widget.</dd>
          <dt><v-icon icon="mdi-content-save" /> Tableaux de bord</dt>
          <dd>
            Liste les tableaux de bord intégrés et enregistrés (regroupés en dossiers) et en charge un lorsque vous cliquez dessus.
            De là, vous pouvez aussi créer un nouveau tableau de bord, enregistrer le tableau de bord actuel (ou l'enregistrer comme nouveau tableau de bord),
            importer ou exporter un tableau de bord en JSON, exporter chaque graphique en PNG, enregistrer le tableau de bord en PDF avec la boîte de dialogue d'impression du navigateur,
            définir votre tableau de bord par défaut (<v-icon icon="mdi-star-outline" />), et modifier ou supprimer vos propres tableaux de bord.
            Les tableaux de bord peuvent être partagés avec des rôles et des utilisateurs, chacun avec un accès en lecture ou en modification, et organisés en dossiers.
          </dd>
          <dt><v-icon icon="mdi-cog" /> Paramètres</dt>
          <dd>
            Paramètres du tableau de bord. Le filtre du tableau de bord est une expression de recherche ajoutée à chaque widget de ce tableau de bord.
            Lorsqu'il est défini, une pastille <v-icon icon="mdi-filter-outline" /> l'affiche.
          </dd>
          <dt><v-icon icon="mdi-tune-variant" /> Contrôles</dt>
          <dd>Affiche les valeurs choisies dans les contrôles de filtre du tableau de bord. Son <v-icon icon="mdi-close" /> les efface.</dd>
          <dt><v-icon icon="mdi-cancel" /> Annuler</dt>
          <dd>Annule le chargement. Les widgets qui n'ont pas terminé peuvent ensuite être rechargés avec « Réessayer tous les échecs ».</dd>
          <dt><v-icon icon="mdi-refresh-auto" /> Actualisation automatique</dt>
          <dd>Recharge chaque widget à intervalle régulier, de 30 secondes à 1 heure. Elle est suspendue tant que la page est masquée.</dd>
        </dl>
        <p>
          Vos tableaux de bord, et ceux partagés avec vous, peuvent aussi être renommés, repartagés, réordonnés et supprimés dans les
          <a href="help#settings">Paramètres</a>.
        </p>
        <h6 id="widgets">
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Widgets
        </h6>
        <ul>
          <li>Faites glisser un widget par <v-icon icon="mdi-drag-vertical" /> pour le déplacer, et faites glisser son bord droit ou inférieur pour le redimensionner (de 1 à 4 colonnes de large, de 1 à 8 lignes de haut).</li>
          <li>Cliquez sur le titre d'un widget pour ouvrir le même graphique dans Graphique SPI, ou les mêmes sessions sur la page Sessions.</li>
          <li><v-icon icon="mdi-information-outline" /> montre comment le widget est configuré.</li>
          <li>
            Le menu <v-icon icon="mdi-dots-vertical" /> modifie le widget, l'ouvre dans Graphique SPI ou Sessions, l'enregistre comme
            <a href="help#savedGraphs">graphique enregistré de Graphique SPI</a>, le télécharge en PNG ou en CSV, indique la durée de sa requête ou le supprime.
          </li>
          <li>Cliquez sur une valeur d'un graphique pour ouvrir le <a href="help#valueMenu">menu de valeur</a>. Faites glisser sur une chronologie pour changer la plage de temps.</li>
        </ul>
        <p>
          Les widgets graphiques sont les mêmes que les <a href="help#spigraphTypes">types de graphique de Graphique SPI</a>
          (Tableau étant scindé en Tableau (uniques) et Tableau (intersection)).
          Les widgets suivants n'existent que sur les tableaux de bord :
        </p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Carte</dt>
          <dd>La carte du monde, avec les pays colorés selon le nombre de sessions ou n'importe quelle métrique.</dd>
          <dt>Métrique</dt>
          <dd>Un grand nombre pour la recherche, ou un par valeur principale d'un champ, avec en option une courbe de tendance et une comparaison avec le jour ou la semaine précédents.</dd>
          <dt>Jauge</dt>
          <dd>Une métrique dessinée sous forme de jauge, avec des niveaux d'avertissement et critique.</dd>
          <dt>Liste des sessions</dt>
          <dd>Les sessions correspondantes sous forme de tableau compact, avec les colonnes, le tri et le nombre de lignes de votre choix.</dd>
          <dt>Statistiques de capture</dt>
          <dd>Les statistiques actuelles des nœuds de capture.</dd>
          <dt>Informations temporelles</dt>
          <dd>La plage de temps et la délimitation de la recherche.</dd>
          <dt>Markdown</dt>
          <dd>Des notes, avec titres, gras, italique, code, listes et liens.</dd>
          <dt>Tableaux de bord</dt>
          <dd>Des liens vers d'autres tableaux de bord.</dd>
          <dt>Contrôle de filtre</dt>
          <dd>Vous permet de choisir les valeurs par lesquelles filtrer le tableau de bord, voir ci-dessous.</dd>
        </dl>
        <p>
          L'éditeur de widget définit le titre du widget, sa vue (type), son ou ses champs et, selon le type,
          la métrique et son mode d'agrégation (somme, moyenne, min, max, nombre de valeurs uniques, médiane, ou 90e, 95e ou 99e centile),
          un second champ de répartition, des barres empilées ou groupées, l'orientation, des axes linéaires, logarithmiques ou en pourcentage,
          une comparaison avec le jour ou la semaine précédents, des niveaux d'avertissement et critique, des intervalles numériques, le nombre de valeurs à afficher et leur ordre,
          la taille du widget, ainsi qu'un filtre ou une vue qui lui est propre. Il peut aussi partir d'un graphique enregistré de Graphique SPI.
        </p>
        <h6 id="dashboardVariables">
          <v-icon icon="mdi-tune-variant" />&nbsp;
          Contrôles de filtre et variables
        </h6>
        <p>
          Un widget de contrôle de filtre est une liste des valeurs principales d'un champ (avec leur nombre de sessions), un curseur de plage sur un champ numérique,
          ou une zone de texte (caractères génériques <code>*</code> autorisés).
          Les valeurs que vous choisissez filtrent tous les widgets, ou se contentent de définir une variable.
          Utilisez une variable sous la forme <code>${name}</code> dans le titre ou le filtre d'un widget, ou dans le filtre du tableau de bord, et elle est remplacée par les valeurs choisies.
          Si rien n'est choisi, un titre affiche « Tous » et la partie d'un filtre qui utilise la variable est omise.
          Les choix sont conservés dans l'URL, ce qui permet de partager un tableau de bord filtré sous forme de lien.
          Cliquer sur une valeur d'un graphique peut aussi proposer « Filtrer le tableau de bord par ceci ».
        </p>
      </div>

      <hr>

      <!-- SESSIONS -->
      <h3 id="sessions">
        <v-icon icon="mdi-swap-horizontal" />&nbsp;
        Sessions
      </h3>
      <p>
        La page Sessions d'Arkime est l'endroit où un analyste trouve l'essentiel des détails concernant
        les sessions qu'il étudie. Saisissez une recherche dans la <a href="help#search">barre de recherche</a>,
        puis ouvrez une session pour voir ses métadonnées et ses paquets.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-swap-horizontal" />&nbsp;
          Pagination
        </h6>
        <p>
          Les contrôles de pagination, sous la barre de recherche, permettent de parcourir les sessions renvoyées, de 10 à 1 000 par page (50 par défaut).
          Survolez le texte « Affichage de ... entrées » pour voir combien de sessions ont été parcourues au total.
        </p>
        <h6 id="views">
          <v-icon icon="mdi-eye" />&nbsp;
          Vues
        </h6>
        <p>
          Une « vue » est une expression de recherche qui s'ajoute aux requêtes existantes.
          Elle restreint l'ensemble des sessions et s'apparente à une vue de base de données.
          Les vues sont à utiliser pour les requêtes de recherche courantes qu'un analyste est amené à lancer régulièrement.
          Une vue peut être partagée avec d'autres utilisateurs et des rôles.
        </p>
        <p>
          Un utilisateur peut enregistrer la configuration actuelle des colonnes de Sessions avec une vue.
          Si une vue est enregistrée avec une configuration de colonnes, les colonnes du tableau des sessions
          sont elles aussi mises à jour lorsque la vue est appliquée.
        </p>
        <p>
          Un utilisateur peut en outre facilement enregistrer une expression de recherche comme vue en cliquant sur le bouton
          d'enregistrement ( <v-icon icon="mdi-content-save" /> ) situé à droite du champ de l'expression de recherche.
        </p>
        <div class="mt-2">
          Pour voir vos vues, cliquez sur le bouton en forme d'œil
          ( <v-icon icon="mdi-eye" /> ). Ce menu permet à un analyste de :
          <ul>
            <li>
              Appliquer une vue en cliquant sur son nom. La vue est alors superposée à la requête en cours et une recherche est lancée.
              Si les colonnes du tableau des sessions ont été enregistrées avec la vue, elles sont mises à jour.
              Cliquez sur « Aucun » pour ne plus utiliser de vue. Les vues partagées sont marquées par <v-icon icon="mdi-share-all" />.
            </li>
            <li>
              Cliquer sur « Nouvelle vue » ( <v-icon icon="mdi-plus-circle" /> ) pour ajouter la requête en cours comme nouvelle vue.
            </li>
            <li>
              Mettre à jour une vue en cliquant sur le bouton de modification.
              ( <v-icon icon="mdi-pencil-box" /> )
              Seul le créateur de la vue ou un administrateur peut la modifier ou la supprimer.
            </li>
            <li>
              Supprimer une vue en cliquant sur le bouton de suppression.
              ( <v-icon icon="mdi-trash-can-outline" /> )
            </li>
            <li>
              Placer l'expression de recherche de la vue dans le champ de l'expression de recherche
              en cliquant sur le bouton d'application de l'expression. ( <v-icon
                icon="mdi-share"
                class="mdi-flip-h" /> )
              Note : cela ne lance pas de recherche.
            </li>
            <li>
              Appliquer la configuration de colonnes de cette vue au tableau des sessions en cliquant sur
              le bouton d'application des colonnes. ( <v-icon icon="mdi-view-column" /> )
              Note : cela lance une recherche et met à jour les colonnes du tableau des sessions.
            </li>
          </ul>
        </div>
        <h6 id="actions">
          <v-icon icon="mdi-menu-down" />&nbsp;
          Actions
        </h6>
        <div>
          Le bouton d'actions ( <v-icon icon="mdi-menu-down" /> ), à côté de la barre de recherche, contient :
          <ol>
            <li>Exporter PCAP ou Exporter PCAPNG, pour les paquets des sessions. PCAPNG conserve toutes les interfaces et tous les types de lien ; un PCAP qui mélangerait des types de lien est refusé.</li>
            <li>Exporter CSV, pour les champs des sessions.</li>
            <li>Ajouter des tags ou Retirer des tags. Les sessions taguées peuvent ensuite être retrouvées avec <code>tags == "blah"</code>.</li>
            <li>Supprimer les données, qui efface les paquets et/ou supprime les données SPI (si vous disposez des privilèges de suppression de données).</li>
            <li>Envoyer les sessions à un autre cluster Arkime pour une analyse plus poussée (un élément par cluster configuré).</li>
            <li>Exporter l'intersection, qui compte les combinaisons uniques de plusieurs champs et ouvre les résultats dans un nouvel onglet.</li>
            <li>Créer une requête périodique, qui ouvre dans un nouvel onglet l'onglet Requêtes périodiques de la page Chasse.</li>
          </ol>
          Les actions d'export, de tag, de suppression et d'envoi peuvent s'appliquer aux sessions qui ont été ouvertes,
          aux sessions visibles sur la page en cours ou à toutes les sessions correspondant à la recherche.
          Elles peuvent aussi inclure les autres segments des longues sessions qui ont été découpées en segments liés.
        </div>
        <h6 id="visualizations">
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Visualisations
        </h6>
        <div>
          Les pages Sessions et Vue SPI affichent, au-dessus des résultats, un graphique chronologique de la recherche.
          Survolez le graphique pour afficher ses contrôles :
          <ul>
            <li>
              Afficher par Sessions ou selon les Filtres de données de chronologie choisis dans les <a href="help#settings">Paramètres</a>
              (Paquets, Octets et Octets de données par défaut).
              Paquets, Octets et Octets de données affichent la source et la destination dans des couleurs différentes.
            </li>
            <li>Lignes ou Barres, sur une échelle Linéaire ou Log.</li>
            <li>
              Cliquez et faites glisser sur le graphique pour zoomer sur cette période.
              Note : cela lance une nouvelle requête.
            </li>
            <li>
              <v-icon icon="mdi-magnify-plus" /> et <v-icon icon="mdi-magnify-minus" /> zooment en avant et en arrière,
              et <v-icon icon="mdi-chevron-left" /> et <v-icon icon="mdi-chevron-right" /> reculent et avancent dans le temps
              de la durée choisie dans la liste déroulante. Note : ces boutons lancent une nouvelle requête.
            </li>
            <li>
              « Redémarrages de capture » trace une ligne en pointillés à chaque démarrage d'un nœud de capture,
              sur les 10 derniers jours environ.
              Servez-vous de cet indicateur pour éviter les conclusions erronées sur les sessions :
              lorsqu'un processus de capture redémarre, le suivi de l'état des protocoles
              est perdu et le décompte des segments repart de zéro.
            </li>
            <li>« Englobant » compte chaque session dans tous les intervalles de temps qu'elle couvre, au lieu d'un seul.</li>
            <li>Une ligne en pointillés marque l'heure actuelle, et les heures ouvrées sont ombrées si votre administrateur les a configurées.</li>
          </ul>
          Cliquez sur <v-icon icon="mdi-earth" /> pour ouvrir la carte du monde des pays des sessions.
          Activez ou désactivez les pays source (S), destination (D) et XFF, agrandissez-la avec <v-icon icon="mdi-arrow-expand" /> pour voir le top 10,
          et zoomez avec les boutons ou la molette de la souris. Cliquez sur un pays pour l'ajouter à la recherche.
        </div>
        <h6 id="sessionsTable">
          <v-icon icon="mdi-table" />&nbsp;
          Tableau des sessions
        </h6>
        <p>
          Le bouton d'options du tableau ( <v-icon icon="mdi-table-cog" /> ), dans l'en-tête de la première colonne, permet de :
        </p>
        <ul>
          <li>Ouvrir toutes les sessions visibles (jusqu'à 50), ou fermer toutes les sessions ouvertes.</li>
          <li>Ajuster le tableau à la fenêtre.</li>
          <li>Basculer les colonnes visibles ( <v-icon icon="mdi-view-column" /> ), avec une zone de recherche pour trouver des champs.</li>
          <li>
            Enregistrer les colonnes comme disposition des colonnes ( <v-icon icon="mdi-content-save-plus" /> ), mettre à jour la disposition chargée,
            ou charger une disposition enregistrée ( <v-icon icon="mdi-folder-open" /> ), y compris les dispositions partagées avec vous
            ( <v-icon icon="mdi-account-multiple" /> ) et « Arkime par Défaut ».
            Les dispositions se modifient et se partagent dans les <a href="help#settings">Paramètres</a>.
          </li>
        </ul>
        <p>
          <em>
            <strong>Exemple :</strong>
            Un analyste qui étudie des sessions IRC suspectes peut n'afficher que les colonnes Heure de début, IP source, IP dest, Port dest, Canal IRC et Pseudo IRC,
            enregistrer cela comme disposition, puis la recharger pour l'enquête suivante.
          </em>
        </p>
        <p>
          La colonne Info, toujours en dernier, affiche quelques champs intéressants pour chaque session.
          Son propre bouton <v-icon icon="mdi-table-cog" /> choisit, enregistre et charge les champs qu'elle affiche.
        </p>
        <div class="mt-2">
          Survolez un en-tête de colonne et cliquez sur le bouton du menu de colonne ( <v-icon icon="mdi-menu-down" /> ) pour :
          <ul>
            <li>Masquer la colonne</li>
            <li>Exporter les valeurs uniques de la colonne, avec ou sans leur nombre (et avec les ports, pour les champs IP)</li>
            <li>Ouvrir le champ dans <a href="help#spigraph">Graphique SPI</a></li>
            <li>Ajouter <code>field == EXISTS!</code> à la recherche</li>
            <li>Pivoter sur le champ, ce qui ouvre un nouvel onglet Sessions recherchant toutes les valeurs de cette page</li>
          </ul>
        </div>
        <p>
          Cliquez sur un en-tête de colonne pour trier selon cette colonne, et maintenez Maj en cliquant pour ajouter (ou retirer) un tri secondaire.
          Faites glisser un en-tête de colonne pour déplacer la colonne, et faites glisser son bord pour la redimensionner.
        </p>
        <p>
          Tant que des sessions sont ouvertes, l'onglet <v-icon icon="mdi-chevron-double-left" />, sur le côté droit de la page,
          les liste. Cliquez sur l'une d'elles pour faire défiler la page jusqu'à elle.
        </p>
        <h6 id="sessionDetail">
          <v-icon icon="mdi-plus" />&nbsp;
          Détail de session
        </h6>
        <p>
          Cliquez sur le bouton plus à gauche d'une session pour l'ouvrir.
          Le détail de session comporte jusqu'à trois onglets ; celui qui s'ouvre en premier se règle dans les <a href="help#settings">Paramètres</a>.
        </p>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-information-outline" /> Détails</dt>
          <dd>
            Tous les champs de la session, dans des fiches : Général, puis une par protocole.
            Cliquez sur le titre d'une fiche pour la replier, et utilisez le bouton <v-icon icon="mdi-view-column" /> pour afficher une, deux ou trois colonnes.
            Le menu du libellé, à côté de chaque champ, exporte ses valeurs uniques, l'ouvre dans Graphique SPI,
            l'active ou le désactive comme colonne ou dans la colonne Info, ou ajoute <code>EXISTS!</code> à la recherche.
          </dd>
          <dt><v-icon icon="mdi-package-variant-closed" /> Paquets</dt>
          <dd>
            Les paquets de la session. Choisissez le nombre de paquets à afficher et le format (naturel, ascii, utf8 ou hexadécimal),
            et affichez ou masquez les paquets source et destination.
            Le menu Options de paquets affiche les paquets bruts ou réassemblés, les informations de paquet (horodatages) et les numéros de ligne (hexadécimal),
            décompresse les données, affiche les images et les fichiers (soyez prudent si vous enquêtez sur des images sensibles),
            applique des décodages (UnXOR, Unbase64) et ouvre les paquets dans CyberChef.
            Masqué si vous n'êtes pas autorisé à voir les PCAP.
          </dd>
          <dt><v-icon icon="mdi-magnify-scan" /> Shark</dt>
          <dd>
            Une dissection des paquets à la manière de Wireshark, avec une liste des paquets, un arbre des protocoles et les octets en hexadécimal dans des panneaux redimensionnables.
            Le viewer exécute <a href="https://www.wireshark.org/docs/man-pages/tshark.html">tshark</a>, issu de
            <a href="https://www.wireshark.org">Wireshark</a>, comme programme distinct pour effectuer la dissection.
            Affiché uniquement si tshark est installé pour le viewer.
            Voir <a
              href="help#credits"
              class="no-decoration">Crédits</a>.
          </dd>
        </dl>
        <p>
          Chaque onglet dispose d'une zone de recherche ( <v-icon icon="mdi-magnify" /> ). Dans Paquets, elle recherche dans le contenu des paquets en ascii, hex ou regex.
          La barre d'outils située au-dessus des onglets permet de :
        </p>
        <ul>
          <li><v-icon icon="mdi-link" /> copier ou ouvrir un permalien de la session, ou pivoter vers celui-ci</li>
          <li><v-icon icon="mdi-download" /> télécharger la session en PCAP ou PCAPNG et, pour les sessions segmentées, le segment ou la session entière</li>
          <li><v-icon icon="mdi-arrow-up-circle" /> <v-icon icon="mdi-arrow-down-circle" /> télécharger les données brutes source ou destination</li>
          <li><v-icon icon="mdi-source-branch" /> rechercher tous les segments d'une longue session</li>
          <li><v-icon icon="mdi-cog" /> exporter, taguer, supprimer ou envoyer cette session</li>
        </ul>
        <h6 id="valueMenu">
          <v-icon icon="mdi-menu-down" />&nbsp;
          Menus de valeur
        </h6>
        <p>
          Cliquez sur la valeur d'un champ presque partout dans Arkime (tableau des sessions, détail de session, Vue SPI, Graphique SPI, Featherprint) pour ouvrir son menu :
        </p>
        <ul>
          <li>Ajouter la valeur à la recherche avec <strong>et</strong>, <strong>et non</strong>, <strong>ou</strong> ou <strong>ou non</strong> (et avec le port, pour les champs IP)</li>
          <li>Ouvrir les sessions, Nouvel onglet Sessions ou Nouvel onglet Sessions avec uniquement cette valeur</li>
          <li>Copier la valeur</li>
          <li>Toutes les actions de valeur configurées par votre administrateur, comme Featherprint Lookup pour les IP</li>
        </ul>
        <p>Cliquer sur une heure de début ou de fin définit l'heure de début ou de fin de la recherche.</p>
      </div>

      <hr>

      <!-- SPI VIEW -->
      <h3 id="spiview">
        <v-icon icon="mdi-eyedropper" />&nbsp;
        Vue SPI
      </h3>
      <p>
        La Vue SPI (Session Profile Information) sert à explorer en profondeur des métriques précises d'une session qu'un analyste souhaite étudier plus avant.
        Elle affiche les valeurs principales des champs que vous choisissez, avec leur nombre, pour voir d'un coup d'œil ce que contiennent vos données.
        Au lieu d'écrire une requête à la main, un analyste peut cliquer sur une valeur pour l'ajouter à la recherche avec le <a href="help#valueMenu">menu de valeur</a>.
        Par exemple, pour voir tous les en-têtes d'autorisation BASIC enregistrés sur la fenêtre de temps en cours, ouvrez la catégorie http et activez le
        champ http.authorization. La recherche peut ensuite être modifiée pour inclure une chaîne d'autorisation précise,
        ou un caractère générique pour voir tous les en-têtes d'autorisation d'un certain type (Basic *, BEARER *, etc.).
      </p>
      <ul>
        <li>
          Les champs sont regroupés par catégories. Cliquez sur le titre d'une catégorie pour l'ouvrir ou la fermer.
          Chaque catégorie liste ses protocoles avec leur nombre, et « Tout charger » et « Tout décharger » affichent ou masquent tous ses champs.
        </li>
        <li>
          Cliquez sur le nom d'un champ dans la catégorie pour l'afficher ou le masquer, ou recherchez des champs dans la catégorie.
          <v-icon icon="mdi-chevron-double-down" /> affiche tous les champs de la catégorie.
        </li>
        <li>
          Chaque champ affiché liste ses valeurs avec leur nombre. Cliquez sur « plus... » ou « ...moins » pour afficher 100 valeurs de plus ou de moins.
          Le menu du champ le masque, exporte ses valeurs uniques, l'ouvre dans Graphique SPI ou pivote sur lui
          (un nouvel onglet Sessions recherchant toutes ses valeurs listées).
        </li>
        <li>Le <a href="help#visualizations">graphique chronologique et la carte</a> fonctionnent comme sur la page Sessions.</li>
      </ul>
      <p>
        <strong>Astuce :</strong>
        L'analyste peut enregistrer ou charger les champs qu'il a affichés ou masqués sur la page Vue SPI en cliquant sur le bouton d'enregistrement/chargement de la configuration des champs
        ( <v-icon icon="mdi-view-column" /> ). Ces dispositions peuvent être partagées et modifiées dans les <a href="help#settings">Paramètres</a>.
      </p>

      <hr>

      <!-- SPI GRAPH -->
      <h3 id="spigraph">
        <v-icon icon="mdi-chart-bar" />&nbsp;
        Graphique SPI
      </h3>
      <p>
        La page Graphique SPI représente graphiquement les valeurs principales de n'importe quel champ. Elle est très utile aussi bien pour avoir une vue d'ensemble de l'activité
        que pour une analyse approfondie. Par exemple, pour représenter les valeurs de http.user observées sur la fenêtre de temps en cours,
        saisissez http.user dans la zone du champ Graphique SPI.
        Choisissez un type de graphique ; les types Connexions, Arbre de connexions et Cercle de connexions montrent qui communique avec qui.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Barre d'outils
        </h6>
        <dl class="dl-horizontal has-icons">
          <dt>Type de graphique</dt>
          <dd>Le type de graphique, voir <a href="help#spigraphTypes">ci-dessous</a>.</dd>
          <dt><v-icon icon="mdi-content-save" /> Graphiques enregistrés</dt>
          <dd>Le menu des <a href="help#savedGraphs">graphiques enregistrés</a>.</dd>
          <dt><v-icon icon="mdi-cog" /> Paramètres</dt>
          <dd>Tous les paramètres du graphique, voir <a href="help#spigraphSettings">Paramètres du graphique</a>.</dd>
          <dt>Graphique SPI</dt>
          <dd>Le champ à représenter. La valeur par défaut se règle dans les <a href="help#settings">Paramètres</a>.</dd>
          <dt>Max. éléments</dt>
          <dd>Le nombre de valeurs principales du champ à afficher. Augmentez-le pour voir plus de valeurs d'un champ très varié.</dd>
          <dt>Métrique</dt>
          <dd>Sessions, ou l'un de vos Filtres de données de chronologie, pour les types qui le prennent en charge.</dd>
          <dt>Ajouter un autre champ</dt>
          <dd>
            Barres, Beignet, Gaufre, Tableau, Treemap, Sankey, Matrice et Mosaïque peuvent représenter plusieurs champs.
            Chaque champ ajouté apparaît sous forme de pastille, que l'on peut faire glisser pour la réordonner ou supprimer avec <v-icon icon="mdi-close" />.
          </dd>
          <dt><v-icon icon="mdi-download" /> Exporter CSV</dt>
          <dd>Exporte les données dans un fichier CSV, pour les types qui le prennent en charge.</dd>
        </dl>
        <h6 id="spigraphTypes">
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Types de graphique
        </h6>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Chronologie</dt>
          <dd>
            Une chronologie pour chaque valeur principale. L'option Disposition affiche une chronologie (et une carte) par valeur,
            ou un seul graphique avec les valeurs empilées, en pourcentage ou superposées. Faites glisser dessus pour changer la plage de temps.
          </dd>
          <dt>Aires</dt>
          <dd>Les chronologies des valeurs sous forme d'aires pleines, empilées, en pourcentage ou superposées.</dd>
          <dt>Heure de la journée</dt>
          <dd>Une semaine d'heures colorées selon la métrique, pour l'ensemble de la recherche et pour chaque valeur principale, afin de repérer le trafic en dehors des heures habituelles.</dd>
          <dt>Carte thermique</dt>
          <dd>Une ligne par valeur et une colonne par intervalle de temps, ombrées selon la métrique. Survolez une cellule pour voir son nombre.</dd>
          <dt>Barres</dt>
          <dd>Une barre par valeur. Un second champ divise chaque barre en segments empilés ou groupés. Les barres peuvent être horizontales.</dd>
          <dt>Combiné</dt>
          <dd>Les valeurs principales sous forme de barres pour une métrique, avec une ligne pour une autre métrique sur son propre axe (les sessions et les octets, par exemple).</dd>
          <dt>Nuage de points</dt>
          <dd>Les valeurs principales placées selon deux métriques et dimensionnées selon une troisième, facultative, afin de repérer les valeurs qui se démarquent.</dd>
          <dt>Beignet</dt>
          <dd>
            Des anneaux imbriqués, un par champ, ou plusieurs petits graphiques circulaires, un par valeur du premier champ.
            L'option Afficher « Autre » ajoute une part pour tout ce qui ne figure pas dans les valeurs principales. Faites défiler pour zoomer et faites glisser pour vous déplacer.
          </dd>
          <dt>Nuage de mots</dt>
          <dd>Les valeurs du champ dimensionnées selon leur nombre. Cliquez sur un mot pour l'ajouter à la recherche.</dd>
          <dt>Gaufre</dt>
          <dd>100 carrés, chacun représentant 1 % des sessions, colorés selon les valeurs principales. Un second champ dessine une gaufre par valeur.</dd>
          <dt>Tableau</dt>
          <dd>
            Les valeurs et leur nombre. Avec plusieurs champs, Intersection liste leurs combinaisons et Uniques liste côte à côte les valeurs principales de chaque champ.
            Cliquez sur un en-tête pour trier, et masquez ou affichez des colonnes.
          </dd>
          <dt>Treemap</dt>
          <dd>Des rectangles imbriqués dimensionnés selon leur nombre, un niveau par champ.</dd>
          <dt>Sankey</dt>
          <dd>Des flux allant des valeurs de chaque champ vers celles du champ suivant.</dd>
          <dt>Matrice</dt>
          <dd>Les valeurs d'un champ sur le côté et celles d'un second champ en haut, chaque cellule étant ombrée selon les sessions qu'elles ont en commun.</dd>
          <dt>Mosaïque</dt>
          <dd>Les valeurs du premier champ sous forme de colonnes dont la largeur correspond à leur part des sessions, chacune divisée selon les valeurs du second champ.</dd>
          <dt>Connexions</dt>
          <dd>Un graphe de forces des valeurs source et destination, voir <a href="help#connections">Connexions</a>.</dd>
          <dt>Arbre de connexions</dt>
          <dd>Qui a atteint quoi à partir d'un hôte, saut par saut.</dd>
          <dt>Cercle de connexions</dt>
          <dd>Des hôtes disposés sur un anneau, avec un arc entre chaque paire ayant communiqué, coloré selon le protocole ou un champ de votre choix.</dd>
        </dl>
        <p>
          Les graphiques Beignet, Tableau, Treemap, Sankey, Matrice et Mosaïque, ainsi que les graphiques Barres et Gaufre divisés, ne comptent que les sessions.
          Survolez une valeur pour afficher un popup avec son nombre et son <a href="help#valueMenu">menu de valeur</a> ;
          Échap ou <v-icon icon="mdi-close" /> le ferme.
        </p>
        <h6 id="spigraphSettings">
          <v-icon icon="mdi-cog" />&nbsp;
          Paramètres du graphique
        </h6>
        <p>
          Le bouton <v-icon icon="mdi-cog" /> ouvre tous les paramètres du graphique, y compris ceux qui n'ont pas de contrôle dans la barre d'outils.
          Ce sont les mêmes paramètres que ceux d'un widget de tableau de bord, comme le mode d'agrégation de la métrique
          (somme, moyenne, min, max, nombre de valeurs uniques, médiane ou un centile), les niveaux d'avertissement et critique, l'orientation, l'échelle des axes,
          les intervalles numériques et l'ordre.
          Pour Chronologie, Aires, Heure de la journée, Carte thermique, Combiné et Nuage de points, on y trouve aussi « Trier par » (nombre ou ordre alphabétique)
          et « Actualiser toutes les », qui recharge le graphique à intervalle de quelques secondes.
          Cliquez sur Appliquer pour redessiner le graphique.
        </p>
        <h6 id="savedGraphs">
          <v-icon icon="mdi-content-save" />&nbsp;
          Graphiques enregistrés
        </h6>
        <p>
          Le menu <v-icon icon="mdi-content-save" /> enregistre le graphique actuel (son type, ses champs, ses options, sa recherche et sa vue),
          met à jour le graphique chargé ou charge un graphique enregistré, y compris les graphiques partagés avec vous ( <v-icon icon="mdi-share-all" /> ).
          Les graphiques enregistrés peuvent être partagés avec des rôles et des utilisateurs et organisés en dossiers.
          « Ajouter le graphique actuel au tableau de bord » l'ajoute comme widget à un <a href="help#arkime">tableau de bord Arkime</a>.
          Vos graphiques enregistrés peuvent aussi être gérés dans les <a href="help#settings">Paramètres</a>.
        </p>
        <h6 id="connections">
          <v-icon icon="mdi-sitemap" />&nbsp;
          Graphiques de connexions
        </h6>
        <p>
          Le type de graphique Connexions (qui remplace l'ancienne page Connexions) dessine un graphe entre les valeurs source et destination de votre choix.
          Cette méthode permet de repérer visuellement des relations.
          Par exemple, réglez Source sur ip.src et Dest sur ip.dst:port pour voir quelles IP source communiquent avec quelles combinaisons d'IP et de port de destination.
          Les nœuds qui sont uniquement source, uniquement destination, ou les deux, sont colorés différemment, comme l'indiquent les pastilles Source, Dest et « Source et dest ».
          Les types de graphique Arbre de connexions et Cercle de connexions dessinent les mêmes connexions d'une autre manière.
        </p>
        <p>
          <em>
            <strong>Note :</strong>
            Les champs Source et Dest par défaut peuvent être définis dans les paramètres généraux (Connexions source et Connexions destination).
          </em>
        </p>
        <dl class="dl-horizontal has-icons">
          <dt>Taille de l'échantillon</dt>
          <dd>Le nombre de sessions à partir desquelles le graphe est construit.</dd>
          <dt>Connexions min.</dt>
          <dd>Le nombre minimal de sessions entre deux nœuds pour qu'ils soient affichés.</dd>
          <dt>Poids</dt>
          <dd>Ce qui détermine la taille des nœuds et des liens : Sessions, Paquets, Total des octets bruts, Total des octets de données ou Aucun.</dd>
          <dt><v-icon icon="mdi-circle-outline" /> Champs des popups</dt>
          <dd>
            <v-icon icon="mdi-circle-outline" /> choisit les champs affichés dans les popups de nœuds,
            et <v-icon icon="mdi-link" /> les champs affichés dans les popups de liens.
          </dd>
          <dt>Racine et Profondeur</dt>
          <dd>Arbre de connexions uniquement. L'hôte d'où part l'arbre (par défaut, la source la plus active) et le nombre de sauts à suivre. Cliquez sur un nœud pour en faire la racine.</dd>
          <dt>Maximum affiché</dt>
          <dd>Cercle de connexions uniquement. Le nombre d'hôtes les plus actifs placés sur l'anneau. Survolez un hôte ou une couleur de la légende pour ne mettre en évidence que ses arcs.</dd>
        </dl>
        <ul>
          <li>
            Survolez un nœud ou un lien pour afficher un popup avec ses sessions, ses liens et les champs que vous avez choisis.
            Le popup permet de masquer le nœud ou le lien jusqu'à ce que le graphe soit redessiné.
            Échap ou <v-icon icon="mdi-close" /> le ferme.
          </li>
          <li>Connexions uniquement : faites glisser un nœud pour le verrouiller à sa place, et cliquez sur <v-icon icon="mdi-lock-open" /> pour déverrouiller tous les nœuds.</li>
          <li>Connexions uniquement : <v-icon icon="mdi-plus-network" /> et <v-icon icon="mdi-minus-network" /> augmentent ou réduisent la distance entre les nœuds.</li>
          <li><v-icon icon="mdi-format-font-size-increase" /> et <v-icon icon="mdi-format-font-size-decrease" /> changent la taille des libellés des nœuds.</li>
          <li>Faites défiler, ou cliquez sur <v-icon icon="mdi-magnify-plus" /> et <v-icon icon="mdi-magnify-minus" />, pour zoomer en avant et en arrière.</li>
          <li><v-icon icon="mdi-download" /> télécharge un PNG du graphe.</li>
        </ul>
        <div class="mt-2">
          Définissez une plage de temps « Ligne de base » pour mettre en évidence les changements sur le réseau :
          les nouvelles connexions qui y apparaissent et les anciennes qui en disparaissent sont signalées.
          Des indications, à côté du libellé de chaque nœud et dans les popups de nœuds, décrivent l'état de chaque nœud :
          <ul>
            <li>Nouveaux nœuds ( ✨) - dans les résultats actuels mais pas dans ceux de la ligne de base.</li>
            <li>Anciens nœuds ( 🚫) - uniquement dans les résultats de la ligne de base.</li>
            <li>Nœuds communs - à la fois dans les résultats actuels et dans ceux de la ligne de base.</li>
          </ul>
        </div>
        <div class="mt-2">
          Une fois une plage de temps choisie comme ligne de base, « Visibilité de la ligne de base » affiche :
          <ul>
            <li>Tout - tous les nœuds</li>
            <li>Actuel - les nœuds présents dans les résultats de la requête sur la période « actuelle »</li>
            <li>Ligne de base - les nœuds présents dans les résultats de la requête sur la période « ligne de base »</li>
            <li>Nouveau uniquement - les nœuds présents sur la période « actuelle » mais PAS sur la période « ligne de base »</li>
            <li>Ligne de base uniquement - les nœuds présents sur la période « ligne de base » mais PAS sur la période « actuelle »</li>
          </ul>
        </div>
      </div>

      <hr>

      <!-- HUNT -->
      <h3 id="hunt">
        <v-icon icon="mdi-eye" />&nbsp;
        Chasse
      </h3>
      <p>
        La page Chasse comporte deux onglets, selon le moment où ils examinent les sessions :
        <strong>Rechercher une fois</strong> ( <v-icon icon="mdi-eye" /> ) recherche dans les paquets des sessions dont vous disposez déjà,
        et <strong>Surveiller en continu</strong> ( <v-icon icon="mdi-autorenew" /> ) continue de vérifier les nouvelles sessions à mesure qu'elles arrivent.
        Rechercher une fois et les chasses récurrentes nécessitent la permission Chasse (<code>packetSearch</code>), et les requêtes périodiques sont masquées par <code>disableCron</code>.
      </p>
      <table class="arkime-table mb-3">
        <thead>
          <tr>
            <th>&nbsp;</th>
            <th>Examine</th>
            <th>Quand</th>
            <th>Coût</th>
            <th>Ce qu'elle fait d'une correspondance</th>
          </tr>
        </thead>
        <tbody>
          <tr>
            <th><v-icon icon="mdi-eye" />&nbsp;Chasse (Rechercher une fois)</th>
            <td>Contenu des paquets : texte, hex ou regex</td>
            <td>Une fois, sur la plage de temps de la barre de recherche</td>
            <td>Élevé, lit le pcap, une chasse à la fois</td>
            <td>Ajoute huntName et huntId, notifie, peut générer une détection</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-eye-refresh" />&nbsp;Chasse récurrente (Surveiller en continu)</th>
            <td>Contenu des paquets des sessions qui correspondent à une expression</td>
            <td>Toutes les quelques minutes, sur les nouvelles sessions</td>
            <td>Élevé, alterne avec les autres chasses</td>
            <td>Comme une chasse</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-database-refresh" />&nbsp;Requête périodique (Surveiller en continu)</th>
            <td>Champs de session indexés par Arkime, n'importe quelle expression</td>
            <td>Chaque minute, sur les nouvelles sessions avec 90 secondes de retard</td>
            <td>Faible</td>
            <td>Tague, exporte vers un autre cluster, notifie, peut générer une détection</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-file-code" />&nbsp;Règles de détection, scripts et plugins</th>
            <td>La session telle que la capture la voit</td>
            <td>À l'arrivée des paquets</td>
            <td>Le plus faible</td>
            <td>Génère une détection</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-shield-alert" />&nbsp;Page Détections</th>
            <td colspan="4">
              Ce n'est pas une recherche : la liste à trier de tout ce que les éléments ci-dessus ont généré.
            </td>
          </tr>
        </tbody>
      </table>
      <p>
        Une requête périodique qui génère des détections et une règle d'un fichier de règles peuvent se ressembler.
        Utilisez une règle lorsque les champs dont elle a besoin sont connus au moment de la capture et que la règle peut résider dans un fichier ;
        utilisez une requête périodique pour les champs ajoutés plus tard, comme les champs WISE ou les tags, ou lorsque des utilisateurs sans accès aux fichiers de règles doivent en créer une.
      </p>
      <p>
        L'onglet Rechercher une fois permet aux utilisateurs de rechercher du texte dans les paquets des sessions, pour trouver ce que l'indexation a manqué.
        Pour lancer une chasse, cliquez sur le bouton « Créer une tâche de recherche de paquets » à droite des onglets.
        Le formulaire commence par les sessions à parcourir : une expression et une plage de temps.
        Elles reprennent au départ votre recherche de la page Sessions ; affiner d'abord les sessions là-bas fonctionne donc aussi.
        En dessous, le formulaire indique le nombre de sessions que la chasse parcourra, et se met à jour lorsque vous les modifiez.
        Le reste du formulaire est décrit ci-dessous :
      </p>
      <dl class="dl-horizontal dl-horizontal-wide">
        <dt>Nom</dt>
        <dd>Le nom de la chasse (plusieurs chasses peuvent porter le même nom)</dd>
        <dt>Nombre max. de paquets à examiner par session</dt>
        <dd>Le nombre maximal de paquets dans lesquels la chasse recherchera pour chaque session</dd>
        <dt>Notificateurs</dt>
        <dd>Notificateurs facultatifs à déclencher en cas d'erreur, lorsqu'il y a des correspondances (toutes les 10 minutes) ou lorsque la chasse est terminée.</dd>
        <dt>Description</dt>
        <dd>La description de la chasse (utile en cas de partage)</dd>
        <dt>Texte de recherche</dt>
        <dd>Le texte à rechercher, en ascii, ascii sensible à la casse, hex, regex sécurisée ou regex hex sécurisée (syntaxe RE2)</dd>
        <dt>Rechercher les paquets source/destination</dt>
        <dd>Indique s'il faut rechercher dans les paquets source, destination ou les deux. Il faut en sélectionner au moins un.</dd>
        <dt>Rechercher les paquets bruts/réassemblés</dt>
        <dd>Indique s'il faut rechercher dans les paquets bruts ou réassemblés</dd>
        <dt>Partager avec des rôles</dt>
        <dd>Les rôles qui peuvent voir les résultats.</dd>
        <dt>Utilisateurs</dt>
        <dd>Une liste, séparée par des virgules, d'utilisateurs à ajouter à la chasse pour qu'ils puissent voir les résultats.</dd>
        <dt>Récurrente</dt>
        <dd>
          Pour continuer à rechercher dans les nouvelles sessions au lieu de rechercher une seule fois, créez une chasse récurrente dans l'onglet Surveiller en continu.
        </dd>
        <dt>Générer des détections</dt>
        <dd>
          Génère une détection pour chaque session correspondante, avec le nom, la gravité et les autres paramètres indiqués.
          Affiché lorsque la base de données a été mise à niveau ; l'activer ou le modifier nécessite l'un des <code>detectionsCreateRoles</code> (arkimeAdmin par défaut).
        </dd>
      </dl>
      <p>
        Une fois créée, la chasse est ajoutée à la <strong>file d'attente des tâches de chasse</strong>. Les chasses s'exécutent une à la fois et
        peuvent être mises en pause pour qu'une autre chasse puisse s'exécuter. Une fois terminée, une chasse est ajoutée à
        l'<strong>historique des tâches de chasse</strong>. Vous pouvez alors ouvrir les sessions qui correspondent à la chasse,
        la relancer sur une plage de temps de votre choix ( <v-icon icon="mdi-refresh" /> ) ou la répéter sur sa plage de temps d'origine ( <v-icon icon="mdi-repeat" /> ),
        modifier sa description et les personnes avec qui elle est partagée, ou la supprimer de l'historique.
        Vous pouvez aussi annuler une chasse. Cela arrête simplement la recherche dans les paquets et déplace la chasse dans l'historique des chasses.
      </p>
      <p>
        Les chasses ajoutent les champs <code>huntName</code> et <code>huntId</code> aux sessions à mesure qu'elles correspondent.
        Vous pouvez rechercher ces champs à tout moment dans la barre de recherche des sessions. Supprimer une chasse de l'historique
        ne retire pas ces champs des sessions. S'il y a des correspondances et que vous disposez des privilèges de suppression, vous
        pouvez retirer ces champs en cliquant sur le bouton <v-icon icon="mdi-close" />.
      </p>
      <p>
        <strong>Info :</strong> Un utilisateur normal ne peut voir, mettre en pause ou supprimer que ses propres chasses (et voir les résultats des chasses partagées avec lui), alors qu'un administrateur peut voir, mettre en pause ou supprimer toutes les chasses.<br>
        <strong>Avertissement :</strong> La recherche dans les paquets est longue et peut ralentir le viewer si elle porte sur un grand nombre de sessions.
        Les utilisateurs sont avertis s'ils tentent de rechercher dans plus de 100 000 sessions. Les utilisateurs normaux ne peuvent pas rechercher dans plus de 1 000 000
        de sessions, et les administrateurs dans plus de 10 000 000 de sessions (ces valeurs peuvent être modifiées dans la configuration).
      </p>
      <h6 id="periodicQueries">
        <v-icon icon="mdi-autorenew" />&nbsp;
        Surveiller en continu
      </h6>
      <p>
        L'onglet Surveiller en continu liste les surveillances : les requêtes périodiques ( <v-icon icon="mdi-database-refresh" /> ), qui vérifient les champs de session,
        et les chasses récurrentes ( <v-icon icon="mdi-eye-refresh" /> ), qui recherchent aussi dans le contenu des paquets.
        « Nouvelle surveillance » demande laquelle créer. Dépliez une surveillance pour la modifier.
        <br>
        Une chasse récurrente continue, toutes les quelques minutes, de rechercher les nouvelles sessions qui correspondent à son expression, à partir de l'heure de début choisie pour elle.
        Elle s'exécute quelques minutes derrière l'heure actuelle. Entre deux passages, elle attend ( <v-icon icon="mdi-timer-sand" /> ),
        et elle continue jusqu'à ce qu'elle soit mise en pause ou arrêtée. Une chasse récurrente arrêtée passe dans l'historique des chasses de l'onglet Rechercher une fois.
        <br>
        Les requêtes périodiques peuvent taguer les sessions correspondantes, ou les taguer et les envoyer à un autre cluster,
        générer une détection pour chaque session correspondante (nécessite l'un des <code>detectionsCreateRoles</code>, arkimeAdmin par défaut),
        et déclencher des notificateurs. La requête porte sur les sessions avec un retard de 90 secondes, afin de s'assurer que toutes
        les mises à jour de la session sont terminées.
      </p>

      <template v-if="!$constants.DISABLE_DETECTIONS_UI">
        <hr>

        <!-- DETECTIONS -->
        <h3 id="detections">
          <v-icon icon="mdi-shield-alert-outline" />&nbsp;
          Détections
        </h3>
        <p>
          La page Détections liste les enregistrements de détection levés par les fichiers de règles, les scripts, les plugins, les chasses et les requêtes périodiques.
          Un enregistrement est une détection d’une règle ; ses répétitions tant qu’il est encore ouvert s’ajoutent à son compteur au lieu de créer de nouveaux enregistrements.
          La page recherche dans la plage de temps choisie dans la barre de recherche.
          Pour activer les détections, utiliser les règles d’exemple ou écrire les vôtres, consultez <a href="https://arkime.com/detections">arkime.com/detections</a>.
        </p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Recherche</dt>
          <dd>
            Une expression sur les enregistrements, par exemple <code>severity &gt;= medium &amp;&amp; ip == 10.0.0.0/8</code>.
            Les champs se complètent automatiquement pendant la saisie, et <v-icon icon="mdi-arrow-expand" /> ouvre un éditeur plus grand.
            Elle commence par <code>status != archived</code> pour masquer les enregistrements archivés ; videz-la pour voir tous les enregistrements.
          </dd>
          <dt>Gravité</dt>
          <dd>
            Les compteurs Haute, Moyenne, Basse et Info. Cliquez sur l’un d’eux pour l’ajouter à la recherche, par exemple <code>severity == high</code>.
          </dd>
          <dt>Enregistrements / Par règle</dt>
          <dd>
            Enregistrements liste chaque enregistrement. Par règle les regroupe par règle avec leur nombre et le compteur total ;
            cliquez sur une règle pour voir ses enregistrements, ou sur un en-tête de colonne pour trier par celle-ci.
          </dd>
          <dt>Détails</dt>
          <dd>
            Dépliez un enregistrement pour voir sa règle, la définition de la règle, son jeu de règles, sa catégorie, ses références, ses vulnérabilités, ses techniques MITRE ATT&amp;CK,
            sa portée, son identifiant, son Community ID, ses preuves et son historique de triage.
            « Voir les sessions » ouvre la page Sessions sur les sessions où il a été levé, et le nombre à côté indique combien il y en a.
          </dd>
          <dt>Triage</dt>
          <dd>
            Sélectionnez des enregistrements et escaladez-les, marquez-les à ajuster, archivez-les ou marquez-les comme nouveaux, avec un commentaire facultatif.
            Le triage est partagé par tous et nécessite l’un des <code>detectionsTriageRoles</code> (arkimeAdmin par défaut).
          </dd>
        </dl>
        <p>
          Les chasses et les requêtes périodiques peuvent aussi générer des détections, avec la règle <code>hunt.&lt;id&gt;</code> ou <code>query.&lt;id&gt;</code>.
          Elles sont datées du moment de la session, et sont conservées lorsque la chasse ou la requête est supprimée.
        </p>
        <p>
          Les sessions avec une détection ont les champs <code>detection.id</code>, <code>detection.rule</code> et
          <code>detection.severity</code>, et le tableau de bord Détections de la page Arkime les représente en graphiques.
        </p>
        <p>
          Un point sur le menu Détections signale de nouvelles détections depuis la dernière ouverture de cette page par l'utilisateur, dans la couleur de la gravité la plus haute.
          La gravité la plus basse qui l'affiche se règle avec Point des détections dans Paramètres, Moyenne par défaut.
        </p>
      </template>

      <hr>

      <!-- FEATHERPRINT -->
      <h3 id="featherprint">
        <v-icon icon="mdi-fingerprint" />&nbsp;
        Featherprint
      </h3>
      <p>
        Featherprint réalise une prise d'empreinte passive des équipements. Il construit une fiche pour chaque IP à partir des métadonnées ARP, DHCP, DNS/mDNS, NBNS et SSDP
        qu'Arkime capture déjà : l'adresse MAC de l'équipement (et ses MAC précédentes), ses noms d'hôte, les services annoncés,
        les attributs DHCP et SSDP, les dates de première et de dernière observation, et une classification (printer, chromecast, windows_pc, etc.).
        Le viewer tient les fiches à jour pour les sous-réseaux configurés par votre administrateur, conserve un historique des changements
        et lève une <a href="help#detections">détection</a> pour les équipements nouveaux ou modifiés.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-format-list-bulleted" /> IP suivies</dt>
        <dd>
          Les équipements des sous-réseaux surveillés, avec leur IP, leur MAC, leur nom, leur classification et leur dernière observation.
          Filtrez par IP, MAC, nom, classification ou fabricant DHCP, cliquez sur un en-tête pour trier,
          et développez une ligne pour voir les détails de l'équipement et l'historique de ses changements.
          Cliquez sur une IP, une MAC ou un nom pour ouvrir son <a href="help#valueMenu">menu de valeur</a>.
          Cette liste est vide si aucun sous-réseau n'est configuré.
          Au-delà de 10 000 équipements, seuls les 10 000 observés le plus récemment sont listés, et la page le signale.
        </dd>
        <dt><v-icon icon="mdi-magnify" /> Recherche</dt>
        <dd>
          Prend à la demande l'empreinte de n'importe quelle IP à partir des sessions de la plage de temps que vous choisissez (de 15 minutes à 30 jours).
          Les IP sont réattribuées : elle lit donc d'abord les sessions les plus récentes et s'arrête là où l'IP appartenait pour la dernière fois à la MAC d'un autre appareil ; cet appareil est affiché comme Appareil précédent.
          Une MAC qui a répondu pour l'IP en même temps que l'actuelle, comme lors d'un ARP spoofing, est affichée comme Appareil en conflit et ne l'arrête pas ; les MAC ARP et DHCP ne sont comparées qu'à celles de leur type, car un pont ou un proxy ARP peut montrer un appareil avec deux.
          Une recherche n'est pas enregistrée et ne déclenche pas d'alertes.
          Le <a href="help#valueMenu">menu de valeur</a> de chaque IP comporte un élément « Featherprint Lookup » qui ouvre cet onglet.
        </dd>
        <dt><v-icon icon="mdi-shield-alert-outline" /> Détections</dt>
        <dd>
          Ouvre la page Détections sur les détections ouvertes de Featherprint.
          Un équipement nouveau ou modifié, par exemple une nouvelle IP ou MAC, ou un changement de MAC, de nom ou de service, lève une détection
          sur la session la plus récente qui montre le changement, avec une règle pour chaque type de changement, comme <code>featherprint.changeMac</code>.
          Faites-en le triage là-bas comme pour toute autre détection ; la pastille Source « Featherprint » les trouve toutes.
        </dd>
      </dl>
      <p>
        « Actualiser toutes les » recharge la page à intervalle régulier, et survoler <v-icon icon="mdi-progress-clock" /> indique où en est
        l'analyse en arrière-plan. IP suivies nécessite une base de données mise à niveau en version 89, et ses détections la version 92 ; Recherche fonctionne sans l'une ni l'autre.
        Voir l'<a href="help#featherprintadmin">administration de Featherprint</a> pour savoir comment il se configure.
      </p>

      <hr>

      <!-- FILES -->
      <h3 id="files">
        <v-icon icon="mdi-file-multiple-outline" />&nbsp;
        Fichiers
      </h3>
      <p>
        La page Fichiers affiche sous forme de tableau les fichiers PCAP qui ont été écrits.
        Par défaut, elle affiche le numéro du fichier, le nœud, le nom, l'état de verrouillage du fichier, la première date et la taille du fichier.
        Utilisez le menu des colonnes pour ajouter d'autres colonnes, comme la dernière date, les paquets, les sessions, l'encodage et la compression.
        Recherchez les fichiers par nom.
      </p>

      <hr>

      <!-- STATS -->
      <h3 id="stats">
        <v-icon icon="mdi-chart-line" />&nbsp;
        Statistiques
      </h3>
      <p>
        Plusieurs onglets, énumérés ci-dessous, présentent des statistiques sur vos nœuds de capture et votre base de données.
        Les onglets de base de données dépendent de la base de données utilisée par votre cluster.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-chart-areaspline" />&nbsp;
          Graphiques de capture
        </h6>
        <p>
          L'onglet Graphiques de capture affiche des graphiques en temps réel représentant l'activité du nœud de capture.
          Les valeurs les plus élevées sont superposées dans des couleurs de plus en plus sombres.
          Survolez le graphique pour voir ce que chaque nœud de capture capture à un instant donné.
        </p>
        <p>
          <strong>Astuce :</strong>
          Ces graphiques font 1440 pixels de large (4 heures de données à intervalles de 10 secondes).
          Élargissez la fenêtre de votre navigateur à au moins 1500 pixels pour un affichage optimal, sinon une barre de défilement horizontale apparaîtra (beurk).
        </p>
        <p>
          « Redémarrages de capture » trace une ligne en pointillés sur les graphiques à chaque démarrage du nœud de capture ; survolez-la pour voir l'heure.
          L'option existe aussi dans l'onglet Statistiques de capture, pour les graphiques affichés à l'ouverture d'une ligne du tableau.
        </p>
        <h6>
          <v-icon icon="mdi-speedometer" />&nbsp;
          Statistiques de capture
        </h6>
        <p>
          L'onglet Statistiques de capture affiche des informations sur chaque nœud de capture,
          soit sous forme de tableau de bord de fiches de nœud ( <v-icon icon="mdi-view-dashboard-outline" /> ), soit sous forme de tableau ( <v-icon icon="mdi-table" /> ).
          Dans le tableau, utilisez la liste déroulante de configuration des colonnes pour choisir les colonnes affichées.
        </p>
        <dl class="dl-horizontal">
          <dt>Nœud</dt>
          <dd>Le nom du nœud de capture</dd>
          <dt>Heure</dt>
          <dd>L'heure indiquée par le nœud de capture</dd>
          <dt>Sessions</dt>
          <dd>Le nombre de sessions actuellement suivies en mémoire</dd>
          <dt>Espace libre</dt>
          <dd>Espace libre sur l'ensemble des disques configurés</dd>
          <dt>CPU</dt>
          <dd>Pourcentage de CPU utilisé par Arkime</dd>
          <dt>Mémoire</dt>
          <dd>Quantité de mémoire utilisée par Arkime</dd>
          <dt>Q Paquets</dt>
          <dd>Nombre de paquets en attente de traitement</dd>
          <dt>Q Disque</dt>
          <dd>Nombre de blocs de données en attente d'écriture sur disque</dd>
          <dt>Q ES</dt>
          <dd>Nombre de requêtes de base de données en attente d'envoi</dd>
          <dt>Paquets/s</dt>
          <dd>Le nombre de paquets reçus non corrompus que nous essayons d'ajouter à une packetQ, par seconde</dd>
          <dt>Octets/s</dt>
          <dd>La taille de tous les paquets reçus non corrompus que nous essayons d'ajouter à une packetQ, par seconde</dd>
          <dt>Sessions/s</dt>
          <dd>Nombre de sessions envoyées à la base de données par seconde</dd>
          <dt>Paquets perdus/s</dt>
          <dd>Nombre de paquets perdus signalés par le système d'exploitation ou la carte réseau (Arkime ne les voit jamais), par seconde</dd>
          <dt>Bits/sec</dt>
          <dd>Identique à Octets/s, mais en bits par seconde</dd>
          <dt>Octets écrits/s</dt>
          <dd>La taille de tous les paquets qu'Arkime va écrire sur disque, par seconde</dd>
          <dt>Octets non écrits/s</dt>
          <dd>La taille de tous les paquets qu'Arkime ne va pas écrire sur disque, mais que nous avons traités, par seconde</dd>
          <dt>Sessions TCP/UDP/ICMP/SCTP/ESP actives</dt>
          <dd>Nombre de sessions de chaque protocole actuellement suivies par Arkime</dd>
          <dt>Espace utilisé</dt>
          <dd>Espace utilisé sur l'ensemble des disques configurés</dd>
          <dt>Réponse santé ES MS</dt>
          <dd>La durée du contrôle de santé de la base de données</dd>
          <dt>Q Fermeture</dt>
          <dd>Nombre de sessions TCP qui ont reçu un FIN et dont Arkime attend de voir si elles se sont réellement fermées</dd>
          <dt>Q Sauvegarde</dt>
          <dd>Nombre de sessions prêtes à être écrites mais qui attendent la fin d'une requête asynchrone (wise, plugins)</dd>
          <dt>Fragments actifs</dt>
          <dd>Nombre de paquets qui attendent l'arrivée des fragments IP restants</dd>
          <dt>Fragments perdus/sec</dt>
          <dd>Nombre de paquets abandonnés en raison d'une surcharge de fragments ou de délais dépassés</dd>
          <dt>Total perdus/sec</dt>
          <dd>Somme des métriques de pertes en entrée et de surcharge</dd>
          <dt>Octets session ES/sec</dt>
          <dd>La taille des documents de session envoyés à la base de données par seconde</dd>
          <dt>Surcharge perdus/s</dt>
          <dd>Nombre de paquets abandonnés parce qu'aucune file de paquets n'était libre pour les traiter</dd>
          <dt>Dup perdus/s</dt>
          <dd>Nombre de paquets en double abandonnés par seconde</dd>
          <dt>ES perdus/s</dt>
          <dd>Nombre de requêtes de base de données abandonnées en raison d'un débordement de file, par seconde</dd>
          <dt>Taille session ES/sec</dt>
          <dd>La taille moyenne des documents de session envoyés à la base de données</dd>
          <dt>Rétention</dt>
          <dd>Jusqu'où remonte le plus ancien PCAP du nœud</dd>
          <dt>Heure de début / Temps d'exécution</dt>
          <dd>Le moment où le processus de capture a démarré, et depuis combien de temps il s'exécute</dd>
          <dt>Version Arkime</dt>
          <dd>La version d'Arkime qu'exécute le nœud de capture</dd>
        </dl>
        <p>
          <em>
            <strong>Astuce :</strong>
            Cliquez sur le bouton <v-icon icon="mdi-plus" /> pour afficher des graphiques sur les informations du tableau.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-server" />&nbsp;
          Nœuds ES
        </h6>
        <p>
          L'onglet Nœuds ES affiche des informations sur chaque nœud OpenSearch/Elasticsearch, sous forme de tableau de bord ou de tableau.
          Dans le tableau, utilisez la liste déroulante de configuration des colonnes pour choisir les colonnes affichées.
          Un <code>dbAdmin</code> peut exclure un nœud ou son IP de l'allocation des shards, ou l'y inclure, avec le menu de la ligne.
        </p>
        <dl class="dl-horizontal">
          <dt>Nom</dt>
          <dd>Le nom du nœud ES</dd>
          <dt>Documents</dt>
          <dd>Le nombre total de documents que ce nœud a ingérés</dd>
          <dt>Disque utilisé</dt>
          <dd>L'espace disque utilisé par le stockage OpenSearch/Elasticsearch</dd>
          <dt>Disque libre</dt>
          <dd>L'espace disque libre pour le stockage OpenSearch/Elasticsearch</dd>
          <dt>Taille Heap</dt>
          <dd>Heap JVM utilisé, en octets</dd>
          <dt>Charge du système</dt>
          <dd>Charge moyenne du système actuellement calculée</dd>
          <dt>CPU</dt>
          <dd>Utilisation du CPU en pourcentage</dd>
          <dt>Lectures/s</dt>
          <dd>Le nombre d'octets lus par seconde sur l'ensemble des périphériques utilisés par OpenSearch/Elasticsearch</dd>
          <dt>Écritures/s</dt>
          <dd>Le nombre d'octets écrits par seconde sur l'ensemble des périphériques utilisés par OpenSearch/Elasticsearch</dd>
          <dt>Recherches/s</dt>
          <dd>Opérations de la phase de requête en cours, par seconde</dd>
          <dt>Défilements/s</dt>
          <dd>Opérations de défilement (scroll) par seconde</dd>
          <dt>IP</dt>
          <dd>IP du nœud</dd>
          <dt>IP Exclue</dt>
          <dd>Indique si le nœud est actuellement exclu par IP</dd>
          <dt>Nœud Exclu</dt>
          <dd>Indique si le nœud est actuellement exclu par nom de nœud</dd>
          <dt>Taille Non-Heap</dt>
          <dd>Mémoire utilisée en dehors du heap</dd>
          <dt>Temps de Recherche</dt>
          <dd>Temps passé à rechercher</dd>
          <dt>Tâches d'écriture</dt>
          <dd>Tâches d'écriture terminées et rejetées, et limite de la file d'écriture</dd>
          <dt>Chaud/Tiède et Zone</dt>
          <dd>Les attributs hot/warm et zone du nœud</dd>
          <dt>Shards et Segments</dt>
          <dd>Nombre de shards et de segments sur le nœud</dd>
          <dt>Temps de fonctionnement et Version</dt>
          <dd>Depuis combien de temps le nœud s'exécute, et sa version</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-database" />&nbsp;
          Index ES
        </h6>
        <p>
          L'onglet Index ES affiche un tableau d'informations sur chaque index OpenSearch/Elasticsearch.
          Utilisez la liste déroulante de configuration des colonnes pour choisir les champs affichés.
          Un <code>dbAdmin</code> peut supprimer (avec les privilèges de suppression de données), optimiser, fermer ou ouvrir, et réduire un index avec le menu de la ligne.
        </p>
        <dl class="dl-horizontal">
          <dt>Nom</dt>
          <dd>Le nom de l'index</dd>
          <dt>Documents</dt>
          <dd>Le nombre de documents dans l'index</dd>
          <dt>Taille sur disque</dt>
          <dd>La taille du stockage OpenSearch/Elasticsearch pour cet index</dd>
          <dt>Shards</dt>
          <dd>Nombre de shards créés pour cet index</dd>
          <dt>Segments</dt>
          <dd>Nombre de segments de cet index</dd>
          <dt>Réplicas</dt>
          <dd>Nombre de réplicas du shard primaire dans cet index</dd>
          <dt>Mémoire</dt>
          <dd>La quantité de mémoire utilisée pour cet index</dd>
          <dt>Santé</dt>
          <dd>La santé de l'index (vert, jaune ou rouge)</dd>
          <dt>Statut</dt>
          <dd>Indique si un index est ouvert ou fermé</dd>
          <dt>Date de création</dt>
          <dd>La date de création de l'index</dd>
          <dt>Opérations en phase de requête</dt>
          <dd>Recherches en cours d'exécution sur les shards primaires de l'index</dd>
          <dt>UUID</dt>
          <dd>L'UUID interne de l'index</dd>
          <dt>Chaud/Tiède</dt>
          <dd>Indique si l'index se trouve sur des nœuds hot ou warm</dd>
          <dt>Shards/Nœud</dt>
          <dd>Le nombre maximal de shards de l'index autorisés sur un même nœud</dd>
          <dt>Version ES</dt>
          <dd>La version avec laquelle l'index a été créé</dd>
          <dt>Disque par document</dt>
          <dd>L'espace disque moyen utilisé par document</dd>
          <dt>Codec</dt>
          <dd>Le codec de compression de l'index</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-format-list-checks" />&nbsp;
          Tâches ES
        </h6>
        <p>
          L'onglet Tâches ES affiche un tableau d'informations sur chaque tâche OpenSearch/Elasticsearch.
          Utilisez la liste déroulante de configuration des colonnes pour choisir les champs affichés.
        </p>
        <p>
          Lorsque les sessions sont stockées dans OpenSearch/Elasticsearch, l'onglet peut aussi afficher les 100 dernières ou les 25 plus lentes recherches de sessions terminées par ce viewer depuis son démarrage.
          Durée indique combien de temps le viewer a attendu, et Temps ES combien de temps la recherche a pris selon OpenSearch/Elasticsearch.
          La récupération des pages suivantes d'une grande recherche n'est listée que si elle est parmi les plus lentes ou échoue.
          Seul un <code>dbAdmin</code> voit le texte et les erreurs des recherches.
          Les recherches que le viewer exécute en arrière-plan ont comme utilisateur un nom entre parenthèses, comme <code>(hunt:userid)</code>, <code>(cron:userid)</code> pour une requête périodique ou <code>(featherprint)</code>.
        </p>
        <dl class="dl-horizontal">
          <dt>Action</dt>
          <dd>L'action que la tâche effectue</dd>
          <dt>Description</dt>
          <dd>Plus de détails sur l'action en cours</dd>
          <dt>Heure de Début</dt>
          <dd>L'heure à laquelle la tâche a été lancée (la tâche est retirée de cette liste une fois terminée)</dd>
          <dt>Temps d'Exécution</dt>
          <dd>Le temps que la tâche a pris jusqu'ici</dd>
          <dt>Enfants</dt>
          <dd>Le nombre de tâches enfants associées à cette tâche</dd>
          <dt>Utilisateur</dt>
          <dd>L'utilisateur Arkime qui a lancé la tâche</dd>
          <dt>Annulable</dt>
          <dd>Indique si la tâche peut être arrêtée</dd>
          <dt>ID</dt>
          <dd>L'identifiant de la tâche</dd>
          <dt>Type</dt>
          <dd>Le type de tâche</dd>
        </dl>
        <p>
          <em>
            <strong>Astuce :</strong>
            Un <code>dbAdmin</code> peut annuler une tâche en cliquant sur le bouton
            <v-icon icon="mdi-delete" />, ou toutes les tâches annulables avec « Annuler Toutes les Tâches ».
            C'est utile lorsque vous lancez une requête qui prend plus de temps que prévu.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-sitemap" />&nbsp;
          Shards ES
        </h6>
        <p>
          L'onglet Shards ES affiche une matrice des index et des nœuds ES.
          Chaque cellule indique le nombre de shards que cet index possède sur ce nœud.
          <span class="arkime-badge arkime-badge--grey">Gris</span> signifie qu'il s'agit d'un shard secondaire et
          l'<span
            class="arkime-badge"
            :style="{backgroundColor: 'rgb(var(--v-theme-primary))', color: 'rgb(var(--v-theme-button-fg))'}">autre couleur</span> qu'il s'agit d'un shard primaire.
          Survolez une cellule pour obtenir plus d'informations.
          Un <code>dbAdmin</code> peut obtenir l'explication de la non-allocation d'un shard, ou supprimer les shards non assignés.
        </p>
        <h6>
          <v-icon icon="mdi-lifebuoy" />&nbsp;
          Récupération ES
        </h6>
        <p>
          L'onglet Récupération ES affiche un tableau d'informations sur chaque récupération d'index
          OpenSearch/Elasticsearch.  Par défaut, il n'affiche que les informations sur les index encore en attente de récupération.
          C'est une vue simple de l'API OpenSearch/Elasticsearch <code>/_cat/recovery</code>.
        </p>
        <dl class="dl-horizontal">
          <dt>Index</dt>
          <dd>Le nom de l'index</dd>
          <dt>Shard</dt>
          <dd>Le numéro du shard</dd>
          <dt>Temps</dt>
          <dd>Le temps de récupération</dd>
          <dt>Type</dt>
          <dd>Le type de récupération</dd>
          <dt>Étape</dt>
          <dd>L'étape de la récupération</dd>
          <dt>Hôte Source</dt>
          <dd>L'hôte source</dd>
          <dt>Nœud Source</dt>
          <dd>Le nom du nœud source</dd>
          <dt>Hôte Cible</dt>
          <dd>L'hôte cible</dd>
          <dt>Nœud Cible</dt>
          <dd>Le nom du nœud cible</dd>
          <dt>Fichiers</dt>
          <dd>Le nombre de fichiers à récupérer</dd>
          <dt>Fichiers Récupérés</dt>
          <dd>Les fichiers récupérés</dd>
          <dt>Fichiers %</dt>
          <dd>Le pourcentage de fichiers récupérés</dd>
          <dt>Fichiers Total</dt>
          <dd>Le nombre total de fichiers</dd>
          <dt>Octets</dt>
          <dd>Le nombre d'octets à récupérer</dd>
          <dt>Octets Récupérés</dt>
          <dd>Les octets récupérés</dd>
          <dt>Octets %</dt>
          <dd>Le pourcentage d'octets récupérés</dd>
          <dt>Octets Total</dt>
          <dd>Le nombre total d'octets</dd>
          <dt>Ops Translog</dt>
          <dd>Le nombre d'opérations du translog à récupérer</dd>
          <dt>Ops Translog Récupérés</dt>
          <dd>Les opérations du translog récupérées</dd>
          <dt>Ops Translog %</dt>
          <dd>Le pourcentage d'opérations du translog récupérées</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-database" />&nbsp;
          Arkstore, ClickHouse, PostgreSQL et SQLite
        </h6>
        <p>
          Lorsque les sessions sont stockées dans arkstore, l'onglet Statistiques AS affiche sa taille sur le disque, la mémoire et les recherches du viewer, ainsi que
          le remplissage de chaque cache et la fréquence à laquelle il contient la réponse. Chaque viewer a sa propre mémoire, ses recherches et ses caches.
          L'onglet Index AS affiche les sessions, la taille et la plage de temps de chaque index, et l'onglet Requêtes AS les recherches en cours et en attente.
          Un <code>dbAdmin</code> peut arrêter une recherche et supprimer (avec les privilèges de suppression de données) un index.
        </p>
        <p>
          Lorsque les sessions sont stockées dans ClickHouse, les onglets Requêtes CH et Partitions CH affichent les requêtes en cours ainsi que
          la taille, le nombre de lignes et la mémoire de chaque partition. Lorsque la base de données du cluster ou des utilisateurs est PostgreSQL, les onglets Requêtes PG et Tables PG
          affichent les mêmes informations pour ses requêtes et ses tables.
          Un <code>dbAdmin</code> peut arrêter une requête, optimiser ou supprimer (avec les privilèges de suppression de données) une partition, et lancer un vacuum sur une table.
        </p>
        <p>
          Les onglets Requêtes AS et Requêtes CH peuvent afficher les requêtes en cours, ou les 100 dernières ou les 25 plus lentes terminées par ce viewer depuis son démarrage.
          Seul un <code>dbAdmin</code> voit le texte et les erreurs des requêtes.
          Les recherches que le viewer exécute en arrière-plan ont comme utilisateur un nom entre parenthèses, comme <code>(hunt:userid)</code>, <code>(cron:userid)</code> pour une requête périodique ou <code>(featherprint)</code>.
        </p>
        <p>
          Lorsque la base de données du cluster ou des utilisateurs est SQLite, l'onglet SQLite affiche la taille de chaque fichier, l'espace restant sur son disque ainsi que
          le nombre de lignes et la taille de chaque table. Les tables sont comptées au plus une fois par minute, moins souvent pour une grande base de données.
        </p>
      </div>

      <hr>

      <!-- HISTORY -->
      <h3 id="history">
        <v-icon icon="mdi-history" />&nbsp;
        Historique
      </h3>
      <p>
        La page Historique permet de consulter les actions et les requêtes effectuées dans Arkime.
        Elle sert à la fois d'historique pour un utilisateur et d'outil d'audit
        pour un administrateur. Un utilisateur non administrateur ne peut voir que ses propres actions. Un
        administrateur peut voir les actions de tous les utilisateurs.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-magnify" /> Rechercher</dt>
        <dd>
          Un texte simple, sans <code>==</code>, <code>!=</code>, <code>&lt;</code> ni <code>&gt;</code>,
          trouve les éléments de l'historique dont l'expression, l'utilisateur, l'API ou la vue le contient.
          Tout le reste est une expression sur les champs de l'historique, par exemple
          <code>api == /api/sessions &amp;&amp; query.time &gt; 1000</code> ou <code>records.filtered == 0</code>.
          Les champs sont <code>user</code>, <code>api</code>, <code>method</code>, <code>page</code>,
          <code>expression</code>, <code>view</code>, <code>view.expression</code>, <code>query</code>,
          <code>range</code> (secondes), <code>query.time</code> (millisecondes), <code>records.returned</code>,
          <code>records.filtered</code> et <code>records.total</code> ; les administrateurs peuvent aussi rechercher dans <code>forced.expression</code>.
          Combinez-les avec <code>&amp;&amp;</code>, <code>||</code>, <code>!</code> et des parenthèses, et comparez avec
          les caractères génériques <code>*</code> et <code>?</code>, des listes comme <code>[GET,POST]</code>, <code>/regex/</code> et <code>EXISTS!</code> ;
          sur les champs d'expression, de vue et de requête, <code>*text*</code> ignore la casse.
          Les champs et les valeurs se complètent automatiquement pendant la saisie, et <v-icon icon="mdi-arrow-expand" /> ouvre un éditeur plus grand.
        </dd>
        <dt><v-icon icon="mdi-clock-outline" /> Plage de temps</dt>
        <dd>Filtrez l'historique selon une plage de temps avec les contrôles de temps situés sous la barre de recherche.</dd>
        <dt><v-icon icon="mdi-account-circle" /> Tout / Mon</dt>
        <dd>Les administrateurs peuvent basculer entre l'historique de tout le monde et le leur uniquement. Une recherche avec <code>user ==</code> ou <code>user !=</code> choisit elle-même les utilisateurs, le bouton est donc désactivé pendant ce temps.</dd>
        <dt><v-icon icon="mdi-sort" /> Trier</dt>
        <dd>Triez l'historique en cliquant sur n'importe quel en-tête de colonne.</dd>
        <dt><v-icon icon="mdi-plus" /> Développer</dt>
        <dd>Affiche plus d'informations sur un élément de l'historique.</dd>
        <dt><v-icon icon="mdi-folder-open" /> Ouvrir</dt>
        <dd>
          « Se rend » à l'élément de l'historique, en ouvrant la page d'où l'action ou la requête a été émise.
          Cette option n'est disponible que pour les principales requêtes GET émises depuis une page de l'application.
        </dd>
        <dt><v-icon icon="mdi-trash-can-outline" /> Supprimer</dt>
        <dd>Les administrateurs disposant des privilèges de suppression de données peuvent supprimer des éléments de l'historique.</dd>
      </dl>

      <hr>

      <!-- UPLOAD -->
      <h3 id="upload">
        <v-icon icon="mdi-tray-arrow-up" />&nbsp;
        Télécharger
      </h3>
      <p>
        La page Télécharger envoie un fichier PCAP à Arkime pour qu'il le traite, avec des tags facultatifs, séparés par des virgules, ajoutés à ses sessions.
        Elle n'apparaît que si votre administrateur a configuré une <code>uploadCommand</code> et que vous avez l'un des
        <code>uploadRoles</code> (arkimeUser par défaut).
      </p>

      <hr>

      <!-- SETTINGS -->
      <h3 id="settings">
        <v-icon icon="mdi-cog" />&nbsp;
        Paramètres
      </h3>
      <p>
        La page Paramètres permet de gérer les paramètres généraux propres à chaque utilisateur et se divise en plusieurs onglets.
        Un administrateur peut modifier les paramètres de n'importe quel utilisateur.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-cog" />&nbsp;
          Général
        </h6>
        <div>
          Ici, un utilisateur peut :
          <ul>
            <li>Gérer son format de fuseau horaire (local, local avec fuseau horaire ou UTC) et l'affichage des millisecondes</li>
            <li>Définir sa page de démarrage (Arkime, Sessions ou Détections)</li>
            <li>Définir la gravité la plus basse qui affiche un point sur le menu Détections (Haute, Moyenne, Basse, Info ou Désactivé)</li>
            <li>Définir l'onglet du détail de session qui s'ouvre en premier (Détails, Paquets, Shark ou le dernier utilisé)</li>
            <li>Définir son format par défaut pour les paquets du détail de session</li>
            <li>Définir le nombre de paquets renvoyés par défaut</li>
            <li>Définir si les informations de paquet (horodatages) sont affichées ou masquées par défaut</li>
            <li>Choisir si une requête est émise au chargement de la page Sessions</li>
            <li>Définir le tri par défaut du tableau des sessions</li>
            <li>Définir son champ Graphique SPI par défaut</li>
            <li>Définir ses champs source et destination par défaut pour les connexions, utilisés par les graphiques de connexions de Graphique SPI</li>
            <li>Choisir jusqu'à 4 Filtres de données de chronologie, les métriques proposées par les graphiques chronologiques et Graphique SPI</li>
            <li>Masquer des tags dans les sessions</li>
          </ul>
        </div>
        <h6>
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Tableaux de bord Arkime
        </h6>
        <p>
          Ici, un utilisateur peut renommer, partager, définir par défaut et supprimer les
          <a href="help#arkime">tableaux de bord</a> qu'il a créés ou qui ont été partagés avec lui, et en réordonner les widgets.
          Les widgets eux-mêmes se modifient sur la page Arkime.
        </p>
        <h6>
          <v-icon icon="mdi-view-column" />&nbsp;
          Dispositions des colonnes, des champs d'info et de la vue SPI
        </h6>
        <p>
          Ici, un utilisateur peut modifier, partager et supprimer ses dispositions de colonnes du tableau des sessions, ses dispositions de champs de la colonne Info
          et ses dispositions de champs de la Vue SPI enregistrées, y compris l'ordre des champs (et le tri, pour les dispositions de colonnes).
        </p>
        <h6>
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Graphiques SPI
        </h6>
        <p>
          Ici, un utilisateur peut ouvrir, modifier, partager et supprimer les <a href="help#savedGraphs">graphiques enregistrés sur la page Graphique SPI</a>.
        </p>
        <h6>
          <v-icon icon="mdi-brush" />&nbsp;
          Thèmes
        </h6>
        <p>
          Ici, un utilisateur peut choisir parmi plusieurs thèmes d'interface utilisateur prédéfinis, ainsi qu'un logo.
          Le thème est enregistré dans votre compte et s'applique à toutes les applications Arkime.
          S'il se sent d'humeur aventureuse, et peut-être un peu téméraire, il peut créer son propre thème personnalisé et le partager.
          <br>
          <em>
            <strong>Note :</strong>
            Soyez prudent avec cette fonctionnalité, il est facile de rendre l'interface complètement inutilisable.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-lock" />&nbsp;
          Mot de passe
        </h6>
        <p>
          Ici, un utilisateur peut modifier son mot de passe.
        </p>
        <h6>
          <v-icon icon="mdi-two-factor-authentication" />&nbsp;
          Authentification à deux facteurs
        </h6>
        <p>
          Ici, un administrateur peut activer l'authentification à deux facteurs pour son compte en scannant un code QR
          avec une application d'authentification, ou la désactiver à l'aide d'un code.
        </p>
        <h6>
          <v-icon icon="mdi-eye" />&nbsp;
          Vues
        </h6>
        <p>
          Ici, un utilisateur peut gérer ses vues enregistrées : les mettre à jour, les supprimer, les copier, les partager ou les transférer à un autre utilisateur.
          Il peut aussi créer une nouvelle vue dans cette section.
          Voir la section <a
            href="help#views"
            class="no-decoration">Vues</a> pour plus d'informations.
        </p>
        <h6>
          <v-icon icon="mdi-format-list-bulleted" />&nbsp;
          Raccourcis
        </h6>
        <p>
          Ici, un utilisateur peut créer, mettre à jour et supprimer des raccourcis.
          Les raccourcis sont des listes d'IP, de chaînes ou de nombres utilisables dans les requêtes de recherche.
          Par exemple, créez une liste d'IP et utilisez-la dans une expression
          de requête <code>ip.src == $MY_IPS</code>. Les utilisateurs peuvent partager
          des raccourcis avec des utilisateurs précis en indiquant le userId de chacun.
          Ils peuvent aussi les partager avec plusieurs utilisateurs en les partageant avec
          des rôles. Par exemple, un partage avec le rôle « arkimeUser » partage
          le raccourci avec tout utilisateur ayant accès à Arkime.
          <br>
          <strong>Astuce :</strong> Utilisez <code>$</code> pour l'autocomplétion des raccourcis
          dans les expressions de recherche.
          <br>
          <strong>Note :</strong> Si vos clusters sont configurés avec usersElasticsearch
          et cronQueries, les raccourcis sont synchronisés entre les clusters et sont
          utilisables sur tous les clusters qui ont accès au usersElasticsearch.
          <a
            href="https://arkime.com/settings#userselasticsearch"
            class="no-decoration">
            Voir les paramètres pour plus d'informations.
          </a>
          La synchronisation des raccourcis vers tous les clusters peut prendre jusqu'à une minute.
        </p>
        <h6>
          <v-icon icon="mdi-bell" />&nbsp;
          Notificateurs
        </h6>
        <p>
          Ici, un utilisateur <strong>administrateur</strong> peut créer, mettre à jour, tester, partager et supprimer des notificateurs.
          Les notificateurs disponibles sont Slack, Microsoft Teams, E-mail, Twilio, Pushover, Syslog et SNMP.
          Les notificateurs servent à alerter les utilisateurs lorsque des requêtes périodiques ont trouvé des sessions correspondantes ou que des chasses ont des correspondances.
          Les notificateurs alertent toutes les <strong>10</strong> minutes s'il y a de <strong>nouvelles</strong> correspondances.
        </p>
      </div>

      <hr>

      <!-- ADMIN -->
      <h3 id="admin">
        <v-icon icon="mdi-shield-crown-outline" />&nbsp;
        Administration
      </h3>
      <p>
        La section Administration du menu Système, dans la barre de navigation, regroupe les pages d'administration.
        Chaque page n'est listée que pour les utilisateurs qui peuvent l'utiliser, et la section est masquée si vous ne pouvez en utiliser aucune.
      </p>
      <div>
        <h6 id="users">
          <v-icon icon="mdi-account-multiple" />&nbsp;
          Utilisateurs
        </h6>
        <p>
          La page Utilisateurs est l'endroit où un <code>usersAdmin</code> peut ajouter, modifier et supprimer les utilisateurs et les rôles de tout l'écosystème Arkime.
          Arkime possède des rôles intégrés qui contrôlent l'accès aux différents sous-systèmes.
          Vous pouvez aussi créer des rôles définis par l'utilisateur, qui servent à partager différents éléments.
          Un héritage simple est pris en charge pour les rôles : si vous créez un rôle 'team' et lui attribuez le rôle cont3xtUser,
          tout utilisateur auquel le nouveau rôle 'team' est attribué aura aussi le rôle 'cont3xtUser'.
          Un rôle défini par l'utilisateur peut désigner des Assignateurs de rôles, qui peuvent ajouter des utilisateurs à ce rôle et les en retirer sur la page Rôles.
        </p>

        <p>Rôles système :</p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>superAdmin</dt>
          <dd>Possède tous les rôles système. Ne peut être attribué que par un autre superAdmin. Les utilisateurs ayant le rôle superAdmin sont les seuls à pouvoir attribuer des rôles Admin à d'autres utilisateurs.</dd>
          <dt>usersAdmin</dt>
          <dd>Peut utiliser la page Utilisateurs pour ajouter, modifier ou supprimer des utilisateurs, à l'exception des utilisateurs superAdmin. Les utilisateurs ayant le rôle usersAdmin peuvent retirer des rôles Admin, mais pas en attribuer à d'autres utilisateurs.</dd>
          <dt>arkimeAdmin</dt>
          <dd>Peut configurer Arkime et voir les données des autres utilisateurs d'Arkime ; reçoit automatiquement le rôle arkimeUser.</dd>
          <dt>arkimeUser</dt>
          <dd>Peut utiliser l'application viewer d'Arkime</dd>
          <dt>cont3xtAdmin</dt>
          <dd>Peut configurer Cont3xt et voir les données des autres utilisateurs de Cont3xt ; reçoit automatiquement le rôle cont3xtUser.</dd>
          <dt>cont3xtUser</dt>
          <dd>Peut utiliser l'application Cont3xt</dd>
          <dt>parliamentAdmin</dt>
          <dd>Peut configurer le Parliament ; reçoit automatiquement le rôle parliamentUser.</dd>
          <dt>parliamentUser</dt>
          <dd>Peut écarter les problèmes et les notifications du Parliament. Contrairement aux autres rôles, le Parliament n'exige aucun rôle pour être utilisé comme tableau de bord</dd>
          <dt>wiseAdmin</dt>
          <dd>Peut configurer WISE ; reçoit automatiquement le rôle wiseUser.</dd>
          <dt>wiseUser</dt>
          <dd>Peut utiliser l'interface de WISE pour effectuer des requêtes et voir les statistiques</dd>
          <dt>dbAdmin</dt>
          <dd>Peut utiliser la page d'administration Base de données et les actions sur les index, les shards et les tâches ES. À associer à arkimeUser, que le viewer exige pour laisser entrer qui que ce soit.</dd>
          <dt>mcpUser</dt>
          <dd>Peut utiliser le point d'accès MCP (Model Context Protocol), en plus du rôle utilisateur propre à l'application.</dd>
        </dl>

        <p>
          À chaque ajout d'utilisateur, vous devrez attribuer les autorisations par défaut et parfois les modifier.
          Sur un rôle, chaque autorisation peut être héritée, activée ou désactivée.
        </p>

        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Activé</dt>
          <dd>Indique si cet utilisateur ou ce rôle peut réellement être utilisé</dd>
          <dt>Interface Web</dt>
          <dd>Indique si cet utilisateur peut utiliser l'interface web, ou seulement les appels d'API</dd>
          <dt>En-tête d'authentification Web</dt>
          <dd>Indique si cet utilisateur peut être authentifié par le paramètre d'en-tête d'authentification web, ou seulement par digest</dd>
          <dt>Désactiver la recherche d'e-mails Arkime</dt>
          <dd>Indique si l'utilisateur peut utiliser les critères de recherche email.* ; il verra toujours les champs e-mail en ouvrant une session, mais ne pourra pas les rechercher.</dd>
          <dt>Désactiver la suppression de données Arkime</dt>
          <dd>Indique si l'utilisateur peut supprimer des données, comme des tags</dd>
          <dt>Désactiver la chasse Arkime</dt>
          <dd>Indique si l'utilisateur peut créer de nouvelles chasses Arkime</dd>
          <dt>Masquer la page de statistiques Arkime</dt>
          <dd>Indique si l'utilisateur peut voir les onglets de statistiques d'Arkime</dd>
          <dt>Masquer la page de fichiers Arkime</dt>
          <dd>Indique si l'utilisateur peut voir la page Fichiers d'Arkime</dd>
          <dt>Masquer les détections Arkime</dt>
          <dd>Indique si l'utilisateur peut voir la page Détections. Les détections ne sont pas filtrées par l'expression forcée</dd>
          <dt>Masquer Featherprint</dt>
          <dd>Indique si l'utilisateur peut voir la page Featherprint. Les appareils et alertes Featherprint ne sont pas filtrés par l'expression forcée</dd>
          <dt>Masquer PCAP Arkime</dt>
          <dd>Indique si l'utilisateur voit la section PCAP lorsqu'il ouvre une session</dd>
          <dt>Désactiver le téléchargement de PCAP Arkime</dt>
          <dd>Indique si l'utilisateur peut télécharger des fichiers PCAP</dd>
          <dt>Expression forcée</dt>
          <dd>Une expression de recherche Arkime ajoutée silencieusement à toutes les requêtes. Utile pour limiter les sessions accessibles (par ex. à certains nœuds ou à certaines IP).</dd>
          <dt>Limite de temps de requête</dt>
          <dd>Limite la fenêtre de temps maximale d'une requête</dd>
        </dl>
        <p>
          Un <code>usersAdmin</code> peut aussi consulter l'historique d'un utilisateur, télécharger la liste des utilisateurs en CSV et (avec <code>arkimeAdmin</code>)
          modifier les paramètres d'un utilisateur.
          Recherchez <code>!role</code> pour trouver les utilisateurs sans rôle.
        </p>

        <h6 id="roles">
          <v-icon icon="mdi-account-key" />&nbsp;
          Rôles
        </h6>
        <p>
          La page Rôles liste les rôles définis par l'utilisateur dont vous êtes Assignateur de rôles,
          et vous permet d'y ajouter des utilisateurs et de les en retirer.
        </p>

        <h6 id="banner">
          <v-icon icon="mdi-bullhorn" />&nbsp;
          Bannière
        </h6>
        <p>
          Un <code>arkimeAdmin</code> peut afficher une bannière en haut du viewer : un message d'information, d'avertissement ou critique,
          avec en option un effet de défilement, de clignotement ou d'arc-en-ciel, et une heure facultative à partir de laquelle elle n'est plus affichée.
          « Synchroniser avec toutes les applications » ( <v-icon icon="mdi-sync" /> ) copie la bannière vers Cont3xt, le Parliament et WISE.
          Les utilisateurs peuvent fermer la bannière, et elle réapparaît lorsqu'elle est modifiée.
        </p>

        <h6 id="esadmin">
          <v-icon icon="mdi-database-cog" />&nbsp;
          Base de données
        </h6>
        <p>
          Un <code>dbAdmin</code> peut modifier ici les paramètres du cluster OpenSearch/Elasticsearch, comme les seuils d'occupation disque (watermarks), l'allocation des shards,
          les limites de récupération et de rééquilibrage, et le nombre de shards et de réplicas des nouveaux index de sessions,
          et peut réessayer les shards en échec, vider les données sur disque (flush), vider le cache ou désinonder le cluster.
          Affiché uniquement lorsque le cluster utilise OpenSearch/Elasticsearch.
          <strong>Soyez prudent</strong>, ces paramètres modifient l'ensemble du cluster.
        </p>

        <h6 id="featherprintadmin">
          <v-icon icon="mdi-fingerprint" />&nbsp;
          Featherprint
        </h6>
        <p>
          Un <code>arkimeAdmin</code> peut voir ici les paramètres, les valeurs par défaut et les sous-réseaux surveillés de <a href="help#featherprint">Featherprint</a>,
          et cliquer sur « Analyser maintenant » pour lancer immédiatement l'analyse en arrière-plan au lieu d'attendre la suivante.
          La page est en lecture seule : les paramètres proviennent des paramètres <code>featherprint*</code> et des sections
          <code>[featherprint-defaults]</code> et <code>[featherprint-subnet]</code> du fichier de configuration,
          qui listent les sous-réseaux à surveiller et les changements qui déclenchent des alertes.
          L'analyse ne s'exécute que sur le viewer qui exécute les requêtes périodiques (<code>cronQueries</code>).
          Ses alertes sont des détections, et <code>detectionsTriageRoles</code> détermine qui peut en faire le triage.
        </p>

        <h6 id="viewconfig">
          <v-icon icon="mdi-cog-outline" />&nbsp;
          Voir la configuration
        </h6>
        <p>
          Affiche la configuration avec laquelle le viewer fonctionne réellement, y compris les surcharges <code>-o</code> de la ligne de commande et les paramètres
          provenant de l'environnement, les secrets étant masqués.
          Filtrez par clé ou par valeur, et comparez avec un autre nœud pour ne voir que les différences.
          L'accès est déterminé par <code>viewConfigMode</code> : superAdmin (par défaut), appAdmin (arkimeAdmin) ou off.
          Si vous utilisez l'authentification à deux facteurs, un code vous sera demandé.
        </p>
      </div>

      <hr>

      <!-- HOT KEYS -->
      <h3 id="hotkeys">
        <v-icon icon="mdi-keyboard-outline" />&nbsp;
        Raccourcis clavier
      </h3>
      <p>
        Maintenez <code>shift</code> enfoncée et appuyez sur une touche. Les raccourcis clavier ne fonctionnent pas pendant que vous saisissez du texte dans un champ.
        Tant que <code>shift</code> est maintenue, les icônes du hibou, de la recherche et du temps affichent leur touche.
      </p>
      <p>
        <code>'shift + Q'</code> - placer le focus sur la barre de requête (ou sur la zone de filtre des pages Featherprint, Fichiers, Historique et Statistiques)
        <br>
        <code>'shift + T'</code> - ouvrir le sélecteur de plage de temps
        <br>
        <code>'shift + A'</code> - aller à la page Arkime
        <br>
        <code>'shift + S'</code> - aller à la page Sessions
        <br>
        <code>'shift + V'</code> - aller à la page Vue SPI
        <br>
        <code>'shift + G'</code> - aller à la page Graphique SPI
        <br>
        <code>'shift + C'</code> - aller au graphique Connexions dans Graphique SPI
        <br>
        <code>'shift + U'</code> - aller à la page Chasse
        <br>
        <code>'shift + I'</code> - aller à la page Statistiques
        <br>
        <code>'shift + H'</code> - aller à cette page d'aide
        <br>
        <code>'shift + enter'</code> - lancer la recherche / actualiser
        <br>
        <code>'esc'</code> - retirer le focus de tout champ, fermer les popups et fermer la fenêtre d'aide des raccourcis clavier
        <br>
        <code>'?'</code> - affiche la fenêtre d'aide des raccourcis clavier
      </p>

      <hr>

      <!-- FIELDS -->
      <HelpFields :text="fieldsText">
        <v-icon icon="mdi-format-list-bulleted" />&nbsp;
        Champs
      </HelpFields>
    </div> <!-- End of page content -->
  </div> <!-- /help content -->
</template>

<script>
import helpPage from './helpPage.js';

export default {
  name: 'HelpFr',
  mixins: [helpPage],
  data () {
    return {
      // the side nav's text: one for every id in HelpNav.vue
      navTitles: {
        about: 'À propos',
        links: 'Liens',
        credits: 'Crédits',
        navigation: 'Navigation',
        search: 'Barre de recherche',
        searchControls: 'Contrôles',
        basic: 'Requête de base',
        timebounding: 'Plage de temps',
        stringSearch: 'Chaîne',
        ipSearch: 'IP',
        numericSearch: 'Numérique',
        dateSearch: 'Date',
        fieldExistsSearch: 'Existence de champ',
        shortcutSearch: 'Raccourcis',
        examples: 'Exemples',
        arkime: 'Arkime',
        dashboards: 'Tableaux de bord',
        widgets: 'Widgets',
        dashboardVariables: 'Contrôles de filtre',
        sessions: 'Sessions',
        views: 'Vues',
        actions: 'Actions',
        visualizations: 'Visualisations',
        sessionsTable: 'Tableau des sessions',
        sessionDetail: 'Détail de session',
        valueMenu: 'Menus de valeur',
        spiview: 'Vue SPI',
        spigraph: 'Graphique SPI',
        spigraphTypes: 'Types de graphique',
        spigraphSettings: 'Paramètres du graphique',
        savedGraphs: 'Graphiques enregistrés',
        connections: 'Graphiques de connexions',
        hunt: 'Chasse',
        detections: 'Détections',
        featherprint: 'Featherprint',
        files: 'Fichiers',
        stats: 'Statistiques',
        history: 'Historique',
        upload: 'Télécharger',
        settings: 'Paramètres',
        admin: 'Administration',
        users: 'Utilisateurs',
        roles: 'Rôles',
        banner: 'Bannière',
        esadmin: 'Base de données',
        featherprintadmin: 'Featherprint',
        viewconfig: 'Voir la configuration',
        hotkeys: 'Raccourcis clavier',
        fields: 'Champs'
      },
      // the field list's text (HelpFields.vue)
      fieldsText: {
        name: 'Nom',
        field: 'Champ',
        dbField: 'Champ de base de données',
        operators: 'Opérateurs',
        dataType: 'Type de données',
        what: 'Quoi ?',
        hideDbFields: 'Masquer les champs de base de données',
        displayDbFields: 'Afficher les champs de base de données',
        noResults: 'Aucun résultat ne correspond à votre recherche',
        // a field's data type
        types: {
          ip: 'ip',
          lotermfield: 'chaîne en minuscules',
          termfield: 'chaîne à casse mixte',
          uptermfield: 'chaîne en majuscules',
          integer: 'entier',
          seconds: 'date et heure'
        }
      },
      // the oldest tshark Arkime takes in each series, as tsharkMinText lists
      // them: keep {version} and {series}
      tsharkText: {
        min: '{version} ou ultérieure pour {series}',
        minNewest: '{version} ou ultérieure pour {series} et les séries plus récentes'
      }
    };
  }
};
</script>
