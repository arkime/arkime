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
              title="Sobre" />
            <v-list-item
              href="help#dashboard"
              prepend-icon="mdi-speedometer"
              title="Dashboard" />
            <v-list-item
              href="help#issues"
              prepend-icon="mdi-alert"
              title="Problemas" />
            <v-list-item
              href="help#settings"
              prepend-icon="mdi-cog-outline"
              title="Configurações" />
            <v-list-item
              href="help#general"
              title="Geral"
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
              title="Administração" />
          </v-list>
        </v-col>

        <v-col class="mt-2 mb-3">
          <!-- about -->
          <h2 id="about">
            <v-icon icon="mdi-help-circle" />&nbsp;
            Sobre
          </h2>
          <p class="lead">
            <strong>
              O Parliament contém uma lista agrupada dos seus clusters do Arkime.
            </strong>
          </p>
          <p class="lead">
            O Parliament permite que os usuários vejam o status de cada cluster do Arkime e
            naveguem até cada cluster.
          </p>
          <!-- /about -->

          <v-divider class="my-3" />

          <!-- dashboard -->
          <h2 id="dashboard">
            <v-icon icon="mdi-speedometer" />&nbsp;
            Dashboard do Parliament
          </h2>
          <p class="lead">
            O dashboard do Parliament inclui links, a saúde do ES e os problemas de cada cluster do Arkime.
          </p>
          <p>
            A página do dashboard permite que os usuários vejam os Arkimes do seu Parliament e interajam com eles.
            Você pode pesquisar Arkimes no seu Parliament, alterar o tempo de atualização dos dados
            (o padrão é 15 segundos)
            e passar o mouse sobre os problemas e os status de saúde do ES para obter mais informações.
          </p>
          <p>
            <strong>Depois de fazer login</strong>, um parliamentUser pode reconhecer e ignorar problemas de cada cluster.
            Um parliamentAdmin pode atualizar o Parliament quando está no Modo de Edição. Para entrar nesse modo, ative a chave no canto superior direito
            (abaixo da barra de navegação). Agora você pode adicionar, atualizar, excluir e reordenar grupos e clusters no seu Parliament.
          </p>
          <p>
            Cada cluster pode ter duas URLs, uma para as pessoas e outra para o Parliament:
          </p>
          <ul>
            <li>
              <strong>URL do cluster (para usuários):</strong>
              O endereço que os usuários abrem no navegador para acessar este Arkime. Os links do Parliament levam para cá, então use o endereço do proxy reverso, se houver um.
            </li>
            <li>
              <strong>URL local (para o Parliament):</strong>
              O endereço que o próprio Parliament usa para obter a saúde e as estatísticas diretamente do viewer, sem um proxy reverso no meio. Os usuários nunca o veem. Deixe em branco para usar a URL do cluster.
            </li>
          </ul>
          <p>
            Use o botão <strong>Testar</strong> ao lado de cada URL para verificá-la. Para a URL do cluster, ele abre o endereço em uma nova aba; para a URL local, o próprio Parliament se conecta e mostra o resultado.
          </p>
          <p>
            Cada cluster tem um tipo que controla o que o Parliament faz com ele:
          </p>
          <ul>
            <li>
              <strong>Normal:</strong>
              alertas, estatísticas, saúde e um link para o cluster.
            </li>
            <li>
              <strong>Sem Alertas:</strong>
              estatísticas, saúde e um link para o cluster, mas sem alertas.
            </li>
            <li>
              <strong>Multiviewer:</strong>
              saúde e um link para o cluster, mas sem alertas nem estatísticas.
            </li>
            <li>
              <strong>Desabilitado:</strong>
              sem alertas, estatísticas, saúde ou link para o cluster.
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
            A página de problemas contém uma lista dos problemas que o seu Parliament está enfrentando.
          </p>
          <p>
            <strong>Depois de fazer login</strong>, um parliamentUser e um parliamentAdmin
            podem ignorar, reconhecer e remover problemas reconhecidos de qualquer cluster.
          </p>
          <p>
            <v-icon icon="mdi-check" />&nbsp;
            <strong>Problemas reconhecidos</strong> não aparecem na página principal do Parliament,
            mas permanecem aqui (esmaecidos) para serem removidos
            (pelo botão da lixeira ou aguardando que sejam removidos automaticamente após o tempo definido).
          </p>
          <p>
            <v-icon icon="mdi-eye-off" />&nbsp;
            <strong>Problemas ignorados</strong> não aparecem na página principal do Parliament,
            mas permanecem aqui (esmaecidos) para deixarem de ser ignorados
            (pelo botão suspenso de ignorar ou automaticamente depois que o tempo de ignorar definido expirar).
          </p>

          <p>
            Os tipos de problema incluem:
          </p>
          <ul>
            <li>
              <strong>ES Fora do Ar:</strong>
              o OpenSearch/Elasticsearch estava inacessível
              <em class="text-medium-emphasis">(configurável nas configurações)</em>.
            </li>
            <li>
              <strong>Desatualizado:</strong>
              o nó de captura não fez check-in
              <em class="text-medium-emphasis">(configurável nas configurações)</em>.
            </li>
            <li>
              <strong>Poucos Pacotes:</strong>
              o nó de captura não está recebendo muitos pacotes
              <em class="text-medium-emphasis">(configurável nas configurações)</em>.
            </li>
            <li>
              <strong>ES Vermelho:</strong>
              o status do OpenSearch/Elasticsearch retornado pela verificação de saúde do cluster foi RED.
            </li>
            <li>
              <strong>ES Perdidos:</strong>
              o nó de captura está sobrecarregando o OpenSearch/Elasticsearch, que agora está descartando inserções em massa.
            </li>
            <li>
              <strong>Pouco Espaço em Disco:</strong>
              o nó de captura está com pouco espaço em disco. Pode ser configurado como um limite em porcentagem ou em GB. O padrão é 4%.
              <em class="text-medium-emphasis">(configurável nas configurações)</em>.
            </li>
            <li>
              <strong>Pouco Espaço em Disco ES:</strong>
              um nó do OpenSearch/Elasticsearch está com pouco espaço em disco. Pode ser configurado como um limite em porcentagem ou em GB. O padrão é 15%.
              <em class="text-medium-emphasis">(configurável nas configurações)</em>.
            </li>
          </ul>
          <!-- /issues -->

          <v-divider class="my-3" />

          <!-- settings -->
          <h2 id="settings">
            <v-icon icon="mdi-cog-outline" />&nbsp;
            Configurações
          </h2>
          <p class="lead">
            A página de configurações, em Administração no menu Sistema, permite configurar o Parliament de acordo com as suas necessidades.
          </p>
          <p>
            <em>
              <strong>Nota:</strong> para ver esta página, você precisa estar conectado como um parliamentAdmin.
            </em>
          </p>

          <div class="ms-4">
            <!-- general -->
            <h4 id="general">
              <v-icon icon="mdi-cog" />&nbsp;
              Geral
            </h4>
            <p>
              A seção geral tem algumas configurações relacionadas aos problemas do seu Parliament:
            </p>
            <ul>
              <li>
                <strong>Nós de captura devem fazer check-in com esta frequência</strong>
                controla o quanto o timestamp de um nó do cluster pode estar atrasado em relação à hora atual.
                Se o timestamp ultrapassar esse tempo, um problema <strong>Desatualizado</strong>
                é adicionado ao cluster.
                <br>
                <em class="text-medium-emphasis">
                  O padrão desta configuração é <strong>30 segundos</strong>.
                </em>
              </li>
              <li>
                <strong>Timeout de consulta do OpenSearch/Elasticsearch</strong> controla a duração máxima da consulta de
                status do OpenSearch/Elasticsearch. Se a consulta ultrapassar esse tempo, um problema
                <strong>ES Fora do Ar</strong> é adicionado ao cluster.
                <br>
                <em class="text-medium-emphasis">
                  O padrão desta configuração é <strong>5 segundos</strong>.
                </em>
              </li>
              <li>
                <strong>Limite de poucos pacotes</strong> controla o número mínimo de pacotes que
                o nó de captura deve receber. Se o nó de captura não estiver recebendo pacotes suficientes,
                um problema <strong>Poucos Pacotes</strong> é adicionado ao cluster. Você pode definir este valor
                como <strong>-1</strong> para ignorar esse problema por completo. Esta configuração também inclui um
                intervalo de tempo que indica por quanto tempo a situação deve persistir antes que um problema seja adicionado ao cluster.
                <br>
                <em class="text-medium-emphasis">
                  O padrão desta configuração é <strong>0 pacotes</strong> por
                  <strong>10 segundos</strong>.
                </em>
              </li>
              <li>
                <strong>Remover todos os problemas após</strong> controla quando um problema é removido se
                não tiver ocorrido novamente. O problema é removido do cluster depois que esse tempo expira, desde
                que não tenha ocorrido novamente.
                <br>
                <em class="text-medium-emphasis">
                  O padrão desta configuração é <strong>60 minutos</strong>.
                </em>
              </li>
              <li>
                <strong>Remover problemas reconhecidos após</strong> controla quando um problema reconhecido
                é removido. O problema é removido do cluster depois que esse tempo expira
                (assim você não precisa remover os problemas manualmente com o botão da lixeira).
                <br>
                <em class="text-medium-emphasis">
                  O padrão desta configuração é <strong>15 minutos</strong>.
                </em>
              </li>
              <li>
                <strong>Limite de Pouco Espaço em Disco do Nó de Captura</strong> controla o mínimo de espaço livre em disco
                que um nó de captura pode ter, em porcentagem ou em GB. Se o espaço livre for igual ou inferior a esse
                limite, um problema <strong>Pouco Espaço em Disco</strong> é adicionado ao cluster.
                <br>
                <em class="text-medium-emphasis">
                  O padrão desta configuração é <strong>4%</strong>.
                </em>
              </li>
              <li>
                <strong>Limite de Pouco Espaço em Disco do Nó ES</strong> controla o mínimo de espaço livre em disco
                que um nó do OpenSearch/Elasticsearch pode ter, em porcentagem ou em GB. Se o espaço livre for igual ou inferior a esse
                limite, um problema <strong>Pouco Espaço em Disco ES</strong> é adicionado ao cluster.
                <br>
                <em class="text-medium-emphasis">
                  O padrão desta configuração é <strong>15%</strong>.
                </em>
              </li>
              <li>
                <strong>URL do WISE</strong> e <strong>URL do Cont3xt</strong> adicionam à barra de navegação botões
                que abrem o WISE e o Cont3xt.
              </li>
              <li>
                <strong>Hostname do Parliament</strong> é o hostname usado para criar o link de volta ao
                dashboard do Parliament. Marque a caixa ao lado dele para incluir esse link em todos os alertas.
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
              A seção de notificadores permite configurar alertas para o seu Parliament.
              Os usuários podem ser alertados por:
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
              <strong>Nota:</strong>
              cada notificador pode ser configurado para alertar sobre diferentes tipos de problema.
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
              A seção de temas permite escolher um tema ou criar o seu próprio.
              Os temas são salvos na sua conta e valem para todos os aplicativos do Arkime.
            </p>
            <!-- /themes -->
          </div>
          <!-- /settings -->

          <v-divider class="my-3" />

          <!-- admin -->
          <h2 id="admin">
            <v-icon icon="mdi-shield-crown-outline" />&nbsp;
            Administração
          </h2>
          <p class="lead">
            A seção Administração do menu Sistema na barra de navegação reúne as páginas usadas para administrar o Parliament.
          </p>
          <ul>
            <li>
              <strong>Usuários:</strong>
              criar e gerenciar usuários. Requer a função usersAdmin.
            </li>
            <li>
              <strong>Funções:</strong>
              gerenciar quem está atribuído às funções que você tem permissão para atribuir.
            </li>
            <li>
              <strong>Banner:</strong>
              mostrar uma mensagem no topo de todas as páginas. Requer a função parliamentAdmin.
            </li>
            <li>
              <strong>Ver configuração:</strong>
              ver a configuração com a qual o Parliament está sendo executado.
            </li>
          </ul>
          <p>
            Apenas as páginas às quais você tem acesso são listadas.
          </p>
          <!-- /admin -->
        </v-col>
      </v-row>
    </v-container>
  </div> <!-- /help content -->
</template>
