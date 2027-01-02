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
        Sobre
      </h3>
      <p class="lead">
        <strong>
          O Arkime é um sistema de código aberto e de grande escala para captura completa de pacotes, indexação
          e banco de dados.
        </strong>
      </p>
      <p class="lead">
        O Arkime complementa a sua infraestrutura de segurança atual armazenando e
        indexando o tráfego de rede no formato PCAP padrão, além de oferecer
        acesso indexado rápido. O Arkime foi construído com uma UI/UX intuitiva, que
        reduz o tempo de análise de incidentes suspeitos.
        O Arkime não foi feito para substituir os Sistemas de Detecção de Intrusão (IDS), mas para trabalhar com eles e oferecer um panorama mais completo do tráfego de rede.
      </p>

      <hr>

      <!-- LINKS -->
      <h3 id="links">
        <v-icon icon="mdi-link" />&nbsp;
        Links
      </h3>
      <v-row>
        <v-col
          cols="12"
          sm="12">
          <a href="https://arkime.com"><v-icon
            icon="mdi-home"
            class="mr-1" />Página inicial do Arkime</a> |
          <a href="https://arkime.com/faq"><v-icon
            icon="mdi-frequently-asked-questions"
            class="mr-1" />Perguntas frequentes</a> |
          <a href="https://arkime.com/learn"><v-icon
            icon="mdi-book-open-variant"
            class="mr-1" />Documentação</a> |
          <a href="https://github.com/arkime/arkime"><v-icon
            icon="mdi-github"
            class="mr-1" />GitHub</a> |
          <a href="https://slackinvite.arkime.com/"><v-icon
            icon="mdi-slack"
            class="mr-1" />Junte-se a nós no Slack</a> |
          <a href="https://arkime.com/sponsor"><v-icon
            icon="mdi-heart-outline"
            class="mr-1" />Patrocine o Arkime</a>
        </v-col>
      </v-row>

      <hr>

      <!-- CREDITS -->
      <h3 id="credits">
        <v-icon icon="mdi-license" />&nbsp;
        Créditos
      </h3>
      <p>
        O Arkime é licenciado sob a
        <a href="https://github.com/arkime/arkime/blob/main/LICENSE">Apache License 2.0</a>
        e é construído sobre muitos outros projetos de código aberto.
        As licenças deles estão listadas nos
        <a :href="`${releaseDownloadUrl}/NOTICE.txt`">avisos de terceiros</a>
        e na
        <a :href="`${releaseDownloadUrl}/arkime-sbom.cdx.json`">lista de materiais de software</a>
        desta versão (<a :href="releaseUrl">{{ releaseTag }}</a>).
      </p>
      <p>
        A aba Shark da sessão executa o tshark do <a href="https://www.wireshark.org">Wireshark</a>,
        um programa separado licenciado sob a GPL-2.0-or-later.
        O Arkime não é vinculado ao tshark.
        Os pacotes do Arkime (rpm, deb, apk, pkg, ...) não o incluem; ele vem do sistema operacional ou do pacote opcional
        tshark-arkime, que o projeto Arkime compila a partir do código-fonte não modificado do Wireshark.
        As imagens Docker do Arkime incluem o tshark-arkime.
        Wireshark é uma marca registrada da Wireshark Foundation, e o Arkime não é afiliado a ela.
      </p>
      <p v-if="tshark.admin && tshark.path">
        <v-icon
          icon="mdi-check-circle"
          color="success" />
        Este viewer executa o tshark {{ tshark.version }} a partir de <code>{{ tshark.path }}</code>.
        O Arkime aceita o tshark {{ tsharkMinText }}; os mais antigos são ignorados por não terem as correções de segurança.
      </p>
      <v-alert
        v-else-if="tshark.admin"
        type="warning"
        variant="tonal"
        density="compact"
        class="mb-4">
        <strong>Nenhum tshark utilizável foi encontrado, por isso a aba Shark está oculta.</strong>
        Instale o tshark {{ tsharkMinText }}, por exemplo o pacote tshark-arkime, que o coloca em
        <code>/opt/arkime/bin/tshark</code>.
        Se ele estiver em outro lugar, defina
        <a href="https://arkime.com/settings#tsharkPath"><code>tsharkPath</code></a>
        na configuração do viewer com a localização dele e depois reinicie o viewer.
        <div v-if="tshark.searched?.length">
          Locais verificados: <code>{{ tshark.searched.join(', ') }}</code>
        </div>
        <div
          v-for="reason in tshark.skipped"
          :key="reason">
          Ignorado: {{ reason }}
        </div>
      </v-alert>
      <p>
        A aba Pacotes pode abrir pacotes no <a href="https://github.com/gchq/CyberChef">CyberChef</a>,
        que é distribuído com o Arkime e licenciado sob a Apache License 2.0.
      </p>
      <p>
        Outros nomes de produtos, como Suricata, Zeek, OpenSearch, Elasticsearch, ClickHouse, PostgreSQL e SQLite,
        podem ser marcas de seus respectivos proprietários, e seu uso não implica afiliação nem endosso.
      </p>

      <hr>

      <!-- NAVIGATION -->
      <h3 id="navigation">
        <v-icon icon="mdi-compass-outline" />&nbsp;
        Navegação
      </h3>
      <p>
        A barra de navegação no topo de cada página tem links para as páginas Arkime, Sessões, Visualização SPI, Gráfico SPI,
        Caça, Detecções e Featherprint.
        As demais páginas ficam no menu Sistema, o último depois desses links, e no menu do usuário, no lado direito da barra.
        Alguns itens só aparecem quando você tem acesso a eles:
        Caça exige permissão de busca de pacotes, Detecções, Featherprint, Arquivos e Estatísticas podem ser ocultados por usuário,
        e Enviar só aparece quando o administrador configurou um comando de upload e você tem uma função de upload.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-help-circle" /> Ajuda</dt>
        <dd>O logotipo da coruja e o botão de ajuda abrem esta página de ajuda na seção correspondente à página em que você está.</dd>
        <dt>Sistema</dt>
        <dd>
          O menu Sistema reúne as páginas Arquivos, Estatísticas e Enviar,
          e, em Administração, as páginas Usuários, Funções, Banner, Banco de dados, Featherprint e Ver configuração.
          Ele só aparece se você puder usar pelo menos uma delas.
          Veja a <a
            href="help#admin"
            class="no-decoration">seção Administração</a>.
        </dd>
        <dt>Versão</dt>
        <dd>Passe o mouse para ver informações de build e verificar se há uma versão mais nova do Arkime disponível.</dd>
        <dt><v-icon icon="mdi-account-circle" /> Menu do usuário</dt>
        <dd>Reúne as páginas Configurações e Histórico e o seletor de idioma, que muda o idioma da interface do usuário. A escolha de idioma é salva neste navegador.</dd>
        <dt><v-icon icon="mdi-information" /> Info do App</dt>
        <dd>Colorido de acordo com a saúde do banco de dados. Passe o mouse para ver o seu usuário e a versão e o status do banco de dados.</dd>
        <dt><v-icon icon="mdi-chevron-up-circle" /> Barras de ferramentas</dt>
        <dd>Oculta (ou mostra) a barra de busca, as barras de ferramentas, o gráfico e o mapa da página atual para dar mais espaço a você.</dd>
        <dt>Rodapé</dt>
        <dd>Mostra quanto tempo levou a consulta mais lenta da última busca ou atualização. Clique nele para ver o tempo de cada consulta.</dd>
        <dt><v-icon icon="mdi-lightbulb-on-outline" /> Notas de ajuda</dt>
        <dd>
          Um cartão no canto inferior esquerdo com dicas sobre a página em que você está e links para esta página.
          Use as setas para percorrer as dicas.
          <v-icon icon="mdi-close" /> guarda as dicas até o próximo carregamento de página,
          "Dispensar" nunca mais mostra aquela mensagem e "Dispensar todas" nunca mais mostra nenhuma delas.
        </dd>
      </dl>

      <hr>

      <!-- SEARCH BAR -->
      <h3 id="search">
        <v-icon icon="mdi-magnify" />&nbsp;
        Barra de Busca
      </h3>
      <div>
        <p>
          As páginas Arkime, Sessões, Visualização SPI, Gráfico SPI e Caça compartilham uma barra de busca no topo da página.
          O Arkime usa uma linguagem de consulta simples para montar buscas, descrita abaixo.
          Outras páginas têm as suas próprias caixas de filtro.
        </p>
        <h6 id="searchControls">
          <v-icon icon="mdi-magnify" />&nbsp;
          Controles da Barra de Busca
        </h6>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-magnify" /> Expressão de busca</dt>
          <dd>
            Digite a sua consulta e pressione Enter ou clique em "Pesquisar".
            Enquanto você digita, aparecem sugestões de nomes de campos (os campos que você usou recentemente são listados primeiro, marcados com <v-icon icon="mdi-history" />),
            operadores, valores do banco de dados (após dois caracteres), <code>EXISTS!</code>, códigos de países, nomes de visualizações e <code>$shortcuts</code>.
            As setas para cima e para baixo percorrem as sugestões, Tab ou Enter escolhe uma e Esc fecha a lista.
          </dd>
          <dt><v-icon icon="mdi-arrow-expand" /> Expandir</dt>
          <dd>Abre uma área de texto grande para editar uma expressão de busca longa.</dd>
          <dt><v-icon icon="mdi-content-save" /> Salvar</dt>
          <dd>Salva a expressão de busca como uma nova <a href="help#views">visualização</a>.</dd>
          <dt><v-icon icon="mdi-close" /> Limpar</dt>
          <dd>Limpa a expressão de busca.</dd>
          <dt><v-icon icon="mdi-clock-outline" /> Intervalo de tempo</dt>
          <dd>Abre os controles de tempo. Veja <a href="help#timebounding">Intervalo de Tempo</a>.</dd>
          <dt><v-icon icon="mdi-database" /> Clusters</dt>
          <dd>Apenas em um multi-viewer. Escolhe em quais clusters pesquisar. A página de Caça só pode pesquisar um cluster por vez.</dd>
          <dt><v-icon icon="mdi-eye" /> Visualizações</dt>
          <dd>Aplica, cria e edita visualizações. Veja <a href="help#views">Visualizações</a>.</dd>
          <dt><v-icon icon="mdi-menu-down" /> Ações</dt>
          <dd>Apenas na página de Sessões. Exporta, marca com tags, remove ou envia sessões. Veja <a href="help#actions">Ações</a>.</dd>
          <dt><v-icon icon="mdi-cog" /> Visualizações de dados</dt>
          <dd>
            Apenas em Sessões e na Visualização SPI.
            "Fixar gráfico e mapa" mantém o gráfico e o mapa (e, em Sessões, os cabeçalhos das colunas) no topo da página enquanto você rola.
            "Ocultar gráfico e mapa" deixa de buscá-los, o que acelera consultas grandes.
            Se o intervalo de tempo for maior do que aquele para o qual o seu cluster busca gráficos por padrão, o botão passa a ser "Buscar Dados de Visualização",
            que busca o gráfico para esta consulta, para esta sessão do navegador ou sempre neste navegador.
          </dd>
        </dl>
        <h6 id="basic">
          <v-icon icon="mdi-magnify" />&nbsp;
          Consulta Básica
        </h6>
        <p>
          As buscas são feitas usando nomes de campos, operadores e valores.
          Isso às vezes também é chamado de expressão de busca. (por exemplo, <code>ip.src == 1.2.3.4</code>)
        </p>
        <dl class="dl-horizontal">
          <dt>Campos</dt>
          <dd>
            Veja na <a
              href="help#fields"
              class="no-decoration">tabela abaixo</a> a lista de todos os campos e operadores aceitos.
          </dd>
          <dt>Agrupamento</dt>
          <dd>Você pode usar parênteses para agrupar termos de busca (por exemplo, <code>field1==value1 &amp;&amp; (field2==value2 || field3==value3)</code>).</dd>
          <dt>Operadores Lógicos</dt>
          <dd>Combine termos de busca usando AND (&amp;&amp;) e OR (||). Negue um termo ou grupo com <code>!</code> (por exemplo, <code>!(ip.dst == 10.0.0.0/8)</code>).</dd>
          <dt>Consultas com Lista OR</dt>
          <dd>Pesquise QUALQUER um dos valores listados em um campo usando colchetes e valores separados por vírgulas (por exemplo, <code>field==[value1,value2,value3]</code>).</dd>
          <dt>Consultas com Lista AND</dt>
          <dd>Pesquise TODOS os valores listados em um campo usando colchetes invertidos (por exemplo, <code>field==]value1,value2,value3[</code>).</dd>
        </dl>
      </div>
      <div>
        <h6 id="timebounding">
          <v-icon icon="mdi-clock-outline" />&nbsp;
          Intervalo de Tempo
        </h6>
        <p>
          Todas as consultas exigem uma hora de início e uma hora de término.
          Clique no botão de tempo ( <v-icon icon="mdi-clock-outline" /> ), que mostra o intervalo atual, como "Última hora", para abrir os controles de tempo:
        </p>
        <dl class="dl-horizontal">
          <dt>Predefinições</dt>
          <dd>
            Intervalos relativos de 15 minutos a 1 ano, além de "Todos (cuidado)".
            Escolher um deles faz a busca imediatamente, e um intervalo relativo é recalculado a cada nova busca.
            As predefinições mais longas que o seu limite de tempo de consulta não são mostradas.
          </dd>
          <dt>Início / Fim</dt>
          <dd>
            Digite uma hora exata no formato <code>YYYY/MM/DD HH:mm:ss</code> ou use os seletores de calendário e de hora.
            Horários em ISO 8601 e um fuso horário no final (<code>Z</code>, <code>+02:00</code>, <code>EDT</code>, <code>America/New_York</code>) são aceitos.
            Os botões <v-icon icon="mdi-skip-previous" /> e <v-icon icon="mdi-skip-next" /> saltam para o início ou o fim de um dia.
            Os horários exatos entram em vigor quando você clica em "Pesquisar".
          </dd>
          <dt>Delimitação</dt>
          <dd>Como as sessões são comparadas com o intervalo de tempo; veja abaixo.</dd>
          <dt>Intervalo</dt>
          <dd>
            Quanto tempo cada barra ou ponto dos gráficos representa: Automático, Segundos, Minutos, Horas, Dias ou Semanas.
            Automático escolhe o tamanho de cada intervalo com base no intervalo de tempo.
          </dd>
        </dl>
        <p>
          Como toda sessão tem um primeiro pacote, um último pacote e um timestamp do banco de dados, o Arkime oferece
          uma escolha de como selecionar as sessões:
        </p>
        <dl class="dl-horizontal">
          <dt>Primeiro Pacote</dt>
          <dd>O timestamp do primeiro pacote recebido da sessão.</dd>
          <dt>Último Pacote</dt>
          <dd>O timestamp do último pacote recebido da sessão. Este é o padrão.</dd>
          <dt>Delimitado</dt>
          <dd>Tanto o timestamp do primeiro pacote quanto o do último pacote da sessão devem estar dentro da janela de tempo.</dd>
          <dt>Sessão Sobrepõe</dt>
          <dd>O timestamp do primeiro pacote deve ser anterior ao fim da janela de tempo E o timestamp do último pacote deve ser posterior ao início da janela de tempo.</dd>
          <dt>Banco de Dados</dt>
          <dd>O timestamp em que a sessão foi gravada no banco de dados.  Isso pode ocorrer até vários minutos DEPOIS de o último pacote ter sido recebido.</dd>
        </dl>
      </div>
      <div>
        <h6 id="stringSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Busca de Strings
        </h6>
        <p>
          No Arkime, os campos de string são especiais, pois podem ser pesquisados de várias maneiras diferentes.
          Quando os campos são indexados, a caixa (maiúsculas/minúsculas) pode ou não ser normalizada, o que está documentado na
          <a
            href="help#fields"
            class="no-decoration">tabela de campos abaixo</a>.
          Os tipos de busca de strings são:
        </p>
        <dl class="dl-horizontal">
          <dt>Curinga</dt>
          <dd>
            Se um <code>*</code> aparecer em uma expressão, presume-se que uma busca
            com curinga está sendo usada. Os curingas aceitos são <code>*</code>, que
            corresponde a qualquer sequência de caracteres (inclusive a vazia), e
            <code>?</code>, que corresponde a qualquer caractere único. A consulta com curinga
            é executada sobre as strings de texto completas, após a normalização de caixa, se
            habilitada para o campo. Por exemplo,
            <code>http.uri == "www.f*k.com"</code> encontrará uma string http.uri
            que contenha www.fork.com ou www.frack.com.
          </dd>
          <dt>Regex</dt>
          <dd>
            Uma consulta regex deve estar entre barras e sempre será
            ancorada. Isso significa que você quase sempre vai querer incluir um
            <code>.*</code> no início e no fim da sua consulta regex. A consulta regex
            é executada sobre as strings de texto completas, após a normalização de caixa (se habilitada) para o campo.
            Por exemplo, <code>http.uri == /.*www\.f.*k\.com.*/</code>. Ela usa a
            implementação de regex do Lucene, que não oferece suporte à maioria dos recursos do PCRE.
            Consulte o guia <a href="https://www.elastic.co/guide/en/elasticsearch/reference/current/regexp-syntax.html">Sintaxe de Regexp</a> do ES.
          </dd>
          <dt>Listas OR</dt>
          <dd>
            No Arkime, as Listas OR são usadas como uma forma abreviada de fazer várias consultas OR.
            Uma lista que contenha strings com curinga ou regex é processada como curinga/regex.
            Por exemplo, em vez de <code>(protocols == http || protocols == s*)</code>, use <code>protocols == [http,s*]</code>.
            Essa consulta busca todas as sessões em que o campo protocols contém o valor exato 'http' OU valores que começam com 's'.
            Usar uma Lista OR muitas vezes pode ser mais rápido para o sistema processar do que usar <code>||</code>.
          </dd>
          <dt>Listas AND</dt>
          <dd>
            No Arkime, as Listas AND são usadas como uma forma abreviada de fazer várias consultas AND.
            Uma lista que contenha strings com curinga ou regex é processada como curinga/regex.
            Por exemplo, em vez de <code>(protocols == http &amp;&amp; protocols == s*)</code>, use <code>protocols == ]http,s*[</code>.
            Essa consulta busca todas as sessões em que o campo protocols contém tanto o valor exato 'http' QUANTO um valor que começa com 's'.
            Usar uma Lista AND muitas vezes pode ser mais rápido para o sistema processar do que usar <code>&amp;&amp;</code>.
          </dd>
        </dl>
        <h6 id="ipSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Busca de IP
        </h6>
        <p>
          A busca de IP é muito flexível e pode ser feita usando o endereço IP
          completo, um endereço IP parcial ou a representação CIDR. Para campos
          que incluem um número de porta, é possível colocar, após qualquer uma das representações
          de IP, dois-pontos (ip4) ou um ponto (ip6) e então o número da porta para refinar ainda mais a consulta. As portas também são
          pesquisáveis por si sós e podem ser buscadas diretamente. Por exemplo:
          <code>ip == 1.2.3.0/24:80</code>. Essa consulta busca todas as sessões que contêm um endereço IP dentro do intervalo CIDR 1.2.3.0/24 e que também utilizam a porta 80 durante a sessão.
          Uma busca de IP também pode ser feita com uma lista de IPs, que podem estar em representações mistas; tanto Listas OR quanto Listas AND são aceitas: <code>ip == [1.2.3.4,5.6.7.8,1.3.0.0/16]</code>
          Se você quiser encontrar apenas tráfego ipv4 ou ipv6, pode pesquisar usando estes tokens: <code>ip.src == ipv6</code>
        </p>
        <h6 id="numericSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Busca Numérica
        </h6>
        <p>
          Os campos numéricos aceitam operadores simples de intervalo, além dos tipos de consulta padrão
          igual e diferente. Por exemplo, para mostrar eventos com bytes transferidos menores que 10000,
          use esta consulta: <code>bytes &lt;= 10000</code>.
          Os campos numéricos também aceitam Listas OR e Listas AND. Por exemplo, <code>port == [80,443,23]</code>
        </p>
        <h6 id="dateSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Busca de Datas
        </h6>
        <p>
          Os campos de data aceitam operadores simples de intervalo, além dos padrões igual
          e diferente. Por exemplo: <code>starttime == "2004/07/31 05:33:41"</code>.
          Eles também aceitam Listas OR e Listas AND para consultas OR/AND simples. Por exemplo:
          <code>stoptime == ["2004/07/31 05:33:41","2004/07/31 06:33:41"]</code>.
          No entanto, normalmente é muito mais fácil usar os controles de
          <a
            href="help#timebounding"
            class="no-decoration">intervalo de tempo</a>
          da barra de busca.
          <strong>IMPORTANTE</strong>: usar starttime ou stoptime <strong>NÃO</strong>
          altera o <a
            href="help#timebounding"
            class="no-decoration">intervalo de tempo</a>
          geral da consulta.
          Por fim, datas relativas e o ajuste opcional (snap) são aceitos usando a
          sintaxe do Splunk:
        </p>
        <ul>
          <li>
            Comece a string com um sinal de mais (+) ou de menos (-) para indicar o deslocamento em relação
            à hora atual.
          </li>
          <li>
            Defina a quantidade de tempo com um número e uma unidade.
            As unidades de tempo aceitas são:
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
                <strong>dia:</strong> d, day, days
              </li>
              <li>
                <strong>semana:</strong> w, week, weeks
              </li>
              <li>
                <strong>mês:</strong> mon, month, months
              </li>
              <li>
                <strong>trimestre:</strong> q, qtr, qtrs, quarter, quarters
              </li>
              <li>
                <strong>ano:</strong> y, yr, yrs, year, years
              </li>
            </ul>
          </li>
          <li>
            Opcionalmente, especifique uma unidade de tempo de ajuste ("snap to") que indica o momento mais próximo
            ou mais recente para o qual a quantidade de tempo é arredondada para baixo. Separe a quantidade
            de tempo da unidade de ajuste com o caractere "@".
          </li>
        </ul>
        <h6 id="fieldExistsSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Busca de Existência de Campo
        </h6>
        <p>
          É possível verificar se um campo foi ou não definido na sessão
          usando o valor de comparação especial <code>field == EXISTS!</code> OU a sua negação: <code>field != EXISTS!</code>.
          Por exemplo, para verificar que um certificado não tem um nome comum (common name) do emissor, mas
          tem um nome de organização do emissor, a seguinte consulta pode ser usada:
          <code>cert.issuer.cn != EXISTS! &amp;&amp; cert.issuer.on == EXISTS!</code>
        </p>
        <h6 id="shortcutSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          Atalhos
        </h6>
        <p>
          Um atalho é uma lista nomeada de valores, como uma lista de IPs, que você pode usar no lugar de um valor em uma busca:
          <code>ip.src == $MY_IPS</code>. Digite <code>$</code> na barra de busca para ver os atalhos que você pode usar.
          Um atalho que não existe é um erro.
          Os atalhos são criados e compartilhados em <a href="help#settings">Configurações</a>.
        </p>
        <h6 id="examples">
          <v-icon icon="mdi-magnify" />&nbsp;
          Exemplos
        </h6>
        <div class="mt-2">
          Encontre todas as sessões que envolvem a Rússia (RU) ou a China (CN), que
          usam a porta 80 e também um nome de host que contém "com":
          <pre>(country == RU || country == CN) &amp;&amp; port == 80 &amp;&amp; host == *com</pre>
        </div>
        <div class="mt-2">
          Encontre todas as sessões do tipo "text/plain", que envolvem o Canadá (CA) e
          contêm menos de 20 pacotes:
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
        A página Arkime é um painel: uma grade de widgets, cada um representando em gráfico a busca e o intervalo de tempo atuais.
        Cada widget pesquisa a expressão da barra de busca, mais o filtro do painel, mais o filtro ou a visualização do próprio widget.
        Para abrir o viewer nesta página em vez de em Sessões, defina Página Inicial como Arkime em
        <a href="help#settings">Configurações</a>.
      </p>
      <p>
        <em>
          <strong>Nota:</strong>
          os painéis só podem pesquisar uma quantidade limitada de tempo de cada vez (7 dias, a menos que o administrador tenha alterado
          <code>dashboardMaxQueryDays</code>). Com um intervalo de tempo maior, ou Todos, os widgets não são carregados e um aviso explica o motivo.
        </em>
      </p>
      <div>
        <h6 id="dashboards">
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Painéis
        </h6>
        <p>
          O Arkime vem com painéis integrados: Visão geral, Conexões, um para cada protocolo,
          e Certificados, Bancos de dados, Arquivos, Hosts, Multicast, OT, Roteamento, Segurança, Software e Túneis na pasta Análise.
          Plugins como Suricata e Zeek Intel adicionam os seus próprios assim que os campos deles existem.
          Os painéis integrados não podem ser alterados, mas você pode salvar uma cópia e alterá-la.
          Os administradores podem adicionar outros colocando arquivos <code>*.dashboard.json</code> exportados no diretório <code>dashboardsDir</code>.
        </p>
        <p>
          A página abre o painel indicado na URL (<code>?dashboard=&lt;id&gt;</code>),
          caso contrário o seu painel padrão, caso contrário a Visão geral.
          Marque um painel com a estrela no menu de painéis para torná-lo o seu padrão.
        </p>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-palette" /> Paleta</dt>
          <dd>Escolhe a paleta de cores usada pelos gráficos.</dd>
          <dt><v-icon icon="mdi-plus" /> Adicionar widget</dt>
          <dd>Adiciona um widget e abre o editor de widgets.</dd>
          <dt><v-icon icon="mdi-content-save" /> Painéis</dt>
          <dd>
            Lista os painéis integrados e salvos (agrupados em pastas) e carrega um deles quando clicado.
            Aqui você também pode iniciar um novo painel, salvar o atual (ou salvá-lo como um novo painel),
            importar ou exportar um painel como JSON, exportar cada gráfico como PNG, salvar o painel como PDF usando a caixa de diálogo de impressão do navegador,
            definir o seu padrão (<v-icon icon="mdi-star-outline" />) e editar ou excluir os seus próprios painéis.
            Os painéis podem ser compartilhados com funções e usuários, cada um com acesso de visualização ou de edição, e organizados em pastas.
          </dd>
          <dt><v-icon icon="mdi-cog" /> Configurações</dt>
          <dd>
            Configurações do painel. O filtro do painel é uma expressão de busca adicionada a todos os widgets deste painel.
            Quando ele está definido, um chip <v-icon icon="mdi-filter-outline" /> o mostra.
          </dd>
          <dt><v-icon icon="mdi-tune-variant" /> Controles</dt>
          <dd>Mostra os valores escolhidos nos controles de filtro do painel. O <v-icon icon="mdi-close" /> dele os limpa.</dd>
          <dt><v-icon icon="mdi-cancel" /> Cancelar</dt>
          <dd>Cancela o carregamento. Os widgets que não terminaram podem então ser recarregados com "Tentar novamente todos que falharam".</dd>
          <dt><v-icon icon="mdi-refresh-auto" /> Atualização automática</dt>
          <dd>Recarrega todos os widgets periodicamente, de 30 segundos a 1 hora. É pulada enquanto a página está oculta.</dd>
        </dl>
        <p>
          Os seus painéis, e os que foram compartilhados com você, também podem ser renomeados, recompartilhados, reordenados e excluídos em
          <a href="help#settings">Configurações</a>.
        </p>
        <h6 id="widgets">
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Widgets
        </h6>
        <ul>
          <li>Arraste um widget por <v-icon icon="mdi-drag-vertical" /> para movê-lo e arraste a borda direita ou inferior dele para redimensioná-lo (de 1 a 4 colunas de largura, de 1 a 8 linhas de altura).</li>
          <li>Clique no título de um widget para abrir o mesmo gráfico no Gráfico SPI, ou as mesmas sessões na página de Sessões.</li>
          <li><v-icon icon="mdi-information-outline" /> mostra como o widget está configurado.</li>
          <li>
            O menu <v-icon icon="mdi-dots-vertical" /> edita o widget, abre-o no Gráfico SPI ou em Sessões, salva-o como um
            <a href="help#savedGraphs">gráfico salvo do Gráfico SPI</a>, baixa-o como PNG ou CSV, mostra quanto tempo a consulta dele levou ou o remove.
          </li>
          <li>Clique em um valor de um gráfico para abrir o <a href="help#valueMenu">menu de valor</a>. Arraste sobre uma linha do tempo para alterar o intervalo de tempo.</li>
        </ul>
        <p>
          Os widgets de gráfico são os mesmos <a href="help#spigraphTypes">tipos de gráfico do Gráfico SPI</a>
          (com Tabela dividida em Tabela (únicos) e Tabela (interseção)).
          Estes widgets existem apenas nos painéis:
        </p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Mapa</dt>
          <dd>O mapa-múndi, com os países sombreados por sessões ou por qualquer métrica.</dd>
          <dt>Métrica</dt>
          <dd>Um número grande para a busca, ou um para cada um dos principais valores de um campo, com uma linha de tendência opcional e comparação com o dia ou a semana anterior.</dd>
          <dt>Medidor</dt>
          <dd>Uma métrica desenhada como um medidor, com níveis de aviso e crítico.</dd>
          <dt>Lista de sessões</dt>
          <dd>As sessões correspondentes em uma tabela compacta, com colunas, ordenação e número de linhas à sua escolha.</dd>
          <dt>Estatísticas de captura</dt>
          <dd>As estatísticas atuais dos nós de captura.</dd>
          <dt>Informações de Tempo</dt>
          <dd>O intervalo de tempo e a delimitação da busca.</dd>
          <dt>Markdown</dt>
          <dd>Notas, com títulos, negrito, itálico, código, listas e links.</dd>
          <dt>Painéis</dt>
          <dd>Links para outros painéis.</dd>
          <dt>Controle de filtro</dt>
          <dd>Permite escolher valores pelos quais filtrar o painel; veja abaixo.</dd>
        </dl>
        <p>
          O editor de widgets define o título do widget, a visualização (tipo), o campo ou os campos e, dependendo do tipo,
          a métrica e como ela é agregada (soma, média, mínimo, máximo, contagem de únicos, mediana ou o percentil 90, 95 ou 99),
          um segundo campo pelo qual dividir, barras empilhadas ou agrupadas, a orientação, eixos lineares, logarítmicos ou percentuais,
          uma comparação com o dia ou a semana anterior, níveis de aviso e crítico, faixas numéricas, quantos valores mostrar e em que ordem,
          o tamanho do widget e um filtro ou uma visualização próprios. Ele também pode partir de um gráfico salvo do Gráfico SPI.
        </p>
        <h6 id="dashboardVariables">
          <v-icon icon="mdi-tune-variant" />&nbsp;
          Controles de Filtro &amp; Variáveis
        </h6>
        <p>
          Um widget de controle de filtro é uma lista dos principais valores de um campo (com as contagens de sessões), um controle deslizante de intervalo de um campo numérico
          ou uma caixa de texto (curingas <code>*</code> são permitidos).
          Os valores que você escolhe filtram todos os widgets, ou apenas definem uma variável.
          Use uma variável como <code>${name}</code> no título ou no filtro de um widget, ou no filtro do painel, e ela é substituída pelos valores escolhidos.
          Sem nada escolhido, um título mostra "Todos" e a parte de um filtro que usa a variável é omitida.
          As escolhas ficam guardadas na URL, de modo que um painel filtrado pode ser compartilhado como um link.
          Clicar em um valor de um gráfico também pode oferecer "Filtrar o painel por isto".
        </p>
      </div>

      <hr>

      <!-- SESSIONS -->
      <h3 id="sessions">
        <v-icon icon="mdi-swap-horizontal" />&nbsp;
        Sessões
      </h3>
      <p>
        A página de Sessões do Arkime é onde um analista encontra a maior parte dos detalhes sobre
        as sessões que estão sendo investigadas. Digite uma busca na <a href="help#search">barra de busca</a>
        e depois abra uma sessão para ver os metadados e os pacotes dela.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-swap-horizontal" />&nbsp;
          Paginação
        </h6>
        <p>
          Os controles de paginação abaixo da barra de busca percorrem as sessões retornadas, de 10 a 1.000 por página (50 por padrão).
          Passe o mouse sobre o texto "Exibindo ... entradas" para ver quantas sessões foram pesquisadas no total.
        </p>
        <h6 id="views">
          <v-icon icon="mdi-eye" />&nbsp;
          Visualizações
        </h6>
        <p>
          Uma "Visualização" é uma expressão de busca que é adicionada às consultas existentes.
          Ela limita o conjunto de sessões e é análoga a uma view de banco de dados.
          As visualizações devem ser usadas para consultas de busca comuns que um analista executa com regularidade.
          Uma visualização pode ser compartilhada com outros usuários e funções.
        </p>
        <p>
          Um usuário pode salvar a configuração atual de colunas de Sessões junto com uma visualização.
          Se uma visualização for salva com uma configuração de colunas, quando a visualização é aplicada,
          as colunas da tabela de Sessões também são atualizadas.
        </p>
        <p>
          Além disso, um usuário pode salvar facilmente uma expressão de busca como uma visualização clicando no botão
          de salvar ( <v-icon icon="mdi-content-save" /> ) à direita do campo da expressão de busca.
        </p>
        <div class="mt-2">
          Para ver as suas visualizações, clique no botão do olho
          ( <v-icon icon="mdi-eye" /> ). Esse menu permite que um analista:
          <ul>
            <li>
              Aplique uma visualização clicando no nome dela. Isso sobrepõe a visualização à consulta atual e executa uma busca.
              Se as colunas da tabela de Sessões tiverem sido salvas com a visualização, as colunas da tabela são atualizadas.
              Clique em "Nenhum" para deixar de usar uma visualização. As visualizações compartilhadas são marcadas com <v-icon icon="mdi-share-all" />.
            </li>
            <li>
              Clique em "Nova Visualização" ( <v-icon icon="mdi-plus-circle" /> ) para adicionar a consulta atual como uma nova visualização.
            </li>
            <li>
              Atualize uma visualização clicando no botão de editar.
              ( <v-icon icon="mdi-pencil-box" /> )
              Somente o criador da visualização ou um administrador pode editá-la ou excluí-la.
            </li>
            <li>
              Exclua uma visualização clicando no botão de excluir.
              ( <v-icon icon="mdi-trash-can-outline" /> )
            </li>
            <li>
              Coloque a expressão de busca da visualização no campo da expressão de busca
              clicando no botão de aplicar expressão. ( <v-icon
                icon="mdi-share"
                class="mdi-flip-h" /> )
              Nota: isso não executa uma busca.
            </li>
            <li>
              Aplique a configuração de colunas desta visualização à tabela de sessões clicando
              no botão de aplicar colunas. ( <v-icon icon="mdi-view-column" /> )
              Nota: isso executa uma busca e atualiza as colunas da tabela de sessões.
            </li>
          </ul>
        </div>
        <h6 id="actions">
          <v-icon icon="mdi-menu-down" />&nbsp;
          Ações
        </h6>
        <div>
          O botão de ações ( <v-icon icon="mdi-menu-down" /> ) ao lado da barra de busca contém:
          <ol>
            <li>Exportar PCAP ou Exportar PCAPNG dos pacotes das sessões. O PCAPNG mantém todas as interfaces e tipos de enlace; um PCAP que misturaria tipos de enlace é recusado.</li>
            <li>Exportar CSV dos campos das sessões.</li>
            <li>Adicionar Tags ou Remover Tags. As sessões marcadas com tags podem ser encontradas depois com <code>tags == "blah"</code>.</li>
            <li>Remover Dados, que limpa os pacotes e/ou exclui os dados SPI (se você tiver privilégios de remoção de dados).</li>
            <li>Enviar as sessões para outro cluster do Arkime para análise adicional (um item por cluster configurado).</li>
            <li>Exportar Interseção, que conta as combinações únicas de vários campos e abre os resultados em uma nova aba.</li>
            <li>Criar Consulta Periódica, que abre a aba Consultas Periódicas da página de Caça em uma nova aba.</li>
          </ol>
          As ações de exportar, marcar com tags, remover e enviar podem ser aplicadas às sessões que foram abertas,
          às sessões visíveis na página atual ou a todas as sessões que correspondem à busca.
          Elas também podem incluir os outros segmentos de sessões longas que foram divididas em segmentos vinculados.
        </div>
        <h6 id="visualizations">
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Visualizações de dados
        </h6>
        <div>
          As páginas de Sessões e da Visualização SPI mostram, acima dos resultados, um gráfico de linha do tempo da busca.
          Passe o mouse sobre o gráfico para mostrar os controles dele:
          <ul>
            <li>
              Visualize por Sessões ou pelos Filtros de Dados da Linha do Tempo escolhidos em <a href="help#settings">Configurações</a>
              (Pacotes, Bytes e Bytes de dados por padrão).
              Pacotes, Bytes e Bytes de dados mostram origem e destino em cores diferentes.
            </li>
            <li>Linhas ou Barras, em escala Linear ou Log.</li>
            <li>
              Clique e arraste sobre o gráfico para detalhar aquele período.
              Nota: isso executa uma nova consulta.
            </li>
            <li>
              <v-icon icon="mdi-magnify-plus" /> e <v-icon icon="mdi-magnify-minus" /> aumentam e diminuem o zoom,
              e <v-icon icon="mdi-chevron-left" /> e <v-icon icon="mdi-chevron-right" /> retrocedem e avançam no tempo
              pela quantidade escolhida na lista suspensa. Nota: essas ações executam uma nova consulta.
            </li>
            <li>
              "Reinícios de Captura" desenha uma linha tracejada cada vez que um nó de captura foi iniciado,
              nos últimos 10 dias, aproximadamente.
              Use esse indicador para evitar suposições incorretas sobre as sessões:
              quando um processo de captura reinicia, perde-se o conhecimento do estado
              dos protocolos e as contagens de segmentos são reiniciadas.
            </li>
            <li>"Abrangente" conta cada sessão em todos os intervalos de tempo que ela abrange, em vez de em apenas um.</li>
            <li>Uma linha tracejada marca a hora atual, e o horário comercial é sombreado se o administrador o tiver configurado.</li>
          </ul>
          Clique em <v-icon icon="mdi-earth" /> para abrir o mapa-múndi dos países das sessões.
          Alterne os países de origem (S), de destino (D) e XFF, expanda o mapa com <v-icon icon="mdi-arrow-expand" /> para ver os 10 principais
          e use os botões ou a roda do mouse para aplicar zoom. Clique em um país para adicioná-lo à busca.
        </div>
        <h6 id="sessionsTable">
          <v-icon icon="mdi-table" />&nbsp;
          Tabela de Sessões
        </h6>
        <p>
          O botão de opções da tabela ( <v-icon icon="mdi-table-cog" /> ) no cabeçalho da primeira coluna pode:
        </p>
        <ul>
          <li>Abrir todas as sessões visíveis (até 50) ou fechar todas as sessões abertas.</li>
          <li>Ajustar a tabela à janela.</li>
          <li>Alternar as colunas visíveis ( <v-icon icon="mdi-view-column" /> ), com uma caixa de busca para encontrar campos.</li>
          <li>
            Salvar as colunas como um layout de colunas ( <v-icon icon="mdi-content-save-plus" /> ), atualizar o layout carregado
            ou carregar um layout salvo ( <v-icon icon="mdi-folder-open" /> ), incluindo os layouts compartilhados com você
            ( <v-icon icon="mdi-account-multiple" /> ) e o "Padrão Arkime".
            Os layouts são editados e compartilhados em <a href="help#settings">Configurações</a>.
          </li>
        </ul>
        <p>
          <em>
            <strong>Exemplo:</strong>
            um analista que investiga sessões IRC suspeitas pode mostrar apenas as colunas Hora de início, IP de origem, IP de destino, Porta de destino, Canal IRC e Apelido IRC,
            salvar isso como um layout e carregá-lo novamente na próxima investigação.
          </em>
        </p>
        <p>
          A coluna Info, sempre a última, mostra alguns campos interessantes de cada sessão.
          O botão <v-icon icon="mdi-table-cog" /> dela escolhe, salva e carrega os campos que ela mostra.
        </p>
        <div class="mt-2">
          Passe o mouse sobre o cabeçalho de uma coluna e clique no botão do menu da coluna ( <v-icon icon="mdi-menu-down" /> ) para:
          <ul>
            <li>Ocultar a coluna</li>
            <li>Exportar os valores únicos da coluna, com ou sem contagens (e com portas, para campos de IP)</li>
            <li>Abrir o campo no <a href="help#spigraph">Gráfico SPI</a></li>
            <li>Adicionar <code>field == EXISTS!</code> à busca</li>
            <li>Pivotar no campo, o que abre uma nova aba de Sessões buscando todos os valores desta página</li>
          </ul>
        </div>
        <p>
          Clique no cabeçalho de uma coluna para ordenar por ela e use shift-clique para adicionar (ou remover) uma ordenação secundária.
          Arraste o cabeçalho de uma coluna para movê-la e arraste a borda dele para redimensioná-la.
        </p>
        <p>
          Enquanto houver sessões abertas, a aba <v-icon icon="mdi-chevron-double-left" /> no lado direito da página
          as lista. Clique em uma delas para rolar até ela.
        </p>
        <h6 id="sessionDetail">
          <v-icon icon="mdi-plus" />&nbsp;
          Detalhes da Sessão
        </h6>
        <p>
          Clique no botão de mais à esquerda de uma sessão para abri-la.
          Os detalhes da sessão têm até três abas; qual delas abre primeiro é definido em <a href="help#settings">Configurações</a>.
        </p>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-information-outline" /> Detalhes</dt>
          <dd>
            Todos os campos da sessão, em cartões para Geral e depois para cada protocolo.
            Clique no título de um cartão para recolhê-lo e use o botão <v-icon icon="mdi-view-column" /> para mostrar uma, duas ou três colunas.
            O menu do rótulo ao lado de cada campo exporta os valores únicos dele, abre-o no Gráfico SPI,
            alterna-o como coluna ou na coluna Info, ou adiciona <code>EXISTS!</code> à busca.
          </dd>
          <dt><v-icon icon="mdi-package-variant-closed" /> Pacotes</dt>
          <dd>
            Os pacotes da sessão. Escolha quantos pacotes mostrar e o formato (natural, ascii, utf8 ou hex),
            e mostre ou oculte os pacotes de origem e de destino.
            O menu Opções de Pacote mostra pacotes brutos ou remontados, informações do pacote (timestamps) e números de linha (hex),
            descomprime dados, mostra imagens e arquivos (tenha cuidado com isso ao investigar imagens sensíveis),
            aplica decodificações (UnXOR, Unbase64) e abre os pacotes no CyberChef.
            Fica oculta se você não tiver permissão para ver PCAP.
          </dd>
          <dt><v-icon icon="mdi-magnify-scan" /> Shark</dt>
          <dd>
            Uma dissecação dos pacotes no estilo do Wireshark, com uma lista de pacotes, a árvore de protocolos e os bytes em hex em painéis redimensionáveis.
            O viewer executa o <a href="https://www.wireshark.org/docs/man-pages/tshark.html">tshark</a>, do
            <a href="https://www.wireshark.org">Wireshark</a>, como um programa separado para fazer a dissecação.
            Só é mostrada quando o viewer tem o tshark instalado.
            Veja <a
              href="help#credits"
              class="no-decoration">Créditos</a>.
          </dd>
        </dl>
        <p>
          Cada aba tem uma caixa de localizar ( <v-icon icon="mdi-magnify" /> ). Em Pacotes, ela pesquisa o conteúdo dos pacotes como ascii, hex ou regex.
          A barra de ferramentas acima das abas pode:
        </p>
        <ul>
          <li><v-icon icon="mdi-link" /> copiar, abrir ou pivotar para um link permanente da sessão</li>
          <li><v-icon icon="mdi-download" /> baixar a sessão como PCAP ou PCAPNG e, para sessões segmentadas, o segmento ou a sessão inteira</li>
          <li><v-icon icon="mdi-arrow-up-circle" /> <v-icon icon="mdi-arrow-down-circle" /> baixar os dados brutos de origem ou de destino</li>
          <li><v-icon icon="mdi-source-branch" /> buscar todos os segmentos de uma sessão longa</li>
          <li><v-icon icon="mdi-cog" /> exportar, marcar com tags, remover ou enviar esta sessão</li>
        </ul>
        <h6 id="valueMenu">
          <v-icon icon="mdi-menu-down" />&nbsp;
          Menus de Valor
        </h6>
        <p>
          Clique no valor de um campo em praticamente qualquer lugar do Arkime (a tabela de sessões, os detalhes da sessão, a Visualização SPI, o Gráfico SPI, o Featherprint) para abrir o menu dele:
        </p>
        <ul>
          <li><strong>e</strong>, <strong>e não</strong>, <strong>ou</strong> ou <strong>ou não</strong> para incluir o valor na busca (e com a porta, para campos de IP)</li>
          <li>Abrir Sessões, Nova Aba de Sessões ou Nova Aba de Sessões apenas com este valor</li>
          <li>Copiar Valor</li>
          <li>Quaisquer ações de valor que o administrador tenha configurado, como Featherprint Lookup para IPs</li>
        </ul>
        <p>Clicar em uma hora de início ou de término define a hora de início ou de término da busca.</p>
      </div>

      <hr>

      <!-- SPI VIEW -->
      <h3 id="spiview">
        <v-icon icon="mdi-eyedropper" />&nbsp;
        Visualização SPI
      </h3>
      <p>
        A Visualização SPI (Session Profile Information) é usada para se aprofundar em métricas específicas de uma sessão que um analista deseja investigar melhor.
        Ela mostra os principais valores dos campos que você escolhe, com as contagens, para que você veja rapidamente o que há nos seus dados.
        Em vez de escrever uma consulta manualmente, um analista pode clicar em um valor para adicioná-lo à busca com o <a href="help#valueMenu">menu de valor</a>.
        Por exemplo, para ver todos os cabeçalhos de autorização BASIC registrados na janela de tempo atual, abra a categoria http e habilite o
        campo http.authorization. A busca pode então ser atualizada para incluir uma string de autorização específica,
        ou um curinga para ver todos os cabeçalhos de autorização de um determinado tipo (Basic *, BEARER * etc.).
      </p>
      <ul>
        <li>
          Os campos são agrupados em categorias. Clique no título de uma categoria para abri-la ou fechá-la.
          Cada categoria lista os seus protocolos com contagens, e "Carregar Todos" e "Descarregar Todos" mostram ou ocultam todos os campos dela.
        </li>
        <li>
          Clique no nome de um campo na categoria para mostrá-lo ou ocultá-lo, ou pesquise campos na categoria.
          <v-icon icon="mdi-chevron-double-down" /> mostra todos os campos da categoria.
        </li>
        <li>
          Cada campo mostrado lista os seus valores com contagens. Clique em "mais" ou "menos" para mostrar 100 valores a mais ou a menos.
          O menu do campo o oculta, exporta os valores únicos dele, abre-o no Gráfico SPI ou pivota nele
          (uma nova aba de Sessões buscando todos os valores listados).
        </li>
        <li>O <a href="help#visualizations">gráfico de linha do tempo e o mapa</a> funcionam da mesma forma que na página de Sessões.</li>
      </ul>
      <p>
        <strong>Dica:</strong>
        o analista pode salvar ou carregar os campos que exibiu/ocultou na página da Visualização SPI clicando no botão de salvar/carregar configuração de campos
        ( <v-icon icon="mdi-view-column" /> ). Esses layouts podem ser compartilhados e editados em <a href="help#settings">Configurações</a>.
      </p>

      <hr>

      <!-- SPI GRAPH -->
      <h3 id="spigraph">
        <v-icon icon="mdi-chart-bar" />&nbsp;
        Gráfico SPI
      </h3>
      <p>
        A página do Gráfico SPI representa em gráfico os principais valores de qualquer campo. Esta página é muito útil tanto para ter uma visão rápida da atividade
        quanto para análises aprofundadas. Por exemplo, para representar os valores de http.user vistos na janela de tempo atual,
        digite http.user na caixa de campo Gráfico SPI.
        Escolha um tipo de gráfico; os tipos de gráfico Conexões, Árvore de conexões e Círculo de conexões mostram quem fala com quem.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Barra de ferramentas
        </h6>
        <dl class="dl-horizontal has-icons">
          <dt>Tipo de Gráfico</dt>
          <dd>O tipo de gráfico; veja <a href="help#spigraphTypes">abaixo</a>.</dd>
          <dt><v-icon icon="mdi-content-save" /> Gráficos salvos</dt>
          <dd>O menu de <a href="help#savedGraphs">gráficos salvos</a>.</dd>
          <dt><v-icon icon="mdi-cog" /> Configurações</dt>
          <dd>Todas as configurações do gráfico; veja <a href="help#spigraphSettings">Configurações do Gráfico</a>.</dd>
          <dt>Gráfico SPI</dt>
          <dd>O campo a representar no gráfico. O padrão é definido em <a href="help#settings">Configurações</a>.</dd>
          <dt>Máx de Elementos</dt>
          <dd>Quantos dos principais valores do campo mostrar. Aumente-o para ver mais valores de um campo com muito ruído.</dd>
          <dt>Métrica</dt>
          <dd>Sessões, ou um dos seus Filtros de Dados da Linha do Tempo, para os tipos que oferecem suporte a isso.</dd>
          <dt>Adicionar outro campo</dt>
          <dd>
            Barras, Rosca, Waffle, Tabela, Treemap, Sankey, Matriz e Mosaico podem representar mais de um campo.
            Cada campo adicionado aparece como um chip que pode ser arrastado para reordenar ou removido com <v-icon icon="mdi-close" />.
          </dd>
          <dt><v-icon icon="mdi-download" /> Exportar CSV</dt>
          <dd>Exporta os dados como um arquivo CSV, para os tipos que oferecem suporte a isso.</dd>
        </dl>
        <h6 id="spigraphTypes">
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Tipos de Gráfico
        </h6>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Linha do tempo</dt>
          <dd>
            Uma linha do tempo para cada um dos principais valores. A opção Layout mostra uma linha do tempo (e um mapa) por valor,
            ou um único gráfico com os valores empilhados, como porcentagens ou sobrepostos. Arraste sobre ela para alterar o intervalo de tempo.
          </dd>
          <dt>Área</dt>
          <dd>As linhas do tempo dos valores como áreas preenchidas, empilhadas, como porcentagens ou sobrepostas.</dd>
          <dt>Hora do dia</dt>
          <dd>Uma semana de horas colorida pela métrica, para a busca inteira e para cada um dos principais valores, para identificar tráfego fora do horário habitual.</dd>
          <dt>Mapa de calor</dt>
          <dd>Uma linha por valor e uma coluna por intervalo de tempo, sombreadas pela métrica. Passe o mouse sobre uma célula para ver a contagem dela.</dd>
          <dt>Barras</dt>
          <dd>Uma barra por valor. Um segundo campo divide cada barra em segmentos empilhados ou agrupados. As barras podem ser horizontais.</dd>
          <dt>Combinado</dt>
          <dd>Os principais valores como barras de uma métrica, com uma linha de outra métrica em seu próprio eixo (sessões e bytes, por exemplo).</dd>
          <dt>Dispersão</dt>
          <dd>Os principais valores posicionados por duas métricas e dimensionados por uma terceira, opcional, para identificar valores que se destacam.</dd>
          <dt>Rosca</dt>
          <dd>
            Anéis aninhados, um por campo, ou divididos em várias pizzas pequenas, uma por valor do primeiro campo.
            "Mostrar Outros" adiciona uma fatia para tudo o que está fora dos principais valores. Role para aplicar zoom e arraste para mover.
          </dd>
          <dt>Nuvem de tags</dt>
          <dd>Os valores do campo dimensionados pela contagem. Clique em uma palavra para adicioná-la à busca.</dd>
          <dt>Waffle</dt>
          <dd>100 quadrados, cada um representando 1% das sessões, coloridos pelos principais valores. Um segundo campo desenha um waffle por valor.</dd>
          <dt>Tabela</dt>
          <dd>
            Os valores e as contagens. Com vários campos, Interseção lista as combinações deles e Únicos lista os principais valores de cada campo lado a lado.
            Clique em um cabeçalho para ordenar, e oculte ou mostre colunas.
          </dd>
          <dt>Treemap</dt>
          <dd>Caixas aninhadas dimensionadas pela contagem, um nível por campo.</dd>
          <dt>Sankey</dt>
          <dd>Fluxos dos valores de cada campo para os valores do campo seguinte.</dd>
          <dt>Matriz</dt>
          <dd>Os valores de um campo na lateral e os de um segundo campo no topo, cada célula sombreada pelas sessões que eles têm em comum.</dd>
          <dt>Mosaico</dt>
          <dd>Os valores do primeiro campo como colunas com largura proporcional à participação deles nas sessões, cada uma dividida pelos valores do segundo campo.</dd>
          <dt>Conexões</dt>
          <dd>Um grafo de forças com os valores de origem e de destino; veja <a href="help#connections">Conexões</a>.</dd>
          <dt>Árvore de conexões</dt>
          <dd>Quem alcançou o quê a partir de um host, salto a salto.</dd>
          <dt>Círculo de conexões</dt>
          <dd>Hosts em um anel, com um arco entre cada par que se comunicou, colorido por protocolo ou por um campo que você escolhe.</dd>
        </dl>
        <p>
          Os gráficos Rosca, Tabela, Treemap, Sankey, Matriz e Mosaico, e os gráficos Barras e Waffle divididos, contam apenas sessões.
          Passe o mouse sobre um valor para ver um popup com a contagem dele e o <a href="help#valueMenu">menu de valor</a>;
          Esc ou <v-icon icon="mdi-close" /> o fecha.
        </p>
        <h6 id="spigraphSettings">
          <v-icon icon="mdi-cog" />&nbsp;
          Configurações do Gráfico
        </h6>
        <p>
          O botão <v-icon icon="mdi-cog" /> abre todas as configurações do gráfico, incluindo as que não têm um controle na barra de ferramentas.
          São as mesmas configurações que um widget de painel tem, como a forma de agregar a métrica
          (soma, média, mínimo, máximo, contagem de únicos, mediana ou um percentil), níveis de aviso e crítico, orientação, escala dos eixos,
          faixas numéricas e ordem.
          Para Linha do tempo, Área, Hora do dia, Mapa de calor, Combinado e Dispersão, ele também tem "Ordenar por" (contagem ou alfabeticamente)
          e "Atualizar a cada", que recarrega o gráfico a cada poucos segundos.
          Clique em Aplicar para redesenhar o gráfico.
        </p>
        <h6 id="savedGraphs">
          <v-icon icon="mdi-content-save" />&nbsp;
          Gráficos Salvos
        </h6>
        <p>
          O menu <v-icon icon="mdi-content-save" /> salva o gráfico atual (tipo, campos, opções, busca e visualização),
          atualiza o gráfico carregado ou carrega um gráfico salvo, incluindo os gráficos compartilhados com você ( <v-icon icon="mdi-share-all" /> ).
          Os gráficos salvos podem ser compartilhados com funções e usuários e organizados em pastas.
          "Adicionar gráfico atual ao painel" o adiciona a um <a href="help#arkime">painel do Arkime</a> como um widget.
          Os seus gráficos salvos também podem ser gerenciados em <a href="help#settings">Configurações</a>.
        </p>
        <h6 id="connections">
          <v-icon icon="mdi-sitemap" />&nbsp;
          Gráficos de Conexões
        </h6>
        <p>
          O tipo de gráfico Conexões (que substituiu a antiga página Conexões) desenha um grafo entre valores de origem e de destino à sua escolha.
          Com esse método, as relações podem ser identificadas visualmente.
          Por exemplo, defina Origem como ip.src e Destino como ip.dst:port para ver quais IPs de origem falam com quais combinações de IP e porta de destino.
          Os nós que são apenas origem, apenas destino ou ambos têm cores diferentes, como mostram os chips Origem, Destino e "Origem e destino".
          Os tipos de gráfico Árvore de conexões e Círculo de conexões desenham as mesmas conexões de formas diferentes.
        </p>
        <p>
          <em>
            <strong>Nota:</strong>
            os campos padrão de Origem e Destino podem ser definidos nas configurações gerais (Conexões Origem e Conexões Destino).
          </em>
        </p>
        <dl class="dl-horizontal has-icons">
          <dt>Tamanho da amostra</dt>
          <dd>A partir de quantas sessões o gráfico é construído.</dd>
          <dt>Conexões mínimas</dt>
          <dd>O número mínimo de sessões entre dois nós para que eles sejam mostrados.</dd>
          <dt>Peso</dt>
          <dd>O que define o tamanho dos nós e dos links: Sessões, Pacotes, Total de Bytes Brutos, Total de Bytes de Dados ou Nenhum.</dd>
          <dt><v-icon icon="mdi-circle-outline" /> Campos dos popups</dt>
          <dd>
            <v-icon icon="mdi-circle-outline" /> escolhe os campos mostrados nos popups dos nós,
            e <v-icon icon="mdi-link" />, os campos mostrados nos popups dos links.
          </dd>
          <dt>Raiz &amp; Profundidade</dt>
          <dd>Apenas na Árvore de conexões. O host a partir do qual a árvore começa (por padrão, a origem mais ativa) e quantos saltos seguir. Clique em um nó para torná-lo a raiz.</dd>
          <dt>Máximo exibido</dt>
          <dd>Apenas no Círculo de conexões. Quantos dos hosts mais ativos ficam no anel. Passe o mouse sobre um host ou uma cor da legenda para destacar apenas os arcos dele.</dd>
        </dl>
        <ul>
          <li>
            Passe o mouse sobre um nó ou link para ver um popup com as sessões, os links e os campos que você escolheu.
            O popup pode ocultar o nó ou o link até que o gráfico seja redesenhado.
            Esc ou <v-icon icon="mdi-close" /> o fecha.
          </li>
          <li>Apenas em Conexões: arraste um nó para fixá-lo no lugar e clique em <v-icon icon="mdi-lock-open" /> para desbloquear todos os nós.</li>
          <li>Apenas em Conexões: <v-icon icon="mdi-plus-network" /> e <v-icon icon="mdi-minus-network" /> aumentam ou diminuem a distância entre os nós.</li>
          <li><v-icon icon="mdi-format-font-size-increase" /> e <v-icon icon="mdi-format-font-size-decrease" /> alteram o tamanho dos rótulos dos nós.</li>
          <li>Role, ou clique em <v-icon icon="mdi-magnify-plus" /> e <v-icon icon="mdi-magnify-minus" />, para aumentar e diminuir o zoom.</li>
          <li><v-icon icon="mdi-download" /> baixa um PNG do gráfico.</li>
        </ul>
        <div class="mt-2">
          Defina um intervalo de tempo de "Linha de Base" para mostrar mudanças na rede,
          destacando conexões novas ou antigas que aparecem na rede e desaparecem dela.
          Você verá, ao lado do rótulo de cada nó e nos popups dos nós, indicações que descrevem o estado de cada nó:
          <ul>
            <li>Nós novos ( ✨) - presentes nos resultados reais, mas não nos da linha de base.</li>
            <li>Nós antigos ( 🚫) - presentes apenas nos resultados da linha de base.</li>
            <li>Nós em ambos - presentes tanto nos resultados reais quanto nos da linha de base.</li>
          </ul>
        </div>
        <div class="mt-2">
          Depois de selecionar um intervalo de tempo como linha de base, "Visibilidade da Linha de Base" mostra:
          <ul>
            <li>Todos - todos os nós</li>
            <li>Real - nós presentes nos resultados da consulta do período "atual"</li>
            <li>Linha de Base - nós presentes nos resultados da consulta do período da "linha de base"</li>
            <li>Apenas novos - nós presentes no período "atual", mas NÃO no da "linha de base"</li>
            <li>Apenas linha de base - nós presentes no período da "linha de base", mas NÃO no "atual"</li>
          </ul>
        </div>
      </div>

      <hr>

      <!-- HUNT -->
      <h3 id="hunt">
        <v-icon icon="mdi-eye" />&nbsp;
        Caça
      </h3>
      <p>
        A página de Caça tem duas abas, divididas pelo momento em que olham as sessões:
        <strong>Pesquisar uma vez</strong> ( <v-icon icon="mdi-eye" /> ) pesquisa os pacotes das sessões que você já tem,
        e <strong>Continuar vigiando</strong> ( <v-icon icon="mdi-autorenew" /> ) continua verificando novas sessões à medida que chegam.
        Pesquisar uma vez e as caças recorrentes requerem a permissão de Caça (<code>packetSearch</code>), e as consultas periódicas ficam ocultas por <code>disableCron</code>.
      </p>
      <table class="arkime-table mb-3">
        <thead>
          <tr>
            <th>&nbsp;</th>
            <th>O que examina</th>
            <th>Quando</th>
            <th>Custo</th>
            <th>O que faz com uma correspondência</th>
          </tr>
        </thead>
        <tbody>
          <tr>
            <th><v-icon icon="mdi-eye" />&nbsp;Caça (Pesquisar uma vez)</th>
            <td>Conteúdo dos pacotes: texto, hex ou regex</td>
            <td>Uma vez, no intervalo de tempo da barra de busca</td>
            <td>Pesado, lê o pcap, uma caça de cada vez</td>
            <td>Adiciona huntName e huntId, notifica, pode gerar uma detecção</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-eye-refresh" />&nbsp;Caça recorrente (Continuar vigiando)</th>
            <td>Conteúdo dos pacotes das sessões que correspondem a uma expressão</td>
            <td>A cada poucos minutos, nas novas sessões</td>
            <td>Pesado, reveza com as outras caças</td>
            <td>O mesmo que uma caça</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-database-refresh" />&nbsp;Consulta periódica (Continuar vigiando)</th>
            <td>Campos de sessão que o Arkime indexou, qualquer expressão</td>
            <td>A cada minuto, nas novas sessões com 90 segundos de atraso</td>
            <td>Leve</td>
            <td>Marca com tags, exporta para outro cluster, notifica, pode gerar uma detecção</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-file-code" />&nbsp;Regras de detecção, scripts e plugins</th>
            <td>A sessão como a captura a vê</td>
            <td>À medida que os pacotes chegam</td>
            <td>O mais leve</td>
            <td>Gera uma detecção</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-shield-alert" />&nbsp;Página Detecções</th>
            <td colspan="4">
              Não é uma busca: é a lista para triagem de tudo o que os itens acima geraram.
            </td>
          </tr>
        </tbody>
      </table>
      <p>
        Uma consulta periódica que gera detecções e uma regra em um arquivo de regras podem parecer semelhantes.
        Use uma regra quando os campos de que ela precisa são conhecidos no momento da captura e a regra pode ficar em um arquivo;
        use uma consulta periódica para campos adicionados depois, como campos do WISE ou tags, ou quando usuários sem acesso aos arquivos de regras precisarem criá-la.
      </p>
      <p>
        A aba Pesquisar uma vez permite que os usuários pesquisem texto dentro dos pacotes das sessões, para encontrar o que a indexação deixou passar.
        Para iniciar uma caça, clique no botão "Criar um trabalho de busca de pacotes" à direita das abas.
        O formulário começa com quais sessões pesquisar: uma expressão e um intervalo de tempo.
        Eles começam com a sua busca na página de Sessões, então restringir as sessões lá antes também funciona.
        Abaixo deles, o formulário mostra quantas sessões a caça pesquisará, e esse número é atualizado conforme você os altera.
        O restante do formulário é descrito abaixo:
      </p>
      <dl class="dl-horizontal dl-horizontal-wide">
        <dt>Nome</dt>
        <dd>O nome da caça (várias caças podem ter o mesmo nome)</dd>
        <dt>Número máximo de pacotes a examinar por sessão</dt>
        <dd>O número máximo de pacotes que a caça pesquisará dentro de cada sessão</dd>
        <dt>Notificadores</dt>
        <dd>Notificadores opcionais a acionar quando houver um erro, quando houver correspondências (a cada 10 minutos) ou quando a caça for concluída.</dd>
        <dt>Descrição</dt>
        <dd>A descrição da caça (útil ao compartilhar)</dd>
        <dt>Texto de Busca</dt>
        <dd>O texto a pesquisar, como ascii, ascii (diferencia maiúsculas), hex, regex segura ou regex hex segura (sintaxe RE2)</dd>
        <dt>Pesquisar pacotes de origem/destino</dt>
        <dd>Se devem ser pesquisados os pacotes de origem, os de destino ou ambos. É preciso selecionar pelo menos um.</dd>
        <dt>Pesquisar pacotes brutos/remontados</dt>
        <dd>Se devem ser pesquisados os pacotes brutos ou os remontados</dd>
        <dt>Compartilhar com funções</dt>
        <dd>As funções que podem ver os resultados.</dd>
        <dt>Usuários</dt>
        <dd>Uma lista de usuários separados por vírgulas a adicionar à caça para que possam ver os resultados.</dd>
        <dt>Recorrente</dt>
        <dd>
          Para continuar pesquisando novas sessões em vez de pesquisar uma vez, crie uma caça recorrente na aba Continuar vigiando.
        </dd>
        <dt>Gerar detecções</dt>
        <dd>
          Gera uma detecção para cada sessão correspondente, com o nome, a severidade e as demais configurações informadas.
          Exibido quando o banco de dados foi atualizado, e requer um dos <code>detectionsCreateRoles</code> (padrão arkimeAdmin) para ativar ou alterar.
        </dd>
      </dl>
      <p>
        Depois de criada, a caça é adicionada à <strong>fila de trabalhos de caça</strong>. As caças são executadas uma de cada vez e
        podem ser pausadas para que outra caça possa ser executada. Depois de concluída, a caça é adicionada ao
        <strong>histórico de trabalhos de caça</strong>. Ali você pode abrir as sessões que corresponderam à caça,
        executá-la novamente em um intervalo de tempo que você escolher ( <v-icon icon="mdi-refresh" /> ) ou repeti-la no intervalo de tempo original dela ( <v-icon icon="mdi-repeat" /> ),
        alterar a descrição e com quem ela é compartilhada, ou excluí-la do histórico.
        Você também pode cancelar uma caça. Isso simplesmente interrompe a busca nos pacotes e move a caça para o histórico de caças.
      </p>
      <p>
        As caças adicionam os campos <code>huntName</code> e <code>huntId</code> às sessões à medida que elas correspondem.
        Você pode pesquisar esses campos na barra de busca de sessões a qualquer momento. Excluir uma caça do histórico
        não remove esses campos das sessões. Se houver correspondências e você tiver privilégios de remoção, você
        pode remover esses campos clicando no botão <v-icon icon="mdi-close" />.
      </p>
      <p>
        <strong>Informação:</strong> um usuário comum só pode ver/pausar/excluir as suas próprias caças (e ver os resultados das caças compartilhadas com ele), mas um administrador pode ver/pausar/excluir todas as caças.<br>
        <strong>Aviso:</strong> a busca nos pacotes leva muito tempo e pode deixar o viewer mais lento se você pesquisar muitas sessões.
        Os usuários são alertados se tentarem pesquisar mais de 100.000 sessões. Usuários comuns não podem pesquisar mais de 1.000.000
        de sessões, e administradores não podem pesquisar mais de 10.000.000 de sessões (esses valores podem ser substituídos na configuração).
      </p>
      <h6 id="periodicQueries">
        <v-icon icon="mdi-autorenew" />&nbsp;
        Continuar vigiando
      </h6>
      <p>
        A aba Continuar vigiando lista as vigilâncias: consultas periódicas ( <v-icon icon="mdi-database-refresh" /> ), que verificam campos de sessão,
        e caças recorrentes ( <v-icon icon="mdi-eye-refresh" /> ), que também pesquisam o conteúdo dos pacotes.
        "Nova vigilância" pergunta qual delas criar. Expanda uma vigilância para alterá-la.
        <br>
        Uma caça recorrente continua pesquisando, a cada poucos minutos, novas sessões que correspondam à sua expressão, a partir do horário de início escolhido para ela.
        Ela é executada alguns minutos atrás do momento atual. Entre uma verificação e outra ela aguarda ( <v-icon icon="mdi-timer-sand" /> ),
        e continua até ser pausada ou interrompida. Uma caça recorrente interrompida vai para o histórico de caças na aba Pesquisar uma vez.
        <br>
        As Consultas Periódicas podem marcar com tags as sessões correspondentes, ou marcá-las e enviá-las para outro cluster,
        gerar uma detecção para cada sessão correspondente (requer um dos <code>detectionsCreateRoles</code>, padrão arkimeAdmin),
        e acionar notificadores. A consulta é executada sobre as sessões com um atraso de 90 segundos, para garantir que todas
        as atualizações daquela sessão tenham sido concluídas.
      </p>

      <template v-if="!$constants.DISABLE_DETECTIONS_UI">
        <hr>

        <!-- DETECTIONS -->
        <h3 id="detections">
          <v-icon icon="mdi-shield-alert-outline" />&nbsp;
          Detecções
        </h3>
        <p>
          A página Detecções lista os registros de detecção gerados por arquivos de regras, scripts, plugins, caças e consultas periódicas.
          Um registro é uma detecção de uma regra; repetições enquanto ele ainda está aberto somam à sua contagem em vez de criar novos registros.
          A página busca no intervalo de tempo escolhido na barra de busca.
          Para ativar as detecções, usar as regras de exemplo ou escrever as suas, consulte <a href="https://arkime.com/detections">arkime.com/detections</a>.
        </p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Busca</dt>
          <dd>
            Uma expressão sobre os registros, por exemplo <code>severity &gt;= medium &amp;&amp; ip == 10.0.0.0/8</code>.
            Os campos são autocompletados enquanto você digita, e <v-icon icon="mdi-arrow-expand" /> abre um editor maior.
            Ela começa como <code>status != archived</code>, então os registros arquivados ficam ocultos; limpe-a para ver todos os registros.
          </dd>
          <dt>Severidade</dt>
          <dd>
            As contagens Alta, Média, Baixa e Info. Clique em uma para adicioná-la à busca, por exemplo <code>severity == high</code>.
          </dd>
          <dt>Registros / Por regra</dt>
          <dd>
            Registros lista cada registro. Por regra os agrupa por regra com quantos registros há e a contagem total;
            clique em uma regra para ver seus registros, ou em um cabeçalho de coluna para ordenar por ele.
          </dd>
          <dt>Detalhes</dt>
          <dd>
            Expanda um registro para ver sua regra, a definição da regra, conjunto de regras, categoria, referências, vulnerabilidades, técnicas MITRE ATT&amp;CK,
            escopo, identificador, Community ID, evidências e histórico de triagem.
            "Ver sessões" abre a página Sessões nas sessões em que ele foi gerado, e o número ao lado é quantas são.
          </dd>
          <dt>Triagem</dt>
          <dd>
            Selecione registros e escale, marque-os como precisando de ajuste, arquive ou marque-os como novos, com um comentário opcional.
            A triagem é compartilhada por todos e requer um dos <code>detectionsTriageRoles</code> (padrão arkimeAdmin).
          </dd>
        </dl>
        <p>
          Caças e Consultas Periódicas também podem gerar detecções, com a regra <code>hunt.&lt;id&gt;</code> ou <code>query.&lt;id&gt;</code>.
          Elas recebem a data em que a sessão ocorreu, e são mantidas ao excluir a caça ou a consulta.
        </p>
        <p>
          Sessões com uma detecção têm os campos <code>detection.id</code>, <code>detection.rule</code> e
          <code>detection.severity</code>, e o painel Detecções da página Arkime os mostra em gráficos.
        </p>
        <p>
          Um ponto no menu Detecções indica que há detecções novas desde a última vez que o usuário abriu esta página, na cor da gravidade mais alta.
          A gravidade mais baixa que o mostra é definida em Ponto de detecções nas Configurações, Média por padrão.
        </p>
      </template>

      <hr>

      <!-- FEATHERPRINT -->
      <h3 id="featherprint">
        <v-icon icon="mdi-fingerprint" />&nbsp;
        Featherprint
      </h3>
      <p>
        O Featherprint faz a identificação passiva (fingerprinting) de dispositivos. Ele monta um registro para cada IP a partir dos metadados de ARP, DHCP, DNS/mDNS, NBNS e SSDP
        que o Arkime já captura: o endereço MAC do dispositivo (e os MACs anteriores), nomes de host, serviços anunciados,
        atributos de DHCP e SSDP, os horários em que foi visto pela primeira e pela última vez e uma classificação (printer, chromecast, windows_pc e assim por diante).
        O viewer mantém os registros atualizados para as sub-redes que o administrador configurou, registra um histórico de alterações
        e gera uma <a href="help#detections">detecção</a> para dispositivos novos ou alterados.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-format-list-bulleted" /> IPs rastreados</dt>
        <dd>
          Os dispositivos das sub-redes monitoradas, com IP, MAC, nome, classificação e o horário em que foram vistos pela última vez.
          Filtre por IP, MAC, nome, classificação ou fabricante DHCP, clique em um cabeçalho para ordenar
          e expanda uma linha para ver os detalhes e o histórico de alterações do dispositivo.
          Clique em um IP, MAC ou nome para abrir o <a href="help#valueMenu">menu de valor</a> dele.
          Esta lista fica vazia se nenhuma sub-rede estiver configurada.
          Com mais de 10.000 dispositivos, apenas os 10.000 vistos mais recentemente são listados, e a página informa isso.
        </dd>
        <dt><v-icon icon="mdi-magnify" /> Consultar</dt>
        <dd>
          Identifica qualquer IP sob demanda a partir das sessões do intervalo de tempo que você escolher (de 15 minutos a 30 dias).
          IPs são reatribuídos, então ela lê primeiro as sessões mais recentes e para onde o IP esteve pela última vez no MAC de outro dispositivo; esse dispositivo é mostrado como Dispositivo anterior.
          Um MAC que respondeu pelo IP junto com o atual, como em um ARP spoofing, é mostrado como Dispositivo em conflito e não a interrompe; MACs de ARP e DHCP só são comparados com os do mesmo tipo, já que uma ponte ou um proxy ARP pode mostrar um dispositivo com dois.
          Uma consulta não é salva e não gera alertas.
          O <a href="help#valueMenu">menu de valor</a> de todo IP tem um item "Featherprint Lookup" que abre esta consulta.
        </dd>
        <dt><v-icon icon="mdi-shield-alert-outline" /> Detecções</dt>
        <dd>
          Abre a página Detecções nas detecções abertas do Featherprint.
          Um dispositivo novo ou alterado, como um novo IP ou MAC, ou um MAC, nome ou serviço alterado, gera uma detecção
          na sessão mais recente que mostra a mudança, com uma regra para cada tipo de mudança, como <code>featherprint.changeMac</code>.
          Faça a triagem delas lá como de qualquer outra detecção; o chip Origem "Featherprint" encontra todas.
        </dd>
      </dl>
      <p>
        "Atualizar a cada" recarrega a página periodicamente, e passar o mouse sobre <v-icon icon="mdi-progress-clock" /> mostra até onde a
        varredura em segundo plano chegou. IPs rastreados exige que o banco de dados esteja atualizado para a versão 89, e suas detecções, para a versão 92; Consultar funciona sem nenhuma das duas.
        Veja <a href="help#featherprintadmin">Administração do Featherprint</a> para saber como ele é configurado.
      </p>

      <hr>

      <!-- FILES -->
      <h3 id="files">
        <v-icon icon="mdi-file-multiple-outline" />&nbsp;
        Arquivos
      </h3>
      <p>
        A página de Arquivos mostra, em formato de tabela, os arquivos PCAP que foram gravados.
        Por padrão, ela mostra o número do arquivo, o nó, o nome, se o arquivo está bloqueado, a primeira data e o tamanho do arquivo.
        Use o menu de colunas para adicionar mais colunas, como a última data, os pacotes, as sessões, a codificação e a compressão.
        Pesquise os arquivos pelo nome.
      </p>

      <hr>

      <!-- STATS -->
      <h3 id="stats">
        <v-icon icon="mdi-chart-line" />&nbsp;
        Estatísticas
      </h3>
      <p>
        Há várias abas com estatísticas sobre os seus nós de captura e o banco de dados; elas são enumeradas abaixo.
        As abas do banco de dados dependem de qual banco de dados o seu cluster usa.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-chart-areaspline" />&nbsp;
          Gráficos de Captura
        </h6>
        <p>
          A aba Gráficos de Captura exibe gráficos em tempo real que representam o que o nó de captura está fazendo.
          Os valores maiores são sobrepostos em cores sucessivamente mais escuras.
          Passe o mouse sobre o gráfico para ver o que cada nó de captura está capturando em um momento específico.
        </p>
        <p>
          <strong>Dica:</strong>
          estes gráficos têm 1440 pixels de largura (4 horas de dados em intervalos de 10 segundos).
          Expanda a janela do navegador para pelo menos 1500 pixels de largura para uma melhor visualização, ou uma barra de rolagem horizontal será exibida (eca).
        </p>
        <p>
          "Reinícios de Captura" desenha uma linha tracejada nos gráficos cada vez que o nó de captura foi iniciado; passe o mouse sobre ela para ver a hora.
          Também está na aba Estatísticas de Captura, para os gráficos exibidos quando uma linha da tabela é aberta.
        </p>
        <h6>
          <v-icon icon="mdi-speedometer" />&nbsp;
          Estatísticas de Captura
        </h6>
        <p>
          A aba Estatísticas de Captura exibe informações de cada nó de captura,
          como um painel de cartões de nós ( <v-icon icon="mdi-view-dashboard-outline" /> ) ou como uma tabela ( <v-icon icon="mdi-table" /> ).
          Na tabela, use a lista suspensa de configuração de colunas para alterar quais colunas são mostradas.
        </p>
        <dl class="dl-horizontal">
          <dt>Nó</dt>
          <dd>O nome do nó de captura</dd>
          <dt>Hora</dt>
          <dd>A hora informada pelo nó de captura</dd>
          <dt>Sessões</dt>
          <dd>O número de sessões que estão sendo monitoradas na memória no momento</dd>
          <dt>Espaço Livre</dt>
          <dd>Espaço livre em todos os discos configurados</dd>
          <dt>CPU</dt>
          <dd>Porcentagem de CPU que o Arkime está usando</dd>
          <dt>Memória</dt>
          <dd>Quantidade de memória que o Arkime está usando</dd>
          <dt>Fila de Pacotes</dt>
          <dd>Número de pacotes que aguardam processamento</dd>
          <dt>Fila de Disco</dt>
          <dd>Número de blocos de dados que aguardam gravação em disco</dd>
          <dt>Fila ES</dt>
          <dd>Número de requisições ao banco de dados que aguardam envio</dd>
          <dt>Pacotes/s</dt>
          <dd>O número de pacotes que recebemos, que não estão corrompidos e que tentamos adicionar a uma packetQ, por segundo</dd>
          <dt>Bytes/s</dt>
          <dd>O tamanho de todos os pacotes que recebemos, que não estão corrompidos e que tentamos adicionar a uma packetQ, por segundo</dd>
          <dt>Sessões/s</dt>
          <dd>Número de sessões enviadas ao banco de dados por segundo</dd>
          <dt>Pacotes Perdidos/s</dt>
          <dd>Número de pacotes descartados por segundo, conforme informado pelo SO ou pela placa de rede (o Arkime nunca os vê)</dd>
          <dt>Bits/Seg</dt>
          <dd>O mesmo que Bytes/s, mas em bits por segundo</dd>
          <dt>Bytes Escritos/s</dt>
          <dd>O tamanho de todos os pacotes que o Arkime vai gravar em disco, por segundo</dd>
          <dt>Bytes Não Escritos/s</dt>
          <dd>O tamanho de todos os pacotes que o Arkime não vai gravar em disco, mas que processamos, por segundo</dd>
          <dt>Sessões TCP/UDP/ICMP/SCTP/ESP Ativas</dt>
          <dd>Número de sessões de cada protocolo que o Arkime está monitorando no momento</dd>
          <dt>Espaço Usado</dt>
          <dd>Espaço usado em todos os discos configurados</dd>
          <dt>Tempo de Resposta de Saúde ES MS</dt>
          <dd>Quanto tempo levou a verificação de saúde do banco de dados</dd>
          <dt>Fila de Fechamento</dt>
          <dd>Número de sessões TCP que receberam um FIN e para as quais o Arkime está aguardando para ver se foram realmente fechadas</dd>
          <dt>Fila de Espera</dt>
          <dd>Número de sessões que estão prontas para serem gravadas, mas aguardam a conclusão de uma requisição assíncrona (wise, plugins)</dd>
          <dt>Fragmentos Ativos</dt>
          <dd>Número de pacotes que aguardam a chegada dos fragmentos IP restantes</dd>
          <dt>Fragmentos Perdidos/Seg</dt>
          <dd>Número de pacotes descartados por sobrecarga de fragmentos ou por timeouts</dd>
          <dt>Total Perdido/Seg</dt>
          <dd>Soma das métricas de descartes na entrada e por sobrecarga</dd>
          <dt>Bytes de Sessão ES/Seg</dt>
          <dd>O tamanho dos documentos de sessão enviados ao banco de dados por segundo</dd>
          <dt>Perdas por Sobrecarga/s</dt>
          <dd>Número de pacotes descartados porque não havia nenhuma fila de pacotes livre para processá-los</dd>
          <dt>Perdas por Duplicata/s</dt>
          <dd>Número de pacotes duplicados descartados por segundo</dd>
          <dt>Perdas ES/s</dt>
          <dd>Número de requisições ao banco de dados descartadas por estouro da fila, por segundo</dd>
          <dt>Tamanho de Sessão ES/Seg</dt>
          <dd>O tamanho médio dos documentos de sessão enviados ao banco de dados</dd>
          <dt>Retenção</dt>
          <dd>Até que ponto no passado vai o PCAP mais antigo do nó</dd>
          <dt>Hora de Início / Tempo de Execução</dt>
          <dd>Quando o processo de captura foi iniciado e há quanto tempo ele está em execução</dd>
          <dt>Versão Arkime</dt>
          <dd>A versão do Arkime que o nó de captura está executando</dd>
        </dl>
        <p>
          <em>
            <strong>Dica:</strong>
            clique no botão <v-icon icon="mdi-plus" /> para exibir gráficos sobre as informações da tabela.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-server" />&nbsp;
          Nós ES
        </h6>
        <p>
          A aba Nós ES exibe informações de cada nó do OpenSearch/Elasticsearch, como um painel ou como uma tabela.
          Na tabela, use a lista suspensa de configuração de colunas para alterar quais colunas são mostradas.
          Um <code>dbAdmin</code> pode retirar um nó ou o IP dele da alocação de shards, ou incluí-lo novamente, usando o menu da linha.
        </p>
        <dl class="dl-horizontal">
          <dt>Nome</dt>
          <dd>O nome do nó ES</dd>
          <dt>Documentos</dt>
          <dd>O número total de documentos que este nó ingeriu</dd>
          <dt>Disco Usado</dt>
          <dd>O disco usado pelo armazenamento do OpenSearch/Elasticsearch</dd>
          <dt>Disco Livre</dt>
          <dd>O disco livre para o armazenamento do OpenSearch/Elasticsearch</dd>
          <dt>Tamanho do Heap</dt>
          <dd>Heap da JVM usado, em bytes</dd>
          <dt>Carga do SO</dt>
          <dd>Carga média do sistema calculada no momento</dd>
          <dt>CPU</dt>
          <dd>Uso de CPU em porcentagem</dd>
          <dt>Leitura/s</dt>
          <dd>O número de bytes lidos por segundo em todos os dispositivos usados pelo OpenSearch/Elasticsearch</dd>
          <dt>Escrita/s</dt>
          <dd>O número de bytes gravados por segundo em todos os dispositivos usados pelo OpenSearch/Elasticsearch</dd>
          <dt>Buscas/s</dt>
          <dd>Operações atuais da fase de consulta por segundo</dd>
          <dt>Scrolls/s</dt>
          <dd>Operações de scroll por segundo</dd>
          <dt>IP</dt>
          <dd>IP do nó</dd>
          <dt>IP Excluído</dt>
          <dd>Se o nó está excluído por IP no momento</dd>
          <dt>Nó Excluído</dt>
          <dd>Se o nó está excluído pelo nome do nó no momento</dd>
          <dt>Tamanho Não Heap</dt>
          <dd>Memória em uso que não está no heap</dd>
          <dt>Tempo de Busca</dt>
          <dd>Tempo gasto em buscas</dd>
          <dt>Tarefas de Escrita</dt>
          <dd>Tarefas de escrita concluídas e rejeitadas, e o limite da fila de escrita</dd>
          <dt>Hot/Warm &amp; Zona</dt>
          <dd>Os atributos hot/warm e de zona do nó</dd>
          <dt>Shards &amp; Segmentos</dt>
          <dd>Número de shards e segmentos no nó</dd>
          <dt>Tempo de Atividade &amp; Versão</dt>
          <dd>Há quanto tempo o nó está em execução e a versão dele</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-database" />&nbsp;
          Índices ES
        </h6>
        <p>
          A aba Índices ES exibe uma tabela com informações de cada índice do OpenSearch/Elasticsearch.
          Use a lista suspensa de configuração de colunas para alterar quais campos são mostrados.
          Um <code>dbAdmin</code> pode excluir (com privilégios de remoção de dados), otimizar, fechar ou abrir e reduzir um índice usando o menu da linha.
        </p>
        <dl class="dl-horizontal">
          <dt>Nome</dt>
          <dd>O nome do índice</dd>
          <dt>Documentos</dt>
          <dd>O número de documentos no índice</dd>
          <dt>Tamanho em Disco</dt>
          <dd>O tamanho do armazenamento do OpenSearch/Elasticsearch para este índice</dd>
          <dt>Shards</dt>
          <dd>Número de shards criados para este índice</dd>
          <dt>Segmentos</dt>
          <dd>Número de segmentos deste índice</dd>
          <dt>Réplicas</dt>
          <dd>Número de réplicas do shard primário neste índice</dd>
          <dt>Memória</dt>
          <dd>Quanta memória é usada por este índice</dd>
          <dt>Saúde</dt>
          <dd>A saúde do índice (verde, amarelo ou vermelho)</dd>
          <dt>Status</dt>
          <dd>Se um índice está aberto ou fechado</dd>
          <dt>Data de Criação</dt>
          <dd>Quando o índice foi criado</dd>
          <dt>Operações de Fase de Consulta Atuais</dt>
          <dd>Buscas em execução no momento nos shards primários do índice</dd>
          <dt>UUID</dt>
          <dd>O UUID interno do índice</dd>
          <dt>Hot/Warm</dt>
          <dd>Se o índice está em nós hot ou warm</dd>
          <dt>Shards/Nó</dt>
          <dd>O número máximo de shards do índice permitido em um nó</dd>
          <dt>Versão ES</dt>
          <dd>A versão com a qual o índice foi criado</dd>
          <dt>Disco Por Doc</dt>
          <dd>O espaço médio em disco usado por documento</dd>
          <dt>Codec</dt>
          <dd>O codec de compressão do índice</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-format-list-checks" />&nbsp;
          Tarefas ES
        </h6>
        <p>
          A aba Tarefas ES exibe uma tabela com informações de cada tarefa do OpenSearch/Elasticsearch.
          Use a lista suspensa de configuração de colunas para alterar quais campos são mostrados.
        </p>
        <p>
          Quando as sessões são armazenadas no OpenSearch/Elasticsearch, a aba também pode mostrar as últimas 100 ou as 25 buscas de sessões mais lentas que este viewer concluiu desde que iniciou.
          Decorrido é quanto tempo o viewer esperou, e Tempo do ES é quanto a busca levou segundo o OpenSearch/Elasticsearch.
          A obtenção das próximas páginas de uma busca grande só é listada quando está entre as mais lentas ou falha.
          Somente um <code>dbAdmin</code> vê o texto e os erros das buscas.
          As buscas que o viewer executa em segundo plano têm como usuário um nome entre parênteses, como <code>(hunt:userid)</code>, <code>(cron:userid)</code> para uma consulta periódica ou <code>(featherprint)</code>.
        </p>
        <dl class="dl-horizontal">
          <dt>Ação</dt>
          <dd>A ação que a tarefa está executando</dd>
          <dt>Descrição</dt>
          <dd>Mais detalhes sobre a ação que está sendo executada</dd>
          <dt>Hora de Início</dt>
          <dd>A hora em que a tarefa foi iniciada (a tarefa é removida desta lista ao ser concluída)</dd>
          <dt>Tempo de Execução</dt>
          <dd>Quanto tempo a tarefa já levou</dd>
          <dt>Filhos</dt>
          <dd>O número de tarefas filhas associadas a esta tarefa</dd>
          <dt>Usuário</dt>
          <dd>O usuário do Arkime que iniciou a tarefa</dd>
          <dt>Cancelável</dt>
          <dd>Se a tarefa pode ser interrompida</dd>
          <dt>ID</dt>
          <dd>O id da tarefa</dd>
          <dt>Tipo</dt>
          <dd>O tipo de tarefa</dd>
        </dl>
        <p>
          <em>
            <strong>Dica:</strong>
            um <code>dbAdmin</code> pode cancelar uma tarefa clicando no botão
            <v-icon icon="mdi-delete" />, ou todas as tarefas canceláveis com "Cancelar Todas as Tarefas".
            Isso é útil quando você executa uma consulta que está demorando mais do que o esperado.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-sitemap" />&nbsp;
          Shards ES
        </h6>
        <p>
          A aba Shards ES exibe uma matriz com os índices e os nós do ES.
          Cada célula informa o número de shards que aquele índice tem naquele nó específico.
          <span class="arkime-badge arkime-badge--grey">Cinza</span> significa que é um shard alternativo, e a
          <span
            class="arkime-badge"
            :style="{backgroundColor: 'rgb(var(--v-theme-primary))', color: 'rgb(var(--v-theme-button-fg))'}">outra cor</span> significa que é um shard primário.
          Passe o mouse sobre uma célula para obter mais informações.
          Um <code>dbAdmin</code> pode pedir a explicação de por que um shard não está alocado, ou excluir shards não atribuídos.
        </p>
        <h6>
          <v-icon icon="mdi-lifebuoy" />&nbsp;
          Recuperação ES
        </h6>
        <p>
          A aba Recuperação ES exibe uma tabela com informações de cada recuperação de índice do
          OpenSearch/Elasticsearch.  Por padrão, ela mostra apenas informações sobre os índices que ainda aguardam recuperação.
          É uma visão simples da API <code>/_cat/recovery</code> do OpenSearch/Elasticsearch.
        </p>
        <dl class="dl-horizontal">
          <dt>Índice</dt>
          <dd>O nome do índice</dd>
          <dt>Shard</dt>
          <dd>O número do shard</dd>
          <dt>Tempo</dt>
          <dd>O tempo de recuperação</dd>
          <dt>Tipo</dt>
          <dd>O tipo de recuperação</dd>
          <dt>Estágio</dt>
          <dd>O estágio da recuperação</dd>
          <dt>Host de Origem</dt>
          <dd>O host de origem</dd>
          <dt>Nó de Origem</dt>
          <dd>O nome do nó de origem</dd>
          <dt>Host de Destino</dt>
          <dd>O host de destino</dd>
          <dt>Nó de Destino</dt>
          <dd>O nome do nó de destino</dd>
          <dt>Arquivos</dt>
          <dd>O número de arquivos a recuperar</dd>
          <dt>Arquivos Recuperados</dt>
          <dd>Os arquivos recuperados</dd>
          <dt>Arquivos %</dt>
          <dd>A porcentagem de arquivos recuperados</dd>
          <dt>Total de Arquivos</dt>
          <dd>O número total de arquivos</dd>
          <dt>Bytes</dt>
          <dd>O número de bytes a recuperar</dd>
          <dt>Bytes Recuperados</dt>
          <dd>Os bytes recuperados</dd>
          <dt>Bytes %</dt>
          <dd>A porcentagem de bytes recuperados</dd>
          <dt>Total de Bytes</dt>
          <dd>O número total de bytes</dd>
          <dt>Translog</dt>
          <dd>O número de operações de translog a recuperar</dd>
          <dt>Translog Recuperado</dt>
          <dd>As operações de translog recuperadas</dd>
          <dt>Translog %</dt>
          <dd>A porcentagem de operações de translog recuperadas</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-database" />&nbsp;
          Arkstore, ClickHouse, PostgreSQL &amp; SQLite
        </h6>
        <p>
          Quando as sessões são armazenadas no arkstore, a aba Estatísticas AS mostra o tamanho dele em disco, a memória e as buscas do viewer, e
          o quanto cada cache está cheio e com que frequência ele tem a resposta. Cada viewer tem sua própria memória, buscas e caches.
          A aba Índices AS mostra as sessões, o tamanho e o intervalo de tempo de cada índice, e a aba Consultas AS as buscas em execução e na fila.
          Um <code>dbAdmin</code> pode encerrar uma busca e excluir (com privilégios de remoção de dados) um índice.
        </p>
        <p>
          Quando as sessões são armazenadas no ClickHouse, as abas Consultas CH e Partições CH mostram as consultas em execução e o
          tamanho, as linhas e a memória de cada partição. Quando o banco de dados do cluster ou o de usuários é PostgreSQL, as abas Consultas PG e Tabelas PG
          mostram o mesmo para as consultas e tabelas dele.
          Um <code>dbAdmin</code> pode encerrar uma consulta, otimizar ou excluir (com privilégios de remoção de dados) uma partição e executar vacuum em uma tabela.
        </p>
        <p>
          As abas Consultas AS e Consultas CH podem mostrar as consultas em execução, ou as últimas 100 ou as 25 mais lentas que este viewer concluiu desde que iniciou.
          Somente um <code>dbAdmin</code> vê o texto e os erros das consultas.
          As buscas que o viewer executa em segundo plano têm como usuário um nome entre parênteses, como <code>(hunt:userid)</code>, <code>(cron:userid)</code> para uma consulta periódica ou <code>(featherprint)</code>.
        </p>
        <p>
          Quando o banco de dados do cluster ou o de usuários é SQLite, a aba SQLite mostra o tamanho de cada arquivo, o espaço livre no disco dele e
          as linhas e o tamanho de cada tabela. As tabelas são contadas no máximo uma vez por minuto, com menos frequência em um banco de dados grande.
        </p>
      </div>

      <hr>

      <!-- HISTORY -->
      <h3 id="history">
        <v-icon icon="mdi-history" />&nbsp;
        Histórico
      </h3>
      <p>
        A página de Histórico permite ver as ações e as consultas feitas no Arkime.
        Ela serve tanto como histórico para um usuário quanto como recurso de auditoria
        para um administrador. Um usuário que não é administrador só pode ver as suas próprias ações. Um usuário
        administrador pode ver as ações de todos os usuários.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-magnify" /> Pesquisar</dt>
        <dd>
          Texto simples, sem <code>==</code>, <code>!=</code>, <code>&lt;</code> ou <code>&gt;</code>,
          encontra os itens do histórico cuja expressão, usuário, API ou visualização o contém.
          Qualquer outra coisa é uma expressão sobre os campos do histórico, por exemplo
          <code>api == /api/sessions &amp;&amp; query.time &gt; 1000</code> ou <code>records.filtered == 0</code>.
          Os campos são <code>user</code>, <code>api</code>, <code>method</code>, <code>page</code>,
          <code>expression</code>, <code>view</code>, <code>view.expression</code>, <code>query</code>,
          <code>range</code> (segundos), <code>query.time</code> (milissegundos), <code>records.returned</code>,
          <code>records.filtered</code> e <code>records.total</code>; administradores também podem pesquisar <code>forced.expression</code>.
          Combine-os com <code>&amp;&amp;</code>, <code>||</code>, <code>!</code> e parênteses, e compare com
          os curingas <code>*</code> e <code>?</code>, listas como <code>[GET,POST]</code>, <code>/regex/</code> e <code>EXISTS!</code>;
          nos campos de expressão, visualização e consulta, <code>*text*</code> ignora maiúsculas e minúsculas.
          Campos e valores são preenchidos automaticamente enquanto você digita, e <v-icon icon="mdi-arrow-expand" /> abre um editor maior.
        </dd>
        <dt><v-icon icon="mdi-clock-outline" /> Intervalo de tempo</dt>
        <dd>Filtre o histórico por um intervalo de tempo usando os controles de tempo abaixo da barra de busca.</dd>
        <dt><v-icon icon="mdi-account-circle" /> Todo / Meu</dt>
        <dd>Os administradores podem alternar entre ver o histórico de todos e apenas o seu próprio. Uma pesquisa com <code>user ==</code> ou <code>user !=</code> escolhe os usuários por conta própria, então o botão fica desativado enquanto isso.</dd>
        <dt><v-icon icon="mdi-sort" /> Ordenar</dt>
        <dd>Ordene o histórico clicando em qualquer cabeçalho de coluna.</dd>
        <dt><v-icon icon="mdi-plus" /> Expandir</dt>
        <dd>Exibe mais informações sobre um item do histórico.</dd>
        <dt><v-icon icon="mdi-folder-open" /> Abrir</dt>
        <dd>
          "Vai para" o item do histórico, abrindo a página a partir da qual a ação/consulta foi feita.
          Isso só está disponível para as principais requisições GET de uma página da aplicação.
        </dd>
        <dt><v-icon icon="mdi-trash-can-outline" /> Excluir</dt>
        <dd>Os administradores com privilégios de remoção de dados podem excluir itens do histórico.</dd>
      </dl>

      <hr>

      <!-- UPLOAD -->
      <h3 id="upload">
        <v-icon icon="mdi-tray-arrow-up" />&nbsp;
        Enviar
      </h3>
      <p>
        A página Enviar faz o upload de um arquivo PCAP para ser processado pelo Arkime, com tags opcionais, separadas por vírgulas, adicionadas às sessões dele.
        Ela só aparece quando o administrador configurou um <code>uploadCommand</code> e você tem uma das
        <code>uploadRoles</code> (arkimeUser por padrão).
      </p>

      <hr>

      <!-- SETTINGS -->
      <h3 id="settings">
        <v-icon icon="mdi-cog" />&nbsp;
        Configurações
      </h3>
      <p>
        A página de Configurações permite gerenciar as configurações gerais de cada usuário e é separada em diferentes abas.
        Um administrador pode atualizar as configurações de qualquer usuário.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-cog" />&nbsp;
          Geral
        </h6>
        <div>
          Aqui, um usuário pode:
          <ul>
            <li>Gerenciar o formato de fuso horário (local, local com fuso horário ou UTC) e se os milissegundos são mostrados</li>
            <li>Definir a sua página inicial (Arkime, Sessões ou Detecções)</li>
            <li>Definir a gravidade mais baixa que mostra um ponto no menu Detecções (Alta, Média, Baixa, Info ou Desligado)</li>
            <li>Definir qual aba dos detalhes da sessão abre primeiro (Detalhes, Pacotes, Shark ou a última usada)</li>
            <li>Definir o formato padrão dos pacotes nos detalhes da sessão</li>
            <li>Definir o número padrão de pacotes retornados</li>
            <li>Definir o padrão para mostrar ou ocultar as informações do pacote (timestamps)</li>
            <li>Definir se uma consulta é executada ao carregar a página de Sessões</li>
            <li>Definir a ordenação padrão da tabela de Sessões</li>
            <li>Definir o campo padrão do Gráfico SPI</li>
            <li>Definir os campos padrão de origem e de destino de Conexões, usados pelos gráficos de conexões do Gráfico SPI</li>
            <li>Escolher até 4 Filtros de Dados da Linha do Tempo, as métricas oferecidas pelos gráficos de linha do tempo e pelo Gráfico SPI</li>
            <li>Ocultar tags das sessões</li>
          </ul>
        </div>
        <h6>
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Painéis do Arkime
        </h6>
        <p>
          Aqui, um usuário pode renomear, compartilhar, reordenar os widgets, definir como padrão e excluir os
          <a href="help#arkime">painéis</a> que criou ou que foram compartilhados com ele.
          Os widgets em si são editados na página Arkime.
        </p>
        <h6>
          <v-icon icon="mdi-view-column" />&nbsp;
          Layouts de Colunas, de Campos de Info &amp; de Visualização SPI
        </h6>
        <p>
          Aqui, um usuário pode editar, compartilhar e excluir os seus layouts salvos de colunas da tabela de Sessões, de campos da coluna Info
          e de campos da Visualização SPI, incluindo a ordem dos campos (e a ordenação, no caso dos layouts de colunas).
        </p>
        <h6>
          <v-icon icon="mdi-chart-bar" />&nbsp;
          Gráficos SPI
        </h6>
        <p>
          Aqui, um usuário pode abrir, editar, compartilhar e excluir os <a href="help#savedGraphs">gráficos salvos na página do Gráfico SPI</a>.
        </p>
        <h6>
          <v-icon icon="mdi-brush" />&nbsp;
          Temas
        </h6>
        <p>
          Aqui, um usuário pode escolher entre vários temas de interface predefinidos, além de um logotipo.
          O tema é salvo na sua conta e vale para todos os aplicativos do Arkime.
          Se estiver se sentindo aventureiro e talvez um pouco ousado, ele pode criar o seu próprio tema personalizado e compartilhá-lo.
          <br>
          <em>
            <strong>Nota:</strong>
            tenha cuidado com este recurso; é fácil deixar a interface completamente inutilizável.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-lock" />&nbsp;
          Senha
        </h6>
        <p>
          Aqui, um usuário pode atualizar a sua senha.
        </p>
        <h6>
          <v-icon icon="mdi-two-factor-authentication" />&nbsp;
          Autenticação de Dois Fatores
        </h6>
        <p>
          Aqui, um administrador pode ativar a autenticação de dois fatores na sua conta escaneando um código QR
          com um aplicativo autenticador, ou desativá-la com um código.
        </p>
        <h6>
          <v-icon icon="mdi-eye" />&nbsp;
          Visualizações
        </h6>
        <p>
          Aqui, um usuário pode gerenciar as visualizações salvas, atualizando-as, excluindo-as, copiando-as, compartilhando-as ou transferindo-as para outro usuário.
          Um usuário também pode criar uma nova visualização nesta seção.
          Veja a seção <a
            href="help#views"
            class="no-decoration">Visualizações</a> para mais informações.
        </p>
        <h6>
          <v-icon icon="mdi-format-list-bulleted" />&nbsp;
          Atalhos
        </h6>
        <p>
          Aqui, um usuário pode criar, atualizar e excluir atalhos.
          Os atalhos são listas de IPs, strings ou números que podem ser usadas em consultas de busca.
          Por exemplo, crie uma lista de IPs e use-a em uma expressão
          de consulta <code>ip.src == $MY_IPS</code>. Os usuários podem compartilhar
          atalhos com usuários específicos listando o userId de cada usuário.
          Os usuários podem compartilhar atalhos com vários usuários compartilhando-os com
          funções. Por exemplo, compartilhar com a função "arkimeUser" compartilha
          o atalho com qualquer usuário que tenha acesso ao Arkime.
          <br>
          <strong>Dica:</strong> use <code>$</code> para autocompletar atalhos
          nas expressões de busca.
          <br>
          <strong>Nota:</strong> se os seus clusters estiverem configurados com usersElasticsearch
          e cronQueries, os atalhos serão sincronizados entre os clusters e ficarão disponíveis
          para uso em todos os clusters que têm acesso ao usersElasticsearch.
          <a
            href="https://arkime.com/settings#userselasticsearch"
            class="no-decoration">
            Veja as configurações para mais informações.
          </a>
          Os atalhos podem levar até um minuto para serem sincronizados com todos os clusters.
        </p>
        <h6>
          <v-icon icon="mdi-bell" />&nbsp;
          Notificadores
        </h6>
        <p>
          Aqui, um usuário <strong>administrador</strong> pode criar, atualizar, testar, compartilhar e excluir notificadores.
          Os notificadores disponíveis são Slack, Microsoft Teams, E-mail, Twilio, Pushover, Syslog e SNMP.
          Os notificadores podem ser usados para alertar os usuários de que consultas periódicas encontraram sessões correspondentes ou de que caças têm correspondências.
          Os notificadores alertam a cada <strong>10</strong> minutos se houver <strong>novas</strong> correspondências.
        </p>
      </div>

      <hr>

      <!-- ADMIN -->
      <h3 id="admin">
        <v-icon icon="mdi-shield-crown-outline" />&nbsp;
        Administração
      </h3>
      <p>
        A seção Administração do menu Sistema, na barra de navegação, reúne as páginas de administração.
        Cada página só é listada para os usuários que podem usá-la, e a seção fica oculta se você não puder usar nenhuma delas.
      </p>
      <div>
        <h6 id="users">
          <v-icon icon="mdi-account-multiple" />&nbsp;
          Usuários
        </h6>
        <p>
          A página de Usuários é onde um <code>usersAdmin</code> pode adicionar, modificar e excluir tanto Usuários quanto Funções de todo o ecossistema Arkime.
          O Arkime tem Funções integradas que controlam como os diferentes subsistemas são acessados.
          Você também pode criar Funções definidas pelo usuário, usadas para compartilhar diferentes itens.
          Há suporte a herança básica entre funções; assim, se você criar uma função 'team' e atribuir a ela a função cont3xtUser,
          qualquer usuário que receber a nova função 'team' também terá a função 'cont3xtUser' atribuída.
          Uma função definida pelo usuário pode indicar Atribuidores de Função, que podem adicionar e remover usuários daquela função na página de Funções.
        </p>

        <p>Funções do sistema:</p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>superAdmin</dt>
          <dd>Tem todas as funções do sistema atribuídas. Só pode ser atribuída por outro superAdmin. Os usuários com a função superAdmin são os únicos que podem atribuir funções Admin a outros usuários.</dd>
          <dt>usersAdmin</dt>
          <dd>Pode usar a página de Usuários para adicionar/modificar/excluir usuários, exceto usuários superAdmin. Os usuários com a função usersAdmin podem remover a atribuição de funções Admin, mas não atribuí-las a outros usuários.</dd>
          <dt>arkimeAdmin</dt>
          <dd>Pode fazer a configuração do Arkime, ver dados de outros usuários do Arkime e recebe automaticamente a função arkimeUser.</dd>
          <dt>arkimeUser</dt>
          <dd>Pode usar a aplicação viewer do Arkime</dd>
          <dt>cont3xtAdmin</dt>
          <dd>Pode fazer a configuração do Cont3xt, ver dados de outros usuários do Cont3xt e recebe automaticamente a função cont3xtUser.</dd>
          <dt>cont3xtUser</dt>
          <dd>Pode usar a aplicação Cont3xt</dd>
          <dt>parliamentAdmin</dt>
          <dd>Pode fazer a configuração do Parliament e recebe automaticamente a função parliamentUser.</dd>
          <dt>parliamentUser</dt>
          <dd>Pode dispensar problemas e notificações do Parliament. Diferentemente das outras funções, o Parliament não exige que uma função esteja definida para ser usado como dashboard</dd>
          <dt>wiseAdmin</dt>
          <dd>Pode fazer a configuração do WISE e recebe automaticamente a função wiseUser.</dd>
          <dt>wiseUser</dt>
          <dd>Pode usar a interface do WISE para fazer consultas e ver estatísticas</dd>
          <dt>dbAdmin</dt>
          <dd>Pode usar a página de administração Banco de dados e as ações de índices, shards e tarefas do ES. Combine-a com arkimeUser, que o viewer exige para deixar qualquer pessoa entrar.</dd>
          <dt>mcpUser</dt>
          <dd>Pode usar o endpoint MCP (Model Context Protocol), junto com a função de usuário do próprio aplicativo.</dd>
        </dl>

        <p>
          À medida que cada usuário é adicionado, você precisará atribuir e, às vezes, alterar as permissões padrão.
          Em uma função, cada permissão pode ser herdada, ativada ou desativada.
        </p>

        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>Habilitado</dt>
          <dd>Se este usuário/função pode de fato ser usado</dd>
          <dt>Interface Web</dt>
          <dd>Se este usuário pode usar a interface web, ou apenas chamadas de API</dd>
          <dt>Cabeçalho de Autenticação Web</dt>
          <dd>Se este usuário pode ser autenticado pela configuração de Cabeçalho de Autenticação Web, ou apenas por digest</dd>
          <dt>Desabilitar Pesquisa de Email do Arkime</dt>
          <dd>Se o usuário pode usar os critérios de busca email.*; ele ainda verá os campos de email ao abrir uma sessão, só não poderá pesquisar.</dd>
          <dt>Desabilitar Remoção de Dados do Arkime</dt>
          <dd>Se o usuário pode remover dados, como tags</dd>
          <dt>Desabilitar Caça do Arkime</dt>
          <dd>Se o usuário pode criar novas Caças do Arkime</dd>
          <dt>Ocultar Página de Estatísticas do Arkime</dt>
          <dd>Se o usuário pode ver as abas de Estatísticas do Arkime</dd>
          <dt>Ocultar Página de Arquivos do Arkime</dt>
          <dd>Se o usuário pode ver a página de Arquivos do Arkime</dd>
          <dt>Ocultar Detecções do Arkime</dt>
          <dd>Se o usuário pode ver a página de Detecções. As detecções não são filtradas pela expressão forçada</dd>
          <dt>Ocultar Featherprint</dt>
          <dd>Se o usuário pode ver a página do Featherprint. Os dispositivos e alertas do Featherprint não são filtrados pela expressão forçada</dd>
          <dt>Ocultar PCAP do Arkime</dt>
          <dd>Se o usuário vê a seção PCAP ao abrir uma sessão</dd>
          <dt>Desabilitar Download de PCAP do Arkime</dt>
          <dd>Se o usuário pode baixar arquivos PCAP</dd>
          <dt>Expressão Forçada</dt>
          <dd>Uma expressão de busca do Arkime que é adicionada silenciosamente a todas as consultas. Útil para limitar quais sessões podem ser acessadas (por exemplo, quais nós ou IPs).</dd>
          <dt>Limite de Tempo de Consulta</dt>
          <dd>Restringe a janela de tempo máxima de uma consulta</dd>
        </dl>
        <p>
          Um <code>usersAdmin</code> também pode ver o histórico de um usuário, baixar os usuários como CSV e (com <code>arkimeAdmin</code>)
          alterar as configurações de um usuário.
          Pesquise por <code>!role</code> para encontrar usuários sem uma função.
        </p>

        <h6 id="roles">
          <v-icon icon="mdi-account-key" />&nbsp;
          Funções
        </h6>
        <p>
          A página de Funções lista as funções definidas pelo usuário das quais você é um Atribuidor de Função
          e permite adicionar usuários a elas e removê-los delas.
        </p>

        <h6 id="banner">
          <v-icon icon="mdi-bullhorn" />&nbsp;
          Banner
        </h6>
        <p>
          Um <code>arkimeAdmin</code> pode mostrar um banner no topo do viewer: uma mensagem de informação, de aviso ou crítica,
          com um efeito opcional de marquee, piscar ou arco-íris, e um horário opcional em que ele deixa de ser mostrado.
          "Sincronizar com todos os aplicativos" ( <v-icon icon="mdi-sync" /> ) copia o banner para o Cont3xt, o Parliament e o WISE.
          Os usuários podem fechar o banner, e ele volta quando é alterado.
        </p>

        <h6 id="esadmin">
          <v-icon icon="mdi-database-cog" />&nbsp;
          Banco de dados
        </h6>
        <p>
          Um <code>dbAdmin</code> pode alterar aqui as configurações do cluster OpenSearch/Elasticsearch, como as marcas d'água de disco, a alocação de shards,
          os limites de recuperação e de rebalanceamento e o número de shards e réplicas dos novos índices de sessões,
          e pode tentar novamente os shards com falha, fazer flush, limpar o cache ou desinundar o cluster.
          Só é mostrada quando o cluster usa OpenSearch/Elasticsearch.
          <strong>Tenha cuidado</strong>: essas configurações alteram o cluster inteiro.
        </p>

        <h6 id="featherprintadmin">
          <v-icon icon="mdi-fingerprint" />&nbsp;
          Featherprint
        </h6>
        <p>
          Um <code>arkimeAdmin</code> pode ver aqui as configurações, os padrões e as sub-redes monitoradas do <a href="help#featherprint">Featherprint</a>,
          e clicar em "Varrer agora" para executar a varredura em segundo plano imediatamente, em vez de esperar pela próxima.
          A página é somente leitura: as configurações vêm das opções <code>featherprint*</code> e das seções
          <code>[featherprint-defaults]</code> e <code>[featherprint-subnet]</code> do arquivo de configuração,
          que listam as sub-redes a monitorar e quais alterações geram alertas.
          A varredura só é executada no viewer que executa as consultas periódicas (<code>cronQueries</code>).
          Seus alertas são detecções, e <code>detectionsTriageRoles</code> controla quem pode fazer a triagem deles.
        </p>

        <h6 id="viewconfig">
          <v-icon icon="mdi-cog-outline" />&nbsp;
          Ver configuração
        </h6>
        <p>
          Mostra a configuração com a qual o viewer está realmente sendo executado, incluindo as substituições <code>-o</code> da linha de comando e as configurações
          que vieram do ambiente, com os segredos ocultos.
          Filtre por chave ou valor e compare com outro nó para ver apenas as diferenças.
          Quem pode vê-la é definido por <code>viewConfigMode</code>: superAdmin (o padrão), appAdmin (arkimeAdmin) ou off.
          Se você usa autenticação de dois fatores, um código será solicitado.
        </p>
      </div>

      <hr>

      <!-- HOT KEYS -->
      <h3 id="hotkeys">
        <v-icon icon="mdi-keyboard-outline" />&nbsp;
        Teclas de Atalho
      </h3>
      <p>
        Mantenha <code>shift</code> pressionado e pressione uma tecla. As teclas de atalho não funcionam enquanto você está digitando em um campo.
        Enquanto <code>shift</code> está pressionado, os ícones da coruja, da busca e do tempo mostram as suas teclas.
      </p>
      <p>
        <code>'shift + Q'</code> - coloca o foco na barra de consulta (ou na caixa de filtro nas páginas Featherprint, Arquivos, Histórico e Estatísticas)
        <br>
        <code>'shift + T'</code> - abre o seletor de intervalo de tempo
        <br>
        <code>'shift + A'</code> - vai para a página Arkime
        <br>
        <code>'shift + S'</code> - vai para a página de Sessões
        <br>
        <code>'shift + V'</code> - vai para a página da Visualização SPI
        <br>
        <code>'shift + G'</code> - vai para a página do Gráfico SPI
        <br>
        <code>'shift + C'</code> - vai para o gráfico Conexões no Gráfico SPI
        <br>
        <code>'shift + U'</code> - vai para a página de Caça
        <br>
        <code>'shift + I'</code> - vai para a página de Estatísticas
        <br>
        <code>'shift + H'</code> - vai para esta página de Ajuda
        <br>
        <code>'shift + enter'</code> - executa a busca/atualiza
        <br>
        <code>'esc'</code> - tira o foco de qualquer campo, fecha os popups e fecha a caixa de diálogo de ajuda dos atalhos de teclado
        <br>
        <code>'?'</code> - mostra a caixa de diálogo de ajuda dos atalhos de teclado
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
  name: 'HelpPtBR',
  mixins: [helpPage],
  data () {
    return {
      // the side nav's text: one for every id in HelpNav.vue
      navTitles: {
        about: 'Sobre',
        links: 'Links',
        credits: 'Créditos',
        navigation: 'Navegação',
        search: 'Barra de Busca',
        searchControls: 'Controles',
        basic: 'Consulta Básica',
        timebounding: 'Intervalo de Tempo',
        stringSearch: 'String',
        ipSearch: 'IP',
        numericSearch: 'Numérica',
        dateSearch: 'Data',
        fieldExistsSearch: 'Existência de Campo',
        shortcutSearch: 'Atalhos',
        examples: 'Exemplos',
        arkime: 'Arkime',
        dashboards: 'Painéis',
        widgets: 'Widgets',
        dashboardVariables: 'Controles de Filtro',
        sessions: 'Sessões',
        views: 'Visualizações',
        actions: 'Ações',
        visualizations: 'Visualizações de dados',
        sessionsTable: 'Tabela de Sessões',
        sessionDetail: 'Detalhes da Sessão',
        valueMenu: 'Menus de Valor',
        spiview: 'Visualização SPI',
        spigraph: 'Gráfico SPI',
        spigraphTypes: 'Tipos de Gráfico',
        spigraphSettings: 'Configurações do Gráfico',
        savedGraphs: 'Gráficos Salvos',
        connections: 'Gráficos de Conexões',
        hunt: 'Caça',
        detections: 'Detecções',
        featherprint: 'Featherprint',
        files: 'Arquivos',
        stats: 'Estatísticas',
        history: 'Histórico',
        upload: 'Enviar',
        settings: 'Configurações',
        admin: 'Administração',
        users: 'Usuários',
        roles: 'Funções',
        banner: 'Banner',
        esadmin: 'Banco de dados',
        featherprintadmin: 'Featherprint',
        viewconfig: 'Ver configuração',
        hotkeys: 'Teclas de Atalho',
        fields: 'Campos'
      },
      // the field list's text (HelpFields.vue)
      fieldsText: {
        name: 'Nome',
        field: 'Campo',
        dbField: 'Campo do banco de dados',
        operators: 'Operadores',
        dataType: 'Tipo de dado',
        what: 'O que é?',
        hideDbFields: 'Ocultar campos do banco de dados',
        displayDbFields: 'Exibir campos do banco de dados',
        noResults: 'Nenhum resultado corresponde à sua pesquisa',
        // a field's data type
        types: {
          ip: 'ip',
          lotermfield: 'string em minúsculas',
          termfield: 'string com maiúsculas e minúsculas',
          uptermfield: 'string em maiúsculas',
          integer: 'inteiro',
          seconds: 'data e hora'
        }
      },
      // the oldest tshark Arkime takes in each series, as tsharkMinText lists
      // them: keep {version} and {series}
      tsharkText: {
        min: '{version} ou posterior na série {series}',
        minNewest: '{version} ou posterior na série {series} e nas mais recentes'
      }
    };
  }
};
</script>
