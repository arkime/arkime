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
              title="소개" />
            <v-list-item
              href="help#dashboard"
              prepend-icon="mdi-speedometer"
              title="대시보드" />
            <v-list-item
              href="help#issues"
              prepend-icon="mdi-alert"
              title="이슈" />
            <v-list-item
              href="help#settings"
              prepend-icon="mdi-cog-outline"
              title="설정" />
            <v-list-item
              href="help#general"
              title="일반"
              class="nested" />
            <v-list-item
              href="help#notifiers"
              title="알림기"
              class="nested" />
            <v-list-item
              href="help#themes"
              title="테마"
              class="nested" />
            <v-list-item
              href="help#admin"
              prepend-icon="mdi-shield-crown-outline"
              title="관리" />
          </v-list>
        </v-col>

        <v-col class="mt-2 mb-3">
          <!-- about -->
          <h2 id="about">
            <v-icon icon="mdi-help-circle" />&nbsp;
            소개
          </h2>
          <p class="lead">
            <strong>
              Parliament는 Arkime 클러스터를 그룹별로 묶은 목록을 제공합니다.
            </strong>
          </p>
          <p class="lead">
            Parliament를 사용하면 각 Arkime 클러스터의 상태를 확인하고
            각 클러스터로 이동할 수 있습니다.
          </p>
          <!-- /about -->

          <v-divider class="my-3" />

          <!-- dashboard -->
          <h2 id="dashboard">
            <v-icon icon="mdi-speedometer" />&nbsp;
            Parliament 대시보드
          </h2>
          <p class="lead">
            Parliament 대시보드에는 각 Arkime 클러스터의 링크, ES 상태 및 이슈가 표시됩니다.
          </p>
          <p>
            대시보드 페이지에서는 Parliament에 등록된 Arkime 클러스터를 확인하고 조작할 수 있습니다.
            Parliament에서 Arkime 클러스터를 검색하고, 데이터 새로고침 주기를 변경하고
            (기본값은 15초),
            이슈와 ES 상태 위에 마우스를 올려 자세한 정보를 볼 수 있습니다.
          </p>
          <p>
            <strong>로그인한 후에는</strong> parliamentUser가 각 클러스터의 이슈를 승인하거나 무시할 수 있습니다.
            parliamentAdmin은 편집 모드에서 Parliament를 수정할 수 있습니다. 이 모드로 들어가려면 오른쪽 상단(네비게이션 바 아래)의
            스위치를 켜세요. 그러면 Parliament의 그룹과 클러스터를 추가, 수정, 삭제하고 순서를 바꿀 수 있습니다.
          </p>
          <p>
            각 클러스터에는 사용자용과 Parliament용, 두 개의 URL을 설정할 수 있습니다:
          </p>
          <ul>
            <li>
              <strong>클러스터 URL (사용자용):</strong>
              사용자가 이 Arkime에 접속하기 위해 브라우저에서 여는 주소입니다. Parliament의 링크가 이 주소로 연결되므로 리버스 프록시가 있으면 그 주소를 사용하세요.
            </li>
            <li>
              <strong>로컬 URL (Parliament용):</strong>
              Parliament가 리버스 프록시를 거치지 않고 뷰어에서 직접 상태와 통계를 가져올 때 사용하는 주소입니다. 사용자에게는 표시되지 않습니다. 비워 두면 클러스터 URL을 사용합니다.
            </li>
          </ul>
          <p>
            각 URL 옆의 <strong>테스트</strong> 버튼으로 확인할 수 있습니다. 클러스터 URL은 주소를 새 탭에서 열고, 로컬 URL은 Parliament가 직접 연결하여 결과를 표시합니다.
          </p>
          <p>
            각 클러스터에는 Parliament가 해당 클러스터를 어떻게 다룰지 결정하는 유형이 있습니다:
          </p>
          <ul>
            <li>
              <strong>일반:</strong>
              알림, 통계, 상태 및 클러스터 링크.
            </li>
            <li>
              <strong>알림 없음:</strong>
              통계, 상태 및 클러스터 링크가 있지만 알림은 없습니다.
            </li>
            <li>
              <strong>멀티뷰어:</strong>
              상태 및 클러스터 링크가 있지만 알림과 통계는 없습니다.
            </li>
            <li>
              <strong>비활성화됨:</strong>
              알림, 통계, 상태, 클러스터 링크가 모두 없습니다.
            </li>
          </ul>
          <!-- /dashboard -->

          <v-divider class="my-3" />

          <!-- issues -->
          <h2 id="issues">
            <v-icon icon="mdi-alert" />&nbsp;
            이슈
          </h2>
          <p class="lead">
            이슈 페이지에는 Parliament에서 발생하고 있는 이슈 목록이 표시됩니다.
          </p>
          <p>
            <strong>로그인한 후에는</strong> parliamentUser와 parliamentAdmin이
            모든 클러스터의 이슈를 무시하거나 승인하고, 승인된 이슈를 제거할 수 있습니다.
          </p>
          <p>
            <v-icon icon="mdi-check" />&nbsp;
            <strong>승인된 이슈</strong>는 Parliament 메인 페이지에 표시되지 않지만,
            제거될 때까지 이 페이지에 (회색으로) 남아 있습니다
            (휴지통 버튼으로 제거하거나, 설정된 시간이 지나 자동으로 제거될 때까지 기다리면 됩니다).
          </p>
          <p>
            <v-icon icon="mdi-eye-off" />&nbsp;
            <strong>무시된 이슈</strong>는 Parliament 메인 페이지에 표시되지 않지만,
            무시가 해제될 때까지 이 페이지에 (회색으로) 남아 있습니다
            (무시 드롭다운 버튼으로 해제하거나, 설정된 무시 시간이 만료되면 자동으로 해제됩니다).
          </p>

          <p>
            이슈 유형은 다음과 같습니다:
          </p>
          <ul>
            <li>
              <strong>ES Down:</strong>
              OpenSearch/Elasticsearch에 연결할 수 없습니다
              <em class="text-medium-emphasis">(설정에서 구성 가능)</em>.
            </li>
            <li>
              <strong>오래된 데이터:</strong>
              캡처 노드가 체크인하지 않았습니다
              <em class="text-medium-emphasis">(설정에서 구성 가능)</em>.
            </li>
            <li>
              <strong>패킷 부족:</strong>
              캡처 노드가 패킷을 많이 받지 못하고 있습니다
              <em class="text-medium-emphasis">(설정에서 구성 가능)</em>.
            </li>
            <li>
              <strong>ES Red:</strong>
              클러스터 상태 확인에서 반환된 OpenSearch/Elasticsearch 상태가 RED입니다.
            </li>
            <li>
              <strong>ES 드롭:</strong>
              캡처 노드가 OpenSearch/Elasticsearch에 과부하를 주어 대량 삽입(bulk insert)이 드롭되고 있습니다.
            </li>
            <li>
              <strong>디스크 공간 부족:</strong>
              캡처 노드의 디스크 공간이 부족합니다. 백분율 또는 GB 임계값으로 구성할 수 있습니다. 기본값은 4%입니다.
              <em class="text-medium-emphasis">(설정에서 구성 가능)</em>.
            </li>
            <li>
              <strong>ES 디스크 공간 부족:</strong>
              OpenSearch/Elasticsearch 노드의 디스크 공간이 부족합니다. 백분율 또는 GB 임계값으로 구성할 수 있습니다. 기본값은 15%입니다.
              <em class="text-medium-emphasis">(설정에서 구성 가능)</em>.
            </li>
          </ul>
          <!-- /issues -->

          <v-divider class="my-3" />

          <!-- settings -->
          <h2 id="settings">
            <v-icon icon="mdi-cog-outline" />&nbsp;
            설정
          </h2>
          <p class="lead">
            시스템 메뉴의 관리 아래에 있는 설정 페이지에서는 필요에 맞게 Parliament를 구성할 수 있습니다.
          </p>
          <p>
            <em>
              <strong>참고:</strong> 이 페이지를 보려면 parliamentAdmin으로 로그인해야 합니다.
            </em>
          </p>

          <div class="ms-4">
            <!-- general -->
            <h4 id="general">
              <v-icon icon="mdi-cog" />&nbsp;
              일반
            </h4>
            <p>
              일반 섹션에는 Parliament의 이슈와 관련된 몇 가지 설정이 있습니다:
            </p>
            <ul>
              <li>
                <strong>캡처 노드 체크인 주기</strong>는
                노드가 속한 클러스터의 타임스탬프가 현재 시간보다 얼마나 뒤처질 수 있는지를 제어합니다.
                타임스탬프가 이 설정 시간을 초과하면 클러스터에 <strong>오래된 데이터</strong>
                이슈가 추가됩니다.
                <br>
                <em class="text-medium-emphasis">
                  이 설정의 기본값은 <strong>30초</strong>입니다.
                </em>
              </li>
              <li>
                <strong>OpenSearch/Elasticsearch 쿼리 타임아웃</strong>은 OpenSearch/Elasticsearch
                상태 쿼리의 최대 소요 시간을 제어합니다. 쿼리가 이 설정 시간을 초과하면 클러스터에
                <strong>ES Down</strong> 이슈가 추가됩니다.
                <br>
                <em class="text-medium-emphasis">
                  이 설정의 기본값은 <strong>5초</strong>입니다.
                </em>
              </li>
              <li>
                <strong>낮은 패킷 임계값</strong>은 캡처 노드가 받아야 하는
                최소 패킷 수를 제어합니다. 캡처 노드가 패킷을 충분히 받지 못하면
                클러스터에 <strong>패킷 부족</strong> 이슈가 추가됩니다. 이 값을
                <strong>-1</strong>로 설정하면 이 이슈를 완전히 무시할 수 있습니다. 이 설정에는
                이 문제가 얼마나 오래 지속되어야 클러스터에 이슈를 추가할지 정하는 시간 범위도 포함됩니다.
                <br>
                <em class="text-medium-emphasis">
                  이 설정의 기본값은 <strong>10초</strong> 동안
                  <strong>0 패킷</strong>입니다.
                </em>
              </li>
              <li>
                <strong>다음 시간 후 모든 이슈 제거</strong>는 이슈가 다시 발생하지 않았을 때
                언제 제거할지를 제어합니다. 이슈가 다시 발생하지 않는 한,
                이 시간이 지나면 클러스터에서 이슈가 제거됩니다.
                <br>
                <em class="text-medium-emphasis">
                  이 설정의 기본값은 <strong>60분</strong>입니다.
                </em>
              </li>
              <li>
                <strong>다음 시간 후 승인된 이슈 제거</strong>는 승인된 이슈를 언제
                제거할지를 제어합니다. 이 시간이 지나면 클러스터에서 이슈가 제거됩니다
                (따라서 휴지통 버튼으로 이슈를 직접 제거하지 않아도 됩니다).
                <br>
                <em class="text-medium-emphasis">
                  이 설정의 기본값은 <strong>15분</strong>입니다.
                </em>
              </li>
              <li>
                <strong>캡처 노드 디스크 공간 부족 임계값</strong>은 캡처 노드의 여유 디스크 공간이
                얼마나 적어도 되는지를 백분율 또는 GB로 제어합니다. 여유 공간이 이 임계값 이하이면
                클러스터에 <strong>디스크 공간 부족</strong> 이슈가 추가됩니다.
                <br>
                <em class="text-medium-emphasis">
                  이 설정의 기본값은 <strong>4%</strong>입니다.
                </em>
              </li>
              <li>
                <strong>ES 노드 디스크 공간 부족 임계값</strong>은 OpenSearch/Elasticsearch 노드의 여유 디스크 공간이
                얼마나 적어도 되는지를 백분율 또는 GB로 제어합니다. 여유 공간이 이 임계값 이하이면
                클러스터에 <strong>ES 디스크 공간 부족</strong> 이슈가 추가됩니다.
                <br>
                <em class="text-medium-emphasis">
                  이 설정의 기본값은 <strong>15%</strong>입니다.
                </em>
              </li>
              <li>
                <strong>WISE URL</strong>과 <strong>Cont3xt URL</strong>은 네비게이션 바에
                WISE와 Cont3xt를 여는 버튼을 추가합니다.
              </li>
              <li>
                <strong>Parliament 호스트명</strong>은 Parliament 대시보드로 돌아가는 링크에
                사용되는 호스트명입니다. 옆의 체크박스를 선택하면 모든 알림에 해당 링크가 포함됩니다.
              </li>
            </ul>
            <!-- /general -->

            <!-- notifiers -->
            <h4 id="notifiers">
              <v-icon
                icon="mdi-bell"
                class="me-2" />
              알림기
            </h4>
            <p>
              알림기 섹션에서는 Parliament의 알림을 구성할 수 있습니다.
              사용자는 다음 방법으로 알림을 받을 수 있습니다:
            </p>
            <ol>
              <li>
                Slack
              </li>
              <li>
                Twilio
              </li>
              <li>
                이메일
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
              <strong>참고:</strong>
              알림기마다 서로 다른 유형의 이슈에 대해 알리도록 구성할 수 있습니다.
            </p>
            <!-- /notifiers -->

            <!-- themes -->
            <h4 id="themes">
              <v-icon
                icon="mdi-brush"
                class="me-2" />
              테마
            </h4>
            <p>
              테마 섹션에서는 테마를 선택하거나 직접 만들 수 있습니다.
              테마는 계정에 저장되며 모든 Arkime 앱에 적용됩니다.
            </p>
            <!-- /themes -->
          </div>
          <!-- /settings -->

          <v-divider class="my-3" />

          <!-- admin -->
          <h2 id="admin">
            <v-icon icon="mdi-shield-crown-outline" />&nbsp;
            관리
          </h2>
          <p class="lead">
            네비게이션 바의 시스템 메뉴에 있는 관리 섹션에는 Parliament를 관리하는 데 사용되는 페이지가 있습니다.
          </p>
          <ul>
            <li>
              <strong>사용자:</strong>
              사용자를 생성하고 관리합니다. usersAdmin 역할이 필요합니다.
            </li>
            <li>
              <strong>역할:</strong>
              자신이 할당할 수 있는 역할에 누가 할당되어 있는지 관리합니다.
            </li>
            <li>
              <strong>배너:</strong>
              모든 페이지 상단에 메시지를 표시합니다. parliamentAdmin 역할이 필요합니다.
            </li>
            <li>
              <strong>설정 보기:</strong>
              Parliament가 실행 중인 구성을 확인합니다.
            </li>
          </ul>
          <p>
            접근 권한이 있는 페이지만 나열됩니다.
          </p>
          <!-- /admin -->
        </v-col>
      </v-row>
    </v-container>
  </div> <!-- /help content -->
</template>
