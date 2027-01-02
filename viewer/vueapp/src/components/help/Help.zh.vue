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
        关于
      </h3>
      <p class="lead">
        <strong>
          Arkime 是一个大规模、开源的全流量数据包捕获、
          索引和数据库系统。
        </strong>
      </p>
      <p class="lead">
        Arkime 以标准 PCAP 格式存储网络流量并为其建立索引，
        同时提供快速的索引访问，从而增强您现有的安全基础设施。
        Arkime 拥有直观的 UI/UX，
        可缩短分析可疑事件所需的时间。
        Arkime 并非要取代入侵检测系统 (IDS)，而是与它们配合，更完整地呈现网络流量的全貌。
      </p>

      <hr>

      <!-- LINKS -->
      <h3 id="links">
        <v-icon icon="mdi-link" />&nbsp;
        链接
      </h3>
      <v-row>
        <v-col
          cols="12"
          sm="12">
          <a href="https://arkime.com"><v-icon
            icon="mdi-home"
            class="mr-1" />Arkime 主页</a> |
          <a href="https://arkime.com/faq"><v-icon
            icon="mdi-frequently-asked-questions"
            class="mr-1" />常见问题</a> |
          <a href="https://arkime.com/learn"><v-icon
            icon="mdi-book-open-variant"
            class="mr-1" />文档</a> |
          <a href="https://github.com/arkime/arkime"><v-icon
            icon="mdi-github"
            class="mr-1" />GitHub</a> |
          <a href="https://slackinvite.arkime.com/"><v-icon
            icon="mdi-slack"
            class="mr-1" />加入我们的 Slack</a> |
          <a href="https://arkime.com/sponsor"><v-icon
            icon="mdi-heart-outline"
            class="mr-1" />赞助 Arkime</a>
        </v-col>
      </v-row>

      <hr>

      <!-- CREDITS -->
      <h3 id="credits">
        <v-icon icon="mdi-license" />&nbsp;
        致谢
      </h3>
      <p>
        Arkime 依据
        <a href="https://github.com/arkime/arkime/blob/main/LICENSE">Apache License 2.0</a>
        授权，并构建在许多其他开源项目之上。
        这些项目的许可证列在此版本
        （<a :href="releaseUrl">{{ releaseTag }}</a>）的
        <a :href="`${releaseDownloadUrl}/NOTICE.txt`">第三方声明</a>
        和
        <a :href="`${releaseDownloadUrl}/arkime-sbom.cdx.json`">软件物料清单</a>中。
      </p>
      <p>
        会话的 Shark 选项卡运行来自 <a href="https://www.wireshark.org">Wireshark</a> 的 tshark，
        它是一个依据 GPL-2.0-or-later 授权的独立程序。
        Arkime 不链接 tshark。
        Arkime 软件包 (rpm, deb, apk, pkg, ...) 不包含它；它来自操作系统或可选的
        tshark-arkime 软件包，该软件包由 Arkime 项目使用未经修改的 Wireshark 源代码构建。
        Arkime 的 Docker 镜像包含 tshark-arkime。
        Wireshark 是 Wireshark Foundation 的注册商标，Arkime 与其没有隶属关系。
      </p>
      <p v-if="tshark.admin && tshark.path">
        <v-icon
          icon="mdi-check-circle"
          color="success" />
        此查看器运行的是位于 <code>{{ tshark.path }}</code> 的 tshark {{ tshark.version }}。
        Arkime 接受 tshark {{ tsharkMinText }}，更旧的版本因缺少安全修复而被跳过。
      </p>
      <v-alert
        v-else-if="tshark.admin"
        type="warning"
        variant="tonal"
        density="compact"
        class="mb-4">
        <strong>未找到可用的 tshark，因此 Shark 选项卡已隐藏。</strong>
        请安装 tshark {{ tsharkMinText }}，例如 tshark-arkime 软件包，它会将 tshark 安装到
        <code>/opt/arkime/bin/tshark</code>。
        如果它位于其他位置，请在查看器的配置中将
        <a href="https://arkime.com/settings#tsharkPath"><code>tsharkPath</code></a>
        设置为它所在的位置，然后重新启动查看器。
        <div v-if="tshark.searched?.length">
          已查找的位置：<code>{{ tshark.searched.join(', ') }}</code>
        </div>
        <div
          v-for="reason in tshark.skipped"
          :key="reason">
          已跳过 {{ reason }}
        </div>
      </v-alert>
      <p>
        “数据包”选项卡可以在 <a href="https://github.com/gchq/CyberChef">CyberChef</a> 中打开数据包，
        CyberChef 随 Arkime 一同提供，依据 Apache License 2.0 授权。
      </p>
      <p>
        Suricata、Zeek、OpenSearch、Elasticsearch、ClickHouse、PostgreSQL 和 SQLite 等其他产品名称
        可能是其各自所有者的商标，使用这些名称并不表示存在隶属关系或获得认可。
      </p>

      <hr>

      <!-- NAVIGATION -->
      <h3 id="navigation">
        <v-icon icon="mdi-compass-outline" />&nbsp;
        导航
      </h3>
      <p>
        每个页面顶部的导航栏都链接到 Arkime、会话、SPI 视图、SPI 图、
        数据包搜索、检测和 Featherprint 页面。
        其他页面位于这些链接之后最后一项的“系统”菜单，以及导航栏右侧的用户菜单中。
        有些项目只有在您有权访问时才会显示：
        “数据包搜索”需要数据包搜索权限，“检测”、“Featherprint”、“文件”和“统计”可以按用户隐藏，
        而“上传”只有在管理员配置了上传命令且您拥有上传角色时才会显示。
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-help-circle" /> 帮助</dt>
        <dd>猫头鹰徽标和帮助按钮会打开此帮助页面，并定位到与您当前所在页面对应的章节。</dd>
        <dt>系统</dt>
        <dd>
          “系统”菜单包含文件、统计和上传页面，
          并在“管理”下包含用户、角色、横幅、数据库、Featherprint 和查看配置页面。
          只有当您至少可以使用其中一个页面时，它才会显示。
          请参阅<a
            href="help#admin"
            class="no-decoration">“管理”章节</a>。
        </dd>
        <dt>版本</dt>
        <dd>将鼠标悬停在其上可查看构建信息，并检查是否有更新的 Arkime 版本可用。</dd>
        <dt><v-icon icon="mdi-account-circle" /> 用户菜单</dt>
        <dd>包含设置和历史记录页面以及语言选择器，语言选择器用于更改用户界面的语言。所选语言保存在此浏览器中。</dd>
        <dt><v-icon icon="mdi-information" /> 应用信息</dt>
        <dd>其颜色反映数据库的健康状况。将鼠标悬停在其上可查看您的用户以及数据库的版本和状态。</dd>
        <dt><v-icon icon="mdi-chevron-up-circle" /> 工具栏</dt>
        <dd>隐藏（或显示）当前页面上的搜索栏、工具栏、图表和地图，为您腾出更多空间。</dd>
        <dt>页脚</dt>
        <dd>显示上一次搜索或刷新中最慢的查询所用的时间。点击它可查看每个查询的用时。</dd>
        <dt><v-icon icon="mdi-lightbulb-on-outline" /> 帮助提示</dt>
        <dd>
          左下角的一张卡片，其中有关于您当前所在页面的提示以及指向此页面的链接。
          使用箭头可在各条提示之间切换。
          <v-icon icon="mdi-close" /> 会将它们收起，直到下次加载页面，
          “关闭”表示不再显示该条消息，“全部忽略”表示不再显示任何此类消息。
        </dd>
      </dl>

      <hr>

      <!-- SEARCH BAR -->
      <h3 id="search">
        <v-icon icon="mdi-magnify" />&nbsp;
        搜索栏
      </h3>
      <div>
        <p>
          Arkime、会话、SPI 视图、SPI 图和数据包搜索页面共用页面顶部的搜索栏。
          Arkime 使用一种简单的查询语言来构建搜索，详见下文。
          其他页面有各自的筛选框。
        </p>
        <h6 id="searchControls">
          <v-icon icon="mdi-magnify" />&nbsp;
          搜索栏控件
        </h6>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-magnify" /> 搜索表达式</dt>
          <dd>
            输入您的查询，然后按 Enter 或点击“搜索”。
            在您输入时，会出现以下内容的建议：字段名称（您最近使用过的字段排在最前面，并标有 <v-icon icon="mdi-history" />）、
            运算符、数据库中的值（输入两个字符之后）、<code>EXISTS!</code>、国家代码、视图名称和 <code>$shortcuts</code>。
            上、下方向键可在建议之间移动，Tab 或 Enter 选择其中一项，Esc 关闭列表。
          </dd>
          <dt><v-icon icon="mdi-arrow-expand" /> 展开</dt>
          <dd>打开一个大的文本区域，用于编辑较长的搜索表达式。</dd>
          <dt><v-icon icon="mdi-content-save" /> 保存</dt>
          <dd>将搜索表达式保存为新的<a href="help#views">视图</a>。</dd>
          <dt><v-icon icon="mdi-close" /> 清除</dt>
          <dd>清除搜索表达式。</dd>
          <dt><v-icon icon="mdi-clock-outline" /> 时间范围</dt>
          <dd>打开时间控件。请参阅<a href="help#timebounding">时间范围</a>。</dd>
          <dt><v-icon icon="mdi-database" /> 集群</dt>
          <dd>仅在多查看器中显示。选择要搜索的集群。“数据包搜索”页面一次只能搜索一个集群。</dd>
          <dt><v-icon icon="mdi-eye" /> 视图</dt>
          <dd>应用、创建和编辑视图。请参阅<a href="help#views">视图</a>。</dd>
          <dt><v-icon icon="mdi-menu-down" /> 操作</dt>
          <dd>仅限“会话”页面。导出会话、为会话添加标签、移除会话或发送会话。请参阅<a href="help#actions">操作</a>。</dd>
          <dt><v-icon icon="mdi-cog" /> 可视化</dt>
          <dd>
            仅限“会话”和“SPI 视图”页面。
            “固定图和地图”会在您滚动时将图和地图（在“会话”页面上还包括列标题）保持在页面顶部。
            “隐藏图和地图”会停止获取它们，从而加快大型查询的速度。
            如果时间范围超过了您的集群默认获取图表的时间范围，该按钮会变为“获取可视化数据”，
            它可以为此查询、为此浏览器会话或始终在此浏览器中获取图表。
          </dd>
        </dl>
        <h6 id="basic">
          <v-icon icon="mdi-magnify" />&nbsp;
          基本查询
        </h6>
        <p>
          搜索使用字段名称、运算符和值来完成。
          这有时也称为搜索表达式。（例如 <code>ip.src == 1.2.3.4</code>）
        </p>
        <dl class="dl-horizontal">
          <dt>字段</dt>
          <dd>
            有关支持的所有字段和运算符的列表，请参阅<a
              href="help#fields"
              class="no-decoration">下表</a>。
          </dd>
          <dt>分组</dt>
          <dd>您可以使用括号对搜索条件进行分组（例如 <code>field1==value1 &amp;&amp; (field2==value2 || field3==value3)</code>）。</dd>
          <dt>逻辑运算符</dt>
          <dd>使用 AND (&amp;&amp;) 和 OR (||) 组合搜索条件。使用 <code>!</code> 对某个条件或分组取反（例如 <code>!(ip.dst == 10.0.0.0/8)</code>）。</dd>
          <dt>OR 列表查询</dt>
          <dd>使用方括号和逗号分隔的值，搜索字段中包含所列值中任意一个的会话（例如 <code>field==[value1,value2,value3]</code>）。</dd>
          <dt>AND 列表查询</dt>
          <dd>使用反向方括号，搜索字段中同时包含所列全部值的会话（例如 <code>field==]value1,value2,value3[</code>）。</dd>
        </dl>
      </div>
      <div>
        <h6 id="timebounding">
          <v-icon icon="mdi-clock-outline" />&nbsp;
          时间范围
        </h6>
        <p>
          所有查询都需要开始时间和结束时间。
          点击时间按钮（<v-icon icon="mdi-clock-outline" />），它显示当前的范围（例如“最近 1 小时”），即可打开时间控件：
        </p>
        <dl class="dl-horizontal">
          <dt>预设</dt>
          <dd>
            从 15 分钟到 1 年的相对范围，以及“全部 (注意)”。
            选择其中一项会立即搜索，并且相对范围会在每次新搜索时重新计算。
            超过您的查询时间限制的预设不会显示。
          </dd>
          <dt>开始 / 结束</dt>
          <dd>
            以 <code>YYYY/MM/DD HH:mm:ss</code> 的形式输入确切时间，或使用日历和时间选择器。
            也接受 ISO 8601 时间和末尾的时区（<code>Z</code>、<code>+02:00</code>、<code>EDT</code>、<code>America/New_York</code>）。
            <v-icon icon="mdi-skip-previous" /> 和 <v-icon icon="mdi-skip-next" /> 按钮可跳转到一天的开始或结束。
            确切时间在您点击“搜索”后生效。
          </dd>
          <dt>范围限定</dt>
          <dd>会话如何与时间范围进行匹配，见下文。</dd>
          <dt>间隔</dt>
          <dd>
            图表中每个柱或点所代表的时间长度：自动、秒、分钟、小时、天或周。
            “自动”会根据时间范围选择时间桶的大小。
          </dd>
        </dl>
        <p>
          由于每个会话都有第一个数据包、最后一个数据包和数据库时间戳，
          Arkime 提供了多种匹配会话的方式供您选择：
        </p>
        <dl class="dl-horizontal">
          <dt>第一个数据包</dt>
          <dd>会话收到的第一个数据包的时间戳。</dd>
          <dt>最后一个数据包</dt>
          <dd>会话收到的最后一个数据包的时间戳。这是默认设置。</dd>
          <dt>限定</dt>
          <dd>会话的第一个和最后一个数据包的时间戳都必须在时间窗口内。</dd>
          <dt>会话重叠</dt>
          <dd>第一个数据包的时间戳必须早于时间窗口的结束时间，并且最后一个数据包的时间戳必须晚于时间窗口的开始时间。</dd>
          <dt>数据库</dt>
          <dd>会话写入数据库的时间戳。这可能比收到最后一个数据包的时间晚几分钟。</dd>
        </dl>
      </div>
      <div>
        <h6 id="stringSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          字符串搜索
        </h6>
        <p>
          在 Arkime 中，字符串字段比较特殊，因为可以用多种不同的方式搜索它们。
          字段在建立索引时，其大小写可能会被规范化，也可能不会，具体情况记录在
          <a
            href="help#fields"
            class="no-decoration">下面的字段表</a>中。
          字符串搜索的类型有：
        </p>
        <dl class="dl-horizontal">
          <dt>通配符</dt>
          <dd>
            如果表达式中出现 <code>*</code>，
            则认为使用的是通配符匹配。支持的通配符有
            <code>*</code>（匹配任意字符序列，包括空序列）和
            <code>?</code>（匹配任意单个字符）。
            通配符查询针对完整的文本字符串运行；
            如果该字段启用了大小写规范化，则在规范化之后运行。例如，
            <code>http.uri == "www.f*k.com"</code> 会匹配包含
            www.fork.com 或 www.frack.com 的 http.uri 字符串。
          </dd>
          <dt>正则表达式</dt>
          <dd>
            正则表达式查询必须用正斜杠括起来，并且始终是锚定的。
            这意味着您几乎总是需要在正则表达式查询的
            开头和结尾加上 <code>.*</code>。
            正则表达式查询针对完整的文本字符串运行；如果该字段启用了大小写规范化，则在规范化之后运行。
            例如 <code>http.uri == /.*www\.f.*k\.com.*/</code>。它使用
            Lucene 的正则表达式实现，该实现不支持大多数 PCRE 特性。
            请查阅 ES 的<a href="https://www.elastic.co/guide/en/elasticsearch/reference/current/regexp-syntax.html">正则表达式语法</a>指南。
          </dd>
          <dt>OR 列表</dt>
          <dd>
            在 Arkime 中，OR 列表是执行多个 OR 查询的简写方式。
            包含通配符或正则表达式字符串的列表会按通配符/正则表达式处理。
            例如，可以用 <code>protocols == [http,s*]</code> 代替 <code>(protocols == http || protocols == s*)</code>。
            此查询会搜索 protocols 字段包含确切值“http”或者以“s”开头的值的所有会话。
            对系统来说，使用 OR 列表往往比使用 <code>||</code> 处理得更快。
          </dd>
          <dt>AND 列表</dt>
          <dd>
            在 Arkime 中，AND 列表是执行多个 AND 查询的简写方式。
            包含通配符或正则表达式字符串的列表会按通配符/正则表达式处理。
            例如，可以用 <code>protocols == ]http,s*[</code> 代替 <code>(protocols == http &amp;&amp; protocols == s*)</code>。
            此查询会搜索 protocols 字段同时包含确切值“http”和以“s”开头的值的所有会话。
            对系统来说，使用 AND 列表往往比使用 <code>&amp;&amp;</code> 处理得更快。
          </dd>
        </dl>
        <h6 id="ipSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          IP 搜索
        </h6>
        <p>
          IP 搜索非常灵活，
          可以使用完整的 IP 地址、部分 IP 地址或 CIDR 表示法来执行。
          对于包含端口号的字段，
          可以在任何一种 IP 表示法之后加上冒号 (ip4) 或点 (ip6)，再加上端口号，以进一步细化查询。
          端口本身也是一等可搜索项，可以直接搜索。例如：
          <code>ip == 1.2.3.0/24:80</code>。此查询会搜索所有包含 1.2.3.0/24 CIDR 范围内的 IP 地址并且在会话中使用了端口 80 的会话。
          IP 搜索也可以使用 IP 列表，列表中可以混用不同的表示法，OR 列表和 AND 列表均受支持：<code>ip == [1.2.3.4,5.6.7.8,1.3.0.0/16]</code>
          如果您只想查找 ipv4 或 ipv6 流量，可以使用这两个标记进行搜索：<code>ip.src == ipv6</code>
        </p>
        <h6 id="numericSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          数值搜索
        </h6>
        <p>
          除了默认的等于和不等于查询类型之外，
          数值字段还支持简单的范围运算符。例如，要显示传输字节数小于 10000 的事件，
          请使用此查询：<code>bytes &lt;= 10000</code>。
          数值字段也支持 OR 列表和 AND 列表。例如 <code>port == [80,443,23]</code>
        </p>
        <h6 id="dateSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          日期搜索
        </h6>
        <p>
          除了默认的等于和不等于之外，
          日期字段还支持简单的范围运算符。例如：<code>starttime == "2004/07/31 05:33:41"</code>。
          它们也支持 OR 列表和 AND 列表，用于简单的 OR/AND 查询。例如：
          <code>stoptime == ["2004/07/31 05:33:41","2004/07/31 06:33:41"]</code>。
          不过，通常使用搜索栏中的
          <a
            href="help#timebounding"
            class="no-decoration">时间范围</a>控件，
          要容易得多。
          <strong>重要提示</strong>：使用 starttime 或 stoptime <strong>不会</strong>
          更改查询的总体<a
            href="help#timebounding"
            class="no-decoration">时间范围</a>。
          最后，
          还支持使用 Splunk 语法的相对日期，
          以及可选的对齐：
        </p>
        <ul>
          <li>
            字符串以加号 (+) 或减号 (-) 开头，
            表示相对于当前时间的偏移量。
          </li>
          <li>
            用一个数字和一个单位来定义时间量。
            支持的时间单位有：
            <ul>
              <li>
                <strong>秒：</strong> s, sec, secs, second, seconds
              </li>
              <li>
                <strong>分钟：</strong> m, min, minute, minutes
              </li>
              <li>
                <strong>小时：</strong> h, hr, hrs, hour, hours
              </li>
              <li>
                <strong>天：</strong> d, day, days
              </li>
              <li>
                <strong>周：</strong> w, week, weeks
              </li>
              <li>
                <strong>月：</strong> mon, month, months
              </li>
              <li>
                <strong>季度：</strong> q, qtr, qtrs, quarter, quarters
              </li>
              <li>
                <strong>年：</strong> y, yr, yrs, year, years
              </li>
            </ul>
          </li>
          <li>
            还可以选择指定一个“对齐到”的时间单位，
            表示时间量向下取整到的最近或最新时间。
            用“@”字符将时间量与“对齐到”的时间单位分隔开。
          </li>
        </ul>
        <h6 id="fieldExistsSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          字段存在搜索
        </h6>
        <p>
          可以使用特殊的比较值 <code>field == EXISTS!</code> 或其否定形式 <code>field != EXISTS!</code>，
          来检查会话中是否设置了某个字段。
          例如，要验证某个证书没有颁发者通用名称，
          但有颁发者组织名称，可以使用以下查询：
          <code>cert.issuer.cn != EXISTS! &amp;&amp; cert.issuer.on == EXISTS!</code>
        </p>
        <h6 id="shortcutSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          快捷方式
        </h6>
        <p>
          快捷方式是一个带名称的值列表（例如一个 IP 列表），您可以在搜索中用它来代替某个值：
          <code>ip.src == $MY_IPS</code>。在搜索栏中输入 <code>$</code> 可查看您可以使用的快捷方式。
          使用不存在的快捷方式会导致错误。
          快捷方式在<a href="help#settings">设置</a>中创建和共享。
        </p>
        <h6 id="examples">
          <v-icon icon="mdi-magnify" />&nbsp;
          示例
        </h6>
        <div class="mt-2">
          查找所有涉及俄罗斯 (RU) 或中国 (CN)、
          使用端口 80 且主机名包含“com”的会话：
          <pre>(country == RU || country == CN) &amp;&amp; port == 80 &amp;&amp; host == *com</pre>
        </div>
        <div class="mt-2">
          查找所有类型为“text/plain”、涉及加拿大 (CA)
          且包含少于 20 个数据包的会话：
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
        Arkime 页面是一个仪表板：一组小部件组成的网格，每个小部件都以图表呈现当前的搜索和时间范围。
        每个小部件搜索的都是搜索栏表达式，加上仪表板筛选器，再加上该小部件自己的筛选器或视图。
        要让查看器打开时显示此页面而不是“会话”页面，请在
        <a href="help#settings">设置</a>中将“起始页面”设为 Arkime。
      </p>
      <p>
        <em>
          <strong>注意：</strong>
          仪表板一次只能搜索有限的时间范围（7 天，除非您的管理员更改了
          <code>dashboardMaxQueryDays</code>）。如果时间范围更长或选择了“全部”，小部件将不会加载，并会显示一条说明原因的警告。
        </em>
      </p>
      <div>
        <h6 id="dashboards">
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          仪表板
        </h6>
        <p>
          Arkime 自带内置仪表板：概览、连接、每种协议各一个，
          以及“分析”文件夹中的证书、数据库、文件、主机、组播、OT、路由、安全、软件和隧道。
          Suricata 和 Zeek Intel 等插件会在其字段存在后添加各自的仪表板。
          内置仪表板无法更改，但您可以保存一份副本并更改该副本。
          管理员可以将导出的 <code>*.dashboard.json</code> 文件放入 <code>dashboardsDir</code> 目录来添加更多仪表板。
        </p>
        <p>
          该页面会打开 URL 中指定的仪表板 (<code>?dashboard=&lt;id&gt;</code>)，
          否则打开您的默认仪表板，再否则打开“概览”。
          在仪表板菜单中为某个仪表板加星标，即可将其设为您的默认仪表板。
        </p>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-palette" /> 调色板</dt>
          <dd>选择图表使用的调色板。</dd>
          <dt><v-icon icon="mdi-plus" /> 添加小部件</dt>
          <dd>添加一个小部件并打开小部件编辑器。</dd>
          <dt><v-icon icon="mdi-content-save" /> 仪表板</dt>
          <dd>
            列出内置的和已保存的仪表板（按文件夹分组），点击即可加载其中一个。
            在这里，您还可以新建仪表板、保存当前仪表板（或将其另存为新仪表板）、
            以 JSON 格式导入或导出仪表板、将每个图表导出为 PNG、使用浏览器的打印对话框将仪表板另存为 PDF、
            设置您的默认仪表板 (<v-icon icon="mdi-star-outline" />)，以及编辑或删除您自己的仪表板。
            仪表板可以与角色和用户共享（各自可拥有查看或编辑权限），并可以用文件夹来组织。
          </dd>
          <dt><v-icon icon="mdi-cog" /> 设置</dt>
          <dd>
            仪表板设置。仪表板筛选器是一个搜索表达式，会添加到此仪表板上的每个小部件。
            设置之后，会有一个 <v-icon icon="mdi-filter-outline" /> 小标签显示它。
          </dd>
          <dt><v-icon icon="mdi-tune-variant" /> 控件</dt>
          <dd>显示在仪表板的筛选控件中选取的值。它的 <v-icon icon="mdi-close" /> 可清除这些值。</dd>
          <dt><v-icon icon="mdi-cancel" /> 取消</dt>
          <dd>取消加载。之后可以用“重试所有失败项”重新加载未完成的小部件。</dd>
          <dt><v-icon icon="mdi-refresh-auto" /> 自动刷新</dt>
          <dd>按定时器重新加载每个小部件，间隔从 30 秒到 1 小时。页面处于隐藏状态时会跳过刷新。</dd>
        </dl>
        <p>
          您的仪表板以及与您共享的仪表板，也可以在
          <a href="help#settings">设置</a>中重命名、重新共享、重新排序和删除。
        </p>
        <h6 id="widgets">
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          小部件
        </h6>
        <ul>
          <li>拖动小部件的 <v-icon icon="mdi-drag-vertical" /> 可移动它，拖动其右边缘或下边缘可调整其大小（1 到 4 列宽，1 到 8 行高）。</li>
          <li>点击小部件的标题，可在“SPI 图”中打开相同的图表，或在“会话”页面上打开相同的会话。</li>
          <li><v-icon icon="mdi-information-outline" /> 显示该小部件的配置方式。</li>
          <li>
            <v-icon icon="mdi-dots-vertical" /> 菜单可以编辑小部件、在“SPI 图”或“会话”中打开它、将其保存为
            <a href="help#savedGraphs">SPI 图的已保存图表</a>、将其下载为 PNG 或 CSV、显示其查询所用的时间，或移除它。
          </li>
          <li>点击图表中的某个值可打开<a href="help#valueMenu">值菜单</a>。在时间线上拖动可更改时间范围。</li>
        </ul>
        <p>
          图表类小部件与 <a href="help#spigraphTypes">SPI 图的图表类型</a>相同
          （其中“表格”分为“表格（唯一）”和“表格（交集）”）。
          以下小部件仅在仪表板上提供：
        </p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>地图</dt>
          <dd>世界地图，各国按会话数或任意指标着色。</dd>
          <dt>指标</dt>
          <dd>整个搜索对应的一个大数字，或某个字段的每个最高频值各一个数字，可选择附带趋势线以及与前一天或前一周的对比。</dd>
          <dt>仪表</dt>
          <dd>以仪表盘形式绘制的指标，带有警告和严重级别。</dd>
          <dt>会话列表</dt>
          <dd>以紧凑表格显示匹配的会话，列、排序和行数由您选择。</dd>
          <dt>捕获统计</dt>
          <dd>捕获节点的当前统计信息。</dd>
          <dt>时间信息</dt>
          <dd>搜索的时间范围和范围限定。</dd>
          <dt>Markdown</dt>
          <dd>备注，支持标题、粗体、斜体、代码、列表和链接。</dd>
          <dt>仪表板</dt>
          <dd>指向其他仪表板的链接。</dd>
          <dt>筛选控件</dt>
          <dd>让您选取用于筛选仪表板的值，见下文。</dd>
        </dl>
        <p>
          小部件编辑器用于设置小部件的标题、视图（类型）、一个或多个字段，以及根据类型而定的以下内容：
          指标及其聚合方式（总和、平均值、最小值、最大值、唯一值计数、中位数，或第 90、95、99 百分位数）、
          用于拆分的第二个字段、堆叠或分组的条形、方向、线性、对数或百分比坐标轴、
          与前一天或前一周的对比、警告和严重级别、数值分桶、显示多少个值以及按什么顺序显示、
          小部件大小，以及它自己的筛选器或视图。它也可以从 SPI 图的已保存图表开始。
        </p>
        <h6 id="dashboardVariables">
          <v-icon icon="mdi-tune-variant" />&nbsp;
          筛选控件 &amp; 变量
        </h6>
        <p>
          筛选控件小部件可以是某个字段的最高频值列表（附带会话计数）、某个数值字段的范围滑块，
          或一个文本框（允许使用 <code>*</code> 通配符）。
          您选取的值会筛选每个小部件，或者仅设置一个变量。
          在小部件的标题或筛选器中，或在仪表板筛选器中，以 <code>${name}</code> 的形式使用变量，它会被替换为所选取的值。
          如果什么都没选，标题会显示“全部”，而筛选器中使用该变量的部分会被省略。
          所选的值保存在 URL 中，因此筛选后的仪表板可以作为链接共享。
          点击图表中的某个值时，也可能提供“按此值筛选仪表板”。
        </p>
      </div>

      <hr>

      <!-- SESSIONS -->
      <h3 id="sessions">
        <v-icon icon="mdi-swap-horizontal" />&nbsp;
        会话
      </h3>
      <p>
        Arkime 的“会话”页面是分析人员查找所调查会话的大部分详细信息的地方。
        在<a href="help#search">搜索栏</a>中输入搜索内容，
        然后打开某个会话即可查看其元数据和数据包。
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-swap-horizontal" />&nbsp;
          分页
        </h6>
        <p>
          搜索栏下方的分页控件用于在返回的会话之间翻页，每页 10 到 1,000 个（默认 50 个）。
          将鼠标悬停在“显示 ... 项”文字上，可查看总共搜索了多少个会话。
        </p>
        <h6 id="views">
          <v-icon icon="mdi-eye" />&nbsp;
          视图
        </h6>
        <p>
          “视图”是一个会添加到现有查询中的搜索表达式。
          它限制会话集合，类似于数据库视图。
          视图应该用于分析人员经常运行的常用搜索查询。
          视图可以与其他用户和角色共享。
        </p>
        <p>
          用户可以将当前“会话”页面的列配置与视图一起保存。
          如果视图保存时带有列配置，那么在应用该视图时，
          会话表的列也会随之更新。
        </p>
        <p>
          此外，用户只需点击搜索表达式输入框右侧的保存按钮
          （<v-icon icon="mdi-content-save" />），即可轻松地将搜索表达式保存为视图。
        </p>
        <div class="mt-2">
          要查看您的视图，请点击眼睛按钮
          （<v-icon icon="mdi-eye" />）。分析人员可以通过此菜单：
          <ul>
            <li>
              点击视图名称来应用视图。这会将该视图叠加到当前查询上并发出搜索。
              如果会话表的列与视图一起保存，则表格的列也会更新。
              点击“无”可停止使用视图。共享的视图标有 <v-icon icon="mdi-share-all" />。
            </li>
            <li>
              点击“新建视图”（<v-icon icon="mdi-plus-circle" />），将当前查询添加为新视图。
            </li>
            <li>
              点击编辑按钮来更新视图。
              （<v-icon icon="mdi-pencil-box" />）
              只有视图的创建者或管理员才能编辑或删除它。
            </li>
            <li>
              点击删除按钮来删除视图。
              （<v-icon icon="mdi-trash-can-outline" />）
            </li>
            <li>
              点击应用表达式按钮，
              将视图的搜索表达式放入搜索表达式输入框。（<v-icon
                icon="mdi-share"
                class="mdi-flip-h" />）
              注意：这不会发出搜索。
            </li>
            <li>
              点击应用列按钮，
              将此视图的列配置应用于会话表。（<v-icon icon="mdi-view-column" />）
              注意：这将发出搜索并更新会话表的列。
            </li>
          </ul>
        </div>
        <h6 id="actions">
          <v-icon icon="mdi-menu-down" />&nbsp;
          操作
        </h6>
        <div>
          搜索栏旁边的操作（<v-icon icon="mdi-menu-down" />）按钮包含：
          <ol>
            <li>“导出 PCAP”或“导出 PCAPNG”，导出会话的数据包。PCAPNG 会保留每个接口和链路类型；会混合多种链路类型的 PCAP 导出将被拒绝。</li>
            <li>“导出 CSV”，导出会话的字段。</li>
            <li>“添加标签”或“移除标签”。之后可以用 <code>tags == "blah"</code> 找到带标签的会话。</li>
            <li>“移除数据”，它会清除数据包和/或删除 SPI 数据（如果您拥有数据移除权限）。</li>
            <li>将会话发送到另一个 Arkime 集群以作进一步分析（每个已配置的集群对应一个菜单项）。</li>
            <li>“交集导出”，它会统计多个字段的唯一组合，并在新选项卡中打开结果。</li>
            <li>“创建周期性查询”，它会在新选项卡中打开“数据包搜索”页面的“周期性查询”选项卡。</li>
          </ol>
          导出、标签、移除和发送操作可以应用于已打开的会话、
          当前页面上可见的会话，或与搜索匹配的所有会话。
          对于被拆分为多个关联段的长会话，这些操作还可以包含其其他段。
        </div>
        <h6 id="visualizations">
          <v-icon icon="mdi-chart-bar" />&nbsp;
          可视化
        </h6>
        <div>
          “会话”和“SPI 视图”页面会在结果上方显示搜索的时间线图。
          将鼠标悬停在图上可显示其控件：
          <ul>
            <li>
              按“会话”查看，或按在<a href="help#settings">设置</a>中选取的时间线数据筛选器查看
              （默认是数据包、字节和数据字节）。
              数据包、字节和数据字节会用不同的颜色显示源和目标。
            </li>
            <li>“线条”或“柱状图”，采用“线性”或“对数”刻度。</li>
            <li>
              在图上点击并拖动，可深入查看该时间段。
              注意：这会发出新的查询。
            </li>
            <li>
              <v-icon icon="mdi-magnify-plus" /> 和 <v-icon icon="mdi-magnify-minus" /> 用于放大和缩小，
              <v-icon icon="mdi-chevron-left" /> 和 <v-icon icon="mdi-chevron-right" /> 则按下拉列表中选取的时间量，
              在时间上向后和向前移动。注意：这些操作会发出新的查询。
            </li>
            <li>
              “捕获重启”会在每次捕获节点启动的时刻绘制一条虚线，
              范围约为最近 10 天。
              请利用此标记避免对会话做出错误的假设：
              捕获进程重新启动时，协议状态感知会丢失，
              并且段计数会重新开始。
            </li>
            <li>“跨越”会将每个会话计入它所跨越的每个时间桶，而不是只计入一个。</li>
            <li>一条虚线标记当前时间；如果您的管理员配置了工作时间，工作时间会以阴影显示。</li>
          </ul>
          点击 <v-icon icon="mdi-earth" /> 可打开显示会话所属国家的世界地图。
          可以切换源 (S)、目标 (D) 和 XFF 国家，用 <v-icon icon="mdi-arrow-expand" /> 展开地图以查看前 10 名，
          并用按钮或鼠标滚轮进行缩放。点击某个国家可将其添加到搜索中。
        </div>
        <h6 id="sessionsTable">
          <v-icon icon="mdi-table" />&nbsp;
          会话表
        </h6>
        <p>
          第一列标题中的表格选项按钮（<v-icon icon="mdi-table-cog" />）可以：
        </p>
        <ul>
          <li>打开所有可见会话（最多 50 个），或关闭所有打开的会话。</li>
          <li>将表格调整为窗口大小。</li>
          <li>切换可见列（<v-icon icon="mdi-view-column" />），并提供用于查找字段的搜索框。</li>
          <li>
            将列保存为列布局（<v-icon icon="mdi-content-save-plus" />）、更新已加载的布局，
            或加载已保存的布局（<v-icon icon="mdi-folder-open" />），包括与您共享的布局
            （<v-icon icon="mdi-account-multiple" />）和“Arkime 默认”。
            布局在<a href="help#settings">设置</a>中编辑和共享。
          </li>
        </ul>
        <p>
          <em>
            <strong>示例：</strong>
            调查可疑 IRC 会话的分析人员可以只显示开始时间、源 IP、目标 IP、目标端口、IRC 频道和 IRC 昵称这几列，
            将其保存为布局，并在下次调查时再次加载。
          </em>
        </p>
        <p>
          “信息”列始终位于最后，显示每个会话的一些值得关注的字段。
          它自己的 <v-icon icon="mdi-table-cog" /> 按钮用于选取、保存和加载它显示的字段。
        </p>
        <div class="mt-2">
          将鼠标悬停在列标题上并点击列菜单（<v-icon icon="mdi-menu-down" />）按钮，可以：
          <ul>
            <li>隐藏该列</li>
            <li>导出该列的唯一值，可带或不带计数（对于 IP 字段，还可带端口）</li>
            <li>在 <a href="help#spigraph">SPI 图</a>中打开该字段</li>
            <li>将 <code>field == EXISTS!</code> 添加到搜索中</li>
            <li>以该字段为中心，这会打开一个新的会话选项卡，搜索此页面上的所有值</li>
          </ul>
        </div>
        <p>
          点击列标题可按该列排序，按住 Shift 点击可添加（或移除）次要排序。
          拖动列标题可移动该列，拖动其边缘可调整其宽度。
        </p>
        <p>
          有会话处于打开状态时，
          页面右侧的 <v-icon icon="mdi-chevron-double-left" /> 选项卡会列出它们。点击其中一个即可滚动到该会话。
        </p>
        <h6 id="sessionDetail">
          <v-icon icon="mdi-plus" />&nbsp;
          会话详情
        </h6>
        <p>
          点击会话左侧的加号按钮即可打开它。
          会话详情最多有三个选项卡；首先打开哪一个在<a href="help#settings">设置</a>中设定。
        </p>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-information-outline" /> 详情</dt>
          <dd>
            会话的每个字段，以卡片形式显示，先是“常规”，然后是每种协议。
            点击卡片的标题可将其折叠，使用 <v-icon icon="mdi-view-column" /> 按钮可显示一列、两列或三列。
            每个字段旁边的标签菜单可以导出其唯一值、在“SPI 图”中打开它、
            切换它是否作为列显示或是否显示在“信息”列中，或将 <code>EXISTS!</code> 添加到搜索中。
          </dd>
          <dt><v-icon icon="mdi-package-variant-closed" /> 数据包</dt>
          <dd>
            会话的数据包。选取要显示的数据包数量和格式（自然、ascii、utf8 或十六进制），
            并显示或隐藏源和目标数据包。
            “数据包选项”菜单可以显示原始或重新组装的数据包、数据包信息（时间戳）和行号（十六进制），
            解压缩数据，显示图像和文件（如果调查的是敏感图像，请谨慎使用此功能），
            应用解码（UnXOR、Unbase64），以及在 CyberChef 中打开数据包。
            如果您无权查看 PCAP，则此选项卡会隐藏。
          </dd>
          <dt><v-icon icon="mdi-magnify-scan" /> Shark</dt>
          <dd>
            以 Wireshark 风格解析数据包，在可调整大小的窗格中显示数据包列表、协议树和十六进制字节。
            查看器将来自 <a href="https://www.wireshark.org">Wireshark</a> 的
            <a href="https://www.wireshark.org/docs/man-pages/tshark.html">tshark</a> 作为独立程序运行，以完成解析。
            仅当查看器安装了 tshark 时才显示。
            请参阅<a
              href="help#credits"
              class="no-decoration">致谢</a>。
          </dd>
        </dl>
        <p>
          每个选项卡都有一个查找框（<v-icon icon="mdi-magnify" />）。在“数据包”选项卡中，它以 ascii、十六进制或正则表达式搜索数据包内容。
          选项卡上方的工具栏可以：
        </p>
        <ul>
          <li><v-icon icon="mdi-link" /> 复制或打开会话的永久链接，或以该链接为中心</li>
          <li><v-icon icon="mdi-download" /> 将会话下载为 PCAP 或 PCAPNG；对于分段的会话，可下载该段或整个会话</li>
          <li><v-icon icon="mdi-arrow-up-circle" /> <v-icon icon="mdi-arrow-down-circle" /> 下载原始的源或目标数据</li>
          <li><v-icon icon="mdi-source-branch" /> 搜索长会话的所有段</li>
          <li><v-icon icon="mdi-cog" /> 导出此会话、为其添加标签、移除它或发送它</li>
        </ul>
        <h6 id="valueMenu">
          <v-icon icon="mdi-menu-down" />&nbsp;
          值菜单
        </h6>
        <p>
          在 Arkime 中几乎任何地方（会话表、会话详情、SPI 视图、SPI 图、Featherprint）点击字段值，都可打开其菜单：
        </p>
        <ul>
          <li>以<strong>且</strong>、<strong>且非</strong>、<strong>或</strong>、<strong>或非</strong>的方式将该值加入搜索（对于 IP 字段，还可连同端口一起加入）</li>
          <li>“打开会话”、“新会话选项卡”或“新会话选项卡 (仅此值)”</li>
          <li>“复制值”</li>
          <li>您的管理员配置的任何值操作，例如针对 IP 的 Featherprint 查询</li>
        </ul>
        <p>点击开始时间或结束时间，可设置搜索的开始时间或结束时间。</p>
      </div>

      <hr>

      <!-- SPI VIEW -->
      <h3 id="spiview">
        <v-icon icon="mdi-eyedropper" />&nbsp;
        SPI 视图
      </h3>
      <p>
        SPI（Session Profile Information，会话概要信息）视图用于深入查看分析人员希望进一步调查的会话的特定指标。
        它显示您所选字段的最高频值及其计数，让您一眼就能了解数据中有什么。
        分析人员不必手动编写查询，只需点击某个值，即可通过<a href="help#valueMenu">值菜单</a>将其添加到搜索中。
        例如，要查看当前时间窗口内记录的所有 BASIC 授权标头，请打开 http 类别并启用
        http.authorization 字段。然后可以更新搜索，使其包含某个特定的授权字符串，
        或使用通配符查看某一类型的所有授权标头（Basic *、BEARER * 等）。
      </p>
      <ul>
        <li>
          字段按类别分组。点击类别的标题可将其打开或关闭。
          每个类别都会列出其协议及计数，“加载全部”和“卸载全部”用于显示或隐藏其所有字段。
        </li>
        <li>
          点击类别中的字段名称可显示或隐藏该字段，也可以在类别中搜索字段。
          <v-icon icon="mdi-chevron-double-down" /> 会显示该类别的所有字段。
        </li>
        <li>
          每个显示的字段都会列出其值及计数。点击“更多...”或“...收起”可多显示或少显示 100 个值。
          字段的菜单可以隐藏它、导出其唯一值、在“SPI 图”中打开它，或以它为中心
          （打开一个新的会话选项卡，搜索其列出的所有值）。
        </li>
        <li><a href="help#visualizations">时间线图和地图</a>的用法与“会话”页面上的相同。</li>
      </ul>
      <p>
        <strong>提示：</strong>
        分析人员可以点击保存/加载字段配置（<v-icon icon="mdi-view-column" />）按钮，
        保存或加载他们在“SPI 视图”页面上显示/隐藏的字段。这些布局可以在<a href="help#settings">设置</a>中共享和编辑。
      </p>

      <hr>

      <!-- SPI GRAPH -->
      <h3 id="spigraph">
        <v-icon icon="mdi-chart-bar" />&nbsp;
        SPI 图
      </h3>
      <p>
        “SPI 图”页面以图表呈现任意字段的最高频值。此页面既适合快速浏览活动概况，
        也适合深入分析。例如，要以图表呈现当前时间窗口内出现的 http.user 值，
        请在“SPI 图”字段框中输入 http.user。
        选取一种图表类型即可；其中“连接”、“连接树”和“连接环图”这几种图表类型显示谁在与谁通信。
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-chart-bar" />&nbsp;
          工具栏
        </h6>
        <dl class="dl-horizontal has-icons">
          <dt>图表类型</dt>
          <dd>图表的类型，见<a href="help#spigraphTypes">下文</a>。</dd>
          <dt><v-icon icon="mdi-content-save" /> 已保存的图表</dt>
          <dd><a href="help#savedGraphs">已保存的图表</a>菜单。</dd>
          <dt><v-icon icon="mdi-cog" /> 设置</dt>
          <dd>图表的所有设置，请参阅<a href="help#spigraphSettings">图表设置</a>。</dd>
          <dt>SPI 图</dt>
          <dd>要绘制图表的字段。默认值在<a href="help#settings">设置</a>中设定。</dd>
          <dt>最大元素数</dt>
          <dd>显示该字段的多少个最高频值。增大此值可查看取值繁杂的字段的更多值。</dd>
          <dt>指标</dt>
          <dd>会话，或您的某个时间线数据筛选器（适用于支持它的图表类型）。</dd>
          <dt>添加另一个字段</dt>
          <dd>
            条形、圆环图、华夫饼图、表格、树状图、桑基图、矩阵和马赛克图可以为多个字段绘制图表。
            每个添加的字段都显示为一个小标签，可以拖动它来重新排序，或用 <v-icon icon="mdi-close" /> 移除它。
          </dd>
          <dt><v-icon icon="mdi-download" /> 导出 CSV</dt>
          <dd>将数据导出为 CSV 文件（适用于支持它的图表类型）。</dd>
        </dl>
        <h6 id="spigraphTypes">
          <v-icon icon="mdi-chart-bar" />&nbsp;
          图表类型
        </h6>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>时间线</dt>
          <dd>
            每个最高频值各有一条时间线。“布局”选项可以为每个值显示一条时间线（和地图），
            或显示单个图表，其中各个值以堆叠、百分比或叠加的方式呈现。在其上拖动可更改时间范围。
          </dd>
          <dt>面积图</dt>
          <dd>各个值的时间线以填充区域呈现，可堆叠、按百分比或叠加。</dd>
          <dt>时段</dt>
          <dd>一周中的每个小时按指标着色，针对整个搜索和每个最高频值分别显示，便于发现非工作时间的流量。</dd>
          <dt>热力图</dt>
          <dd>每个值一行，每个时间桶一列，按指标着色。将鼠标悬停在单元格上可查看其计数。</dd>
          <dt>条形</dt>
          <dd>每个值一个条形。第二个字段可将每个条形拆分为堆叠或分组的片段。条形可以是水平的。</dd>
          <dt>组合图</dt>
          <dd>最高频值以某一指标的条形呈现，并叠加另一指标的折线，折线使用自己的坐标轴（例如会话和字节）。</dd>
          <dt>散点图</dt>
          <dd>最高频值按两个指标定位，并可按可选的第三个指标决定大小，便于发现与众不同的值。</dd>
          <dt>圆环图</dt>
          <dd>
            嵌套的圆环，每个字段一环；或拆分为多个小饼图，第一个字段的每个值一个。
            “显示其他”会为最高频值之外的所有内容添加一个扇区。滚动可缩放，拖动可平移。
          </dd>
          <dt>标签云</dt>
          <dd>字段的值按计数决定大小。点击某个词可将其添加到搜索中。</dd>
          <dt>华夫饼图</dt>
          <dd>100 个方格，每个代表 1% 的会话，按最高频值着色。第二个字段会为每个值绘制一个华夫饼图。</dd>
          <dt>表格</dt>
          <dd>
            值和计数。有多个字段时，“交集”列出它们的组合，“唯一”并排列出每个字段的最高频值。
            点击表头可排序，还可以隐藏或显示列。
          </dd>
          <dt>树状图</dt>
          <dd>按计数决定大小的嵌套方框，每个字段一层。</dd>
          <dt>桑基图</dt>
          <dd>从每个字段的值流向下一个字段的值。</dd>
          <dt>矩阵</dt>
          <dd>一个字段的值沿侧边排列，第二个字段的值沿顶部排列，每个单元格按两者共有的会话数着色。</dd>
          <dt>马赛克图</dt>
          <dd>第一个字段的值显示为列，列宽与其在会话中所占的份额成正比，每列再按第二个字段的值拆分。</dd>
          <dt>连接</dt>
          <dd>源值和目标值的力导向图，请参阅<a href="help#connections">连接</a>。</dd>
          <dt>连接树</dt>
          <dd>从一台主机出发，谁访问了什么，逐跳显示。</dd>
          <dt>连接环图</dt>
          <dd>主机排列在一个圆环上，每对有过通信的主机之间有一条弧线，按协议或您选取的字段着色。</dd>
        </dl>
        <p>
          圆环图、表格、树状图、桑基图、矩阵、马赛克图，以及拆分的条形和华夫饼图只统计会话数。
          将鼠标悬停在某个值上，会弹出一个窗口，显示其计数及其<a href="help#valueMenu">值菜单</a>；
          按 Esc 或点击 <v-icon icon="mdi-close" /> 可将其关闭。
        </p>
        <h6 id="spigraphSettings">
          <v-icon icon="mdi-cog" />&nbsp;
          图表设置
        </h6>
        <p>
          <v-icon icon="mdi-cog" /> 按钮会打开图表的所有设置，包括在工具栏中没有控件的那些设置。
          这些设置与仪表板小部件的设置相同，例如指标的聚合方式
          （总和、平均值、最小值、最大值、唯一值计数、中位数或某个百分位数）、警告和严重级别、方向、坐标轴刻度、
          数值分桶和顺序。
          对于时间线、面积图、时段、热力图、组合图和散点图，它还有“排序方式”（按计数或按字母顺序）
          和“每隔多久刷新一次”，后者每隔几秒重新加载一次图表。
          点击“应用”可重新绘制图表。
        </p>
        <h6 id="savedGraphs">
          <v-icon icon="mdi-content-save" />&nbsp;
          已保存的图表
        </h6>
        <p>
          <v-icon icon="mdi-content-save" /> 菜单可以保存当前图表（其类型、字段、选项、搜索和视图）、
          更新已加载的图表，或加载已保存的图表，包括与您共享的图表（<v-icon icon="mdi-share-all" />）。
          已保存的图表可以与角色和用户共享，并可以用文件夹来组织。
          “将当前图表添加到仪表板”会将其作为小部件添加到某个 <a href="help#arkime">Arkime 仪表板</a>。
          您已保存的图表也可以在<a href="help#settings">设置</a>中管理。
        </p>
        <h6 id="connections">
          <v-icon icon="mdi-sitemap" />&nbsp;
          连接图
        </h6>
        <p>
          “连接”图表类型（它取代了旧的“连接”页面）在您选择的源值和目标值之间绘制一张图。
          用这种方法可以直观地判断各种关系。
          例如，将“源”设为 ip.src，将“目标”设为 ip.dst:port，即可查看哪些源 IP 与哪些目标 IP 和端口组合通信。
          仅作为源、仅作为目标或两者兼是的节点会用不同的颜色显示，如“源”、“目标”和“源和目标”小标签所示。
          “连接树”和“连接环图”这两种图表类型以不同的方式绘制相同的连接。
        </p>
        <p>
          <em>
            <strong>注意：</strong>
            默认的源和目标字段可以在常规设置中设定（“连接源”和“连接目标”）。
          </em>
        </p>
        <dl class="dl-horizontal has-icons">
          <dt>采样数量</dt>
          <dd>图表基于多少个会话构建。</dd>
          <dt>最小连接数</dt>
          <dd>两个节点之间至少要有多少个会话，它们才会显示。</dd>
          <dt>权重</dt>
          <dd>决定节点和链接大小的依据：会话、数据包、总原始字节、总数据字节或无。</dd>
          <dt><v-icon icon="mdi-circle-outline" /> 弹出窗口字段</dt>
          <dd>
            <v-icon icon="mdi-circle-outline" /> 用于选取节点弹出窗口中显示的字段，
            <v-icon icon="mdi-link" /> 用于选取链接弹出窗口中显示的字段。
          </dd>
          <dt>根 &amp; 深度</dt>
          <dd>仅限连接树。树的起始主机（默认是最繁忙的源），以及要追踪多少跳。点击某个节点可将其设为根。</dd>
          <dt>最多显示</dt>
          <dd>仅限连接环图。圆环上显示多少台最繁忙的主机。将鼠标悬停在某台主机或图例中的某种颜色上，可只点亮其弧线。</dd>
        </dl>
        <ul>
          <li>
            将鼠标悬停在节点或链接上，会弹出一个窗口，显示其会话、链接以及您选取的字段。
            可以通过该弹出窗口隐藏节点或链接，直到图表重新绘制为止。
            按 Esc 或点击 <v-icon icon="mdi-close" /> 可将其关闭。
          </li>
          <li>仅限“连接”：拖动某个节点可将其锁定在原位，点击 <v-icon icon="mdi-lock-open" /> 可解锁所有节点。</li>
          <li>仅限“连接”：<v-icon icon="mdi-plus-network" /> 和 <v-icon icon="mdi-minus-network" /> 用于增加或减小节点之间的距离。</li>
          <li><v-icon icon="mdi-format-font-size-increase" /> 和 <v-icon icon="mdi-format-font-size-decrease" /> 用于更改节点标签的大小。</li>
          <li>滚动，或点击 <v-icon icon="mdi-magnify-plus" /> 和 <v-icon icon="mdi-magnify-minus" />，可进行放大和缩小。</li>
          <li><v-icon icon="mdi-download" /> 下载图表的 PNG 图像。</li>
        </ul>
        <div class="mt-2">
          设置“基线”时间范围，可以突出显示网络中新出现的连接和已消失的旧连接，
          从而展示网络中的变化。
          您会在每个节点标签旁边以及节点弹出窗口中看到描述每个节点状态的标记：
          <ul>
            <li>新节点（✨）- 在当前结果中但不在基线结果中。</li>
            <li>旧节点（🚫）- 仅在基线结果中。</li>
            <li>两者皆有的节点 - 同时在当前结果和基线结果中。</li>
          </ul>
        </div>
        <div class="mt-2">
          选择了作为基线的时间范围之后，“基线可见性”可显示：
          <ul>
            <li>全部 - 所有节点</li>
            <li>当前 - 出现在“当前”时间范围查询结果中的节点</li>
            <li>基线 - 出现在“基线”时间范围查询结果中的节点</li>
            <li>仅新增 - 出现在“当前”时间范围中但不在“基线”时间范围中的节点</li>
            <li>仅基线 - 出现在“基线”时间范围中但不在“当前”时间范围中的节点</li>
          </ul>
        </div>
      </div>

      <hr>

      <!-- HUNT -->
      <h3 id="hunt">
        <v-icon icon="mdi-eye" />&nbsp;
        数据包搜索
      </h3>
      <p>
        “数据包搜索”页面有两个选项卡，按查看会话的时机划分：
        <strong>搜索一次</strong>（ <v-icon icon="mdi-eye" /> ）搜索您已有会话的数据包，
        <strong>持续监视</strong>（ <v-icon icon="mdi-autorenew" /> ）在新会话到达时持续检查它们。
        “搜索一次”和循环搜寻需要数据包搜索权限（<code>packetSearch</code>），周期性查询会被 <code>disableCron</code> 隐藏。
      </p>
      <table class="arkime-table mb-3">
        <thead>
          <tr>
            <th>&nbsp;</th>
            <th>查看对象</th>
            <th>时机</th>
            <th>开销</th>
            <th>匹配时的操作</th>
          </tr>
        </thead>
        <tbody>
          <tr>
            <th><v-icon icon="mdi-eye" />&nbsp;数据包搜索任务（搜索一次）</th>
            <td>数据包内容：文本、hex 或正则表达式</td>
            <td>针对搜索栏中的时间范围运行一次</td>
            <td>开销大，读取 pcap，一次运行一个数据包搜索任务</td>
            <td>添加 huntName 和 huntId，发送通知，可以产生检测</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-eye-refresh" />&nbsp;循环搜寻（持续监视）</th>
            <td>与表达式匹配的会话的数据包内容</td>
            <td>每隔几分钟，针对新会话</td>
            <td>开销大，与其他数据包搜索任务轮流运行</td>
            <td>与数据包搜索任务相同</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-database-refresh" />&nbsp;周期性查询（持续监视）</th>
            <td>Arkime 已索引的会话字段，任意表达式</td>
            <td>每分钟，针对延迟 90 秒的新会话</td>
            <td>开销小</td>
            <td>添加标签，导出到另一个集群，发送通知，可以产生检测</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-file-code" />&nbsp;检测规则、脚本和插件</th>
            <td>capture 所看到的会话</td>
            <td>数据包到达时</td>
            <td>开销最小</td>
            <td>产生检测</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-shield-alert" />&nbsp;检测页面</th>
            <td colspan="4">
              不是搜索：它是以上所有方式产生的内容的分诊列表。
            </td>
          </tr>
        </tbody>
      </table>
      <p>
        产生检测的周期性查询和规则文件中的规则看起来可能很相似。
        如果所需的字段在捕获时就已知，并且规则可以放在文件中，请使用规则；
        如果使用的是之后才添加的字段（例如 WISE 字段或标签），或者需要由无法访问规则文件的用户来创建，请使用周期性查询。
      </p>
      <p>
        “搜索一次”选项卡允许用户在会话的数据包中搜索文本，以找出索引遗漏的内容。
        要开始数据包搜索任务，请点击选项卡右侧的“创建数据包搜索任务”按钮。
        表单首先指定要搜索哪些会话：一个表达式和一个时间范围。
        它们的初始值是您在“会话”页面上的搜索，因此先在那里缩小会话范围也同样可行。
        在它们下方，表单会显示该数据包搜索任务将要搜索的会话数量，并随着您的更改而更新。
        表单的其余部分说明如下：
      </p>
      <dl class="dl-horizontal dl-horizontal-wide">
        <dt>名称</dt>
        <dd>数据包搜索任务的名称（多个数据包搜索任务可以同名）</dd>
        <dt>每个会话要检查的最大数据包数</dt>
        <dd>数据包搜索任务在每个会话中搜索的最大数据包数</dd>
        <dt>通知器</dt>
        <dd>可选的通知器，在发生错误、有匹配项（每 10 分钟）或数据包搜索任务完成时触发。</dd>
        <dt>描述</dt>
        <dd>数据包搜索任务的描述（共享时很有用）</dd>
        <dt>搜索</dt>
        <dd>要搜索的文本，可以是 ascii、区分大小写的 ascii、hex、安全正则表达式或安全十六进制正则表达式（RE2 语法）</dd>
        <dt>搜索源/目标数据包</dt>
        <dd>搜索源数据包还是目标数据包，或两者都搜索。必须至少选择一项。</dd>
        <dt>搜索原始/重新组装的数据包</dt>
        <dd>搜索原始数据包还是重新组装的数据包</dd>
        <dt>与角色共享</dt>
        <dd>可以查看结果的角色。</dd>
        <dt>用户</dt>
        <dd>要添加到数据包搜索任务的用户的逗号分隔列表，这些用户可以查看结果。</dd>
        <dt>循环</dt>
        <dd>
          要持续搜索新会话而不是只搜索一次，请在“持续监视”选项卡上创建循环搜寻。
        </dd>
        <dt>产生检测</dt>
        <dd>
          为每个匹配的会话产生一条检测，使用给定的名称、严重性和其他设置。
          在数据库升级后显示，开启或更改需要 <code>detectionsCreateRoles</code> 中的一个角色（默认 arkimeAdmin）。
        </dd>
      </dl>
      <p>
        数据包搜索任务创建之后，会被添加到<strong>数据包搜索任务队列</strong>。数据包搜索任务一次运行一个，
        并且可以暂停，以便运行另一个数据包搜索任务。数据包搜索任务完成后，会被添加到
        <strong>数据包搜索任务历史记录</strong>。在这里，您可以打开与数据包搜索任务匹配的会话、
        在您选择的时间范围上重新运行它（<v-icon icon="mdi-refresh" />）或在其原始时间范围上重复运行它（<v-icon icon="mdi-repeat" />）、
        更改其描述和共享对象，或将其从历史记录中删除。
        您也可以取消数据包搜索任务。这只会停止数据包搜索，并将该数据包搜索任务移到数据包搜索任务历史记录中。
      </p>
      <p>
        数据包搜索任务会在会话匹配时为其添加 <code>huntName</code> 和 <code>huntId</code> 字段。
        您可以随时在会话搜索栏中搜索这些字段。
        从历史记录中删除数据包搜索任务不会从会话中移除这些字段。如果有匹配项并且您拥有移除权限，
        可以点击 <v-icon icon="mdi-close" /> 按钮来移除这些字段。
      </p>
      <p>
        <strong>说明：</strong>普通用户只能查看/暂停/删除自己的数据包搜索任务（以及查看与其共享的数据包搜索任务的结果），而管理员可以查看/暂停/删除所有数据包搜索任务。<br>
        <strong>警告：</strong>如果搜索的会话很多，数据包搜索会花费很长时间，并可能拖慢查看器。
        如果用户尝试搜索超过 100,000 个会话，系统会发出提醒。
        普通用户最多只能搜索 1,000,000 个会话，管理员最多只能搜索 10,000,000 个会话（这些值可以在配置中覆盖）。
      </p>
      <h6 id="periodicQueries">
        <v-icon icon="mdi-autorenew" />&nbsp;
        持续监视
      </h6>
      <p>
        “持续监视”选项卡列出各个监视项：检查会话字段的周期性查询（ <v-icon icon="mdi-database-refresh" /> ），
        以及还会搜索数据包内容的循环搜寻（ <v-icon icon="mdi-eye-refresh" /> ）。
        “新建监视”会询问要创建哪一种。展开监视项即可更改它。
        <br>
        循环搜寻从为其选择的开始时间开始，每隔几分钟持续搜索与其表达式匹配的新会话。
        它比当前时间滞后几分钟运行。两次查找之间它会等待（ <v-icon icon="mdi-timer-sand" /> ），
        并一直运行，直到被暂停或停止。已停止的循环搜寻会移到“搜索一次”选项卡上的数据包搜索任务历史记录中。
        <br>
        周期性查询可以为匹配的会话添加标签，或添加标签并将其发送到另一个集群，
        可以为每个匹配的会话产生一条检测（需要 <code>detectionsCreateRoles</code> 中的一个角色，默认 arkimeAdmin），
        还可以通知通知器。查询针对延迟 90 秒的会话运行，
        以确保该会话的所有更新都已完成。
      </p>

      <template v-if="!$constants.DISABLE_DETECTIONS_UI">
        <hr>

        <!-- DETECTIONS -->
        <h3 id="detections">
          <v-icon icon="mdi-shield-alert-outline" />&nbsp;
          检测
        </h3>
        <p>
          检测页面列出由规则文件、脚本、插件、数据包搜索任务和周期性查询产生的检测记录。
          一条记录是一条规则的一次检测；在记录仍处于打开状态时重复出现只会增加其计数，而不会创建新记录。
          该页面搜索在搜索栏中选择的时间范围。
          要开启检测、使用示例规则或编写自己的规则，请参阅 <a href="https://arkime.com/detections">arkime.com/detections</a>。
        </p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>搜索</dt>
          <dd>
            针对记录的表达式，例如 <code>severity &gt;= medium &amp;&amp; ip == 10.0.0.0/8</code>。
            输入时会自动补全字段，<v-icon icon="mdi-arrow-expand" /> 会打开更大的编辑器。
            初始值为 <code>status != archived</code>，因此已归档的记录被隐藏；清空它即可查看所有记录。
          </dd>
          <dt>严重性</dt>
          <dd>
            高、中、低和信息的计数。点击其中一个即可将其添加到搜索中，例如 <code>severity == high</code>。
          </dd>
          <dt>记录 / 按规则</dt>
          <dd>
            记录列出每条记录。按规则将记录按规则分组，并显示记录数和总计数；
            点击某条规则即可查看其记录，点击列标题可按该列排序。
          </dd>
          <dt>详细信息</dt>
          <dd>
            展开一条记录可查看其规则、规则定义、规则集、类别、参考、漏洞、MITRE ATT&amp;CK 技术、
            范围、标识符、Community ID、证据和分诊历史。
            “查看会话”会在产生该检测的会话上打开会话页面，旁边的数字是会话数量。
          </dd>
          <dt>分诊</dt>
          <dd>
            选择记录后可将其升级、标记为需调优、归档或标记为新，并可附加评论。
            分诊由所有人共享，需要 <code>detectionsTriageRoles</code> 中的一个角色（默认 arkimeAdmin）。
          </dd>
        </dl>
        <p>
          数据包搜索任务和周期性查询也可以产生检测，规则为 <code>hunt.&lt;id&gt;</code> 或 <code>query.&lt;id&gt;</code>。
          检测的日期为会话发生的时间，删除数据包搜索任务或查询后检测仍会保留。
        </p>
        <p>
          带有检测的会话具有 <code>detection.id</code>、<code>detection.rule</code> 和
          <code>detection.severity</code> 字段，Arkime 页面上的检测仪表板会以图表显示它们。
        </p>
        <p>
          检测菜单上的提示点表示自用户上次打开此页面以来有新的检测，颜色为其中最高严重性的颜色。
          显示它的最低严重性在设置的检测提示点中设置，默认为中。
        </p>
      </template>

      <hr>

      <!-- FEATHERPRINT -->
      <h3 id="featherprint">
        <v-icon icon="mdi-fingerprint" />&nbsp;
        Featherprint
      </h3>
      <p>
        Featherprint 是被动式设备指纹识别。它利用 Arkime 已经捕获的 ARP、DHCP、DNS/mDNS、NBNS 和 SSDP
        元数据，为每个 IP 建立一条记录：设备的 MAC 地址（以及先前的 MAC）、主机名、通告的服务、
        DHCP 和 SSDP 属性、首次和最后发现时间，以及分类（printer、chromecast、windows_pc 等）。
        查看器会为您的管理员配置的子网持续更新这些记录，记录变更历史，
        并针对新设备或发生变化的设备产生<a href="help#detections">检测</a>。
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-format-list-bulleted" /> 跟踪的 IP</dt>
        <dd>
          受监视子网中的设备，及其 IP、MAC、名称、分类和最后发现时间。
          可按 IP、MAC、名称、分类或 DHCP 厂商筛选，点击表头可排序，
          展开某一行可查看设备的详情和变更历史。
          点击 IP、MAC 或名称可打开其<a href="help#valueMenu">值菜单</a>。
          如果未配置子网，此列表为空。
          设备超过 10,000 台时，只列出最近发现的 10,000 台，页面上会有相应说明。
        </dd>
        <dt><v-icon icon="mdi-magnify" /> 查询</dt>
        <dd>
          根据您所选时间范围（15 分钟到 30 天）内的会话，按需对任意 IP 进行指纹识别。
          IP 会被重新分配，因此它先读取最新的会话，并在该 IP 最后一次属于另一台设备的 MAC 处停止；那台设备显示为“先前的设备”。
          与当前 MAC 同时响应该 IP 的 MAC（例如 ARP 欺骗）显示为“冲突的设备”，且不会使读取停止；ARP 和 DHCP 的 MAC 只与同类比较，因为网桥或代理 ARP 可能让一台设备显示两个 MAC。
          查询不会被保存，也不会发出告警。
          每个 IP 的<a href="help#valueMenu">值菜单</a>中都有一个“Featherprint 查询”项，可打开此功能。
        </dd>
        <dt><v-icon icon="mdi-shield-alert-outline" /> 检测</dt>
        <dd>
          打开检测页面，显示 Featherprint 的未处理检测。
          新设备或发生变化的设备，例如新的 IP 或 MAC，或者 MAC、名称或服务发生了变化，会在显示该变化的最新会话上产生一条检测，
          每种变化都有对应的规则，例如 <code>featherprint.changeMac</code>。
          像其他检测一样在那里进行分诊即可；“来源”为“Featherprint”的小标签可找到所有这些检测。
        </dd>
      </dl>
      <p>
        “刷新间隔”会按定时器重新加载页面，
        将鼠标悬停在 <v-icon icon="mdi-progress-clock" /> 上可查看后台扫描的进度。“跟踪的 IP”需要将数据库升级到版本 89，其检测需要版本 92；“查询”无需任何一项升级即可使用。
        有关其配置方式，请参阅 <a href="help#featherprintadmin">Featherprint 管理</a>。
      </p>

      <hr>

      <!-- FILES -->
      <h3 id="files">
        <v-icon icon="mdi-file-multiple-outline" />&nbsp;
        文件
      </h3>
      <p>
        “文件”页面以表格形式显示已写入的 PCAP 文件。
        默认情况下，它显示文件编号、节点、名称、文件是否已锁定、首次日期和文件大小。
        使用列菜单可添加更多列，例如最后日期、数据包、会话、编码和压缩。
        可按名称搜索文件。
      </p>

      <hr>

      <!-- STATS -->
      <h3 id="stats">
        <v-icon icon="mdi-chart-line" />&nbsp;
        统计
      </h3>
      <p>
        有多个选项卡包含关于您的捕获节点和数据库的统计信息，下面逐一列出。
        数据库选项卡取决于您的集群使用哪种数据库。
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-chart-areaspline" />&nbsp;
          捕获图表
        </h6>
        <p>
          “捕获图表”选项卡显示实时图表，展示捕获节点正在做什么。
          较大的值会以逐渐加深的颜色叠加绘制。
          将鼠标悬停在图表上，可查看每个捕获节点在任一特定时间捕获的内容。
        </p>
        <p>
          <strong>提示：</strong>
          这些图表宽 1440 像素（以 10 秒为间隔的 4 小时数据）。
          请将浏览器窗口至少扩大到 1500 像素宽以获得最佳观看效果，否则会出现水平滚动条（呃）。
        </p>
        <p>
          “捕获重启”会在每次捕获节点启动的时刻在图表上绘制一条虚线，将鼠标悬停在虚线上可查看时间。
          “捕获统计”选项卡上也有此选项，适用于展开表格中某一行时显示的图表。
        </p>
        <h6>
          <v-icon icon="mdi-speedometer" />&nbsp;
          捕获统计
        </h6>
        <p>
          “捕获统计”选项卡显示每个捕获节点的信息，
          可以是由节点卡片组成的仪表板（<v-icon icon="mdi-view-dashboard-outline" />），也可以是表格（<v-icon icon="mdi-table" />）。
          在表格中，使用列配置下拉菜单可更改显示哪些列。
        </p>
        <dl class="dl-horizontal">
          <dt>节点</dt>
          <dd>捕获节点的名称</dd>
          <dt>时间</dt>
          <dd>捕获节点报告的时间</dd>
          <dt>会话</dt>
          <dd>当前在内存中监视的会话数</dd>
          <dt>可用空间</dt>
          <dd>所有已配置磁盘上的可用空间</dd>
          <dt>CPU</dt>
          <dd>Arkime 正在使用的 CPU 百分比</dd>
          <dt>内存</dt>
          <dd>Arkime 正在使用的内存量</dd>
          <dt>数据包队列</dt>
          <dd>等待处理的数据包数</dd>
          <dt>磁盘队列</dt>
          <dd>等待写入磁盘的数据块数</dd>
          <dt>ES 队列</dt>
          <dd>等待发送的数据库请求数</dd>
          <dt>数据包/秒</dt>
          <dd>每秒收到的、未损坏且我们尝试加入 packetQ 的数据包数</dd>
          <dt>字节/秒</dt>
          <dd>每秒收到的、未损坏且我们尝试加入 packetQ 的所有数据包的大小</dd>
          <dt>会话/秒</dt>
          <dd>每秒发送到数据库的会话数</dd>
          <dt>丢失数据包/秒</dt>
          <dd>每秒由操作系统或网卡报告的丢弃数据包数（Arkime 根本看不到这些数据包）</dd>
          <dt>位/秒</dt>
          <dd>与“字节/秒”相同，但以每秒位数表示</dd>
          <dt>写入字节/秒</dt>
          <dd>每秒 Arkime 将要写入磁盘的所有数据包的大小</dd>
          <dt>未写入字节/秒</dt>
          <dd>每秒 Arkime 不会写入磁盘但我们已处理的所有数据包的大小</dd>
          <dt>活动 TCP/UDP/ICMP/SCTP/ESP 会话</dt>
          <dd>Arkime 当前正在监视的每种协议的会话数</dd>
          <dt>已用空间</dt>
          <dd>所有已配置磁盘上的已用空间</dd>
          <dt>ES 健康响应毫秒</dt>
          <dd>数据库健康检查所用的时间</dd>
          <dt>关闭队列</dt>
          <dd>已收到 FIN、Arkime 正在等待确认是否真正关闭的 TCP 会话数</dd>
          <dt>等待队列</dt>
          <dd>已准备好写入、但正在等待某个异步请求（wise、插件）完成的会话数</dd>
          <dt>活动片段</dt>
          <dd>正在等待其余 IP 分片到达的数据包数</dd>
          <dt>丢失片段/秒</dt>
          <dd>因分片过载或超时而丢弃的数据包数</dd>
          <dt>总丢失/秒</dt>
          <dd>输入丢弃和过载指标之和</dd>
          <dt>ES 会话字节/秒</dt>
          <dd>每秒发送到数据库的会话文档的大小</dd>
          <dt>过载丢失/秒</dt>
          <dd>因没有空闲的数据包队列可处理而丢弃的数据包数</dd>
          <dt>重复丢失/秒</dt>
          <dd>每秒丢弃的重复数据包数</dd>
          <dt>ES 丢失/秒</dt>
          <dd>每秒因队列溢出而丢弃的数据库请求数</dd>
          <dt>ES 会话大小/秒</dt>
          <dd>发送到数据库的会话文档的平均大小</dd>
          <dt>保留</dt>
          <dd>该节点最旧的 PCAP 可以追溯到多久以前</dd>
          <dt>开始时间 / 运行时间</dt>
          <dd>捕获进程的启动时间，以及它已运行了多久</dd>
          <dt>Arkime 版本</dt>
          <dd>捕获节点正在运行的 Arkime 版本</dd>
        </dl>
        <p>
          <em>
            <strong>提示：</strong>
            点击 <v-icon icon="mdi-plus" /> 按钮可显示与表格信息相关的图表。
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-server" />&nbsp;
          ES 节点
        </h6>
        <p>
          “ES 节点”选项卡以仪表板或表格的形式显示每个 OpenSearch/Elasticsearch 节点的信息。
          在表格中，使用列配置下拉菜单可更改显示哪些列。
          <code>dbAdmin</code> 可以使用行菜单，将某个节点或其 IP 从分片分配中排除或重新包含。
        </p>
        <dl class="dl-horizontal">
          <dt>名称</dt>
          <dd>ES 节点的名称</dd>
          <dt>文档</dt>
          <dd>此节点已摄取的文档总数</dd>
          <dt>已用磁盘</dt>
          <dd>OpenSearch/Elasticsearch 存储已使用的磁盘空间</dd>
          <dt>可用磁盘</dt>
          <dd>OpenSearch/Elasticsearch 存储可用的磁盘空间</dd>
          <dt>堆大小</dt>
          <dd>已使用的 JVM 堆（以字节为单位）</dd>
          <dt>系统负载</dt>
          <dd>当前计算出的系统平均负载</dd>
          <dt>CPU</dt>
          <dd>CPU 使用率（百分比）</dd>
          <dt>读取/秒</dt>
          <dd>每秒从 OpenSearch/Elasticsearch 使用的所有设备读取的字节数</dd>
          <dt>写入/秒</dt>
          <dd>每秒向 OpenSearch/Elasticsearch 使用的所有设备写入的字节数</dd>
          <dt>搜索/秒</dt>
          <dd>当前每秒的查询阶段操作数</dd>
          <dt>滚动/秒</dt>
          <dd>每秒的滚动 (scroll) 操作数</dd>
          <dt>IP</dt>
          <dd>节点的 IP</dd>
          <dt>已排除IP</dt>
          <dd>该节点当前是否按 IP 被排除</dd>
          <dt>已排除节点</dt>
          <dd>该节点当前是否按节点名称被排除</dd>
          <dt>非堆大小</dt>
          <dd>正在使用的非堆内存</dd>
          <dt>搜索时间</dt>
          <dd>搜索所花费的时间</dd>
          <dt>写入任务</dt>
          <dd>已完成和已拒绝的写入任务，以及写入队列的上限</dd>
          <dt>热/温 &amp; 区域</dt>
          <dd>节点的 hot/warm 和 zone 属性</dd>
          <dt>分片 &amp; 分段</dt>
          <dd>节点上的分片数和分段数</dd>
          <dt>运行时间 &amp; 版本</dt>
          <dd>节点已运行了多久，以及它的版本</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-database" />&nbsp;
          ES 索引
        </h6>
        <p>
          “ES 索引”选项卡显示一个表格，其中包含每个 OpenSearch/Elasticsearch 索引的信息。
          请使用列配置下拉菜单更改显示哪些字段。
          <code>dbAdmin</code> 可以使用行菜单删除（需要数据移除权限）、优化、关闭或打开以及收缩索引。
        </p>
        <dl class="dl-horizontal">
          <dt>名称</dt>
          <dd>索引的名称</dd>
          <dt>文档数</dt>
          <dd>索引中的文档数</dd>
          <dt>磁盘大小</dt>
          <dd>此索引的 OpenSearch/Elasticsearch 存储大小</dd>
          <dt>分片</dt>
          <dd>为此索引创建的分片数</dd>
          <dt>分段数</dt>
          <dd>此索引的分段数</dd>
          <dt>副本</dt>
          <dd>此索引中主分片的副本数</dd>
          <dt>内存</dt>
          <dd>此索引使用了多少内存</dd>
          <dt>健康状态</dt>
          <dd>索引的健康状态（green、yellow 或 red）</dd>
          <dt>状态</dt>
          <dd>索引是打开还是关闭</dd>
          <dt>创建日期</dt>
          <dd>索引的创建时间</dd>
          <dt>当前查询阶段操作数</dt>
          <dd>索引的主分片上当前正在运行的搜索</dd>
          <dt>UUID</dt>
          <dd>索引的内部 UUID</dd>
          <dt>热/温</dt>
          <dd>索引位于 hot 节点还是 warm 节点上</dd>
          <dt>每节点分片数</dt>
          <dd>一个节点上允许存在的该索引分片的最大数量</dd>
          <dt>ES 版本</dt>
          <dd>创建该索引时使用的版本</dd>
          <dt>每文档磁盘占用</dt>
          <dd>每个文档平均使用的磁盘空间</dd>
          <dt>编解码器</dt>
          <dd>索引的压缩编解码器</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-format-list-checks" />&nbsp;
          ES 任务
        </h6>
        <p>
          “ES 任务”选项卡显示一个表格，其中包含每个 OpenSearch/Elasticsearch 任务的信息。
          请使用列配置下拉菜单更改显示哪些字段。
        </p>
        <p>
          当会话存储在 OpenSearch/Elasticsearch 中时，此选项卡还可以显示此查看器启动以来完成的最近 100 个或最慢的 25 个会话搜索。
          “已用时间”是查看器等待的时间，“ES 时间”是 OpenSearch/Elasticsearch 报告的搜索耗时。
          获取大型搜索后续页面的请求只有在属于最慢之列或失败时才会列出。
          只有 <code>dbAdmin</code> 能看到搜索的文本和错误。
          查看器在后台运行的搜索会以括号中的名称作为用户，例如 <code>(hunt:userid)</code>、定期查询的 <code>(cron:userid)</code> 或 <code>(featherprint)</code>。
        </p>
        <dl class="dl-horizontal">
          <dt>操作</dt>
          <dd>任务正在执行的操作</dd>
          <dt>描述</dt>
          <dd>关于正在执行的操作的更多详细信息</dd>
          <dt>开始时间</dt>
          <dd>任务启动的时间（任务完成后会从此列表中移除）</dd>
          <dt>运行时间</dt>
          <dd>任务已花费的时间</dd>
          <dt>子任务</dt>
          <dd>与此任务关联的子任务数</dd>
          <dt>用户</dt>
          <dd>启动该任务的 Arkime 用户</dd>
          <dt>可取消</dt>
          <dd>该任务是否可以停止</dd>
          <dt>ID</dt>
          <dd>任务 ID</dd>
          <dt>类型</dt>
          <dd>任务的类型</dd>
        </dl>
        <p>
          <em>
            <strong>提示：</strong>
            <code>dbAdmin</code> 可以点击
            <v-icon icon="mdi-delete" /> 按钮取消某个任务，或用“取消所有任务”取消所有可取消的任务。
            当您运行的查询耗时超出预期时，这很有用。
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-sitemap" />&nbsp;
          ES 分片
        </h6>
        <p>
          “ES 分片”选项卡显示一个包含 ES 索引和节点的矩阵。
          每个单元格表示该索引在该节点上拥有的分片数。
          <span class="arkime-badge arkime-badge--grey">灰色</span>表示它是副本分片，
          <span
            class="arkime-badge"
            :style="{backgroundColor: 'rgb(var(--v-theme-primary))', color: 'rgb(var(--v-theme-button-fg))'}">另一种颜色</span>表示它是主分片。
          将鼠标悬停在单元格上可获取更多信息。
          <code>dbAdmin</code> 可以查看某个分片未被分配的原因说明，或删除未分配的分片。
        </p>
        <h6>
          <v-icon icon="mdi-lifebuoy" />&nbsp;
          ES 恢复
        </h6>
        <p>
          “ES 恢复”选项卡显示一个表格，其中包含每个 OpenSearch/Elasticsearch 索引恢复的信息。
          默认情况下，它只显示仍在等待恢复的索引的信息。
          它是 OpenSearch/Elasticsearch 的 <code>/_cat/recovery</code> API 的一个简单视图。
        </p>
        <dl class="dl-horizontal">
          <dt>索引</dt>
          <dd>索引名称</dd>
          <dt>分片</dt>
          <dd>分片编号</dd>
          <dt>时间</dt>
          <dd>恢复时间</dd>
          <dt>类型</dt>
          <dd>恢复类型</dd>
          <dt>阶段</dt>
          <dd>恢复阶段</dd>
          <dt>源主机</dt>
          <dd>源主机</dd>
          <dt>源节点</dt>
          <dd>源节点名称</dd>
          <dt>目标主机</dt>
          <dd>目标主机</dd>
          <dt>目标节点</dt>
          <dd>目标节点名称</dd>
          <dt>文件</dt>
          <dd>要恢复的文件数</dd>
          <dt>已恢复文件</dt>
          <dd>已恢复的文件</dd>
          <dt>文件 %</dt>
          <dd>已恢复文件的百分比</dd>
          <dt>总文件</dt>
          <dd>文件总数</dd>
          <dt>字节</dt>
          <dd>要恢复的字节数</dd>
          <dt>已恢复字节</dt>
          <dd>已恢复的字节</dd>
          <dt>字节 %</dt>
          <dd>已恢复字节的百分比</dd>
          <dt>总字节</dt>
          <dd>字节总数</dd>
          <dt>事务日志操作</dt>
          <dd>要恢复的事务日志操作数</dd>
          <dt>已恢复事务日志操作</dt>
          <dd>已恢复的事务日志操作</dd>
          <dt>事务日志操作 %</dt>
          <dd>已恢复事务日志操作的百分比</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-database" />&nbsp;
          Arkstore, ClickHouse, PostgreSQL &amp; SQLite
        </h6>
        <p>
          当会话存储在 arkstore 中时，“AS 统计”选项卡会显示其磁盘占用、查看器的内存和搜索，
          以及每个缓存的使用量和命中率。每个查看器都有自己的内存、搜索和缓存。
          “AS 索引”选项卡会显示每个索引的会话数、大小和时间范围，“AS 查询”选项卡会显示正在运行和排队的搜索。
          <code>dbAdmin</code> 可以终止搜索，以及删除（需要数据移除权限）索引。
        </p>
        <p>
          当会话存储在 ClickHouse 中时，“CH 查询”和“CH 分区”选项卡会显示正在运行的查询，
          以及每个分区的大小、行数和内存。
          当集群数据库或用户数据库是 PostgreSQL 时，“PG 查询”和“PG 表”选项卡会针对其查询和表显示同样的信息。
          <code>dbAdmin</code> 可以终止查询、优化或删除（需要数据移除权限）分区，以及对表执行 vacuum。
        </p>
        <p>
          “AS 查询”和“CH 查询”选项卡可以显示正在运行的查询，或此查看器启动以来完成的最近 100 个或最慢的 25 个查询。
          只有 <code>dbAdmin</code> 能看到查询的文本和错误。
          查看器在后台运行的搜索会以括号中的名称作为用户，例如 <code>(hunt:userid)</code>、定期查询的 <code>(cron:userid)</code> 或 <code>(featherprint)</code>。
        </p>
        <p>
          当集群数据库或用户数据库是 SQLite 时，“SQLite”选项卡会显示每个文件的大小、其磁盘的剩余空间，
          以及每个表的行数和大小。表最多每分钟统计一次，大型数据库的统计间隔更长。
        </p>
      </div>

      <hr>

      <!-- HISTORY -->
      <h3 id="history">
        <v-icon icon="mdi-history" />&nbsp;
        历史记录
      </h3>
      <p>
        “历史记录”页面用于查看 Arkime 的操作和查询。
        它既可以作为用户自己的历史记录，也可以供管理员用于审计。
        非管理员用户只能查看自己的操作。
        管理员用户可以查看所有用户的操作。
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-magnify" /> 搜索</dt>
        <dd>
          不含 <code>==</code>、<code>!=</code>、<code>&lt;</code> 或 <code>&gt;</code> 的纯文本，
          会查找表达式、用户、API 或视图中包含该文本的历史记录项。
          其他输入都是历史字段的表达式，例如
          <code>api == /api/sessions &amp;&amp; query.time &gt; 1000</code> 或 <code>records.filtered == 0</code>。
          字段有 <code>user</code>, <code>api</code>, <code>method</code>, <code>page</code>,
          <code>expression</code>, <code>view</code>, <code>view.expression</code>, <code>query</code>,
          <code>range</code>（秒）、<code>query.time</code>（毫秒）、<code>records.returned</code>、
          <code>records.filtered</code> 和 <code>records.total</code>；管理员还可以搜索 <code>forced.expression</code>。
          可以用 <code>&amp;&amp;</code>、<code>||</code>、<code>!</code> 和括号组合，
          并使用 <code>*</code> 和 <code>?</code> 通配符、<code>[GET,POST]</code> 这样的列表、<code>/regex/</code> 和 <code>EXISTS!</code> 进行匹配；
          在表达式、视图和查询字段上，<code>*text*</code> 不区分大小写。
          输入时会自动补全字段和值，<v-icon icon="mdi-arrow-expand" /> 会打开更大的编辑器。
        </dd>
        <dt><v-icon icon="mdi-clock-outline" /> 时间范围</dt>
        <dd>使用搜索栏下方的时间控件，按时间范围筛选历史记录。</dd>
        <dt><v-icon icon="mdi-account-circle" /> 全部 / 我的</dt>
        <dd>管理员可以在查看所有人的历史记录和仅查看自己的历史记录之间切换。包含 <code>user ==</code> 或 <code>user !=</code> 的搜索会自行选择用户，因此此时该按钮不可用。</dd>
        <dt><v-icon icon="mdi-sort" /> 排序</dt>
        <dd>点击任意列标题可对历史记录排序。</dd>
        <dt><v-icon icon="mdi-plus" /> 展开</dt>
        <dd>显示有关某个历史记录项的更多信息。</dd>
        <dt><v-icon icon="mdi-folder-open" /> 打开</dt>
        <dd>
          “转到”该历史记录项，打开发出该操作/查询的页面。
          这仅适用于应用程序内页面发出的主要 GET 请求。
        </dd>
        <dt><v-icon icon="mdi-trash-can-outline" /> 删除</dt>
        <dd>拥有数据移除权限的管理员可以删除历史记录项。</dd>
      </dl>

      <hr>

      <!-- UPLOAD -->
      <h3 id="upload">
        <v-icon icon="mdi-tray-arrow-up" />&nbsp;
        上传
      </h3>
      <p>
        “上传”页面用于上传 PCAP 文件供 Arkime 处理，还可以为其会话添加可选的逗号分隔标签。
        只有在您的管理员配置了 <code>uploadCommand</code> 并且您拥有
        <code>uploadRoles</code> 中的某个角色（默认是 arkimeUser）时，它才会显示。
      </p>

      <hr>

      <!-- SETTINGS -->
      <h3 id="settings">
        <v-icon icon="mdi-cog" />&nbsp;
        设置
      </h3>
      <p>
        “设置”页面用于管理基于用户的常规设置，并分为不同的选项卡。
        管理员可以更新任何用户的设置。
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-cog" />&nbsp;
          常规
        </h6>
        <div>
          在这里，用户可以：
          <ul>
            <li>管理时区格式（本地、本地 + 时区或 UTC）以及是否显示毫秒</li>
            <li>设置起始页面（Arkime、会话或检测）</li>
            <li>设置在检测菜单上显示提示点的最低严重性 (高、中、低、信息或关闭)</li>
            <li>设置首先打开哪个会话详情选项卡（详情、数据包、Shark 或最近使用的那个）</li>
            <li>设置默认的会话详情数据包格式</li>
            <li>设置默认返回的数据包数量</li>
            <li>设置默认显示还是隐藏数据包信息（时间戳）</li>
            <li>管理是否在“会话”页面加载时发出查询</li>
            <li>设置默认的会话表排序方式</li>
            <li>设置默认的 SPI 图字段</li>
            <li>设置默认的连接源字段和目标字段，供 SPI 图的连接类图表使用</li>
            <li>选取最多 4 个时间线数据筛选器，即时间线图和 SPI 图提供的指标</li>
            <li>从会话中隐藏标签</li>
          </ul>
        </div>
        <h6>
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Arkime 仪表板
        </h6>
        <p>
          在这里，用户可以对自己创建的或与其共享的<a href="help#arkime">仪表板</a>进行重命名、共享、
          重新排列其小部件、设为默认以及删除。
          小部件本身在 Arkime 页面上编辑。
        </p>
        <h6>
          <v-icon icon="mdi-view-column" />&nbsp;
          列布局、信息字段布局 &amp; SPI 视图布局
        </h6>
        <p>
          在这里，用户可以编辑、共享和删除自己保存的会话表列布局、
          “信息”列字段布局和 SPI 视图字段布局，包括字段顺序（对于列布局，还包括排序）。
        </p>
        <h6>
          <v-icon icon="mdi-chart-bar" />&nbsp;
          SPI 图表
        </h6>
        <p>
          在这里，用户可以打开、编辑、共享和删除<a href="help#savedGraphs">在“SPI 图”页面上保存的图表</a>。
        </p>
        <h6>
          <v-icon icon="mdi-brush" />&nbsp;
          主题
        </h6>
        <p>
          在这里，用户可以从多个预定义的用户界面主题中进行选择，并选择一个徽标。
          主题保存到您的帐户，并应用于所有 Arkime 应用。
          如果富有冒险精神，甚至有点爱冒险，还可以创建自己的自定义主题并共享它。
          <br>
          <em>
            <strong>注意：</strong>
            请谨慎使用此功能，它很容易让 UI 变得完全无法使用。
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-lock" />&nbsp;
          密码
        </h6>
        <p>
          在这里，用户可以更新自己的密码。
        </p>
        <h6>
          <v-icon icon="mdi-two-factor-authentication" />&nbsp;
          双因素认证
        </h6>
        <p>
          在这里，管理员可以用验证器应用扫描二维码，为自己的帐户开启双因素认证，
          或使用验证码将其关闭。
        </p>
        <h6>
          <v-icon icon="mdi-eye" />&nbsp;
          视图
        </h6>
        <p>
          在这里，用户可以管理已保存的视图：更新、删除、复制、共享，或将其转移给另一个用户。
          用户也可以在此部分创建新视图。
          有关更多信息，请参阅<a
            href="help#views"
            class="no-decoration">视图</a>章节。
        </p>
        <h6>
          <v-icon icon="mdi-format-list-bulleted" />&nbsp;
          快捷方式
        </h6>
        <p>
          在这里，用户可以创建、更新和删除快捷方式。
          快捷方式是可在搜索查询中使用的 IP、字符串或数字列表。
          例如，创建一个 IP 列表，并在查询表达式中使用它们：
          <code>ip.src == $MY_IPS</code>。
          用户可以列出每个用户的 userId，与特定用户共享快捷方式。
          用户也可以通过共享给角色，
          与多个用户共享快捷方式。例如，与“arkimeUser”角色共享，
          会将该快捷方式共享给任何有权访问 Arkime 的用户。
          <br>
          <strong>提示：</strong>在搜索表达式中使用 <code>$</code>
          可自动补全快捷方式。
          <br>
          <strong>注意：</strong>如果您的集群配置了 usersElasticsearch
          和 cronQueries，快捷方式将在各集群之间同步，
          并可在所有有权访问该 usersElasticsearch 的集群上使用。
          <a
            href="https://arkime.com/settings#userselasticsearch"
            class="no-decoration">
            有关更多信息，请参阅设置。
          </a>
          快捷方式同步到所有集群最多可能需要一分钟。
        </p>
        <h6>
          <v-icon icon="mdi-bell" />&nbsp;
          通知器
        </h6>
        <p>
          在这里，<strong>管理员</strong>用户可以创建、更新、测试、共享和删除通知器。
          可用的通知器有 Slack、Microsoft Teams、Email、Twilio、Pushover、Syslog 和 SNMP。
          通知器可用于提醒用户周期性查询找到了匹配的会话，或数据包搜索任务有了匹配项。
          如果有<strong>新的</strong>匹配项，通知器每 <strong>10</strong> 分钟提醒一次。
        </p>
      </div>

      <hr>

      <!-- ADMIN -->
      <h3 id="admin">
        <v-icon icon="mdi-shield-crown-outline" />&nbsp;
        管理
      </h3>
      <p>
        导航栏“系统”菜单中的“管理”部分包含各个管理页面。
        每个页面只对可以使用它的用户列出；如果您一个页面都无法使用，该部分会隐藏。
      </p>
      <div>
        <h6 id="users">
          <v-icon icon="mdi-account-multiple" />&nbsp;
          用户
        </h6>
        <p>
          <code>usersAdmin</code> 可以在“用户”页面上为整个 Arkime 生态系统添加、修改和删除用户与角色。
          Arkime 具有内置角色，用于控制如何访问不同的子系统。
          您也可以创建用户自定义角色，用于共享不同的项目。
          角色支持基本的继承，因此，如果您创建一个“team”角色并为其分配 cont3xtUser 角色，
          那么任何被分配了这个新“team”角色的用户也将拥有“cont3xtUser”角色。
          用户自定义角色可以指定角色分配者，他们可以在“角色”页面上向该角色添加用户或从中移除用户。
        </p>

        <p>系统角色：</p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>superAdmin</dt>
          <dd>拥有所有系统角色。只能由另一个 superAdmin 分配。只有被分配了 superAdmin 的用户才能将 Admin 角色分配给其他用户。</dd>
          <dt>usersAdmin</dt>
          <dd>可以使用“用户”页面添加/修改/删除用户，但 superAdmin 用户除外。被分配了 usersAdmin 的用户可以取消分配 Admin 角色，但不能将其分配给其他用户。</dd>
          <dt>arkimeAdmin</dt>
          <dd>可以执行 Arkime 配置、查看其他 Arkime 用户的数据，并自动获得 arkimeUser 角色。</dd>
          <dt>arkimeUser</dt>
          <dd>可以使用 Arkime 查看器应用</dd>
          <dt>cont3xtAdmin</dt>
          <dd>可以执行 Cont3xt 配置、查看其他 Cont3xt 用户的数据，并自动获得 cont3xtUser 角色。</dd>
          <dt>cont3xtUser</dt>
          <dd>可以使用 Cont3xt 应用</dd>
          <dt>parliamentAdmin</dt>
          <dd>可以执行 Parliament 配置，并自动获得 parliamentUser 角色。</dd>
          <dt>parliamentUser</dt>
          <dd>可以关闭 Parliament 的问题和通知。与其他角色不同，将 Parliament 用作仪表板时不需要设置任何角色</dd>
          <dt>wiseAdmin</dt>
          <dd>可以执行 WISE 配置，并自动获得 wiseUser 角色。</dd>
          <dt>wiseUser</dt>
          <dd>可以使用 WISE UI 进行查询和查看统计信息</dd>
          <dt>dbAdmin</dt>
          <dd>可以使用“数据库”管理页面以及 ES 索引、分片和任务操作。请将它与 arkimeUser 搭配使用，查看器要求具备 arkimeUser 才允许任何人进入。</dd>
          <dt>mcpUser</dt>
          <dd>可以使用 MCP (Model Context Protocol) 端点，同时还需要相应应用自己的用户角色。</dd>
        </dl>

        <p>
          每添加一个用户，您都需要分配默认权限，有时还需要更改这些权限。
          在角色上，每项权限可以是继承、开或关。
        </p>

        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>已启用</dt>
          <dd>此用户/角色是否可以实际使用</dd>
          <dt>Web 界面</dt>
          <dd>此用户是可以使用 Web 界面，还是只能使用 API 调用</dd>
          <dt>Web 身份验证标头</dt>
          <dd>此用户是可以通过 Web 身份验证标头设置进行身份验证，还是只能使用 digest</dd>
          <dt>禁用 Arkime 电子邮件搜索</dt>
          <dd>用户是否可以使用 email.* 搜索条件；他们在打开会话时仍会看到 email 字段，只是无法搜索。</dd>
          <dt>禁用 Arkime 数据移除</dt>
          <dd>用户是否可以移除数据，例如标签</dd>
          <dt>禁用 Arkime 数据包搜索任务</dt>
          <dd>用户是否可以创建新的 Arkime 数据包搜索任务</dd>
          <dt>隐藏 Arkime 统计页面</dt>
          <dd>用户是否可以查看 Arkime 的“统计”选项卡</dd>
          <dt>隐藏 Arkime 文件页面</dt>
          <dd>用户是否可以查看 Arkime 的“文件”页面</dd>
          <dt>隐藏 Arkime 检测</dt>
          <dd>用户是否可以查看“检测”页面。检测不会按强制表达式过滤</dd>
          <dt>隐藏 Featherprint</dt>
          <dd>用户是否可以查看“Featherprint”页面。Featherprint 设备和告警不会按强制表达式过滤</dd>
          <dt>隐藏 Arkime PCAP</dt>
          <dd>打开会话时，用户是否可以看到 PCAP 部分</dd>
          <dt>禁用 Arkime PCAP 下载</dt>
          <dd>用户是否可以下载 PCAP 文件</dd>
          <dt>强制表达式</dt>
          <dd>一个会静默添加到所有查询中的 Arkime 搜索表达式。可用于限制可以访问哪些会话（例如哪些节点或 IP）。</dd>
          <dt>查询时间限制</dt>
          <dd>限制查询的最大时间窗口</dd>
        </dl>
        <p>
          <code>usersAdmin</code> 还可以查看用户的历史记录、将用户下载为 CSV，以及（同时具有 <code>arkimeAdmin</code> 时）
          更改用户的设置。
          搜索 <code>!role</code> 可查找没有某个角色的用户。
        </p>

        <h6 id="roles">
          <v-icon icon="mdi-account-key" />&nbsp;
          角色
        </h6>
        <p>
          “角色”页面列出您担任角色分配者的用户自定义角色，
          并让您向这些角色添加用户或从中移除用户。
        </p>

        <h6 id="banner">
          <v-icon icon="mdi-bullhorn" />&nbsp;
          横幅
        </h6>
        <p>
          <code>arkimeAdmin</code> 可以在查看器顶部显示一条横幅：一条信息、警告或严重级别的消息，
          可选择带有跑马灯、闪烁或彩虹效果，并可选择设置停止显示的时间。
          “同步到所有应用”（<v-icon icon="mdi-sync" />）会将横幅复制到 Cont3xt、Parliament 和 WISE。
          用户可以关闭横幅，横幅更改后会再次出现。
        </p>

        <h6 id="esadmin">
          <v-icon icon="mdi-database-cog" />&nbsp;
          数据库
        </h6>
        <p>
          <code>dbAdmin</code> 可以在这里更改 OpenSearch/Elasticsearch 集群设置，例如磁盘水位线、分片分配、
          恢复和重新平衡的限制，以及新会话索引的分片数和副本数，
          还可以重试失败的分片、刷新 (flush)、清除缓存或解除集群的洪水 (unflood) 状态。
          仅当集群使用 OpenSearch/Elasticsearch 时才显示。
          <strong>请务必小心</strong>，这些设置会更改整个集群。
        </p>

        <h6 id="featherprintadmin">
          <v-icon icon="mdi-fingerprint" />&nbsp;
          Featherprint
        </h6>
        <p>
          <code>arkimeAdmin</code> 可以在这里查看 <a href="help#featherprint">Featherprint</a> 的设置、默认值和受监视的子网，
          并点击“立即扫描”立即运行后台扫描，而不必等待下一次扫描。
          该页面是只读的：这些设置来自配置文件中的 <code>featherprint*</code> 设置以及
          <code>[featherprint-defaults]</code> 和 <code>[featherprint-subnet]</code> 部分，
          其中列出了要监视的子网以及哪些变化会发出告警。
          扫描只在运行周期性查询 (<code>cronQueries</code>) 的查看器上运行。
          其告警以检测形式产生，<code>detectionsTriageRoles</code> 控制谁可以对其进行分诊。
        </p>

        <h6 id="viewconfig">
          <v-icon icon="mdi-cog-outline" />&nbsp;
          查看配置
        </h6>
        <p>
          显示查看器实际运行时使用的配置，
          包括命令行 <code>-o</code> 覆盖项和来自环境变量的设置，机密信息会被隐藏。
          可按键或值筛选，并可与另一个节点比较以仅查看差异。
          谁可以查看它由 <code>viewConfigMode</code> 设定：superAdmin（默认）、appAdmin (arkimeAdmin) 或 off。
          如果您使用双因素认证，系统会要求您输入验证码。
        </p>
      </div>

      <hr>

      <!-- HOT KEYS -->
      <h3 id="hotkeys">
        <v-icon icon="mdi-keyboard-outline" />&nbsp;
        键盘快捷键
      </h3>
      <p>
        按住 <code>shift</code> 并按下某个键。当您正在输入框中输入时，快捷键不起作用。
        按住 <code>shift</code> 时，猫头鹰、搜索和时间图标会显示它们对应的键。
      </p>
      <p>
        <code>'shift + Q'</code> - 将焦点移到查询栏（或 Featherprint、文件、历史记录和统计页面上的筛选框）
        <br>
        <code>'shift + T'</code> - 打开时间范围选择器
        <br>
        <code>'shift + A'</code> - 跳转到 Arkime 页面
        <br>
        <code>'shift + S'</code> - 跳转到“会话”页面
        <br>
        <code>'shift + V'</code> - 跳转到“SPI 视图”页面
        <br>
        <code>'shift + G'</code> - 跳转到“SPI 图”页面
        <br>
        <code>'shift + C'</code> - 跳转到“SPI 图”中的“连接”图表
        <br>
        <code>'shift + U'</code> - 跳转到“数据包搜索”页面
        <br>
        <code>'shift + I'</code> - 跳转到“统计”页面
        <br>
        <code>'shift + H'</code> - 跳转到此帮助页面
        <br>
        <code>'shift + enter'</code> - 发出搜索/刷新
        <br>
        <code>'esc'</code> - 移除任何输入框的焦点、关闭弹出窗口，并关闭键盘快捷键帮助对话框
        <br>
        <code>'?'</code> - 显示键盘快捷键帮助对话框
      </p>

      <hr>

      <!-- FIELDS -->
      <HelpFields :text="fieldsText">
        <v-icon icon="mdi-format-list-bulleted" />&nbsp;
        字段
      </HelpFields>
    </div> <!-- End of page content -->
  </div> <!-- /help content -->
</template>

<script>
import helpPage from './helpPage.js';

export default {
  name: 'HelpZh',
  mixins: [helpPage],
  data () {
    return {
      // the side nav's text: one for every id in HelpNav.vue
      navTitles: {
        about: '关于',
        links: '链接',
        credits: '致谢',
        navigation: '导航',
        search: '搜索栏',
        searchControls: '控件',
        basic: '基本查询',
        timebounding: '时间范围',
        stringSearch: '字符串',
        ipSearch: 'IP',
        numericSearch: '数值',
        dateSearch: '日期',
        fieldExistsSearch: '字段存在',
        shortcutSearch: '快捷方式',
        examples: '示例',
        arkime: 'Arkime',
        dashboards: '仪表板',
        widgets: '小部件',
        dashboardVariables: '筛选控件',
        sessions: '会话',
        views: '视图',
        actions: '操作',
        visualizations: '可视化',
        sessionsTable: '会话表',
        sessionDetail: '会话详情',
        valueMenu: '值菜单',
        spiview: 'SPI 视图',
        spigraph: 'SPI 图',
        spigraphTypes: '图表类型',
        spigraphSettings: '图表设置',
        savedGraphs: '已保存的图表',
        connections: '连接图',
        hunt: '数据包搜索',
        detections: '检测',
        featherprint: 'Featherprint',
        files: '文件',
        stats: '统计',
        history: '历史记录',
        upload: '上传',
        settings: '设置',
        admin: '管理',
        users: '用户',
        roles: '角色',
        banner: '横幅',
        esadmin: '数据库',
        featherprintadmin: 'Featherprint',
        viewconfig: '查看配置',
        hotkeys: '快捷键',
        fields: '字段'
      },
      // the field list's text (HelpFields.vue)
      fieldsText: {
        name: '名称',
        field: '字段',
        dbField: '数据库字段',
        operators: '运算符',
        dataType: '数据类型',
        what: '说明',
        hideDbFields: '隐藏数据库字段',
        displayDbFields: '显示数据库字段',
        noResults: '没有结果匹配您的搜索',
        // a field's data type
        types: {
          ip: 'ip',
          lotermfield: '小写字符串',
          termfield: '大小写混合字符串',
          uptermfield: '大写字符串',
          integer: '整数',
          seconds: '日期时间'
        }
      },
      // the oldest tshark Arkime takes in each series, as tsharkMinText lists
      // them: keep {version} and {series}
      tsharkText: {
        min: '{series} 系列为 {version} 或更高版本',
        minNewest: '{series} 及更新系列为 {version} 或更高版本'
      }
    };
  }
};
</script>
