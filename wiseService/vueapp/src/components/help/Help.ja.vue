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
        title="WISE について" />
      <v-list-item
        href="help#links"
        prepend-icon="mdi-link"
        title="リンク" />
      <v-list-item
        href="help#getStarted"
        prepend-icon="mdi-play-circle"
        title="開始ガイド" />
      <v-list-item
        href="help#query"
        prepend-icon="mdi-magnify"
        title="クエリ" />
      <v-list-item
        href="help#stats"
        prepend-icon="mdi-chart-bar"
        title="統計" />
      <v-list-item
        href="help#sources"
        title="ソース"
        class="nested" />
      <v-list-item
        href="help#types"
        title="タイプ"
        class="nested" />
      <v-list-item
        href="help#config"
        prepend-icon="mdi-cog"
        title="構成" />
      <v-list-item
        href="help#configWiseService"
        title="WISE サービス"
        class="nested" />
      <v-list-item
        href="help#configCache"
        title="WISE キャッシュ"
        class="nested" />
      <v-list-item
        href="help#configSources"
        title="WISE ソース"
        class="nested" />
      <v-list-item
        href="help#settings"
        prepend-icon="mdi-cog-outline"
        title="設定" />
    </v-list> <!-- /side navbar -->

    <!-- page content -->
    <div class="mt-5 ms-4 me-4 navbar-offset">
      <h3 id="about">
        <v-icon
          icon="mdi-help-circle"
          class="me-2" />
        WISE について
      </h3>
      <p class="lead">
        <strong>
          WISE
        </strong>
      </p>
      <p class="lead">
        WISE は、データフィードを Arkime に統合するためのフレームワークです。
        取り込んだデータフィードは、セッションのメタデータを拡充するために使われます。
        データフィードの取得元には、ローカルファイル、リモート URL のほか、
        OpenDNS や Emerging Threats Pro などの商用サービスを利用できます。
        データフィードは Arkime のほぼすべてのフィールドに値を設定でき、新しい Arkime フィールドを作成することもできます。
        WISE は、tagger プラグインをさらに発展させた後継版と考えてください。
      </p>

      <v-divider class="my-3" />

      <h3 id="links">
        <v-icon
          icon="mdi-link"
          class="me-2" />
        リンク
      </h3>
      <div class="wise-help-links">
        <a href="https://arkime.com/wise">WISE のすべて</a> |
        <a href="https://arkime.com/wisesources">WISE ソースの作り方</a> |
        <a href="https://arkime.com/wiseapi">WISE API</a>
      </div>

      <v-divider class="my-3" />

      <h3 id="getStarted">
        <v-icon
          icon="mdi-play-circle"
          class="me-2" />
        開始ガイド
      </h3>

      <div>
        WISE を Arkime で使えるようにするには、いくつかの手順が必要です。
        <ol>
          <li>
            config.ini にいくつか変更を加える必要があります。
            plugins の行に wise.so を追加します。
            wiseURL に WISE のホストとポートを設定します。
            viewerPlugins の行に wise.js を追加します。
            その他のオプションについては <a
              href="https://arkime.com/wise"
              class="no-decoration"
              target="_blank">
              arkime.com/wise</a> を参照してください。
            設定例:
            <pre>
              plugins=wise.so
              viewerPlugins=wise.js
              wiseURL=http://localhost:8081
            </pre>
          </li>
          <li>
            wise.ini ファイルまたは設定ビルダーを使って、WISE サービスにソースを登録する必要があります
          </li>
          <li>
            新しい config.ini を反映するために、すべての capture プロセスと viewer プロセスを再起動する必要があります
          </li>
        </ol>
      </div>

      <v-divider class="my-3" />

      <h3 id="query">
        <v-icon
          icon="mdi-magnify"
          class="me-2" />
        クエリ
      </h3>

      <p>
        WISE UI のクエリページでは、インジケーターを検索し、WISE がそのインジケーターについて何を知っているかを確認できます。
        これは capture が WISE プラグインを使うときに行っている処理と基本的に同じですが、より使いやすい形で実行できます。
      </p>
      <p>
        単一のソースを選ぶか、すべてのソースを検索対象にし、インジケーターのタイプ (ip、domain、md5 など) を選んで、
        調べたい値を入力します。結果はテーブル、JSON、CSV のいずれかで表示できます。
      </p>

      <v-divider class="my-3" />

      <h3 id="stats">
        <v-icon
          icon="mdi-chart-bar"
          class="me-2" />
        統計
      </h3>

      <p>
        統計ページには、WISE 構成に関する統計情報が表示されます。
      </p>

      <h6 id="sources">
        ソース
      </h6>
      <p>
        ソースタブには WISE ソースの一覧が表示され、各ソースが処理したリクエスト数、
        キャッシュが使われた回数、直近の平均応答時間、保持している項目数を確認できます。
      </p>

      <h6 id="types">
        タイプ
      </h6>
      <p>
        タイプタブには、インジケーターのタイプ (ip、domain、md5 など) ごとに、リクエスト数、検出数、キャッシュ関連の件数が表示されます。
      </p>

      <v-divider class="my-3" />

      <h3 id="config">
        <v-icon
          icon="mdi-cog"
          class="me-2" />
        構成
      </h3>

      <p>
        構成 ページでは、WISE サービス、キャッシュ、WISE ソースを設定できます。
        <br>
        <strong>注意:</strong> このページから変更を保存するには、WISE を <code>--webconfig</code> オプション付きで
        起動しておく必要があります。また、変更を行うたびに設定用暗証番号を
        入力する必要があります。暗証番号は、WISE の実行時に出力される
        ログで確認できます。次の文字列を探してください: <code>IMPORTANT - Config pin code is</code>
        <br>
        新規または変更した URL、ホスト、ファイルパスは、信頼ファイル
        <code>/opt/arkime/etc/wise.webconfig.yml</code>、または <code>--webconfig-trust</code> で指定したファイルに記載されている必要があります。
        このファイルがない場合、信頼されるのは localhost、127.0.0.1、::1 と <code>/opt/arkime/etc/wise</code> だけです。
      </p>

      <h6 id="configWiseService">
        WISE サービスの設定
      </h6>
      <p>
        wiseService タブでは、WISE サービスを設定できます。
        認証、ユーザーデータベース、sourcePath の設定には鍵が付いており、WISE の設定ファイルでのみ変更でき、このページからは変更できません。
      </p>

      <h6 id="configCache">
        WISE キャッシュの設定
      </h6>
      <p>
        cache タブでは、キャッシュに対応しているソースの結果を WISE がどのように
        キャッシュするかを設定できます。redis を使う構成は、WISE サーバーが複数ある場合や、
        キャッシュする結果が大量にある場合に特に有効です。
      </p>

      <h6 id="configSources">
        WISE ソースの設定
      </h6>
      <p>
        このページの残りのタブには、WISE ソースが一覧表示されます。
        ソースを手作業で作成・設定する代わりに、このツールを使用してください。
      </p>

      <div class="ms-4">
        <h6>
          <v-icon
            icon="mdi-plus"
            class="me-2" />
          ソースの追加
        </h6>
        <p>
          ソースを追加するには、「作成」をクリックするだけです。その後、追加したソースや
          すでに追加済みのほかのソースの設定を続けられます。
        </p>
        <h6>
          <v-icon
            icon="mdi-download"
            class="me-2" />
          設定のインポート
        </h6>
        <p>
          「インポート」ボタンをクリックして、JSON または INI 形式の設定をインポートすることも
          できます。設定ファイルの内容をテキストエリアに貼り付けてから、
          設定を続けてください。
        </p>
        <h6>
          <v-icon
            icon="mdi-pencil"
            class="me-2" />
          ソースの編集
        </h6>
        <p>
          編集可能なソース (ファイルソースなど) では、「編集」をクリックすると WISE ソースファイルを直接編集できます。ファイルは
          変更されると自動的に再読み込みされ、該当するデータの WISE への読み込みが
          すぐに始まります。
        </p>
        <h6>
          <v-icon
            icon="mdi-eye"
            class="me-2" />
          ソースの表示
        </h6>
        <p>
          対応しているソースでは、「表示」をクリックすると、そのソースが読み込んだデータを確認できます。
        </p>
      </div>

      <v-divider class="my-3" />

      <h3 id="settings">
        <v-icon
          icon="mdi-cog-outline"
          class="me-2" />
        設定
      </h3>

      <p>
        設定 ページでは、テーマを選ぶか、独自のテーマを作成できます。
        テーマはアカウントに保存され、すべての Arkime アプリに適用されます。
      </p>
    </div> <!-- /page content -->
  </div>
</template>
