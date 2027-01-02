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
        Acerca de
      </h3>
      <p class="lead">
        <strong>
          Arkime es un sistema de código abierto y a gran escala para la captura completa de paquetes,
          su indexación y su almacenamiento en base de datos.
        </strong>
      </p>
      <p class="lead">
        Arkime complementa tu infraestructura de seguridad actual almacenando e
        indexando el tráfico de red en el formato PCAP estándar, y a la vez ofrece
        un acceso indexado rápido. Arkime está construido con una interfaz intuitiva que
        reduce el tiempo de análisis de los incidentes sospechosos.
        Arkime no pretende reemplazar a los sistemas de detección de intrusos (IDS), sino trabajar con ellos para ofrecer una imagen más completa del tráfico de red.
      </p>

      <hr>

      <!-- LINKS -->
      <h3 id="links">
        <v-icon icon="mdi-link" />&nbsp;
        Enlaces
      </h3>
      <v-row>
        <v-col
          cols="12"
          sm="12">
          <a href="https://arkime.com"><v-icon
            icon="mdi-home"
            class="mr-1" />Sitio de Arkime</a> |
          <a href="https://arkime.com/faq"><v-icon
            icon="mdi-frequently-asked-questions"
            class="mr-1" />Preguntas frecuentes</a> |
          <a href="https://arkime.com/learn"><v-icon
            icon="mdi-book-open-variant"
            class="mr-1" />Documentación</a> |
          <a href="https://github.com/arkime/arkime"><v-icon
            icon="mdi-github"
            class="mr-1" />GitHub</a> |
          <a href="https://slackinvite.arkime.com/"><v-icon
            icon="mdi-slack"
            class="mr-1" />Únete a nosotros en Slack</a> |
          <a href="https://arkime.com/sponsor"><v-icon
            icon="mdi-heart-outline"
            class="mr-1" />Patrocina Arkime</a>
        </v-col>
      </v-row>

      <hr>

      <!-- CREDITS -->
      <h3 id="credits">
        <v-icon icon="mdi-license" />&nbsp;
        Créditos
      </h3>
      <p>
        Arkime se distribuye bajo la
        <a href="https://github.com/arkime/arkime/blob/main/LICENSE">Apache License 2.0</a>
        y se apoya en muchos otros proyectos de código abierto.
        Sus licencias aparecen en los
        <a :href="`${releaseDownloadUrl}/NOTICE.txt`">avisos de terceros</a>
        y en la
        <a :href="`${releaseDownloadUrl}/arkime-sbom.cdx.json`">lista de materiales de software</a>
        de esta versión (<a :href="releaseUrl">{{ releaseTag }}</a>).
      </p>
      <p>
        La pestaña Shark de la sesión ejecuta tshark, de <a href="https://www.wireshark.org">Wireshark</a>,
        un programa independiente con licencia GPL-2.0-or-later.
        Arkime no se enlaza con tshark.
        Los paquetes de Arkime (rpm, deb, apk, pkg, ...) no lo incluyen; proviene del sistema operativo o del paquete opcional
        tshark-arkime, que el proyecto Arkime compila a partir del código fuente de Wireshark sin modificar.
        Las imágenes de Docker de Arkime incluyen tshark-arkime.
        Wireshark es una marca registrada de la Wireshark Foundation, y Arkime no está afiliado a ella.
      </p>
      <p v-if="tshark.admin && tshark.path">
        <v-icon
          icon="mdi-check-circle"
          color="success" />
        Este visor ejecuta tshark {{ tshark.version }} desde <code>{{ tshark.path }}</code>.
        Arkime acepta tshark {{ tsharkMinText }}; las versiones anteriores se omiten porque les faltan correcciones de seguridad.
      </p>
      <v-alert
        v-else-if="tshark.admin"
        type="warning"
        variant="tonal"
        density="compact"
        class="mb-4">
        <strong>No se encontró un tshark utilizable, así que la pestaña Shark está oculta.</strong>
        Instala tshark {{ tsharkMinText }}, por ejemplo con el paquete tshark-arkime, que lo coloca en
        <code>/opt/arkime/bin/tshark</code>.
        Si está en otro lugar, establece
        <a href="https://arkime.com/settings#tsharkPath"><code>tsharkPath</code></a>
        en la configuración del visor con su ubicación y luego reinicia el visor.
        <div v-if="tshark.searched?.length">
          Se buscó en: <code>{{ tshark.searched.join(', ') }}</code>
        </div>
        <div
          v-for="reason in tshark.skipped"
          :key="reason">
          Se omitió {{ reason }}
        </div>
      </v-alert>
      <p>
        La pestaña Paquetes puede abrir paquetes en <a href="https://github.com/gchq/CyberChef">CyberChef</a>,
        que se incluye con Arkime y tiene licencia Apache License 2.0.
      </p>
      <p>
        Otros nombres de productos, como Suricata, Zeek, OpenSearch, Elasticsearch, ClickHouse, PostgreSQL y SQLite,
        pueden ser marcas de sus respectivos propietarios, y su uso no implica afiliación ni respaldo.
      </p>

      <hr>

      <!-- NAVIGATION -->
      <h3 id="navigation">
        <v-icon icon="mdi-compass-outline" />&nbsp;
        Navegación
      </h3>
      <p>
        La barra de navegación en la parte superior de cada página enlaza a las páginas Arkime, Sesiones, Vista SPI, Gráfico SPI,
        Búsqueda, Detecciones y Featherprint.
        Las demás páginas están en el menú Sistema, el último después de estos enlaces, y en el menú de usuario, en el lado derecho de la barra.
        Algunos elementos solo aparecen cuando tienes acceso a ellos:
        Búsqueda requiere el permiso de búsqueda en paquetes, Detecciones, Featherprint, Archivos y Estadísticas se pueden ocultar por usuario,
        y Subir solo aparece cuando el administrador configuró un comando de carga y tienes un rol de carga.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-help-circle" /> Ayuda</dt>
        <dd>El logotipo del búho y el botón de ayuda abren esta página de ayuda en la sección correspondiente a la página en la que estás.</dd>
        <dt>Sistema</dt>
        <dd>
          El menú Sistema contiene las páginas Archivos, Estadísticas y Subir,
          y, bajo Administración, las páginas Usuarios, Roles, Banner, Base de datos, Featherprint y Ver configuración.
          Solo aparece si puedes usar al menos una de ellas.
          Consulta la <a
            href="help#admin"
            class="no-decoration">sección Administración</a>.
        </dd>
        <dt>Versión</dt>
        <dd>Pasa el cursor para ver la información de compilación y comprobar si hay una versión más reciente de Arkime disponible.</dd>
        <dt><v-icon icon="mdi-account-circle" /> Menú de usuario</dt>
        <dd>Contiene las páginas Configuración e Historial y el selector de idioma, que cambia el idioma de la interfaz de usuario. La elección de idioma se guarda en este navegador.</dd>
        <dt><v-icon icon="mdi-information" /> Información de la aplicación</dt>
        <dd>Su color indica la salud de la base de datos. Pasa el cursor para ver tu usuario y la versión y el estado de la base de datos.</dd>
        <dt><v-icon icon="mdi-chevron-up-circle" /> Barras de herramientas</dt>
        <dd>Oculta (o muestra) la barra de búsqueda, las barras de herramientas, el gráfico y el mapa de la página actual para darte más espacio.</dd>
        <dt>Pie de página</dt>
        <dd>Muestra cuánto tardó la consulta más lenta de la última búsqueda o actualización. Haz clic en él para ver el tiempo de cada consulta.</dd>
        <dt><v-icon icon="mdi-lightbulb-on-outline" /> Notas de ayuda</dt>
        <dd>
          Una tarjeta en la esquina inferior izquierda con consejos sobre la página en la que estás y enlaces a esta página.
          Usa las flechas para recorrer los consejos.
          <v-icon icon="mdi-close" /> los oculta hasta la próxima carga de la página,
          "Descartar" no vuelve a mostrar ese mensaje y "Descartar todo" no vuelve a mostrar ninguno.
        </dd>
      </dl>

      <hr>

      <!-- SEARCH BAR -->
      <h3 id="search">
        <v-icon icon="mdi-magnify" />&nbsp;
        Barra de búsqueda
      </h3>
      <div>
        <p>
          Las páginas Arkime, Sesiones, Vista SPI, Gráfico SPI y Búsqueda comparten una barra de búsqueda en la parte superior de la página.
          Arkime usa un lenguaje de consulta sencillo para construir búsquedas, que se describe a continuación.
          Otras páginas tienen sus propios cuadros de filtro.
        </p>
        <h6 id="searchControls">
          <v-icon icon="mdi-magnify" />&nbsp;
          Controles de la barra de búsqueda
        </h6>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-magnify" /> Expresión de búsqueda</dt>
          <dd>
            Escribe tu consulta y presiona Enter o haz clic en "Buscar".
            Mientras escribes, aparecen sugerencias de nombres de campos (los campos que usaste recientemente aparecen primero, marcados con <v-icon icon="mdi-history" />),
            operadores, valores de la base de datos (después de dos caracteres), <code>EXISTS!</code>, códigos de país, nombres de vistas y <code>$shortcuts</code>.
            Las flechas Arriba y Abajo recorren las sugerencias, Tab o Enter elige una y Esc cierra la lista.
          </dd>
          <dt><v-icon icon="mdi-arrow-expand" /> Expandir</dt>
          <dd>Abre un área de texto grande para editar una expresión de búsqueda larga.</dd>
          <dt><v-icon icon="mdi-content-save" /> Guardar</dt>
          <dd>Guarda la expresión de búsqueda como una nueva <a href="help#views">vista</a>.</dd>
          <dt><v-icon icon="mdi-close" /> Limpiar</dt>
          <dd>Borra la expresión de búsqueda.</dd>
          <dt><v-icon icon="mdi-clock-outline" /> Rango de tiempo</dt>
          <dd>Abre los controles de tiempo. Consulta <a href="help#timebounding">Rango de tiempo</a>.</dd>
          <dt><v-icon icon="mdi-database" /> Clústeres</dt>
          <dd>Solo en un multivisor. Elige en qué clústeres buscar. La página Búsqueda solo puede buscar en un clúster a la vez.</dd>
          <dt><v-icon icon="mdi-eye" /> Vistas</dt>
          <dd>Aplica, crea y edita vistas. Consulta <a href="help#views">Vistas</a>.</dd>
          <dt><v-icon icon="mdi-menu-down" /> Acciones</dt>
          <dd>Solo en la página Sesiones. Exporta, etiqueta, elimina o envía sesiones. Consulta <a href="help#actions">Acciones</a>.</dd>
          <dt><v-icon icon="mdi-cog" /> Visualizaciones</dt>
          <dd>
            Solo en Sesiones y Vista SPI.
            "Fijar gráfico y mapa" mantiene el gráfico y el mapa (y en Sesiones, los encabezados de columna) en la parte superior de la página mientras te desplazas.
            "Ocultar gráfico y mapa" deja de obtenerlos, lo que acelera las consultas grandes.
            Si el rango de tiempo es más largo que aquel para el que tu clúster obtiene gráficos de forma predeterminada, el botón se convierte en "Obtener Datos de Visualización",
            que obtiene el gráfico para esta consulta, para esta sesión del navegador o siempre en este navegador.
          </dd>
        </dl>
        <h6 id="basic">
          <v-icon icon="mdi-magnify" />&nbsp;
          Consulta básica
        </h6>
        <p>
          Las búsquedas se hacen con nombres de campos, operadores y valores.
          A esto a veces también se le llama expresión de búsqueda (p. ej., <code>ip.src == 1.2.3.4</code>).
        </p>
        <dl class="dl-horizontal">
          <dt>Campos</dt>
          <dd>
            Consulta la <a
              href="help#fields"
              class="no-decoration">tabla de abajo</a> para ver la lista de todos los campos y operadores admitidos.
          </dd>
          <dt>Agrupación</dt>
          <dd>Puedes usar paréntesis para agrupar términos de búsqueda (p. ej., <code>field1==value1 &amp;&amp; (field2==value2 || field3==value3)</code>).</dd>
          <dt>Operadores lógicos</dt>
          <dd>Combina términos de búsqueda con AND (&amp;&amp;) y OR (||). Niega un término o un grupo con <code>!</code> (p. ej., <code>!(ip.dst == 10.0.0.0/8)</code>).</dd>
          <dt>Consultas con listas OR</dt>
          <dd>Busca CUALQUIERA de los valores listados en un campo usando corchetes y valores separados por comas (p. ej., <code>field==[value1,value2,value3]</code>).</dd>
          <dt>Consultas con listas AND</dt>
          <dd>Busca TODOS los valores listados en un campo usando corchetes invertidos (p. ej., <code>field==]value1,value2,value3[</code>).</dd>
        </dl>
      </div>
      <div>
        <h6 id="timebounding">
          <v-icon icon="mdi-clock-outline" />&nbsp;
          Rango de tiempo
        </h6>
        <p>
          Todas las consultas requieren una hora de inicio y una de fin.
          Haz clic en el botón de tiempo ( <v-icon icon="mdi-clock-outline" /> ), que muestra el rango actual, por ejemplo "Última hora", para abrir los controles de tiempo:
        </p>
        <dl class="dl-horizontal">
          <dt>Preajustes</dt>
          <dd>
            Rangos relativos desde 15 minutos hasta 1 año, además de "Todos (con precaución)".
            Al elegir uno se busca de inmediato, y un rango relativo se recalcula en cada nueva búsqueda.
            Los preajustes más largos que tu límite de tiempo de consulta no se muestran.
          </dd>
          <dt>Inicio / Fin</dt>
          <dd>
            Ingresa una hora exacta como <code>YYYY/MM/DD HH:mm:ss</code>, o usa los selectores de calendario y de hora.
            Se aceptan horas en formato ISO 8601 y una zona horaria al final (<code>Z</code>, <code>+02:00</code>, <code>EDT</code>, <code>America/New_York</code>).
            Los botones <v-icon icon="mdi-skip-previous" /> y <v-icon icon="mdi-skip-next" /> saltan al inicio o al final de un día.
            Las horas exactas se aplican cuando haces clic en "Buscar".
          </dd>
          <dt>Límites</dt>
          <dd>Cómo se comparan las sesiones con el rango de tiempo; ver más abajo.</dd>
          <dt>Intervalo</dt>
          <dd>
            Cuánto tiempo representa cada barra o punto de los gráficos: Auto, Segundos, Minutos, Horas, Días o Semanas.
            Auto elige el tamaño del intervalo según el rango de tiempo.
          </dd>
        </dl>
        <p>
          Como cada sesión tiene una marca de tiempo del primer paquete, del último paquete y de la base de datos, Arkime
          permite elegir cómo selecciona las sesiones:
        </p>
        <dl class="dl-horizontal">
          <dt>Primer Paquete</dt>
          <dd>La marca de tiempo del primer paquete recibido de la sesión.</dd>
          <dt>Último Paquete</dt>
          <dd>La marca de tiempo del último paquete recibido de la sesión. Es el valor predeterminado.</dd>
          <dt>Limitado</dt>
          <dd>Las marcas de tiempo del primer y del último paquete de la sesión deben estar dentro de la ventana de tiempo.</dd>
          <dt>Superposiciones de Sesión</dt>
          <dd>La marca de tiempo del primer paquete debe ser anterior al final de la ventana de tiempo Y la marca de tiempo del último paquete debe ser posterior al inicio de la ventana de tiempo.</dd>
          <dt>Base de Datos</dt>
          <dd>La marca de tiempo en que la sesión se escribió en la base de datos.  Puede ser hasta varios minutos DESPUÉS de que se recibió el último paquete.</dd>
        </dl>
      </div>
      <div>
        <h6 id="stringSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Búsqueda de cadenas
        </h6>
        <p>
          En Arkime, los campos de cadena son especiales porque se pueden buscar de varias maneras.
          Cuando los campos se indexan, sus mayúsculas y minúsculas pueden normalizarse o no, lo cual se documenta en la
          <a
            href="help#fields"
            class="no-decoration">tabla de campos de abajo</a>.
          Los tipos de búsqueda de cadenas son:
        </p>
        <dl class="dl-horizontal">
          <dt>Comodín</dt>
          <dd>
            Si aparece un <code>*</code> en una expresión, se asume que se está usando
            una coincidencia con comodines. Los comodines admitidos son <code>*</code>, que
            coincide con cualquier secuencia de caracteres (incluida la vacía), y
            <code>?</code>, que coincide con cualquier carácter individual. La consulta con comodines
            se ejecuta sobre las cadenas de texto completas, después de normalizar mayúsculas y minúsculas si
            está habilitado para el campo. Por ejemplo,
            <code>http.uri == "www.f*k.com"</code> capturará una cadena http.uri
            que contenga www.fork.com o www.frack.com.
          </dd>
          <dt>Regex</dt>
          <dd>
            Una consulta regex debe ir entre barras diagonales y siempre estará
            anclada. Esto significa que casi siempre querrás incluir un
            <code>.*</code> al inicio y al final de tu consulta regex. La consulta regex
            se ejecuta sobre las cadenas de texto completas, después de normalizar mayúsculas y minúsculas (si está habilitado) para el campo.
            Por ejemplo, <code>http.uri == /.*www\.f.*k\.com.*/</code>. Usa la
            implementación de regex de Lucene, que no admite la mayoría de las funciones de PCRE.
            Consulta la guía de <a href="https://www.elastic.co/guide/en/elasticsearch/reference/current/regexp-syntax.html">sintaxis de expresiones regulares</a> de ES.
          </dd>
          <dt>Listas OR</dt>
          <dd>
            En Arkime, las listas OR se usan como una forma abreviada de hacer varias consultas OR.
            Una lista que contenga cadenas con comodines o regex se procesará como comodines/regex.
            Por ejemplo, en lugar de <code>(protocols == http || protocols == s*)</code> usa <code>protocols == [http,s*]</code>.
            Esta consulta buscará todas las sesiones en las que el campo protocols contenga el valor exacto 'http' O valores que empiecen con 's'.
            Usar una lista OR muchas veces puede ser más rápido de procesar para el sistema que usar <code>||</code>.
          </dd>
          <dt>Listas AND</dt>
          <dd>
            En Arkime, las listas AND se usan como una forma abreviada de hacer varias consultas AND.
            Una lista que contenga cadenas con comodines o regex se procesará como comodines/regex.
            Por ejemplo, en lugar de <code>(protocols == http &amp;&amp; protocols == s*)</code> usa <code>protocols == ]http,s*[</code>.
            Esta consulta buscará todas las sesiones en las que el campo protocols contenga tanto el valor exacto 'http' COMO un valor que empiece con 's'.
            Usar una lista AND muchas veces puede ser más rápido de procesar para el sistema que usar <code>&amp;&amp;</code>.
          </dd>
        </dl>
        <h6 id="ipSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Búsqueda de IP
        </h6>
        <p>
          La búsqueda de IP es muy flexible y se puede hacer con la dirección IP
          completa, una dirección IP parcial o la notación CIDR. En los campos
          que incluyen un número de puerto, es posible agregar después de cualquiera de las
          representaciones de IP dos puntos (ip4) o un punto (ip6) y luego el número de puerto para afinar más la consulta. Los puertos también
          son elementos de búsqueda de primera clase y se pueden buscar directamente. Por ejemplo:
          <code>ip == 1.2.3.0/24:80</code>. Esta consulta buscará todas las sesiones que contengan una dirección IP dentro del rango CIDR 1.2.3.0/24 y que además usen el puerto 80 durante la sesión.
          Una búsqueda de IP también se puede hacer con una lista de IP en representaciones mixtas; se admiten tanto listas OR como listas AND: <code>ip == [1.2.3.4,5.6.7.8,1.3.0.0/16]</code>
          Si solo quieres encontrar tráfico ipv4 o ipv6, puedes buscar usando esos tokens: <code>ip.src == ipv6</code>
        </p>
        <h6 id="numericSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Búsqueda numérica
        </h6>
        <p>
          Los campos numéricos admiten operadores de rango simples además de los tipos de consulta predeterminados igual
          y no igual. Por ejemplo, para mostrar los eventos con menos de 10000 bytes transferidos,
          usa esta consulta: <code>bytes &lt;= 10000</code>.
          Los campos numéricos también admiten listas OR y listas AND. Por ejemplo, <code>port == [80,443,23]</code>
        </p>
        <h6 id="dateSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Búsqueda de fechas
        </h6>
        <p>
          Los campos de fecha admiten operadores de rango simples además de los predeterminados igual
          y no igual. Por ejemplo: <code>starttime == "2004/07/31 05:33:41"</code>.
          También admiten listas OR y listas AND para consultas OR/AND sencillas. Por ejemplo:
          <code>stoptime == ["2004/07/31 05:33:41","2004/07/31 06:33:41"]</code>.
          Sin embargo, normalmente es mucho más fácil usar los controles de
          <a
            href="help#timebounding"
            class="no-decoration">rango de tiempo</a>
          de la barra de búsqueda.
          <strong>IMPORTANTE</strong>: usar starttime o stoptime <strong>NO</strong>
          cambia el <a
            href="help#timebounding"
            class="no-decoration">rango de tiempo</a>
          general de la consulta.
          Por último, se admiten fechas relativas y un ajuste opcional usando la
          sintaxis de Splunk:
        </p>
        <ul>
          <li>
            Empieza la cadena con un signo más (+) o menos (-) para indicar el desplazamiento respecto a
            la hora actual.
          </li>
          <li>
            Define la cantidad de tiempo con un número y una unidad.
            Las unidades de tiempo admitidas son:
            <ul>
              <li>
                <strong>segundo:</strong> s, sec, secs, second, seconds
              </li>
              <li>
                <strong>minuto:</strong> m, min, minute, minutes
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
                <strong>mes:</strong> mon, month, months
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
        <h6 id="fieldExistsSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Búsqueda de existencia de campo
        </h6>
        <p>
          Es posible comprobar si un campo está definido o no en la sesión
          usando el valor de comparación especial <code>field == EXISTS!</code> O su negación: <code>field != EXISTS!</code>.
          Por ejemplo, para verificar que un certificado no tiene un nombre común del emisor, pero sí
          tiene un nombre de organización del emisor, se podría usar la siguiente consulta:
          <code>cert.issuer.cn != EXISTS! &amp;&amp; cert.issuer.on == EXISTS!</code>
        </p>
        <h6 id="shortcutSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Accesos directos
        </h6>
        <p>
          Un acceso directo es una lista de valores con nombre, por ejemplo una lista de IP, que puedes usar en lugar de un valor en una búsqueda:
          <code>ip.src == $MY_IPS</code>. Escribe <code>$</code> en la barra de búsqueda para ver los accesos directos que puedes usar.
          Un acceso directo que no existe es un error.
          Los accesos directos se crean y se comparten en <a href="help#settings">Configuración</a>.
        </p>
        <h6 id="examples">
          <v-icon icon="mdi-magnify" />&nbsp;
          Ejemplos
        </h6>
        <div class="mt-2">
          Encuentra todas las sesiones relacionadas con Rusia (RU) o China (CN) que
          usan el puerto 80 y además un nombre de host que contiene "com":
          <pre>(country == RU || country == CN) &amp;&amp; port == 80 &amp;&amp; host == *com</pre>
        </div>
        <div class="mt-2">
          Encuentra todas las sesiones de tipo "text/plain", relacionadas con Canadá (CA) y
          que contienen menos de 20 paquetes:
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
        La página Arkime es un panel: una cuadrícula de widgets, cada uno de los cuales grafica la búsqueda y el rango de tiempo actuales.
        Cada widget busca la expresión de la barra de búsqueda, más el filtro del panel, más el filtro o la vista propios del widget.
        Para que el visor se abra en esta página en lugar de Sesiones, establece Página de inicio en Arkime en
        <a href="help#settings">Configuración</a>.
      </p>
      <p>
        <em>
          <strong>Nota:</strong>
          Los paneles solo pueden buscar en una cantidad limitada de tiempo a la vez (7 días, a menos que tu administrador haya cambiado
          <code>dashboardMaxQueryDays</code>). Con un rango de tiempo más largo, o con Todos, los widgets no se cargan y una advertencia explica por qué.
        </em>
      </p>
      <div>
        <h6 id="dashboards">
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Paneles
        </h6>
        <p>
          Arkime incluye paneles integrados: Vista general, Conexiones, uno por cada protocolo,
          y Certificados, Bases de datos, Archivos, Hosts, Multidifusión, OT, Enrutamiento, Seguridad, Software y Túneles en la carpeta Análisis.
          Los complementos como Suricata y Zeek Intel agregan los suyos una vez que existen sus campos.
          Los paneles integrados no se pueden modificar, pero puedes guardar una copia y modificarla.
          Los administradores pueden agregar más colocando archivos <code>*.dashboard.json</code> exportados en el directorio <code>dashboardsDir</code>.
        </p>
        <p>
          La página abre el panel indicado en la URL (<code>?dashboard=&lt;id&gt;</code>),
          si no, tu panel predeterminado, y si no, Vista general.
          Marca un panel con la estrella en el menú de paneles para convertirlo en tu predeterminado.
        </p>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-palette" /> Paleta</dt>
          <dd>Elige la paleta de colores que usan los gráficos.</dd>
          <dt><v-icon icon="mdi-plus" /> Agregar widget</dt>
          <dd>Agrega un widget y abre el editor de widgets.</dd>
          <dt><v-icon icon="mdi-content-save" /> Paneles</dt>
          <dd>
            Lista los paneles integrados y guardados (agrupados en carpetas) y carga uno al hacer clic en él.
            Desde aquí también puedes empezar un panel nuevo, guardar el actual (o guardarlo como un panel nuevo),
            importar o exportar un panel como JSON, exportar todos los gráficos como PNG, guardar el panel como PDF con el cuadro de diálogo de impresión del navegador,
            establecer tu predeterminado (<v-icon icon="mdi-star-outline" />) y editar o eliminar tus propios paneles.
            Los paneles se pueden compartir con roles y usuarios, cada uno con acceso de lectura o de edición, y organizar en carpetas.
          </dd>
          <dt><v-icon icon="mdi-cog" /> Ajustes</dt>
          <dd>
            Ajustes del panel. El filtro del panel es una expresión de búsqueda que se agrega a cada widget de este panel.
            Cuando está definido, lo muestra un chip <v-icon icon="mdi-filter-outline" />.
          </dd>
          <dt><v-icon icon="mdi-tune-variant" /> Controles</dt>
          <dd>Muestra los valores elegidos en los controles de filtro del panel. Su <v-icon icon="mdi-close" /> los borra.</dd>
          <dt><v-icon icon="mdi-cancel" /> Cancelar</dt>
          <dd>Cancela la carga. Los widgets que no terminaron se pueden recargar después con "Reintentar todos los fallidos".</dd>
          <dt><v-icon icon="mdi-refresh-auto" /> Actualización automática</dt>
          <dd>Recarga todos los widgets con un temporizador, de 30 segundos a 1 hora. Se omite mientras la página está oculta.</dd>
        </dl>
        <p>
          Tus paneles, y los que se compartieron contigo, también se pueden renombrar, volver a compartir, reordenar y eliminar en
          <a href="help#settings">Configuración</a>.
        </p>
        <h6 id="widgets">
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Widgets
        </h6>
        <ul>
          <li>Arrastra un widget desde <v-icon icon="mdi-drag-vertical" /> para moverlo, y arrastra su borde derecho o inferior para cambiar su tamaño (de 1 a 4 columnas de ancho y de 1 a 8 filas de alto).</li>
          <li>Haz clic en el título de un widget para abrir el mismo gráfico en Gráfico SPI, o las mismas sesiones en la página Sesiones.</li>
          <li><v-icon icon="mdi-information-outline" /> muestra cómo está configurado el widget.</li>
          <li>
            El menú <v-icon icon="mdi-dots-vertical" /> edita el widget, lo abre en Gráfico SPI o en Sesiones, lo guarda como un
            <a href="help#savedGraphs">gráfico guardado de Gráfico SPI</a>, lo descarga como PNG o CSV, muestra cuánto tardó su consulta o lo elimina.
          </li>
          <li>Haz clic en un valor de un gráfico para abrir el <a href="help#valueMenu">menú de valor</a>. Arrastra sobre una línea de tiempo para cambiar el rango de tiempo.</li>
        </ul>
        <p>
          Los widgets de gráficos son los mismos que los <a href="help#spigraphTypes">tipos de gráfico de Gráfico SPI</a>
          (con Tabla dividida en Tabla (únicos) y Tabla (intersección)).
          Estos widgets solo existen en los paneles:
        </p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Mapa</dt>
          <dd>El mapa del mundo, con los países sombreados según las sesiones o cualquier métrica.</dd>
          <dt>Métrica</dt>
          <dd>Un número grande para la búsqueda, o uno por cada valor principal de un campo, con una línea de tendencia opcional y una comparación con el día o la semana anterior.</dd>
          <dt>Indicador</dt>
          <dd>Una métrica dibujada como un indicador, con niveles de advertencia y crítico.</dd>
          <dt>Lista de sesiones</dt>
          <dd>Las sesiones coincidentes en una tabla compacta, con las columnas, el orden y el número de filas que elijas.</dd>
          <dt>Estadísticas de captura</dt>
          <dd>Las estadísticas actuales de los nodos de captura.</dd>
          <dt>Información de Tiempo</dt>
          <dd>El rango de tiempo y los límites de la búsqueda.</dd>
          <dt>Markdown</dt>
          <dd>Notas, con encabezados, negritas, cursivas, código, listas y enlaces.</dd>
          <dt>Paneles</dt>
          <dd>Enlaces a otros paneles.</dd>
          <dt>Control de filtro</dt>
          <dd>Te permite elegir valores con los cuales filtrar el panel; ver más abajo.</dd>
        </dl>
        <p>
          El editor de widgets establece el título del widget, la vista (tipo), el campo o los campos y, según el tipo,
          la métrica y cómo se agrega (suma, promedio, mín, máx, conteo de únicos, mediana o el percentil 90, 95 o 99),
          un segundo campo por el cual dividir, barras apiladas o agrupadas, la orientación, ejes lineales, logarítmicos o porcentuales,
          una comparación con el día o la semana anterior, niveles de advertencia y crítico, intervalos numéricos, cuántos valores mostrar y en qué orden,
          el tamaño del widget y un filtro o una vista propios. También puede partir de un gráfico guardado de Gráfico SPI.
        </p>
        <h6 id="dashboardVariables">
          <v-icon icon="mdi-tune-variant" />&nbsp;
          Controles de filtro &amp; variables
        </h6>
        <p>
          Un widget de control de filtro es una lista de los valores principales de un campo (con sus recuentos de sesiones), un control deslizante de rango de un campo numérico
          o un cuadro de texto (se permiten comodines <code>*</code>).
          Los valores que eliges filtran todos los widgets, o solo establecen una variable.
          Usa una variable como <code>${name}</code> en el título o el filtro de un widget, o en el filtro del panel, y se reemplaza por los valores elegidos.
          Si no hay nada elegido, un título muestra "Todos" y la parte de un filtro que usa la variable se omite.
          Las elecciones se conservan en la URL, así que un panel filtrado se puede compartir como un enlace.
          Hacer clic en un valor de un gráfico también puede ofrecer "Filtrar el panel por esto".
        </p>
      </div>

      <hr>

      <!-- SESSIONS -->
      <h3 id="sessions">
        <v-icon icon="mdi-swap-horizontal" />&nbsp;
        Sesiones
      </h3>
      <p>
        La página Sesiones de Arkime es donde un analista encontrará la mayor parte de los detalles sobre
        las sesiones que se investigan. Ingresa una búsqueda en la <a href="help#search">barra de búsqueda</a>
        y luego abre una sesión para ver sus metadatos y paquetes.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-swap-horizontal" />&nbsp;
          Paginación
        </h6>
        <p>
          Los controles de paginación debajo de la barra de búsqueda recorren las sesiones devueltas, de 10 a 1,000 por página (50 de forma predeterminada).
          Pasa el cursor sobre el texto "Mostrando ... entradas" para ver cuántas sesiones se buscaron en total.
        </p>
        <h6 id="views">
          <v-icon icon="mdi-eye" />&nbsp;
          Vistas
        </h6>
        <p>
          Una "Vista" es una expresión de búsqueda que se agrega a las consultas existentes.
          Limita el conjunto de sesiones y es análoga a una vista de base de datos.
          Las vistas deben usarse para las consultas de búsqueda comunes que un analista ejecuta con regularidad.
          Una vista se puede compartir con otros usuarios y roles.
        </p>
        <p>
          Un usuario puede guardar la configuración actual de columnas de Sesiones junto con una vista.
          Si una vista se guarda con una configuración de columnas, al aplicar la vista
          también se actualizan las columnas de la tabla de Sesiones.
        </p>
        <p>
          Además, un usuario puede guardar fácilmente una expresión de búsqueda como vista haciendo clic en el botón de
          guardar ( <v-icon icon="mdi-content-save" /> ) a la derecha del campo de la expresión de búsqueda.
        </p>
        <div class="mt-2">
          Para ver tus vistas, haz clic en el botón del ojo
          ( <v-icon icon="mdi-eye" /> ). Este menú permite a un analista:
          <ul>
            <li>
              Aplicar una vista haciendo clic en su nombre. Esto superpone la vista a la consulta actual y ejecuta una búsqueda.
              Si las columnas de la tabla de Sesiones se guardaron con la vista, las columnas de la tabla se actualizan.
              Haz clic en "Ninguno" para dejar de usar una vista. Las vistas compartidas están marcadas con <v-icon icon="mdi-share-all" />.
            </li>
            <li>
              Hacer clic en "Nueva Vista" ( <v-icon icon="mdi-plus-circle" /> ) para agregar la consulta actual como una vista nueva.
            </li>
            <li>
              Actualizar una vista haciendo clic en el botón de editar.
              ( <v-icon icon="mdi-pencil-box" /> )
              Solo el creador de la vista o un administrador puede editarla o eliminarla.
            </li>
            <li>
              Eliminar una vista haciendo clic en el botón de eliminar.
              ( <v-icon icon="mdi-trash-can-outline" /> )
            </li>
            <li>
              Colocar la expresión de búsqueda de la vista en el campo de la expresión de búsqueda
              haciendo clic en el botón de aplicar expresión. ( <v-icon
                icon="mdi-share"
                class="mdi-flip-h" /> )
              Nota: esto no ejecuta una búsqueda.
            </li>
            <li>
              Aplicar la configuración de columnas de esta vista a la tabla de sesiones haciendo clic en
              el botón de aplicar columnas. ( <v-icon icon="mdi-view-column" /> )
              Nota: esto ejecutará una búsqueda y actualizará las columnas de la tabla de sesiones.
            </li>
          </ul>
        </div>
        <h6 id="actions">
          <v-icon icon="mdi-menu-down" />&nbsp;
          Acciones
        </h6>
        <div>
          El botón de acciones ( <v-icon icon="mdi-menu-down" /> ) junto a la barra de búsqueda contiene:
          <ol>
            <li>Exportar PCAP o Exportar PCAPNG de los paquetes de las sesiones. PCAPNG conserva todas las interfaces y tipos de enlace; un PCAP que mezclaría tipos de enlace se rechaza.</li>
            <li>Exportar CSV de los campos de las sesiones.</li>
            <li>Añadir Etiquetas o Quitar Etiquetas. Las sesiones etiquetadas se pueden encontrar después con <code>tags == "blah"</code>.</li>
            <li>Eliminar Datos, que limpia los paquetes y/o elimina los datos SPI (si tienes privilegios de eliminación de datos).</li>
            <li>Enviar las sesiones a otro clúster de Arkime para un análisis más profundo (un elemento por cada clúster configurado).</li>
            <li>Exportar Intersección, que cuenta las combinaciones únicas de varios campos y abre los resultados en una pestaña nueva.</li>
            <li>Crear Consulta Periódica, que abre la pestaña Consultas periódicas de la página Búsqueda en una pestaña nueva.</li>
          </ol>
          Las acciones de exportar, etiquetar, eliminar y enviar se pueden aplicar a las sesiones que se han abierto,
          a las sesiones visibles en la página actual o a todas las sesiones que coinciden con la búsqueda.
          También pueden incluir los demás segmentos de las sesiones largas que se dividieron en segmentos vinculados.
        </div>
        <h6 id="visualizations">
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Visualizaciones
        </h6>
        <div>
          Las páginas Sesiones y Vista SPI muestran un gráfico de línea de tiempo de la búsqueda encima de los resultados.
          Pasa el cursor sobre el gráfico para mostrar sus controles:
          <ul>
            <li>
              Ver por Sesiones o por los Filtros de datos de línea de tiempo elegidos en <a href="help#settings">Configuración</a>
              (Paquetes, Bytes y Bytes de datos de forma predeterminada).
              Paquetes, Bytes y Bytes de datos muestran el origen y el destino en colores distintos.
            </li>
            <li>Líneas o Barras, en escala Lineal o Logarítmico.</li>
            <li>
              Haz clic y arrastra sobre el gráfico para profundizar en ese periodo.
              Nota: esto ejecuta una nueva consulta.
            </li>
            <li>
              <v-icon icon="mdi-magnify-plus" /> y <v-icon icon="mdi-magnify-minus" /> acercan y alejan,
              y <v-icon icon="mdi-chevron-left" /> y <v-icon icon="mdi-chevron-right" /> retroceden y avanzan en el tiempo
              la cantidad elegida en el menú desplegable. Nota: estos ejecutan una nueva consulta.
            </li>
            <li>
              "Reinicios de Captura" dibuja una línea discontinua cada vez que se inició un nodo de captura,
              durante aproximadamente los últimos 10 días.
              Usa este indicador para evitar suposiciones incorrectas sobre las sesiones:
              cuando un proceso de captura se reinicia, se pierde el conocimiento del estado
              de los protocolos y los recuentos de segmentos se reinician.
            </li>
            <li>"Abarcando" cuenta cada sesión en todos los intervalos de tiempo que abarca, en lugar de en uno solo.</li>
            <li>Una línea discontinua marca la hora actual, y el horario laboral aparece sombreado si tu administrador lo configuró.</li>
          </ul>
          Haz clic en <v-icon icon="mdi-earth" /> para abrir el mapa del mundo con los países de las sesiones.
          Alterna los países de origen (S), de destino (D) y XFF, expándelo con <v-icon icon="mdi-arrow-expand" /> para ver los 10 principales,
          y acerca o aleja con los botones o con la rueda del mouse. Haz clic en un país para agregarlo a la búsqueda.
        </div>
        <h6 id="sessionsTable">
          <v-icon icon="mdi-table" />&nbsp;
          Tabla de sesiones
        </h6>
        <p>
          El botón de opciones de la tabla ( <v-icon icon="mdi-table-cog" /> ) en el encabezado de la primera columna puede:
        </p>
        <ul>
          <li>Abrir todas las sesiones visibles (hasta 50) o cerrar todas las sesiones abiertas.</li>
          <li>Ajustar la tabla a la ventana.</li>
          <li>Alternar las columnas visibles ( <v-icon icon="mdi-view-column" /> ), con un cuadro de búsqueda para encontrar campos.</li>
          <li>
            Guardar las columnas como un diseño de columnas ( <v-icon icon="mdi-content-save-plus" /> ), actualizar el diseño cargado
            o cargar un diseño guardado ( <v-icon icon="mdi-folder-open" /> ), incluidos los diseños compartidos contigo
            ( <v-icon icon="mdi-account-multiple" /> ) y "Arkime Predeterminado".
            Los diseños se editan y se comparten en <a href="help#settings">Configuración</a>.
          </li>
        </ul>
        <p>
          <em>
            <strong>Ejemplo:</strong>
            Un analista que investiga sesiones de IRC sospechosas puede mostrar solo las columnas Hora de inicio, IP origen, IP destino, Puerto destino, Canal de IRC y Apodo de IRC,
            guardar eso como un diseño y volver a cargarlo en la siguiente investigación.
          </em>
        </p>
        <p>
          La columna Info, siempre la última, muestra algunos campos interesantes de cada sesión.
          Su propio botón <v-icon icon="mdi-table-cog" /> elige, guarda y carga los campos que muestra.
        </p>
        <div class="mt-2">
          Pasa el cursor sobre el encabezado de una columna y haz clic en el botón del menú de la columna ( <v-icon icon="mdi-menu-down" /> ) para:
          <ul>
            <li>Ocultar la columna</li>
            <li>Exportar los valores únicos de la columna, con o sin recuentos (y con puertos, en los campos IP)</li>
            <li>Abrir el campo en <a href="help#spigraph">Gráfico SPI</a></li>
            <li>Agregar <code>field == EXISTS!</code> a la búsqueda</li>
            <li>Pivotar en el campo, lo que abre una nueva pestaña de Sesiones que busca todos los valores de esta página</li>
          </ul>
        </div>
        <p>
          Haz clic en el encabezado de una columna para ordenar por ella, y haz clic con shift para agregar (o quitar) un orden secundario.
          Arrastra el encabezado de una columna para moverla, y arrastra su borde para cambiar su ancho.
        </p>
        <p>
          Mientras haya sesiones abiertas, la pestaña <v-icon icon="mdi-chevron-double-left" /> en el lado derecho de la página
          las lista. Haz clic en una para desplazarte hasta ella.
        </p>
        <h6 id="sessionDetail">
          <v-icon icon="mdi-plus" />&nbsp;
          Detalle de sesión
        </h6>
        <p>
          Haz clic en el botón con el signo más a la izquierda de una sesión para abrirla.
          El detalle de sesión tiene hasta tres pestañas; cuál se abre primero se establece en <a href="help#settings">Configuración</a>.
        </p>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-information-outline" /> Detalles</dt>
          <dd>
            Todos los campos de la sesión, en tarjetas: primero General y luego una por cada protocolo.
            Haz clic en el título de una tarjeta para contraerla, y usa el botón <v-icon icon="mdi-view-column" /> para mostrar una, dos o tres columnas.
            El menú de la etiqueta junto a cada campo exporta sus valores únicos, lo abre en Gráfico SPI,
            lo alterna como columna o en la columna Info, o agrega <code>EXISTS!</code> a la búsqueda.
          </dd>
          <dt><v-icon icon="mdi-package-variant-closed" /> Paquetes</dt>
          <dd>
            Los paquetes de la sesión. Elige cuántos paquetes mostrar y el formato (natural, ascii, utf8 o hex),
            y muestra u oculta los paquetes de origen y de destino.
            El menú Opciones de Paquete muestra paquetes raw o reensamblados, la información de los paquetes (marcas de tiempo) y los números de línea (hex),
            descomprime los datos, muestra imágenes y archivos (ten cuidado con esto si investigas imágenes sensibles),
            aplica decodificaciones (UnXOR, Unbase64) y abre los paquetes en CyberChef.
            Se oculta si no tienes permiso para ver PCAP.
          </dd>
          <dt><v-icon icon="mdi-magnify-scan" /> Shark</dt>
          <dd>
            Una disección de los paquetes al estilo de Wireshark, con una lista de paquetes, un árbol de protocolos y los bytes en hexadecimal en paneles redimensionables.
            El visor ejecuta <a href="https://www.wireshark.org/docs/man-pages/tshark.html">tshark</a>, de
            <a href="https://www.wireshark.org">Wireshark</a>, como un programa independiente para hacer la disección.
            Solo se muestra cuando el visor tiene tshark instalado.
            Consulta <a
              href="help#credits"
              class="no-decoration">Créditos</a>.
          </dd>
        </dl>
        <p>
          Cada pestaña tiene un cuadro de búsqueda ( <v-icon icon="mdi-magnify" /> ). En Paquetes, busca en el contenido de los paquetes como ascii, hex o regex.
          La barra de herramientas encima de las pestañas puede:
        </p>
        <ul>
          <li><v-icon icon="mdi-link" /> copiar, abrir o pivotar a un enlace permanente de la sesión</li>
          <li><v-icon icon="mdi-download" /> descargar la sesión como PCAP o PCAPNG y, en las sesiones segmentadas, el segmento o la sesión completa</li>
          <li><v-icon icon="mdi-arrow-up-circle" /> <v-icon icon="mdi-arrow-down-circle" /> descargar los datos raw de origen o de destino</li>
          <li><v-icon icon="mdi-source-branch" /> buscar todos los segmentos de una sesión larga</li>
          <li><v-icon icon="mdi-cog" /> exportar, etiquetar, eliminar o enviar esta sesión</li>
        </ul>
        <h6 id="valueMenu">
          <v-icon icon="mdi-menu-down" />&nbsp;
          Menús de valor
        </h6>
        <p>
          Haz clic en el valor de un campo en casi cualquier parte de Arkime (la tabla de sesiones, el detalle de sesión, Vista SPI, Gráfico SPI, Featherprint) para abrir su menú:
        </p>
        <ul>
          <li>Agregar el valor a la búsqueda con <strong>y</strong>, <strong>y no</strong>, <strong>o</strong> u <strong>o no</strong> (y con el puerto, en los campos IP)</li>
          <li>Abrir Sesiones, Nueva pestaña de Sesiones o Nueva pestaña de Sesiones solo con este valor</li>
          <li>Copiar valor</li>
          <li>Cualquier acción de valor que tu administrador haya configurado, como Featherprint Lookup para las IP</li>
        </ul>
        <p>Hacer clic en una hora de inicio o de fin establece la hora de inicio o de fin de la búsqueda.</p>
      </div>

      <hr>

      <!-- SPI VIEW -->
      <h3 id="spiview">
        <v-icon icon="mdi-eyedropper" />&nbsp;
        Vista SPI
      </h3>
      <p>
        La Vista SPI (Session Profile Information, información del perfil de sesión) se usa para profundizar en métricas específicas de una sesión que un analista desea investigar más a fondo.
        Muestra los valores principales de los campos que elijas, con sus recuentos, para que puedas ver de un vistazo qué hay en tus datos.
        En lugar de escribir una consulta manualmente, un analista puede hacer clic en un valor para agregarlo a la búsqueda con el <a href="help#valueMenu">menú de valor</a>.
        Por ejemplo, para ver todos los encabezados de autorización BASIC registrados en la ventana de tiempo actual, abre la categoría http y habilita el
        campo http.authorization. Después, la búsqueda se puede actualizar para incluir una cadena de autorización específica,
        o un comodín para ver todos los encabezados de autorización de cierto tipo (Basic *, BEARER *, etc.).
      </p>
      <ul>
        <li>
          Los campos están agrupados en categorías. Haz clic en el título de una categoría para abrirla o cerrarla.
          Cada categoría lista sus protocolos con recuentos, y "Cargar todo" y "Descargar todo" muestran u ocultan todos sus campos.
        </li>
        <li>
          Haz clic en el nombre de un campo en la categoría para mostrarlo u ocultarlo, o busca campos en la categoría.
          <v-icon icon="mdi-chevron-double-down" /> muestra todos los campos de la categoría.
        </li>
        <li>
          Cada campo mostrado lista sus valores con recuentos. Haz clic en "más..." o "...menos" para mostrar 100 valores más o 100 menos.
          El menú del campo lo oculta, exporta sus valores únicos, lo abre en Gráfico SPI o pivota en él
          (una nueva pestaña de Sesiones que busca todos sus valores listados).
        </li>
        <li>El <a href="help#visualizations">gráfico de línea de tiempo y el mapa</a> funcionan igual que en la página Sesiones.</li>
      </ul>
      <p>
        <strong>Consejo:</strong>
        El analista puede guardar o cargar los campos que tiene mostrados u ocultos en la página Vista SPI haciendo clic en el botón de guardar/cargar la configuración de campos
        ( <v-icon icon="mdi-view-column" /> ). Estos diseños se pueden compartir y editar en <a href="help#settings">Configuración</a>.
      </p>

      <hr>

      <!-- SPI GRAPH -->
      <h3 id="spigraph">
        <v-icon icon="mdi-chart-bar" />&nbsp;
        Gráfico SPI
      </h3>
      <p>
        La página Gráfico SPI grafica los valores principales de cualquier campo. Esta página es muy útil tanto para ver la actividad de un vistazo
        como para hacer un análisis a fondo. Por ejemplo, para graficar los valores de http.user vistos en la ventana de tiempo actual,
        escribe http.user en el cuadro de campo Gráfico SPI.
        Elige un tipo de gráfico; los tipos de gráfico Conexiones, Árbol de conexiones y Círculo de conexiones muestran quién habla con quién.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Barra de herramientas
        </h6>
        <dl class="dl-horizontal has-icons">
          <dt>Tipo de gráfico</dt>
          <dd>El tipo de gráfico; ver <a href="help#spigraphTypes">más abajo</a>.</dd>
          <dt><v-icon icon="mdi-content-save" /> Gráficos guardados</dt>
          <dd>El menú de <a href="help#savedGraphs">gráficos guardados</a>.</dd>
          <dt><v-icon icon="mdi-cog" /> Configuración</dt>
          <dd>Todos los ajustes del gráfico; consulta <a href="help#spigraphSettings">Configuración del gráfico</a>.</dd>
          <dt>Gráfico SPI</dt>
          <dd>El campo que se grafica. El predeterminado se establece en <a href="help#settings">Configuración</a>.</dd>
          <dt>Elementos máximos</dt>
          <dd>Cuántos de los valores principales del campo se muestran. Auméntalo para ver más valores de un campo ruidoso.</dd>
          <dt>Métrica</dt>
          <dd>Sesiones, o uno de tus Filtros de datos de línea de tiempo, en los tipos que lo admiten.</dd>
          <dt>Agregar otro campo</dt>
          <dd>
            Barras, Dona, Gofre, Tabla, Mapa de árbol, Sankey, Matriz y Mosaico pueden graficar más de un campo.
            Cada campo agregado aparece como un chip que se puede arrastrar para reordenarlo o quitar con <v-icon icon="mdi-close" />.
          </dd>
          <dt><v-icon icon="mdi-download" /> Exportar CSV</dt>
          <dd>Exporta los datos como un archivo CSV, en los tipos que lo admiten.</dd>
        </dl>
        <h6 id="spigraphTypes">
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Tipos de gráfico
        </h6>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Línea de tiempo</dt>
          <dd>
            Una línea de tiempo por cada valor principal. La opción Diseño muestra una línea de tiempo (y un mapa) por valor,
            o un solo gráfico con los valores apilados, como porcentajes o superpuestos. Arrastra sobre ella para cambiar el rango de tiempo.
          </dd>
          <dt>Área</dt>
          <dd>Las líneas de tiempo de los valores como áreas rellenas, apiladas, como porcentajes o superpuestas.</dd>
          <dt>Hora del día</dt>
          <dd>Una semana de horas coloreadas según la métrica, para toda la búsqueda y para cada valor principal, para detectar tráfico fuera de horario.</dd>
          <dt>Mapa de calor</dt>
          <dd>Una fila por valor y una columna por intervalo de tiempo, sombreadas según la métrica. Pasa el cursor sobre una celda para ver su recuento.</dd>
          <dt>Barras</dt>
          <dd>Una barra por valor. Un segundo campo divide cada barra en segmentos apilados o agrupados. Las barras pueden ser horizontales.</dd>
          <dt>Combinado</dt>
          <dd>Los valores principales como barras de una métrica con una línea de otra métrica en su propio eje (sesiones y bytes, por ejemplo).</dd>
          <dt>Dispersión</dt>
          <dd>Los valores principales ubicados según dos métricas y dimensionados según una tercera opcional, para detectar los valores que se apartan del resto.</dd>
          <dt>Dona</dt>
          <dd>
            Anillos anidados, uno por campo, o dividida en varios gráficos circulares pequeños, uno por cada valor del primer campo.
            "Mostrar otros" agrega una porción para todo lo que queda fuera de los valores principales. Desplaza para acercar y arrastra para mover.
          </dd>
          <dt>Nube de etiquetas</dt>
          <dd>Los valores del campo con un tamaño según su recuento. Haz clic en una palabra para agregarla a la búsqueda.</dd>
          <dt>Gofre</dt>
          <dd>100 cuadros, cada uno el 1% de las sesiones, coloreados según los valores principales. Un segundo campo dibuja un gofre por valor.</dd>
          <dt>Tabla</dt>
          <dd>
            Los valores y sus recuentos. Con varios campos, Intersección lista sus combinaciones y Únicos lista los valores principales de cada campo lado a lado.
            Haz clic en un encabezado para ordenar, y oculta o muestra columnas.
          </dd>
          <dt>Mapa de árbol</dt>
          <dd>Cuadros anidados con un tamaño según su recuento, un nivel por campo.</dd>
          <dt>Sankey</dt>
          <dd>Flujos desde los valores de cada campo hacia los valores del campo siguiente.</dd>
          <dt>Matriz</dt>
          <dd>Los valores de un campo en el lateral y los de un segundo campo en la parte superior, con cada celda sombreada según las sesiones que comparten.</dd>
          <dt>Mosaico</dt>
          <dd>Los valores del primer campo como columnas tan anchas como su proporción de las sesiones, cada una dividida por los valores del segundo campo.</dd>
          <dt>Conexiones</dt>
          <dd>Un grafo de fuerzas con los valores de origen y de destino; consulta <a href="help#connections">Conexiones</a>.</dd>
          <dt>Árbol de conexiones</dt>
          <dd>Quién alcanzó qué desde un host, salto por salto.</dd>
          <dt>Círculo de conexiones</dt>
          <dd>Hosts en un anillo con un arco entre cada par que se comunicó, coloreado por protocolo o por un campo que elijas.</dd>
        </dl>
        <p>
          Los gráficos Dona, Tabla, Mapa de árbol, Sankey, Matriz y Mosaico, y los de Barras y Gofre divididos, solo cuentan sesiones.
          Pasa el cursor sobre un valor para ver una ventana emergente con su recuento y su <a href="help#valueMenu">menú de valor</a>;
          Esc o <v-icon icon="mdi-close" /> la cierra.
        </p>
        <h6 id="spigraphSettings">
          <v-icon icon="mdi-cog" />&nbsp;
          Configuración del gráfico
        </h6>
        <p>
          El botón <v-icon icon="mdi-cog" /> abre todos los ajustes del gráfico, incluidos los que no tienen un control en la barra de herramientas.
          Son los mismos ajustes que tiene un widget de panel, como la forma en que se agrega la métrica
          (suma, promedio, mín, máx, conteo de únicos, mediana o un percentil), los niveles de advertencia y crítico, la orientación, la escala de los ejes,
          los intervalos numéricos y el orden.
          Para Línea de tiempo, Área, Hora del día, Mapa de calor, Combinado y Dispersión también tiene "Ordenar por" (conteo o alfabéticamente)
          y "Actualizar cada", que recarga el gráfico cada pocos segundos.
          Haz clic en Aplicar para volver a dibujar el gráfico.
        </p>
        <h6 id="savedGraphs">
          <v-icon icon="mdi-content-save" />&nbsp;
          Gráficos guardados
        </h6>
        <p>
          El menú <v-icon icon="mdi-content-save" /> guarda el gráfico actual (su tipo, campos, opciones, búsqueda y vista),
          actualiza el gráfico cargado o carga un gráfico guardado, incluidos los gráficos compartidos contigo ( <v-icon icon="mdi-share-all" /> ).
          Los gráficos guardados se pueden compartir con roles y usuarios y organizar en carpetas.
          "Agregar gráfico actual al panel" lo agrega a un <a href="help#arkime">panel de Arkime</a> como un widget.
          Tus gráficos guardados también se pueden administrar en <a href="help#settings">Configuración</a>.
        </p>
        <h6 id="connections">
          <v-icon icon="mdi-sitemap" />&nbsp;
          Gráficos de conexiones
        </h6>
        <p>
          El tipo de gráfico Conexiones (que reemplazó a la antigua página Conexiones) dibuja un grafo entre los valores de origen y de destino que elijas.
          Con este método se pueden determinar visualmente las relaciones.
          Por ejemplo, establece Origen en ip.src y Destino en ip.dst:port para ver qué IP de origen hablan con qué combinaciones de IP y puerto de destino.
          Los nodos que son solo origen, solo destino o ambos tienen colores distintos, como muestran los chips Origen, Destino y "Origen y destino".
          Los tipos de gráfico Árbol de conexiones y Círculo de conexiones dibujan las mismas conexiones de otra manera.
        </p>
        <p>
          <em>
            <strong>Nota:</strong>
            Los campos Origen y Destino predeterminados se pueden establecer en la configuración general (Conexiones origen y Conexiones destino).
          </em>
        </p>
        <dl class="dl-horizontal has-icons">
          <dt>Tamaño de muestra</dt>
          <dd>A partir de cuántas sesiones se construye el gráfico.</dd>
          <dt>Conexiones mínimas</dt>
          <dd>El número mínimo de sesiones entre dos nodos para que se muestren.</dd>
          <dt>Peso</dt>
          <dd>Lo que determina el tamaño de los nodos y los enlaces: Sesiones, Paquetes, Total de Bytes Raw, Total de Bytes de Datos o Ninguno.</dd>
          <dt><v-icon icon="mdi-circle-outline" /> Campos de las ventanas emergentes</dt>
          <dd>
            <v-icon icon="mdi-circle-outline" /> elige los campos que se muestran en las ventanas emergentes de los nodos,
            y <v-icon icon="mdi-link" /> los campos que se muestran en las ventanas emergentes de los enlaces.
          </dd>
          <dt>Raíz &amp; Profundidad</dt>
          <dd>Solo en Árbol de conexiones. El host desde el que empieza el árbol (de forma predeterminada, el origen con más actividad) y cuántos saltos seguir. Haz clic en un nodo para convertirlo en la raíz.</dd>
          <dt>Máximo mostrado</dt>
          <dd>Solo en Círculo de conexiones. Cuántos de los hosts con más actividad están en el anillo. Pasa el cursor sobre un host o un color de la leyenda para iluminar solo sus arcos.</dd>
        </dl>
        <ul>
          <li>
            Pasa el cursor sobre un nodo o un enlace para ver una ventana emergente con sus sesiones, sus enlaces y los campos que elegiste.
            La ventana emergente puede ocultar el nodo o el enlace hasta que el gráfico se vuelva a dibujar.
            Esc o <v-icon icon="mdi-close" /> la cierra.
          </li>
          <li>Solo en Conexiones: arrastra un nodo para fijarlo en su lugar, y haz clic en <v-icon icon="mdi-lock-open" /> para desbloquear todos los nodos.</li>
          <li>Solo en Conexiones: <v-icon icon="mdi-plus-network" /> y <v-icon icon="mdi-minus-network" /> aumentan o disminuyen la distancia entre los nodos.</li>
          <li><v-icon icon="mdi-format-font-size-increase" /> y <v-icon icon="mdi-format-font-size-decrease" /> cambian el tamaño de las etiquetas de los nodos.</li>
          <li>Desplaza, o haz clic en <v-icon icon="mdi-magnify-plus" /> y <v-icon icon="mdi-magnify-minus" />, para acercar y alejar.</li>
          <li><v-icon icon="mdi-download" /> descarga un PNG del gráfico.</li>
        </ul>
        <div class="mt-2">
          Establece un rango de tiempo de "Línea base" para mostrar los cambios en la red
          resaltando las conexiones nuevas o antiguas que aparecen en la red y desaparecen de ella.
          Verás indicaciones junto a la etiqueta de cada nodo y en las ventanas emergentes de los nodos que describen el estado de cada nodo:
          <ul>
            <li>Nodos nuevos ( ✨) - están en los resultados actuales pero no en los de la línea base.</li>
            <li>Nodos antiguos ( 🚫) - están solo en los resultados de la línea base.</li>
            <li>Nodos en ambos - están tanto en los resultados actuales como en los de la línea base.</li>
          </ul>
        </div>
        <div class="mt-2">
          Una vez que hayas seleccionado un rango de tiempo como tu línea base, "Visibilidad de línea base" muestra:
          <ul>
            <li>Todos - todos los nodos</li>
            <li>Actual - nodos presentes en los resultados de la consulta del periodo "actual"</li>
            <li>Línea base - nodos presentes en los resultados de la consulta del periodo de "línea base"</li>
            <li>Solo nuevos - nodos presentes en el periodo "actual" pero NO en el de "línea base"</li>
            <li>Solo línea base - nodos presentes en el periodo de "línea base" pero NO en el "actual"</li>
          </ul>
        </div>
      </div>

      <hr>

      <!-- HUNT -->
      <h3 id="hunt">
        <v-icon icon="mdi-eye" />&nbsp;
        Búsqueda
      </h3>
      <p>
        La página Búsqueda tiene dos pestañas, separadas según cuándo miran las sesiones:
        <strong>Buscar una vez</strong> ( <v-icon icon="mdi-eye" /> ) busca en los paquetes de las sesiones que ya tienes,
        y <strong>Seguir vigilando</strong> ( <v-icon icon="mdi-autorenew" /> ) sigue revisando las sesiones nuevas a medida que llegan.
        Buscar una vez y las búsquedas de paquetes recurrentes requieren el permiso de Búsqueda (<code>packetSearch</code>), y <code>disableCron</code> oculta las consultas periódicas.
      </p>
      <table class="arkime-table mb-3">
        <thead>
          <tr>
            <th>&nbsp;</th>
            <th>Examina</th>
            <th>Cuándo</th>
            <th>Costo</th>
            <th>Qué hace con una coincidencia</th>
          </tr>
        </thead>
        <tbody>
          <tr>
            <th><v-icon icon="mdi-eye" />&nbsp;Búsqueda de paquetes (Buscar una vez)</th>
            <td>Contenido de los paquetes: texto, hex o regex</td>
            <td>Una vez, sobre el rango de tiempo de la barra de búsqueda</td>
            <td>Alto, lee el pcap, una búsqueda a la vez</td>
            <td>Agrega huntName y huntId, notifica, puede generar una detección</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-eye-refresh" />&nbsp;Búsqueda de paquetes recurrente (Seguir vigilando)</th>
            <td>Contenido de los paquetes de las sesiones que coinciden con una expresión</td>
            <td>Cada pocos minutos, sobre las sesiones nuevas</td>
            <td>Alto, se turna con las demás búsquedas</td>
            <td>Lo mismo que una búsqueda de paquetes</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-database-refresh" />&nbsp;Consulta periódica (Seguir vigilando)</th>
            <td>Campos de sesión que Arkime indexó, cualquier expresión</td>
            <td>Cada minuto, sobre las sesiones nuevas con 90 segundos de retraso</td>
            <td>Bajo</td>
            <td>Etiqueta, exporta a otro clúster, notifica, puede generar una detección</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-file-code" />&nbsp;Reglas de detección, scripts y complementos</th>
            <td>La sesión tal como la ve la captura</td>
            <td>A medida que llegan los paquetes</td>
            <td>El más bajo</td>
            <td>Genera una detección</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-shield-alert" />&nbsp;Página Detecciones</th>
            <td colspan="4">
              No es una búsqueda: la lista para clasificar de lo que generó todo lo anterior.
            </td>
          </tr>
        </tbody>
      </table>
      <p>
        Una consulta periódica que genera detecciones y una regla en un archivo de reglas pueden parecerse.
        Usa una regla cuando los campos que necesita se conocen en el momento de la captura y la regla puede estar en un archivo;
        usa una consulta periódica para campos que se agregan después, como los campos de WISE o las etiquetas, o cuando necesitan crearla usuarios sin acceso a los archivos de reglas.
      </p>
      <p>
        La pestaña Buscar una vez permite a los usuarios buscar texto dentro de los paquetes de las sesiones, para encontrar lo que la indexación no detectó.
        Para empezar una búsqueda de paquetes, haz clic en el botón "Crear un trabajo de búsqueda de paquetes" a la derecha de las pestañas.
        El formulario empieza por las sesiones en las que buscar: una expresión y un rango de tiempo.
        Al principio son tu búsqueda de la página Sesiones, así que también sirve acotar primero las sesiones allí.
        Debajo, el formulario muestra en cuántas sesiones buscará la búsqueda de paquetes, y se actualiza a medida que los cambias.
        El resto del formulario se describe a continuación:
      </p>
      <dl class="dl-horizontal dl-horizontal-wide">
        <dt>Nombre</dt>
        <dd>El nombre de la búsqueda de paquetes (varias búsquedas pueden tener el mismo nombre)</dd>
        <dt>Número máximo de paquetes a examinar por sesión</dt>
        <dd>El número máximo de paquetes que la búsqueda examinará dentro de cada sesión</dd>
        <dt>Notificadores</dt>
        <dd>Notificadores opcionales que se activan cuando hay un error, cuando hay coincidencias (cada 10 minutos) o cuando la búsqueda termina.</dd>
        <dt>Descripción</dt>
        <dd>La descripción de la búsqueda de paquetes (útil al compartirla)</dd>
        <dt>Texto de búsqueda</dt>
        <dd>El texto que se busca, como ascii, ascii que distingue mayúsculas, hex, regex segura o regex hex segura (sintaxis RE2)</dd>
        <dt>Buscar paquetes de origen/destino</dt>
        <dd>Si se busca en los paquetes de origen, en los de destino o en ambos. Debes seleccionar al menos uno.</dd>
        <dt>Buscar paquetes raw/reensamblados</dt>
        <dd>Si se busca en los paquetes raw o en los reensamblados</dd>
        <dt>Compartir con roles</dt>
        <dd>Los roles que pueden ver los resultados.</dd>
        <dt>Usuarios</dt>
        <dd>Una lista de usuarios separados por comas que se agregan a la búsqueda para que puedan ver los resultados.</dd>
        <dt>Recurrente</dt>
        <dd>
          Para seguir buscando en las sesiones nuevas en lugar de buscar una sola vez, crea una búsqueda de paquetes recurrente en la pestaña Seguir vigilando.
        </dd>
        <dt>Generar detecciones</dt>
        <dd>
          Genera una detección por cada sesión que coincide, con el nombre, la gravedad y los demás ajustes indicados.
          Se muestra cuando la base de datos se ha actualizado, y requiere uno de los <code>detectionsCreateRoles</code> (por defecto arkimeAdmin) para activarla o cambiarla.
        </dd>
      </dl>
      <p>
        Una vez creada, la búsqueda de paquetes se agrega a la <strong>cola de trabajos de búsqueda</strong>. Las búsquedas se ejecutan una a la vez y
        se pueden pausar para que otra búsqueda pueda ejecutarse. Cuando una búsqueda termina, se agrega al
        <strong>historial de trabajos de búsqueda</strong>. Ahí puedes abrir las sesiones que coincidieron con la búsqueda,
        volver a ejecutarla sobre un rango de tiempo que elijas ( <v-icon icon="mdi-refresh" /> ) o repetirla sobre su rango de tiempo original ( <v-icon icon="mdi-repeat" /> ),
        cambiar su descripción y con quién se comparte, o eliminarla del historial.
        También puedes cancelar una búsqueda de paquetes. Esto simplemente detiene la búsqueda en los paquetes y la mueve al historial de búsquedas.
      </p>
      <p>
        Las búsquedas de paquetes agregan los campos <code>huntName</code> y <code>huntId</code> a las sesiones a medida que coinciden.
        Puedes buscar estos campos en la barra de búsqueda de sesiones en cualquier momento. Eliminar una búsqueda del historial
        no quita estos campos de las sesiones. Si hay coincidencias y tienes privilegios de eliminación, puedes
        quitar estos campos haciendo clic en el botón <v-icon icon="mdi-close" />.
      </p>
      <p>
        <strong>Información:</strong> Un usuario normal solo puede ver, pausar y eliminar sus propias búsquedas (y ver los resultados de las búsquedas compartidas con él), pero un administrador puede ver, pausar y eliminar todas las búsquedas.<br>
        <strong>Advertencia:</strong> La búsqueda en los paquetes tardará mucho y posiblemente haga más lento el visor si buscas en muchas sesiones.
        Se alertará a los usuarios si intentan buscar en más de 100,000 sesiones. Los usuarios normales no pueden buscar en más de 1,000,000
        de sesiones, y los administradores no pueden buscar en más de 10,000,000 de sesiones (estos valores se pueden cambiar en la configuración).
      </p>
      <h6 id="periodicQueries">
        <v-icon icon="mdi-autorenew" />&nbsp;
        Seguir vigilando
      </h6>
      <p>
        La pestaña Seguir vigilando lista las vigilancias: consultas periódicas ( <v-icon icon="mdi-database-refresh" /> ), que revisan los campos de sesión,
        y búsquedas de paquetes recurrentes ( <v-icon icon="mdi-eye-refresh" /> ), que además buscan en el contenido de los paquetes.
        "Nueva vigilancia" pregunta cuál crear. Expande una vigilancia para cambiarla.
        <br>
        Una búsqueda de paquetes recurrente sigue buscando, cada ciertos minutos, en las sesiones nuevas que coinciden con su expresión, a partir de la hora de inicio elegida para ella.
        Se ejecuta unos minutos por detrás del momento actual. Entre una revisión y otra espera ( <v-icon icon="mdi-timer-sand" /> ),
        y continúa hasta que se pausa o se detiene. Una búsqueda de paquetes recurrente detenida pasa al historial de búsquedas de la pestaña Buscar una vez.
        <br>
        Las consultas periódicas pueden etiquetar las sesiones que coinciden, o etiquetarlas y enviarlas a otro clúster,
        generar una detección por cada sesión que coincide (requiere uno de los <code>detectionsCreateRoles</code>, por defecto arkimeAdmin),
        y avisar a los notificadores. La consulta se ejecuta sobre las sesiones con un retraso de 90 segundos para asegurar que todas
        las actualizaciones de esa sesión se hayan completado.
      </p>

      <template v-if="!$constants.DISABLE_DETECTIONS_UI">
        <hr>

        <!-- DETECTIONS -->
        <h3 id="detections">
          <v-icon icon="mdi-shield-alert-outline" />&nbsp;
          Detecciones
        </h3>
        <p>
          La página Detecciones lista los registros de detección generados por archivos de reglas, scripts, complementos, búsquedas de paquetes y consultas periódicas.
          Un registro es una detección de una regla; sus repeticiones mientras sigue abierto suman a su contador en lugar de crear registros nuevos.
          La página busca en el rango de tiempo elegido en la barra de búsqueda.
          Para activar las detecciones, usar las reglas de ejemplo o escribir las suyas, consulte <a href="https://arkime.com/detections">arkime.com/detections</a>.
        </p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Búsqueda</dt>
          <dd>
            Una expresión sobre los registros, por ejemplo <code>severity &gt;= medium &amp;&amp; ip == 10.0.0.0/8</code>.
            Los campos se autocompletan al escribir, y <v-icon icon="mdi-arrow-expand" /> abre un editor más grande.
            Empieza como <code>status != archived</code>, por lo que los registros archivados quedan ocultos; bórrela para ver todos los registros.
          </dd>
          <dt>Gravedad</dt>
          <dd>
            Los contadores Alta, Media, Baja e Info. Haga clic en uno para añadirlo a la búsqueda, por ejemplo <code>severity == high</code>.
          </dd>
          <dt>Registros / Por regla</dt>
          <dd>
            Registros lista cada registro. Por regla los agrupa por regla con cuántos registros hay y el contador total;
            haga clic en una regla para ver sus registros, o en un encabezado de columna para ordenar por él.
          </dd>
          <dt>Detalles</dt>
          <dd>
            Despliegue un registro para ver su regla, la definición de la regla, conjunto de reglas, categoría, referencias, vulnerabilidades, técnicas de MITRE ATT&amp;CK,
            alcance, identificador, Community ID, evidencia e historial de triaje.
            «Ver sesiones» abre la página Sesiones en las sesiones en las que se generó, y el número a su lado indica cuántas son.
          </dd>
          <dt>Triaje</dt>
          <dd>
            Seleccione registros y escálelos, márquelos para ajuste, archívelos o márquelos como nuevos, con un comentario opcional.
            El triaje es compartido por todos y requiere uno de los <code>detectionsTriageRoles</code> (por defecto arkimeAdmin).
          </dd>
        </dl>
        <p>
          Las búsquedas de paquetes y las consultas periódicas también pueden generar detecciones, con la regla <code>hunt.&lt;id&gt;</code> o <code>query.&lt;id&gt;</code>.
          Llevan la fecha en que ocurrió la sesión, y se conservan al eliminar la búsqueda o la consulta.
        </p>
        <p>
          Las sesiones con una detección tienen los campos <code>detection.id</code>, <code>detection.rule</code> y
          <code>detection.severity</code>, y el panel Detecciones de la página Arkime los representa en gráficos.
        </p>
        <p>
          Un punto en el menú Detecciones indica que hay detecciones nuevas desde la última vez que el usuario abrió esta página, con el color de la gravedad más alta.
          La gravedad más baja que lo muestra se establece con Punto de detecciones en Configuración, Media de forma predeterminada.
        </p>
      </template>

      <hr>

      <!-- FEATHERPRINT -->
      <h3 id="featherprint">
        <v-icon icon="mdi-fingerprint" />&nbsp;
        Featherprint
      </h3>
      <p>
        Featherprint es la identificación pasiva de dispositivos por su huella (fingerprinting). Construye un registro por cada IP a partir de los metadatos de ARP, DHCP, DNS/mDNS, NBNS y SSDP
        que Arkime ya captura: la dirección MAC del dispositivo (y sus MAC anteriores), los nombres de host, los servicios anunciados,
        los atributos de DHCP y SSDP, las horas en que se vio por primera y por última vez, y una clasificación (printer, chromecast, windows_pc, etc.).
        El visor mantiene los registros actualizados para las subredes que tu administrador configuró, registra un historial de cambios
        y genera una <a href="help#detections">detección</a> para los dispositivos nuevos o modificados.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-format-list-bulleted" /> IPs rastreadas</dt>
        <dd>
          Los dispositivos de las subredes vigiladas, con su IP, MAC, nombre, clasificación y la hora en que se vieron por última vez.
          Filtra por IP, MAC, nombre, clasificación o fabricante DHCP, haz clic en un encabezado para ordenar,
          y expande una fila para ver los detalles del dispositivo y su historial de cambios.
          Haz clic en una IP, una MAC o un nombre para abrir su <a href="help#valueMenu">menú de valor</a>.
          Esta lista está vacía si no hay subredes configuradas.
          Con más de 10,000 dispositivos, solo se listan los 10,000 vistos más recientemente, y la página lo indica.
        </dd>
        <dt><v-icon icon="mdi-magnify" /> Consultar</dt>
        <dd>
          Obtiene la huella de cualquier IP bajo demanda a partir de las sesiones del rango de tiempo que elijas (de 15 minutos a 30 días).
          Las IP se reasignan, así que lee primero las sesiones más recientes y se detiene donde la IP estuvo por última vez en la MAC de otro dispositivo; ese dispositivo se muestra como Dispositivo anterior.
          Una MAC que respondió por la IP junto con la actual, como en un ARP spoofing, se muestra como Dispositivo en conflicto y no la detiene; las MAC de ARP y DHCP solo se comparan con las de su mismo tipo, ya que un puente o un proxy ARP pueden mostrar un dispositivo con dos.
          Una consulta no se guarda y no genera alertas.
          El <a href="help#valueMenu">menú de valor</a> de cada IP tiene un elemento "Featherprint Lookup" que abre esta pestaña.
        </dd>
        <dt><v-icon icon="mdi-shield-alert-outline" /> Detecciones</dt>
        <dd>
          Abre la página Detecciones con las detecciones abiertas de Featherprint.
          Un dispositivo nuevo o modificado, como una IP o una MAC nueva, o un cambio de MAC, de nombre o de servicio, genera una detección
          en la sesión más reciente que muestra el cambio, con una regla para cada tipo de cambio, como <code>featherprint.changeMac</code>.
          Haz allí el triaje como con cualquier otra detección; el chip Origen "Featherprint" las encuentra todas.
        </dd>
      </dl>
      <p>
        "Actualizar cada" recarga la página con un temporizador, y al pasar el cursor sobre <v-icon icon="mdi-progress-clock" /> se muestra hasta dónde ha llegado el
        análisis en segundo plano. IPs rastreadas requiere que la base de datos esté actualizada a la versión 89, y sus detecciones, a la versión 92; Consultar funciona sin ninguna de las dos.
        Consulta <a href="help#featherprintadmin">Administración de Featherprint</a> para ver cómo se configura.
      </p>

      <hr>

      <!-- FILES -->
      <h3 id="files">
        <v-icon icon="mdi-file-multiple-outline" />&nbsp;
        Archivos
      </h3>
      <p>
        La página Archivos muestra una vista de tabla de los archivos PCAP que se han escrito.
        De forma predeterminada muestra el número de archivo, el nodo, el nombre, si el archivo está bloqueado, la primera fecha y el tamaño del archivo.
        Usa el menú de columnas para agregar más columnas, como la última fecha, los paquetes, las sesiones, la codificación y la compresión.
        Busca los archivos por nombre.
      </p>

      <hr>

      <!-- STATS -->
      <h3 id="stats">
        <v-icon icon="mdi-chart-line" />&nbsp;
        Estadísticas
      </h3>
      <p>
        Hay varias pestañas con estadísticas sobre tus nodos de captura y tu base de datos, que se enumeran a continuación.
        Las pestañas de base de datos dependen de qué base de datos usa tu clúster.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-chart-areaspline" />&nbsp;
          Gráficos de captura
        </h6>
        <p>
          La pestaña Gráficos de captura muestra gráficos en tiempo real que representan lo que está haciendo el nodo de captura.
          Los valores más grandes se sobreimprimen en colores cada vez más oscuros.
          Pasa el cursor sobre el gráfico para ver qué está capturando cada nodo de captura en un momento específico.
        </p>
        <p>
          <strong>Consejo:</strong>
          Estos gráficos tienen 1440 píxeles de ancho (4 horas de datos en intervalos de 10 segundos).
          Amplía la ventana de tu navegador a por lo menos 1500 píxeles de ancho para verlos mejor, o se te mostrará una barra de desplazamiento horizontal (puaj).
        </p>
        <p>
          "Reinicios de Captura" dibuja una línea discontinua en los gráficos cada vez que se inició el nodo de captura; pasa el cursor sobre ella para ver la hora.
          También está en la pestaña Estadísticas de captura, para los gráficos que se muestran al abrir una fila de la tabla.
        </p>
        <h6>
          <v-icon icon="mdi-speedometer" />&nbsp;
          Estadísticas de captura
        </h6>
        <p>
          La pestaña Estadísticas de captura muestra información de cada nodo de captura,
          ya sea como un panel de tarjetas de nodos ( <v-icon icon="mdi-view-dashboard-outline" /> ) o como una tabla ( <v-icon icon="mdi-table" /> ).
          En la tabla, usa el menú desplegable de configuración de columnas para cambiar qué columnas se muestran.
        </p>
        <dl class="dl-horizontal">
          <dt>Nodo</dt>
          <dd>El nombre del nodo de captura</dd>
          <dt>Tiempo</dt>
          <dd>La hora que reporta el nodo de captura</dd>
          <dt>Sesiones</dt>
          <dd>El número de sesiones que se monitorean actualmente en memoria</dd>
          <dt>Espacio libre</dt>
          <dd>Espacio libre en todos los discos configurados</dd>
          <dt>CPU</dt>
          <dd>Porcentaje de CPU que está usando Arkime</dd>
          <dt>Memoria</dt>
          <dd>Cantidad de memoria que está usando Arkime</dd>
          <dt>Cola de paquetes</dt>
          <dd>Número de paquetes que esperan ser procesados</dd>
          <dt>Cola de disco</dt>
          <dd>Número de bloques de datos que esperan ser escritos en disco</dd>
          <dt>Cola ES</dt>
          <dd>Número de solicitudes a la base de datos que esperan ser enviadas</dd>
          <dt>Paquetes/s</dt>
          <dd>El número de paquetes recibidos que no están corruptos y que intentamos agregar a una packetQ por segundo</dd>
          <dt>Bytes/s</dt>
          <dd>El tamaño de todos los paquetes recibidos que no están corruptos y que intentamos agregar a una packetQ por segundo</dd>
          <dt>Sesiones/s</dt>
          <dd>Número de sesiones enviadas a la base de datos por segundo</dd>
          <dt>Pérdida de paquetes/s</dt>
          <dd>Número de paquetes descartados por segundo según el sistema operativo o la tarjeta de red (Arkime nunca los ve)</dd>
          <dt>Bits/seg</dt>
          <dd>Igual que Bytes/s pero en bits por segundo</dd>
          <dt>Bytes escritos/s</dt>
          <dd>El tamaño de todos los paquetes que Arkime va a escribir en disco por segundo</dd>
          <dt>Bytes no escritos/s</dt>
          <dd>El tamaño de todos los paquetes que Arkime no va a escribir en disco, pero que procesamos, por segundo</dd>
          <dt>Sesiones TCP/UDP/ICMP/SCTP/ESP activas</dt>
          <dd>Número de sesiones de cada protocolo que Arkime monitorea actualmente</dd>
          <dt>Espacio usado</dt>
          <dd>Espacio usado en todos los discos configurados</dd>
          <dt>Respuesta de salud ES MS</dt>
          <dd>Cuánto tardó la comprobación de salud de la base de datos</dd>
          <dt>Cola de cierre</dt>
          <dd>Número de sesiones TCP que recibieron un FIN y para las que Arkime espera ver si realmente se cerraron</dd>
          <dt>Cola de espera</dt>
          <dd>Número de sesiones que están listas para escribirse pero esperan a que termine una solicitud asíncrona (wise, complementos)</dd>
          <dt>Fragmentos activos</dt>
          <dd>Número de paquetes que esperan a que lleguen los fragmentos IP restantes</dd>
          <dt>Fragmentos descartados/seg</dt>
          <dd>Número de paquetes que se descartaron por sobrecarga de fragmentos o por tiempos de espera agotados</dd>
          <dt>Total descartados/seg</dt>
          <dd>Suma de las métricas de descartes de entrada y de descartes por sobrecarga</dd>
          <dt>Bytes de sesión ES/seg</dt>
          <dd>El tamaño de los documentos de sesión enviados a la base de datos por segundo</dd>
          <dt>Descartes por sobrecarga/s</dt>
          <dd>Número de paquetes descartados porque no había ninguna cola de paquetes libre para procesarlos</dd>
          <dt>Descartes duplicados/s</dt>
          <dd>Número de paquetes duplicados descartados por segundo</dd>
          <dt>Descartes ES/s</dt>
          <dd>Número de solicitudes a la base de datos que se descartaron por desbordamiento de la cola por segundo</dd>
          <dt>Tamaño de sesión ES/seg</dt>
          <dd>El tamaño promedio de los documentos de sesión enviados a la base de datos</dd>
          <dt>Retención</dt>
          <dd>Hasta cuándo se remonta el PCAP más antiguo del nodo</dd>
          <dt>Hora de inicio / Tiempo de ejecución</dt>
          <dd>Cuándo se inició el proceso de captura y cuánto tiempo lleva ejecutándose</dd>
          <dt>Versión de Arkime</dt>
          <dd>La versión de Arkime que ejecuta el nodo de captura</dd>
        </dl>
        <p>
          <em>
            <strong>Consejo:</strong>
            Haz clic en el botón <v-icon icon="mdi-plus" /> para mostrar gráficos sobre la información de la tabla.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-server" />&nbsp;
          Nodos de ES
        </h6>
        <p>
          La pestaña Nodos de ES muestra información de cada nodo de OpenSearch/Elasticsearch, como un panel o como una tabla.
          En la tabla, usa el menú desplegable de configuración de columnas para cambiar qué columnas se muestran.
          Un <code>dbAdmin</code> puede excluir o incluir un nodo o su IP en la asignación de shards usando el menú de la fila.
        </p>
        <dl class="dl-horizontal">
          <dt>Nombre</dt>
          <dd>El nombre del nodo de ES</dd>
          <dt>Documentos</dt>
          <dd>El número total de documentos que este nodo ha ingerido</dd>
          <dt>Disco usado</dt>
          <dd>El disco usado por el almacenamiento de OpenSearch/Elasticsearch</dd>
          <dt>Disco libre</dt>
          <dd>El disco libre para el almacenamiento de OpenSearch/Elasticsearch</dd>
          <dt>Tamaño de heap</dt>
          <dd>Heap de la JVM usado, en bytes</dd>
          <dt>Carga del SO</dt>
          <dd>Carga promedio del sistema calculada actualmente</dd>
          <dt>CPU</dt>
          <dd>Uso de CPU en porcentaje</dd>
          <dt>Lectura/s</dt>
          <dd>El número de bytes leídos por segundo en todos los dispositivos que usa OpenSearch/Elasticsearch</dd>
          <dt>Escritura/s</dt>
          <dd>El número de bytes escritos por segundo en todos los dispositivos que usa OpenSearch/Elasticsearch</dd>
          <dt>Búsqueda/s</dt>
          <dd>Operaciones actuales de la fase de consulta por segundo</dd>
          <dt>Desplazamientos/s</dt>
          <dd>Operaciones de scroll por segundo</dd>
          <dt>IP</dt>
          <dd>IP del nodo</dd>
          <dt>IP excluida</dt>
          <dd>Si el nodo está excluido actualmente por IP</dd>
          <dt>Nodo excluido</dt>
          <dd>Si el nodo está excluido actualmente por nombre de nodo</dd>
          <dt>Tamaño no heap</dt>
          <dd>Memoria en uso que no está en el heap</dd>
          <dt>Tiempo de búsqueda</dt>
          <dd>Tiempo dedicado a buscar</dd>
          <dt>Tareas de escritura</dt>
          <dd>Tareas de escritura completadas y rechazadas, y el límite de la cola de escritura</dd>
          <dt>Caliente/Tibio &amp; Zona</dt>
          <dd>Los atributos caliente/tibio y de zona del nodo</dd>
          <dt>Shards &amp; Segmentos</dt>
          <dd>Número de shards y de segmentos en el nodo</dd>
          <dt>Tiempo activo &amp; Versión</dt>
          <dd>Cuánto tiempo lleva ejecutándose el nodo, y su versión</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-database" />&nbsp;
          Índices de ES
        </h6>
        <p>
          La pestaña Índices de ES muestra una tabla con información de cada índice de OpenSearch/Elasticsearch.
          Usa el menú desplegable de configuración de columnas para cambiar qué campos se muestran.
          Un <code>dbAdmin</code> puede eliminar (con privilegios de eliminación de datos), optimizar, cerrar o abrir, y reducir un índice usando el menú de la fila.
        </p>
        <dl class="dl-horizontal">
          <dt>Nombre</dt>
          <dd>El nombre del índice</dd>
          <dt>Documentos</dt>
          <dd>El número de documentos en el índice</dd>
          <dt>Tamaño de disco</dt>
          <dd>El tamaño del almacenamiento de OpenSearch/Elasticsearch para este índice</dd>
          <dt>Shards</dt>
          <dd>Número de shards creados para este índice</dd>
          <dt>Segmentos</dt>
          <dd>Número de segmentos de este índice</dd>
          <dt>Réplicas</dt>
          <dd>Número de réplicas del shard primario en este índice</dd>
          <dt>Memoria</dt>
          <dd>Cuánta memoria se usa para este índice</dd>
          <dt>Salud</dt>
          <dd>La salud del índice (verde, amarillo o rojo)</dd>
          <dt>Estado</dt>
          <dd>Si un índice está abierto o cerrado</dd>
          <dt>Fecha de creación</dt>
          <dd>Cuándo se creó el índice</dd>
          <dt>Operaciones de fase de consulta actual</dt>
          <dd>Búsquedas que se ejecutan actualmente en los shards primarios del índice</dd>
          <dt>UUID</dt>
          <dd>El UUID interno del índice</dd>
          <dt>Caliente/Tibio</dt>
          <dd>Si el índice está en nodos calientes o tibios</dd>
          <dt>Shards/Nodo</dt>
          <dd>El número máximo de shards del índice que se permiten en un nodo</dd>
          <dt>Versión ES</dt>
          <dd>La versión con la que se creó el índice</dd>
          <dt>Disco por documento</dt>
          <dd>El disco promedio usado por documento</dd>
          <dt>Códec</dt>
          <dd>El códec de compresión del índice</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-format-list-checks" />&nbsp;
          Tareas de ES
        </h6>
        <p>
          La pestaña Tareas de ES muestra una tabla con información de cada tarea de OpenSearch/Elasticsearch.
          Usa el menú desplegable de configuración de columnas para cambiar qué campos se muestran.
        </p>
        <p>
          Cuando las sesiones se almacenan en OpenSearch/Elasticsearch, la pestaña también puede mostrar las últimas 100 o las 25 búsquedas de sesiones más lentas que este visor ha terminado desde que se inició.
          Transcurrido es cuánto esperó el visor, y Tiempo de ES es cuánto tardó la búsqueda según OpenSearch/Elasticsearch.
          La obtención de las páginas siguientes de una búsqueda grande solo aparece si es de las más lentas o falla.
          Solo un <code>dbAdmin</code> ve el texto y los errores de las búsquedas.
          Las búsquedas que el visor ejecuta en segundo plano tienen como usuario un nombre entre paréntesis, como <code>(hunt:userid)</code>, <code>(cron:userid)</code> para una consulta periódica o <code>(featherprint)</code>.
        </p>
        <dl class="dl-horizontal">
          <dt>Acción</dt>
          <dd>La acción que está realizando la tarea</dd>
          <dt>Descripción</dt>
          <dd>Más detalles sobre la acción que se está realizando</dd>
          <dt>Hora de inicio</dt>
          <dd>La hora en que se inició la tarea (la tarea se quita de esta lista al completarse)</dd>
          <dt>Tiempo de ejecución</dt>
          <dd>La cantidad de tiempo que ha tomado la tarea</dd>
          <dt>Hijos</dt>
          <dd>El número de tareas hijas asociadas a esta tarea</dd>
          <dt>Usuario</dt>
          <dd>El usuario de Arkime que inició la tarea</dd>
          <dt>Cancelable</dt>
          <dd>Si la tarea se puede detener</dd>
          <dt>ID</dt>
          <dd>El id de la tarea</dd>
          <dt>Tipo</dt>
          <dd>El tipo de tarea</dd>
        </dl>
        <p>
          <em>
            <strong>Consejo:</strong>
            Un <code>dbAdmin</code> puede cancelar una tarea haciendo clic en el botón
            <v-icon icon="mdi-delete" />, o todas las tareas cancelables con "Cancelar todas las tareas".
            Esto es útil cuando ejecutas una consulta que está tardando más de lo previsto.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-sitemap" />&nbsp;
          Shards de ES
        </h6>
        <p>
          La pestaña Shards de ES muestra una matriz con los índices y los nodos de ES.
          Cada celda indica el número de shards que ese índice tiene en ese nodo en particular.
          <span class="arkime-badge arkime-badge--grey">Gris</span> significa que es un shard alterno y el
          <span
            class="arkime-badge"
            :style="{backgroundColor: 'rgb(var(--v-theme-primary))', color: 'rgb(var(--v-theme-button-fg))'}">otro color</span> significa que es un shard primario.
          Pasa el cursor sobre una celda para obtener más información.
          Un <code>dbAdmin</code> puede explicar por qué un shard no está asignado, o eliminar los shards sin asignar.
        </p>
        <h6>
          <v-icon icon="mdi-lifebuoy" />&nbsp;
          Recuperación de ES
        </h6>
        <p>
          La pestaña Recuperación de ES muestra una tabla con información de cada recuperación de índice de
          OpenSearch/Elasticsearch.  De forma predeterminada solo muestra información de los índices que aún esperan ser recuperados.
          Es una vista sencilla de la API <code>/_cat/recovery</code> de OpenSearch/Elasticsearch.
        </p>
        <dl class="dl-horizontal">
          <dt>Índice</dt>
          <dd>El nombre del índice</dd>
          <dt>Shard</dt>
          <dd>El número de shard</dd>
          <dt>Tiempo</dt>
          <dd>El tiempo de recuperación</dd>
          <dt>Tipo</dt>
          <dd>El tipo de recuperación</dd>
          <dt>Etapa</dt>
          <dd>La etapa de la recuperación</dd>
          <dt>Host origen</dt>
          <dd>El host de origen</dd>
          <dt>Nodo origen</dt>
          <dd>El nombre del nodo de origen</dd>
          <dt>Host destino</dt>
          <dd>El host de destino</dd>
          <dt>Nodo destino</dt>
          <dd>El nombre del nodo de destino</dd>
          <dt>Archivos</dt>
          <dd>El número de archivos por recuperar</dd>
          <dt>Archivos recuperados</dt>
          <dd>Los archivos recuperados</dd>
          <dt>Archivos %</dt>
          <dd>El porcentaje de archivos recuperados</dd>
          <dt>Total de archivos</dt>
          <dd>El número total de archivos</dd>
          <dt>Bytes</dt>
          <dd>El número de bytes por recuperar</dd>
          <dt>Bytes recuperados</dt>
          <dd>Los bytes recuperados</dd>
          <dt>Bytes %</dt>
          <dd>El porcentaje de bytes recuperados</dd>
          <dt>Total de bytes</dt>
          <dd>El número total de bytes</dd>
          <dt>Translog</dt>
          <dd>El número de operaciones de translog por recuperar</dd>
          <dt>Translog recuperado</dt>
          <dd>Las operaciones de translog recuperadas</dd>
          <dt>Translog %</dt>
          <dd>El porcentaje de operaciones de translog recuperadas</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-database" />&nbsp;
          Arkstore, ClickHouse, PostgreSQL &amp; SQLite
        </h6>
        <p>
          Cuando las sesiones se almacenan en arkstore, la pestaña Estadísticas de AS muestra su tamaño en disco, la memoria y las búsquedas del visor, y
          lo llena que está cada caché y con qué frecuencia tiene la respuesta. Cada visor tiene su propia memoria, búsquedas y cachés.
          La pestaña Índices de AS muestra las sesiones, el tamaño y el intervalo de tiempo de cada índice, y la pestaña Consultas de AS las búsquedas en ejecución y en cola.
          Un <code>dbAdmin</code> puede detener una búsqueda y eliminar (con privilegios de eliminación de datos) un índice.
        </p>
        <p>
          Cuando las sesiones se almacenan en ClickHouse, las pestañas Consultas de CH y Particiones de CH muestran las consultas en ejecución y el
          tamaño, las filas y la memoria de cada partición. Cuando la base de datos del clúster o la de usuarios es PostgreSQL, las pestañas Consultas de PG y Tablas de PG
          muestran lo mismo para sus consultas y tablas.
          Un <code>dbAdmin</code> puede detener una consulta, optimizar o eliminar (con privilegios de eliminación de datos) una partición, y aplicar vacuum a una tabla.
        </p>
        <p>
          Las pestañas Consultas de AS y Consultas de CH pueden mostrar las consultas en ejecución, o las últimas 100 o las 25 más lentas que este visor ha terminado desde que se inició.
          Solo un <code>dbAdmin</code> ve el texto y los errores de las consultas.
          Las búsquedas que el visor ejecuta en segundo plano tienen como usuario un nombre entre paréntesis, como <code>(hunt:userid)</code>, <code>(cron:userid)</code> para una consulta periódica o <code>(featherprint)</code>.
        </p>
        <p>
          Cuando la base de datos del clúster o la de usuarios es SQLite, la pestaña SQLite muestra el tamaño de cada archivo, el espacio libre en su disco y
          las filas y el tamaño de cada tabla. Las tablas se cuentan como máximo una vez por minuto, con menos frecuencia si la base de datos es grande.
        </p>
      </div>

      <hr>

      <!-- HISTORY -->
      <h3 id="history">
        <v-icon icon="mdi-history" />&nbsp;
        Historial
      </h3>
      <p>
        La página Historial permite ver las acciones y consultas de Arkime.
        Sirve tanto de historial para un usuario como de herramienta de auditoría
        para un administrador. Un usuario que no es administrador solo puede ver sus propias acciones. Un usuario
        administrador puede ver las acciones de todos los usuarios.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-magnify" /> Buscar</dt>
        <dd>
          El texto simple, sin <code>==</code>, <code>!=</code>, <code>&lt;</code> ni <code>&gt;</code>,
          encuentra los elementos del historial cuya expresión, usuario, API o vista lo contienen.
          Cualquier otra cosa es una expresión sobre los campos del historial, por ejemplo
          <code>api == /api/sessions &amp;&amp; query.time &gt; 1000</code> o <code>records.filtered == 0</code>.
          Los campos son <code>user</code>, <code>api</code>, <code>method</code>, <code>page</code>,
          <code>expression</code>, <code>view</code>, <code>view.expression</code>, <code>query</code>,
          <code>range</code> (segundos), <code>query.time</code> (milisegundos), <code>records.returned</code>,
          <code>records.filtered</code> y <code>records.total</code>; los administradores también pueden buscar en <code>forced.expression</code>.
          Combínelos con <code>&amp;&amp;</code>, <code>||</code>, <code>!</code> y paréntesis, y compare con
          los comodines <code>*</code> y <code>?</code>, listas como <code>[GET,POST]</code>, <code>/regex/</code> y <code>EXISTS!</code>;
          en los campos de expresión, vista y consulta, <code>*text*</code> no distingue mayúsculas de minúsculas.
          Los campos y valores se autocompletan mientras escribe, y <v-icon icon="mdi-arrow-expand" /> abre un editor más grande.
        </dd>
        <dt><v-icon icon="mdi-clock-outline" /> Rango de tiempo</dt>
        <dd>Filtra el historial por un rango de tiempo con los controles de tiempo debajo de la barra de búsqueda.</dd>
        <dt><v-icon icon="mdi-account-circle" /> Todo / Mi</dt>
        <dd>Los administradores pueden alternar entre ver el historial de todos y solo el suyo. Una búsqueda con <code>user ==</code> o <code>user !=</code> elige los usuarios por sí misma, por lo que el botón se desactiva mientras tanto.</dd>
        <dt><v-icon icon="mdi-sort" /> Ordenar</dt>
        <dd>Ordena el historial haciendo clic en cualquier encabezado de columna.</dd>
        <dt><v-icon icon="mdi-plus" /> Expandir</dt>
        <dd>Muestra más información sobre un elemento del historial.</dd>
        <dt><v-icon icon="mdi-folder-open" /> Abrir</dt>
        <dd>
          "Va" al elemento del historial, abriendo la página desde la que se emitió la acción o consulta.
          Solo está disponible para las solicitudes GET principales de una página dentro de la aplicación.
        </dd>
        <dt><v-icon icon="mdi-trash-can-outline" /> Eliminar</dt>
        <dd>Los administradores con privilegios de eliminación de datos pueden eliminar elementos del historial.</dd>
      </dl>

      <hr>

      <!-- UPLOAD -->
      <h3 id="upload">
        <v-icon icon="mdi-tray-arrow-up" />&nbsp;
        Subir
      </h3>
      <p>
        La página Subir sube un archivo PCAP para que Arkime lo procese, con etiquetas opcionales separadas por comas que se agregan a sus sesiones.
        Solo aparece cuando tu administrador configuró un <code>uploadCommand</code> y tienes uno de los
        <code>uploadRoles</code> (arkimeUser de forma predeterminada).
      </p>

      <hr>

      <!-- SETTINGS -->
      <h3 id="settings">
        <v-icon icon="mdi-cog" />&nbsp;
        Configuración
      </h3>
      <p>
        La página Configuración permite administrar los ajustes generales de cada usuario y está separada en distintas pestañas.
        Un administrador puede actualizar la configuración de cualquier usuario.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-cog" />&nbsp;
          General
        </h6>
        <div>
          Aquí, un usuario puede:
          <ul>
            <li>Administrar su formato de zona horaria (local, local con zona horaria o UTC) y si se muestran los milisegundos</li>
            <li>Establecer su página de inicio (Arkime, Sesiones o Detecciones)</li>
            <li>Establecer la gravedad más baja que muestra un punto en el menú Detecciones (Alta, Media, Baja, Info o Desactivado)</li>
            <li>Establecer qué pestaña del detalle de sesión se abre primero (Detalles, Paquetes, Shark o la última usada)</li>
            <li>Establecer su formato predeterminado de paquetes del detalle de sesión</li>
            <li>Establecer su número predeterminado de paquetes devueltos</li>
            <li>Establecer el valor predeterminado para mostrar u ocultar la información de los paquetes (marcas de tiempo)</li>
            <li>Administrar si se emite una consulta al cargar la página Sesiones</li>
            <li>Establecer su orden predeterminado de la tabla de Sesiones</li>
            <li>Establecer su campo predeterminado de Gráfico SPI</li>
            <li>Establecer sus campos de origen y de destino predeterminados de Conexiones, que usan los gráficos de conexiones de Gráfico SPI</li>
            <li>Elegir hasta 4 Filtros de datos de línea de tiempo, las métricas que ofrecen los gráficos de línea de tiempo y Gráfico SPI</li>
            <li>Ocultar las etiquetas de las sesiones</li>
          </ul>
        </div>
        <h6>
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Paneles de Arkime
        </h6>
        <p>
          Aquí, un usuario puede renombrar, compartir, reordenar los widgets, establecer como predeterminado y eliminar los
          <a href="help#arkime">paneles</a> que creó o que se compartieron con él.
          Los widgets en sí se editan en la página Arkime.
        </p>
        <h6>
          <v-icon icon="mdi-view-column" />&nbsp;
          Diseños de columnas, campos de información &amp; Vista SPI
        </h6>
        <p>
          Aquí, un usuario puede editar, compartir y eliminar sus diseños guardados de columnas de la tabla de Sesiones, de campos de la columna Info
          y de campos de Vista SPI, incluido el orden de los campos (y el ordenamiento, en los diseños de columnas).
        </p>
        <h6>
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Gráficos SPI
        </h6>
        <p>
          Aquí, un usuario puede abrir, editar, compartir y eliminar los <a href="help#savedGraphs">gráficos guardados en la página Gráfico SPI</a>.
        </p>
        <h6>
          <v-icon icon="mdi-brush" />&nbsp;
          Temas
        </h6>
        <p>
          Aquí, un usuario puede elegir entre varios temas de interfaz predefinidos, y un logotipo.
          El tema se guarda en tu cuenta y se aplica en todas las aplicaciones de Arkime.
          Si se siente aventurero y quizá un poco temerario, puede crear su propio tema personalizado y compartirlo.
          <br>
          <em>
            <strong>Nota:</strong>
            Ten cuidado con esta función: es fácil dejar la interfaz completamente inutilizable.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-lock" />&nbsp;
          Contraseña
        </h6>
        <p>
          Aquí, un usuario puede actualizar su contraseña.
        </p>
        <h6>
          <v-icon icon="mdi-two-factor-authentication" />&nbsp;
          Autenticación de dos factores
        </h6>
        <p>
          Aquí, un administrador puede activar la autenticación de dos factores en su cuenta escaneando un código QR
          con una aplicación de autenticación, o desactivarla con un código.
        </p>
        <h6>
          <v-icon icon="mdi-eye" />&nbsp;
          Vistas
        </h6>
        <p>
          Aquí, un usuario puede administrar las vistas guardadas: actualizarlas, eliminarlas, copiarlas, compartirlas o transferirlas a otro usuario.
          Un usuario también puede crear una vista nueva en esta sección.
          Consulta la sección <a
            href="help#views"
            class="no-decoration">Vistas</a> para más información.
        </p>
        <h6>
          <v-icon icon="mdi-format-list-bulleted" />&nbsp;
          Accesos directos
        </h6>
        <p>
          Aquí, un usuario puede crear, actualizar y eliminar accesos directos.
          Los accesos directos son listas de IP, cadenas o números que se pueden usar en las consultas de búsqueda.
          Por ejemplo, crea una lista de IP y úsala en una expresión
          de consulta <code>ip.src == $MY_IPS</code>. Los usuarios pueden compartir
          accesos directos con usuarios específicos indicando el userId de cada usuario.
          Los usuarios pueden compartir accesos directos con varios usuarios compartiéndolos con
          roles. Por ejemplo, compartir con el rol "arkimeUser" compartirá
          el acceso directo con cualquier usuario que tenga acceso a Arkime.
          <br>
          <strong>Consejo:</strong> Usa <code>$</code> para autocompletar accesos directos
          en las expresiones de búsqueda.
          <br>
          <strong>Nota:</strong> Si tus clústeres están configurados con usersElasticsearch
          y cronQueries, los accesos directos se sincronizarán entre los clústeres y estarán disponibles
          para usarse en todos los clústeres que tengan acceso al usersElasticsearch.
          <a
            href="https://arkime.com/settings#userselasticsearch"
            class="no-decoration">
            Consulta la configuración para más información.
          </a>
          Los accesos directos pueden tardar hasta un minuto en sincronizarse con todos los clústeres.
        </p>
        <h6>
          <v-icon icon="mdi-bell" />&nbsp;
          Notificadores
        </h6>
        <p>
          Aquí, un usuario <strong>administrador</strong> puede crear, actualizar, probar, compartir y eliminar notificadores.
          Los notificadores disponibles son Slack, Microsoft Teams, correo electrónico, Twilio, Pushover, Syslog y SNMP.
          Los notificadores se pueden usar para alertar a los usuarios de que las consultas periódicas encontraron sesiones coincidentes o de que las búsquedas de paquetes tienen coincidencias.
          Los notificadores alertan cada <strong>10</strong> minutos si hay coincidencias <strong>nuevas</strong>.
        </p>
      </div>

      <hr>

      <!-- ADMIN -->
      <h3 id="admin">
        <v-icon icon="mdi-shield-crown-outline" />&nbsp;
        Administración
      </h3>
      <p>
        La sección Administración del menú Sistema, en la barra de navegación, contiene las páginas de administración.
        Cada página solo se lista para los usuarios que pueden usarla, y la sección se oculta si no puedes usar ninguna de ellas.
      </p>
      <div>
        <h6 id="users">
          <v-icon icon="mdi-account-multiple" />&nbsp;
          Usuarios
        </h6>
        <p>
          La página Usuarios es donde un <code>usersAdmin</code> puede agregar, modificar y eliminar tanto Usuarios como Roles para todo el ecosistema de Arkime.
          Arkime tiene Roles integrados que controlan cómo se accede a los distintos subsistemas.
          También puedes crear Roles definidos por el usuario que se usan para compartir distintos elementos.
          Se admite una herencia básica de roles, así que si creas un rol 'team' y le asignas el rol cont3xtUser,
          cualquier usuario al que se le asigne el nuevo rol 'team' también tendrá asignado el rol 'cont3xtUser'.
          Un rol definido por el usuario puede nombrar Asignadores de Roles, que pueden agregar y quitar usuarios de ese rol en la página Roles.
        </p>

        <p>Roles del sistema:</p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>superAdmin</dt>
          <dd>Tiene asignados todos los roles del sistema. Solo otro superAdmin puede asignarlo. Los usuarios con superAdmin asignado son los únicos que pueden asignar roles Admin a otros usuarios.</dd>
          <dt>usersAdmin</dt>
          <dd>Puede usar la página Usuarios para agregar, modificar y eliminar usuarios, excepto los usuarios superAdmin. Los usuarios con usersAdmin asignado pueden quitar roles Admin, pero no asignarlos a otros usuarios.</dd>
          <dt>arkimeAdmin</dt>
          <dd>Puede configurar Arkime y ver los datos de otros usuarios de Arkime, y se le asigna automáticamente el rol arkimeUser.</dd>
          <dt>arkimeUser</dt>
          <dd>Puede usar la aplicación del visor de Arkime</dd>
          <dt>cont3xtAdmin</dt>
          <dd>Puede configurar Cont3xt y ver los datos de otros usuarios de Cont3xt, y se le asigna automáticamente el rol cont3xtUser.</dd>
          <dt>cont3xtUser</dt>
          <dd>Puede usar la aplicación Cont3xt</dd>
          <dt>parliamentAdmin</dt>
          <dd>Puede configurar el Parliament, y se le asigna automáticamente el rol parliamentUser.</dd>
          <dt>parliamentUser</dt>
          <dd>Puede descartar problemas y notificaciones del Parliament. A diferencia de otros roles, el Parliament no requiere que se tenga un rol para usarlo como panel</dd>
          <dt>wiseAdmin</dt>
          <dd>Puede configurar WISE, y se le asigna automáticamente el rol wiseUser.</dd>
          <dt>wiseUser</dt>
          <dd>Puede usar la interfaz de WISE para hacer consultas y ver estadísticas</dd>
          <dt>dbAdmin</dt>
          <dd>Puede usar la página de administración Base de datos y las acciones de índices, shards y tareas de ES. Combínalo con arkimeUser, que el visor exige para dejar entrar a cualquiera.</dd>
          <dt>mcpUser</dt>
          <dd>Puede usar el endpoint MCP (Model Context Protocol), junto con el rol de usuario propio de la aplicación.</dd>
        </dl>

        <p>
          A medida que agregues cada usuario, tendrás que asignar y a veces cambiar los permisos predeterminados.
          En un rol, cada permiso puede estar heredado, activado o desactivado.
        </p>

        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Habilitado</dt>
          <dd>Si este usuario/rol realmente se puede usar</dd>
          <dt>Interfaz Web</dt>
          <dd>Si este usuario puede usar la interfaz web, o solo llamadas a la API</dd>
          <dt>Encabezado de Autenticación Web</dt>
          <dd>Si este usuario se puede autenticar con el ajuste Encabezado de Autenticación Web, o solo con digest</dd>
          <dt>Desactivar Búsqueda de Correo Electrónico de Arkime</dt>
          <dd>Si el usuario puede usar los criterios de búsqueda email.*; seguirá viendo los campos de correo electrónico al abrir una sesión, solo que no podrá buscarlos.</dd>
          <dt>Desactivar Eliminación de Datos de Arkime</dt>
          <dd>Si el usuario puede eliminar datos, como las etiquetas</dd>
          <dt>Desactivar Búsqueda de Arkime</dt>
          <dd>Si el usuario puede crear nuevas búsquedas de paquetes de Arkime</dd>
          <dt>Ocultar Página de Estadísticas de Arkime</dt>
          <dd>Si el usuario puede ver las pestañas de Estadísticas de Arkime</dd>
          <dt>Ocultar Página de Archivos de Arkime</dt>
          <dd>Si el usuario puede ver la página Archivos de Arkime</dd>
          <dt>Ocultar Detecciones de Arkime</dt>
          <dd>Si el usuario puede ver la página Detecciones. Las detecciones no se filtran por la expresión forzada</dd>
          <dt>Ocultar Featherprint</dt>
          <dd>Si el usuario puede ver la página Featherprint. Los dispositivos y alertas de Featherprint no se filtran por la expresión forzada</dd>
          <dt>Ocultar PCAP de Arkime</dt>
          <dd>Si, al abrir una sesión, el usuario ve la sección PCAP</dd>
          <dt>Desactivar Descarga de PCAP de Arkime</dt>
          <dd>Si el usuario puede descargar archivos PCAP</dd>
          <dt>Expresión Forzada</dt>
          <dd>Una expresión de búsqueda de Arkime que se agrega silenciosamente a todas las consultas. Útil para limitar a qué sesiones se puede acceder (p. ej., qué nodos o IP).</dd>
          <dt>Límite de Tiempo de Consulta</dt>
          <dd>Restringe la ventana de tiempo máxima de una consulta</dd>
        </dl>
        <p>
          Un <code>usersAdmin</code> también puede ver el historial de un usuario, descargar los usuarios como CSV y (con <code>arkimeAdmin</code>)
          cambiar la configuración de un usuario.
          Busca <code>!role</code> para encontrar los usuarios sin un rol.
        </p>

        <h6 id="roles">
          <v-icon icon="mdi-account-key" />&nbsp;
          Roles
        </h6>
        <p>
          La página Roles lista los roles definidos por el usuario de los que eres Asignador de Roles,
          y te permite agregarles y quitarles usuarios.
        </p>

        <h6 id="banner">
          <v-icon icon="mdi-bullhorn" />&nbsp;
          Banner
        </h6>
        <p>
          Un <code>arkimeAdmin</code> puede mostrar un banner en la parte superior del visor: un mensaje de información, de advertencia o crítico,
          con un efecto opcional de marquesina, parpadeo o arcoíris, y una hora opcional en la que deja de mostrarse.
          "Sincronizar con todas las aplicaciones" ( <v-icon icon="mdi-sync" /> ) copia el banner a Cont3xt, Parliament y WISE.
          Los usuarios pueden cerrar el banner, y vuelve a aparecer cuando se modifica.
        </p>

        <h6 id="esadmin">
          <v-icon icon="mdi-database-cog" />&nbsp;
          Base de datos
        </h6>
        <p>
          Un <code>dbAdmin</code> puede cambiar aquí la configuración del clúster de OpenSearch/Elasticsearch, como las marcas de agua de disco, la asignación de shards,
          los límites de recuperación y de rebalanceo, y el número de shards y réplicas de los nuevos índices de sesiones,
          y puede reintentar los shards fallidos, vaciar (flush), limpiar la caché o desinundar el clúster.
          Solo se muestra cuando el clúster usa OpenSearch/Elasticsearch.
          <strong>Ten cuidado</strong>: estos ajustes cambian todo el clúster.
        </p>

        <h6 id="featherprintadmin">
          <v-icon icon="mdi-fingerprint" />&nbsp;
          Featherprint
        </h6>
        <p>
          Un <code>arkimeAdmin</code> puede ver aquí los ajustes, los valores predeterminados y las subredes vigiladas de <a href="help#featherprint">Featherprint</a>,
          y hacer clic en "Analizar ahora" para ejecutar el análisis en segundo plano de inmediato en lugar de esperar al siguiente.
          La página es de solo lectura: los ajustes provienen de los ajustes <code>featherprint*</code> y de las secciones
          <code>[featherprint-defaults]</code> y <code>[featherprint-subnet]</code> del archivo de configuración,
          que listan las subredes que se vigilan y qué cambios generan alertas.
          El análisis solo se ejecuta en el visor que ejecuta las consultas periódicas (<code>cronQueries</code>).
          Sus alertas son detecciones, y <code>detectionsTriageRoles</code> controla quién puede hacerles el triaje.
        </p>

        <h6 id="viewconfig">
          <v-icon icon="mdi-cog-outline" />&nbsp;
          Ver configuración
        </h6>
        <p>
          Muestra la configuración con la que el visor se está ejecutando realmente, incluidas las anulaciones <code>-o</code> de la línea de comandos y los ajustes
          que provienen del entorno, con los secretos ocultos.
          Filtra por clave o por valor, y compara con otro nodo para ver solo las diferencias.
          Quién puede verla se establece con <code>viewConfigMode</code>: superAdmin (el valor predeterminado), appAdmin (arkimeAdmin) u off.
          Si usas la autenticación de dos factores, se te pedirá un código.
        </p>
      </div>

      <hr>

      <!-- HOT KEYS -->
      <h3 id="hotkeys">
        <v-icon icon="mdi-keyboard-outline" />&nbsp;
        Atajos de teclado
      </h3>
      <p>
        Mantén presionada <code>shift</code> y presiona una tecla. Los atajos de teclado no funcionan mientras escribes en un campo de entrada.
        Mientras <code>shift</code> está presionada, los iconos del búho, de búsqueda y de tiempo muestran sus teclas.
      </p>
      <p>
        <code>'shift + Q'</code> - pone el foco en la barra de consulta (o en el cuadro de filtro en las páginas Featherprint, Archivos, Historial y Estadísticas)
        <br>
        <code>'shift + T'</code> - abre el selector de rango de tiempo
        <br>
        <code>'shift + A'</code> - va a la página Arkime
        <br>
        <code>'shift + S'</code> - va a la página Sesiones
        <br>
        <code>'shift + V'</code> - va a la página Vista SPI
        <br>
        <code>'shift + G'</code> - va a la página Gráfico SPI
        <br>
        <code>'shift + C'</code> - va al gráfico Conexiones en Gráfico SPI
        <br>
        <code>'shift + U'</code> - va a la página Búsqueda
        <br>
        <code>'shift + I'</code> - va a la página Estadísticas
        <br>
        <code>'shift + H'</code> - va a esta página de Ayuda
        <br>
        <code>'shift + enter'</code> - ejecuta la búsqueda/actualiza
        <br>
        <code>'esc'</code> - quita el foco de cualquier campo de entrada, cierra las ventanas emergentes y cierra el diálogo de ayuda de atajos de teclado
        <br>
        <code>'?'</code> - te muestra el diálogo de ayuda de atajos de teclado
      </p>

      <hr>

      <!-- FIELDS -->
      <HelpFields :text="fieldsText">
        <v-icon icon="mdi-format-list-bulleted" />&nbsp;
        Campos
      </HelpFields>
    </div> <!-- End of page content -->
  </div> <!-- /help content -->
</template>

<script>
import helpPage from './helpPage.js';

export default {
  name: 'HelpEs',
  mixins: [helpPage],
  data () {
    return {
      // the side nav's text: one for every id in HelpNav.vue
      navTitles: {
        about: 'Acerca de',
        links: 'Enlaces',
        credits: 'Créditos',
        navigation: 'Navegación',
        search: 'Barra de búsqueda',
        searchControls: 'Controles',
        basic: 'Consulta básica',
        timebounding: 'Rango de tiempo',
        stringSearch: 'Cadenas',
        ipSearch: 'IP',
        numericSearch: 'Numérica',
        dateSearch: 'Fechas',
        fieldExistsSearch: 'Existencia de campo',
        shortcutSearch: 'Accesos directos',
        examples: 'Ejemplos',
        arkime: 'Arkime',
        dashboards: 'Paneles',
        widgets: 'Widgets',
        dashboardVariables: 'Controles de filtro',
        sessions: 'Sesiones',
        views: 'Vistas',
        actions: 'Acciones',
        visualizations: 'Visualizaciones',
        sessionsTable: 'Tabla de sesiones',
        sessionDetail: 'Detalle de sesión',
        valueMenu: 'Menús de valor',
        spiview: 'Vista SPI',
        spigraph: 'Gráfico SPI',
        spigraphTypes: 'Tipos de gráfico',
        spigraphSettings: 'Configuración del gráfico',
        savedGraphs: 'Gráficos guardados',
        connections: 'Gráficos de conexiones',
        hunt: 'Búsqueda',
        detections: 'Detecciones',
        featherprint: 'Featherprint',
        files: 'Archivos',
        stats: 'Estadísticas',
        history: 'Historial',
        upload: 'Subir',
        settings: 'Configuración',
        admin: 'Administración',
        users: 'Usuarios',
        roles: 'Roles',
        banner: 'Banner',
        esadmin: 'Base de datos',
        featherprintadmin: 'Featherprint',
        viewconfig: 'Ver configuración',
        hotkeys: 'Atajos de teclado',
        fields: 'Campos'
      },
      // the field list's text (HelpFields.vue)
      fieldsText: {
        name: 'Nombre',
        field: 'Campo',
        dbField: 'Campo de base de datos',
        operators: 'Operadores',
        dataType: 'Tipo de dato',
        what: '¿Qué es?',
        hideDbFields: 'Ocultar campos de base de datos',
        displayDbFields: 'Mostrar campos de base de datos',
        noResults: 'Ningún resultado coincide con su búsqueda',
        // a field's data type
        types: {
          ip: 'ip',
          lotermfield: 'cadena en minúsculas',
          termfield: 'cadena con mayúsculas y minúsculas',
          uptermfield: 'cadena en mayúsculas',
          integer: 'entero',
          seconds: 'fecha y hora'
        }
      },
      // the oldest tshark Arkime takes in each series, as tsharkMinText lists
      // them: keep {version} and {series}
      tsharkText: {
        min: '{version} o posterior en {series}',
        minNewest: '{version} o posterior en {series} y series más recientes'
      }
    };
  }
};
</script>
