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
        Arkime について
      </h3>
      <p class="lead">
        <strong>
          Arkime は、大規模環境に対応したオープンソースのフルパケットキャプチャ、インデックス作成、
          およびデータベースシステムです。
        </strong>
      </p>
      <p class="lead">
        Arkime は、ネットワークトラフィックを標準の PCAP 形式で保存してインデックス化し、
        インデックスによる高速なアクセスを提供することで、既存のセキュリティ基盤を
        強化します。Arkime は直感的な UI/UX を備えており、
        疑わしいインシデントの分析にかかる時間を短縮します。
        Arkime は侵入検知システム (IDS) を置き換えるものではなく、IDS と連携してネットワークトラフィックの全体像をより完全に把握できるようにするものです。
      </p>

      <hr>

      <!-- LINKS -->
      <h3 id="links">
        <v-icon icon="mdi-link" />&nbsp;
        リンク
      </h3>
      <v-row>
        <v-col
          cols="12"
          sm="12">
          <a href="https://arkime.com"><v-icon
            icon="mdi-home"
            class="mr-1" />Arkime ホーム</a> |
          <a href="https://arkime.com/faq"><v-icon
            icon="mdi-frequently-asked-questions"
            class="mr-1" />FAQ</a> |
          <a href="https://arkime.com/learn"><v-icon
            icon="mdi-book-open-variant"
            class="mr-1" />ドキュメント</a> |
          <a href="https://github.com/arkime/arkime"><v-icon
            icon="mdi-github"
            class="mr-1" />GitHub</a> |
          <a href="https://slackinvite.arkime.com/"><v-icon
            icon="mdi-slack"
            class="mr-1" />Slack に参加</a> |
          <a href="https://arkime.com/sponsor"><v-icon
            icon="mdi-heart-outline"
            class="mr-1" />Arkime を支援</a>
        </v-col>
      </v-row>

      <hr>

      <!-- CREDITS -->
      <h3 id="credits">
        <v-icon icon="mdi-license" />&nbsp;
        クレジット
      </h3>
      <p>
        Arkime は
        <a href="https://github.com/arkime/arkime/blob/main/LICENSE">Apache License 2.0</a>
        のもとでライセンスされており、ほかの多くのオープンソースプロジェクトを利用して構築されています。
        それらのライセンスは、このバージョン (<a :href="releaseUrl">{{ releaseTag }}</a>) の
        <a :href="`${releaseDownloadUrl}/NOTICE.txt`">サードパーティ通知</a>
        と
        <a :href="`${releaseDownloadUrl}/arkime-sbom.cdx.json`">ソフトウェア部品表 (SBOM)</a>
        に記載されています。
      </p>
      <p>
        セッションの Shark タブは、<a href="https://www.wireshark.org">Wireshark</a> の tshark を実行します。
        tshark は GPL-2.0-or-later でライセンスされた別のプログラムです。
        Arkime は tshark をリンクしていません。
        Arkime のパッケージ (rpm, deb, apk, pkg, ...) には tshark は含まれておらず、OS、またはオプションの
        tshark-arkime パッケージから提供されます。このパッケージは、Arkime プロジェクトが無改変の Wireshark ソースからビルドしたものです。
        Arkime の Docker イメージには tshark-arkime が含まれています。
        Wireshark は Wireshark Foundation の登録商標であり、Arkime は同団体と提携関係にありません。
      </p>
      <p v-if="tshark.admin && tshark.path">
        <v-icon
          icon="mdi-check-circle"
          color="success" />
        この viewer は <code>{{ tshark.path }}</code> の tshark {{ tshark.version }} を実行しています。
        Arkime が受け付ける tshark のバージョンは、{{ tsharkMinText }}です。それより古いものは、セキュリティ修正が含まれていないためスキップされます。
      </p>
      <v-alert
        v-else-if="tshark.admin"
        type="warning"
        variant="tonal"
        density="compact"
        class="mb-4">
        <strong>使用できる tshark が見つからなかったため、Shark タブは表示されません。</strong>
        tshark ({{ tsharkMinText }}) をインストールしてください。たとえば tshark-arkime パッケージをインストールすると、
        <code>/opt/arkime/bin/tshark</code> に配置されます。
        別の場所にある場合は、viewer の設定で
        <a href="https://arkime.com/settings#tsharkPath"><code>tsharkPath</code></a>
        にその場所を指定してから、viewer を再起動してください。
        <div v-if="tshark.searched?.length">
          検索した場所: <code>{{ tshark.searched.join(', ') }}</code>
        </div>
        <div
          v-for="reason in tshark.skipped"
          :key="reason">
          スキップ: {{ reason }}
        </div>
      </v-alert>
      <p>
        パケットタブでは、パケットを <a href="https://github.com/gchq/CyberChef">CyberChef</a> で開くことができます。
        CyberChef は Arkime に同梱されており、Apache License 2.0 でライセンスされています。
      </p>
      <p>
        Suricata、Zeek、OpenSearch、Elasticsearch、ClickHouse、PostgreSQL、SQLite などのその他の製品名は、
        それぞれの所有者の商標である場合があります。これらの名称の使用は、提携や推奨を意味するものではありません。
      </p>

      <hr>

      <!-- NAVIGATION -->
      <h3 id="navigation">
        <v-icon icon="mdi-compass-outline" />&nbsp;
        ナビゲーション
      </h3>
      <p>
        すべてのページの上部にあるナビゲーションバーから、Arkime、セッション、SPI View、SPI Graph、
        ハント、検知、Featherprint の各ページに移動できます。
        その他のページは、これらのリンクに続く最後の項目であるシステムメニューと、バーの右側にあるユーザーメニューにあります。
        一部の項目は、アクセス権がある場合にのみ表示されます。
        ハントにはパケット検索の権限が必要です。検知、Featherprint、ファイル、統計はユーザーごとに非表示にできます。
        アップロードは、管理者がアップロードコマンドを設定しており、かつアップロード用のロールを持っている場合にのみ表示されます。
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-help-circle" /> ヘルプ</dt>
        <dd>フクロウのロゴとヘルプボタンを押すと、このヘルプページが、現在表示しているページに対応するセクションで開きます。</dd>
        <dt>システム</dt>
        <dd>
          システムメニューには、ファイル、統計、アップロードの各ページと、
          管理の下にユーザー、ロール、バナー、データベース、Featherprint、設定を表示の各ページがあります。
          このメニューは、少なくとも 1 つのページを使用できる場合にのみ表示されます。
          <a
            href="help#admin"
            class="no-decoration">管理セクション</a>を参照してください。
        </dd>
        <dt>バージョン</dt>
        <dd>カーソルを合わせると、ビルド情報を確認でき、新しい Arkime リリースがあるかどうかもチェックできます。</dd>
        <dt><v-icon icon="mdi-account-circle" /> ユーザーメニュー</dt>
        <dd>設定ページと履歴ページ、およびユーザーインターフェースの言語を変更する言語選択があります。選択した言語はこのブラウザに保存されます。</dd>
        <dt><v-icon icon="mdi-information" /> アプリ情報</dt>
        <dd>データベースのヘルス状態に応じて色が変わります。カーソルを合わせると、自分のユーザーと、データベースのバージョンおよびステータスが表示されます。</dd>
        <dt><v-icon icon="mdi-chevron-up-circle" /> ツールバー</dt>
        <dd>現在のページの検索バー、ツールバー、グラフ、マップを隠して (または表示して)、表示領域を広げます。</dd>
        <dt>フッター</dt>
        <dd>直前の検索または更新で最も遅かったクエリの所要時間を表示します。クリックすると、各クエリの時間を確認できます。</dd>
        <dt><v-icon icon="mdi-lightbulb-on-outline" /> ヘルプノート</dt>
        <dd>
          左下隅に表示されるカードで、現在のページに関するヒントと、このページへのリンクが載っています。
          矢印を使ってヒントを順に切り替えられます。
          <v-icon icon="mdi-close" /> を押すと次にページを読み込むまでしまっておけます。
          「閉じる」はそのメッセージを今後表示しなくなり、「すべて非表示」はすべてのメッセージを今後表示しなくなります。
        </dd>
      </dl>

      <hr>

      <!-- SEARCH BAR -->
      <h3 id="search">
        <v-icon icon="mdi-magnify" />&nbsp;
        検索バー
      </h3>
      <div>
        <p>
          Arkime、セッション、SPI View、SPI Graph、ハントの各ページは、ページ上部の検索バーを共有しています。
          Arkime では、以下で説明するシンプルなクエリ言語を使って検索を組み立てます。
          そのほかのページには、それぞれ専用のフィルターボックスがあります。
        </p>
        <h6 id="searchControls">
          <v-icon icon="mdi-magnify" />&nbsp;
          検索バーのコントロール
        </h6>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-magnify" /> 検索式</dt>
          <dd>
            クエリを入力し、Enter キーを押すか「検索」をクリックします。
            入力に合わせて、フィールド名 (最近使ったフィールドが <v-icon icon="mdi-history" /> 付きで最初に表示されます)、
            演算子、データベース内の値 (2 文字入力した後)、<code>EXISTS!</code>、国コード、ビュー名、<code>$shortcuts</code> の候補が表示されます。
            上下キーで候補を移動し、Tab キーまたは Enter キーで選択し、Esc キーでリストを閉じます。
          </dd>
          <dt><v-icon icon="mdi-arrow-expand" /> 展開</dt>
          <dd>長い検索式を編集するための大きなテキスト領域を開きます。</dd>
          <dt><v-icon icon="mdi-content-save" /> 保存</dt>
          <dd>検索式を新しい<a href="help#views">ビュー</a>として保存します。</dd>
          <dt><v-icon icon="mdi-close" /> クリア</dt>
          <dd>検索式をクリアします。</dd>
          <dt><v-icon icon="mdi-clock-outline" /> 時間範囲</dt>
          <dd>時間のコントロールを開きます。<a href="help#timebounding">時間範囲</a>を参照してください。</dd>
          <dt><v-icon icon="mdi-database" /> クラスター</dt>
          <dd>マルチビューアの場合のみ表示されます。検索するクラスターを選択します。ハントページでは、一度に 1 つのクラスターしか検索できません。</dd>
          <dt><v-icon icon="mdi-eye" /> ビュー</dt>
          <dd>ビューを適用、作成、編集します。<a href="help#views">ビュー</a>を参照してください。</dd>
          <dt><v-icon icon="mdi-menu-down" /> アクション</dt>
          <dd>セッションページのみ。セッションをエクスポート、タグ付け、削除、送信します。<a href="help#actions">アクション</a>を参照してください。</dd>
          <dt><v-icon icon="mdi-cog" /> 可視化</dt>
          <dd>
            セッションと SPI View のみ。
            「グラフとマップを固定」を選ぶと、スクロールしてもグラフとマップ (セッションページでは列ヘッダーも) がページ上部に表示されたままになります。
            「グラフとマップを隠す」を選ぶと、グラフとマップの取得をやめるため、大規模なクエリが高速になります。
            時間範囲が、クラスターでグラフをデフォルトで取得する期間より長い場合、ボタンは「可視化データを取得」に変わります。
            このボタンで、このクエリに対してのみ、このブラウザセッションの間、またはこのブラウザで常に、グラフを取得できます。
          </dd>
        </dl>
        <h6 id="basic">
          <v-icon icon="mdi-magnify" />&nbsp;
          基本クエリ
        </h6>
        <p>
          検索は、フィールド名、演算子、値を使って行います。
          これは検索式と呼ばれることもあります。(例: <code>ip.src == 1.2.3.4</code>)
        </p>
        <dl class="dl-horizontal">
          <dt>フィールド</dt>
          <dd>
            サポートされているすべてのフィールドと演算子の一覧は、<a
              href="help#fields"
              class="no-decoration">下の表</a>を参照してください。
          </dd>
          <dt>グループ化</dt>
          <dd>かっこを使って検索条件をグループ化できます (例: <code>field1==value1 &amp;&amp; (field2==value2 || field3==value3)</code>)。</dd>
          <dt>論理演算子</dt>
          <dd>検索条件は AND (&amp;&amp;) と OR (||) で組み合わせます。条件やグループを否定するには <code>!</code> を使います (例: <code>!(ip.dst == 10.0.0.0/8)</code>)。</dd>
          <dt>OR リストクエリ</dt>
          <dd>角かっことカンマ区切りの値を使うと、フィールド内で列挙した値のいずれか (ANY) を検索できます (例: <code>field==[value1,value2,value3]</code>)。</dd>
          <dt>AND リストクエリ</dt>
          <dd>逆向きの角かっこを使うと、フィールド内で列挙した値のすべて (ALL) を検索できます (例: <code>field==]value1,value2,value3[</code>)。</dd>
        </dl>
      </div>
      <div>
        <h6 id="timebounding">
          <v-icon icon="mdi-clock-outline" />&nbsp;
          時間範囲
        </h6>
        <p>
          すべてのクエリには開始時刻と終了時刻が必要です。
          時間ボタン ( <v-icon icon="mdi-clock-outline" /> ) には「過去 1 時間」のように現在の範囲が表示されています。このボタンをクリックすると、時間のコントロールが開きます。
        </p>
        <dl class="dl-horizontal">
          <dt>プリセット</dt>
          <dd>
            15 分から 1 年までの相対的な範囲と、「すべて（注意）」があります。
            いずれかを選ぶとすぐに検索が実行され、相対的な範囲は新しい検索のたびに計算し直されます。
            クエリ時間制限より長いプリセットは表示されません。
          </dd>
          <dt>開始 / 終了</dt>
          <dd>
            正確な時刻を <code>YYYY/MM/DD HH:mm:ss</code> の形式で入力するか、カレンダーと時刻のピッカーを使います。
            ISO 8601 形式の時刻や、末尾のタイムゾーン (<code>Z</code>、<code>+02:00</code>、<code>EDT</code>、<code>America/New_York</code>) も受け付けます。
            <v-icon icon="mdi-skip-previous" /> ボタンと <v-icon icon="mdi-skip-next" /> ボタンで、1 日の始まりまたは終わりに移動します。
            正確な時刻は、「検索」をクリックしたときに反映されます。
          </dd>
          <dt>境界設定</dt>
          <dd>セッションを時間範囲とどのように照合するかを指定します。下記を参照してください。</dd>
          <dt>インターバル</dt>
          <dd>
            グラフの 1 本のバーまたは 1 つの点が表す時間の長さです。自動、秒、分、時間、日、週から選びます。
            自動を選ぶと、時間範囲に応じてバケットサイズが決まります。
          </dd>
        </dl>
        <p>
          どのセッションにも最初のパケット、最後のパケット、データベースのタイムスタンプがあるため、Arkime では
          セッションの照合方法を選択できます。
        </p>
        <dl class="dl-horizontal">
          <dt>最初のパケット</dt>
          <dd>セッションで最初に受信したパケットのタイムスタンプ。</dd>
          <dt>最後のパケット</dt>
          <dd>セッションで最後に受信したパケットのタイムスタンプ。これがデフォルトです。</dd>
          <dt>境界内</dt>
          <dd>セッションの最初のパケットと最後のパケットのタイムスタンプが、両方とも時間枠の内側にある必要があります。</dd>
          <dt>セッション重複</dt>
          <dd>最初のパケットのタイムスタンプが時間枠の終わりより前で、かつ (AND) 最後のパケットのタイムスタンプが時間枠の始まりより後である必要があります。</dd>
          <dt>データベース</dt>
          <dd>セッションがデータベースに書き込まれたときのタイムスタンプ。これは、最後のパケットを受信してから数分後 (AFTER) になることがあります。</dd>
        </dl>
      </div>
      <div>
        <h6 id="stringSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          文字列検索
        </h6>
        <p>
          Arkime では、文字列フィールドは複数の方法で検索できるという点で特別です。
          フィールドがインデックス化されるとき、大文字と小文字が正規化される場合とされない場合があります。これについては
          <a
            href="help#fields"
            class="no-decoration">下のフィールド表</a>に記載されています。
          文字列検索には次の種類があります。
        </p>
        <dl class="dl-horizontal">
          <dt>ワイルドカード</dt>
          <dd>
            式の中に <code>*</code> があると、ワイルドカードによる一致を
            使うものとみなされます。サポートされているワイルドカードは、<code>*</code>
            (空文字列を含む任意の文字列に一致) と、
            <code>?</code> (任意の 1 文字に一致) です。ワイルドカードクエリは、
            (フィールドで有効な場合は大文字と小文字を正規化した後の) 文字列全体に対して
            実行されます。たとえば
            <code>http.uri == "www.f*k.com"</code> は、www.fork.com または www.frack.com を含む
            http.uri 文字列に一致します。
          </dd>
          <dt>正規表現</dt>
          <dd>
            正規表現クエリはスラッシュで囲む必要があり、常に
            アンカーされます。そのため、ほとんどの場合、正規表現クエリの先頭と
            末尾に <code>.*</code> を含めることになります。正規表現クエリは、
            (フィールドで有効な場合は) 大文字と小文字を正規化した後の文字列全体に対して実行されます。
            例: <code>http.uri == /.*www\.f.*k\.com.*/</code>。正規表現には
            Lucene の実装が使われており、PCRE の機能の大半はサポートされていません。
            ES の <a href="https://www.elastic.co/guide/en/elasticsearch/reference/current/regexp-syntax.html">Regexp Syntax</a> ガイドを参照してください。
          </dd>
          <dt>OR リスト</dt>
          <dd>
            Arkime では、OR リストは複数の OR クエリを短く書くための方法として使われます。
            ワイルドカードや正規表現の文字列を含むリストは、ワイルドカード/正規表現として処理されます。
            たとえば、<code>(protocols == http || protocols == s*)</code> の代わりに <code>protocols == [http,s*]</code> を使います。
            このクエリは、protocols フィールドに 'http' と完全に一致する値、または (OR) 's' で始まる値のいずれかを含むセッションを検索します。
            多くの場合、OR リストを使うほうが、<code>||</code> を使うよりもシステムで高速に処理できます。
          </dd>
          <dt>AND リスト</dt>
          <dd>
            Arkime では、AND リストは複数の AND クエリを短く書くための方法として使われます。
            ワイルドカードや正規表現の文字列を含むリストは、ワイルドカード/正規表現として処理されます。
            たとえば、<code>(protocols == http &amp;&amp; protocols == s*)</code> の代わりに <code>protocols == ]http,s*[</code> を使います。
            このクエリは、protocols フィールドに 'http' と完全に一致する値と、(AND) 's' で始まる値の両方を含むセッションを検索します。
            多くの場合、AND リストを使うほうが、<code>&amp;&amp;</code> を使うよりもシステムで高速に処理できます。
          </dd>
        </dl>
        <h6 id="ipSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          IP 検索
        </h6>
        <p>
          IP 検索は非常に柔軟で、完全な IP アドレス、IP アドレスの一部、
          または CIDR 表記を使って実行できます。ポート番号を含む
          フィールドでは、いずれの IP 表記でも、その後ろにコロン (ip4) または
          ドット (ip6) とポート番号を続けることで、クエリをさらに絞り込めます。ポートも
          それ自体が検索対象であり、直接検索できます。例:
          <code>ip == 1.2.3.0/24:80</code>。このクエリは、1.2.3.0/24 の CIDR 範囲内の IP アドレスを含み、かつセッション中にポート 80 を使用しているすべてのセッションを検索します。
          IP 検索は、異なる表記が混在した IP のリストでも実行できます。OR リストと AND リストの両方がサポートされています: <code>ip == [1.2.3.4,5.6.7.8,1.3.0.0/16]</code>
          ipv4 または ipv6 のトラフィックだけを見つけたい場合は、これらのトークンを使って検索できます: <code>ip.src == ipv6</code>
        </p>
        <h6 id="numericSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          数値検索
        </h6>
        <p>
          数値フィールドでは、デフォルトの「等しい」「等しくない」というクエリの種類に加えて、
          単純な範囲演算子も使えます。たとえば、転送バイト数が 10000 以下のイベントを表示するには、
          次のクエリを使います: <code>bytes &lt;= 10000</code>。
          数値フィールドでは OR リストと AND リストの両方もサポートされています。例: <code>port == [80,443,23]</code>
        </p>
        <h6 id="dateSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          日付検索
        </h6>
        <p>
          日付フィールドでは、デフォルトの「等しい」「等しくない」に加えて、
          単純な範囲演算子も使えます。例: <code>starttime == "2004/07/31 05:33:41"</code>。
          単純な OR/AND クエリ用に、OR リストと AND リストの両方もサポートされています。例:
          <code>stoptime == ["2004/07/31 05:33:41","2004/07/31 06:33:41"]</code>。
          ただし通常は、検索バーの
          <a
            href="help#timebounding"
            class="no-decoration">時間範囲</a>
          コントロールを使うほうがはるかに簡単です。
          <strong>重要</strong>: starttime や stoptime を使っても、クエリ全体の
          <a
            href="help#timebounding"
            class="no-decoration">時間範囲</a>
          は変わり<strong>ません</strong>。
          最後に、相対的な日付と、任意のスナップ指定を、
          Splunk の構文で指定できます。
        </p>
        <ul>
          <li>
            文字列の先頭にプラス (+) またはマイナス (-) を付けて、現在時刻からの
            オフセットを示します。
          </li>
          <li>
            時間の長さを数値と単位で指定します。
            使用できる時間の単位は次のとおりです。
            <ul>
              <li>
                <strong>秒:</strong> s, sec, secs, second, seconds
              </li>
              <li>
                <strong>分:</strong> m, min, minute, minutes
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
                <strong>月:</strong> mon, month, months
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
        <h6 id="fieldExistsSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          フィールドの存在検索
        </h6>
        <p>
          セッションでフィールドが設定されているかどうかは、特別な比較値を使った
          <code>field == EXISTS!</code> または (OR) その否定の <code>field != EXISTS!</code> で確認できます。
          たとえば、証明書に発行者のコモンネームがなく、発行者の組織名は
          あることを確認するには、次のクエリを使用できます:
          <code>cert.issuer.cn != EXISTS! &amp;&amp; cert.issuer.on == EXISTS!</code>
        </p>
        <h6 id="shortcutSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          ショートカット
        </h6>
        <p>
          ショートカットは、IP のリストなどの値のリストに名前を付けたもので、検索で値の代わりに使用できます:
          <code>ip.src == $MY_IPS</code>。検索バーに <code>$</code> を入力すると、使用できるショートカットが表示されます。
          存在しないショートカットを指定するとエラーになります。
          ショートカットは<a href="help#settings">設定</a>で作成、共有します。
        </p>
        <h6 id="examples">
          <v-icon icon="mdi-magnify" />&nbsp;
          例
        </h6>
        <div class="mt-2">
          ロシア (RU) または中国 (CN) が関係し、ポート 80 を使用していて、
          かつ "com" を含むホスト名を持つすべてのセッションを検索します:
          <pre>(country == RU || country == CN) &amp;&amp; port == 80 &amp;&amp; host == *com</pre>
        </div>
        <div class="mt-2">
          タイプが "text/plain" で、カナダ (CA) が関係し、
          パケット数が 20 未満のすべてのセッションを検索します:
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
        Arkime ページはダッシュボードです。グリッド状に並んだウィジェットが、それぞれ現在の検索と時間範囲をチャートにします。
        各ウィジェットは、検索バーの式に、ダッシュボードフィルターと、ウィジェット自身のフィルターまたはビューを加えて検索します。
        viewer を開いたときにセッションではなくこのページを表示するには、
        <a href="help#settings">設定</a>で開始ページを Arkime に設定します。
      </p>
      <p>
        <em>
          <strong>注意:</strong>
          ダッシュボードが一度に検索できる時間の長さには制限があります (管理者が
          <code>dashboardMaxQueryDays</code> を変更していなければ 7 日)。それより長い時間範囲、または「すべて」を指定すると、ウィジェットは読み込まれず、その理由を示す警告が表示されます。
        </em>
      </p>
      <div>
        <h6 id="dashboards">
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          ダッシュボード
        </h6>
        <p>
          Arkime には組み込みのダッシュボードが付属しています。概要、接続、各プロトコル用のダッシュボードのほか、
          分析フォルダーには証明書、データベース、ファイル、ホスト、マルチキャスト、OT、ルーティング、セキュリティ、ソフトウェア、トンネルがあります。
          Suricata や Zeek Intel などのプラグインは、そのフィールドが存在するようになると、独自のダッシュボードを追加します。
          組み込みのダッシュボードは変更できませんが、コピーを保存して、そのコピーを変更できます。
          管理者は、エクスポートした <code>*.dashboard.json</code> ファイルを <code>dashboardsDir</code> ディレクトリに置くことで、ダッシュボードを追加できます。
        </p>
        <p>
          このページは、URL で指定されたダッシュボード (<code>?dashboard=&lt;id&gt;</code>) を開きます。
          指定がなければ自分のデフォルトダッシュボードを、それもなければ概要を開きます。
          ダッシュボードメニューでダッシュボードに星印を付けると、それが自分のデフォルトになります。
        </p>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-palette" /> パレット</dt>
          <dd>チャートで使うカラーパレットを選択します。</dd>
          <dt><v-icon icon="mdi-plus" /> ウィジェットを追加</dt>
          <dd>ウィジェットを追加し、ウィジェットエディタを開きます。</dd>
          <dt><v-icon icon="mdi-content-save" /> ダッシュボード</dt>
          <dd>
            組み込みのダッシュボードと保存済みのダッシュボードを (フォルダーごとにまとめて) 一覧表示し、クリックしたものを読み込みます。
            ここから、新しいダッシュボードを作り始めたり、現在のダッシュボードを保存したり (新しいダッシュボードとして保存することもできます)、
            ダッシュボードを JSON としてインポートまたはエクスポートしたり、すべてのチャートを PNG としてエクスポートしたり、ブラウザの印刷ダイアログを使ってダッシュボードを PDF として保存したり、
            デフォルトを設定したり (<v-icon icon="mdi-star-outline" />)、自分のダッシュボードを編集または削除したりすることもできます。
            ダッシュボードは、ロールやユーザーと、それぞれ閲覧または編集の権限を付けて共有でき、フォルダーに整理できます。
          </dd>
          <dt><v-icon icon="mdi-cog" /> 設定</dt>
          <dd>
            ダッシュボードの設定です。ダッシュボードフィルターは、このダッシュボードのすべてのウィジェットに追加される検索式です。
            設定されている場合は、<v-icon icon="mdi-filter-outline" /> チップにその内容が表示されます。
          </dd>
          <dt><v-icon icon="mdi-tune-variant" /> コントロール</dt>
          <dd>ダッシュボードのフィルターコントロールで選択されている値を表示します。チップの <v-icon icon="mdi-close" /> を押すと、選択がクリアされます。</dd>
          <dt><v-icon icon="mdi-cancel" /> キャンセル</dt>
          <dd>読み込みをキャンセルします。完了しなかったウィジェットは、その後「失敗をすべて再試行」で読み込み直せます。</dd>
          <dt><v-icon icon="mdi-refresh-auto" /> 自動更新</dt>
          <dd>30 秒から 1 時間までのタイマーで、すべてのウィジェットを読み込み直します。ページが非表示の間は実行されません。</dd>
        </dl>
        <p>
          自分のダッシュボードと自分に共有されたダッシュボードは、
          <a href="help#settings">設定</a>でも名前の変更、共有の変更、並べ替え、削除ができます。
        </p>
        <h6 id="widgets">
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          ウィジェット
        </h6>
        <ul>
          <li>ウィジェットは <v-icon icon="mdi-drag-vertical" /> をドラッグして移動でき、右端または下端をドラッグしてサイズを変更できます (幅は 1 から 4 列、高さは 1 から 8 行)。</li>
          <li>ウィジェットのタイトルをクリックすると、同じグラフが SPI Graph で、または同じセッションがセッションページで開きます。</li>
          <li><v-icon icon="mdi-information-outline" /> は、ウィジェットがどのように設定されているかを表示します。</li>
          <li>
            <v-icon icon="mdi-dots-vertical" /> メニューでは、ウィジェットの編集、SPI Graph またはセッションで開く、
            <a href="help#savedGraphs">SPI Graph の保存したグラフ</a>として保存、PNG または CSV としてダウンロード、クエリの所要時間の表示、ウィジェットの削除ができます。
          </li>
          <li>チャート内の値をクリックすると、<a href="help#valueMenu">値メニュー</a>が開きます。タイムライン上をドラッグすると、時間範囲を変更できます。</li>
        </ul>
        <p>
          チャートのウィジェットは、<a href="help#spigraphTypes">SPI Graph のグラフタイプ</a>と同じです
          (ただし、テーブルはテーブル（ユニーク）とテーブル（交差）に分かれています)。
          次のウィジェットはダッシュボードにだけあります。
        </p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>マップ</dt>
          <dd>世界地図。国は、セッション数または任意のメトリックに応じて色分けされます。</dd>
          <dt>メトリック</dt>
          <dd>検索に対する 1 つの大きな数値、またはフィールドの上位の値ごとに 1 つの数値を表示します。任意で、トレンドラインや、前日または前週との比較も表示できます。</dd>
          <dt>ゲージ</dt>
          <dd>メトリックをゲージとして描画します。警告レベルと重大レベルを設定できます。</dd>
          <dt>セッションリスト</dt>
          <dd>一致したセッションをコンパクトなテーブルで表示します。列、ソート、行数を選択できます。</dd>
          <dt>キャプチャ統計</dt>
          <dd>キャプチャノードの現在の統計情報。</dd>
          <dt>時間情報</dt>
          <dd>検索の時間範囲と境界設定。</dd>
          <dt>Markdown</dt>
          <dd>メモ。見出し、太字、斜体、コード、リスト、リンクを使えます。</dd>
          <dt>ダッシュボード</dt>
          <dd>ほかのダッシュボードへのリンク。</dd>
          <dt>フィルターコントロール</dt>
          <dd>ダッシュボードを絞り込むための値を選択できます。下記を参照してください。</dd>
        </dl>
        <p>
          ウィジェットエディタでは、ウィジェットのタイトル、ビュー (タイプ)、1 つまたは複数のフィールドを設定します。さらにタイプに応じて、
          メトリックとその集計方法 (合計、平均、最小、最大、ユニーク数、中央値、または 90、95、99 パーセンタイル)、
          分割に使う 2 つ目のフィールド、積み上げバーまたはグループ化バー、向き、線形、対数、パーセントの軸、
          前日または前週との比較、警告レベルと重大レベル、数値のバケット、表示する値の数と順序、
          ウィジェットのサイズ、ウィジェット独自のフィルターまたはビューを設定します。SPI Graph の保存したグラフを基に作り始めることもできます。
        </p>
        <h6 id="dashboardVariables">
          <v-icon icon="mdi-tune-variant" />&nbsp;
          フィルターコントロール &amp; 変数
        </h6>
        <p>
          フィルターコントロールのウィジェットは、フィールドの上位の値 (とそのセッション数) のリスト、数値フィールドの範囲スライダー、
          またはテキストボックス (<code>*</code> ワイルドカードを使用可能) のいずれかです。
          選択した値は、すべてのウィジェットを絞り込むか、変数を設定するだけにすることができます。
          変数は、ウィジェットのタイトルやフィルター、またはダッシュボードフィルターの中で <code>${name}</code> として使用でき、選択した値に置き換えられます。
          何も選択していない場合、タイトルには「すべて」と表示され、フィルターのうち変数を使っている部分は取り除かれます。
          選択内容は URL に保持されるため、絞り込んだ状態のダッシュボードをリンクとして共有できます。
          チャート内の値をクリックしたときに、「この値でダッシュボードを絞り込む」が表示されることもあります。
        </p>
      </div>

      <hr>

      <!-- SESSIONS -->
      <h3 id="sessions">
        <v-icon icon="mdi-swap-horizontal" />&nbsp;
        セッション
      </h3>
      <p>
        Arkime のセッションページは、調査対象のセッションに関する詳細の大部分を
        アナリストが確認する場所です。<a href="help#search">検索バー</a>に検索を入力し、
        セッションを開いて、そのメタデータとパケットを確認します。
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-swap-horizontal" />&nbsp;
          ページング
        </h6>
        <p>
          検索バーの下にあるページングコントロールで、返されたセッションを 1 ページあたり 10 から 1,000 件 (デフォルトは 50 件) ずつ移動できます。
          「… エントリ中 … を表示中」というテキストにカーソルを合わせると、全部で何件のセッションが検索されたかを確認できます。
        </p>
        <h6 id="views">
          <v-icon icon="mdi-eye" />&nbsp;
          ビュー
        </h6>
        <p>
          「ビュー」は、既存のクエリに追加される検索式です。
          セッションの集合を絞り込むもので、データベースのビューに似ています。
          ビューは、アナリストが日常的に実行する、よく使う検索クエリに使用します。
          ビューはほかのユーザーやロールと共有できます。
        </p>
        <p>
          ユーザーは、現在のセッションの列設定をビューと一緒に保存できます。
          列設定付きで保存されたビューを適用すると、
          セッションテーブルの列も更新されます。
        </p>
        <p>
          また、検索式の入力欄の右にある保存
          ボタン ( <v-icon icon="mdi-content-save" /> ) をクリックすると、検索式を簡単にビューとして保存できます。
        </p>
        <div class="mt-2">
          ビューを表示するには、目のアイコンのボタン
          ( <v-icon icon="mdi-eye" /> ) をクリックします。このメニューでは、次のことができます。
          <ul>
            <li>
              ビューの名前をクリックして適用します。ビューが現在のクエリに重ねられ、検索が実行されます。
              セッションテーブルの列がビューと一緒に保存されていた場合は、テーブルの列も更新されます。
              ビューの使用をやめるには、「なし」をクリックします。共有されたビューには <v-icon icon="mdi-share-all" /> が付きます。
            </li>
            <li>
              「新しいビュー」 ( <v-icon icon="mdi-plus-circle" /> ) をクリックして、現在のクエリを新しいビューとして追加します。
            </li>
            <li>
              編集ボタンをクリックして、ビューを更新します。
              ( <v-icon icon="mdi-pencil-box" /> )
              ビューを編集または削除できるのは、そのビューの作成者か管理者だけです。
            </li>
            <li>
              削除ボタンをクリックして、ビューを削除します。
              ( <v-icon icon="mdi-trash-can-outline" /> )
            </li>
            <li>
              式を適用するボタンをクリックして、ビューの検索式を
              検索式の入力欄に入れます。( <v-icon
                icon="mdi-share"
                class="mdi-flip-h" /> )
              注意: これだけでは検索は実行されません。
            </li>
            <li>
              列を適用するボタンをクリックして、このビューの列設定を
              セッションテーブルに適用します。( <v-icon icon="mdi-view-column" /> )
              注意: これにより検索が実行され、セッションテーブルの列が更新されます。
            </li>
          </ul>
        </div>
        <h6 id="actions">
          <v-icon icon="mdi-menu-down" />&nbsp;
          アクション
        </h6>
        <div>
          検索バーの横にあるアクション ( <v-icon icon="mdi-menu-down" /> ) ボタンには、次の項目があります。
          <ol>
            <li>セッションのパケットを対象とする「PCAP をエクスポート」または「PCAPNG をエクスポート」。PCAPNG はすべてのインターフェースとリンクタイプを保持します。リンクタイプが混在することになる PCAP は拒否されます。</li>
            <li>セッションのフィールドを対象とする「CSV をエクスポート」。</li>
            <li>「タグを追加」または「タグを削除」。タグを付けたセッションは、後で <code>tags == "blah"</code> で検索できます。</li>
            <li>「データを削除」。パケットを消去したり、SPI データを削除したりします (データ削除の権限がある場合)。</li>
            <li>詳しい分析のために、セッションを別の Arkime クラスターに送信します (設定済みのクラスターごとに 1 項目)。</li>
            <li>「交差(Intersection)をエクスポート」。複数のフィールドのユニークな組み合わせを数え、結果を新しいタブで開きます。</li>
            <li>「定期クエリを作成」。ハントページの「定期クエリ」タブを新しいタブで開きます。</li>
          </ol>
          エクスポート、タグ付け、削除、送信のアクションは、開いているセッション、
          現在のページに表示されているセッション、または検索に一致するすべてのセッションに適用できます。
          リンクされたセグメントに分割された長いセッションの、ほかのセグメントを含めることもできます。
        </div>
        <h6 id="visualizations">
          <v-icon icon="mdi-chart-bar" />&nbsp;
          可視化
        </h6>
        <div>
          セッションページと SPI View ページでは、結果の上に検索のタイムライングラフが表示されます。
          グラフにカーソルを合わせると、コントロールが表示されます。
          <ul>
            <li>
              セッション、または<a href="help#settings">設定</a>で選択したタイムラインデータフィルター
              (デフォルトはパケット、バイト、データバイト) で表示します。
              パケット、バイト、データバイトでは、送信元と送信先が異なる色で表示されます。
            </li>
            <li>ラインまたはバー、リニアまたは対数スケール。</li>
            <li>
              グラフ上をクリックしてドラッグすると、その時間帯に絞り込めます。
              注意: これにより新しいクエリが実行されます。
            </li>
            <li>
              <v-icon icon="mdi-magnify-plus" /> と <v-icon icon="mdi-magnify-minus" /> で拡大・縮小し、
              <v-icon icon="mdi-chevron-left" /> と <v-icon icon="mdi-chevron-right" /> で、ドロップダウンで選択した量だけ
              時間を前後に移動します。注意: これらの操作により新しいクエリが実行されます。
            </li>
            <li>
              「キャプチャ再起動」は、過去およそ 10 日間について、
              キャプチャノードが起動するたびに破線を描きます。
              この目印を使うことで、セッションについて誤った推測をするのを避けられます。
              キャプチャプロセスが再起動すると、プロトコルの状態に関する情報が
              失われ、セグメント数のカウントもやり直されるためです。
            </li>
            <li>「スパン(Spanning)」は、各セッションを 1 つの時間バケットだけでなく、またがっているすべての時間バケットで数えます。</li>
            <li>破線は現在時刻を示します。管理者が設定している場合は、業務時間帯に網掛けが表示されます。</li>
          </ul>
          <v-icon icon="mdi-earth" /> をクリックすると、セッションの国を示す世界地図が開きます。
          送信元 (S)、送信先 (D)、XFF の国を切り替えたり、<v-icon icon="mdi-arrow-expand" /> で展開して上位 10 件を表示したり、
          ボタンまたはマウスホイールでズームしたりできます。国をクリックすると、その国が検索に追加されます。
        </div>
        <h6 id="sessionsTable">
          <v-icon icon="mdi-table" />&nbsp;
          セッションテーブル
        </h6>
        <p>
          最初の列ヘッダーにあるテーブルオプションボタン ( <v-icon icon="mdi-table-cog" /> ) では、次のことができます。
        </p>
        <ul>
          <li>表示されているすべてのセッションを開く (最大 50 件)、または開いているすべてのセッションを閉じる。</li>
          <li>テーブルをウィンドウに合わせる。</li>
          <li>表示列の切り替え ( <v-icon icon="mdi-view-column" /> )。フィールドを探すための検索ボックスがあります。</li>
          <li>
            列を列レイアウトとして保存する ( <v-icon icon="mdi-content-save-plus" /> )、読み込んだレイアウトを更新する、
            または保存済みのレイアウトを読み込む ( <v-icon icon="mdi-folder-open" /> )。自分に共有されたレイアウト
            ( <v-icon icon="mdi-account-multiple" /> ) や「Arkime デフォルト」も読み込めます。
            レイアウトは<a href="help#settings">設定</a>で編集、共有します。
          </li>
        </ul>
        <p>
          <em>
            <strong>例:</strong>
            疑わしい IRC セッションを調査しているアナリストは、開始時刻、送信元 IP、送信先 IP、送信先ポート、IRC チャンネル、IRC ニックネームの列だけを表示し、
            それをレイアウトとして保存して、次の調査のときにもう一度読み込むことができます。
          </em>
        </p>
        <p>
          情報列は常に最後にあり、各セッションの注目すべきフィールドをいくつか表示します。
          情報列専用の <v-icon icon="mdi-table-cog" /> ボタンで、表示するフィールドを選択、保存、読み込みできます。
        </p>
        <div class="mt-2">
          列ヘッダーにカーソルを合わせて列メニュー ( <v-icon icon="mdi-menu-down" /> ) ボタンをクリックすると、次のことができます。
          <ul>
            <li>列を隠す</li>
            <li>列のユニークな値を、カウント付きまたはカウントなしで (IP フィールドではポート付きでも) エクスポートする</li>
            <li>フィールドを <a href="help#spigraph">SPI Graph</a> で開く</li>
            <li><code>field == EXISTS!</code> を検索に追加する</li>
            <li>フィールドでピボットする。このページにあるすべての値を検索する新しいセッションタブが開きます</li>
          </ul>
        </div>
        <p>
          列ヘッダーをクリックするとその列でソートされ、Shift キーを押しながらクリックすると第 2 のソートを追加 (または解除) できます。
          列ヘッダーをドラッグすると列を移動でき、列の端をドラッグすると幅を変更できます。
        </p>
        <p>
          セッションを開いている間は、ページの右側にある <v-icon icon="mdi-chevron-double-left" /> タブに
          開いているセッションが一覧表示されます。クリックすると、そのセッションまでスクロールします。
        </p>
        <h6 id="sessionDetail">
          <v-icon icon="mdi-plus" />&nbsp;
          セッション詳細
        </h6>
        <p>
          セッションの左にあるプラスボタンをクリックすると、そのセッションが開きます。
          セッション詳細には最大 3 つのタブがあります。最初に開くタブは<a href="help#settings">設定</a>で指定します。
        </p>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-information-outline" /> 詳細</dt>
          <dd>
            セッションのすべてのフィールドが、「一般」に続いてプロトコルごとのカードに表示されます。
            カードのタイトルをクリックすると折りたためます。<v-icon icon="mdi-view-column" /> ボタンで、1 列、2 列、3 列の表示を切り替えます。
            各フィールドの横にあるラベルメニューでは、そのフィールドのユニークな値のエクスポート、SPI Graph で開く、
            列または情報列への表示の切り替え、検索への <code>EXISTS!</code> の追加ができます。
          </dd>
          <dt><v-icon icon="mdi-package-variant-closed" /> パケット</dt>
          <dd>
            セッションのパケットです。表示するパケット数と形式 (ナチュラル、ASCII、UTF-8、HEX) を選択し、
            送信元パケットと送信先パケットの表示・非表示を切り替えます。
            パケットオプションメニューでは、Raw パケットまたは再構成されたパケットの表示、パケット情報 (タイムスタンプ) や行番号 (HEX) の表示、
            データの展開、画像とファイルの表示 (機微な画像を調査している場合は注意してください)、
            デコード (UnXOR、Unbase64) の適用、CyberChef でパケットを開く操作ができます。
            PCAP の閲覧を許可されていない場合は表示されません。
          </dd>
          <dt><v-icon icon="mdi-magnify-scan" /> Shark</dt>
          <dd>
            Wireshark 風にパケットを解析した表示で、パケットリスト、プロトコルツリー、16 進バイトが、サイズ変更可能なペインに並びます。
            viewer は、<a href="https://www.wireshark.org">Wireshark</a> の
            <a href="https://www.wireshark.org/docs/man-pages/tshark.html">tshark</a> を別のプログラムとして実行して解析を行います。
            viewer に tshark がインストールされている場合にのみ表示されます。
            <a
              href="help#credits"
              class="no-decoration">クレジット</a>を参照してください。
          </dd>
        </dl>
        <p>
          各タブには検索ボックス ( <v-icon icon="mdi-magnify" /> ) があります。パケットタブでは、パケットの内容を ASCII、Hex、または正規表現で検索します。
          タブの上にあるツールバーでは、次のことができます。
        </p>
        <ul>
          <li><v-icon icon="mdi-link" /> セッションのパーマリンクをコピーする、開く、またはパーマリンクにピボットする</li>
          <li><v-icon icon="mdi-download" /> セッションを PCAP または PCAPNG としてダウンロードする。セグメント化されたセッションでは、そのセグメントまたはセッション全体をダウンロードできます</li>
          <li><v-icon icon="mdi-arrow-up-circle" /> <v-icon icon="mdi-arrow-down-circle" /> 送信元または送信先の Raw データをダウンロードする</li>
          <li><v-icon icon="mdi-source-branch" /> 長いセッションのすべてのセグメントを検索する</li>
          <li><v-icon icon="mdi-cog" /> このセッションをエクスポート、タグ付け、削除、または送信する</li>
        </ul>
        <h6 id="valueMenu">
          <v-icon icon="mdi-menu-down" />&nbsp;
          値メニュー
        </h6>
        <p>
          Arkime のほぼどこでも (セッションテーブル、セッション詳細、SPI View、SPI Graph、Featherprint)、フィールドの値をクリックするとメニューが開きます。
        </p>
        <ul>
          <li>値を<strong>かつ</strong>、<strong>かつ否定</strong>、<strong>または</strong>、<strong>または否定</strong>で検索に追加する (IP フィールドではポート付きでも追加できます)</li>
          <li>「セッションを開く」、「新しいセッションタブ」、またはこの値だけを使う「新しいセッションタブ (この値のみ)」</li>
          <li>「値をコピー」</li>
          <li>管理者が設定したバリューアクション。たとえば IP に対する Featherprint Lookup など</li>
        </ul>
        <p>開始時刻または停止時刻をクリックすると、検索の開始時刻または終了時刻が設定されます。</p>
      </div>

      <hr>

      <!-- SPI VIEW -->
      <h3 id="spiview">
        <v-icon icon="mdi-eyedropper" />&nbsp;
        SPI View
      </h3>
      <p>
        SPI (Session Profile Information) View は、アナリストがさらに詳しく調べたいセッションの特定の指標を掘り下げるために使います。
        選択したフィールドの上位の値がカウント付きで表示されるため、データの内容を一目で把握できます。
        クエリを手作業で書く代わりに、値をクリックして<a href="help#valueMenu">値メニュー</a>から検索に追加できます。
        たとえば、現在の時間枠で記録されたすべての BASIC 認証ヘッダーを確認するには、http カテゴリを開いて
        http.authorization フィールドを有効にします。その後、検索を更新して特定の認証文字列を含めたり、
        ワイルドカードを使って特定の種類の認証ヘッダー (Basic *、BEARER * など) をすべて表示したりできます。
      </p>
      <ul>
        <li>
          フィールドはカテゴリごとにまとめられています。カテゴリのタイトルをクリックすると、開閉できます。
          各カテゴリにはそのプロトコルがカウント付きで表示され、「すべて読み込む」と「すべて解除」でカテゴリ内のすべてのフィールドを表示または非表示にできます。
        </li>
        <li>
          カテゴリ内のフィールド名をクリックして表示・非表示を切り替えるか、カテゴリ内のフィールドを検索します。
          <v-icon icon="mdi-chevron-double-down" /> を押すと、カテゴリのすべてのフィールドが表示されます。
        </li>
        <li>
          表示中の各フィールドには、その値がカウント付きで一覧表示されます。「もっと見る...」または「...折りたたむ」をクリックすると、表示する値が 100 件ずつ増減します。
          フィールドのメニューでは、フィールドを隠す、ユニークな値をエクスポートする、SPI Graph で開く、フィールドでピボットする
          (一覧表示されているすべての値を検索する新しいセッションタブを開く) ことができます。
        </li>
        <li><a href="help#visualizations">タイムライングラフとマップ</a>は、セッションページと同じように動作します。</li>
      </ul>
      <p>
        <strong>ヒント:</strong>
        アナリストは、フィールド設定の保存/読み込み
        ( <v-icon icon="mdi-view-column" /> ) ボタンをクリックして、SPI View ページで表示/非表示にしているフィールドを保存または読み込みできます。これらのレイアウトは<a href="help#settings">設定</a>で共有、編集できます。
      </p>

      <hr>

      <!-- SPI GRAPH -->
      <h3 id="spigraph">
        <v-icon icon="mdi-chart-bar" />&nbsp;
        SPI Graph
      </h3>
      <p>
        SPI Graph ページは、任意のフィールドの上位の値をチャートにします。このページは、アクティビティを一目で把握するのにも、
        掘り下げた分析にも非常に役立ちます。たとえば、現在の時間枠で見られた http.user の値をチャートにするには、
        SPI Graph のフィールドボックスに http.user と入力します。
        グラフタイプを選択してください。コネクション、接続ツリー、接続サークルのグラフタイプでは、誰が誰と通信しているかを確認できます。
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-chart-bar" />&nbsp;
          ツールバー
        </h6>
        <dl class="dl-horizontal has-icons">
          <dt>グラフタイプ</dt>
          <dd>グラフの種類です。<a href="help#spigraphTypes">下記</a>を参照してください。</dd>
          <dt><v-icon icon="mdi-content-save" /> 保存したグラフ</dt>
          <dd><a href="help#savedGraphs">保存したグラフ</a>のメニューです。</dd>
          <dt><v-icon icon="mdi-cog" /> 設定</dt>
          <dd>グラフのすべての設定です。<a href="help#spigraphSettings">グラフ設定</a>を参照してください。</dd>
          <dt>SPI Graph</dt>
          <dd>グラフにするフィールドです。デフォルトは<a href="help#settings">設定</a>で指定します。</dd>
          <dt>最大要素数</dt>
          <dd>フィールドの上位の値をいくつ表示するかを指定します。値の種類が多いフィールドでより多くの値を見るには、この数を増やします。</dd>
          <dt>メトリック</dt>
          <dd>対応しているタイプでは、セッション、またはタイムラインデータフィルターのいずれかを指定します。</dd>
          <dt>別のフィールドを追加</dt>
          <dd>
            バー、ドーナツ、ワッフル、テーブル、ツリーマップ、サンキー、マトリックス、モザイクでは、複数のフィールドをグラフにできます。
            追加した各フィールドはチップとして表示され、ドラッグして並べ替えたり、<v-icon icon="mdi-close" /> で削除したりできます。
          </dd>
          <dt><v-icon icon="mdi-download" /> CSV をエクスポート</dt>
          <dd>対応しているタイプでは、データを CSV ファイルとしてエクスポートします。</dd>
        </dl>
        <h6 id="spigraphTypes">
          <v-icon icon="mdi-chart-bar" />&nbsp;
          グラフタイプ
        </h6>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>タイムライン</dt>
          <dd>
            上位の値ごとのタイムラインです。レイアウトオプションで、値ごとに 1 つのタイムライン (とマップ) を表示するか、
            値を積み上げ、パーセント、または重ね合わせで表示する 1 つのグラフにするかを選びます。グラフ上をドラッグすると、時間範囲を変更できます。
          </dd>
          <dt>面グラフ</dt>
          <dd>値のタイムラインを塗りつぶした面として、積み上げ、パーセント、または重ね合わせで表示します。</dd>
          <dt>時間帯</dt>
          <dd>1 週間の各時間をメトリックに応じて色分けします。検索全体と上位の値ごとに表示され、業務時間外のトラフィックを見つけるのに役立ちます。</dd>
          <dt>ヒートマップ</dt>
          <dd>値ごとに 1 行、時間バケットごとに 1 列で、メトリックに応じて濃淡が付きます。セルにカーソルを合わせると、そのカウントが表示されます。</dd>
          <dt>バー</dt>
          <dd>値ごとに 1 本のバーです。2 つ目のフィールドを指定すると、各バーが積み上げまたはグループ化されたセグメントに分割されます。バーは横向きにもできます。</dd>
          <dt>複合グラフ</dt>
          <dd>上位の値を、あるメトリックのバーと、独自の軸を持つ別のメトリックのラインで表示します (たとえばセッションとバイト)。</dd>
          <dt>散布図</dt>
          <dd>上位の値を 2 つのメトリックで配置し、任意で 3 つ目のメトリックで大きさを決めます。ほかから外れた値を見つけるのに役立ちます。</dd>
          <dt>ドーナツ</dt>
          <dd>
            フィールドごとに 1 つずつ入れ子になったリング、または最初のフィールドの値ごとに 1 つずつ分割した複数の小さな円グラフです。
            「その他を表示」は、上位の値以外のすべてをまとめたスライスを追加します。スクロールでズームし、ドラッグでパンします。
          </dd>
          <dt>タグクラウド</dt>
          <dd>フィールドの値を、カウントに応じた大きさで表示します。単語をクリックすると、検索に追加されます。</dd>
          <dt>ワッフル</dt>
          <dd>100 個のマスがそれぞれセッションの 1% を表し、上位の値で色分けされます。2 つ目のフィールドを指定すると、値ごとに 1 つのワッフルが描かれます。</dd>
          <dt>テーブル</dt>
          <dd>
            値とカウントです。複数のフィールドがある場合、交差はそれらの組み合わせを一覧表示し、ユニークは各フィールドの上位の値を横に並べて一覧表示します。
            ヘッダーをクリックするとソートでき、列の表示・非表示も切り替えられます。
          </dd>
          <dt>ツリーマップ</dt>
          <dd>カウントに応じた大きさの入れ子のボックスで、フィールドごとに 1 階層になります。</dd>
          <dt>サンキー</dt>
          <dd>各フィールドの値から次のフィールドの値への流れを表示します。</dd>
          <dt>マトリックス</dt>
          <dd>1 つ目のフィールドの値を縦に、2 つ目のフィールドの値を横に並べ、各セルを両者が共有するセッション数に応じた濃淡で表示します。</dd>
          <dt>モザイク</dt>
          <dd>最初のフィールドの値を、セッションに占める割合に応じた幅の列として表示し、それぞれを 2 つ目のフィールドの値で分割します。</dd>
          <dt>コネクション</dt>
          <dd>送信元と送信先の値のフォースグラフです。<a href="help#connections">コネクション</a>を参照してください。</dd>
          <dt>接続ツリー</dt>
          <dd>1 つのホストから誰が何に到達したかを、ホップごとに表示します。</dd>
          <dt>接続サークル</dt>
          <dd>ホストをリング上に配置し、通信したホストのペアを弧で結びます。弧は、プロトコルまたは選択したフィールドで色分けされます。</dd>
        </dl>
        <p>
          ドーナツ、テーブル、ツリーマップ、サンキー、マトリックス、モザイク、および分割したバーとワッフルのグラフは、セッション数だけをカウントします。
          値にカーソルを合わせると、そのカウントと<a href="help#valueMenu">値メニュー</a>を含むポップアップが表示されます。
          Esc キーまたは <v-icon icon="mdi-close" /> で閉じます。
        </p>
        <h6 id="spigraphSettings">
          <v-icon icon="mdi-cog" />&nbsp;
          グラフ設定
        </h6>
        <p>
          <v-icon icon="mdi-cog" /> ボタンを押すと、ツールバーにコントロールがないものも含めて、グラフのすべての設定が開きます。
          これらはダッシュボードのウィジェットと同じ設定で、メトリックの集計方法
          (合計、平均、最小、最大、ユニーク数、中央値、またはパーセンタイル)、警告レベルと重大レベル、向き、軸のスケール、
          数値のバケット、順序などがあります。
          タイムライン、面グラフ、時間帯、ヒートマップ、複合グラフ、散布図には、「ソート順」(カウント順またはアルファベット順) と、
          数秒ごとにグラフを読み込み直す「更新間隔」もあります。
          グラフを描画し直すには、適用をクリックします。
        </p>
        <h6 id="savedGraphs">
          <v-icon icon="mdi-content-save" />&nbsp;
          保存したグラフ
        </h6>
        <p>
          <v-icon icon="mdi-content-save" /> メニューでは、現在のグラフ (そのタイプ、フィールド、オプション、検索、ビュー) を保存したり、
          読み込んだグラフを更新したり、保存したグラフを読み込んだりできます。自分に共有されたグラフ ( <v-icon icon="mdi-share-all" /> ) も読み込めます。
          保存したグラフは、ロールやユーザーと共有でき、フォルダーに整理できます。
          「現在のグラフをダッシュボードに追加」は、グラフを <a href="help#arkime">Arkime ダッシュボード</a>にウィジェットとして追加します。
          保存したグラフは、<a href="help#settings">設定</a>でも管理できます。
        </p>
        <h6 id="connections">
          <v-icon icon="mdi-sitemap" />&nbsp;
          コネクショングラフ
        </h6>
        <p>
          コネクションのグラフタイプ (以前のコネクションページに代わるもの) は、選択した送信元の値と送信先の値の間のグラフを描きます。
          この方法で、関係性を視覚的に把握できます。
          たとえば、送信元を ip.src に、送信先を ip.dst:port に設定すると、どの送信元 IP がどの送信先 IP とポートの組み合わせと通信しているかを確認できます。
          送信元だけのノード、送信先だけのノード、両方であるノードは、送信元、送信先、「送信元と送信先」のチップが示すとおり、異なる色で表示されます。
          接続ツリーと接続サークルのグラフタイプは、同じコネクションを別の形で描きます。
        </p>
        <p>
          <em>
            <strong>注意:</strong>
            デフォルトの送信元フィールドと送信先フィールドは、全般設定 (コネクション送信元とコネクション宛先) で設定できます。
          </em>
        </p>
        <dl class="dl-horizontal has-icons">
          <dt>サンプルサイズ</dt>
          <dd>グラフの作成に使うセッションの数です。</dd>
          <dt>最小コネクション数</dt>
          <dd>2 つのノードが表示されるために必要な、ノード間の最小セッション数です。</dd>
          <dt>重み</dt>
          <dd>ノードとリンクの大きさを決める基準です。セッション、パケット、総Rawバイト、総データバイト、なしから選びます。</dd>
          <dt><v-icon icon="mdi-circle-outline" /> ポップアップフィールド</dt>
          <dd>
            <v-icon icon="mdi-circle-outline" /> でノードのポップアップに表示するフィールドを、
            <v-icon icon="mdi-link" /> でリンクのポップアップに表示するフィールドを選択します。
          </dd>
          <dt>ルート &amp; 深さ</dt>
          <dd>接続ツリーのみ。ツリーの起点となるホスト (デフォルトは最も通信量の多い送信元) と、何ホップ先までたどるかを指定します。ノードをクリックすると、そのノードがルートになります。</dd>
          <dt>最大表示数</dt>
          <dd>接続サークルのみ。最も通信量の多いホストのうち、いくつをリング上に表示するかを指定します。ホストまたは凡例の色にカーソルを合わせると、その弧だけが強調表示されます。</dd>
        </dl>
        <ul>
          <li>
            ノードまたはリンクにカーソルを合わせると、そのセッション、リンク、選択したフィールドを含むポップアップが表示されます。
            ポップアップから、グラフが描画し直されるまでそのノードまたはリンクを隠すことができます。
            Esc キーまたは <v-icon icon="mdi-close" /> で閉じます。
          </li>
          <li>コネクションのみ: ノードをドラッグするとその位置に固定され、<v-icon icon="mdi-lock-open" /> をクリックするとすべてのノードの固定が解除されます。</li>
          <li>コネクションのみ: <v-icon icon="mdi-plus-network" /> と <v-icon icon="mdi-minus-network" /> で、ノード間の距離を広げたり縮めたりします。</li>
          <li><v-icon icon="mdi-format-font-size-increase" /> と <v-icon icon="mdi-format-font-size-decrease" /> で、ノードラベルの大きさを変更します。</li>
          <li>スクロールするか、<v-icon icon="mdi-magnify-plus" /> と <v-icon icon="mdi-magnify-minus" /> をクリックして、拡大・縮小します。</li>
          <li><v-icon icon="mdi-download" /> で、グラフの PNG をダウンロードします。</li>
        </ul>
        <div class="mt-2">
          「ベースライン」の時間範囲を設定すると、ネットワークに現れた新しいコネクションや
          ネットワークから消えた古いコネクションが強調され、ネットワークの変化を確認できます。
          各ノードのラベルの横とノードのポップアップに、各ノードの状態を示す目印が表示されます。
          <ul>
            <li>新しいノード ( ✨) - 実際の結果にあり、ベースラインの結果にはないもの。</li>
            <li>古いノード ( 🚫) - ベースラインの結果にだけあるもの。</li>
            <li>両方のノード - 実際の結果とベースラインの結果の両方にあるもの。</li>
          </ul>
        </div>
        <div class="mt-2">
          ベースラインとする時間範囲を選択すると、「ベースラインの可視性」で次の表示を選べます。
          <ul>
            <li>すべて - すべてのノード</li>
            <li>実際 - 「現在」の時間枠のクエリ結果に存在するノード</li>
            <li>ベースライン - 「ベースライン」の時間枠のクエリ結果に存在するノード</li>
            <li>新規のみ - 「現在」の時間枠には存在するが、「ベースライン」の時間枠には存在しない (NOT) ノード</li>
            <li>ベースラインのみ - 「ベースライン」の時間枠には存在するが、「現在」の時間枠には存在しない (NOT) ノード</li>
          </ul>
        </div>
      </div>

      <hr>

      <!-- HUNT -->
      <h3 id="hunt">
        <v-icon icon="mdi-eye" />&nbsp;
        ハント
      </h3>
      <p>
        ハントページには、セッションを見るタイミングで分けた 2 つのタブがあります。
        <strong>1回だけ検索</strong> ( <v-icon icon="mdi-eye" /> ) は既にあるセッションのパケットを検索し、
        <strong>監視を続ける</strong> ( <v-icon icon="mdi-autorenew" /> ) は新しいセッションが到着するたびにチェックし続けます。
        「1回だけ検索」と繰り返しハントにはハント権限 (<code>packetSearch</code>) が必要で、定期クエリは <code>disableCron</code> で非表示になります。
      </p>
      <table class="arkime-table mb-3">
        <thead>
          <tr>
            <th>&nbsp;</th>
            <th>対象</th>
            <th>タイミング</th>
            <th>コスト</th>
            <th>一致したときの動作</th>
          </tr>
        </thead>
        <tbody>
          <tr>
            <th><v-icon icon="mdi-eye" />&nbsp;ハント (1回だけ検索)</th>
            <td>パケットの内容: テキスト、hex、または正規表現</td>
            <td>検索バーの時間範囲に対して 1 回</td>
            <td>重い。pcap を読み、一度に 1 つのハントずつ実行</td>
            <td>huntName と huntId を追加し、通知し、検知を発生させることができる</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-eye-refresh" />&nbsp;繰り返しハント (監視を続ける)</th>
            <td>式に一致するセッションのパケットの内容</td>
            <td>数分ごとに、新しいセッションに対して</td>
            <td>重い。他のハントと交代で実行</td>
            <td>ハントと同じ</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-database-refresh" />&nbsp;定期クエリ (監視を続ける)</th>
            <td>Arkime がインデックス化したセッションフィールド、任意の式</td>
            <td>1 分ごとに、90 秒遅れで新しいセッションに対して</td>
            <td>軽い</td>
            <td>タグ付け、別のクラスターへのエクスポート、通知、検知の発生ができる</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-file-code" />&nbsp;検知ルール、スクリプト、プラグイン</th>
            <td>capture から見たセッション</td>
            <td>パケットの到着時</td>
            <td>最も軽い</td>
            <td>検知を発生させる</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-shield-alert" />&nbsp;検知ページ</th>
            <td colspan="4">
              検索ではありません。上記のすべてが発生させたものを確認・対応 (トリアージ) するためのリストです。
            </td>
          </tr>
        </tbody>
      </table>
      <p>
        検知を発生させる定期クエリと、ルールファイル内のルールは、似たものに見えることがあります。
        必要なフィールドがキャプチャ時に分かっていて、ルールをファイルに置ける場合はルールを使います。
        WISE フィールドやタグのように後から追加されるフィールドを使う場合や、ルールファイルにアクセスできないユーザーが作成する必要がある場合は、定期クエリを使います。
      </p>
      <p>
        「1回だけ検索」タブでは、セッションのパケット内のテキストを検索して、インデックス化では拾えなかったものを見つけられます。
        ハントを開始するには、タブの右にある「パケット検索ジョブを作成」ボタンをクリックします。
        フォームの最初で、検索するセッションを式と時間範囲で指定します。
        どちらもセッションページでの検索が初期値になるため、先にセッションページでセッションを絞り込んでおく方法も使えます。
        その下に、ハントが検索するセッションの数が表示され、式や時間範囲を変更すると更新されます。
        フォームの残りの項目について、以下で説明します。
      </p>
      <dl class="dl-horizontal dl-horizontal-wide">
        <dt>名前</dt>
        <dd>ハントの名前 (複数のハントに同じ名前を付けられます)</dd>
        <dt>1セッションあたりに調査する最大パケット数</dt>
        <dd>ハントが各セッション内で検索するパケットの最大数</dd>
        <dt>通知設定</dt>
        <dd>エラーが発生したとき、一致があったとき (10 分ごと)、またはハントが完了したときに通知する、任意の通知設定。</dd>
        <dt>説明</dt>
        <dd>ハントの説明 (共有するときに役立ちます)</dd>
        <dt>検索</dt>
        <dd>検索するテキスト。ascii、ascii（大文字と小文字を区別）、hex、安全な正規表現、安全な 16 進正規表現 (RE2 構文) のいずれかで指定します</dd>
        <dt>送信元/送信先パケットを検索</dt>
        <dd>送信元パケット、送信先パケット、またはその両方のどれを検索するか。少なくとも 1 つを選択する必要があります。</dd>
        <dt>Raw/再構成されたパケットを検索</dt>
        <dd>Raw パケットと再構成されたパケットのどちらを検索するか</dd>
        <dt>ロールと共有</dt>
        <dd>結果を閲覧できるロール。</dd>
        <dt>ユーザー</dt>
        <dd>結果を閲覧できるようにハントに追加するユーザーの、カンマ区切りのリスト。</dd>
        <dt>繰り返し</dt>
        <dd>
          1回だけ検索するのではなく新しいセッションを検索し続けるには、「監視を続ける」タブで繰り返しハントを作成します。
        </dd>
        <dt>検知を発生させる</dt>
        <dd>
          一致したセッションごとに、指定した名前、重大度、その他の設定で検知を発生させます。
          データベースがアップグレードされているときに表示され、オンにしたり変更したりするには <code>detectionsCreateRoles</code> のいずれか (既定は arkimeAdmin) が必要です。
        </dd>
      </dl>
      <p>
        作成されたハントは、<strong>ハントジョブキュー</strong>に追加されます。ハントは一度に 1 つずつ実行され、
        一時停止して別のハントを実行させることもできます。完了したハントは、
        <strong>ハントジョブ履歴</strong>に追加されます。ここでは、ハントに一致したセッションを開いたり、
        選んだ時間範囲でハントを再実行したり ( <v-icon icon="mdi-refresh" /> )、元の時間範囲でもう一度実行したり ( <v-icon icon="mdi-repeat" /> )、
        説明や共有先を変更したり、履歴から削除したりできます。
        ハントをキャンセルすることもできます。キャンセルすると、パケット検索が停止し、ハントはハント履歴に移動します。
      </p>
      <p>
        ハントは、一致したセッションに <code>huntName</code> フィールドと <code>huntId</code> フィールドを追加します。
        これらのフィールドは、セッションの検索バーでいつでも検索できます。ハントを履歴から削除しても、
        これらのフィールドはセッションから削除されません。一致があり、削除の権限を持っている場合は、
        <v-icon icon="mdi-close" /> ボタンをクリックしてこれらのフィールドを削除できます。
      </p>
      <p>
        <strong>情報:</strong> 一般ユーザーは、自分のハントだけを表示/一時停止/削除できます (自分に共有されたハントの結果も閲覧できます)。管理者は、すべてのハントを表示/一時停止/削除できます。<br>
        <strong>警告:</strong> 多数のセッションを検索すると、パケット検索に長い時間がかかり、viewer が遅くなる可能性があります。
        100,000 件を超えるセッションを検索しようとすると、警告が表示されます。一般ユーザーは 1,000,000 件を超える
        セッションを検索できず、管理者は 10,000,000 件を超えるセッションを検索できません (これらの値は設定で上書きできます)。
      </p>
      <h6 id="periodicQueries">
        <v-icon icon="mdi-autorenew" />&nbsp;
        監視を続ける
      </h6>
      <p>
        「監視を続ける」タブには監視項目が一覧表示されます。セッションフィールドをチェックする定期クエリ ( <v-icon icon="mdi-database-refresh" /> ) と、
        パケットの内容も検索する繰り返しハント ( <v-icon icon="mdi-eye-refresh" /> ) です。
        「新しい監視」をクリックすると、どちらを作成するかを選べます。監視項目を展開すると変更できます。
        <br>
        繰り返しハントは、式に一致する新しいセッションを、設定した開始時刻から数分ごとに検索し続けます。
        現在時刻より数分遅れて実行されます。探す合間は待機し ( <v-icon icon="mdi-timer-sand" /> )、
        一時停止または停止されるまで続きます。停止された繰り返しハントは、「1回だけ検索」タブのハント履歴に移動します。
        <br>
        定期クエリは、一致したセッションにタグを付けるか、タグを付けて別のクラスターに送信することができ、
        一致したセッションごとに検知を発生させることや (<code>detectionsCreateRoles</code> のいずれかが必要、既定は arkimeAdmin)、
        通知設定で通知することもできます。そのセッションのすべての更新が完了していることを確実にするため、
        クエリは 90 秒遅らせたセッションに対して実行されます。
      </p>

      <template v-if="!$constants.DISABLE_DETECTIONS_UI">
        <hr>

        <!-- DETECTIONS -->
        <h3 id="detections">
          <v-icon icon="mdi-shield-alert-outline" />&nbsp;
          検知
        </h3>
        <p>
          検知ページには、ルールファイル、スクリプト、プラグイン、ハント、定期クエリが発生させた検知レコードが一覧表示されます。
          レコードは 1 つのルールの 1 件の検知です。レコードがまだオープンの間に繰り返し検知されると、新しいレコードを作らずにそのカウントが増えます。
          このページは検索バーで選んだ時間範囲を検索します。
          検知を有効にする方法、サンプルルールの使い方、独自ルールの書き方は <a href="https://arkime.com/detections">arkime.com/detections</a> を参照してください。
        </p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>検索</dt>
          <dd>
            レコードに対する式です。例: <code>severity &gt;= medium &amp;&amp; ip == 10.0.0.0/8</code>。
            入力中にフィールドが補完され、<v-icon icon="mdi-arrow-expand" /> で大きなエディターが開きます。
            初期値は <code>status != archived</code> なので、アーカイブ済みのレコードは表示されません。すべてのレコードを見るにはこれを消してください。
          </dd>
          <dt>重大度</dt>
          <dd>
            高、中、低、情報の件数です。クリックすると検索に追加されます。例: <code>severity == high</code>。
          </dd>
          <dt>レコード / ルール別</dt>
          <dd>
            レコードは各レコードを一覧表示します。ルール別はルールごとにまとめ、レコード数と合計カウントを表示します。
            ルールをクリックするとそのレコードが表示され、列見出しをクリックするとその列で並べ替えます。
          </dd>
          <dt>詳細</dt>
          <dd>
            レコードを展開すると、ルール、ルール定義、ルールセット、カテゴリ、参照、脆弱性、MITRE ATT&amp;CK テクニック、
            スコープ、識別子、Community ID、証拠、トリアージ履歴が表示されます。
            「セッションを表示」は検知が発生したセッションでセッションページを開き、その横の数字はセッションの数です。
          </dd>
          <dt>トリアージ</dt>
          <dd>
            レコードを選択して、エスカレーション、要チューニング、アーカイブ、または新規にすることができます。コメントは任意です。
            トリアージは全員で共有され、<code>detectionsTriageRoles</code> のいずれか (既定は arkimeAdmin) が必要です。
          </dd>
        </dl>
        <p>
          ハントと定期クエリも、ルール <code>hunt.&lt;id&gt;</code> または <code>query.&lt;id&gt;</code> で検知を発生させることができます。
          検知の日時はセッションが発生した時刻になり、ハントやクエリを削除しても検知は残ります。
        </p>
        <p>
          検知のあるセッションには <code>detection.id</code>、<code>detection.rule</code>、
          <code>detection.severity</code> フィールドがあり、Arkime ページの検知ダッシュボードでグラフ表示されます。
        </p>
        <p>
          検知メニューのドットは、ユーザーが最後にこのページを開いてから新しい検知があることを示し、最も高い重大度の色で表示されます。
          表示する最も低い重大度は、設定の検知ドットで設定します (既定は中)。
        </p>
      </template>

      <hr>

      <!-- FEATHERPRINT -->
      <h3 id="featherprint">
        <v-icon icon="mdi-fingerprint" />&nbsp;
        Featherprint
      </h3>
      <p>
        Featherprint は、パッシブなデバイスフィンガープリント機能です。Arkime がすでにキャプチャしている ARP、DHCP、DNS/mDNS、NBNS、SSDP の
        メタデータから、IP ごとのレコードを作成します。レコードには、デバイスの MAC アドレス (と以前の MAC)、ホスト名、公開しているサービス、
        DHCP と SSDP の属性、初回検出と最終検出の時刻、分類 (printer、chromecast、windows_pc など) が含まれます。
        viewer は、管理者が設定したサブネットについてレコードを最新の状態に保ち、変更の履歴を記録し、
        新しいデバイスや変更のあったデバイスについて<a href="help#detections">検知</a>を発生させます。
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-format-list-bulleted" /> 追跡中の IP</dt>
        <dd>
          監視対象サブネット内のデバイスが、IP、MAC、名前、分類、最終検出の時刻とともに表示されます。
          IP、MAC、名前、分類、DHCP ベンダーで絞り込み、ヘッダーをクリックしてソートし、
          行を展開してデバイスの詳細と変更履歴を確認できます。
          IP、MAC、名前をクリックすると、その<a href="help#valueMenu">値メニュー</a>が開きます。
          サブネットが設定されていない場合、このリストは空になります。
          デバイスが 10,000 台を超える場合は、最近検出された 10,000 台だけが表示され、その旨がページに示されます。
        </dd>
        <dt><v-icon icon="mdi-magnify" /> ルックアップ</dt>
        <dd>
          選択した時間範囲 (15 分から 30 日) のセッションを基に、任意の IP をその場でフィンガープリントします。
          IP は再割り当てされるため、最新のセッションから読み、IP が最後に別のデバイスの MAC にあった時点で止まります。そのデバイスは「以前のデバイス」として表示されます。
          ARP スプーフィングのように現在の MAC と並んで IP に応答した MAC は「競合するデバイス」として表示され、読み取りは止まりません。ブリッジやプロキシ ARP では 1 台のデバイスが 2 つの MAC で見えることがあるため、ARP と DHCP の MAC はそれぞれ同じ種類とだけ比較されます。
          ルックアップの結果は保存されず、アラートも発生しません。
          すべての IP の<a href="help#valueMenu">値メニュー</a>に、これを開く「Featherprint Lookup」という項目があります。
        </dd>
        <dt><v-icon icon="mdi-shield-alert-outline" /> 検知</dt>
        <dd>
          Featherprint のオープンな検知を表示した状態で検知ページを開きます。
          新しい IP や MAC、MAC・名前・サービスの変更など、新しいデバイスや変更のあったデバイスは、その変更が現れた最新のセッションで検知を発生させます。
          ルールは <code>featherprint.changeMac</code> のように変更の種類ごとに用意されています。
          ほかの検知と同じように、そこでトリアージしてください。発生元「Featherprint」チップですべて見つかります。
        </dd>
      </dl>
      <p>
        「更新間隔」を設定すると、タイマーでページが読み込み直されます。<v-icon icon="mdi-progress-clock" /> にカーソルを合わせると、
        バックグラウンドスキャンの進み具合が表示されます。追跡中の IP を使うにはデータベースをバージョン 89 に、その検知を使うにはバージョン 92 にアップグレードする必要があります。ルックアップはどちらのアップグレードがなくても動作します。
        設定方法については、<a href="help#featherprintadmin">Featherprint の管理</a>を参照してください。
      </p>

      <hr>

      <!-- FILES -->
      <h3 id="files">
        <v-icon icon="mdi-file-multiple-outline" />&nbsp;
        ファイル
      </h3>
      <p>
        ファイルページには、書き込まれた PCAP ファイルがテーブル形式で表示されます。
        デフォルトでは、ファイル番号、ノード、名前、ファイルがロックされているかどうか、最初の日付、ファイルサイズが表示されます。
        列メニューを使うと、最後の日付、パケット数、セッション、エンコーディング、圧縮など、さらに列を追加できます。
        ファイルは名前で検索できます。
      </p>

      <hr>

      <!-- STATS -->
      <h3 id="stats">
        <v-icon icon="mdi-chart-line" />&nbsp;
        統計
      </h3>
      <p>
        キャプチャノードとデータベースに関する統計情報を表示するタブがいくつかあり、以下で順に説明します。
        データベース関連のタブは、クラスターが使用しているデータベースによって異なります。
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-chart-areaspline" />&nbsp;
          キャプチャグラフ
        </h6>
        <p>
          キャプチャグラフタブには、キャプチャノードの動作状況を表すリアルタイムのグラフが表示されます。
          大きな値は、段階的に濃くなる色で重ねて描画されます。
          グラフにカーソルを合わせると、任意の時点で各キャプチャノードが何をキャプチャしていたかを確認できます。
        </p>
        <p>
          <strong>ヒント:</strong>
          これらのグラフの幅は 1440 ピクセルです (10 秒間隔で 4 時間分のデータ)。
          見やすく表示するには、ブラウザのウィンドウを幅 1500 ピクセル以上に広げてください。そうしないと、横スクロールバーが表示されてしまいます (うわっ)。
        </p>
        <p>
          「キャプチャ再起動」は、キャプチャノードが起動するたびにグラフに破線を描きます。カーソルを合わせると時刻が表示されます。
          キャプチャ統計タブにもあり、テーブルの行を開いたときに表示されるグラフに適用されます。
        </p>
        <h6>
          <v-icon icon="mdi-speedometer" />&nbsp;
          キャプチャ統計
        </h6>
        <p>
          キャプチャ統計タブには、各キャプチャノードの情報が、
          ノードカードのダッシュボード ( <v-icon icon="mdi-view-dashboard-outline" /> ) またはテーブル ( <v-icon icon="mdi-table" /> ) として表示されます。
          テーブルでは、列設定のドロップダウンを使って、表示する列を変更できます。
        </p>
        <dl class="dl-horizontal">
          <dt>ノード</dt>
          <dd>キャプチャノードの名前</dd>
          <dt>時刻</dt>
          <dd>キャプチャノードが報告した時刻</dd>
          <dt>セッション</dt>
          <dd>現在メモリ内で監視されているセッションの数</dd>
          <dt>空き容量</dt>
          <dd>設定されているすべてのディスクの空き容量の合計</dd>
          <dt>CPU</dt>
          <dd>Arkime が使用している CPU の割合</dd>
          <dt>メモリ</dt>
          <dd>Arkime が使用しているメモリの量</dd>
          <dt>パケット Q</dt>
          <dd>処理待ちのパケットの数</dd>
          <dt>ディスク Q</dt>
          <dd>ディスクへの書き込み待ちのデータブロックの数</dd>
          <dt>ES Q</dt>
          <dd>送信待ちのデータベースリクエストの数</dd>
          <dt>パケット/秒</dt>
          <dd>受信したパケットのうち、破損しておらず、packetQ に追加しようとしたパケットの 1 秒あたりの数</dd>
          <dt>バイト/秒</dt>
          <dd>受信したパケットのうち、破損しておらず、packetQ に追加しようとしたすべてのパケットの 1 秒あたりのサイズ</dd>
          <dt>セッション/秒</dt>
          <dd>1 秒あたりにデータベースへ送信されたセッションの数</dd>
          <dt>パケットドロップ/秒</dt>
          <dd>OS またはネットワークカードが報告した、1 秒あたりのドロップされたパケットの数 (Arkime にはこれらのパケットは届きません)</dd>
          <dt>ビット/秒</dt>
          <dd>バイト/秒と同じですが、1 秒あたりのビット数で表します</dd>
          <dt>書き込みバイト/秒</dt>
          <dd>Arkime がディスクに書き込む予定のすべてのパケットの 1 秒あたりのサイズ</dd>
          <dt>未書き込みバイト/秒</dt>
          <dd>Arkime がディスクには書き込まないものの、処理はしたすべてのパケットの 1 秒あたりのサイズ</dd>
          <dt>アクティブ TCP/UDP/ICMP/SCTP/ESP セッション</dt>
          <dd>Arkime が現在監視している、各プロトコルのセッションの数</dd>
          <dt>使用容量</dt>
          <dd>設定されているすべてのディスクの使用容量の合計</dd>
          <dt>ES ヘルス応答(ミリ秒)</dt>
          <dd>データベースのヘルスチェックにかかった時間</dd>
          <dt>クローズ中 Q</dt>
          <dd>FIN を受信し、実際にクローズされたかどうかを Arkime が確認待ちしている TCP セッションの数</dd>
          <dt>保存待ち Q</dt>
          <dd>書き込みの準備はできているものの、非同期リクエスト (wise、プラグイン) の完了を待っているセッションの数</dd>
          <dt>アクティブなフラグメント</dt>
          <dd>残りの IP フラグメントの到着を待っているパケットの数</dd>
          <dt>フラグメントドロップ/秒</dt>
          <dd>フラグメントの過負荷またはタイムアウトが原因でドロップされたパケットの数</dd>
          <dt>合計ドロップ/秒</dt>
          <dd>入力のドロップと過負荷の各メトリックの合計</dd>
          <dt>ES セッションバイト/秒</dt>
          <dd>1 秒あたりにデータベースへ送信されたセッションドキュメントのサイズ</dd>
          <dt>過負荷ドロップ/秒</dt>
          <dd>処理に使える空きのパケットキューがなかったためにドロップされたパケットの数</dd>
          <dt>重複ドロップ/秒</dt>
          <dd>1 秒あたりにドロップされた重複パケットの数</dd>
          <dt>ES ドロップ/秒</dt>
          <dd>キューのオーバーフローが原因でドロップされた、1 秒あたりのデータベースリクエストの数</dd>
          <dt>ES セッションサイズ/秒</dt>
          <dd>データベースへ送信されたセッションドキュメントの平均サイズ</dd>
          <dt>保持期間</dt>
          <dd>ノードの最も古い PCAP がどこまでさかのぼるか</dd>
          <dt>開始時刻 / 実行時間</dt>
          <dd>キャプチャプロセスが開始した時刻と、実行を続けている時間</dd>
          <dt>Arkime バージョン</dt>
          <dd>キャプチャノードが実行している Arkime のバージョン</dd>
        </dl>
        <p>
          <em>
            <strong>ヒント:</strong>
            <v-icon icon="mdi-plus" /> ボタンをクリックすると、テーブルの情報に関するグラフが表示されます。
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-server" />&nbsp;
          ES ノード
        </h6>
        <p>
          ES ノードタブには、各 OpenSearch/Elasticsearch ノードの情報が、ダッシュボードまたはテーブルとして表示されます。
          テーブルでは、列設定のドロップダウンを使って、表示する列を変更できます。
          <code>dbAdmin</code> は、行メニューを使って、ノードまたはその IP をシャードの割り当てから除外したり、割り当てに含めたりできます。
        </p>
        <dl class="dl-horizontal">
          <dt>名前</dt>
          <dd>ES ノードの名前</dd>
          <dt>ドキュメント</dt>
          <dd>このノードが取り込んだドキュメントの総数</dd>
          <dt>ディスク使用量</dt>
          <dd>OpenSearch/Elasticsearch のストアが使用しているディスク容量</dd>
          <dt>ディスク空き容量</dt>
          <dd>OpenSearch/Elasticsearch のストア用に空いているディスク容量</dd>
          <dt>ヒープサイズ</dt>
          <dd>使用中の JVM ヒープ (バイト単位)</dd>
          <dt>OS 負荷</dt>
          <dd>現在算出されているシステムの平均負荷</dd>
          <dt>CPU</dt>
          <dd>CPU 使用率 (パーセント)</dd>
          <dt>読込/秒</dt>
          <dd>OpenSearch/Elasticsearch が使用するすべてのデバイスで 1 秒あたりに読み込まれたバイト数</dd>
          <dt>書込/秒</dt>
          <dd>OpenSearch/Elasticsearch が使用するすべてのデバイスで 1 秒あたりに書き込まれたバイト数</dd>
          <dt>検索/秒</dt>
          <dd>1 秒あたりの、現在のクエリフェーズの操作数</dd>
          <dt>スクロール/秒</dt>
          <dd>1 秒あたりのスクロール操作数</dd>
          <dt>IP</dt>
          <dd>ノードの IP</dd>
          <dt>IP 除外済み</dt>
          <dd>ノードが現在 IP で除外されているかどうか</dd>
          <dt>ノード除外済み</dt>
          <dd>ノードが現在ノード名で除外されているかどうか</dd>
          <dt>非ヒープサイズ</dt>
          <dd>ヒープ以外で使用されているメモリ</dd>
          <dt>検索時間</dt>
          <dd>検索に費やした時間</dd>
          <dt>書込タスク</dt>
          <dd>完了した書込タスクと拒否された書込タスク、および書込キューの上限</dd>
          <dt>Hot/Warm &amp; ゾーン</dt>
          <dd>ノードの hot/warm 属性とゾーン属性</dd>
          <dt>シャード &amp; セグメント</dt>
          <dd>ノード上のシャードとセグメントの数</dd>
          <dt>稼働時間 &amp; バージョン</dt>
          <dd>ノードが稼働を続けている時間と、そのバージョン</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-database" />&nbsp;
          ES インデックス
        </h6>
        <p>
          ES インデックスタブには、各 OpenSearch/Elasticsearch インデックスの情報を含むテーブルが表示されます。
          表示するフィールドを変更するには、列設定のドロップダウンを使ってください。
          <code>dbAdmin</code> は、行メニューを使って、インデックスの削除 (データ削除の権限が必要)、最適化、クローズまたはオープン、縮小ができます。
        </p>
        <dl class="dl-horizontal">
          <dt>名前</dt>
          <dd>インデックスの名前</dd>
          <dt>ドキュメント</dt>
          <dd>インデックス内のドキュメントの数</dd>
          <dt>ディスクサイズ</dt>
          <dd>このインデックスの OpenSearch/Elasticsearch ストアのサイズ</dd>
          <dt>シャード</dt>
          <dd>このインデックス用に作成されたシャードの数</dd>
          <dt>セグメント</dt>
          <dd>このインデックスのセグメントの数</dd>
          <dt>レプリカ</dt>
          <dd>このインデックスのプライマリシャードに対するレプリカの数</dd>
          <dt>メモリ</dt>
          <dd>このインデックスに使用されているメモリの量</dd>
          <dt>ヘルス</dt>
          <dd>インデックスのヘルス (green、yellow、red)</dd>
          <dt>ステータス</dt>
          <dd>インデックスがオープンかクローズか</dd>
          <dt>作成日</dt>
          <dd>インデックスが作成された日時</dd>
          <dt>現在クエリフェーズ実行数</dt>
          <dd>インデックスのプライマリシャードで現在実行中の検索</dd>
          <dt>UUID</dt>
          <dd>インデックスの内部 UUID</dd>
          <dt>Hot/Warm</dt>
          <dd>インデックスが hot ノードと warm ノードのどちらにあるか</dd>
          <dt>シャード/ノード</dt>
          <dd>1 つのノードに配置できる、このインデックスのシャードの最大数</dd>
          <dt>ES バージョン</dt>
          <dd>インデックスの作成に使われたバージョン</dd>
          <dt>1ドキュメントあたりのディスク量</dt>
          <dd>ドキュメント 1 件あたりの平均ディスク使用量</dd>
          <dt>コーデック</dt>
          <dd>インデックスの圧縮コーデック</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-format-list-checks" />&nbsp;
          ES タスク
        </h6>
        <p>
          ES タスクタブには、各 OpenSearch/Elasticsearch タスクの情報を含むテーブルが表示されます。
          表示するフィールドを変更するには、列設定のドロップダウンを使ってください。
        </p>
        <p>
          セッションが OpenSearch/Elasticsearch に保存されている場合、このタブには、このビューアーが起動してから完了した直近 100 件か最も遅い 25 件のセッション検索も表示できます。
          経過時間はビューアーが待った時間、ES 時間は OpenSearch/Elasticsearch が報告した検索の所要時間です。
          大きな検索の次のページの取得は、最も遅いものに入るか失敗した場合にのみ表示されます。
          検索のテキストとエラーは <code>dbAdmin</code> にのみ表示されます。
          ビューアーがバックグラウンドで実行する検索では、ユーザーが括弧付きの名前になります。例: <code>(hunt:userid)</code>、定期クエリの <code>(cron:userid)</code>、<code>(featherprint)</code>。
        </p>
        <dl class="dl-horizontal">
          <dt>アクション</dt>
          <dd>タスクが実行しているアクション</dd>
          <dt>説明</dt>
          <dd>実行中のアクションに関する、より詳しい情報</dd>
          <dt>開始時刻</dt>
          <dd>タスクが開始された時刻 (タスクは完了するとこのリストから取り除かれます)</dd>
          <dt>実行時間</dt>
          <dd>タスクにかかっている時間</dd>
          <dt>子タスク</dt>
          <dd>このタスクに関連付けられた子タスクの数</dd>
          <dt>ユーザー</dt>
          <dd>タスクを開始した Arkime ユーザー</dd>
          <dt>キャンセル可能</dt>
          <dd>タスクを停止できるかどうか</dd>
          <dt>ID</dt>
          <dd>タスクの ID</dd>
          <dt>タイプ</dt>
          <dd>タスクの種類</dd>
        </dl>
        <p>
          <em>
            <strong>ヒント:</strong>
            <code>dbAdmin</code> は、
            <v-icon icon="mdi-delete" /> ボタンをクリックしてタスクをキャンセルするか、「すべてのタスクをキャンセル」でキャンセル可能なすべてのタスクをキャンセルできます。
            これは、実行したクエリに想定より長い時間がかかっているときに役立ちます。
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-sitemap" />&nbsp;
          ES シャード
        </h6>
        <p>
          ES シャードタブには、ES のインデックスとノードからなるマトリックスが表示されます。
          各セルは、そのインデックスがそのノードに持つシャードの数を示します。
          <span class="arkime-badge arkime-badge--grey">グレー</span>は代替シャードであることを、
          <span
            class="arkime-badge"
            :style="{backgroundColor: 'rgb(var(--v-theme-primary))', color: 'rgb(var(--v-theme-button-fg))'}">もう一方の色</span>はプライマリシャードであることを意味します。
          セルにカーソルを合わせると、詳しい情報が表示されます。
          <code>dbAdmin</code> は、シャードが割り当てられていない理由の説明を表示したり、未割り当てのシャードを削除したりできます。
        </p>
        <h6>
          <v-icon icon="mdi-lifebuoy" />&nbsp;
          ES リカバリ
        </h6>
        <p>
          ES リカバリタブには、各 OpenSearch/Elasticsearch インデックスのリカバリに関する情報を含む
          テーブルが表示されます。デフォルトでは、リカバリ待ちのインデックスに関する情報だけが表示されます。
          これは、OpenSearch/Elasticsearch の <code>/_cat/recovery</code> API をシンプルに表示したものです。
        </p>
        <dl class="dl-horizontal">
          <dt>インデックス</dt>
          <dd>インデックス名</dd>
          <dt>シャード</dt>
          <dd>シャード番号</dd>
          <dt>時間</dt>
          <dd>リカバリにかかった時間</dd>
          <dt>タイプ</dt>
          <dd>リカバリの種類</dd>
          <dt>ステージ</dt>
          <dd>リカバリのステージ</dd>
          <dt>送信元ホスト</dt>
          <dd>送信元のホスト</dd>
          <dt>送信元ノード</dt>
          <dd>送信元のノード名</dd>
          <dt>宛先ホスト</dt>
          <dd>宛先のホスト</dd>
          <dt>宛先ノード</dt>
          <dd>宛先のノード名</dd>
          <dt>ファイル</dt>
          <dd>リカバリするファイルの数</dd>
          <dt>復旧済みファイル</dt>
          <dd>リカバリ済みのファイル</dd>
          <dt>ファイル %</dt>
          <dd>リカバリ済みのファイルの割合</dd>
          <dt>合計ファイル</dt>
          <dd>ファイルの総数</dd>
          <dt>バイト</dt>
          <dd>リカバリするバイト数</dd>
          <dt>復旧済みバイト</dt>
          <dd>リカバリ済みのバイト数</dd>
          <dt>バイト %</dt>
          <dd>リカバリ済みのバイトの割合</dd>
          <dt>合計バイト</dt>
          <dd>バイトの総数</dd>
          <dt>Translog</dt>
          <dd>リカバリする translog 操作の数</dd>
          <dt>復旧済み Translog</dt>
          <dd>リカバリ済みの translog 操作</dd>
          <dt>Translog %</dt>
          <dd>リカバリ済みの translog 操作の割合</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-database" />&nbsp;
          Arkstore, ClickHouse, PostgreSQL &amp; SQLite
        </h6>
        <p>
          セッションが arkstore に保存されている場合、AS 統計タブに、ディスク上のサイズ、ビューアーのメモリと検索、
          各キャッシュの使用量とヒット率が表示されます。メモリ、検索、キャッシュはビューアーごとに別々です。
          AS インデックスタブには各インデックスのセッション数、サイズ、時間範囲が、AS クエリタブには実行中と待機中の検索が表示されます。
          <code>dbAdmin</code> は、検索の停止とインデックスの削除 (データ削除の権限が必要) ができます。
        </p>
        <p>
          セッションが ClickHouse に保存されている場合、CH クエリタブと CH パーティションタブに、実行中のクエリと、
          各パーティションのサイズ、行数、メモリが表示されます。クラスターまたはユーザーのデータベースが PostgreSQL の場合は、PG クエリタブと PG テーブル
          タブに、そのクエリとテーブルについて同じ情報が表示されます。
          <code>dbAdmin</code> は、クエリの停止、パーティションの最適化または削除 (データ削除の権限が必要)、テーブルの vacuum ができます。
        </p>
        <p>
          AS クエリタブと CH クエリタブには、実行中のクエリ、またはこのビューアーが起動してから完了した直近 100 件か最も遅い 25 件のクエリを表示できます。
          クエリのテキストとエラーは <code>dbAdmin</code> にのみ表示されます。
          ビューアーがバックグラウンドで実行する検索では、ユーザーが括弧付きの名前になります。例: <code>(hunt:userid)</code>、定期クエリの <code>(cron:userid)</code>、<code>(featherprint)</code>。
        </p>
        <p>
          クラスターまたはユーザーのデータベースが SQLite の場合、SQLite タブに、各ファイルのサイズ、ディスクの空き容量、
          各テーブルの行数とサイズが表示されます。テーブルの集計は最大でも 1 分に 1 回で、大きなデータベースではさらに間隔が長くなります。
        </p>
      </div>

      <hr>

      <!-- HISTORY -->
      <h3 id="history">
        <v-icon icon="mdi-history" />&nbsp;
        履歴
      </h3>
      <p>
        履歴ページでは、Arkime での操作とクエリを確認できます。
        ユーザーにとっての履歴としても、管理者にとっての監査機能としても
        利用できます。管理者でないユーザーは、自分の操作だけを表示できます。管理者
        ユーザーは、すべてのユーザーの操作を表示できます。
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-magnify" /> 検索</dt>
        <dd>
          <code>==</code>、<code>!=</code>、<code>&lt;</code>、<code>&gt;</code> を含まないプレーンテキストは、
          式、ユーザー、API、またはビューにそのテキストを含む履歴項目を検索します。
          それ以外は履歴フィールドの式です。例:
          <code>api == /api/sessions &amp;&amp; query.time &gt; 1000</code> または <code>records.filtered == 0</code>。
          フィールドは <code>user</code>, <code>api</code>, <code>method</code>, <code>page</code>,
          <code>expression</code>, <code>view</code>, <code>view.expression</code>, <code>query</code>,
          <code>range</code> (秒)、<code>query.time</code> (ミリ秒)、<code>records.returned</code>、
          <code>records.filtered</code>、<code>records.total</code> です。管理者は <code>forced.expression</code> も検索できます。
          <code>&amp;&amp;</code>、<code>||</code>、<code>!</code> と括弧で組み合わせ、
          <code>*</code> と <code>?</code> のワイルドカード、<code>[GET,POST]</code> のようなリスト、<code>/regex/</code>、<code>EXISTS!</code> で照合します。
          式、ビュー、クエリのフィールドでは <code>*text*</code> は大文字と小文字を区別しません。
          入力中にフィールドと値が自動補完され、<v-icon icon="mdi-arrow-expand" /> で大きなエディターが開きます。
        </dd>
        <dt><v-icon icon="mdi-clock-outline" /> 時間範囲</dt>
        <dd>検索バーの下にある時間のコントロールを使って、履歴を時間範囲で絞り込みます。</dd>
        <dt><v-icon icon="mdi-account-circle" /> すべて / 自分</dt>
        <dd>管理者は、全員の履歴を表示するか、自分の履歴だけを表示するかを切り替えられます。<code>user ==</code> または <code>user !=</code> を含む検索ではユーザーを検索自体が選ぶため、その間はボタンが無効になります。</dd>
        <dt><v-icon icon="mdi-sort" /> ソート</dt>
        <dd>任意の列ヘッダーをクリックして、履歴をソートします。</dd>
        <dt><v-icon icon="mdi-plus" /> 展開</dt>
        <dd>履歴項目の詳しい情報を表示します。</dd>
        <dt><v-icon icon="mdi-folder-open" /> 開く</dt>
        <dd>
          履歴項目に「移動」し、その操作/クエリが実行されたページを開きます。
          これは、アプリケーション内のページからの主要な GET リクエストでのみ利用できます。
        </dd>
        <dt><v-icon icon="mdi-trash-can-outline" /> 削除</dt>
        <dd>データ削除の権限を持つ管理者は、履歴項目を削除できます。</dd>
      </dl>

      <hr>

      <!-- UPLOAD -->
      <h3 id="upload">
        <v-icon icon="mdi-tray-arrow-up" />&nbsp;
        アップロード
      </h3>
      <p>
        アップロードページでは、Arkime で処理する PCAP ファイルをアップロードします。任意で、そのセッションに追加するタグをカンマ区切りで指定できます。
        このページは、管理者が <code>uploadCommand</code> を設定しており、かつ
        <code>uploadRoles</code> (デフォルトは arkimeUser) のいずれかを持っている場合にのみ表示されます。
      </p>

      <hr>

      <!-- SETTINGS -->
      <h3 id="settings">
        <v-icon icon="mdi-cog" />&nbsp;
        設定
      </h3>
      <p>
        設定ページでは、ユーザーごとの一般的な設定を管理できます。ページは複数のタブに分かれています。
        管理者は、任意のユーザーの設定を更新できます。
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-cog" />&nbsp;
          全般
        </h6>
        <div>
          ここでは、次のことができます。
          <ul>
            <li>タイムゾーン形式 (ローカル、ローカル + タイムゾーン、UTC) と、ミリ秒を表示するかどうかを管理する</li>
            <li>開始ページ (Arkime、セッションまたは検知) を設定する</li>
            <li>検知メニューにドットを表示する最も低い重大度を設定する (高、中、低、情報、またはオフ)</li>
            <li>最初に開くセッション詳細タブ (詳細、パケット、Shark、または最後に使ったタブ) を設定する</li>
            <li>セッション詳細のパケット形式のデフォルトを設定する</li>
            <li>返されるパケット数のデフォルトを設定する</li>
            <li>パケット情報 (タイムスタンプ) を表示するか隠すかのデフォルトを設定する</li>
            <li>セッションページの読み込み時にクエリを実行するかどうかを管理する</li>
            <li>セッションテーブルのデフォルトのソートを設定する</li>
            <li>デフォルトの SPI Graph フィールドを設定する</li>
            <li>SPI Graph のコネクショングラフで使われる、コネクションの送信元フィールドと送信先フィールドのデフォルトを設定する</li>
            <li>タイムラインデータフィルターを最大 4 つ選択する。これは、タイムライングラフと SPI Graph で選べるメトリックです</li>
            <li>セッションからタグを隠す</li>
          </ul>
        </div>
        <h6>
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Arkime ダッシュボード
        </h6>
        <p>
          ここでは、自分が作成した、または自分に共有された
          <a href="help#arkime">ダッシュボード</a>について、名前の変更、共有、ウィジェットの並べ替え、デフォルトへの設定、削除ができます。
          ウィジェットそのものは、Arkime ページで編集します。
        </p>
        <h6>
          <v-icon icon="mdi-view-column" />&nbsp;
          列、情報フィールド &amp; SPI View レイアウト
        </h6>
        <p>
          ここでは、保存したセッションテーブルの列レイアウト、情報列のフィールドレイアウト、
          SPI View のフィールドレイアウトを編集、共有、削除できます。フィールドの順序 (列レイアウトの場合はソートも) を編集できます。
        </p>
        <h6>
          <v-icon icon="mdi-chart-bar" />&nbsp;
          SPI グラフ
        </h6>
        <p>
          ここでは、<a href="help#savedGraphs">SPI Graph ページで保存したグラフ</a>を開いたり、編集、共有、削除したりできます。
        </p>
        <h6>
          <v-icon icon="mdi-brush" />&nbsp;
          テーマ
        </h6>
        <p>
          ここでは、あらかじめ用意された複数のユーザーインターフェーステーマとロゴから選択できます。
          テーマはアカウントに保存され、すべての Arkime アプリに適用されます。
          冒険心があって、少し危険を冒してもよいなら、独自のカスタムテーマを作成して共有することもできます。
          <br>
          <em>
            <strong>注意:</strong>
            この機能は慎重に使ってください。UI をまったく使えない状態にしてしまうのは簡単です。
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-lock" />&nbsp;
          パスワード
        </h6>
        <p>
          ここでは、自分のパスワードを更新できます。
        </p>
        <h6>
          <v-icon icon="mdi-two-factor-authentication" />&nbsp;
          二要素認証
        </h6>
        <p>
          ここでは、管理者が認証アプリで QR コードをスキャンして、自分のアカウントの二要素認証を
          オンにしたり、コードを使ってオフにしたりできます。
        </p>
        <h6>
          <v-icon icon="mdi-eye" />&nbsp;
          ビュー
        </h6>
        <p>
          ここでは、保存したビューの更新、削除、コピー、共有、別のユーザーへの転送といった管理ができます。
          このセクションで新しいビューを作成することもできます。
          詳細は、<a
            href="help#views"
            class="no-decoration">ビュー</a>のセクションを参照してください。
        </p>
        <h6>
          <v-icon icon="mdi-format-list-bulleted" />&nbsp;
          ショートカット
        </h6>
        <p>
          ここでは、ショートカットを作成、更新、削除できます。
          ショートカットは、検索クエリで使用できる IP、文字列、または数値のリストです。
          たとえば、IP のリストを作成し、クエリ式の中で
          <code>ip.src == $MY_IPS</code> のように使います。ショートカットは、
          各ユーザーの userId を列挙することで、特定のユーザーと共有できます。
          ロールと共有することで、複数のユーザーと
          まとめて共有することもできます。たとえば "arkimeUser" ロールと共有すると、
          Arkime にアクセスできるすべてのユーザーとショートカットが共有されます。
          <br>
          <strong>ヒント:</strong> 検索式で <code>$</code> を使うと、ショートカットを
          オートコンプリートできます。
          <br>
          <strong>注意:</strong> クラスターが usersElasticsearch と cronQueries で
          構成されている場合、ショートカットはクラスター間で同期され、
          その usersElasticsearch にアクセスできるすべてのクラスターで使用できるようになります。
          <a
            href="https://arkime.com/settings#userselasticsearch"
            class="no-decoration">
            詳細は設定のドキュメントを参照してください。
          </a>
          ショートカットがすべてのクラスターに同期されるまで、最大 1 分かかることがあります。
        </p>
        <h6>
          <v-icon icon="mdi-bell" />&nbsp;
          通知設定
        </h6>
        <p>
          ここでは、<strong>管理者</strong>ユーザーが通知設定を作成、更新、テスト、共有、削除できます。
          利用できる通知設定は、Slack、Microsoft Teams、メール、Twilio、Pushover、Syslog、SNMP です。
          通知設定を使うと、定期クエリで一致するセッションが見つかったことや、ハントに一致があったことをユーザーに知らせられます。
          通知設定は、<strong>新しい</strong>一致がある場合に <strong>10</strong> 分ごとに通知します。
        </p>
      </div>

      <hr>

      <!-- ADMIN -->
      <h3 id="admin">
        <v-icon icon="mdi-shield-crown-outline" />&nbsp;
        管理
      </h3>
      <p>
        ナビゲーションバーにあるシステムメニューの管理セクションには、管理用のページがまとめられています。
        各ページは、それを使用できるユーザーにだけ表示されます。使用できるページが 1 つもない場合、このセクションは表示されません。
      </p>
      <div>
        <h6 id="users">
          <v-icon icon="mdi-account-multiple" />&nbsp;
          ユーザー
        </h6>
        <p>
          ユーザーページでは、<code>usersAdmin</code> が Arkime エコシステム全体のユーザーとロールの両方を追加、変更、削除できます。
          Arkime には、各サブシステムへのアクセス方法を制御する組み込みロールがあります。
          さまざまな項目の共有に使う、ユーザー定義のロールを作成することもできます。
          ロールでは基本的な継承がサポートされています。たとえば 'team' ロールを作成して cont3xtUser ロールを割り当てると、
          新しい 'team' ロールを割り当てられたユーザーには 'cont3xtUser' ロールも割り当てられます。
          ユーザー定義のロールには、ロール割り当て担当者を指定できます。担当者は、ロールページでそのロールにユーザーを追加したり、ロールからユーザーを削除したりできます。
        </p>

        <p>システムロール:</p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>superAdmin</dt>
          <dd>すべてのシステムロールが割り当てられています。別の superAdmin だけが割り当てることができます。ほかのユーザーに Admin ロールを割り当てられるのは、superAdmin が割り当てられたユーザーだけです。</dd>
          <dt>usersAdmin</dt>
          <dd>ユーザーページを使って、superAdmin ユーザーを除くユーザーを追加/変更/削除できます。usersAdmin が割り当てられたユーザーは、Admin ロールの割り当てを解除できますが、ほかのユーザーに割り当てることはできません。</dd>
          <dt>arkimeAdmin</dt>
          <dd>Arkime の設定を行い、ほかの Arkime ユーザーのデータを表示できます。arkimeUser ロールが自動的に割り当てられます。</dd>
          <dt>arkimeUser</dt>
          <dd>Arkime viewer アプリケーションを使用できます</dd>
          <dt>cont3xtAdmin</dt>
          <dd>Cont3xt の設定を行い、ほかの Cont3xt ユーザーのデータを表示できます。cont3xtUser ロールが自動的に割り当てられます。</dd>
          <dt>cont3xtUser</dt>
          <dd>Cont3xt アプリケーションを使用できます</dd>
          <dt>parliamentAdmin</dt>
          <dd>Parliament の設定を行えます。parliamentUser ロールが自動的に割り当てられます。</dd>
          <dt>parliamentUser</dt>
          <dd>Parliament の問題と通知を非表示にできます。ほかのロールと違い、Parliament をダッシュボードとして使うだけならロールの設定は必要ありません</dd>
          <dt>wiseAdmin</dt>
          <dd>WISE の設定を行えます。wiseUser が自動的に割り当てられます。</dd>
          <dt>wiseUser</dt>
          <dd>WISE UI を使ってクエリを実行し、統計を表示できます</dd>
          <dt>dbAdmin</dt>
          <dd>データベース管理ページと、ES のインデックス、シャード、タスクに対する操作を使用できます。arkimeUser と組み合わせて割り当ててください。viewer は、arkimeUser がなければ誰も利用できません。</dd>
          <dt>mcpUser</dt>
          <dd>アプリ自体のユーザーロールと合わせて、MCP (Model Context Protocol) エンドポイントを使用できます。</dd>
        </dl>

        <p>
          ユーザーを追加するたびに、デフォルトの権限を割り当て、場合によっては変更する必要があります。
          ロールでは、各権限を継承、オン、オフのいずれかにできます。
        </p>

        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>有効</dt>
          <dd>このユーザー/ロールを実際に使用できるかどうか</dd>
          <dt>Web インターフェース</dt>
          <dd>このユーザーが Web インターフェースを使用できるか、それとも API 呼び出しのみか</dd>
          <dt>Web 認証ヘッダー</dt>
          <dd>このユーザーが Web 認証ヘッダーの設定で認証できるか、それともダイジェスト認証のみか</dd>
          <dt>Arkime メール検索を無効化</dt>
          <dd>ユーザーが email.* の検索条件を使用できるようにするかどうか。無効にしても、セッションを開いたときにメールのフィールドは表示されますが、検索はできません。</dd>
          <dt>Arkime データ削除を無効化</dt>
          <dd>ユーザーがタグなどのデータを削除できるようにするかどうか</dd>
          <dt>Arkime ハントを無効化</dt>
          <dd>ユーザーが新しい Arkime ハントを作成できるようにするかどうか</dd>
          <dt>Arkime 統計ページを隠す</dt>
          <dd>ユーザーが Arkime の統計タブを表示できるようにするかどうか</dd>
          <dt>Arkime ファイルページを隠す</dt>
          <dd>ユーザーが Arkime のファイルページを表示できるようにするかどうか</dd>
          <dt>Arkime 検知を隠す</dt>
          <dd>ユーザーが検知ページを表示できるようにするかどうか。検知は強制式でフィルタされません</dd>
          <dt>Featherprint を隠す</dt>
          <dd>ユーザーが Featherprint ページを表示できるようにするかどうか。Featherprint のデバイスとアラートは強制式でフィルタされません</dd>
          <dt>Arkime PCAP を隠す</dt>
          <dd>セッションを開いたときに、ユーザーに PCAP セクションを表示するかどうか</dd>
          <dt>Arkime PCAP ダウンロードを無効化</dt>
          <dd>ユーザーが PCAP ファイルをダウンロードできるようにするかどうか</dd>
          <dt>強制式</dt>
          <dd>すべてのクエリに暗黙的に追加される Arkime 検索式。アクセスできるセッションを制限する (たとえばノードや IP で) のに役立ちます。</dd>
          <dt>クエリ時間制限</dt>
          <dd>クエリの時間枠の最大値を制限します</dd>
        </dl>
        <p>
          <code>usersAdmin</code> は、ユーザーの履歴の表示、ユーザー一覧の CSV ダウンロードもでき、(<code>arkimeAdmin</code> もあれば)
          ユーザーの設定を変更することもできます。
          ロールのないユーザーを見つけるには、<code>!role</code> で検索します。
        </p>

        <h6 id="roles">
          <v-icon icon="mdi-account-key" />&nbsp;
          ロール
        </h6>
        <p>
          ロールページには、自分がロール割り当て担当者になっているユーザー定義のロールが一覧表示され、
          それらのロールにユーザーを追加したり、ロールからユーザーを削除したりできます。
        </p>

        <h6 id="banner">
          <v-icon icon="mdi-bullhorn" />&nbsp;
          バナー
        </h6>
        <p>
          <code>arkimeAdmin</code> は、viewer の上部にバナーを表示できます。バナーは情報、警告、重大のいずれかのメッセージで、
          任意でマーキー、点滅、レインボーのエフェクトを付けたり、表示を終了する時刻を指定したりできます。
          「すべてのアプリに同期」 ( <v-icon icon="mdi-sync" /> ) は、バナーを Cont3xt、Parliament、WISE にコピーします。
          ユーザーはバナーを閉じることができますが、バナーが変更されると再び表示されます。
        </p>

        <h6 id="esadmin">
          <v-icon icon="mdi-database-cog" />&nbsp;
          データベース
        </h6>
        <p>
          <code>dbAdmin</code> は、ここで OpenSearch/Elasticsearch のクラスター設定を変更できます。たとえばディスクのウォーターマーク、シャードの割り当て、
          リカバリとリバランスの制限、新しいセッションインデックスのシャード数とレプリカ数などです。
          また、失敗したシャードの再試行、フラッシュ、キャッシュのクリア、クラスターの unflood も実行できます。
          クラスターが OpenSearch/Elasticsearch を使用している場合にのみ表示されます。
          <strong>注意してください</strong>。これらの設定はクラスター全体を変更します。
        </p>

        <h6 id="featherprintadmin">
          <v-icon icon="mdi-fingerprint" />&nbsp;
          Featherprint
        </h6>
        <p>
          <code>arkimeAdmin</code> は、ここで <a href="help#featherprint">Featherprint</a> の設定、デフォルト、監視対象サブネットを確認でき、
          「今すぐスキャン」をクリックすると、次回のスキャンを待たずにバックグラウンドスキャンをすぐに実行できます。
          このページは読み取り専用です。設定は、設定ファイルの <code>featherprint*</code> 設定と、
          <code>[featherprint-defaults]</code> セクションおよび <code>[featherprint-subnet]</code> セクションから読み込まれます。
          これらのセクションには、監視するサブネットと、どの変更でアラートを発生させるかを記述します。
          スキャンは、定期クエリを実行する viewer (<code>cronQueries</code>) でのみ実行されます。
          アラートは検知として発生し、<code>detectionsTriageRoles</code> で、それらをトリアージできるユーザーを制御します。
        </p>

        <h6 id="viewconfig">
          <v-icon icon="mdi-cog-outline" />&nbsp;
          設定を表示
        </h6>
        <p>
          viewer が実際に使用して動作している設定を表示します。コマンドラインの <code>-o</code> による上書きや、
          環境変数に由来する設定も含まれます。シークレットは隠されます。
          キーまたは値で絞り込んだり、別のノードと比較して差分だけを表示したりできます。
          誰が表示できるかは <code>viewConfigMode</code> で設定します。superAdmin (デフォルト)、appAdmin (arkimeAdmin)、または off を指定できます。
          二要素認証を使用している場合は、コードの入力を求められます。
        </p>
      </div>

      <hr>

      <!-- HOT KEYS -->
      <h3 id="hotkeys">
        <v-icon icon="mdi-keyboard-outline" />&nbsp;
        キーボードのホットキー
      </h3>
      <p>
        <code>shift</code> を押しながらキーを押します。入力欄に入力している間は、ホットキーは動作しません。
        <code>shift</code> を押している間、フクロウ、検索、時間の各アイコンに対応するキーが表示されます。
      </p>
      <p>
        <code>'shift + Q'</code> - クエリバー (Featherprint、ファイル、履歴、統計の各ページではフィルターボックス) にフォーカスを移動します
        <br>
        <code>'shift + T'</code> - 時間範囲セレクターを開きます
        <br>
        <code>'shift + A'</code> - Arkime ページに移動します
        <br>
        <code>'shift + S'</code> - セッションページに移動します
        <br>
        <code>'shift + V'</code> - SPI View ページに移動します
        <br>
        <code>'shift + G'</code> - SPI Graph ページに移動します
        <br>
        <code>'shift + C'</code> - SPI Graph のコネクショングラフに移動します
        <br>
        <code>'shift + U'</code> - ハントページに移動します
        <br>
        <code>'shift + I'</code> - 統計ページに移動します
        <br>
        <code>'shift + H'</code> - このヘルプページに移動します
        <br>
        <code>'shift + enter'</code> - 検索/更新を実行します
        <br>
        <code>'esc'</code> - 入力欄からフォーカスを外し、ポップアップを閉じ、キーボードショートカットのヘルプダイアログを閉じます
        <br>
        <code>'?'</code> - キーボードショートカットのヘルプダイアログを表示します
      </p>

      <hr>

      <!-- FIELDS -->
      <HelpFields :text="fieldsText">
        <v-icon icon="mdi-format-list-bulleted" />&nbsp;
        フィールド
      </HelpFields>
    </div> <!-- End of page content -->
  </div> <!-- /help content -->
</template>

<script>
import helpPage from './helpPage.js';

export default {
  name: 'HelpJa',
  mixins: [helpPage],
  data () {
    return {
      // the side nav's text: one for every id in HelpNav.vue
      navTitles: {
        about: 'Arkime について',
        links: 'リンク',
        credits: 'クレジット',
        navigation: 'ナビゲーション',
        search: '検索バー',
        searchControls: 'コントロール',
        basic: '基本クエリ',
        timebounding: '時間範囲',
        stringSearch: '文字列',
        ipSearch: 'IP',
        numericSearch: '数値',
        dateSearch: '日付',
        fieldExistsSearch: 'フィールドの存在',
        shortcutSearch: 'ショートカット',
        examples: '例',
        arkime: 'Arkime',
        dashboards: 'ダッシュボード',
        widgets: 'ウィジェット',
        dashboardVariables: 'フィルターコントロール',
        sessions: 'セッション',
        views: 'ビュー',
        actions: 'アクション',
        visualizations: '可視化',
        sessionsTable: 'セッションテーブル',
        sessionDetail: 'セッション詳細',
        valueMenu: '値メニュー',
        spiview: 'SPI View',
        spigraph: 'SPI Graph',
        spigraphTypes: 'グラフタイプ',
        spigraphSettings: 'グラフ設定',
        savedGraphs: '保存したグラフ',
        connections: 'コネクショングラフ',
        hunt: 'ハント',
        detections: '検知',
        featherprint: 'Featherprint',
        files: 'ファイル',
        stats: '統計',
        history: '履歴',
        upload: 'アップロード',
        settings: '設定',
        admin: '管理',
        users: 'ユーザー',
        roles: 'ロール',
        banner: 'バナー',
        esadmin: 'データベース',
        featherprintadmin: 'Featherprint',
        viewconfig: '設定を表示',
        hotkeys: 'ホットキー',
        fields: 'フィールド'
      },
      // the field list's text (HelpFields.vue)
      fieldsText: {
        name: '名前',
        field: 'フィールド',
        dbField: 'データベースフィールド',
        operators: '演算子',
        dataType: 'データ型',
        what: '説明',
        hideDbFields: 'データベースフィールドを非表示',
        displayDbFields: 'データベースフィールドを表示',
        noResults: '検索に一致する結果はありません',
        // a field's data type
        types: {
          ip: 'ip',
          lotermfield: '小文字の文字列',
          termfield: '大文字小文字混在の文字列',
          uptermfield: '大文字の文字列',
          integer: '整数',
          seconds: '日時'
        }
      },
      // the oldest tshark Arkime takes in each series, as tsharkMinText lists
      // them: keep {version} and {series}
      tsharkText: {
        min: '{series} では {version} 以降',
        minNewest: '{series} 以降のシリーズでは {version} 以降'
      }
    };
  }
};
</script>
