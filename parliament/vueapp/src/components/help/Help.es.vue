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
              title="Acerca de" />
            <v-list-item
              href="help#dashboard"
              prepend-icon="mdi-speedometer"
              title="Panel" />
            <v-list-item
              href="help#issues"
              prepend-icon="mdi-alert"
              title="Problemas" />
            <v-list-item
              href="help#settings"
              prepend-icon="mdi-cog-outline"
              title="Configuración" />
            <v-list-item
              href="help#general"
              title="General"
              class="nested" />
            <v-list-item
              href="help#notifiers"
              title="Notificadores"
              class="nested" />
            <v-list-item
              href="help#themes"
              title="Temas"
              class="nested" />
            <v-list-item
              href="help#admin"
              prepend-icon="mdi-shield-crown-outline"
              title="Administración" />
          </v-list>
        </v-col>

        <v-col class="mt-2 mb-3">
          <!-- about -->
          <h2 id="about">
            <v-icon icon="mdi-help-circle" />&nbsp;
            Acerca de
          </h2>
          <p class="lead">
            <strong>
              El Parliament contiene una lista agrupada de tus clústeres de Arkime.
            </strong>
          </p>
          <p class="lead">
            El Parliament permite a los usuarios ver el estado de cada clúster de Arkime y
            navegar a cada clúster.
          </p>
          <!-- /about -->

          <v-divider class="my-3" />

          <!-- dashboard -->
          <h2 id="dashboard">
            <v-icon icon="mdi-speedometer" />&nbsp;
            Panel del Parliament
          </h2>
          <p class="lead">
            El panel del Parliament incluye los enlaces, la salud de ES y los problemas de cada clúster de Arkime.
          </p>
          <p>
            La página del panel permite a los usuarios ver los Arkime de tu Parliament e interactuar con ellos.
            Puedes buscar Arkime en tu Parliament, cambiar el tiempo de actualización de los datos
            (15 segundos es el valor predeterminado),
            y pasar el cursor sobre los problemas y los estados de salud de ES para obtener más información.
          </p>
          <p>
            <strong>Una vez que haya iniciado sesión</strong>, un parliamentUser puede reconocer e ignorar los problemas de cada clúster.
            Un parliamentAdmin puede actualizar el Parliament cuando está en Modo de Edición. Para entrar en este modo, activa el interruptor de la parte superior derecha
            (debajo de la barra de navegación). Ahora puedes agregar, actualizar, eliminar y reordenar los grupos y clústeres de tu Parliament.
          </p>
          <p>
            Cada clúster puede tener dos URL, una para las personas y otra para Parliament:
          </p>
          <ul>
            <li>
              <strong>URL del clúster (para usuarios):</strong>
              La dirección que los usuarios abren en su navegador para acceder a este Arkime. Los enlaces de Parliament llevan aquí, así que usa la dirección del proxy inverso si hay uno.
            </li>
            <li>
              <strong>URL local (para Parliament):</strong>
              La dirección que usa el propio Parliament para obtener la salud y las estadísticas directamente del visor, sin un proxy inverso de por medio. Los usuarios nunca la ven. Déjala en blanco para usar la URL del clúster.
            </li>
          </ul>
          <p>
            Usa el botón <strong>Prueba</strong> junto a cada URL para comprobarla. Con la URL del clúster abre la dirección en una pestaña nueva; con la URL local, el propio Parliament se conecta y muestra el resultado.
          </p>
          <p>
            Cada clúster tiene un tipo que controla lo que el Parliament hace con él:
          </p>
          <ul>
            <li>
              <strong>Normal:</strong>
              alertas, estadísticas, salud y un enlace al clúster.
            </li>
            <li>
              <strong>Sin Alertas:</strong>
              estadísticas, salud y un enlace al clúster, pero sin alertas.
            </li>
            <li>
              <strong>Multivisor:</strong>
              salud y un enlace al clúster, pero sin alertas ni estadísticas.
            </li>
            <li>
              <strong>Deshabilitado:</strong>
              sin alertas, estadísticas, salud ni enlace al clúster.
            </li>
          </ul>
          <!-- /dashboard -->

          <v-divider class="my-3" />

          <!-- issues -->
          <h2 id="issues">
            <v-icon icon="mdi-alert" />&nbsp;
            Problemas
          </h2>
          <p class="lead">
            La página de problemas contiene una lista de los problemas que está experimentando tu Parliament.
          </p>
          <p>
            <strong>Una vez que hayan iniciado sesión</strong>, un parliamentUser y un parliamentAdmin
            pueden ignorar, reconocer y eliminar los problemas reconocidos de todos los clústeres.
          </p>
          <p>
            <v-icon icon="mdi-check" />&nbsp;
            Los <strong>problemas reconocidos</strong> no aparecerán en la página principal del Parliament,
            pero permanecerán aquí (atenuados en gris) hasta que se eliminen
            (con el botón de la papelera o esperando a que se eliminen automáticamente después del tiempo establecido).
          </p>
          <p>
            <v-icon icon="mdi-eye-off" />&nbsp;
            Los <strong>problemas ignorados</strong> no aparecerán en la página principal del Parliament,
            pero permanecerán aquí (atenuados en gris) hasta que se dejen de ignorar
            (con el botón desplegable de ignorar o automáticamente cuando haya vencido el tiempo de ignorar establecido).
          </p>

          <p>
            Los tipos de problemas incluyen:
          </p>
          <ul>
            <li>
              <strong>ES Caído:</strong>
              No se pudo acceder a OpenSearch/Elasticsearch
              <em class="text-medium-emphasis">(se puede ajustar en Configuración)</em>.
            </li>
            <li>
              <strong>Desactualizado:</strong>
              El nodo de captura no se ha registrado
              <em class="text-medium-emphasis">(se puede ajustar en Configuración)</em>.
            </li>
            <li>
              <strong>Pocos Paquetes:</strong>
              El nodo de captura no está recibiendo muchos paquetes
              <em class="text-medium-emphasis">(se puede ajustar en Configuración)</em>.
            </li>
            <li>
              <strong>ES Rojo:</strong>
              El estado de OpenSearch/Elasticsearch que devolvió la comprobación de salud del clúster fue ROJO.
            </li>
            <li>
              <strong>ES Descartados:</strong>
              El nodo de captura está sobrecargando OpenSearch/Elasticsearch y ahora está descartando inserciones masivas (bulk).
            </li>
            <li>
              <strong>Poco Espacio en Disco:</strong>
              El nodo de captura tiene poco espacio en disco. Se puede configurar como un umbral en porcentaje o en GB. El valor predeterminado es 4%.
              <em class="text-medium-emphasis">(se puede ajustar en Configuración)</em>.
            </li>
            <li>
              <strong>Poco Espacio en Disco ES:</strong>
              Un nodo de OpenSearch/Elasticsearch tiene poco espacio en disco. Se puede configurar como un umbral en porcentaje o en GB. El valor predeterminado es 15%.
              <em class="text-medium-emphasis">(se puede ajustar en Configuración)</em>.
            </li>
          </ul>
          <!-- /issues -->

          <v-divider class="my-3" />

          <!-- settings -->
          <h2 id="settings">
            <v-icon icon="mdi-cog-outline" />&nbsp;
            Configuración
          </h2>
          <p class="lead">
            La página de configuración, en Administración dentro del menú Sistema, te permite configurar tu Parliament según tus necesidades.
          </p>
          <p>
            <em>
              <strong>Nota:</strong> Para ver esta página, debes haber iniciado sesión como parliamentAdmin.
            </em>
          </p>

          <div class="ms-4">
            <!-- general -->
            <h4 id="general">
              <v-icon icon="mdi-cog" />&nbsp;
              General
            </h4>
            <p>
              La sección general tiene algunos ajustes relacionados con los problemas de tu Parliament:
            </p>
            <ul>
              <li>
                <strong>Los nodos de captura deben registrarse con esta frecuencia</strong>
                controla cuánto puede atrasarse la marca de tiempo de un nodo del clúster respecto a la hora actual.
                Si la marca de tiempo supera este ajuste de tiempo, se agrega al clúster un problema
                <strong>Desactualizado</strong>.
                <br>
                <em class="text-medium-emphasis">
                  El valor predeterminado de este ajuste es <strong>30 segundos</strong>.
                </em>
              </li>
              <li>
                <strong>Tiempo de espera de consulta OpenSearch/Elasticsearch</strong> controla la duración máxima de la consulta de estado
                de OpenSearch/Elasticsearch. Si la consulta supera este ajuste de tiempo, se agrega al clúster un problema
                <strong>ES Caído</strong>.
                <br>
                <em class="text-medium-emphasis">
                  El valor predeterminado de este ajuste es <strong>5 segundos</strong>.
                </em>
              </li>
              <li>
                <strong>Umbral de pocos paquetes</strong> controla el número mínimo de paquetes que
                debe recibir el nodo de captura. Si el nodo de captura no está recibiendo suficientes paquetes,
                se agrega al clúster un problema <strong>Pocos Paquetes</strong>. Puedes establecer este valor
                en <strong>-1</strong> para ignorar este problema por completo. Este ajuste también incluye un
                rango de tiempo que indica cuánto debe persistir este problema antes de agregarlo al clúster.
                <br>
                <em class="text-medium-emphasis">
                  El valor predeterminado de este ajuste es <strong>0 paquetes</strong> durante
                  <strong>10 segundos</strong>.
                </em>
              </li>
              <li>
                <strong>Eliminar todos los problemas después de</strong> controla cuándo se elimina un problema si no
                ha vuelto a ocurrir. El problema se elimina del clúster cuando vence este tiempo, siempre
                que no haya vuelto a ocurrir.
                <br>
                <em class="text-medium-emphasis">
                  El valor predeterminado de este ajuste es <strong>60 minutos</strong>.
                </em>
              </li>
              <li>
                <strong>Eliminar problemas reconocidos después de</strong> controla cuándo se elimina un problema
                reconocido. El problema se elimina del clúster cuando vence este tiempo
                (para que no tengas que eliminar los problemas manualmente con el botón de la papelera).
                <br>
                <em class="text-medium-emphasis">
                  El valor predeterminado de este ajuste es <strong>15 minutos</strong>.
                </em>
              </li>
              <li>
                <strong>Umbral de poco espacio en disco del Nodo de Captura</strong> controla cuán poco espacio libre en disco
                puede tener un nodo de captura, como porcentaje o en GB. Si el espacio libre es igual o inferior a este
                umbral, se agrega al clúster un problema <strong>Poco Espacio en Disco</strong>.
                <br>
                <em class="text-medium-emphasis">
                  El valor predeterminado de este ajuste es <strong>4%</strong>.
                </em>
              </li>
              <li>
                <strong>Umbral de poco espacio en disco del Nodo ES</strong> controla cuán poco espacio libre en disco
                puede tener un nodo de OpenSearch/Elasticsearch, como porcentaje o en GB. Si el espacio libre es igual o inferior a este
                umbral, se agrega al clúster un problema <strong>Poco Espacio en Disco ES</strong>.
                <br>
                <em class="text-medium-emphasis">
                  El valor predeterminado de este ajuste es <strong>15%</strong>.
                </em>
              </li>
              <li>
                <strong>URL de WISE</strong> y <strong>URL de Cont3xt</strong> agregan a la barra de navegación botones
                que abren WISE y Cont3xt.
              </li>
              <li>
                <strong>Nombre de Host del Parliament</strong> es el nombre de host que se usa para enlazar de vuelta al
                panel del Parliament. Marca la casilla que está junto a él para incluir ese enlace en cada alerta.
              </li>
            </ul>
            <!-- /general -->

            <!-- notifiers -->
            <h4 id="notifiers">
              <v-icon
                icon="mdi-bell"
                class="me-2" />
              Notificadores
            </h4>
            <p>
              La sección de notificadores permite configurar alertas para tu Parliament.
              Se puede alertar a los usuarios mediante:
            </p>
            <ol>
              <li>
                Slack
              </li>
              <li>
                Twilio
              </li>
              <li>
                Correo electrónico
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
              <strong>Nota:</strong>
              Cada notificador se puede configurar para alertar sobre distintos tipos de problemas.
            </p>
            <!-- /notifiers -->

            <!-- themes -->
            <h4 id="themes">
              <v-icon
                icon="mdi-brush"
                class="me-2" />
              Temas
            </h4>
            <p>
              La sección de temas te permite elegir un tema o crear el tuyo.
              Los temas se guardan en tu cuenta y se aplican en todas las aplicaciones de Arkime.
            </p>
            <!-- /themes -->
          </div>
          <!-- /settings -->

          <v-divider class="my-3" />

          <!-- admin -->
          <h2 id="admin">
            <v-icon icon="mdi-shield-crown-outline" />&nbsp;
            Administración
          </h2>
          <p class="lead">
            La sección Administración del menú Sistema de la barra de navegación contiene las páginas que se usan para administrar el Parliament.
          </p>
          <ul>
            <li>
              <strong>Usuarios:</strong>
              crea y administra usuarios. Requiere el rol usersAdmin.
            </li>
            <li>
              <strong>Roles:</strong>
              administra quién está asignado a los roles que tienes permitido asignar.
            </li>
            <li>
              <strong>Banner:</strong>
              muestra un mensaje en la parte superior de cada página. Requiere el rol parliamentAdmin.
            </li>
            <li>
              <strong>Ver configuración:</strong>
              muestra la configuración con la que se está ejecutando el Parliament.
            </li>
          </ul>
          <p>
            Solo se listan las páginas a las que tienes acceso.
          </p>
          <!-- /admin -->
        </v-col>
      </v-row>
    </v-container>
  </div> <!-- /help content -->
</template>
