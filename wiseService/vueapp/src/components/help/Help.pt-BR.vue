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
        title="Sobre" />
      <v-list-item
        href="help#links"
        prepend-icon="mdi-link"
        title="Links" />
      <v-list-item
        href="help#getStarted"
        prepend-icon="mdi-play-circle"
        title="Primeiros Passos" />
      <v-list-item
        href="help#query"
        prepend-icon="mdi-magnify"
        title="Consulta" />
      <v-list-item
        href="help#stats"
        prepend-icon="mdi-chart-bar"
        title="Estatísticas" />
      <v-list-item
        href="help#sources"
        title="fontes"
        class="nested" />
      <v-list-item
        href="help#types"
        title="tipos"
        class="nested" />
      <v-list-item
        href="help#config"
        prepend-icon="mdi-cog"
        title="Configuração" />
      <v-list-item
        href="help#configWiseService"
        title="Serviço WISE"
        class="nested" />
      <v-list-item
        href="help#configCache"
        title="Cache do WISE"
        class="nested" />
      <v-list-item
        href="help#configSources"
        title="Fontes do WISE"
        class="nested" />
      <v-list-item
        href="help#settings"
        prepend-icon="mdi-cog-outline"
        title="Configurações" />
    </v-list> <!-- /side navbar -->

    <!-- page content -->
    <div class="mt-5 ms-4 me-4 navbar-offset">
      <h3 id="about">
        <v-icon
          icon="mdi-help-circle"
          class="me-2" />
        Sobre
      </h3>
      <p class="lead">
        <strong>
          WISE
        </strong>
      </p>
      <p class="lead">
        O WISE é um framework para integrar feeds de dados ao Arkime, onde eles
        são usados para enriquecer os metadados das sessões.
        Os feeds de dados podem vir de arquivos locais, URLs remotas ou serviços
        comerciais como OpenDNS, Emerging Threats Pro e outros.
        Os feeds de dados podem definir quase qualquer campo do Arkime ou até criar novos campos do Arkime.
        Pense no WISE como a versão seguinte, e melhor, do plugin tagger.
      </p>

      <v-divider class="my-3" />

      <h3 id="links">
        <v-icon
          icon="mdi-link"
          class="me-2" />
        Links
      </h3>
      <div class="wise-help-links">
        <a href="https://arkime.com/wise">Tudo sobre o WISE</a> |
        <a href="https://arkime.com/wisesources">Como criar fontes do WISE</a> |
        <a href="https://arkime.com/wiseapi">API do WISE</a>
      </div>

      <v-divider class="my-3" />

      <h3 id="getStarted">
        <v-icon
          icon="mdi-play-circle"
          class="me-2" />
        Primeiros Passos
      </h3>

      <div>
        Configurar o WISE para uso com o Arkime é um processo de várias etapas.
        <ol>
          <li>
            Você precisará fazer algumas alterações no config.ini.
            Adicione wise.so à linha plugins.
            Defina wiseURL para apontar para o host e a porta do WISE.
            Adicione wise.js à linha viewerPlugins.
            Consulte <a
              href="https://arkime.com/wise"
              class="no-decoration"
              target="_blank">
              arkime.com/wise</a> para ver mais opções.
            Exemplo:
            <pre>
              plugins=wise.so
              viewerPlugins=wise.js
              wiseURL=http://localhost:8081
            </pre>
          </li>
          <li>
            Você precisará cadastrar as fontes no serviço WISE usando o arquivo wise.ini ou o construtor de configuração
          </li>
          <li>
            Você precisará reiniciar todos os processos de capture e viewer com o novo config.ini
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
        A página Consulta da interface do WISE serve para pesquisar indicadores e testar o que o WISE sabe sobre eles.
        É basicamente o mesmo que o capture faz quando usa o plugin WISE, mas de uma forma amigável para o usuário.
      </p>
      <p>
        Escolha uma única fonte ou pesquise em todas, escolha o tipo de indicador (ip, domain, md5 e assim por diante)
        e informe o valor a consultar. Os resultados podem ser vistos como tabela, JSON ou CSV.
      </p>

      <v-divider class="my-3" />

      <h3 id="stats">
        <v-icon
          icon="mdi-chart-bar"
          class="me-2" />
        Estatísticas
      </h3>

      <p>
        A página Estatísticas exibe estatísticas sobre a sua configuração do WISE.
      </p>

      <h6 id="sources">
        Fontes
      </h6>
      <p>
        A aba Fontes lista as suas fontes do WISE com quantas solicitações cada uma atendeu,
        com que frequência o cache foi usado, o tempo médio de resposta recente e quantos itens cada uma contém.
      </p>

      <h6 id="types">
        Tipos
      </h6>
      <p>
        A aba Tipos mostra as contagens de solicitações, de encontrados e de cache para cada tipo de indicador (ip, domain, md5 e assim por diante).
      </p>

      <v-divider class="my-3" />

      <h3 id="config">
        <v-icon
          icon="mdi-cog"
          class="me-2" />
        Configuração
      </h3>

      <p>
        A página Configuração permite configurar o serviço WISE, o cache e as fontes do WISE.
        <br>
        <strong>Nota:</strong> o WISE precisa ser iniciado com a opção <code>--webconfig</code>
        para que as alterações feitas nesta página sejam salvas, e você precisa informar o código pin de configuração
        a cada alteração. Ele pode ser encontrado nos logs gerados
        durante a execução do WISE. Procure por <code>IMPORTANT - Config pin code is</code>
        <br>
        Uma URL, um host ou um caminho de arquivo novo ou alterado precisa estar no arquivo de confiança,
        <code>/opt/arkime/etc/wise.webconfig.yml</code>, ou no arquivo indicado com <code>--webconfig-trust</code>.
        Sem esse arquivo, só localhost, 127.0.0.1, ::1 e <code>/opt/arkime/etc/wise</code> são confiáveis.
      </p>

      <h6 id="configWiseService">
        Configurando o Serviço WISE
      </h6>
      <p>
        A aba wiseService permite configurar o seu serviço WISE.
        As configurações de autenticação, banco de dados de usuários e sourcePath têm um cadeado, só podem ser alteradas no arquivo de configuração do WISE, não por esta página.
      </p>

      <h6 id="configCache">
        Configurando o Cache do WISE
      </h6>
      <p>
        A aba cache permite configurar como o WISE deve armazenar em cache os resultados
        das fontes que oferecem suporte a isso. Usar o redis é especialmente útil
        quando há vários servidores WISE ou uma grande quantidade de resultados a armazenar em cache.
      </p>

      <h6 id="configSources">
        Configurando as Fontes do WISE
      </h6>
      <p>
        As demais abas desta página listam as suas Fontes do WISE.
        Use esta ferramenta em vez de criá-las e configurá-las manualmente.
      </p>

      <div class="ms-4">
        <h6>
          <v-icon
            icon="mdi-plus"
            class="me-2" />
          Adicionar Fontes
        </h6>
        <p>
          Para adicionar uma fonte, basta clicar em "Criar". A partir daí você pode
          continuar a configurá-la ou qualquer outra fonte que tenha sido adicionada.
        </p>
        <h6>
          <v-icon
            icon="mdi-download"
            class="me-2" />
          Importar Configuração
        </h6>
        <p>
          Você também pode importar uma configuração JSON ou INI clicando no botão
          "Importar". Cole o seu arquivo de configuração na área de texto e continue
          a configurá-la.
        </p>
        <h6>
          <v-icon
            icon="mdi-pencil"
            class="me-2" />
          Editar Fonte
        </h6>
        <p>
          Para fontes que podem ser editadas (como as fontes de arquivo), clique em "Editar" para editar diretamente o arquivo da fonte do WISE. O arquivo é
          recarregado automaticamente se for alterado e começa imediatamente a carregar
          os dados correspondentes no WISE.
        </p>
        <h6>
          <v-icon
            icon="mdi-eye"
            class="me-2" />
          Ver Fonte
        </h6>
        <p>
          Para fontes que oferecem suporte a isso, clique em "Exibir" para ver os dados que a fonte carregou.
        </p>
      </div>

      <v-divider class="my-3" />

      <h3 id="settings">
        <v-icon
          icon="mdi-cog-outline"
          class="me-2" />
        Configurações
      </h3>

      <p>
        A página Configurações permite escolher um tema ou criar o seu próprio.
        Os temas são salvos na sua conta e valem para todos os aplicativos do Arkime.
      </p>
    </div> <!-- /page content -->
  </div>
</template>
