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
        title="Acerca de" />
      <v-list-item
        href="help#links"
        prepend-icon="mdi-link"
        title="Enlaces" />
      <v-list-item
        href="help#getStarted"
        prepend-icon="mdi-play-circle"
        title="Primeros pasos" />
      <v-list-item
        href="help#query"
        prepend-icon="mdi-magnify"
        title="Consulta" />
      <v-list-item
        href="help#stats"
        prepend-icon="mdi-chart-bar"
        title="Estadísticas" />
      <v-list-item
        href="help#sources"
        title="fuentes"
        class="nested" />
      <v-list-item
        href="help#types"
        title="tipos"
        class="nested" />
      <v-list-item
        href="help#config"
        prepend-icon="mdi-cog"
        title="Configurar" />
      <v-list-item
        href="help#configWiseService"
        title="Servicio WISE"
        class="nested" />
      <v-list-item
        href="help#configCache"
        title="Caché de WISE"
        class="nested" />
      <v-list-item
        href="help#configSources"
        title="Fuentes de WISE"
        class="nested" />
      <v-list-item
        href="help#settings"
        prepend-icon="mdi-cog-outline"
        title="Configuración" />
    </v-list> <!-- /side navbar -->

    <!-- page content -->
    <div class="mt-5 ms-4 me-4 navbar-offset">
      <h3 id="about">
        <v-icon
          icon="mdi-help-circle"
          class="me-2" />
        Acerca de
      </h3>
      <p class="lead">
        <strong>
          WISE
        </strong>
      </p>
      <p class="lead">
        WISE es un marco de trabajo para integrar feeds de datos en Arkime, donde
        se usan para enriquecer los metadatos de las sesiones.
        Los feeds de datos pueden provenir de archivos locales, URL remotas o servicios
        comerciales como OpenDNS, Emerging Threats Pro y otros.
        Los feeds de datos pueden establecer casi cualquier campo de Arkime o incluso crear campos de Arkime nuevos.
        Piensa en WISE como la siguiente y mejor versión del complemento tagger.
      </p>

      <v-divider class="my-3" />

      <h3 id="links">
        <v-icon
          icon="mdi-link"
          class="me-2" />
        Enlaces
      </h3>
      <div class="wise-help-links">
        <a href="https://arkime.com/wise">Todo sobre WISE</a> |
        <a href="https://arkime.com/wisesources">Cómo crear fuentes de WISE</a> |
        <a href="https://arkime.com/wiseapi">API de WISE</a>
      </div>

      <v-divider class="my-3" />

      <h3 id="getStarted">
        <v-icon
          icon="mdi-play-circle"
          class="me-2" />
        Primeros pasos
      </h3>

      <div>
        Configurar WISE para usarlo con Arkime es un proceso de varios pasos.
        <ol>
          <li>
            En config.ini tendrás que hacer algunos cambios.
            Agrega wise.so a la línea plugins.
            Establece wiseURL para que apunte al host y al puerto de WISE.
            Agrega wise.js a la línea viewerPlugins.
            Consulta <a
              href="https://arkime.com/wise"
              class="no-decoration"
              target="_blank">
              arkime.com/wise</a> para ver más opciones.
            Ejemplo:
            <pre>
              plugins=wise.so
              viewerPlugins=wise.js
              wiseURL=http://localhost:8081
            </pre>
          </li>
          <li>
            Tendrás que dar de alta las fuentes en el servicio WISE usando el archivo wise.ini o el generador de configuración
          </li>
          <li>
            Tendrás que reiniciar todos los procesos de capture y viewer con el nuevo config.ini
          </li>
        </ol>
      </div>

      <v-divider class="my-3" />

      <h3 id="query">
        <v-icon
          icon="mdi-magnify"
          class="me-2" />
        Consulta
      </h3>

      <p>
        La página Consulta de la interfaz de WISE sirve para buscar indicadores y probar lo que WISE sabe sobre ellos.
        Es básicamente lo mismo que hace capture cuando usa el complemento WISE, pero de una forma amigable para el usuario.
      </p>
      <p>
        Elige una sola fuente o busca en todas, elige el tipo de indicador (ip, domain, md5, etc.)
        e ingresa el valor que quieres buscar. Los resultados se pueden ver como tabla, JSON o CSV.
      </p>

      <v-divider class="my-3" />

      <h3 id="stats">
        <v-icon
          icon="mdi-chart-bar"
          class="me-2" />
        Estadísticas
      </h3>

      <p>
        La página Estadísticas muestra estadísticas sobre tu configuración de WISE.
      </p>

      <h6 id="sources">
        Fuentes
      </h6>
      <p>
        La pestaña Fuentes lista tus fuentes de WISE con cuántas solicitudes ha atendido cada una,
        con qué frecuencia se usó la caché, el tiempo de respuesta promedio reciente y cuántos elementos contiene cada una.
      </p>

      <h6 id="types">
        Tipos
      </h6>
      <p>
        La pestaña Tipos muestra los recuentos de solicitudes, de encontrados y de caché para cada tipo de indicador (ip, domain, md5, etc.).
      </p>

      <v-divider class="my-3" />

      <h3 id="config">
        <v-icon
          icon="mdi-cog"
          class="me-2" />
        Configurar
      </h3>

      <p>
        La página Configurar te permite configurar tu servicio WISE, la caché y las fuentes de WISE.
        <br>
        <strong>Nota:</strong> WISE debe iniciarse con la opción <code>--webconfig</code>
        para que los cambios se guarden desde esta página, y debes ingresar el código pin de configuración
        cada vez que hagas un cambio. Este se puede encontrar en los registros que se crean
        al ejecutar WISE. Busca <code>IMPORTANT - Config pin code is</code>
        <br>
        Una URL, un host o una ruta de archivo nuevos o cambiados deben estar en el archivo de confianza,
        <code>/opt/arkime/etc/wise.webconfig.yml</code>, o en el archivo indicado con <code>--webconfig-trust</code>.
        Sin ese archivo solo se confía en localhost, 127.0.0.1, ::1 y <code>/opt/arkime/etc/wise</code>.
      </p>

      <h6 id="configWiseService">
        Configurar el servicio WISE
      </h6>
      <p>
        La pestaña wiseService te permite configurar tu servicio WISE.
        Los ajustes de autenticación, base de datos de usuarios y sourcePath tienen un candado, solo se pueden cambiar en el archivo de configuración de WISE, no desde esta página.
      </p>

      <h6 id="configCache">
        Configurar la caché de WISE
      </h6>
      <p>
        La pestaña cache te permite configurar cómo WISE debe almacenar en caché los resultados
        de las fuentes que lo admiten. Usar una instalación de redis es especialmente útil
        cuando hay varios servidores WISE o una gran cantidad de resultados que almacenar en caché.
      </p>

      <h6 id="configSources">
        Configurar las fuentes de WISE
      </h6>
      <p>
        El resto de las pestañas de esta página listan tus fuentes de WISE.
        Usa esta herramienta en lugar de crearlas y configurarlas manualmente.
      </p>

      <div class="ms-4">
        <h6>
          <v-icon
            icon="mdi-plus"
            class="me-2" />
          Agregar fuentes
        </h6>
        <p>
          Para agregar una fuente, simplemente haz clic en "Crear". A partir de ahí puedes
          seguir configurándola, o configurar cualquier otra fuente que se haya agregado.
        </p>
        <h6>
          <v-icon
            icon="mdi-download"
            class="me-2" />
          Importar Configuración
        </h6>
        <p>
          También puedes importar una configuración JSON o INI haciendo clic en el botón
          "Importar". Pega tu archivo de configuración en el área de texto y continúa
          configurándola.
        </p>
        <h6>
          <v-icon
            icon="mdi-pencil"
            class="me-2" />
          Editar fuente
        </h6>
        <p>
          En las fuentes que se pueden editar (como las fuentes de archivo), haz clic en "Editar" para editar directamente el archivo de la fuente de WISE. El archivo se
          vuelve a cargar automáticamente si cambia y de inmediato empezará a cargar
          los datos correspondientes en WISE.
        </p>
        <h6>
          <v-icon
            icon="mdi-eye"
            class="me-2" />
          Ver fuente
        </h6>
        <p>
          En las fuentes que lo admiten, haz clic en "Mostrar" para ver los datos que la fuente ha cargado.
        </p>
      </div>

      <v-divider class="my-3" />

      <h3 id="settings">
        <v-icon
          icon="mdi-cog-outline"
          class="me-2" />
        Configuración
      </h3>

      <p>
        La página Configuración te permite elegir un tema o crear el tuyo.
        Los temas se guardan en tu cuenta y se aplican en todas las aplicaciones de Arkime.
      </p>
    </div> <!-- /page content -->
  </div>
</template>
