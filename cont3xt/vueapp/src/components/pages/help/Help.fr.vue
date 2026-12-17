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
          Liens
        </h3>
        <p>
          <a
            class="no-decoration"
            href="https://arkime.com"><v-icon
              icon="mdi-home"
              class="mr-1" />Accueil Arkime</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/faq"><v-icon
              icon="mdi-frequently-asked-questions"
              class="mr-1" />FAQ</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/learn"><v-icon
              icon="mdi-book-open-variant"
              class="mr-1" />Documentation</a> |
          <a
            class="no-decoration"
            href="https://github.com/arkime/arkime"><v-icon
              icon="mdi-github"
              class="mr-1" />GitHub</a> |
          <a
            class="no-decoration"
            href="https://slackinvite.arkime.com/"><v-icon
              icon="mdi-slack"
              class="mr-1" />Rejoignez-nous sur Slack</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/sponsor"><v-icon
              icon="mdi-heart-outline"
              class="mr-1" />Sponsoriser Arkime</a>
        </p>

        <hr class="w-100 my-4">

        <h3 id="search">
          <v-icon
            icon="mdi-magnify"
            class="me-2" />
          Recherche
        </h3>
        <p>
          La barre de recherche de Cont3xt vous permet de rechercher des indicateurs dans les
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">intégrations</a>
          que vous avez configurées et de surligner des motifs précis dans les résultats.
        </p>

        <h4 id="searchModes">
          Modes de recherche
        </h4>
        <p>
          Cliquez sur le bouton icône de la barre de recherche pour passer d'un mode à l'autre :
        </p>
        <ul class="mb-4">
          <li>
            <v-icon icon="mdi-magnify" /> <strong>Mode requête</strong> - Rechercher des indicateurs dans les intégrations que vous avez configurées
          </li>
          <li>
            <v-icon icon="mdi-marker" /> <strong>Mode surlignage</strong> - Définir les motifs à surligner dans les résultats des intégrations
          </li>
        </ul>

        <h4 id="queryMode">
          Mode requête
        </h4>
        <p>
          Saisissez un indicateur (adresse IP, domaine, hachage, etc.) puis appuyez sur Entrée ou cliquez sur le bouton de recherche pour interroger les
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">intégrations</a> que vous avez configurées.
          Les résultats s'affichent dans les fiches d'intégration et dans le panneau d'aperçu.
        </p>

        <h4 id="highlightMode">
          Mode surlignage
        </h4>
        <p>
          Le mode surlignage vous permet de marquer visuellement des mots-clés ou des motifs précis dans vos résultats de recherche.
          Les surlignages apparaissent sur un <strong style="background-color: #ff1493; color: white; padding: 2px 4px;">fond rose</strong>
          et se mettent à jour automatiquement au fil de la saisie.
        </p>

        <h5>Types de motifs</h5>
        <p><strong>Mots-clés simples :</strong></p>
        <ul class="mb-4">
          <li>Saisissez des mots-clés séparés par des virgules : <code>malware,trojan,suspicious</code></li>
          <li>Les correspondances ne tiennent pas compte de la casse</li>
          <li>Les caractères spéciaux des regex sont automatiquement échappés</li>
        </ul>

        <p><strong>Motifs regex :</strong></p>
        <ul class="mb-4">
          <li>Utilisez le format <code>/pattern/flags</code> : <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li>Autre syntaxe possible : <code>regex:/pattern/flags</code></li>
          <li>
            Drapeaux courants :
            <ul>
              <li><code>g</code> - global (trouve toutes les correspondances)</li>
              <li><code>i</code> - insensible à la casse</li>
              <li><code>m</code> - multiligne</li>
              <li><code>s</code> - dotAll (. correspond aussi aux sauts de ligne)</li>
            </ul>
          </li>
          <li><strong>Note :</strong> Les virgules ne peuvent pas être utilisées dans les motifs regex, car elles servent à séparer plusieurs motifs</li>
        </ul>

        <h5>Exemples</h5>
        <ul class="mb-4">
          <li><strong>Surligner les adresses IP :</strong> <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li><strong>Surligner les erreurs :</strong> <code>/ERROR|WARN/i</code></li>
          <li><strong>Surligner les adresses e-mail :</strong> <code>/[\w._%+-]+@[\w.-]+\.[A-Za-z]{2,}/gi</code></li>
          <li><strong>Surligner les identifiants CVE :</strong> <code>/CVE-\d{4}-\d+/gi</code></li>
          <li><strong>Mélanger mots-clés et regex :</strong> <code>suspicious,/port \d+/gi</code></li>
        </ul>

        <h5>Couleurs de surlignage</h5>
        <ul class="mb-4">
          <li>
            <strong style="background-color: #ff1493; color: white; padding: 2px 4px;">Rose (#ff1493)</strong>
            - Surlignages du paramètre d'URL (provenant de la barre de recherche ou de l'URL)
          </li>
          <li>
            <strong style="background-color: #ffff00; color: black; padding: 2px 4px;">Jaune (#ffff00)</strong>
            - Surlignages de la recherche dans une table (lorsque vous recherchez dans une table précise)
          </li>
        </ul>

        <p>
          <strong>Note :</strong> Les motifs de surlignage sont conservés dans le paramètre <code>?highlight=</code> de l'URL,
          ce qui permet de les partager par lien.
        </p>

        <h4 id="searchOptions">
          Options de recherche
        </h4>
        <p>
          Le menu d'actions, à l'extrémité de la barre de recherche, propose des options pour la recherche en cours :
        </p>
        <ul class="mb-4">
          <li><strong>Ignorer le cache</strong> - Ne pas tenir compte des résultats en cache et interroger à nouveau les intégrations</li>
          <li><strong>Ignorer les enfants</strong> - N'interroger que les indicateurs que vous avez saisis, et non ceux trouvés dans leurs résultats</li>
          <li><strong>Télécharger le rapport</strong> - Télécharger un rapport des résultats actuels</li>
          <li><strong>Copier le lien de partage</strong> - Copier dans le presse-papiers un lien vers cette recherche</li>
        </ul>

        <h4 id="views">
          Vues
        </h4>
        <p>
          Une vue est une sélection d'intégrations enregistrée.
          Sélectionnez les intégrations à interroger dans le panneau des intégrations, à gauche, puis enregistrez-les comme vue.
          Choisir une vue sélectionne à nouveau ces intégrations.
          Les vues peuvent être partagées avec d'autres utilisateurs et des rôles, et se gèrent sur la
          <a
            class="no-decoration"
            href="settings#views">page des paramètres</a>.
        </p>

        <h4 id="tags">
          Étiquettes
        </h4>
        <p>
          Les étiquettes saisies à côté de la barre de recherche sont enregistrées avec chaque recherche dans
          l'<a
            class="no-decoration"
            href="history">historique</a>,
          où il est possible de les rechercher.
        </p>

        <h4 id="shortcuts">
          Raccourcis clavier
        </h4>
        <p>
          Appuyez sur <code>?</code> sur n'importe quelle page pour afficher la liste des raccourcis clavier.
        </p>

        <hr class="w-100 my-4">

        <h3 id="dateInputs">
          <v-icon
            icon="mdi-calendar"
            class="me-2" />
          Dates
        </h3>
        <p>
          Les champs de date affichés sous la barre de recherche servent à renseigner
          les valeurs des espaces réservés dans les
          <a
            @click="openView('linkgroups')"
            class="no-decoration cursor-pointer">liens</a>.
        </p>
        <p>
          Les dates relatives et l'alignement facultatif sont pris en charge avec la
          syntaxe Splunk :
        </p>
        <ul class="mb-4">
          <li>
            Commencez la chaîne par un plus (+) ou un moins (-) pour indiquer le décalage par rapport à
            l'heure actuelle.
          </li>
          <li>
            Définissez la durée avec un nombre et une unité.
            Les unités de temps prises en charge sont :
            <ul class="mb-4">
              <li>
                <strong>seconde :</strong> s, sec, secs, second, seconds
              </li>
              <li>
                <strong>minute :</strong> m, min, mins, minute, minutes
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
                <strong>mois :</strong> M, mon, mons, month, months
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

        <hr class="w-100 my-4">

        <h3 id="history">
          <v-icon
            icon="mdi-history"
            class="me-2" />
          Historique
        </h3>
        <p>
          La page d'historique liste les recherches effectuées, avec l'heure, l'indicateur, l'iType,
          les étiquettes, la vue, le nombre de résultats et la durée de chacune.
          Vous pouvez relancer une recherche ou la supprimer de l'historique.
          Les administrateurs peuvent voir l'historique de tous les utilisateurs.
        </p>

        <hr class="w-100 my-4">

        <h3 id="stats">
          <v-icon
            icon="mdi-chart-bar"
            class="me-2" />
          Statistiques
        </h3>
        <p>
          La page des statistiques indique combien de recherches chaque intégration et chaque iType ont traitées,
          combien ont été servies depuis le cache ou directement par l'intégration,
          combien ont échoué, ainsi que les temps de réponse moyens récents.
        </p>
      </div> <!-- /general -->

      <!-- integrations -->
      <div v-if="visibleTab === 'integrations'">
        <h3>
          <v-icon
            icon="mdi-key"
            class="me-2" />
          Intégrations
        </h3>
        <p>
          Vous devez utiliser la section des intégrations de la
          <a
            class="no-decoration"
            href="settings#integrations">page des paramètres</a>
          pour configurer vos intégrations.
          La plupart des intégrations ont besoin de clés d'API (et certaines d'autres données) pour fonctionner.
          Les intégrations se configurent par utilisateur, et non pour toute l'application Cont3xt.
          Par conséquent, <strong>chaque utilisateur doit renseigner ses propres paramètres d'intégration pour que l'application fonctionne comme prévu.</strong>
          Il est aussi possible de définir des clés globalement dans le fichier de configuration (<code>cont3xt.ini</code>).
          L'intégration est alors indiquée comme un compte partagé (<v-icon icon="mdi-earth" />).
          Cette méthode n'est pas recommandée, car certaines intégrations limitent le nombre de requêtes d'API
          et ce quota peut être vite épuisé si vous avez beaucoup d'utilisateurs.
        </p>
        <p>
          Chaque intégration indique son statut :
        </p>
        <ul class="mb-4">
          <li><v-icon icon="mdi-key-alert-outline" /> <strong>Clé requise</strong> - Nécessite des identifiants qui n'ont pas été configurés</li>
          <li><v-icon icon="mdi-check-circle" /> <strong>Configurée</strong> - Configurée avec vos identifiants</li>
          <li><v-icon icon="mdi-earth" /> <strong>Compte partagé</strong> - Configurée globalement par votre administrateur. Renseignez les paramètres pour utiliser votre propre compte à la place</li>
          <li><v-icon icon="mdi-key-alert" /> <strong>Clé partielle</strong> - Une partie seulement des paramètres d'identification est renseignée</li>
          <li><v-icon icon="mdi-key-outline" /> <strong>Clé facultative</strong> - Fonctionne sans identifiants, mais une clé peut offrir des limites plus élevées ou davantage de données</li>
          <li><v-icon icon="mdi-check" /> <strong>Aucune clé requise</strong> - Prête à l'emploi</li>
          <li><v-icon icon="mdi-cancel" /> <strong>Désactivée</strong> - Vous avez désactivé cette intégration</li>
          <li><v-icon icon="mdi-lock" /> <strong>Verrouillée</strong> - Verrouillée par votre administrateur (voir ci-dessous)</li>
        </ul>
        <p>
          Développez une intégration pour renseigner ses paramètres.
          Cochez la case de désactivation pour désactiver une intégration.
          Les intégrations désactivées n'apparaissent pas dans le panneau des intégrations de la page principale de Cont3xt
          et aucune requête d'API n'est jamais émise pour elles.
        </p>
        <p>
          Le bouton Édition brute vous permet de modifier d'un seul coup tous vos paramètres d'intégration au format INI.
        </p>
        <p>
          Le bouton d'accueil (<v-icon icon="mdi-home" />) ouvre la page d'accueil
          de l'intégration (le cas échéant). Il donne accès à la documentation et aide les utilisateurs
          qui connaissent mal l'intégration à la comprendre.
        </p>
        <p>
          Utilisez la barre de recherche pour rechercher des intégrations par nom.
        </p>
        <p>
          Un administrateur peut verrouiller (<v-icon icon="mdi-lock" />) des intégrations dans le fichier de configuration.
          Dans la section de l'intégration, définissez <code>locked = true</code> pour la verrouiller.
          Les intégrations verrouillées utilisent les paramètres configurés globalement (voir <v-icon icon="mdi-earth" /> ci-dessus).
          Les utilisateurs ne peuvent pas modifier les intégrations verrouillées.
          Les paramètres configurés auparavant pour une intégration verrouillée sont ignorés au profit de la configuration globale.
        </p>
      </div> <!-- /integrations -->

      <!-- overviews -->
      <div v-if="visibleTab === 'overviews'">
        <!-- this page should be updated if the card format section of descriptions.txt is changed -->
        <h3>
          <v-icon
            class="me-2"
            icon="mdi-file" />
          Aperçus
        </h3>

        <p>Les aperçus vous permettent de voir tous vos champs favoris au même endroit !</p>

        <p>
          Vous pouvez utiliser l'un des aperçus système fournis par défaut ou <a
            class="no-decoration"
            href="settings#overviews">créer le vôtre</a> !
        </p>

        <p>L'aperçu par défaut sélectionné pour un <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />itype</span> est la première chose affichée dans le panneau des fiches lorsqu'une recherche est exécutée.</p>

        <p>
          Modifiez les aperçus par défaut de vos <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />itype</span> en cliquant sur les icônes <v-icon
            icon="mdi-star"
            class="text-warning" />, soit sur la page des <a
              class="no-decoration"
              href="settings#overviews">paramètres des aperçus</a>, soit dans le
          <v-btn
            size="small"
            color="secondary"
            flat
            disabled>
            <v-icon
              icon="mdi-file"
              class="me-1" /> Sélecteur d'aperçu <v-icon
                icon="mdi-menu-down"
                class="ms-1" />
          </v-btn> pendant une recherche.
        </p>

        <p>Les champs d'un aperçu apparaissent dès que l'intégration et les données nécessaires à leur affichage sont disponibles.</p>
        <hr class="w-100">
        <h5>Configurer des champs existants</h5>
        <p>Indiquez simplement l'intégration dont provient le champ et le libellé du champ.</p>

        <h5>Configurer des champs personnalisés</h5>
        <p>Choisissez <code>Custom</code> comme nom d'intégration et comme champ pour créer un champ personnalisé. Une zone d'édition JSON s'ouvre alors pour la configuration personnalisée... utilisez le format suivant :</p>

        <h6>Format JSON d'un champ personnalisé</h6>
        <ul>
          <li><strong>"label"</strong> : le libellé du champ affiché à l'utilisateur</li>
          <li><strong>"field"</strong> : le chemin (il peut contenir des points) vers les données du champ ; s'il n'est pas défini, le champ est identique à <code>"label"</code>. Pour le type <span class="text-success">"table"</span>, il s'agit du chemin vers le tableau d'objets.</li>
          <li><strong class="text-secondary">"path"</strong> : alternative à field, c'est le chemin du champ déjà découpé en tableau de chaînes (par ex. <code>"field": "foo.bar"</code> équivaut à <code>"path": ["foo", "bar"]</code>)</li>
          <li>
            <strong>"type"</strong> : indique le type d'affichage, <span class="text-success">"string"</span> par défaut
            <ul>
              <li><span class="text-success">"string"</span> : affiche une chaîne ordinaire</li>
              <li><span class="text-success">"url"</span> : une URL à rendre cliquable</li>
              <li><span class="text-success">"externalLink"</span> : un bouton qui mène à un lien externe</li>
              <li><span class="text-success">"table"</span> : la propriété <code>"field"</code> pointe vers un tableau d'objets ; une propriété <code>"fields"</code> est alors obligatoire</li>
              <li><span class="text-success">"array"</span> : la propriété <code>"field"</code> pointe vers un tableau ; affiche 1 élément par ligne sauf si <code>"join"</code> vaut true</li>
              <li><span class="text-success">"json"</span> : affiche le JSON brut</li>
              <li><span class="text-success">"date"</span> : une valeur de date</li>
              <li><span class="text-success">"ms"</span> : une durée en millisecondes</li>
              <li><span class="text-success">"seconds"</span> : une durée en secondes</li>
              <li><span class="text-success">"dnsRecords"</span> : affichage des enregistrements DNS autres que A/AAAA (à utiliser avec l'intégration DNS ; voir les <i>Exemples</i> ci-dessous)</li>
            </ul>
          </li>
          <li>
            <strong>"fields"</strong> <c3-badge variant="success">
              type: table
            </c3-badge> : la liste des champs pour lesquels créer des colonnes, dans le même format que celui-ci
          </li>
          <li><strong>"defang"</strong> : lorsque true, neutralise la chaîne (defang) : remplace "http" par "hXXp" et "." par "[.]"</li>
          <li>
            <strong>"pivot"</strong> <c3-badge variant="primary">
              élément de : table
            </c3-badge> : lorsque true, ce champ est ajouté au menu d'actions de l'entrée de la table, ce qui permet de remplacer la requête par sa valeur
          </li>
          <li>
            <strong>"join"</strong> <c3-badge variant="success">
              type: array
            </c3-badge> : affiche sur une seule ligne avec cette valeur comme séparateur (par ex. <code>", "</code>)
          </li>
          <li>
            <strong>"fieldRoot"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge> : le chemin (il peut contenir des points) de chaque objet du tableau vers le champ voulu. Transforme de fait le tableau d'objets racine en un tableau de valeurs ou de sous-objets.
          </li>
          <li>
            <strong class="text-secondary">"fieldRootPath"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge> : alternative à fieldRoot, c'est le chemin fieldRoot déjà découpé en tableau de chaînes (par ex. <code>"fieldRoot": "foo.bar"</code> équivaut à <code>"fieldRootPath": ["foo", "bar"]</code>)
          </li>
          <li>
            <strong>"filterEmpty"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge> : lorsque true, supprime les lignes/éléments vides (valeurs nulles et chaînes/tableaux vides) (true par défaut)
          </li>
          <li>
            <strong>"defaultSortField"</strong> <c3-badge variant="success">
              type: table
            </c3-badge> : trie les lignes selon ce champ
          </li>
          <li>
            <strong>"defaultSortDirection"</strong> <c3-badge variant="success">
              type: table
            </c3-badge> : avec <code>"defaultSortField"</code>, trie les lignes dans ce sens (<code>"asc"</code> ou <code>"desc"</code>)
          </li>
          <li>
            <strong>"altText"</strong> <c3-badge variant="success">
              type: externalLink
            </c3-badge> : texte facultatif à afficher dans l'infobulle à la place de l'URL
          </li>
          <li>
            <strong>"noSearch"</strong> <c3-badge variant="primary">
              élément de : table
            </c3-badge> : booléen qui désactive la recherche dans une colonne, false par défaut (mais true pour les types <span class="text-success">"externalLink"</span>)
          </li>
          <li><strong>"postProcess"</strong> : tableau de <span class="text-info cursor-help"><html-tooltip :html="postProcessorTip" />postProcessors</span> qui modifient la valeur des données</li>
        </ul>
        <h6>Forme abrégée JSON d'un champ personnalisé</h6>
        <p>Au lieu d'un objet, vous pouvez fournir une simple chaîne qui sert à la fois de <code>"label"</code> et de <code>"field"</code>.</p>

        <p class="ma-0">
          ainsi
        </p>
        <textarea
          class="w-50"
          :value="overviewShorthandExample"
          :disabled="true"
          size="sm"
          rows="1" />
        <p class="ma-0">
          équivaut à :
        </p>
        <textarea
          class="w-50"
          :value="JSON.stringify(overviewShorthandExampleExpanded, undefined, 2)"
          :disabled="true"
          size="sm"
          rows="4" />

        <hr class="w-100">
        <h6>Exemples</h6>

        <p>Voici quelques configurations de champs pour vous inspirer !</p>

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
          Groupes de liens
        </h3>
        <p>
          Créez des liens pour poursuivre votre analyse dans d'autres outils !
          Les groupes de liens se configurent sur la page des paramètres et
          s'affichent à droite des résultats de Cont3xt.
        </p>
        <p class="mb-0">
          Utilisez dans vos liens des espaces réservés, qui seront remplacés par
          les données des résultats de Cont3xt. Modifier les
          <a
            @click="openView('general')"
            class="no-decoration cursor-pointer">champs de date</a>
          met à jour les valeurs des espaces réservés de date dans les liens.
        </p>
        <dl class="dl-horizontal">
          <dt>${indicator}</dt>
          <dd>Votre requête de recherche (sa neutralisation « defang » sera annulée)</dd>
          <dt>${type}</dt>
          <dd>Le type de recherche (ip, url, etc.)</dd>
          <dt>${numDays}</dt>
          <dd>Le nombre de jours entre les champs « Début » et « Fin »</dd>
          <dt>${numHours}</dt>
          <dd>Le nombre d'heures entre les champs « Début » et « Fin »</dd>
          <dt>${endTS}</dt>
          <dd>L'horodatage de la date de fin définie dans le champ « Fin » (YYYY-MM-DDTHH:mm:ssZ)</dd>
          <dt>${startTS}</dt>
          <dd>L'horodatage de la date de début définie dans le champ « Début » (YYYY-MM-DDTHH:mm:ssZ)</dd>
          <dt>${endDate}</dt>
          <dd>La date de fin définie dans le champ « Fin » (YYYY-MM-DD)</dd>
          <dt>${startDate}</dt>
          <dd>La date de début définie dans le champ « Début » (YYYY-MM-DD)</dd>
          <dt>${endEpoch}</dt>
          <dd>L'horodatage epoch (en secondes) de la date de fin définie dans le champ « Fin »</dd>
          <dt>${startEpoch}</dt>
          <dd>L'horodatage epoch (en secondes) de la date de début définie dans le champ « Début »</dd>
          <dt>${endSplunk}</dt>
          <dd>L'horodatage de la date de fin définie dans le champ « Fin » (MM/DD/YYYY:HH:mm:ss)</dd>
          <dt>${startSplunk}</dt>
          <dd>L'horodatage de la date de début définie dans le champ « Début » (MM/DD/YYYY:HH:mm:ss)</dd>
          <dt>${start|end, ...}</dt>
          <dd>
            Vous pouvez mettre en forme les dates dans les liens. Utilisez <code>start</code> ou <code>end</code> pour mettre en forme la date. <strong>(voir les règles JSON ci-dessous)</strong>
            <p class="m-0">
              <strong class="text-info">format</strong>
              Le format de date à utiliser, dans le fuseau horaire de votre navigateur. "YYYY-MM-DD" par défaut
            </p>
            <p class="m-0">
              <strong class="text-info">timeSnap</strong>
              Décalage temporel facultatif pour ajuster la date/l'heure de façon relative. Vide par défaut. (par ex. "+1d" pour 1 jour plus tard, "-1w" pour 1 semaine plus tôt, etc.)
            </p>
            <p class="m-0">
              <strong>Exemples (navigateur en UTC) :</strong>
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
              Vous pouvez créer des tableaux de valeurs dans les liens. Les tableaux sont particuliers et offrent de nombreuses possibilités de personnalisation.
              <ul class="ma-0">
                <li>N'incluez pas d'espaces dans le JSON des options de tableau</li>
                <li>Échappez les guillemets doubles avec une barre oblique inverse <code>\"</code></li>
                <li>Échappez les barres obliques inverses avec une barre oblique inverse <code>\\</code></li>
                <li>Les clés JSON doivent être entre guillemets doubles</li>
                <li>Les valeurs JSON doivent être entre guillemets doubles</li>
                <li>Les valeurs JSON doivent être des chaînes</li>
                <li>Les valeurs JSON doivent être séparées par des virgules</li>
                <li>Une virgule (<code>,</code>) doit séparer le mot-clé <code>array</code> du JSON des options de tableau</li>
                <li>Si le JSON des options de tableau ne peut pas être analysé, l'espace réservé est retiré du lien. Ouvrez la console de développement du navigateur pour voir précisément où l'analyse du JSON échoue.</li>
              </ul>
            </div>
            <p class="ma-0">
              <strong class="text-info">iType<sup>*</sup></strong>
              Les valeurs de quel iType inclure dans le tableau. OBLIGATOIRE (ip, domain, url, email, hash, phone, text)
            </p>
            <p class="ma-0">
              <strong class="text-info">include</strong>
              "all" ou "top". "all" = toutes les valeurs de l'iType indiqué. "top" = les valeurs de premier niveau de l'iType indiqué. "all" par défaut
            </p>
            <p class="ma-0">
              <strong class="text-info">sep</strong>
              Séparateur entre les valeurs. Virgule (",") par défaut
            </p>
            <p class="ma-0">
              <strong class="text-info">quote</strong>
              Caractère de guillemet qui entoure les valeurs. Aucun ("") par défaut
            </p>
            <p class="ma-0">
              <strong>Exemples :</strong>
              <br>
              <code>${array,{"iType":"ip"}}</code> = 10.0.0.1,10.0.0.2,10.0.0.3
              <br>
              <code>${array,{"iType":"ip","include":"top","sep":" OR ","quote":"\""}}</code> = "10.0.0.1" OR "10.0.0.2"
              <br>
              <code>${array,{"iType":"domain","include":"all","sep":"|","quote":"'"}}</code> = 'example.com'|'test.org'|'arkime.com'
            </p>
          </dd>
        </dl>

        <h5>Règles JSON</h5>
        <p class="mb-0">
          Le JSON sert à définir le format des dates et les options de tableau dans les liens.
          Il doit être valide et respecter les règles suivantes :
        </p>
        <ul>
          <li>N'incluez pas d'espaces dans le JSON des options de tableau</li>
          <li>Échappez les guillemets doubles avec une barre oblique inverse <code>\"</code></li>
          <li>Échappez les barres obliques inverses avec une barre oblique inverse <code>\\</code></li>
          <li>Les clés JSON doivent être entre guillemets doubles</li>
          <li>Les valeurs JSON doivent être entre guillemets doubles</li>
          <li>Les valeurs JSON doivent être des chaînes</li>
          <li>Les valeurs JSON doivent être séparées par des virgules</li>
          <li>Une virgule (<code>,</code>) doit séparer le mot-clé <code>array</code> du JSON des options de tableau</li>
          <li>Si le JSON des options de tableau ne peut pas être analysé, l'espace réservé est retiré du lien. Ouvrez la console de développement du navigateur pour voir précisément où l'analyse du JSON échoue.</li>
        </ul>

        <h5>Exemples</h5>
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
  name: 'Cont3xtHelpFr',
  mixins: [helpPage],
  data () {
    return {
      tabTitles: {
        general: 'Général',
        integrations: 'Intégrations',
        overviews: 'Aperçus',
        linkgroups: 'Groupes de liens'
      },
      itypeTip: 'Type d\'indicateur (<code>domain</code>, <code>ip</code>, <code>url</code>, <code>email</code>, <code>phone</code>, <code>hash</code> ou <code>text</code>)',
      postProcessorTip: 'Voir <code>cont3xt/descriptions.txt</code> sur le <a class="no-decoration" href="https://github.com/arkime/arkime">GitHub d\'Arkime</a> pour plus d\'informations',
      // one for each of the examples in helpPage.js, in the same order
      exampleDescriptions: [
        'Enregistrements DNS',
        'Tableau des Tags de Shodan',
        'Lien vers le rapport URL Scan',
        'Table des Services de Censys'
      ]
    };
  }
};
</script>
