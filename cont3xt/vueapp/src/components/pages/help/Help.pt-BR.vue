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
          Links
        </h3>
        <p>
          <a
            class="no-decoration"
            href="https://arkime.com"><v-icon
              icon="mdi-home"
              class="mr-1" />Página inicial do Arkime</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/faq"><v-icon
              icon="mdi-frequently-asked-questions"
              class="mr-1" />Perguntas frequentes</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/learn"><v-icon
              icon="mdi-book-open-variant"
              class="mr-1" />Documentação</a> |
          <a
            class="no-decoration"
            href="https://github.com/arkime/arkime"><v-icon
              icon="mdi-github"
              class="mr-1" />GitHub</a> |
          <a
            class="no-decoration"
            href="https://slackinvite.arkime.com/"><v-icon
              icon="mdi-slack"
              class="mr-1" />Junte-se a nós no Slack</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/sponsor"><v-icon
              icon="mdi-heart-outline"
              class="mr-1" />Patrocine o Arkime</a>
        </p>

        <hr class="w-100 my-4">

        <h3 id="search">
          <v-icon
            icon="mdi-magnify"
            class="me-2" />
          Busca
        </h3>
        <p>
          A barra de busca do Cont3xt permite buscar indicadores nas
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">integrações</a>
          que você configurou e destacar padrões específicos nos resultados.
        </p>

        <h4 id="searchModes">
          Modos de busca
        </h4>
        <p>
          Clique no botão de ícone na barra de busca para alternar entre dois modos:
        </p>
        <ul class="mb-4">
          <li>
            <v-icon icon="mdi-magnify" /> <strong>Modo consulta</strong> - Busca indicadores nas integrações que você configurou
          </li>
          <li>
            <v-icon icon="mdi-marker" /> <strong>Modo destaque</strong> - Define padrões a destacar nos resultados das integrações
          </li>
        </ul>

        <h4 id="queryMode">
          Modo consulta
        </h4>
        <p>
          Digite um indicador (endereço IP, domínio, hash etc.) e pressione Enter ou clique no botão de busca para consultar as
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">integrações</a> que você configurou.
          Os resultados são exibidos nos cartões das integrações e no painel de visão geral.
        </p>

        <h4 id="highlightMode">
          Modo destaque
        </h4>
        <p>
          O modo destaque permite marcar visualmente palavras-chave ou padrões específicos nos resultados da busca.
          Os destaques aparecem com <strong style="background-color: #ff1493; color: white; padding: 2px 4px;">fundo rosa</strong>
          e são atualizados automaticamente enquanto você digita.
        </p>

        <h5>Tipos de padrão</h5>
        <p><strong>Palavras-chave simples:</strong></p>
        <ul class="mb-4">
          <li>Digite palavras-chave separadas por vírgulas: <code>malware,trojan,suspicious</code></li>
          <li>As correspondências não diferenciam maiúsculas de minúsculas</li>
          <li>Os caracteres especiais de regex são escapados automaticamente</li>
        </ul>

        <p><strong>Padrões regex:</strong></p>
        <ul class="mb-4">
          <li>Use o formato <code>/pattern/flags</code>: <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li>Sintaxe alternativa: <code>regex:/pattern/flags</code></li>
          <li>
            Flags comuns:
            <ul>
              <li><code>g</code> - global (encontra todas as correspondências)</li>
              <li><code>i</code> - não diferencia maiúsculas de minúsculas</li>
              <li><code>m</code> - multilinha</li>
              <li><code>s</code> - dotAll (. corresponde a quebras de linha)</li>
            </ul>
          </li>
          <li><strong>Nota:</strong> vírgulas não podem ser usadas dentro de padrões regex, pois são usadas para separar vários padrões</li>
        </ul>

        <h5>Exemplos</h5>
        <ul class="mb-4">
          <li><strong>Destacar endereços IP:</strong> <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li><strong>Destacar erros:</strong> <code>/ERROR|WARN/i</code></li>
          <li><strong>Destacar endereços de e-mail:</strong> <code>/[\w._%+-]+@[\w.-]+\.[A-Za-z]{2,}/gi</code></li>
          <li><strong>Destacar IDs de CVE:</strong> <code>/CVE-\d{4}-\d+/gi</code></li>
          <li><strong>Misturar palavras-chave e regex:</strong> <code>suspicious,/port \d+/gi</code></li>
        </ul>

        <h5>Cores de destaque</h5>
        <ul class="mb-4">
          <li>
            <strong style="background-color: #ff1493; color: white; padding: 2px 4px;">Rosa (#ff1493)</strong>
            - Destaques do parâmetro da URL (vindos da barra de busca ou da URL)
          </li>
          <li>
            <strong style="background-color: #ffff00; color: black; padding: 2px 4px;">Amarelo (#ffff00)</strong>
            - Destaques da busca em tabela (ao buscar dentro de uma tabela específica)
          </li>
        </ul>

        <p>
          <strong>Nota:</strong> os padrões de destaque ficam armazenados no parâmetro <code>?highlight=</code> da URL,
          o que permite compartilhá-los por meio de links.
        </p>

        <h4 id="searchOptions">
          Opções de busca
        </h4>
        <p>
          O menu de ações no fim da barra de busca tem opções para a busca atual:
        </p>
        <ul class="mb-4">
          <li><strong>Ignorar cache</strong> - Ignora os resultados em cache e consulta as integrações novamente</li>
          <li><strong>Ignorar filhos</strong> - Consulta apenas os indicadores que você digitou, e não os indicadores encontrados nos resultados deles</li>
          <li><strong>Baixar relatório</strong> - Baixa um relatório dos resultados atuais</li>
          <li><strong>Copiar link de compartilhamento</strong> - Copia um link para esta busca para a área de transferência</li>
        </ul>

        <h4 id="views">
          Visões
        </h4>
        <p>
          Uma visão é uma seleção salva de integrações.
          Selecione as integrações que você quer consultar no painel de integrações à esquerda e salve-as como uma visão.
          Ao escolher uma visão, essas integrações são selecionadas novamente.
          As visões podem ser compartilhadas com outros usuários e funções e são gerenciadas na
          <a
            class="no-decoration"
            href="settings#views">página de configurações</a>.
        </p>

        <h4 id="tags">
          Tags
        </h4>
        <p>
          As tags digitadas ao lado da barra de busca são salvas com cada busca no
          <a
            class="no-decoration"
            href="history">histórico</a>,
          onde podem ser pesquisadas.
        </p>

        <h4 id="shortcuts">
          Atalhos de teclado
        </h4>
        <p>
          Pressione <code>?</code> em qualquer página para ver a lista de atalhos de teclado.
        </p>

        <hr class="w-100 my-4">

        <h3 id="dateInputs">
          <v-icon
            icon="mdi-calendar"
            class="me-2" />
          Datas
        </h3>
        <p>
          Os campos de data exibidos abaixo da barra de busca são usados para preencher
          os valores dos marcadores de posição nos
          <a
            @click="openView('linkgroups')"
            class="no-decoration cursor-pointer">links</a>.
        </p>
        <p>
          Datas relativas e o ajuste opcional (snap) são aceitos usando a
          sintaxe do Splunk:
        </p>
        <ul class="mb-4">
          <li>
            Comece a string com um sinal de mais (+) ou de menos (-) para indicar o deslocamento em relação
            à hora atual.
          </li>
          <li>
            Defina a quantidade de tempo com um número e uma unidade.
            As unidades de tempo aceitas são:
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
                <strong>dia:</strong> d, day, days
              </li>
              <li>
                <strong>semana:</strong> w, week, weeks
              </li>
              <li>
                <strong>mês:</strong> M, mon, mons, month, months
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

        <hr class="w-100 my-4">

        <h3 id="history">
          <v-icon
            icon="mdi-history"
            class="me-2" />
          Histórico
        </h3>
        <p>
          A página de histórico lista as buscas que foram feitas, com a hora, o indicador, o iType,
          as tags, a visão, o número de resultados e quanto tempo cada uma levou.
          Você pode repetir uma busca ou excluí-la do histórico.
          Os administradores podem ver o histórico de todos os usuários.
        </p>

        <hr class="w-100 my-4">

        <h3 id="stats">
          <v-icon
            icon="mdi-chart-bar"
            class="me-2" />
          Estatísticas
        </h3>
        <p>
          A página de estatísticas mostra quantas consultas cada integração e cada iType atendeu,
          quantas foram respondidas pelo cache ou diretamente pela integração,
          quantas falharam e os tempos médios de resposta recentes.
        </p>
      </div> <!-- /general -->

      <!-- integrations -->
      <div v-if="visibleTab === 'integrations'">
        <h3>
          <v-icon
            icon="mdi-key"
            class="me-2" />
          Integrações
        </h3>
        <p>
          Você deve usar a seção de integrações da
          <a
            class="no-decoration"
            href="settings#integrations">página de configurações</a>
          para configurar as suas integrações.
          A maioria das integrações exige chaves de API (e algumas exigem mais dados) para poder ser usada.
          As integrações são configuradas por usuário, e não por aplicação Cont3xt.
          Portanto, <strong>cada usuário precisa atualizar as suas configurações de integração para que a aplicação funcione como esperado.</strong>
          Como alternativa, é possível definir as chaves globalmente no arquivo de configuração (<code>cont3xt.ini</code>).
          Nesse caso, a integração é mostrada como uma conta compartilhada (<v-icon icon="mdi-earth" />).
          Esse método não é recomendado, pois algumas integrações têm um número máximo de requisições de API,
          que pode se esgotar rapidamente se você tiver muitos usuários.
        </p>
        <p>
          Cada integração mostra o seu status:
        </p>
        <ul class="mb-4">
          <li><v-icon icon="mdi-key-alert-outline" /> <strong>Falta chave</strong> - Exige credenciais que ainda não foram configuradas</li>
          <li><v-icon icon="mdi-check-circle" /> <strong>Configurada</strong> - Configurada com as suas credenciais</li>
          <li><v-icon icon="mdi-earth" /> <strong>Conta compartilhada</strong> - Configurada globalmente pelo administrador. Preencha as configurações para usar a sua própria conta</li>
          <li><v-icon icon="mdi-key-alert" /> <strong>Chave incompleta</strong> - Algumas das configurações de credenciais estão preenchidas, mas não todas</li>
          <li><v-icon icon="mdi-key-outline" /> <strong>Chave opcional</strong> - Funciona sem credenciais, mas uma chave pode permitir limites maiores ou mais dados</li>
          <li><v-icon icon="mdi-check" /> <strong>Não precisa de chave</strong> - Pronta para usar</li>
          <li><v-icon icon="mdi-cancel" /> <strong>Desativada</strong> - Você desativou esta integração</li>
          <li><v-icon icon="mdi-lock" /> <strong>Bloqueada</strong> - Bloqueada pelo administrador (veja abaixo)</li>
        </ul>
        <p>
          Expanda uma integração para preencher as configurações dela.
          Marque a caixa de seleção "disabled" para desativar uma integração.
          As integrações desativadas não aparecem no painel de integrações da página principal do Cont3xt,
          e nenhuma requisição de API jamais será feita para elas.
        </p>
        <p>
          O botão Edição bruta permite editar todas as suas configurações de integração de uma só vez, no formato INI.
        </p>
        <p>
          O botão de página inicial (<v-icon icon="mdi-home" />) leva à página inicial
          da integração (quando houver). Isso ajuda a oferecer documentação e contexto
          para usuários que talvez não conheçam a integração.
        </p>
        <p>
          Use a barra de busca para procurar integrações pelo nome.
        </p>
        <p>
          Um administrador pode bloquear (<v-icon icon="mdi-lock" />) integrações no arquivo de configuração.
          Na seção da integração, defina <code>locked = true</code> para bloqueá-la.
          As integrações bloqueadas usam as configurações definidas globalmente (veja <v-icon icon="mdi-earth" /> acima).
          Os usuários não podem atualizar integrações bloqueadas.
          Quaisquer configurações feitas anteriormente para integrações bloqueadas são ignoradas em favor da configuração global.
        </p>
      </div> <!-- /integrations -->

      <!-- overviews -->
      <div v-if="visibleTab === 'overviews'">
        <!-- this page should be updated if the card format section of descriptions.txt is changed -->
        <h3>
          <v-icon
            class="me-2"
            icon="mdi-file" />
          Visões gerais
        </h3>

        <p>As visões gerais permitem ver todos os seus campos favoritos em um só lugar!</p>

        <p>
          Você pode usar um dos padrões fornecidos pelo sistema ou <a
            class="no-decoration"
            href="settings#overviews">criar a sua própria</a>!
        </p>

        <p>A visão geral padrão selecionada para um <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />itype</span> é a primeira coisa exibida no painel de cartões quando uma busca é executada.</p>

        <p>
          Altere os padrões de cada <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />itype</span> clicando nos ícones <v-icon
            icon="mdi-star"
            class="text-warning" /> na página de <a
              class="no-decoration"
              href="settings#overviews">configurações de visões gerais</a> ou no
          <v-btn
            size="small"
            color="secondary"
            flat
            disabled>
            <v-icon
              icon="mdi-file"
              class="me-1" /> Seletor de visões gerais <v-icon
                icon="mdi-menu-down"
                class="ms-1" />
          </v-btn> durante uma busca.
        </p>

        <p>Os campos de uma visão geral aparecem sempre que a integração e os dados necessários para exibi-los estão disponíveis.</p>
        <hr class="w-100">
        <h5>Configurando campos existentes</h5>
        <p>Basta informar a integração de onde vem o campo e o rótulo do campo.</p>

        <h5>Configurando campos personalizados</h5>
        <p>Defina o nome da integração e o campo como <code>Custom</code> para criar um campo personalizado. Isso abre uma caixa de edição de JSON para a configuração personalizada... use o formato a seguir:</p>

        <h6>Formato JSON de campo personalizado</h6>
        <ul>
          <li><strong>"label"</strong>: o rótulo do campo a ser mostrado ao usuário</li>
          <li><strong>"field"</strong>: o caminho (pode conter pontos) até os dados do campo; se não for definido, o campo é o mesmo que <code>"label"</code>. Para o tipo <span class="text-success">"table"</span>, este é o caminho até o array de objetos.</li>
          <li><strong class="text-secondary">"path"</strong>: alternativa a field, é o caminho do campo já separado em um array de strings (por exemplo, <code>"field": "foo.bar"</code> equivale a <code>"path": ["foo", "bar"]</code>)</li>
          <li>
            <strong>"type"</strong>: especifica o tipo de exibição; o padrão é <span class="text-success">"string"</span>
            <ul>
              <li><span class="text-success">"string"</span>: exibe como uma string comum</li>
              <li><span class="text-success">"url"</span>: uma URL que deve se tornar clicável</li>
              <li><span class="text-success">"externalLink"</span>: um botão que leva a um link externo</li>
              <li><span class="text-success">"table"</span>: a propriedade <code>"field"</code> aponta para um array de objetos; exige uma propriedade <code>"fields"</code></li>
              <li><span class="text-success">"array"</span>: a propriedade <code>"field"</code> aponta para um array; exibe 1 item por linha, a menos que <code>"join"</code> seja true</li>
              <li><span class="text-success">"json"</span>: exibe o json bruto</li>
              <li><span class="text-success">"date"</span>: um valor de data</li>
              <li><span class="text-success">"ms"</span>: um valor de tempo em ms</li>
              <li><span class="text-success">"seconds"</span>: um valor de tempo em segundos</li>
              <li><span class="text-success">"dnsRecords"</span>: exibição de registros dns que não são A/AAAA (para uso com a integração DNS; veja os <i>Exemplos</i> abaixo)</li>
            </ul>
          </li>
          <li>
            <strong>"fields"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: a lista de campos para os quais criar colunas, no mesmo formato que este
          </li>
          <li><strong>"defang"</strong>: quando true, aplica defang à string, trocando "http" por "hXXp" e "." por "[.]"</li>
          <li>
            <strong>"pivot"</strong> <c3-badge variant="primary">
              elemento de: table
            </c3-badge>: quando true, este campo é adicionado ao menu de ações da entrada da tabela, e com ele você pode substituir a consulta
          </li>
          <li>
            <strong>"join"</strong> <c3-badge variant="success">
              type: array
            </c3-badge>: exibe em uma única linha, usando este valor como separador (por exemplo, <code>", "</code>)
          </li>
          <li>
            <strong>"fieldRoot"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: o caminho (pode conter pontos) de cada objeto do array até o campo desejado. Na prática, mapeia o array raiz de objetos para um array de valores/subobjetos.
          </li>
          <li>
            <strong class="text-secondary">"fieldRootPath"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: alternativa a fieldRoot, é o caminho de fieldRoot já separado em um array de strings (por exemplo, <code>"fieldRoot": "foo.bar"</code> equivale a <code>"fieldRootPath": ["foo", "bar"]</code>)
          </li>
          <li>
            <strong>"filterEmpty"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: quando true, remove linhas/elementos vazios (valores nulos e strings/arrays vazios); o padrão é true
          </li>
          <li>
            <strong>"defaultSortField"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: ordena as linhas por este campo
          </li>
          <li>
            <strong>"defaultSortDirection"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: junto com <code>"defaultSortField"</code>, ordena as linhas nesta direção (<code>"asc"</code> ou <code>"desc"</code>)
          </li>
          <li>
            <strong>"altText"</strong> <c3-badge variant="success">
              type: externalLink
            </c3-badge>: texto opcional a ser exibido na dica de ferramenta no lugar da URL
          </li>
          <li>
            <strong>"noSearch"</strong> <c3-badge variant="primary">
              elemento de: table
            </c3-badge>: booleano que desativa a busca em uma coluna; o padrão é false (mas é true para os tipos <span class="text-success">"externalLink"</span>)
          </li>
          <li><strong>"postProcess"</strong>: array de <span class="text-info cursor-help"><html-tooltip :html="postProcessorTip" />postProcessors</span> para modificar o valor dos dados</li>
        </ul>
        <h6>Forma abreviada do JSON de campo personalizado</h6>
        <p>Em vez de um objeto, você pode informar uma única string, que será usada tanto como <code>"label"</code> quanto como <code>"field"</code>.</p>

        <p class="ma-0">
          então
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
        <h6>Exemplos</h6>

        <p>Aqui estão algumas configurações de campo para servir de inspiração!</p>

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
          Grupos de links
        </h3>
        <p>
          Crie links para pivotar para outras ferramentas!
          Os grupos de links podem ser configurados na página de configurações e são
          exibidos à direita dos resultados do Cont3xt.
        </p>
        <p class="mb-0">
          Use nos seus links marcadores de posição, que serão preenchidos com
          os dados dos resultados do Cont3xt. Atualizar os
          <a
            @click="openView('general')"
            class="no-decoration cursor-pointer">campos de data</a>
          atualiza os valores dos marcadores de data nos links.
        </p>
        <dl class="dl-horizontal">
          <dt>${indicator}</dt>
          <dd>A sua consulta de busca (o defang será revertido)</dd>
          <dt>${type}</dt>
          <dd>O tipo da busca (ip, url etc.)</dd>
          <dt>${numDays}</dt>
          <dd>O número de dias entre os campos "Início" e "Fim"</dd>
          <dt>${numHours}</dt>
          <dd>O número de horas entre os campos "Início" e "Fim"</dd>
          <dt>${endTS}</dt>
          <dd>O timestamp da data final definida no campo "Fim" (YYYY-MM-DDTHH:mm:ssZ)</dd>
          <dt>${startTS}</dt>
          <dd>O timestamp da data inicial definida no campo "Início" (YYYY-MM-DDTHH:mm:ssZ)</dd>
          <dt>${endDate}</dt>
          <dd>A data final definida no campo "Fim" (YYYY-MM-DD)</dd>
          <dt>${startDate}</dt>
          <dd>A data inicial definida no campo "Início" (YYYY-MM-DD)</dd>
          <dt>${endEpoch}</dt>
          <dd>O timestamp desde a época (epoch), em segundos, da data final definida no campo "Fim"</dd>
          <dt>${startEpoch}</dt>
          <dd>O timestamp desde a época (epoch), em segundos, da data inicial definida no campo "Início"</dd>
          <dt>${endSplunk}</dt>
          <dd>O timestamp da data final definida no campo "Fim" (MM/DD/YYYY:HH:mm:ss)</dd>
          <dt>${startSplunk}</dt>
          <dd>O timestamp da data inicial definida no campo "Início" (MM/DD/YYYY:HH:mm:ss)</dd>
          <dt>${start|end, ...}</dt>
          <dd>
            Você pode formatar datas nos links. Use <code>start</code> ou <code>end</code> para formatar a data. <strong>(veja as Regras de JSON abaixo)</strong>
            <p class="m-0">
              <strong class="text-info">format</strong>
              O formato de data que você quer usar, no fuso horário do seu navegador. O padrão é "YYYY-MM-DD"
            </p>
            <p class="m-0">
              <strong class="text-info">timeSnap</strong>
              Ajuste de tempo opcional para deslocar a data/hora de forma relativa. O padrão é vazio. (por exemplo, "+1d" para 1 dia depois, "-1w" para 1 semana antes etc.)
            </p>
            <p class="m-0">
              <strong>Exemplos (navegador em UTC):</strong>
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
              Você pode criar arrays de valores nos links. Os arrays são especiais e oferecem muitas opções de personalização.
              <ul class="ma-0">
                <li>Não inclua espaços no JSON de opções do array</li>
                <li>Escape as aspas duplas com uma barra invertida <code>\"</code></li>
                <li>Escape as barras invertidas com uma barra invertida <code>\\</code></li>
                <li>As chaves do JSON devem estar entre aspas duplas</li>
                <li>Os valores do JSON devem estar entre aspas duplas</li>
                <li>Os valores do JSON devem ser strings</li>
                <li>Os valores do JSON devem ser separados por vírgulas</li>
                <li>Deve haver uma vírgula (<code>,</code>) separando a palavra-chave <code>array</code> do JSON de opções do array</li>
                <li>Se o JSON de opções do array não puder ser interpretado, o marcador é removido do link. Abra o console de desenvolvimento do navegador para ver exatamente onde o JSON não pôde ser interpretado.</li>
              </ul>
            </div>
            <p class="ma-0">
              <strong class="text-info">iType<sup>*</sup></strong>
              Quais valores de iType incluir no array. OBRIGATÓRIO (ip, domain, url, email, hash, phone, text)
            </p>
            <p class="ma-0">
              <strong class="text-info">include</strong>
              "all" ou "top". "all" = todos os valores do iType especificado. "top" = os valores de nível superior do iType especificado. O padrão é "all"
            </p>
            <p class="ma-0">
              <strong class="text-info">sep</strong>
              Separador entre os valores. O padrão é a vírgula (",")
            </p>
            <p class="ma-0">
              <strong class="text-info">quote</strong>
              Caractere de aspas para envolver os valores. O padrão é nenhum ("")
            </p>
            <p class="ma-0">
              <strong>Exemplos:</strong>
              <br>
              <code>${array,{"iType":"ip"}}</code> = 10.0.0.1,10.0.0.2,10.0.0.3
              <br>
              <code>${array,{"iType":"ip","include":"top","sep":" OR ","quote":"\""}}</code> = "10.0.0.1" OR "10.0.0.2"
              <br>
              <code>${array,{"iType":"domain","include":"all","sep":"|","quote":"'"}}</code> = 'example.com'|'test.org'|'arkime.com'
            </p>
          </dd>
        </dl>

        <h5>Regras de JSON</h5>
        <p class="mb-0">
          O JSON é usado para formatar as opções de data e de array nos links.
          O JSON deve ser válido e seguir estas regras:
        </p>
        <ul>
          <li>Não inclua espaços no JSON de opções do array</li>
          <li>Escape as aspas duplas com uma barra invertida <code>\"</code></li>
          <li>Escape as barras invertidas com uma barra invertida <code>\\</code></li>
          <li>As chaves do JSON devem estar entre aspas duplas</li>
          <li>Os valores do JSON devem estar entre aspas duplas</li>
          <li>Os valores do JSON devem ser strings</li>
          <li>Os valores do JSON devem ser separados por vírgulas</li>
          <li>Deve haver uma vírgula (<code>,</code>) separando a palavra-chave <code>array</code> do JSON de opções do array</li>
          <li>Se o JSON de opções do array não puder ser interpretado, o marcador é removido do link. Abra o console de desenvolvimento do navegador para ver exatamente onde o JSON não pôde ser interpretado.</li>
        </ul>

        <h5>Exemplos</h5>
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
  name: 'Cont3xtHelpPtBR',
  mixins: [helpPage],
  data () {
    return {
      tabTitles: {
        general: 'Geral',
        integrations: 'Integrações',
        overviews: 'Visões gerais',
        linkgroups: 'Grupos de links'
      },
      itypeTip: 'Tipo de indicador (<code>domain</code>, <code>ip</code>, <code>url</code>, <code>email</code>, <code>phone</code>, <code>hash</code> ou <code>text</code>)',
      postProcessorTip: 'Consulte <code>cont3xt/descriptions.txt</code> no <a class="no-decoration" href="https://github.com/arkime/arkime">GitHub do Arkime</a> para mais informações',
      // one for each of the examples in helpPage.js, in the same order
      exampleDescriptions: [
        'Registros DNS',
        'Array de tags do Shodan',
        'Link para o relatório do URL Scan',
        'Tabela de serviços do Censys'
      ]
    };
  }
};
</script>
