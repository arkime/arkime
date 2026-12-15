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
        title="关于" />
      <v-list-item
        href="help#links"
        prepend-icon="mdi-link"
        title="链接" />
      <v-list-item
        href="help#getStarted"
        prepend-icon="mdi-play-circle"
        title="入门" />
      <v-list-item
        href="help#query"
        prepend-icon="mdi-magnify"
        title="查询" />
      <v-list-item
        href="help#stats"
        prepend-icon="mdi-chart-bar"
        title="统计" />
      <v-list-item
        href="help#sources"
        title="源"
        class="nested" />
      <v-list-item
        href="help#types"
        title="类型"
        class="nested" />
      <v-list-item
        href="help#config"
        prepend-icon="mdi-cog"
        title="配置" />
      <v-list-item
        href="help#configWiseService"
        title="WISE 服务"
        class="nested" />
      <v-list-item
        href="help#configCache"
        title="WISE 缓存"
        class="nested" />
      <v-list-item
        href="help#configSources"
        title="WISE 源"
        class="nested" />
      <v-list-item
        href="help#settings"
        prepend-icon="mdi-cog-outline"
        title="设置" />
    </v-list> <!-- /side navbar -->

    <!-- page content -->
    <div class="mt-5 ms-4 me-4 navbar-offset">
      <h3 id="about">
        <v-icon
          icon="mdi-help-circle"
          class="me-2" />
        关于
      </h3>
      <p class="lead">
        <strong>
          WISE
        </strong>
      </p>
      <p class="lead">
        WISE 是一个将数据源 (data feed) 集成到 Arkime 中的框架，
        这些数据源用于丰富会话元数据。
        数据源可以来自本地文件、远程 URL，
        或 OpenDNS、Emerging Threats Pro 等商业服务。
        数据源几乎可以设置任何 Arkime 字段，甚至可以创建新的 Arkime 字段。
        可以把 WISE 看作 tagger 插件的下一代改进版本。
      </p>

      <v-divider class="my-3" />

      <h3 id="links">
        <v-icon
          icon="mdi-link"
          class="me-2" />
        链接
      </h3>
      <div class="wise-help-links">
        <a href="https://arkime.com/wise">关于 WISE 的一切</a> |
        <a href="https://arkime.com/wisesources">构建 WISE 源</a> |
        <a href="https://arkime.com/wiseapi">WISE API</a>
      </div>

      <v-divider class="my-3" />

      <h3 id="getStarted">
        <v-icon
          icon="mdi-play-circle"
          class="me-2" />
        入门
      </h3>

      <div>
        设置 WISE 以便与 Arkime 配合使用需要多个步骤。
        <ol>
          <li>
            您需要在 config.ini 中做一些更改。
            将 wise.so 添加到 plugins 行。
            将 wiseURL 设置为指向 WISE 的主机和端口。
            将 wise.js 添加到 viewerPlugins 行。
            有关更多选项，请参阅 <a
              href="https://arkime.com/wise"
              class="no-decoration"
              target="_blank">
              arkime.com/wise</a>。
            示例：
            <pre>
              plugins=wise.so
              viewerPlugins=wise.js
              wiseURL=http://localhost:8081
            </pre>
          </li>
          <li>
            您需要使用 wise.ini 文件或配置构建器，将源配置到 WISE 服务中
          </li>
          <li>
            您需要使用新的 config.ini 重新启动所有捕获进程和查看器进程
          </li>
        </ol>
      </div>

      <v-divider class="my-3" />

      <h3 id="query">
        <v-icon
          icon="mdi-magnify"
          class="me-2" />
        查询
      </h3>

      <p>
        WISE UI 的“查询”页面用于搜索指标，并测试 WISE 对这些指标了解多少。
        这与 capture 使用 WISE 插件时所做的事情基本相同，只是方式对用户更友好。
      </p>
      <p>
        选择单个源或搜索所有源，选择指标的类型（ip、domain、md5 等），
        然后输入要查找的值。结果可以以表格、JSON 或 CSV 的形式查看。
      </p>

      <v-divider class="my-3" />

      <h3 id="stats">
        <v-icon
          icon="mdi-chart-bar"
          class="me-2" />
        统计
      </h3>

      <p>
        “统计”页面显示有关您的 WISE 配置的统计信息。
      </p>

      <h6 id="sources">
        源
      </h6>
      <p>
        “源”选项卡列出您的 WISE 源，以及每个源处理了多少请求、
        缓存的使用频率、最近的平均响应时间，以及每个源包含多少项。
      </p>

      <h6 id="types">
        类型
      </h6>
      <p>
        “类型”选项卡显示每种指标类型（ip、domain、md5 等）的请求数、找到数和缓存计数。
      </p>

      <v-divider class="my-3" />

      <h3 id="config">
        <v-icon
          icon="mdi-cog"
          class="me-2" />
        配置
      </h3>

      <p>
        “配置”页面让您可以配置 WISE 服务、缓存和 WISE 源。
        <br>
        <strong>注意：</strong>必须使用 <code>--webconfig</code> 选项启动 WISE，
        才能保存在此页面上所做的更改，并且每次进行更改时，
        您都必须输入配置 PIN 码。
        该 PIN 码可以在运行 WISE 时生成的日志中找到。请查找 <code>IMPORTANT - Config pin code is</code>
        <br>
        新增或更改的 URL、主机或文件路径必须列在信任文件
        <code>/opt/arkime/etc/wise.webconfig.yml</code> 或用 <code>--webconfig-trust</code> 指定的文件中。
        没有该文件时，只信任 localhost、127.0.0.1、::1 和 <code>/opt/arkime/etc/wise</code>。
      </p>

      <h6 id="configWiseService">
        配置 WISE 服务
      </h6>
      <p>
        在 wiseService 选项卡中可以配置 WISE 服务。
        认证、用户数据库和 sourcePath 设置带有锁，只能在 WISE 配置文件中更改，不能在此页面上更改。
      </p>

      <h6 id="configCache">
        配置 WISE 缓存
      </h6>
      <p>
        cache 选项卡让您可以配置 WISE 应如何缓存来自支持缓存的源的结果。
        当有多个 WISE 服务器或有大量结果需要缓存时，
        使用 redis 配置尤其有用。
      </p>

      <h6 id="configSources">
        配置 WISE 源
      </h6>
      <p>
        此页面上的其余选项卡列出您的 WISE 源。
        请使用此工具，而不要手动创建和配置它们。
      </p>

      <div class="ms-4">
        <h6>
          <v-icon
            icon="mdi-plus"
            class="me-2" />
          添加源
        </h6>
        <p>
          要添加源，只需点击“创建”。之后，
          您可以继续配置它或任何其他已添加的源。
        </p>
        <h6>
          <v-icon
            icon="mdi-download"
            class="me-2" />
          导入配置
        </h6>
        <p>
          您也可以点击“导入”按钮来导入 JSON 或 INI 配置。
          将您的配置文件粘贴到文本区域中，
          然后继续配置。
        </p>
        <h6>
          <v-icon
            icon="mdi-pencil"
            class="me-2" />
          编辑源
        </h6>
        <p>
          对于可以编辑的源（例如文件源），点击“编辑”可直接编辑 WISE 源文件。
          文件发生更改时会自动重新加载，
          并立即开始将相应的数据加载到 WISE 中。
        </p>
        <h6>
          <v-icon
            icon="mdi-eye"
            class="me-2" />
          查看源
        </h6>
        <p>
          对于支持此功能的源，点击“显示”可查看该源已加载的数据。
        </p>
      </div>

      <v-divider class="my-3" />

      <h3 id="settings">
        <v-icon
          icon="mdi-cog-outline"
          class="me-2" />
        设置
      </h3>

      <p>
        “设置”页面让您可以选择一个主题或创建自己的主题。
        主题保存到您的帐户，并应用于所有 Arkime 应用。
      </p>
    </div> <!-- /page content -->
  </div>
</template>
