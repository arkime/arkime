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
              title="Parliament について" />
            <v-list-item
              href="help#dashboard"
              prepend-icon="mdi-speedometer"
              title="ダッシュボード" />
            <v-list-item
              href="help#issues"
              prepend-icon="mdi-alert"
              title="問題" />
            <v-list-item
              href="help#settings"
              prepend-icon="mdi-cog-outline"
              title="設定" />
            <v-list-item
              href="help#general"
              title="全般"
              class="nested" />
            <v-list-item
              href="help#notifiers"
              title="通知設定"
              class="nested" />
            <v-list-item
              href="help#themes"
              title="テーマ"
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
            Parliament について
          </h2>
          <p class="lead">
            <strong>
              Parliament には、お使いの Arkime クラスターがグループ別に一覧表示されます。
            </strong>
          </p>
          <p class="lead">
            Parliament を使うと、各 Arkime クラスターの状態を確認し、
            それぞれのクラスターに移動できます。
          </p>
          <!-- /about -->

          <v-divider class="my-3" />

          <!-- dashboard -->
          <h2 id="dashboard">
            <v-icon icon="mdi-speedometer" />&nbsp;
            Parliament ダッシュボード
          </h2>
          <p class="lead">
            Parliament ダッシュボードには、Arkime クラスターごとのリンク、ES ヘルス、問題が表示されます。
          </p>
          <p>
            ダッシュボードページでは、Parliament に登録された Arkime を確認し、操作できます。
            Parliament 内の Arkime を検索したり、データの更新間隔を変更したり
            (デフォルトは 15 秒)、
            問題や ES ヘルスのステータスにカーソルを合わせて詳細を確認したりできます。
          </p>
          <p>
            <strong>ログインすると</strong>、parliamentUser は各クラスターの問題を承認したり無視したりできます。
            parliamentAdmin は、編集モードで Parliament を更新できます。編集モードに入るには、右上 (ナビゲーションバーの下) に
            あるスイッチを切り替えます。これで、Parliament 内のグループやクラスターの追加、更新、削除、並べ替えができるようになります。
          </p>
          <p>
            各クラスターには、ユーザー用と Parliament 用の 2 つの URL を設定できます。
          </p>
          <ul>
            <li>
              <strong>クラスター URL (ユーザー用):</strong>
              ユーザーがこの Arkime にアクセスするためにブラウザーで開くアドレスです。Parliament のリンク先になるため、リバースプロキシがある場合はそのアドレスを指定してください。
            </li>
            <li>
              <strong>ローカル URL (Parliament 用):</strong>
              Parliament 自身が、リバースプロキシを介さずにビューアから直接ヘルスと統計を取得するためのアドレスです。ユーザーには表示されません。空欄の場合はクラスター URL を使用します。
            </li>
          </ul>
          <p>
            各 URL の横にある <strong>テスト</strong> ボタンで確認できます。クラスター URL の場合はアドレスを新しいタブで開き、ローカル URL の場合は Parliament 自身が接続して結果を表示します。
          </p>
          <p>
            各クラスターにはタイプがあり、Parliament がそのクラスターをどう扱うかを決めます。
          </p>
          <ul>
            <li>
              <strong>通常:</strong>
              アラート、統計、ヘルス、クラスターへのリンク。
            </li>
            <li>
              <strong>アラートなし:</strong>
              統計、ヘルス、クラスターへのリンク。アラートはありません。
            </li>
            <li>
              <strong>マルチビューア:</strong>
              ヘルスとクラスターへのリンク。アラートと統計はありません。
            </li>
            <li>
              <strong>無効:</strong>
              アラート、統計、ヘルス、クラスターへのリンクのいずれもありません。
            </li>
          </ul>
          <!-- /dashboard -->

          <v-divider class="my-3" />

          <!-- issues -->
          <h2 id="issues">
            <v-icon icon="mdi-alert" />&nbsp;
            問題
          </h2>
          <p class="lead">
            問題ページには、Parliament で発生している問題の一覧が表示されます。
          </p>
          <p>
            <strong>ログインすると</strong>、parliamentUser と parliamentAdmin は、
            すべてのクラスターの問題を無視、承認したり、承認済みの問題を削除したりできます。
          </p>
          <p>
            <v-icon icon="mdi-check" />&nbsp;
            <strong>承認済みの問題</strong>は Parliament のメインページには表示されなくなりますが、
            削除されるまでこのページに (グレー表示で) 残ります
            (ごみ箱ボタンで削除するか、設定した時間が経過して自動的に削除されるのを待ちます)。
          </p>
          <p>
            <v-icon icon="mdi-eye-off" />&nbsp;
            <strong>無視された問題</strong>は Parliament のメインページには表示されなくなりますが、
            無視が解除されるまでこのページに (グレー表示で) 残ります
            (無視のドロップダウンボタンで解除するか、設定した無視期間が過ぎると自動的に解除されます)。
          </p>

          <p>
            問題には次の種類があります。
          </p>
          <ul>
            <li>
              <strong>ES ダウン:</strong>
              OpenSearch/Elasticsearch に到達できませんでした
              <em class="text-medium-emphasis">(設定で変更可能)</em>。
            </li>
            <li>
              <strong>期限切れ:</strong>
              キャプチャノードがチェックインしていません
              <em class="text-medium-emphasis">(設定で変更可能)</em>。
            </li>
            <li>
              <strong>パケット不足:</strong>
              キャプチャノードが受信しているパケットが少なすぎます
              <em class="text-medium-emphasis">(設定で変更可能)</em>。
            </li>
            <li>
              <strong>ES Red(赤):</strong>
              クラスターのヘルスチェックで返された OpenSearch/Elasticsearch のステータスが RED でした。
            </li>
            <li>
              <strong>ES ドロップ:</strong>
              キャプチャノードが OpenSearch/Elasticsearch に過負荷をかけており、バルク挿入がドロップされています。
            </li>
            <li>
              <strong>ディスク容量不足:</strong>
              キャプチャノードのディスク空き容量が不足しています。閾値はパーセントまたは GB で設定できます。デフォルトは 4% です
              <em class="text-medium-emphasis">(設定で変更可能)</em>。
            </li>
            <li>
              <strong>ES ディスク容量不足:</strong>
              OpenSearch/Elasticsearch ノードのディスク空き容量が不足しています。閾値はパーセントまたは GB で設定できます。デフォルトは 15% です
              <em class="text-medium-emphasis">(設定で変更可能)</em>。
            </li>
          </ul>
          <!-- /issues -->

          <v-divider class="my-3" />

          <!-- settings -->
          <h2 id="settings">
            <v-icon icon="mdi-cog-outline" />&nbsp;
            設定
          </h2>
          <p class="lead">
            システムメニューの管理の下にある設定ページでは、必要に応じて Parliament を構成できます。
          </p>
          <p>
            <em>
              <strong>注意:</strong> このページを表示するには、parliamentAdmin としてログインしている必要があります。
            </em>
          </p>

          <div class="ms-4">
            <!-- general -->
            <h4 id="general">
              <v-icon icon="mdi-cog" />&nbsp;
              全般
            </h4>
            <p>
              全般セクションには、Parliament の問題に関する設定がいくつかあります。
            </p>
            <ul>
              <li>
                <strong>キャプチャノードのチェックイン間隔</strong>
                は、ノードが属するクラスターのタイムスタンプが現在時刻からどれだけ遅れてよいかを決めます。
                タイムスタンプの遅れがこの設定時間を超えると、<strong>期限切れ</strong>の
                問題がクラスターに追加されます。
                <br>
                <em class="text-medium-emphasis">
                  この設定のデフォルトは <strong>30 秒</strong>です。
                </em>
              </li>
              <li>
                <strong>OpenSearch/Elasticsearch クエリタイムアウト</strong>は、OpenSearch/Elasticsearch の
                ステータスクエリにかけられる最大時間を決めます。クエリがこの設定時間を超えると、
                <strong>ES ダウン</strong>の問題がクラスターに追加されます。
                <br>
                <em class="text-medium-emphasis">
                  この設定のデフォルトは <strong>5 秒</strong>です。
                </em>
              </li>
              <li>
                <strong>低パケット閾値</strong>は、キャプチャノードが受信しなければならない
                パケットの最小数を決めます。キャプチャノードが十分なパケットを受信していない場合、
                <strong>パケット不足</strong>の問題がクラスターに追加されます。この値を
                <strong>-1</strong> に設定すると、この問題を完全に無視できます。この設定には、
                問題をクラスターに追加するまでにこの状態がどれだけ続く必要があるかを示す時間範囲も含まれます。
                <br>
                <em class="text-medium-emphasis">
                  この設定のデフォルトは、<strong>10 秒</strong>間で
                  <strong>0 パケット</strong>です。
                </em>
              </li>
              <li>
                <strong>問題を自動削除するまでの時間</strong>は、問題が再発しなかった場合に
                その問題をいつ削除するかを決めます。問題が再発しない限り、この時間が経過すると
                問題はクラスターから削除されます。
                <br>
                <em class="text-medium-emphasis">
                  この設定のデフォルトは <strong>60 分</strong>です。
                </em>
              </li>
              <li>
                <strong>承認済み問題を自動削除するまでの時間</strong>は、承認済みの問題を
                いつ削除するかを決めます。この時間が経過すると、問題はクラスターから削除されます
                (そのため、ごみ箱ボタンで問題を手動で削除する必要はありません)。
                <br>
                <em class="text-medium-emphasis">
                  この設定のデフォルトは <strong>15 分</strong>です。
                </em>
              </li>
              <li>
                <strong>キャプチャノードディスク容量不足閾値</strong>は、キャプチャノードのディスク空き容量が
                どこまで少なくなってよいかを、パーセントまたは GB で決めます。空き容量がこの
                閾値以下になると、<strong>ディスク容量不足</strong>の問題がクラスターに追加されます。
                <br>
                <em class="text-medium-emphasis">
                  この設定のデフォルトは <strong>4%</strong> です。
                </em>
              </li>
              <li>
                <strong>ES ノードディスク容量不足閾値</strong>は、OpenSearch/Elasticsearch ノードのディスク空き容量が
                どこまで少なくなってよいかを、パーセントまたは GB で決めます。空き容量がこの
                閾値以下になると、<strong>ES ディスク容量不足</strong>の問題がクラスターに追加されます。
                <br>
                <em class="text-medium-emphasis">
                  この設定のデフォルトは <strong>15%</strong> です。
                </em>
              </li>
              <li>
                <strong>WISE URL</strong> と <strong>Cont3xt URL</strong> は、WISE と Cont3xt を開くボタンを
                ナビゲーションバーに追加します。
              </li>
              <li>
                <strong>Parliament ホスト名</strong>は、Parliament ダッシュボードへ戻るリンクに
                使われるホスト名です。横のチェックボックスをオンにすると、すべてのアラートにそのリンクが含まれます。
              </li>
            </ul>
            <!-- /general -->

            <!-- notifiers -->
            <h4 id="notifiers">
              <v-icon
                icon="mdi-bell"
                class="me-2" />
              通知設定
            </h4>
            <p>
              通知設定セクションでは、Parliament のアラートを設定できます。
              ユーザーへのアラートは、次の方法で送信できます。
            </p>
            <ol>
              <li>
                Slack
              </li>
              <li>
                Twilio
              </li>
              <li>
                メール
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
              <strong>注意:</strong>
              通知設定ごとに、アラートの対象とする問題の種類を変えられます。
            </p>
            <!-- /notifiers -->

            <!-- themes -->
            <h4 id="themes">
              <v-icon
                icon="mdi-brush"
                class="me-2" />
              テーマ
            </h4>
            <p>
              テーマセクションでは、テーマを選ぶか、独自のテーマを作成できます。
              テーマはアカウントに保存され、すべての Arkime アプリに適用されます。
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
            ナビゲーションバーのシステムメニューの管理セクションには、Parliament の管理に使うページがまとめられています。
          </p>
          <ul>
            <li>
              <strong>ユーザー:</strong>
              ユーザーを作成、管理します。usersAdmin ロールが必要です。
            </li>
            <li>
              <strong>ロール:</strong>
              自分が割り当てを許可されているロールについて、誰に割り当てるかを管理します。
            </li>
            <li>
              <strong>バナー:</strong>
              すべてのページの上部にメッセージを表示します。parliamentAdmin ロールが必要です。
            </li>
            <li>
              <strong>設定を表示:</strong>
              Parliament が実行に使用している設定を表示します。
            </li>
          </ul>
          <p>
            アクセス権のあるページだけが一覧に表示されます。
          </p>
          <!-- /admin -->
        </v-col>
      </v-row>
    </v-container>
  </div> <!-- /help content -->
</template>
