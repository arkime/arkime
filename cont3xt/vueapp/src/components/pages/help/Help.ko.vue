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
          링크
        </h3>
        <p>
          <a
            class="no-decoration"
            href="https://arkime.com"><v-icon
              icon="mdi-home"
              class="mr-1" />Arkime 홈</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/faq"><v-icon
              icon="mdi-frequently-asked-questions"
              class="mr-1" />FAQ</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/learn"><v-icon
              icon="mdi-book-open-variant"
              class="mr-1" />문서</a> |
          <a
            class="no-decoration"
            href="https://github.com/arkime/arkime"><v-icon
              icon="mdi-github"
              class="mr-1" />GitHub</a> |
          <a
            class="no-decoration"
            href="https://slackinvite.arkime.com/"><v-icon
              icon="mdi-slack"
              class="mr-1" />Slack 참여하기</a> |
          <a
            class="no-decoration"
            href="https://arkime.com/sponsor"><v-icon
              icon="mdi-heart-outline"
              class="mr-1" />Arkime 후원하기</a>
        </p>

        <hr class="w-100 my-4">

        <h3 id="search">
          <v-icon
            icon="mdi-magnify"
            class="me-2" />
          검색
        </h3>
        <p>
          Cont3xt의 검색창에서는 구성된
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">통합</a>
          전체에 걸쳐 지표를 검색하고 결과에서 특정 패턴을 강조할 수 있습니다.
        </p>

        <h4 id="searchModes">
          검색 모드
        </h4>
        <p>
          검색창의 아이콘 버튼을 클릭하면 두 가지 모드 사이를 전환할 수 있습니다:
        </p>
        <ul class="mb-4">
          <li>
            <v-icon icon="mdi-magnify" /> <strong>질의 모드</strong> - 구성된 통합 전체에 걸쳐 지표를 검색합니다
          </li>
          <li>
            <v-icon icon="mdi-marker" /> <strong>강조 모드</strong> - 통합 결과에서 강조할 패턴을 설정합니다
          </li>
        </ul>

        <h4 id="queryMode">
          질의 모드
        </h4>
        <p>
          지표(IP 주소, 도메인, 해시 등)를 입력하고 Enter 키를 누르거나 검색 버튼을 클릭하면 구성된
          <a
            @click="openView('integrations')"
            class="no-decoration cursor-pointer">통합</a>에 질의합니다.
          결과는 통합 카드와 개요 패널에 표시됩니다.
        </p>

        <h4 id="highlightMode">
          강조 모드
        </h4>
        <p>
          강조 모드를 사용하면 검색 결과에서 특정 키워드나 패턴을 시각적으로 표시할 수 있습니다.
          강조 표시는 <strong style="background-color: #ff1493; color: white; padding: 2px 4px;">분홍색 배경</strong>으로 나타나며
          입력하는 동안 자동으로 업데이트됩니다.
        </p>

        <h5>패턴 유형</h5>
        <p><strong>일반 키워드:</strong></p>
        <ul class="mb-4">
          <li>쉼표로 구분된 키워드를 입력합니다: <code>malware,trojan,suspicious</code></li>
          <li>대소문자를 구분하지 않고 일치시킵니다</li>
          <li>정규식 특수 문자는 자동으로 이스케이프됩니다</li>
        </ul>

        <p><strong>정규식 패턴:</strong></p>
        <ul class="mb-4">
          <li><code>/pattern/flags</code> 형식을 사용합니다: <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li>다른 구문: <code>regex:/pattern/flags</code></li>
          <li>
            자주 쓰는 플래그:
            <ul>
              <li><code>g</code> - 전역 (일치하는 항목을 모두 찾음)</li>
              <li><code>i</code> - 대소문자 구분 안 함</li>
              <li><code>m</code> - 여러 줄</li>
              <li><code>s</code> - dotAll (.이 줄바꿈과도 일치)</li>
            </ul>
          </li>
          <li><strong>참고:</strong> 쉼표는 여러 패턴을 구분하는 데 사용되므로 정규식 패턴 안에서는 쓸 수 없습니다</li>
        </ul>

        <h5>예시</h5>
        <ul class="mb-4">
          <li><strong>IP 주소 강조:</strong> <code>/\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}/gi</code></li>
          <li><strong>오류 강조:</strong> <code>/ERROR|WARN/i</code></li>
          <li><strong>이메일 주소 강조:</strong> <code>/[\w._%+-]+@[\w.-]+\.[A-Za-z]{2,}/gi</code></li>
          <li><strong>CVE ID 강조:</strong> <code>/CVE-\d{4}-\d+/gi</code></li>
          <li><strong>키워드와 정규식 함께 사용:</strong> <code>suspicious,/port \d+/gi</code></li>
        </ul>

        <h5>강조 색상</h5>
        <ul class="mb-4">
          <li>
            <strong style="background-color: #ff1493; color: white; padding: 2px 4px;">분홍색 (#ff1493)</strong>
            - URL 매개변수 강조 (검색창 또는 URL에서 지정)
          </li>
          <li>
            <strong style="background-color: #ffff00; color: black; padding: 2px 4px;">노란색 (#ffff00)</strong>
            - 테이블 검색 강조 (특정 테이블 안에서 검색할 때)
          </li>
        </ul>

        <p>
          <strong>참고:</strong> 강조 패턴은 URL의 <code>?highlight=</code> 매개변수에 저장되므로
          링크로 공유할 수 있습니다.
        </p>

        <h4 id="searchOptions">
          검색 옵션
        </h4>
        <p>
          검색창 끝에 있는 작업 메뉴에는 현재 검색에 대한 옵션이 있습니다:
        </p>
        <ul class="mb-4">
          <li><strong>캐시 건너뛰기</strong> - 캐시된 결과를 무시하고 통합에 다시 질의합니다</li>
          <li><strong>하위 질의 건너뛰기</strong> - 입력한 지표만 질의하고, 그 결과에서 발견된 지표는 질의하지 않습니다</li>
          <li><strong>보고서 내려받기</strong> - 현재 결과의 보고서를 내려받습니다</li>
          <li><strong>공유 링크 복사</strong> - 이 검색의 링크를 클립보드에 복사합니다</li>
        </ul>

        <h4 id="views">
          뷰
        </h4>
        <p>
          뷰는 통합 선택을 저장해 둔 것입니다.
          왼쪽의 통합 패널에서 질의할 통합을 선택한 다음 뷰로 저장하세요.
          뷰를 선택하면 해당 통합들이 다시 선택됩니다.
          뷰는 다른 사용자 및 역할과 공유할 수 있으며,
          <a
            class="no-decoration"
            href="settings#views">설정 페이지</a>에서 관리합니다.
        </p>

        <h4 id="tags">
          태그
        </h4>
        <p>
          검색창 옆에 입력한 태그는 각 검색과 함께
          <a
            class="no-decoration"
            href="history">기록</a>에 저장되며,
          기록에서 태그로 검색할 수 있습니다.
        </p>

        <h4 id="shortcuts">
          키보드 단축키
        </h4>
        <p>
          어느 페이지에서든 <code>?</code>를 누르면 키보드 단축키 목록을 볼 수 있습니다.
        </p>

        <hr class="w-100 my-4">

        <h3 id="dateInputs">
          <v-icon
            icon="mdi-calendar"
            class="me-2" />
          날짜
        </h3>
        <p>
          검색창 아래에 표시되는 날짜 필드는
          <a
            @click="openView('linkgroups')"
            class="no-decoration cursor-pointer">링크</a>
          안의 자리표시자 값을 채우는 데 사용됩니다.
        </p>
        <p>
          Splunk 구문을 사용한 상대 날짜와 선택적 스냅(snap)이
          지원됩니다:
        </p>
        <ul class="mb-4">
          <li>
            문자열을 더하기(+) 또는 빼기(-)로 시작하여 현재 시간으로부터의
            오프셋을 나타냅니다.
          </li>
          <li>
            숫자와 단위로 시간의 양을 지정합니다.
            지원되는 시간 단위는 다음과 같습니다:
            <ul class="mb-4">
              <li>
                <strong>초:</strong> s, sec, secs, second, seconds
              </li>
              <li>
                <strong>분:</strong> m, min, mins, minute, minutes
              </li>
              <li>
                <strong>시간:</strong> h, hr, hrs, hour, hours
              </li>
              <li>
                <strong>일:</strong> d, day, days
              </li>
              <li>
                <strong>주:</strong> w, week, weeks
              </li>
              <li>
                <strong>월:</strong> M, mon, mons, month, months
              </li>
              <li>
                <strong>분기:</strong> q, qtr, qtrs, quarter, quarters
              </li>
              <li>
                <strong>년:</strong> y, yr, yrs, year, years
              </li>
            </ul>
          </li>
          <li>
            필요하면 "스냅" 시간 단위를 지정할 수 있습니다. 이 단위는 시간의 양을
            내림할 가장 가까운(또는 가장 최근의) 시간을 나타냅니다. 시간의 양과
            "스냅" 시간 단위는 "@" 문자로 구분합니다.
          </li>
        </ul>

        <hr class="w-100 my-4">

        <h3 id="history">
          <v-icon
            icon="mdi-history"
            class="me-2" />
          기록
        </h3>
        <p>
          기록 페이지에는 실행된 검색이 시각, 지표, iType,
          태그, 뷰, 결과 수, 소요 시간과 함께 나열됩니다.
          검색을 다시 실행하거나 기록에서 삭제할 수 있습니다.
          관리자는 모든 사용자의 기록을 볼 수 있습니다.
        </p>

        <hr class="w-100 my-4">

        <h3 id="stats">
          <v-icon
            icon="mdi-chart-bar"
            class="me-2" />
          통계
        </h3>
        <p>
          통계 페이지에는 각 통합과 각 iType이 처리한 조회 수,
          캐시에서 응답한 수와 통합에서 직접 응답한 수,
          실패한 수, 최근 평균 응답 시간이 표시됩니다.
        </p>
      </div> <!-- /general -->

      <!-- integrations -->
      <div v-if="visibleTab === 'integrations'">
        <h3>
          <v-icon
            icon="mdi-key"
            class="me-2" />
          통합
        </h3>
        <p>
          통합을 구성하려면
          <a
            class="no-decoration"
            href="settings#integrations">설정 페이지</a>의
          통합 섹션을 사용해야 합니다.
          대부분의 통합은 사용하려면 API 키가 필요합니다(일부는 추가 데이터도 필요합니다).
          통합은 Cont3xt 애플리케이션 단위가 아니라 사용자 단위로 구성됩니다.
          따라서 <strong>애플리케이션이 의도대로 동작하려면 모든 사용자가 자신의 통합 설정을 업데이트해야 합니다.</strong>
          또는 설정 파일(<code>cont3xt.ini</code>)에서 키를 전역으로 설정할 수도 있습니다.
          이 경우 해당 통합은 공용 계정(<v-icon icon="mdi-earth" />)으로 표시됩니다.
          일부 통합에는 API 요청 최대 횟수가 있어 사용자가 많으면 금방 소진될 수 있으므로
          이 방법은 권장하지 않습니다.
        </p>
        <p>
          각 통합에는 상태가 표시됩니다:
        </p>
        <ul class="mb-4">
          <li><v-icon icon="mdi-key-alert-outline" /> <strong>키 필요</strong> - 자격 증명이 필요하지만 아직 구성되지 않았습니다</li>
          <li><v-icon icon="mdi-check-circle" /> <strong>설정됨</strong> - 사용자의 자격 증명으로 구성되었습니다</li>
          <li><v-icon icon="mdi-earth" /> <strong>공용 계정</strong> - 관리자가 전역으로 구성했습니다. 자신의 계정을 대신 사용하려면 설정을 입력하세요</li>
          <li><v-icon icon="mdi-key-alert" /> <strong>키 미완성</strong> - 자격 증명 설정 중 일부만 입력되었습니다</li>
          <li><v-icon icon="mdi-key-outline" /> <strong>키 선택 사항</strong> - 자격 증명 없이도 동작하지만, 키가 있으면 더 높은 한도나 더 많은 데이터를 사용할 수 있습니다</li>
          <li><v-icon icon="mdi-check" /> <strong>키 불필요</strong> - 바로 사용할 수 있습니다</li>
          <li><v-icon icon="mdi-cancel" /> <strong>비활성</strong> - 사용자가 이 통합을 비활성화했습니다</li>
          <li><v-icon icon="mdi-lock" /> <strong>잠김</strong> - 관리자가 잠갔습니다 (아래 참조)</li>
        </ul>
        <p>
          통합을 펼쳐 설정을 입력하세요.
          통합을 비활성화하려면 비활성화 체크박스를 선택하세요.
          비활성화된 통합은 Cont3xt 메인 페이지의 통합 패널에 표시되지 않으며
          해당 통합에 대해서는 API 요청이 전혀 발생하지 않습니다.
        </p>
        <p>
          원본 편집 버튼을 사용하면 모든 통합 설정을 INI 형식으로 한 번에 편집할 수 있습니다.
        </p>
        <p>
          홈(<v-icon icon="mdi-home" />) 버튼은 통합의 홈페이지로 이동합니다
          (해당하는 경우). 통합에 익숙하지 않은 사용자가 문서를 찾고 통합을
          이해하는 데 도움이 됩니다.
        </p>
        <p>
          검색창을 사용하여 이름으로 통합을 검색하세요.
        </p>
        <p>
          관리자는 설정 파일에서 통합을 잠글(<v-icon icon="mdi-lock" />) 수 있습니다.
          통합을 잠그려면 해당 통합 섹션 아래에 <code>locked = true</code>를 설정합니다.
          잠긴 통합은 전역으로 구성된 설정을 사용합니다 (위의 <v-icon icon="mdi-earth" /> 참조).
          사용자는 잠긴 통합을 업데이트할 수 없습니다.
          잠긴 통합에 대해 이전에 구성한 설정은 모두 무시되고 전역 구성이 사용됩니다.
        </p>
      </div> <!-- /integrations -->

      <!-- overviews -->
      <div v-if="visibleTab === 'overviews'">
        <!-- this page should be updated if the card format section of descriptions.txt is changed -->
        <h3>
          <v-icon
            class="me-2"
            icon="mdi-file" />
          개요
        </h3>

        <p>개요를 사용하면 즐겨 보는 필드를 모두 한곳에서 볼 수 있습니다!</p>

        <p>
          제공되는 시스템 기본값 중 하나를 사용하거나 <a
            class="no-decoration"
            href="settings#overviews">직접 만들 수</a> 있습니다!
        </p>

        <p>검색을 실행하면 <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />itype</span>에 대해 선택된 기본 개요가 카드 패널에 가장 먼저 표시됩니다.</p>

        <p>
          <span class="text-info cursor-help"><html-tooltip :html="itypeTip" />itype</span> 기본값은 <v-icon
            icon="mdi-star"
            class="text-warning" /> 아이콘을 눌러 변경합니다. 이 아이콘은 <a
              class="no-decoration"
              href="settings#overviews">개요 설정</a> 페이지와, 검색 중에 표시되는
          <v-btn
            size="small"
            color="secondary"
            flat
            disabled>
            <v-icon
              icon="mdi-file"
              class="me-1" /> 개요 선택기 <v-icon
                icon="mdi-menu-down"
                class="ms-1" />
          </v-btn>에 있습니다.
        </p>

        <p>개요 필드는 렌더링에 필요한 통합과 데이터가 있을 때마다 표시됩니다.</p>
        <hr class="w-100">
        <h5>기존 필드 구성</h5>
        <p>필드가 속한 통합과 필드의 레이블만 지정하면 됩니다.</p>

        <h5>사용자 지정 필드 구성</h5>
        <p>사용자 지정 필드를 만들려면 통합 이름과 필드를 <code>Custom</code>으로 설정하세요. 그러면 사용자 지정 구성을 위한 JSON 편집 상자가 열립니다... 다음 형식을 사용하세요:</p>

        <h6>JSON 사용자 지정 필드 형식</h6>
        <ul>
          <li><strong>"label"</strong>: 사용자에게 표시할 필드 레이블</li>
          <li><strong>"field"</strong>: 필드 데이터의 경로(점을 포함할 수 있음). 설정하지 않으면 필드는 <code>"label"</code>과 같습니다. <span class="text-success">"table"</span> 유형에서는 객체 배열의 경로가 됩니다.</li>
          <li><strong class="text-secondary">"path"</strong>: field의 대안으로, 필드 경로를 문자열 배열로 미리 분리한 것입니다 (예: <code>"field": "foo.bar"</code>는 <code>"path": ["foo", "bar"]</code>와 같습니다)</li>
          <li>
            <strong>"type"</strong>: 표시 유형을 지정합니다. 기본값은 <span class="text-success">"string"</span>입니다
            <ul>
              <li><span class="text-success">"string"</span>: 일반 문자열로 표시</li>
              <li><span class="text-success">"url"</span>: 클릭할 수 있게 만들 URL</li>
              <li><span class="text-success">"externalLink"</span>: 외부 링크로 연결되는 버튼</li>
              <li><span class="text-success">"table"</span>: <code>"field"</code> 속성이 객체 배열을 가리키며, <code>"fields"</code> 속성이 반드시 있어야 합니다</li>
              <li><span class="text-success">"array"</span>: <code>"field"</code> 속성이 배열을 가리키며, <code>"join"</code>이 true가 아니면 한 줄에 항목을 하나씩 표시합니다</li>
              <li><span class="text-success">"json"</span>: 원시 JSON 표시</li>
              <li><span class="text-success">"date"</span>: 날짜 값</li>
              <li><span class="text-success">"ms"</span>: 밀리초 시간 값</li>
              <li><span class="text-success">"seconds"</span>: 초 시간 값</li>
              <li><span class="text-success">"dnsRecords"</span>: A/AAAA가 아닌 DNS 레코드 표시 (DNS 통합과 함께 사용. 아래 <i>예시</i> 참조)</li>
            </ul>
          </li>
          <li>
            <strong>"fields"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: 열을 만들 필드 목록으로, 형식은 이 형식과 같습니다
          </li>
          <li><strong>"defang"</strong>: true이면 문자열을 디팽(defang)합니다. "http"를 "hXXp"로, "."을 "[.]"로 바꿉니다</li>
          <li>
            <strong>"pivot"</strong> <c3-badge variant="primary">
              element-of: table
            </c3-badge>: true이면 이 필드가 테이블 항목의 작업 메뉴에 추가되어, 그 값으로 질의를 바꿀 수 있습니다
          </li>
          <li>
            <strong>"join"</strong> <c3-badge variant="success">
              type: array
            </c3-badge>: 이 값을 구분자로 사용하여 한 줄에 표시합니다 (예: <code>", "</code>)
          </li>
          <li>
            <strong>"fieldRoot"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: 배열의 각 객체에서 원하는 필드까지의 경로(점을 포함할 수 있음). 사실상 루트 객체 배열을 값/하위 객체의 배열로 매핑합니다.
          </li>
          <li>
            <strong class="text-secondary">"fieldRootPath"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: fieldRoot의 대안으로, fieldRoot 경로를 문자열 배열로 미리 분리한 것입니다 (예: <code>"fieldRoot": "foo.bar"</code>는 <code>"fieldRootPath": ["foo", "bar"]</code>와 같습니다)
          </li>
          <li>
            <strong>"filterEmpty"</strong> <c3-badge variant="success">
              type: table/array
            </c3-badge>: true이면 비어 있는(nullish 및 빈 문자열/배열) 행/요소를 제거합니다 (기본값은 true)
          </li>
          <li>
            <strong>"defaultSortField"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: 이 필드를 기준으로 행을 정렬합니다
          </li>
          <li>
            <strong>"defaultSortDirection"</strong> <c3-badge variant="success">
              type: table
            </c3-badge>: <code>"defaultSortField"</code>와 함께 사용하며, 행을 이 방향으로 정렬합니다 (<code>"asc"</code> 또는 <code>"desc"</code>)
          </li>
          <li>
            <strong>"altText"</strong> <c3-badge variant="success">
              type: externalLink
            </c3-badge>: 툴팁에 URL 대신 표시할 선택적 텍스트
          </li>
          <li>
            <strong>"noSearch"</strong> <c3-badge variant="primary">
              element-of: table
            </c3-badge>: 열의 검색 기능을 끄는 불리언 값. 기본값은 false입니다 (단, <span class="text-success">"externalLink"</span> 유형은 true)
          </li>
          <li><strong>"postProcess"</strong>: 데이터 값을 수정하는 <span class="text-info cursor-help"><html-tooltip :html="postProcessorTip" />postProcessors</span>의 배열</li>
        </ul>
        <h6>JSON 사용자 지정 필드 축약형</h6>
        <p>객체 대신 문자열 하나를 지정하면 <code>"label"</code>과 <code>"field"</code> 모두에 사용됩니다.</p>

        <p class="ma-0">
          따라서
        </p>
        <textarea
          class="w-50"
          :value="overviewShorthandExample"
          :disabled="true"
          size="sm"
          rows="1" />
        <p class="ma-0">
          는 다음과 같습니다:
        </p>
        <textarea
          class="w-50"
          :value="JSON.stringify(overviewShorthandExampleExpanded, undefined, 2)"
          :disabled="true"
          size="sm"
          rows="4" />

        <hr class="w-100">
        <h6>예시</h6>

        <p>참고할 만한 필드 구성 몇 가지를 소개합니다!</p>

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
          링크 그룹
        </h3>
        <p>
          다른 도구로 피벗할 수 있는 링크를 만드세요!
          링크 그룹은 설정 페이지에서 구성할 수 있으며
          Cont3xt 결과의 오른쪽에 표시됩니다.
        </p>
        <p class="mb-0">
          링크에 자리표시자 값을 사용하면 Cont3xt 결과의 데이터로
          채워집니다.
          <a
            @click="openView('general')"
            class="no-decoration cursor-pointer">날짜 필드</a>를
          변경하면 링크의 날짜 자리표시자 값도 변경됩니다.
        </p>
        <dl class="dl-horizontal">
          <dt>${indicator}</dt>
          <dd>검색 질의 (refang 처리됨)</dd>
          <dt>${type}</dt>
          <dd>검색 유형 (ip, url 등)</dd>
          <dt>${numDays}</dt>
          <dd>"시작"과 "종료" 입력 사이의 일수</dd>
          <dt>${numHours}</dt>
          <dd>"시작"과 "종료" 입력 사이의 시간 수</dd>
          <dt>${endTS}</dt>
          <dd>"종료" 입력에 지정된 종료 날짜 타임스탬프 (YYYY-MM-DDTHH:mm:ssZ)</dd>
          <dt>${startTS}</dt>
          <dd>"시작" 입력에 지정된 시작 날짜 타임스탬프 (YYYY-MM-DDTHH:mm:ssZ)</dd>
          <dt>${endDate}</dt>
          <dd>"종료" 입력에 지정된 종료 날짜 (YYYY-MM-DD)</dd>
          <dt>${startDate}</dt>
          <dd>"시작" 입력에 지정된 시작 날짜 (YYYY-MM-DD)</dd>
          <dt>${endEpoch}</dt>
          <dd>"종료" 입력에 지정된 종료 날짜의 에포크 이후 타임스탬프 (초 단위)</dd>
          <dt>${startEpoch}</dt>
          <dd>"시작" 입력에 지정된 시작 날짜의 에포크 이후 타임스탬프 (초 단위)</dd>
          <dt>${endSplunk}</dt>
          <dd>"종료" 입력에 지정된 종료 날짜 타임스탬프 (MM/DD/YYYY:HH:mm:ss)</dd>
          <dt>${startSplunk}</dt>
          <dd>"시작" 입력에 지정된 시작 날짜 타임스탬프 (MM/DD/YYYY:HH:mm:ss)</dd>
          <dt>${start|end, ...}</dt>
          <dd>
            링크에서 날짜 형식을 지정할 수 있습니다. 날짜 형식을 지정하려면 <code>start</code> 또는 <code>end</code>를 사용하세요. <strong>(아래 JSON 규칙 참조)</strong>
            <p class="m-0">
              <strong class="text-info">format</strong>
              사용할 날짜 형식이며, 브라우저의 시간대를 따릅니다. 기본값은 "YYYY-MM-DD"입니다
            </p>
            <p class="m-0">
              <strong class="text-info">timeSnap</strong>
              날짜/시간을 상대적으로 조정하는 선택적 시간 스냅입니다. 기본값은 비어 있습니다. (예: 1일 후는 "+1d", 1주 전은 "-1w" 등)
            </p>
            <p class="m-0">
              <strong>예시 (브라우저가 UTC인 경우):</strong>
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
              링크에서 값의 배열을 만들 수 있습니다. 배열은 특별하며 다양하게 사용자 지정할 수 있습니다.
              <ul class="ma-0">
                <li>배열 옵션 JSON에 공백을 넣지 마세요</li>
                <li>큰따옴표는 백슬래시로 이스케이프합니다 <code>\"</code></li>
                <li>백슬래시는 백슬래시로 이스케이프합니다 <code>\\</code></li>
                <li>JSON 키는 큰따옴표로 감싸야 합니다</li>
                <li>JSON 값은 큰따옴표로 감싸야 합니다</li>
                <li>JSON 값은 문자열이어야 합니다</li>
                <li>JSON 값은 쉼표로 구분해야 합니다</li>
                <li><code>array</code> 키워드와 배열 옵션 JSON 사이에는 반드시 쉼표(<code>,</code>)가 있어야 합니다</li>
                <li>배열 옵션 JSON을 구문 분석할 수 없으면 자리표시자가 링크에서 제거됩니다. JSON을 구문 분석할 수 없는 정확한 위치를 확인하려면 브라우저의 개발자 콘솔을 여세요.</li>
              </ul>
            </div>
            <p class="ma-0">
              <strong class="text-info">iType<sup>*</sup></strong>
              배열에 포함할 iType 값. 필수 (ip, domain, url, email, hash, phone, text)
            </p>
            <p class="ma-0">
              <strong class="text-info">include</strong>
              "all" 또는 "top". "all" = 지정한 iType의 모든 값. "top" = 지정한 iType의 최상위 값. 기본값은 "all"입니다
            </p>
            <p class="ma-0">
              <strong class="text-info">sep</strong>
              값 사이의 구분자. 기본값은 쉼표(",")입니다
            </p>
            <p class="ma-0">
              <strong class="text-info">quote</strong>
              값을 감싸는 따옴표 문자. 기본값은 없음("")입니다
            </p>
            <p class="ma-0">
              <strong>예시:</strong>
              <br>
              <code>${array,{"iType":"ip"}}</code> = 10.0.0.1,10.0.0.2,10.0.0.3
              <br>
              <code>${array,{"iType":"ip","include":"top","sep":" OR ","quote":"\""}}</code> = "10.0.0.1" OR "10.0.0.2"
              <br>
              <code>${array,{"iType":"domain","include":"all","sep":"|","quote":"'"}}</code> = 'example.com'|'test.org'|'arkime.com'
            </p>
          </dd>
        </dl>

        <h5>JSON 규칙</h5>
        <p class="mb-0">
          JSON은 링크에서 날짜 및 배열 옵션의 형식을 지정하는 데 사용됩니다.
          JSON은 유효해야 하며 다음 규칙을 따라야 합니다:
        </p>
        <ul>
          <li>배열 옵션 JSON에 공백을 넣지 마세요</li>
          <li>큰따옴표는 백슬래시로 이스케이프합니다 <code>\"</code></li>
          <li>백슬래시는 백슬래시로 이스케이프합니다 <code>\\</code></li>
          <li>JSON 키는 큰따옴표로 감싸야 합니다</li>
          <li>JSON 값은 큰따옴표로 감싸야 합니다</li>
          <li>JSON 값은 문자열이어야 합니다</li>
          <li>JSON 값은 쉼표로 구분해야 합니다</li>
          <li><code>array</code> 키워드와 배열 옵션 JSON 사이에는 반드시 쉼표(<code>,</code>)가 있어야 합니다</li>
          <li>배열 옵션 JSON을 구문 분석할 수 없으면 자리표시자가 링크에서 제거됩니다. JSON을 구문 분석할 수 없는 정확한 위치를 확인하려면 브라우저의 개발자 콘솔을 여세요.</li>
        </ul>

        <h5>예시</h5>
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
  name: 'Cont3xtHelpKo',
  mixins: [helpPage],
  data () {
    return {
      tabTitles: {
        general: '일반',
        integrations: '통합',
        overviews: '개요',
        linkgroups: '링크 그룹'
      },
      itypeTip: '지표 유형 (<code>domain</code>, <code>ip</code>, <code>url</code>, <code>email</code>, <code>phone</code>, <code>hash</code> 또는 <code>text</code>)',
      postProcessorTip: '자세한 내용은 <a class="no-decoration" href="https://github.com/arkime/arkime">Arkime GitHub</a>의 <code>cont3xt/descriptions.txt</code>를 참조하세요',
      // one for each of the examples in helpPage.js, in the same order
      exampleDescriptions: [
        'DNS 레코드',
        'Shodan 태그 배열',
        'URL Scan 보고서 링크',
        'Censys 서비스 테이블'
      ]
    };
  }
};
</script>
