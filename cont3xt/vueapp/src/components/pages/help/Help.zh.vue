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
          链接
        </h3>
        <p>
          <a
            class="no-decoration"
            href="https://arkime.com"><v-icon
              icon="mdi-home"
              class="mr-1" />Arkime 主页</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/faq"><v-icon
              icon="mdi-frequently-asked-questions"
              class="mr-1" />常见问题</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/learn"><v-icon
              icon="mdi-book-open-variant"
              class="mr-1" />文档</a> |
          <a
            class="no-decoration"
            href="https://github.com/arkime/arkime"><v-icon
              icon="mdi-github"
              class="mr-1" />GitHub</a> |
          <a
            class="no-decoration"
            href="https://slackinvite.arkime.com/"><v-icon
              icon="mdi-slack"
              class="mr-1" />加入我们的 Slack</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/sponsor"><v-icon
              icon="mdi-heart-outline"
              class="mr-1" />赞助 Arkime</a>
        </p>

        <hr class="w-100 my-4">

        <h3 id="search">
          <v-icon
            icon="mdi-magnify"
            class="me-2" />
          搜索
        </h3>
        <p>
          Cont3xt 的搜索栏让你可以在已配置的
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">集成</a>中搜索指标，
          并在结果中高亮显示特定的模式。
        </p>

        <h4 id="searchModes">
          搜索模式
        </h4>
        <p>
          点击搜索栏中的图标按钮，可在两种模式之间切换：
        </p>
        <ul class="mb-4">
          <li>
            <v-icon icon="mdi-magnify" /> <strong>查询模式</strong> - 在已配置的集成中搜索指标
          </li>
          <li>
            <v-icon icon="mdi-marker" /> <strong>高亮模式</strong> - 设置要在集成结果中高亮显示的模式
          </li>
        </ul>

        <h4 id="queryMode">
          查询模式
        </h4>
        <p>
          输入一个指标（IP 地址、域名、哈希等），然后按 Enter 或点击搜索按钮，即可查询已配置的
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">集成</a>。
          结果会显示在集成卡片和概览面板中。
        </p>

        <h4 id="highlightMode">
          高亮模式
        </h4>
        <p>
          高亮模式让你可以在搜索结果中直观地标记特定的关键字或模式。
          高亮内容以<strong style="background-color: #ff1493; color: white; padding: 2px 4px;">粉色背景</strong>显示，
          并随着你的输入自动更新。
        </p>

        <h5>模式类型</h5>
        <p><strong>普通关键字：</strong></p>
        <ul class="mb-4">
          <li>输入以逗号分隔的关键字：<code>malware,trojan,suspicious</code></li>
          <li>匹配不区分大小写</li>
          <li>正则表达式的特殊字符会自动转义</li>
        </ul>

        <p><strong>正则表达式模式：</strong></p>
        <ul class="mb-4">
          <li>使用 <code>/pattern/flags</code> 格式：<code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li>另一种语法：<code>regex:/pattern/flags</code></li>
          <li>
            常用标志：
            <ul>
              <li><code>g</code> - 全局（查找所有匹配项）</li>
              <li><code>i</code> - 不区分大小写</li>
              <li><code>m</code> - 多行</li>
              <li><code>s</code> - dotAll（. 匹配换行符）</li>
            </ul>
          </li>
          <li><strong>注意：</strong>正则表达式模式内不能使用逗号，因为逗号用于分隔多个模式</li>
        </ul>

        <h5>示例</h5>
        <ul class="mb-4">
          <li><strong>高亮 IP 地址：</strong> <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li><strong>高亮错误：</strong> <code>/ERROR|WARN/i</code></li>
          <li><strong>高亮电子邮件地址：</strong> <code>/[\w._%+-]+@[\w.-]+\.[A-Za-z]{2,}/gi</code></li>
          <li><strong>高亮 CVE ID：</strong> <code>/CVE-\d{4}-\d+/gi</code></li>
          <li><strong>混用关键字和正则表达式：</strong> <code>suspicious,/port \d+/gi</code></li>
        </ul>

        <h5>高亮颜色</h5>
        <ul class="mb-4">
          <li>
            <strong style="background-color: #ff1493; color: white; padding: 2px 4px;">粉色 (#ff1493)</strong>
            - URL 参数高亮（来自搜索栏或 URL）
          </li>
          <li>
            <strong style="background-color: #ffff00; color: black; padding: 2px 4px;">黄色 (#ffff00)</strong>
            - 表格搜索高亮（在某个特定表格内搜索时）
          </li>
        </ul>

        <p>
          <strong>注意：</strong>高亮模式存储在 URL 的 <code>?highlight=</code> 参数中，
          因此可以通过链接分享。
        </p>

        <h4 id="searchOptions">
          搜索选项
        </h4>
        <p>
          搜索栏末尾的操作菜单提供针对当前搜索的选项：
        </p>
        <ul class="mb-4">
          <li><strong>跳过缓存</strong> - 忽略缓存的结果，重新查询各个集成</li>
          <li><strong>跳过子查询</strong> - 只查询你输入的指标，不查询在其结果中发现的指标</li>
          <li><strong>下载报告</strong> - 下载当前结果的报告</li>
          <li><strong>复制分享链接</strong> - 将指向此搜索的链接复制到剪贴板</li>
        </ul>

        <h4 id="views">
          视图
        </h4>
        <p>
          视图是一组已保存的集成选择。
          在左侧的集成面板中选择你要查询的集成，并将它们保存为视图。
          选择某个视图会再次选中这些集成。
          视图可以分享给其他用户和角色，并在
          <a
            class="no-decoration"
            href="settings#views">设置页面</a>上管理。
        </p>

        <h4 id="tags">
          标签
        </h4>
        <p>
          在搜索栏旁边输入的标签会随每次搜索一起保存到
          <a
            class="no-decoration"
            href="history">历史记录</a>中，
          并可在那里进行搜索。
        </p>

        <h4 id="shortcuts">
          键盘快捷键
        </h4>
        <p>
          在任意页面上按 <code>?</code> 可查看键盘快捷键列表。
        </p>

        <hr class="w-100 my-4">

        <h3 id="dateInputs">
          <v-icon
            icon="mdi-calendar"
            class="me-2" />
          日期
        </h3>
        <p>
          搜索栏下方显示的日期字段，
          用于填充
          <a
            @click="openView('linkgroups')"
            class="no-decoration cursor-pointer">链接</a>中的占位符值。
        </p>
        <p>
          支持使用 Splunk 语法的相对日期，
          以及可选的对齐：
        </p>
        <ul class="mb-4">
          <li>
            字符串以加号 (+) 或减号 (-) 开头，
            表示相对于当前时间的偏移量。
          </li>
          <li>
            用一个数字和一个单位来定义时间量。
            支持的时间单位有：
            <ul class="mb-4">
              <li>
                <strong>秒：</strong> s, sec, secs, second, seconds
              </li>
              <li>
                <strong>分钟：</strong> m, min, mins, minute, minutes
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
                <strong>月：</strong> M, mon, mons, month, months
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

        <hr class="w-100 my-4">

        <h3 id="history">
          <v-icon
            icon="mdi-history"
            class="me-2" />
          历史记录
        </h3>
        <p>
          历史记录页面列出已发出的搜索，以及每次搜索的时间、指标、iType、
          标签、视图、结果数量和耗时。
          你可以重复某次搜索，或将其从历史记录中删除。
          管理员可以查看所有用户的历史记录。
        </p>

        <hr class="w-100 my-4">

        <h3 id="stats">
          <v-icon
            icon="mdi-chart-bar"
            class="me-2" />
          统计
        </h3>
        <p>
          统计页面显示每个集成和每种 iType 处理了多少次查询，
          其中有多少次由缓存应答、多少次直接由集成应答，
          有多少次失败，以及近期的平均响应时间。
        </p>
      </div> <!-- /general -->

      <!-- integrations -->
      <div v-if="visibleTab === 'integrations'">
        <h3>
          <v-icon
            icon="mdi-key"
            class="me-2" />
          集成
        </h3>
        <p>
          你必须使用
          <a
            class="no-decoration"
            href="settings#integrations">设置页面</a>
          的集成部分来配置你的集成。
          大多数集成需要 API 密钥（有些还需要更多数据）才能使用。
          集成是按用户配置的，而不是按 Cont3xt 应用配置的。
          因此，<strong>每个用户都必须更新自己的集成设置，应用才能按预期工作。</strong>
          另外，也可以在配置文件 (<code>cont3xt.ini</code>) 中全局设置密钥。
          在这种情况下，该集成会显示为共享账户 (<v-icon icon="mdi-earth" />)。
          不推荐使用这种方法，因为有些集成对 API 请求数量有上限，
          如果用户很多，可能很快就会把配额用完。
        </p>
        <p>
          每个集成都会显示其状态：
        </p>
        <ul class="mb-4">
          <li><v-icon icon="mdi-key-alert-outline" /> <strong>缺少密钥</strong> - 需要凭据，但尚未配置</li>
          <li><v-icon icon="mdi-check-circle" /> <strong>已配置</strong> - 已使用你的凭据配置</li>
          <li><v-icon icon="mdi-earth" /> <strong>共享账户</strong> - 已由管理员全局配置。填写设置即可改用你自己的账户</li>
          <li><v-icon icon="mdi-key-alert" /> <strong>密钥不完整</strong> - 凭据设置只填写了一部分</li>
          <li><v-icon icon="mdi-key-outline" /> <strong>可选密钥</strong> - 无需凭据即可使用，但密钥可能带来更高的限额或更多数据</li>
          <li><v-icon icon="mdi-check" /> <strong>无需密钥</strong> - 可以直接使用</li>
          <li><v-icon icon="mdi-cancel" /> <strong>已停用</strong> - 你已停用此集成</li>
          <li><v-icon icon="mdi-lock" /> <strong>已锁定</strong> - 已被管理员锁定（见下文）</li>
        </ul>
        <p>
          展开某个集成即可填写其设置。
          勾选停用复选框可停用某个集成。
          已停用的集成不会出现在 Cont3xt 主页面的集成面板中，
          并且永远不会为这些集成发出任何 API 请求。
        </p>
        <p>
          “原始编辑”按钮让你可以用 INI 格式一次性编辑所有集成设置。
        </p>
        <p>
          主页 (<v-icon icon="mdi-home" />) 按钮会跳转到该集成的主页
          （如果有的话）。
          这有助于为可能不熟悉该集成的用户提供文档和说明。
        </p>
        <p>
          使用搜索栏可按名称搜索集成。
        </p>
        <p>
          管理员可以在配置文件中锁定 (<v-icon icon="mdi-lock" />) 集成。
          在该集成的配置节下设置 <code>locked = true</code> 即可锁定该集成。
          已锁定的集成使用全局配置的设置（见上文的 <v-icon icon="mdi-earth" />）。
          用户无法更新已锁定的集成。
          之前为已锁定的集成配置的任何设置都会被忽略，改用全局配置。
        </p>
      </div> <!-- /integrations -->

      <!-- overviews -->
      <div v-if="visibleTab === 'overviews'">
        <!-- this page should be updated if the card format section of descriptions.txt is changed -->
        <h3>
          <v-icon
            class="me-2"
            icon="mdi-file" />
          概览
        </h3>

        <p>概览让你可以在一个地方看到所有你最关注的字段！</p>

        <p>
          你可以使用系统提供的默认概览，也可以<a
            class="no-decoration"
            href="settings#overviews">创建自己的概览</a>！
        </p>

        <p>执行搜索时，卡片面板中首先显示的是为该 <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />itype</span> 选定的默认概览。</p>

        <p>
          要更改你的 <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />itype</span> 默认值，请按下 <v-icon
            icon="mdi-star"
            class="text-warning" /> 图标，它位于<a
              class="no-decoration"
              href="settings#overviews">概览设置</a>页面，以及搜索时的
          <v-btn
            size="small"
            color="secondary"
            flat
            disabled>
            <v-icon
              icon="mdi-file"
              class="me-1" /> 概览选择器 <v-icon
                icon="mdi-menu-down"
                class="ms-1" />
          </v-btn> 中。
        </p>

        <p>只要渲染概览字段所需的集成和数据可用，这些字段就会显示。</p>
        <hr class="w-100">
        <h5>配置现有字段</h5>
        <p>只需提供该字段所属的集成以及该字段的标签。</p>

        <h5>配置自定义字段</h5>
        <p>将集成名称和字段设为 <code>Custom</code> 即可创建自定义字段。这会打开一个用于自定义配置的 JSON 编辑框……请使用以下格式：</p>

        <h6>JSON 自定义字段格式</h6>
        <ul>
          <li><strong>"label"</strong>：显示给用户的字段标签</li>
          <li><strong>"field"</strong>：该字段数据的路径（可以包含点），如果未设置，则字段与 <code>"label"</code> 相同。对于 <span class="text-success">"table"</span> 类型，这是指向对象数组的路径。</li>
          <li><strong class="text-secondary">"path"</strong>：field 的替代写法，即预先拆分为字符串数组的字段路径（例如 <code>"field": "foo.bar"</code> 等同于 <code>"path": ["foo", "bar"]</code>）</li>
          <li>
            <strong>"type"</strong>：指定显示类型，默认是 <span class="text-success">"string"</span>
            <ul>
              <li><span class="text-success">"string"</span>：显示为普通字符串</li>
              <li><span class="text-success">"url"</span>：应设为可点击的 URL</li>
              <li><span class="text-success">"externalLink"</span>：指向外部链接的按钮</li>
              <li><span class="text-success">"table"</span>：<code>"field"</code> 属性指向一个对象数组，此类型必须有 <code>"fields"</code> 属性</li>
              <li><span class="text-success">"array"</span>：<code>"field"</code> 属性指向一个数组，每行显示 1 项，除非 <code>"join"</code> 为 true</li>
              <li><span class="text-success">"json"</span>：显示原始 JSON</li>
              <li><span class="text-success">"date"</span>：日期值</li>
              <li><span class="text-success">"ms"</span>：以毫秒表示的时间值</li>
              <li><span class="text-success">"seconds"</span>：以秒表示的时间值</li>
              <li><span class="text-success">"dnsRecords"</span>：显示非 A/AAAA 的 DNS 记录（与 DNS 集成配合使用；见下文的<i>示例</i>）</li>
            </ul>
          </li>
          <li>
            <strong>"fields"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>：要为其创建列的字段列表，格式与此处相同
          </li>
          <li><strong>"defang"</strong>：为 true 时对字符串进行 defang 处理，将 "http" 改为 "hXXp"，将 "." 改为 "[.]"</li>
          <li>
            <strong>"pivot"</strong> <c3-badge variant="primary">
              element-of: table
            </c3-badge>：为 true 时，此字段会被添加到表格条目的操作菜单中，你可以用它来替换查询
          </li>
          <li>
            <strong>"join"</strong> <c3-badge variant="success">
              type: array
            </c3-badge>：以此值作为分隔符显示在一行上（例如 <code>", "</code>）
          </li>
          <li>
            <strong>"fieldRoot"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>：从数组中每个对象到其所需字段的路径（可以包含点）。实际上是将对象的根数组映射为值/子对象的数组。
          </li>
          <li>
            <strong class="text-secondary">"fieldRootPath"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>：fieldRoot 的替代写法，即预先拆分为字符串数组的 fieldRoot 路径（例如 <code>"fieldRoot": "foo.bar"</code> 等同于 <code>"fieldRootPath": ["foo", "bar"]</code>）
          </li>
          <li>
            <strong>"filterEmpty"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>：为 true 时移除空的行/元素（空值以及空字符串/空数组）（默认为 true）
          </li>
          <li>
            <strong>"defaultSortField"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>：按此字段对行排序
          </li>
          <li>
            <strong>"defaultSortDirection"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>：与 <code>"defaultSortField"</code> 配合使用，按此方向对行排序（<code>"asc"</code> 或 <code>"desc"</code>）
          </li>
          <li>
            <strong>"altText"</strong> <c3-badge variant="success">
              type: externalLink
            </c3-badge>：可选文本，在工具提示中代替 URL 显示
          </li>
          <li>
            <strong>"noSearch"</strong> <c3-badge variant="primary">
              element-of: table
            </c3-badge>：布尔值，用于关闭某一列的可搜索性，默认为 false（但对于 <span class="text-success">"externalLink"</span> 类型为 true）
          </li>
          <li><strong>"postProcess"</strong>：用于修改数据值的 <span class="text-info cursor-help"><html-tooltip :html="postProcessorTip" />postProcessors</span> 数组</li>
        </ul>
        <h6>JSON 自定义字段简写</h6>
        <p>你可以不提供对象，而只提供一个字符串，它会同时用作 <code>"label"</code> 和 <code>"field"</code>。</p>

        <p class="ma-0">
          因此
        </p>
        <textarea
          class="w-50"
          :value="overviewShorthandExample"
          :disabled="true"
          size="sm"
          rows="1" />
        <p class="ma-0">
          等同于：
        </p>
        <textarea
          class="w-50"
          :value="JSON.stringify(overviewShorthandExampleExpanded, undefined, 2)"
          :disabled="true"
          size="sm"
          rows="4" />

        <hr class="w-100">
        <h6>示例</h6>

        <p>下面是一些字段配置，希望能给你带来灵感！</p>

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
          链接组
        </h3>
        <p>
          创建链接，以便转到不同的工具！
          链接组可以在设置页面上配置，
          并显示在 Cont3xt 结果的右侧。
        </p>
        <p class="mb-0">
          在链接中使用占位符值，
          它们会被 Cont3xt 结果中的数据填充。更新
          <a
            @click="openView('general')"
            class="no-decoration cursor-pointer">日期字段</a>
          会更新链接中的日期占位符值。
        </p>
        <dl class="dl-horizontal">
          <dt>${indicator}</dt>
          <dd>你的搜索查询（会被 refang 还原）</dd>
          <dt>${type}</dt>
          <dd>搜索类型（ip、url 等）</dd>
          <dt>${numDays}</dt>
          <dd>“开始”和“结束”输入框之间的天数</dd>
          <dt>${numHours}</dt>
          <dd>“开始”和“结束”输入框之间的小时数</dd>
          <dt>${endTS}</dt>
          <dd>在“结束”输入框中定义的结束日期时间戳 (YYYY-MM-DDTHH:mm:ssZ)</dd>
          <dt>${startTS}</dt>
          <dd>在“开始”输入框中定义的开始日期时间戳 (YYYY-MM-DDTHH:mm:ssZ)</dd>
          <dt>${endDate}</dt>
          <dd>在“结束”输入框中定义的结束日期 (YYYY-MM-DD)</dd>
          <dt>${startDate}</dt>
          <dd>在“开始”输入框中定义的开始日期 (YYYY-MM-DD)</dd>
          <dt>${endEpoch}</dt>
          <dd>在“结束”输入框中定义的结束日期的 epoch 时间戳（以秒为单位）</dd>
          <dt>${startEpoch}</dt>
          <dd>在“开始”输入框中定义的开始日期的 epoch 时间戳（以秒为单位）</dd>
          <dt>${endSplunk}</dt>
          <dd>在“结束”输入框中定义的结束日期时间戳 (MM/DD/YYYY:HH:mm:ss)</dd>
          <dt>${startSplunk}</dt>
          <dd>在“开始”输入框中定义的开始日期时间戳 (MM/DD/YYYY:HH:mm:ss)</dd>
          <dt>${start|end, ...}</dt>
          <dd>
            你可以在链接中设置日期的格式。使用 <code>start</code> 或 <code>end</code> 来格式化日期。<strong>（见下文的 JSON 规则）</strong>
            <p class="m-0">
              <strong class="text-info">format</strong>
              你要使用的日期格式，采用浏览器的时区。默认为 "YYYY-MM-DD"
            </p>
            <p class="m-0">
              <strong class="text-info">timeSnap</strong>
              可选的时间对齐，用于相对地调整日期/时间。默认为空。（例如 "+1d" 表示 1 天后，"-1w" 表示 1 周前，等等。）
            </p>
            <p class="m-0">
              <strong>示例（浏览器使用 UTC）：</strong>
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
              你可以在链接中创建值的数组。数组比较特殊，支持大量自定义。
              <ul class="ma-0">
                <li>数组选项 JSON 中不要包含空格</li>
                <li>用反斜杠转义双引号 <code>\"</code></li>
                <li>用反斜杠转义反斜杠 <code>\\</code></li>
                <li>JSON 键必须用双引号括起来</li>
                <li>JSON 值必须用双引号括起来</li>
                <li>JSON 值必须是字符串</li>
                <li>JSON 值必须用逗号分隔</li>
                <li><code>array</code> 关键字和数组选项 JSON 之间必须有一个逗号 (<code>,</code>) 分隔</li>
                <li>如果数组选项 JSON 无法解析，该占位符会从链接中移除。打开浏览器的开发者控制台，可以查看 JSON 究竟在哪里无法解析。</li>
              </ul>
            </div>
            <p class="ma-0">
              <strong class="text-info">iType<sup>*</sup></strong>
              数组中要包含哪些 iType 值。必填 (ip, domain, url, email, hash, phone, text)
            </p>
            <p class="ma-0">
              <strong class="text-info">include</strong>
              "all" 或 "top"。"all" = 指定 iType 的所有值。"top" = 指定 iType 的顶层值。默认为 "all"
            </p>
            <p class="ma-0">
              <strong class="text-info">sep</strong>
              值之间的分隔符。默认为逗号 (",")
            </p>
            <p class="ma-0">
              <strong class="text-info">quote</strong>
              用于包裹值的引号字符。默认为无 ("")
            </p>
            <p class="ma-0">
              <strong>示例：</strong>
              <br>
              <code>${array,{"iType":"ip"}}</code> = 10.0.0.1,10.0.0.2,10.0.0.3
              <br>
              <code>${array,{"iType":"ip","include":"top","sep":" OR ","quote":"\""}}</code> = "10.0.0.1" OR "10.0.0.2"
              <br>
              <code>${array,{"iType":"domain","include":"all","sep":"|","quote":"'"}}</code> = 'example.com'|'test.org'|'arkime.com'
            </p>
          </dd>
        </dl>

        <h5>JSON 规则</h5>
        <p class="mb-0">
          链接中的日期和数组选项使用 JSON 来设置格式。
          JSON 必须有效，并遵循以下规则：
        </p>
        <ul>
          <li>数组选项 JSON 中不要包含空格</li>
          <li>用反斜杠转义双引号 <code>\"</code></li>
          <li>用反斜杠转义反斜杠 <code>\\</code></li>
          <li>JSON 键必须用双引号括起来</li>
          <li>JSON 值必须用双引号括起来</li>
          <li>JSON 值必须是字符串</li>
          <li>JSON 值必须用逗号分隔</li>
          <li><code>array</code> 关键字和数组选项 JSON 之间必须有一个逗号 (<code>,</code>) 分隔</li>
          <li>如果数组选项 JSON 无法解析，该占位符会从链接中移除。打开浏览器的开发者控制台，可以查看 JSON 究竟在哪里无法解析。</li>
        </ul>

        <h5>示例</h5>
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
  name: 'Cont3xtHelpZh',
  mixins: [helpPage],
  data () {
    return {
      tabTitles: {
        general: '常规',
        integrations: '集成',
        overviews: '概览',
        linkgroups: '链接组'
      },
      itypeTip: '指标类型（<code>domain</code>、<code>ip</code>、<code>url</code>、<code>email</code>、<code>phone</code>、<code>hash</code> 或 <code>text</code>）',
      postProcessorTip: '更多信息请参阅 <a class="no-decoration" href="https://github.com/arkime/arkime">Arkime GitHub</a> 上的 <code>cont3xt/descriptions.txt</code>',
      // one for each of the examples in helpPage.js, in the same order
      exampleDescriptions: [
        'DNS 记录',
        'Shodan Tags 数组',
        'URL Scan 报告链接',
        'Censys Services 表格'
      ]
    };
  }
};
</script>
