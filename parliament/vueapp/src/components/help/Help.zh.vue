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
              title="关于" />
            <v-list-item
              href="help#dashboard"
              prepend-icon="mdi-speedometer"
              title="仪表板" />
            <v-list-item
              href="help#issues"
              prepend-icon="mdi-alert"
              title="问题" />
            <v-list-item
              href="help#settings"
              prepend-icon="mdi-cog-outline"
              title="设置" />
            <v-list-item
              href="help#general"
              title="常规"
              class="nested" />
            <v-list-item
              href="help#notifiers"
              title="通知器"
              class="nested" />
            <v-list-item
              href="help#themes"
              title="主题"
              class="nested" />
            <v-list-item
              href="help#admin"
              prepend-icon="mdi-shield-crown-outline"
              title="管理" />
          </v-list>
        </v-col>

        <v-col class="mt-2 mb-3">
          <!-- about -->
          <h2 id="about">
            <v-icon icon="mdi-help-circle" />&nbsp;
            关于
          </h2>
          <p class="lead">
            <strong>
              Parliament 包含一份按组划分的 Arkime 集群列表。
            </strong>
          </p>
          <p class="lead">
            Parliament 让用户可以查看每个 Arkime 集群的状态，
            并跳转到各个集群。
          </p>
          <!-- /about -->

          <v-divider class="my-3" />

          <!-- dashboard -->
          <h2 id="dashboard">
            <v-icon icon="mdi-speedometer" />&nbsp;
            Parliament 仪表板
          </h2>
          <p class="lead">
            Parliament 仪表板包含每个 Arkime 集群的链接、ES 健康状态和问题。
          </p>
          <p>
            仪表板页面让用户可以查看您的 Parliament 中的各个 Arkime 并与之交互。
            您可以搜索 Parliament 中的 Arkime、更改数据刷新时间
            （默认为 15 秒），
            并将鼠标悬停在问题和 ES 健康状态上以获取更多信息。
          </p>
          <p>
            <strong>登录后</strong>，parliamentUser 可以确认和忽略每个集群的问题。
            parliamentAdmin 可以在编辑模式下更新 Parliament。要进入此模式，请切换右上方
            （导航栏下方）的开关。现在，您可以添加、更新、删除和重新排列 Parliament 中的组和集群。
          </p>
          <p>
            每个集群可以有两个 URL，一个供用户使用，一个供 Parliament 使用：
          </p>
          <ul>
            <li>
              <strong>集群 URL（供用户使用）：</strong>
              用户在浏览器中打开以访问此 Arkime 的地址。Parliament 中的链接指向此处，因此如果有反向代理，请使用反向代理的地址。
            </li>
            <li>
              <strong>本地 URL（供 Parliament 使用）：</strong>
              Parliament 自身用来直接从 viewer 获取健康状态和统计的地址，中间不经过反向代理。用户永远不会看到它。留空则使用集群 URL。
            </li>
          </ul>
          <p>
            使用每个 URL 旁边的<strong>测试</strong>按钮进行检查。对于集群 URL，它会在新标签页中打开该地址；对于本地 URL，Parliament 会自行连接并显示结果。
          </p>
          <p>
            每个集群都有一个类型，用于控制 Parliament 如何处理它：
          </p>
          <ul>
            <li>
              <strong>正常：</strong>
              警报、统计、健康状态以及指向集群的链接。
            </li>
            <li>
              <strong>无警报：</strong>
              统计、健康状态以及指向集群的链接，但没有警报。
            </li>
            <li>
              <strong>多视图：</strong>
              健康状态以及指向集群的链接，但没有警报或统计。
            </li>
            <li>
              <strong>已禁用：</strong>
              没有警报、统计、健康状态，也没有指向集群的链接。
            </li>
          </ul>
          <!-- /dashboard -->

          <v-divider class="my-3" />

          <!-- issues -->
          <h2 id="issues">
            <v-icon icon="mdi-alert" />&nbsp;
            问题
          </h2>
          <p class="lead">
            问题页面列出您的 Parliament 当前遇到的问题。
          </p>
          <p>
            <strong>登录后</strong>，parliamentUser 和 parliamentAdmin
            可以忽略、确认每个集群的问题，以及移除已确认的问题。
          </p>
          <p>
            <v-icon icon="mdi-check" />&nbsp;
            <strong>已确认的问题</strong>不会显示在 Parliament 主页面上，
            但会保留在这里（显示为灰色），等待被移除
            （通过垃圾桶按钮，或等待它们在设定的时间之后被自动移除）。
          </p>
          <p>
            <v-icon icon="mdi-eye-off" />&nbsp;
            <strong>已忽略的问题</strong>不会显示在 Parliament 主页面上，
            但会保留在这里（显示为灰色），等待被取消忽略
            （通过忽略下拉按钮，或在设定的忽略时间到期后自动取消）。
          </p>

          <p>
            问题类型包括：
          </p>
          <ul>
            <li>
              <strong>ES宕机：</strong>
              无法访问 OpenSearch/Elasticsearch
              <em class="text-medium-emphasis">（可在设置中配置）</em>。
            </li>
            <li>
              <strong>过期：</strong>
              捕获节点未签入
              <em class="text-medium-emphasis">（可在设置中配置）</em>。
            </li>
            <li>
              <strong>数据包过少：</strong>
              捕获节点接收到的数据包不多
              <em class="text-medium-emphasis">（可在设置中配置）</em>。
            </li>
            <li>
              <strong>ES红色：</strong>
              集群健康检查返回的 OpenSearch/Elasticsearch 状态为 RED。
            </li>
            <li>
              <strong>ES丢弃：</strong>
              捕获节点使 OpenSearch/Elasticsearch 过载，现在正在丢弃批量插入。
            </li>
            <li>
              <strong>磁盘空间不足：</strong>
              捕获节点的磁盘空间不足。可以配置为百分比阈值或 GB 阈值。默认为 4%。
              <em class="text-medium-emphasis">（可在设置中配置）</em>。
            </li>
            <li>
              <strong>ES磁盘空间不足：</strong>
              某个 OpenSearch/Elasticsearch 节点的磁盘空间不足。可以配置为百分比阈值或 GB 阈值。默认为 15%。
              <em class="text-medium-emphasis">（可在设置中配置）</em>。
            </li>
          </ul>
          <!-- /issues -->

          <v-divider class="my-3" />

          <!-- settings -->
          <h2 id="settings">
            <v-icon icon="mdi-cog-outline" />&nbsp;
            设置
          </h2>
          <p class="lead">
            设置页面位于“系统”菜单的“管理”下，让您可以根据自己的需要配置 Parliament。
          </p>
          <p>
            <em>
              <strong>注意：</strong>要查看此页面，您必须以 parliamentAdmin 身份登录。
            </em>
          </p>

          <div class="ms-4">
            <!-- general -->
            <h4 id="general">
              <v-icon icon="mdi-cog" />&nbsp;
              常规
            </h4>
            <p>
              常规部分有几项与 Parliament 中的问题相关的设置：
            </p>
            <ul>
              <li>
                <strong>捕获节点必须以此频率签入</strong>
                控制节点所在集群的时间戳可以比当前时间落后多少。
                如果时间戳超过了此时间设置，
                就会向该集群添加一个<strong>过期</strong>问题。
                <br>
                <em class="text-medium-emphasis">
                  此设置的默认值为 <strong>30 秒</strong>。
                </em>
              </li>
              <li>
                <strong>OpenSearch/Elasticsearch 查询超时</strong>控制 OpenSearch/Elasticsearch
                状态查询的最长持续时间。如果查询超过了此时间设置，
                就会向该集群添加一个 <strong>ES宕机</strong>问题。
                <br>
                <em class="text-medium-emphasis">
                  此设置的默认值为 <strong>5 秒</strong>。
                </em>
              </li>
              <li>
                <strong>低数据包阈值</strong>控制捕获节点必须接收到的最少数据包数。
                如果捕获节点接收到的数据包不够多，
                就会向该集群添加一个<strong>数据包过少</strong>问题。您可以将此值设为
                <strong>-1</strong>，以完全忽略此问题。此设置还包含一个时间范围，
                表示此问题必须持续多久才会向集群添加问题。
                <br>
                <em class="text-medium-emphasis">
                  此设置的默认值为 <strong>0 个数据包</strong>，
                  持续 <strong>10 秒</strong>。
                </em>
              </li>
              <li>
                <strong>在此之后删除所有问题</strong>控制问题没有再次出现时，
                何时将其移除。只要问题没有再次出现，
                它就会在此时间到期后从集群中移除。
                <br>
                <em class="text-medium-emphasis">
                  此设置的默认值为 <strong>60 分钟</strong>。
                </em>
              </li>
              <li>
                <strong>在此之后删除已确认的问题</strong>控制何时移除已确认的问题。
                问题会在此时间到期后从集群中移除
                （这样您就不必用垃圾桶按钮手动移除问题）。
                <br>
                <em class="text-medium-emphasis">
                  此设置的默认值为 <strong>15 分钟</strong>。
                </em>
              </li>
              <li>
                <strong>捕获节点磁盘空间不足阈值</strong>控制捕获节点的可用磁盘空间最少可以是多少，
                以百分比或 GB 表示。如果可用空间等于或低于此阈值，
                就会向该集群添加一个<strong>磁盘空间不足</strong>问题。
                <br>
                <em class="text-medium-emphasis">
                  此设置的默认值为 <strong>4%</strong>。
                </em>
              </li>
              <li>
                <strong>ES节点磁盘空间不足阈值</strong>控制 OpenSearch/Elasticsearch 节点的可用磁盘空间最少可以是多少，
                以百分比或 GB 表示。如果可用空间等于或低于此阈值，
                就会向该集群添加一个 <strong>ES磁盘空间不足</strong>问题。
                <br>
                <em class="text-medium-emphasis">
                  此设置的默认值为 <strong>15%</strong>。
                </em>
              </li>
              <li>
                <strong>WISE URL</strong> 和 <strong>Cont3xt URL</strong>
                会在导航栏中添加用于打开 WISE 和 Cont3xt 的按钮。
              </li>
              <li>
                <strong>Parliament 主机名</strong>是用于链接回 Parliament 仪表板的主机名。
                勾选它旁边的复选框，即可在每个警报中包含该链接。
              </li>
            </ul>
            <!-- /general -->

            <!-- notifiers -->
            <h4 id="notifiers">
              <v-icon
                icon="mdi-bell"
                class="me-2" />
              通知器
            </h4>
            <p>
              通知器部分用于为您的 Parliament 配置警报。
              可以通过以下方式提醒用户：
            </p>
            <ol>
              <li>
                Slack
              </li>
              <li>
                Twilio
              </li>
              <li>
                Email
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
              <strong>注意：</strong>
              每个通知器都可以配置为针对不同类型的问题发出警报。
            </p>
            <!-- /notifiers -->

            <!-- themes -->
            <h4 id="themes">
              <v-icon
                icon="mdi-brush"
                class="me-2" />
              主题
            </h4>
            <p>
              主题部分让您可以选择一个主题或创建自己的主题。
              主题保存到您的帐户，并应用于所有 Arkime 应用。
            </p>
            <!-- /themes -->
          </div>
          <!-- /settings -->

          <v-divider class="my-3" />

          <!-- admin -->
          <h2 id="admin">
            <v-icon icon="mdi-shield-crown-outline" />&nbsp;
            管理
          </h2>
          <p class="lead">
            导航栏中“系统”菜单的“管理”部分包含用于管理 Parliament 的页面。
          </p>
          <ul>
            <li>
              <strong>用户：</strong>
              创建和管理用户。需要 usersAdmin 角色。
            </li>
            <li>
              <strong>角色：</strong>
              管理您有权分配的角色分配给了哪些人。
            </li>
            <li>
              <strong>横幅：</strong>
              在每个页面顶部显示一条消息。需要 parliamentAdmin 角色。
            </li>
            <li>
              <strong>查看配置：</strong>
              查看 Parliament 运行时使用的配置。
            </li>
          </ul>
          <p>
            只会列出您有权访问的页面。
          </p>
          <!-- /admin -->
        </v-col>
      </v-row>
    </v-container>
  </div> <!-- /help content -->
</template>
