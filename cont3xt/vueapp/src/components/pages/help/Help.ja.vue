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
          リンク
        </h3>
        <p>
          <a
            class="no-decoration"
            href="https://arkime.com"><v-icon
              icon="mdi-home"
              class="mr-1" />Arkime ホーム</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/faq"><v-icon
              icon="mdi-frequently-asked-questions"
              class="mr-1" />FAQ</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/learn"><v-icon
              icon="mdi-book-open-variant"
              class="mr-1" />ドキュメント</a> |
          <a
            class="no-decoration"
            href="https://github.com/arkime/arkime"><v-icon
              icon="mdi-github"
              class="mr-1" />GitHub</a> |
          <a
            class="no-decoration"
            href="https://slackinvite.arkime.com/"><v-icon
              icon="mdi-slack"
              class="mr-1" />Slack に参加</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/sponsor"><v-icon
              icon="mdi-heart-outline"
              class="mr-1" />Arkime を支援</a>
        </p>

        <hr class="w-100 my-4">

        <h3 id="search">
          <v-icon
            icon="mdi-magnify"
            class="me-2" />
          検索
        </h3>
        <p>
          Cont3xt の検索バーでは、設定済みの
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">統合</a>
          を横断してインジケーターを検索し、結果内の特定のパターンをハイライトできます。
        </p>

        <h4 id="searchModes">
          検索モード
        </h4>
        <p>
          検索バーのアイコンボタンをクリックすると、次の 2 つのモードを切り替えられます。
        </p>
        <ul class="mb-4">
          <li>
            <v-icon icon="mdi-magnify" /> <strong>クエリモード</strong> - 設定済みの統合を横断してインジケーターを検索します
          </li>
          <li>
            <v-icon icon="mdi-marker" /> <strong>ハイライトモード</strong> - 統合の結果内でハイライトするパターンを設定します
          </li>
        </ul>

        <h4 id="queryMode">
          クエリモード
        </h4>
        <p>
          インジケーター (IP アドレス、ドメイン、ハッシュなど) を入力し、Enter キーを押すか検索ボタンをクリックすると、設定済みの
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">統合</a>に問い合わせます。
          結果は統合カードと概要パネルに表示されます。
        </p>

        <h4 id="highlightMode">
          ハイライトモード
        </h4>
        <p>
          ハイライトモードでは、検索結果内の特定のキーワードやパターンを視覚的に目立たせることができます。
          ハイライトは<strong style="background-color: #ff1493; color: white; padding: 2px 4px;">ピンクの背景</strong>で表示され、
          入力に合わせて自動的に更新されます。
        </p>

        <h5>パターンの種類</h5>
        <p><strong>プレーンキーワード:</strong></p>
        <ul class="mb-4">
          <li>キーワードをカンマ区切りで入力します: <code>malware,trojan,suspicious</code></li>
          <li>大文字と小文字は区別されません</li>
          <li>正規表現の特殊文字は自動的にエスケープされます</li>
        </ul>

        <p><strong>正規表現パターン:</strong></p>
        <ul class="mb-4">
          <li><code>/pattern/flags</code> 形式を使います: <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li>別の書き方: <code>regex:/pattern/flags</code></li>
          <li>
            よく使うフラグ:
            <ul>
              <li><code>g</code> - グローバル (すべての一致を検索)</li>
              <li><code>i</code> - 大文字と小文字を区別しない</li>
              <li><code>m</code> - 複数行</li>
              <li><code>s</code> - dotAll (. が改行にも一致)</li>
            </ul>
          </li>
          <li><strong>注意:</strong> カンマは複数のパターンを区切るために使われるため、正規表現パターンの中では使えません</li>
        </ul>

        <h5>例</h5>
        <ul class="mb-4">
          <li><strong>IP アドレスをハイライト:</strong> <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li><strong>エラーをハイライト:</strong> <code>/ERROR|WARN/i</code></li>
          <li><strong>メールアドレスをハイライト:</strong> <code>/[\w._%+-]+@[\w.-]+\.[A-Za-z]{2,}/gi</code></li>
          <li><strong>CVE ID をハイライト:</strong> <code>/CVE-\d{4}-\d+/gi</code></li>
          <li><strong>キーワードと正規表現を組み合わせる:</strong> <code>suspicious,/port \d+/gi</code></li>
        </ul>

        <h5>ハイライトの色</h5>
        <ul class="mb-4">
          <li>
            <strong style="background-color: #ff1493; color: white; padding: 2px 4px;">ピンク (#ff1493)</strong>
            - URL パラメータによるハイライト (検索バーまたは URL から指定)
          </li>
          <li>
            <strong style="background-color: #ffff00; color: black; padding: 2px 4px;">黄色 (#ffff00)</strong>
            - テーブル検索のハイライト (特定のテーブル内を検索したとき)
          </li>
        </ul>

        <p>
          <strong>注意:</strong> ハイライトのパターンは URL の <code>?highlight=</code> パラメータに保存されるため、
          リンクで共有できます。
        </p>

        <h4 id="searchOptions">
          検索オプション
        </h4>
        <p>
          検索バーの端にある操作メニューには、現在の検索に対するオプションがあります。
        </p>
        <ul class="mb-4">
          <li><strong>キャッシュをスキップ</strong> - キャッシュされた結果を無視して、統合にもう一度問い合わせます</li>
          <li><strong>子クエリをスキップ</strong> - 入力したインジケーターだけを問い合わせ、その結果の中で見つかったインジケーターは問い合わせません</li>
          <li><strong>レポートをダウンロード</strong> - 現在の結果のレポートをダウンロードします</li>
          <li><strong>共有リンクをコピー</strong> - この検索へのリンクをクリップボードにコピーします</li>
        </ul>

        <h4 id="views">
          ビュー
        </h4>
        <p>
          ビューは、選択した統合の組み合わせを保存したものです。
          左側の統合パネルで問い合わせたい統合を選択し、ビューとして保存します。
          ビューを選ぶと、その統合がもう一度選択されます。
          ビューはほかのユーザーやロールと共有でき、
          <a
            class="no-decoration"
            href="settings#views">設定ページ</a>で管理します。
        </p>

        <h4 id="tags">
          タグ
        </h4>
        <p>
          検索バーの横に入力したタグは、検索のたびに
          <a
            class="no-decoration"
            href="history">履歴</a>に保存され、
          履歴でタグを検索できます。
        </p>

        <h4 id="shortcuts">
          キーボードショートカット
        </h4>
        <p>
          どのページでも <code>?</code> を押すと、キーボードショートカットの一覧が表示されます。
        </p>

        <hr class="w-100 my-4">

        <h3 id="dateInputs">
          <v-icon
            icon="mdi-calendar"
            class="me-2" />
          日付
        </h3>
        <p>
          検索バーの下に表示される日付フィールドは、
          <a
            @click="openView('linkgroups')"
            class="no-decoration cursor-pointer">リンク</a>内の
          プレースホルダーの値を埋めるために使われます。
        </p>
        <p>
          相対的な日付と、任意のスナップ指定を、
          Splunk の構文で指定できます。
        </p>
        <ul class="mb-4">
          <li>
            文字列の先頭にプラス (+) またはマイナス (-) を付けて、現在時刻からの
            オフセットを示します。
          </li>
          <li>
            時間の長さを数値と単位で指定します。
            使用できる時間の単位は次のとおりです。
            <ul class="mb-4">
              <li>
                <strong>秒:</strong> s, sec, secs, second, seconds
              </li>
              <li>
                <strong>分:</strong> m, min, mins, minute, minutes
              </li>
              <li>
                <strong>時間:</strong> h, hr, hrs, hour, hours
              </li>
              <li>
                <strong>日:</strong> d, day, days
              </li>
              <li>
                <strong>週:</strong> w, week, weeks
              </li>
              <li>
                <strong>月:</strong> M, mon, mons, month, months
              </li>
              <li>
                <strong>四半期:</strong> q, qtr, qtrs, quarter, quarters
              </li>
              <li>
                <strong>年:</strong> y, yr, yrs, year, years
              </li>
            </ul>
          </li>
          <li>
            必要に応じて、「スナップ先」の時間単位を指定します。これは、時間の長さを切り捨てる先となる
            直近の時刻を示します。時間の長さと「スナップ先」の時間単位は、
            「@」文字で区切ります。
          </li>
        </ul>

        <hr class="w-100 my-4">

        <h3 id="history">
          <v-icon
            icon="mdi-history"
            class="me-2" />
          履歴
        </h3>
        <p>
          履歴ページには、これまでに実行された検索が、日時、インジケーター、iType、
          タグ、ビュー、結果数、所要時間とともに一覧表示されます。
          検索をやり直したり、履歴から削除したりできます。
          管理者はすべてのユーザーの履歴を表示できます。
        </p>

        <hr class="w-100 my-4">

        <h3 id="stats">
          <v-icon
            icon="mdi-chart-bar"
            class="me-2" />
          統計
        </h3>
        <p>
          統計ページには、統合ごと、iType ごとに、処理した参照の件数、
          キャッシュから応答した件数と統合から直接応答した件数、
          失敗した件数、直近の平均応答時間が表示されます。
        </p>
      </div> <!-- /general -->

      <!-- integrations -->
      <div v-if="visibleTab === 'integrations'">
        <h3>
          <v-icon
            icon="mdi-key"
            class="me-2" />
          統合
        </h3>
        <p>
          統合を設定するには、
          <a
            class="no-decoration"
            href="settings#integrations">設定ページ</a>
          の統合セクションを使う必要があります。
          ほとんどの統合は、利用するために API キーを必要とします (さらに別のデータを必要とするものもあります)。
          統合は Cont3xt アプリケーション単位ではなく、ユーザー単位で設定します。
          そのため、<strong>アプリケーションを意図どおりに動作させるには、すべてのユーザーが自分の統合設定を更新する必要があります。</strong>
          別の方法として、設定ファイル (<code>cont3xt.ini</code>) でキーをグローバルに設定することもできます。
          その場合、統合は共有アカウント (<v-icon icon="mdi-earth" />) として表示されます。
          ただし、統合によっては API リクエスト数に上限があり、
          ユーザーが多いとすぐに使い切ってしまうおそれがあるため、この方法は推奨しません。
        </p>
        <p>
          各統合には、そのステータスが表示されます。
        </p>
        <ul class="mb-4">
          <li><v-icon icon="mdi-key-alert-outline" /> <strong>キーが必要</strong> - 認証情報が必要ですが、まだ設定されていません</li>
          <li><v-icon icon="mdi-check-circle" /> <strong>設定済み</strong> - 自分の認証情報で設定されています</li>
          <li><v-icon icon="mdi-earth" /> <strong>共有アカウント</strong> - 管理者がグローバルに設定しています。自分のアカウントを使う場合は、設定を入力してください</li>
          <li><v-icon icon="mdi-key-alert" /> <strong>キーが不完全</strong> - 認証情報の設定が一部しか入力されていません</li>
          <li><v-icon icon="mdi-key-outline" /> <strong>キーは任意</strong> - 認証情報がなくても動作しますが、キーを設定すると上限が緩和されたり、より多くのデータを取得できたりする場合があります</li>
          <li><v-icon icon="mdi-check" /> <strong>キー不要</strong> - そのまま使用できます</li>
          <li><v-icon icon="mdi-cancel" /> <strong>無効</strong> - 自分でこの統合を無効にしています</li>
          <li><v-icon icon="mdi-lock" /> <strong>ロック中</strong> - 管理者がロックしています (下記参照)</li>
        </ul>
        <p>
          統合を展開すると、その設定を入力できます。
          統合を無効にするには、無効のチェックボックスをオンにします。
          無効にした統合は、Cont3xt メインページの統合パネルに表示されなくなり、
          その統合に対して API リクエストが発行されることもなくなります。
        </p>
        <p>
          「生データ編集」ボタンを使うと、すべての統合設定を INI 形式でまとめて編集できます。
        </p>
        <p>
          ホーム (<v-icon icon="mdi-home" />) ボタンを押すと、その統合のホームページ
          (ある場合) に移動します。統合に詳しくないユーザーが、ドキュメントを参照して
          理解を深めるのに役立ちます。
        </p>
        <p>
          検索バーを使って、統合を名前で検索できます。
        </p>
        <p>
          管理者は、設定ファイルで統合をロック (<v-icon icon="mdi-lock" />) できます。
          統合をロックするには、その統合のセクションで <code>locked = true</code> を設定します。
          ロックされた統合は、グローバルに設定された設定を使用します (上記の <v-icon icon="mdi-earth" /> を参照)。
          ユーザーはロックされた統合を更新できません。
          ロックされた統合に対して以前に行った設定は無視され、グローバル設定が優先されます。
        </p>
      </div> <!-- /integrations -->

      <!-- overviews -->
      <div v-if="visibleTab === 'overviews'">
        <!-- this page should be updated if the card format section of descriptions.txt is changed -->
        <h3>
          <v-icon
            class="me-2"
            icon="mdi-file" />
          概要
        </h3>

        <p>概要を使うと、お気に入りのフィールドをすべて 1 か所で確認できます！</p>

        <p>
          あらかじめ用意されたシステムデフォルトを使うことも、<a
            class="no-decoration"
            href="settings#overviews">自分で作成する</a>こともできます！
        </p>

        <p>検索を実行すると、その <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />itype</span> でデフォルトに選択されている概要が、カードパネルに最初に表示されます。</p>

        <p>
          <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />itype</span> のデフォルトを変更するには、<v-icon
            icon="mdi-star"
            class="text-warning" /> アイコンを押します。このアイコンは、<a
              class="no-decoration"
              href="settings#overviews">概要の設定</a>ページと、検索中に表示される
          <v-btn
            size="small"
            color="secondary"
            flat
            disabled>
            <v-icon
              icon="mdi-file"
              class="me-1" /> 概要セレクター <v-icon
                icon="mdi-menu-down"
                class="ms-1" />
          </v-btn> のどちらにもあります。
        </p>

        <p>概要のフィールドは、表示に必要な統合とデータがそろっていれば表示されます。</p>
        <hr class="w-100">
        <h5>既存フィールドの設定</h5>
        <p>フィールドの取得元となる統合と、フィールドのラベルを指定するだけです。</p>

        <h5>カスタムフィールドの設定</h5>
        <p>カスタムフィールドを作成するには、統合名とフィールドを <code>Custom</code> に設定します。カスタム設定用の JSON 編集ボックスが開くので、次の形式で記述します。</p>

        <h6>JSON カスタムフィールドの形式</h6>
        <ul>
          <li><strong>"label"</strong>: ユーザーに表示するフィールドのラベル</li>
          <li><strong>"field"</strong>: フィールドのデータへのパス (ドットを含められます)。未設定の場合、フィールドは <code>"label"</code> と同じになります。<span class="text-success">"table"</span> タイプの場合は、オブジェクト配列へのパスになります。</li>
          <li><strong class="text-secondary">"path"</strong>: field の代わりに使えます。フィールドのパスをあらかじめ文字列の配列に分割したものです (例: <code>"field": "foo.bar"</code> は <code>"path": ["foo", "bar"]</code> と同等です)</li>
          <li>
            <strong>"type"</strong>: 表示の種類を指定します。デフォルトは <span class="text-success">"string"</span> です
            <ul>
              <li><span class="text-success">"string"</span>: 通常の文字列として表示します</li>
              <li><span class="text-success">"url"</span>: クリックできるようにする URL</li>
              <li><span class="text-success">"externalLink"</span>: 外部リンクへ移動するボタン</li>
              <li><span class="text-success">"table"</span>: <code>"field"</code> プロパティがオブジェクトの配列を指します。<code>"fields"</code> プロパティが必須です</li>
              <li><span class="text-success">"array"</span>: <code>"field"</code> プロパティが配列を指します。<code>"join"</code> が true でない限り、1 行に 1 項目ずつ表示します</li>
              <li><span class="text-success">"json"</span>: 生の JSON を表示します</li>
              <li><span class="text-success">"date"</span>: 日付の値</li>
              <li><span class="text-success">"ms"</span>: ミリ秒単位の時間の値</li>
              <li><span class="text-success">"seconds"</span>: 秒単位の時間の値</li>
              <li><span class="text-success">"dnsRecords"</span>: A/AAAA 以外の DNS レコードを表示します (DNS 統合で使用します。下の<i>例</i>を参照)</li>
            </ul>
          </li>
          <li>
            <strong>"fields"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: 列を作成するフィールドのリスト。形式はここで説明しているものと同じです
          </li>
          <li><strong>"defang"</strong>: true の場合、文字列を無害化 (defang) します。"http" を "hXXp" に、"." を "[.]" に変更します</li>
          <li>
            <strong>"pivot"</strong> <c3-badge variant="primary">
              element-of: table
            </c3-badge>: true の場合、このフィールドをテーブルのエントリの操作メニューに追加し、その値でクエリを置き換えられるようにします
          </li>
          <li>
            <strong>"join"</strong> <c3-badge variant="success">
              type: array
            </c3-badge>: この値を区切り文字として 1 行で表示します (例: <code>", "</code>)
          </li>
          <li>
            <strong>"fieldRoot"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: 配列内の各オブジェクトから目的のフィールドへのパス (ドットを含められます)。実質的に、ルートのオブジェクト配列を値またはサブオブジェクトの配列に変換します。
          </li>
          <li>
            <strong class="text-secondary">"fieldRootPath"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: fieldRoot の代わりに使えます。fieldRoot のパスをあらかじめ文字列の配列に分割したものです (例: <code>"fieldRoot": "foo.bar"</code> は <code>"fieldRootPath": ["foo", "bar"]</code> と同等です)
          </li>
          <li>
            <strong>"filterEmpty"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: true の場合、空 (null や undefined、および空の文字列/配列) の行や要素を取り除きます (デフォルトは true)
          </li>
          <li>
            <strong>"defaultSortField"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: このフィールドで行を並べ替えます
          </li>
          <li>
            <strong>"defaultSortDirection"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: <code>"defaultSortField"</code> と組み合わせて、この方向 (<code>"asc"</code> または <code>"desc"</code>) で行を並べ替えます
          </li>
          <li>
            <strong>"altText"</strong> <c3-badge variant="success">
              type: externalLink
            </c3-badge>: URL の代わりにツールチップに表示する任意のテキスト
          </li>
          <li>
            <strong>"noSearch"</strong> <c3-badge variant="primary">
              element-of: table
            </c3-badge>: 列を検索対象から外すためのブール値。デフォルトは false です (ただし <span class="text-success">"externalLink"</span> タイプでは true)
          </li>
          <li><strong>"postProcess"</strong>: データの値を加工する <span class="text-info cursor-help"><html-tooltip :html="postProcessorTip" />postProcessors</span> の配列</li>
        </ul>
        <h6>JSON カスタムフィールドの省略記法</h6>
        <p>オブジェクトの代わりに文字列を 1 つだけ指定すると、それが <code>"label"</code> と <code>"field"</code> の両方として使われます。</p>

        <p class="ma-0">
          つまり、
        </p>
        <textarea
          class="w-50"
          :value="overviewShorthandExample"
          :disabled="true"
          size="sm"
          rows="1" />
        <p class="ma-0">
          は次と同等です:
        </p>
        <textarea
          class="w-50"
          :value="JSON.stringify(overviewShorthandExampleExpanded, undefined, 2)"
          :disabled="true"
          size="sm"
          rows="4" />

        <hr class="w-100">
        <h6>例</h6>

        <p>参考になるフィールド設定の例をいくつか紹介します！</p>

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
          リンクグループ
        </h3>
        <p>
          さまざまなツールへピボットするためのリンクを作成しましょう！
          リンクグループは設定ページで設定でき、
          Cont3xt の結果の右側に表示されます。
        </p>
        <p class="mb-0">
          リンクにはプレースホルダーの値を使用でき、Cont3xt の結果の
          データで置き換えられます。
          <a
            @click="openView('general')"
            class="no-decoration cursor-pointer">日付フィールド</a>
          を更新すると、リンク内の日付プレースホルダーの値も更新されます。
        </p>
        <dl class="dl-horizontal">
          <dt>${indicator}</dt>
          <dd>検索クエリ (defang された表記は元に戻されます)</dd>
          <dt>${type}</dt>
          <dd>検索のタイプ (ip、url など)</dd>
          <dt>${numDays}</dt>
          <dd>「開始」入力と「終了」入力の間の日数</dd>
          <dt>${numHours}</dt>
          <dd>「開始」入力と「終了」入力の間の時間数</dd>
          <dt>${endTS}</dt>
          <dd>「終了」入力で指定した終了日時のタイムスタンプ (YYYY-MM-DDTHH:mm:ssZ)</dd>
          <dt>${startTS}</dt>
          <dd>「開始」入力で指定した開始日時のタイムスタンプ (YYYY-MM-DDTHH:mm:ssZ)</dd>
          <dt>${endDate}</dt>
          <dd>「終了」入力で指定した終了日 (YYYY-MM-DD)</dd>
          <dt>${startDate}</dt>
          <dd>「開始」入力で指定した開始日 (YYYY-MM-DD)</dd>
          <dt>${endEpoch}</dt>
          <dd>「終了」入力で指定した終了日時の、エポックからのタイムスタンプ (秒単位)</dd>
          <dt>${startEpoch}</dt>
          <dd>「開始」入力で指定した開始日時の、エポックからのタイムスタンプ (秒単位)</dd>
          <dt>${endSplunk}</dt>
          <dd>「終了」入力で指定した終了日時のタイムスタンプ (MM/DD/YYYY:HH:mm:ss)</dd>
          <dt>${startSplunk}</dt>
          <dd>「開始」入力で指定した開始日時のタイムスタンプ (MM/DD/YYYY:HH:mm:ss)</dd>
          <dt>${start|end, ...}</dt>
          <dd>
            リンク内の日付は書式を指定できます。日付の書式を指定するには <code>start</code> または <code>end</code> を使います。<strong>(下の「JSON のルール」を参照)</strong>
            <p class="m-0">
              <strong class="text-info">format</strong>
              使用したい日付の書式。ブラウザのタイムゾーンで表されます。デフォルトは "YYYY-MM-DD" です
            </p>
            <p class="m-0">
              <strong class="text-info">timeSnap</strong>
              日時を相対的に調整するための、任意のタイムスナップ。デフォルトは空です。(例: "+1d" は 1 日後、"-1w" は 1 週間前、など)
            </p>
            <p class="m-0">
              <strong>例 (ブラウザが UTC の場合):</strong>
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
              リンク内に値の配列を作成できます。配列は特別な機能で、さまざまなカスタマイズができます。
              <ul class="ma-0">
                <li>配列オプションの JSON にスペースを含めないでください</li>
                <li>二重引用符はバックスラッシュでエスケープします <code>\"</code></li>
                <li>バックスラッシュはバックスラッシュでエスケープします <code>\\</code></li>
                <li>JSON のキーは二重引用符で囲む必要があります</li>
                <li>JSON の値は二重引用符で囲む必要があります</li>
                <li>JSON の値は文字列でなければなりません</li>
                <li>JSON の値はカンマで区切る必要があります</li>
                <li><code>array</code> キーワードと配列オプションの JSON の間は、カンマ (<code>,</code>) で区切る必要があります</li>
                <li>配列オプションの JSON を解析できない場合、プレースホルダーはリンクから取り除かれます。JSON のどこが解析できないのかを正確に知るには、ブラウザの開発者コンソールを開いてください。</li>
              </ul>
            </div>
            <p class="ma-0">
              <strong class="text-info">iType<sup>*</sup></strong>
              配列に含める iType の値。必須 (ip, domain, url, email, hash, phone, text)
            </p>
            <p class="ma-0">
              <strong class="text-info">include</strong>
              "all" または "top"。"all" = 指定した iType のすべての値。"top" = 指定した iType の最上位の値。デフォルトは "all" です
            </p>
            <p class="ma-0">
              <strong class="text-info">sep</strong>
              値と値の間の区切り文字。デフォルトはカンマ (",") です
            </p>
            <p class="ma-0">
              <strong class="text-info">quote</strong>
              値を囲む引用符の文字。デフォルトはなし ("") です
            </p>
            <p class="ma-0">
              <strong>例:</strong>
              <br>
              <code>${array,{"iType":"ip"}}</code> = 10.0.0.1,10.0.0.2,10.0.0.3
              <br>
              <code>${array,{"iType":"ip","include":"top","sep":" OR ","quote":"\""}}</code> = "10.0.0.1" OR "10.0.0.2"
              <br>
              <code>${array,{"iType":"domain","include":"all","sep":"|","quote":"'"}}</code> = 'example.com'|'test.org'|'arkime.com'
            </p>
          </dd>
        </dl>

        <h5>JSON のルール</h5>
        <p class="mb-0">
          リンク内の日付と配列のオプションの書式指定には JSON を使います。
          JSON は有効な形式で、次のルールに従っている必要があります。
        </p>
        <ul>
          <li>配列オプションの JSON にスペースを含めないでください</li>
          <li>二重引用符はバックスラッシュでエスケープします <code>\"</code></li>
          <li>バックスラッシュはバックスラッシュでエスケープします <code>\\</code></li>
          <li>JSON のキーは二重引用符で囲む必要があります</li>
          <li>JSON の値は二重引用符で囲む必要があります</li>
          <li>JSON の値は文字列でなければなりません</li>
          <li>JSON の値はカンマで区切る必要があります</li>
          <li><code>array</code> キーワードと配列オプションの JSON の間は、カンマ (<code>,</code>) で区切る必要があります</li>
          <li>配列オプションの JSON を解析できない場合、プレースホルダーはリンクから取り除かれます。JSON のどこが解析できないのかを正確に知るには、ブラウザの開発者コンソールを開いてください。</li>
        </ul>

        <h5>例</h5>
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
  name: 'Cont3xtHelpJa',
  mixins: [helpPage],
  data () {
    return {
      tabTitles: {
        general: '全般',
        integrations: '統合',
        overviews: '概要',
        linkgroups: 'リンクグループ'
      },
      itypeTip: 'インジケーターのタイプ (<code>domain</code>、<code>ip</code>、<code>url</code>、<code>email</code>、<code>phone</code>、<code>hash</code>、<code>text</code> のいずれか)',
      postProcessorTip: '詳細は <a class="no-decoration" href="https://github.com/arkime/arkime">Arkime GitHub</a> の <code>cont3xt/descriptions.txt</code> を参照してください',
      // one for each of the examples in helpPage.js, in the same order
      exampleDescriptions: [
        'DNS レコード',
        'Shodan の Tags 配列',
        'URL Scan のレポートへのリンク',
        'Censys の Services テーブル'
      ]
    };
  }
};
</script>
