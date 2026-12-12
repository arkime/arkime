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
          Enlaces
        </h3>
        <p>
          <a
            class="no-decoration"
            href="https://arkime.com"><v-icon
              icon="mdi-home"
              class="mr-1" />Sitio de Arkime</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/faq"><v-icon
              icon="mdi-frequently-asked-questions"
              class="mr-1" />Preguntas frecuentes</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/learn"><v-icon
              icon="mdi-book-open-variant"
              class="mr-1" />Documentación</a> |
          <a
            class="no-decoration"
            href="https://github.com/arkime/arkime"><v-icon
              icon="mdi-github"
              class="mr-1" />GitHub</a> |
          <a
            class="no-decoration"
            href="https://slackinvite.arkime.com/"><v-icon
              icon="mdi-slack"
              class="mr-1" />Únete a nosotros en Slack</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/sponsor"><v-icon
              icon="mdi-heart-outline"
              class="mr-1" />Patrocina Arkime</a>
        </p>

        <hr class="w-100 my-4">

        <h3 id="search">
          <v-icon
            icon="mdi-magnify"
            class="me-2" />
          Búsqueda
        </h3>
        <p>
          La barra de búsqueda de Cont3xt te permite buscar indicadores en tus
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">integraciones</a>
          configuradas y resaltar patrones específicos dentro de los resultados.
        </p>

        <h4 id="searchModes">
          Modos de búsqueda
        </h4>
        <p>
          Haz clic en el botón del icono en la barra de búsqueda para cambiar entre dos modos:
        </p>
        <ul class="mb-4">
          <li>
            <v-icon icon="mdi-magnify" /> <strong>Modo consulta</strong> - Busca indicadores en tus integraciones configuradas
          </li>
          <li>
            <v-icon icon="mdi-marker" /> <strong>Modo resaltado</strong> - Define patrones para resaltar dentro de los resultados de las integraciones
          </li>
        </ul>

        <h4 id="queryMode">
          Modo consulta
        </h4>
        <p>
          Ingresa un indicador (dirección IP, dominio, hash, etc.) y presiona Enter o haz clic en el botón de búsqueda para consultar tus
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">integraciones</a> configuradas.
          Los resultados se mostrarán en las fichas de integración y en el panel de resumen.
        </p>

        <h4 id="highlightMode">
          Modo resaltado
        </h4>
        <p>
          El modo resaltado te permite marcar visualmente palabras clave o patrones específicos dentro de los resultados de tu búsqueda.
          Los resaltados aparecen con un <strong style="background-color: #ff1493; color: white; padding: 2px 4px;">fondo rosa</strong>
          y se actualizan automáticamente mientras escribes.
        </p>

        <h5>Tipos de patrones</h5>
        <p><strong>Palabras clave simples:</strong></p>
        <ul class="mb-4">
          <li>Ingresa palabras clave separadas por comas: <code>malware,trojan,suspicious</code></li>
          <li>Las coincidencias no distinguen mayúsculas de minúsculas</li>
          <li>Los caracteres especiales de regex se escapan automáticamente</li>
        </ul>

        <p><strong>Patrones regex:</strong></p>
        <ul class="mb-4">
          <li>Usa el formato <code>/pattern/flags</code>: <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li>Sintaxis alternativa: <code>regex:/pattern/flags</code></li>
          <li>
            Modificadores (flags) comunes:
            <ul>
              <li><code>g</code> - global (encuentra todas las coincidencias)</li>
              <li><code>i</code> - no distingue mayúsculas de minúsculas</li>
              <li><code>m</code> - multilínea</li>
              <li><code>s</code> - dotAll (. coincide con los saltos de línea)</li>
            </ul>
          </li>
          <li><strong>Nota:</strong> No se pueden usar comas dentro de los patrones regex, ya que se usan para separar varios patrones</li>
        </ul>

        <h5>Ejemplos</h5>
        <ul class="mb-4">
          <li><strong>Resaltar direcciones IP:</strong> <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li><strong>Resaltar errores:</strong> <code>/ERROR|WARN/i</code></li>
          <li><strong>Resaltar direcciones de correo electrónico:</strong> <code>/[\w._%+-]+@[\w.-]+\.[A-Za-z]{2,}/gi</code></li>
          <li><strong>Resaltar identificadores CVE:</strong> <code>/CVE-\d{4}-\d+/gi</code></li>
          <li><strong>Combinar palabras clave y regex:</strong> <code>suspicious,/port \d+/gi</code></li>
        </ul>

        <h5>Colores de resaltado</h5>
        <ul class="mb-4">
          <li>
            <strong style="background-color: #ff1493; color: white; padding: 2px 4px;">Rosa (#ff1493)</strong>
            - Resaltados del parámetro de la URL (desde la barra de búsqueda o la URL)
          </li>
          <li>
            <strong style="background-color: #ffff00; color: black; padding: 2px 4px;">Amarillo (#ffff00)</strong>
            - Resaltados de búsqueda en tabla (al buscar dentro de una tabla específica)
          </li>
        </ul>

        <p>
          <strong>Nota:</strong> Los patrones de resaltado se guardan en el parámetro <code>?highlight=</code> de la URL,
          lo que permite compartirlos mediante enlaces.
        </p>

        <h4 id="searchOptions">
          Opciones de búsqueda
        </h4>
        <p>
          El menú de acciones al final de la barra de búsqueda tiene opciones para la búsqueda actual:
        </p>
        <ul class="mb-4">
          <li><strong>Omitir caché</strong> - Ignora los resultados en caché y vuelve a consultar las integraciones</li>
          <li><strong>Omitir hijos</strong> - Consulta solo los indicadores que ingresaste, no los indicadores encontrados dentro de sus resultados</li>
          <li><strong>Descargar informe</strong> - Descarga un informe de los resultados actuales</li>
          <li><strong>Copiar enlace para compartir</strong> - Copia al portapapeles un enlace a esta búsqueda</li>
        </ul>

        <h4 id="views">
          Vistas
        </h4>
        <p>
          Una vista es una selección guardada de integraciones.
          Selecciona las integraciones que quieres consultar en el panel de integraciones de la izquierda y guárdalas como una vista.
          Al elegir una vista se vuelven a seleccionar esas integraciones.
          Las vistas se pueden compartir con otros usuarios y roles, y se administran en la
          <a
            class="no-decoration"
            href="settings#views">página de configuración</a>.
        </p>

        <h4 id="tags">
          Etiquetas
        </h4>
        <p>
          Las etiquetas que se ingresan junto a la barra de búsqueda se guardan con cada búsqueda en el
          <a
            class="no-decoration"
            href="history">historial</a>,
          donde se pueden buscar.
        </p>

        <h4 id="shortcuts">
          Atajos de teclado
        </h4>
        <p>
          Presiona <code>?</code> en cualquier página para ver la lista de atajos de teclado.
        </p>

        <hr class="w-100 my-4">

        <h3 id="dateInputs">
          <v-icon
            icon="mdi-calendar"
            class="me-2" />
          Fechas
        </h3>
        <p>
          Los campos de fecha que se muestran debajo de la barra de búsqueda se usan para rellenar
          los valores de los marcadores de posición en los
          <a
            @click="openView('linkgroups')"
            class="no-decoration cursor-pointer">enlaces</a>.
        </p>
        <p>
          Se admiten fechas relativas y un ajuste opcional usando la
          sintaxis de Splunk:
        </p>
        <ul class="mb-4">
          <li>
            Empieza la cadena con un signo más (+) o menos (-) para indicar el desplazamiento respecto a
            la hora actual.
          </li>
          <li>
            Define la cantidad de tiempo con un número y una unidad.
            Las unidades de tiempo admitidas son:
            <ul class="mb-4">
              <li>
                <strong>segundo:</strong> s, sec, secs, second, seconds
              </li>
              <li>
                <strong>minuto:</strong> m, min, mins, minute, minutes
              </li>
              <li>
                <strong>hora:</strong> h, hr, hrs, hour, hours
              </li>
              <li>
                <strong>día:</strong> d, day, days
              </li>
              <li>
                <strong>semana:</strong> w, week, weeks
              </li>
              <li>
                <strong>mes:</strong> M, mon, mons, month, months
              </li>
              <li>
                <strong>trimestre:</strong> q, qtr, qtrs, quarter, quarters
              </li>
              <li>
                <strong>año:</strong> y, yr, yrs, year, years
              </li>
            </ul>
          </li>
          <li>
            Opcionalmente, especifica una unidad de tiempo de "ajuste" que indica la hora más cercana
            o más reciente a la que se redondea hacia abajo la cantidad de tiempo. Separa la cantidad
            de tiempo de la unidad de "ajuste" con un carácter "@".
          </li>
        </ul>

        <hr class="w-100 my-4">

        <h3 id="history">
          <v-icon
            icon="mdi-history"
            class="me-2" />
          Historial
        </h3>
        <p>
          La página de historial lista las búsquedas que se han hecho, con la hora, el indicador, el iType,
          las etiquetas, la vista, el número de resultados y cuánto tardó cada una.
          Puedes repetir una búsqueda o eliminarla del historial.
          Los administradores pueden ver el historial de todos los usuarios.
        </p>

        <hr class="w-100 my-4">

        <h3 id="stats">
          <v-icon
            icon="mdi-chart-bar"
            class="me-2" />
          Estadísticas
        </h3>
        <p>
          La página de estadísticas muestra cuántas consultas ha atendido cada integración y cada iType,
          cuántas se respondieron desde la caché o directamente desde la integración,
          cuántas fallaron y los tiempos de respuesta promedio recientes.
        </p>
      </div> <!-- /general -->

      <!-- integrations -->
      <div v-if="visibleTab === 'integrations'">
        <h3>
          <v-icon
            icon="mdi-key"
            class="me-2" />
          Integraciones
        </h3>
        <p>
          Debes usar la sección de integraciones de la
          <a
            class="no-decoration"
            href="settings#integrations">página de configuración</a>
          para configurar tus integraciones.
          La mayoría de las integraciones requieren claves de API (y algunas requieren más datos) para poder usarlas.
          Las integraciones se configuran por usuario, no por aplicación de Cont3xt.
          Por lo tanto, <strong>cada usuario debe actualizar la configuración de sus integraciones para que la aplicación funcione como se espera.</strong>
          Como alternativa, es posible establecer las claves de forma global en el archivo de configuración (<code>cont3xt.ini</code>).
          En ese caso la integración se muestra como una cuenta compartida (<v-icon icon="mdi-earth" />).
          Este método no se recomienda, ya que algunas integraciones tienen un número máximo de solicitudes de API
          y esto podría agotarlas rápidamente si tienes muchos usuarios.
        </p>
        <p>
          Cada integración muestra su estado:
        </p>
        <ul class="mb-4">
          <li><v-icon icon="mdi-key-alert-outline" /> <strong>Falta clave</strong> - Requiere credenciales que no se han configurado</li>
          <li><v-icon icon="mdi-check-circle" /> <strong>Configurada</strong> - Configurada con tus credenciales</li>
          <li><v-icon icon="mdi-earth" /> <strong>Cuenta compartida</strong> - Configurada globalmente por tu administrador. Completa los ajustes para usar tu propia cuenta en su lugar</li>
          <li><v-icon icon="mdi-key-alert" /> <strong>Clave incompleta</strong> - Algunos de los ajustes de credenciales están completos, pero no todos</li>
          <li><v-icon icon="mdi-key-outline" /> <strong>Clave opcional</strong> - Funciona sin credenciales, pero una clave puede permitir límites más altos o más datos</li>
          <li><v-icon icon="mdi-check" /> <strong>No necesita clave</strong> - Lista para usarse</li>
          <li><v-icon icon="mdi-cancel" /> <strong>Desactivada</strong> - Has desactivado esta integración</li>
          <li><v-icon icon="mdi-lock" /> <strong>Bloqueada</strong> - Bloqueada por tu administrador (ver más abajo)</li>
        </ul>
        <p>
          Expande una integración para completar sus ajustes.
          Marca la casilla de desactivada para desactivar una integración.
          Las integraciones desactivadas no aparecerán en el panel de integraciones de la página principal de Cont3xt
          y nunca se emitirán solicitudes de API para estas integraciones.
        </p>
        <p>
          El botón Edición en bruto te permite editar todos los ajustes de tus integraciones a la vez en formato INI.
        </p>
        <p>
          El botón de inicio (<v-icon icon="mdi-home" />) lleva a la página principal
          de la integración (si corresponde). Esto ayuda a ofrecer documentación y contexto
          a los usuarios que quizá no estén familiarizados con la integración.
        </p>
        <p>
          Usa la barra de búsqueda para buscar integraciones por nombre.
        </p>
        <p>
          Un administrador puede bloquear (<v-icon icon="mdi-lock" />) integraciones en el archivo de configuración.
          En la sección de la integración, establece <code>locked = true</code> para bloquear la integración.
          Las integraciones bloqueadas usan los ajustes configurados globalmente (ver <v-icon icon="mdi-earth" /> más arriba).
          Los usuarios no pueden actualizar las integraciones bloqueadas.
          Cualquier ajuste configurado anteriormente para las integraciones bloqueadas se ignorará en favor de la configuración global.
        </p>
      </div> <!-- /integrations -->

      <!-- overviews -->
      <div v-if="visibleTab === 'overviews'">
        <!-- this page should be updated if the card format section of descriptions.txt is changed -->
        <h3>
          <v-icon
            class="me-2"
            icon="mdi-file" />
          Resúmenes
        </h3>

        <p>¡Los resúmenes te permiten ver todos tus campos favoritos en un solo lugar!</p>

        <p>
          ¡Puedes usar uno de los predeterminados del sistema incluidos o <a
            class="no-decoration"
            href="settings#overviews">crear el tuyo</a>!
        </p>

        <p>El resumen predeterminado seleccionado para un <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />itype</span> será lo primero que se muestre en el panel de fichas cuando se ejecute una búsqueda.</p>

        <p>
          Cambia los predeterminados de tu <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />itype</span> presionando los iconos <v-icon
            icon="mdi-star"
            class="text-warning" /> en la página de <a
              class="no-decoration"
              href="settings#overviews">ajustes de resúmenes</a> o en el
          <v-btn
            size="small"
            color="secondary"
            flat
            disabled>
            <v-icon
              icon="mdi-file"
              class="me-1" /> Selector de resúmenes <v-icon
                icon="mdi-menu-down"
                class="ms-1" />
          </v-btn> durante una búsqueda.
        </p>

        <p>Los campos de un resumen aparecerán siempre que estén disponibles la integración y los datos necesarios para mostrarlos.</p>
        <hr class="w-100">
        <h5>Configurar campos existentes</h5>
        <p>Simplemente indica la integración de la que proviene el campo y la etiqueta del campo.</p>

        <h5>Configurar campos personalizados</h5>
        <p>Establece el nombre de la integración y el campo como <code>Custom</code> para crear un campo personalizado. Esto abrirá un cuadro de edición JSON para la configuración personalizada... usa el siguiente formato:</p>

        <h6>Formato JSON de un campo personalizado</h6>
        <ul>
          <li><strong>"label"</strong>: la etiqueta del campo que se muestra al usuario</li>
          <li><strong>"field"</strong>: la ruta (puede tener puntos) a los datos del campo; si no se establece, el campo es el mismo que <code>"label"</code>. Para el tipo <span class="text-success">"table"</span>, será la ruta a la matriz de objetos.</li>
          <li><strong class="text-secondary">"path"</strong>: alternativa a field; es la ruta del campo ya separada en una matriz de cadenas (p. ej., <code>"field": "foo.bar"</code> equivale a <code>"path": ["foo", "bar"]</code>)</li>
          <li>
            <strong>"type"</strong>: especifica el tipo de visualización; el predeterminado es <span class="text-success">"string"</span>
            <ul>
              <li><span class="text-success">"string"</span>: se muestra como una cadena normal</li>
              <li><span class="text-success">"url"</span>: una url en la que se debe poder hacer clic</li>
              <li><span class="text-success">"externalLink"</span>: un botón que lleva a un enlace externo</li>
              <li><span class="text-success">"table"</span>: la propiedad <code>"field"</code> apuntará a una matriz de objetos; debe tener una propiedad <code>"fields"</code></li>
              <li><span class="text-success">"array"</span>: la propiedad <code>"field"</code> apuntará a una matriz; muestra 1 elemento por línea a menos que <code>"join"</code> sea true</li>
              <li><span class="text-success">"json"</span>: muestra el json en bruto</li>
              <li><span class="text-success">"date"</span>: un valor de fecha</li>
              <li><span class="text-success">"ms"</span>: un valor de tiempo en ms</li>
              <li><span class="text-success">"seconds"</span>: un valor de tiempo en segundos</li>
              <li><span class="text-success">"dnsRecords"</span>: visualización de los registros dns que no son A/AAAA (para usar con la integración DNS; consulta los <i>Ejemplos</i> más abajo)</li>
            </ul>
          </li>
          <li>
            <strong>"fields"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: la lista de campos para los que se crean columnas, con el mismo formato que este
          </li>
          <li><strong>"defang"</strong>: cuando es true, neutraliza la cadena: cambia "http" por "hXXp" y "." por "[.]"</li>
          <li>
            <strong>"pivot"</strong> <c3-badge variant="primary">
              elemento de: table
            </c3-badge>: cuando es true, este campo se agrega al menú de acciones de la entrada de la tabla, con el que puedes reemplazar la consulta
          </li>
          <li>
            <strong>"join"</strong> <c3-badge variant="success">
              type: array
            </c3-badge>: se muestra en una sola línea con este valor como separador (p. ej., <code>", "</code>)
          </li>
          <li>
            <strong>"fieldRoot"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: la ruta (puede tener puntos) desde cada objeto de la matriz hasta el campo deseado. En la práctica, convierte la matriz raíz de objetos en una matriz de valores/subobjetos.
          </li>
          <li>
            <strong class="text-secondary">"fieldRootPath"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: alternativa a fieldRoot; es la ruta de fieldRoot ya separada en una matriz de cadenas (p. ej., <code>"fieldRoot": "foo.bar"</code> equivale a <code>"fieldRootPath": ["foo", "bar"]</code>)
          </li>
          <li>
            <strong>"filterEmpty"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: cuando es true, quita las filas/elementos vacíos (valores nulos y cadenas/matrices vacías) (el valor predeterminado es true)
          </li>
          <li>
            <strong>"defaultSortField"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: ordena las filas por este campo
          </li>
          <li>
            <strong>"defaultSortDirection"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: con <code>"defaultSortField"</code>, ordena las filas en esta dirección (<code>"asc"</code> o <code>"desc"</code>)
          </li>
          <li>
            <strong>"altText"</strong> <c3-badge variant="success">
              type: externalLink
            </c3-badge>: texto opcional que se muestra en la descripción emergente en lugar de la URL
          </li>
          <li>
            <strong>"noSearch"</strong> <c3-badge variant="primary">
              elemento de: table
            </c3-badge>: booleano para desactivar la búsqueda en una columna; el valor predeterminado es false (pero es true para los tipos <span class="text-success">"externalLink"</span>)
          </li>
          <li><strong>"postProcess"</strong>: matriz de <span class="text-info cursor-help"><html-tooltip :html="postProcessorTip" />postProcessors</span> para modificar el valor de los datos</li>
        </ul>
        <h6>Forma abreviada JSON de un campo personalizado</h6>
        <p>En lugar de un objeto, puedes proporcionar una sola cadena que se use como <code>"label"</code> y también como <code>"field"</code>.</p>

        <p class="ma-0">
          así que
        </p>
        <textarea
          class="w-50"
          :value="overviewShorthandExample"
          :disabled="true"
          size="sm"
          rows="1" />
        <p class="ma-0">
          equivale a:
        </p>
        <textarea
          class="w-50"
          :value="JSON.stringify(overviewShorthandExampleExpanded, undefined, 2)"
          :disabled="true"
          size="sm"
          rows="4" />

        <hr class="w-100">
        <h6>Ejemplos</h6>

        <p>¡Aquí tienes algunas configuraciones de campos para inspirarte!</p>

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
          Grupos de enlaces
        </h3>
        <p>
          ¡Crea enlaces para pivotar hacia distintas herramientas!
          Los grupos de enlaces se pueden configurar en la página de configuración y se
          muestran a la derecha de los resultados de Cont3xt.
        </p>
        <p class="mb-0">
          Usa en tus enlaces valores de marcadores de posición que se rellenarán con
          los datos de los resultados de Cont3xt. Al actualizar los
          <a
            @click="openView('general')"
            class="no-decoration cursor-pointer">campos de fecha</a>
          se actualizan los valores de los marcadores de posición de fecha en los enlaces.
        </p>
        <dl class="dl-horizontal">
          <dt>${indicator}</dt>
          <dd>Tu consulta de búsqueda (se le quitará la neutralización)</dd>
          <dt>${type}</dt>
          <dd>El tipo de búsqueda (ip, url, etc.)</dd>
          <dt>${numDays}</dt>
          <dd>El número de días entre los campos "Inicio" y "Fin"</dd>
          <dt>${numHours}</dt>
          <dd>El número de horas entre los campos "Inicio" y "Fin"</dd>
          <dt>${endTS}</dt>
          <dd>La marca de tiempo de la fecha de fin definida en el campo "Fin" (YYYY-MM-DDTHH:mm:ssZ)</dd>
          <dt>${startTS}</dt>
          <dd>La marca de tiempo de la fecha de inicio definida en el campo "Inicio" (YYYY-MM-DDTHH:mm:ssZ)</dd>
          <dt>${endDate}</dt>
          <dd>La fecha de fin definida en el campo "Fin" (YYYY-MM-DD)</dd>
          <dt>${startDate}</dt>
          <dd>La fecha de inicio definida en el campo "Inicio" (YYYY-MM-DD)</dd>
          <dt>${endEpoch}</dt>
          <dd>La marca de tiempo de la fecha de fin desde el epoch (en segundos) definida en el campo "Fin"</dd>
          <dt>${startEpoch}</dt>
          <dd>La marca de tiempo de la fecha de inicio desde el epoch (en segundos) definida en el campo "Inicio"</dd>
          <dt>${endSplunk}</dt>
          <dd>La marca de tiempo de la fecha de fin definida en el campo "Fin" (MM/DD/YYYY:HH:mm:ss)</dd>
          <dt>${startSplunk}</dt>
          <dd>La marca de tiempo de la fecha de inicio definida en el campo "Inicio" (MM/DD/YYYY:HH:mm:ss)</dd>
          <dt>${start|end, ...}</dt>
          <dd>
            Puedes dar formato a las fechas en los enlaces. Usa <code>start</code> o <code>end</code> para dar formato a la fecha. <strong>(consulta las Reglas de JSON más abajo)</strong>
            <p class="m-0">
              <strong class="text-info">format</strong>
              El formato de fecha que quieres usar, en la zona horaria de tu navegador. El valor predeterminado es "YYYY-MM-DD"
            </p>
            <p class="m-0">
              <strong class="text-info">timeSnap</strong>
              Ajuste de tiempo opcional para modificar la fecha/hora de forma relativa. El valor predeterminado es vacío. (p. ej., "+1d" para 1 día después, "-1w" para 1 semana antes, etc.)
            </p>
            <p class="m-0">
              <strong>Ejemplos (navegador en UTC):</strong>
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
              Puedes crear matrices de valores en los enlaces. Las matrices son especiales e incluyen muchas opciones de personalización.
              <ul class="ma-0">
                <li>No incluyas espacios en el JSON de opciones de la matriz</li>
                <li>Escapa las comillas dobles con una barra invertida <code>\"</code></li>
                <li>Escapa las barras invertidas con una barra invertida <code>\\</code></li>
                <li>Las claves JSON deben ir entre comillas dobles</li>
                <li>Los valores JSON deben ir entre comillas dobles</li>
                <li>Los valores JSON deben ser cadenas</li>
                <li>Los valores JSON deben estar separados por comas</li>
                <li>Debe haber una coma (<code>,</code>) que separe la palabra clave <code>array</code> y el JSON de opciones de la matriz</li>
                <li>Si el JSON de opciones de la matriz no se puede analizar, el marcador de posición se quita del enlace. Abre la consola de desarrollo del navegador para ver exactamente dónde no se puede analizar el JSON.</li>
              </ul>
            </div>
            <p class="ma-0">
              <strong class="text-info">iType<sup>*</sup></strong>
              Qué valores de iType se incluyen en la matriz. OBLIGATORIO (ip, domain, url, email, hash, phone, text)
            </p>
            <p class="ma-0">
              <strong class="text-info">include</strong>
              "all" o "top". "all" = todos los valores del iType especificado. "top" = los valores de nivel superior del iType especificado. El valor predeterminado es "all"
            </p>
            <p class="ma-0">
              <strong class="text-info">sep</strong>
              Separador entre los valores. El valor predeterminado es una coma (",")
            </p>
            <p class="ma-0">
              <strong class="text-info">quote</strong>
              Carácter de comillas para envolver los valores. El valor predeterminado es ninguno ("")
            </p>
            <p class="ma-0">
              <strong>Ejemplos:</strong>
              <br>
              <code>${array,{"iType":"ip"}}</code> = 10.0.0.1,10.0.0.2,10.0.0.3
              <br>
              <code>${array,{"iType":"ip","include":"top","sep":" OR ","quote":"\""}}</code> = "10.0.0.1" OR "10.0.0.2"
              <br>
              <code>${array,{"iType":"domain","include":"all","sep":"|","quote":"'"}}</code> = 'example.com'|'test.org'|'arkime.com'
            </p>
          </dd>
        </dl>

        <h5>Reglas de JSON</h5>
        <p class="mb-0">
          JSON se usa para dar formato a las opciones de fecha y de matriz en los enlaces.
          El JSON debe ser válido y seguir estas reglas:
        </p>
        <ul>
          <li>No incluyas espacios en el JSON de opciones de la matriz</li>
          <li>Escapa las comillas dobles con una barra invertida <code>\"</code></li>
          <li>Escapa las barras invertidas con una barra invertida <code>\\</code></li>
          <li>Las claves JSON deben ir entre comillas dobles</li>
          <li>Los valores JSON deben ir entre comillas dobles</li>
          <li>Los valores JSON deben ser cadenas</li>
          <li>Los valores JSON deben estar separados por comas</li>
          <li>Debe haber una coma (<code>,</code>) que separe la palabra clave <code>array</code> y el JSON de opciones de la matriz</li>
          <li>Si el JSON de opciones de la matriz no se puede analizar, el marcador de posición se quita del enlace. Abre la consola de desarrollo del navegador para ver exactamente dónde no se puede analizar el JSON.</li>
        </ul>

        <h5>Ejemplos</h5>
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
  name: 'Cont3xtHelpEs',
  mixins: [helpPage],
  data () {
    return {
      tabTitles: {
        general: 'General',
        integrations: 'Integraciones',
        overviews: 'Resúmenes',
        linkgroups: 'Grupos de enlaces'
      },
      itypeTip: 'Tipo de indicador (<code>domain</code>, <code>ip</code>, <code>url</code>, <code>email</code>, <code>phone</code>, <code>hash</code> o <code>text</code>)',
      postProcessorTip: 'Consulta <code>cont3xt/descriptions.txt</code> en el <a class="no-decoration" href="https://github.com/arkime/arkime">GitHub de Arkime</a> para más información',
      // one for each of the examples in helpPage.js, in the same order
      exampleDescriptions: [
        'Registros DNS',
        'Matriz de etiquetas de Shodan',
        'Enlace al informe de URL Scan',
        'Tabla de servicios de Censys'
      ]
    };
  }
};
</script>
