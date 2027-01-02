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
        소개
      </h3>
      <p class="lead">
        <strong>
          Arkime은 대규모 오픈 소스 전체 패킷 캡처, 인덱싱 및
          데이터베이스 시스템입니다.
        </strong>
      </p>
      <p class="lead">
        Arkime은 네트워크 트래픽을 표준 PCAP 형식으로 저장하고 인덱싱하는 동시에
        인덱스를 통한 빠른 접근을 제공하여 기존 보안 인프라를
        보강합니다. Arkime은 직관적인 UI/UX로 만들어져
        의심되는 사고를 분석하는 시간을 줄여 줍니다.
        Arkime은 침입 탐지 시스템(IDS)을 대체하기 위한 것이 아니라, IDS와 함께 사용하여 네트워크 트래픽을 더 완전하게 파악할 수 있도록 하기 위한 것입니다.
      </p>

      <hr>

      <!-- LINKS -->
      <h3 id="links">
        <v-icon icon="mdi-link" />&nbsp;
        링크
      </h3>
      <v-row>
        <v-col
          cols="12"
          sm="12">
          <a href="https://arkime.com"><v-icon
            icon="mdi-home"
            class="mr-1" />Arkime 홈</a> |
          <a href="https://arkime.com/faq"><v-icon
            icon="mdi-frequently-asked-questions"
            class="mr-1" />FAQ</a> |
          <a href="https://arkime.com/learn"><v-icon
            icon="mdi-book-open-variant"
            class="mr-1" />문서</a> |
          <a href="https://github.com/arkime/arkime"><v-icon
            icon="mdi-github"
            class="mr-1" />GitHub</a> |
          <a href="https://slackinvite.arkime.com/"><v-icon
            icon="mdi-slack"
            class="mr-1" />Slack 참여하기</a> |
          <a href="https://arkime.com/sponsor"><v-icon
            icon="mdi-heart-outline"
            class="mr-1" />Arkime 후원하기</a>
        </v-col>
      </v-row>

      <hr>

      <!-- CREDITS -->
      <h3 id="credits">
        <v-icon icon="mdi-license" />&nbsp;
        크레딧
      </h3>
      <p>
        Arkime은
        <a href="https://github.com/arkime/arkime/blob/main/LICENSE">Apache License 2.0</a>에 따라
        라이선스가 부여되며 다른 많은 오픈 소스 프로젝트를 기반으로 만들어졌습니다.
        해당 프로젝트들의 라이선스는 이 버전(<a :href="releaseUrl">{{ releaseTag }}</a>)의
        <a :href="`${releaseDownloadUrl}/NOTICE.txt`">서드파티 고지</a>
        및
        <a :href="`${releaseDownloadUrl}/arkime-sbom.cdx.json`">소프트웨어 자재 명세서(SBOM)</a>에
        나열되어 있습니다.
      </p>
      <p>
        세션의 Shark 탭은 <a href="https://www.wireshark.org">Wireshark</a>의 tshark를 실행합니다.
        tshark는 GPL-2.0-or-later 라이선스가 적용되는 별도의 프로그램입니다.
        Arkime은 tshark에 링크하지 않습니다.
        Arkime 패키지(rpm, deb, apk, pkg, ...)에는 tshark가 포함되어 있지 않으며, tshark는 운영 체제 또는 선택 사항인
        tshark-arkime 패키지에서 제공됩니다. 이 패키지는 Arkime 프로젝트가 수정하지 않은 Wireshark 소스로 빌드합니다.
        Arkime Docker 이미지에는 tshark-arkime이 포함되어 있습니다.
        Wireshark는 Wireshark Foundation의 등록 상표이며, Arkime은 Wireshark Foundation과 제휴 관계가 없습니다.
      </p>
      <p v-if="tshark.admin && tshark.path">
        <v-icon
          icon="mdi-check-circle"
          color="success" />
        이 뷰어는 <code>{{ tshark.path }}</code>에 있는 tshark {{ tshark.version }} 버전을 실행합니다.
        Arkime이 허용하는 tshark 버전: {{ tsharkMinText }}. 이보다 오래된 버전은 보안 수정 사항이 빠져 있으므로 건너뜁니다.
      </p>
      <v-alert
        v-else-if="tshark.admin"
        type="warning"
        variant="tonal"
        density="compact"
        class="mb-4">
        <strong>사용할 수 있는 tshark를 찾지 못해 Shark 탭이 숨겨졌습니다.</strong>
        tshark({{ tsharkMinText }})를 설치하세요. 예를 들어 tshark-arkime 패키지는 tshark를
        <code>/opt/arkime/bin/tshark</code>에 설치합니다.
        다른 위치에 있다면 뷰어 설정의
        <a href="https://arkime.com/settings#tsharkPath"><code>tsharkPath</code></a>를
        해당 위치로 설정한 다음 뷰어를 재시작하세요.
        <div v-if="tshark.searched?.length">
          찾아본 위치: <code>{{ tshark.searched.join(', ') }}</code>
        </div>
        <div
          v-for="reason in tshark.skipped"
          :key="reason">
          건너뜀: {{ reason }}
        </div>
      </v-alert>
      <p>
        패킷 탭에서는 패킷을 <a href="https://github.com/gchq/CyberChef">CyberChef</a>에서 열 수 있습니다.
        CyberChef는 Arkime과 함께 제공되며 Apache License 2.0에 따라 라이선스가 부여됩니다.
      </p>
      <p>
        Suricata, Zeek, OpenSearch, Elasticsearch, ClickHouse, PostgreSQL, SQLite 등 기타 제품 이름은
        해당 소유자의 상표일 수 있으며, 이러한 이름의 사용이 제휴나 보증을 의미하지는 않습니다.
      </p>

      <hr>

      <!-- NAVIGATION -->
      <h3 id="navigation">
        <v-icon icon="mdi-compass-outline" />&nbsp;
        탐색
      </h3>
      <p>
        모든 페이지 상단의 네비게이션 바에는 Arkime, 세션, SPI 뷰, SPI 그래프,
        사냥(Hunt), 탐지, Featherprint 페이지로 가는 링크가 있습니다.
        나머지 페이지는 이 링크들 다음 마지막에 있는 시스템 메뉴와 바 오른쪽의 사용자 메뉴에 있습니다.
        일부 항목은 접근 권한이 있을 때만 표시됩니다.
        사냥(Hunt)은 패킷 검색 권한이 필요하고, 탐지, Featherprint, 파일, 통계는 사용자별로 숨길 수 있으며,
        업로드는 관리자가 업로드 명령을 구성했고 사용자에게 업로드 역할이 있을 때만 표시됩니다.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-help-circle" /> 도움말</dt>
        <dd>올빼미 로고와 도움말 버튼은 이 도움말 페이지를 현재 보고 있는 페이지에 해당하는 섹션으로 엽니다.</dd>
        <dt>시스템</dt>
        <dd>
          시스템 메뉴에는 파일, 통계, 업로드 페이지가 있고,
          관리 아래에 사용자, 역할, 배너, 데이터베이스, Featherprint, 설정 보기 페이지가 있습니다.
          이 중 하나 이상을 사용할 수 있을 때만 표시됩니다.
          <a
            href="help#admin"
            class="no-decoration">관리 섹션</a>을 참조하세요.
        </dd>
        <dt>버전</dt>
        <dd>마우스를 올리면 빌드 정보를 보고 더 새로운 Arkime 릴리스가 있는지 확인할 수 있습니다.</dd>
        <dt><v-icon icon="mdi-account-circle" /> 사용자 메뉴</dt>
        <dd>설정 및 기록 페이지와 사용자 인터페이스의 언어를 변경하는 언어 선택기가 있습니다. 선택한 언어는 이 브라우저에 저장됩니다.</dd>
        <dt><v-icon icon="mdi-information" /> 앱 정보</dt>
        <dd>데이터베이스 상태에 따라 색이 바뀝니다. 마우스를 올리면 사용자 정보와 데이터베이스 버전 및 상태를 볼 수 있습니다.</dd>
        <dt><v-icon icon="mdi-chevron-up-circle" /> 툴바</dt>
        <dd>현재 페이지의 검색창, 툴바, 그래프, 지도를 숨겨(또는 표시하여) 화면 공간을 더 확보합니다.</dd>
        <dt>바닥글</dt>
        <dd>마지막 검색 또는 새로고침에서 가장 느린 쿼리에 걸린 시간을 표시합니다. 클릭하면 각 쿼리의 소요 시간을 볼 수 있습니다.</dd>
        <dt><v-icon icon="mdi-lightbulb-on-outline" /> 도움말 노트</dt>
        <dd>
          왼쪽 하단 모서리에 표시되는 카드로, 현재 페이지에 대한 팁과 이 페이지로 가는 링크를 보여줍니다.
          화살표를 사용하여 팁을 차례로 넘겨 볼 수 있습니다.
          <v-icon icon="mdi-close" />는 다음에 페이지를 로드할 때까지 팁을 치워 두고,
          "무시"는 해당 메시지를 다시 표시하지 않으며, "모두 숨기기"는 모든 메시지를 다시 표시하지 않습니다.
        </dd>
      </dl>

      <hr>

      <!-- SEARCH BAR -->
      <h3 id="search">
        <v-icon icon="mdi-magnify" />&nbsp;
        검색창
      </h3>
      <div>
        <p>
          Arkime, 세션, SPI 뷰, SPI 그래프, 사냥(Hunt) 페이지는 페이지 상단의 검색창을 공유합니다.
          Arkime은 검색을 작성하는 데 아래에서 설명하는 간단한 쿼리 언어를 사용합니다.
          다른 페이지에는 자체 필터 상자가 있습니다.
        </p>
        <h6 id="searchControls">
          <v-icon icon="mdi-magnify" />&nbsp;
          검색창 컨트롤
        </h6>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-magnify" /> 검색 식</dt>
          <dd>
            쿼리를 입력하고 Enter 키를 누르거나 "검색"을 클릭하세요.
            입력하는 동안 필드 이름(최근에 사용한 필드가 먼저 나열되며 <v-icon icon="mdi-history" />로 표시됨),
            연산자, 데이터베이스의 값(두 글자 이후), <code>EXISTS!</code>, 국가 코드, 뷰 이름, <code>$shortcuts</code>에 대한 제안이 나타납니다.
            Up과 Down 키로 제안 사이를 이동하고, Tab 또는 Enter 키로 선택하며, Esc 키로 목록을 닫습니다.
          </dd>
          <dt><v-icon icon="mdi-arrow-expand" /> 확장</dt>
          <dd>긴 검색 식을 편집할 수 있는 넓은 텍스트 영역을 엽니다.</dd>
          <dt><v-icon icon="mdi-content-save" /> 저장</dt>
          <dd>검색 식을 새 <a href="help#views">뷰</a>로 저장합니다.</dd>
          <dt><v-icon icon="mdi-close" /> 지우기</dt>
          <dd>검색 식을 지웁니다.</dd>
          <dt><v-icon icon="mdi-clock-outline" /> 시간 범위</dt>
          <dd>시간 컨트롤을 엽니다. <a href="help#timebounding">시간 범위</a>를 참조하세요.</dd>
          <dt><v-icon icon="mdi-database" /> 클러스터</dt>
          <dd>멀티뷰어에서만 표시됩니다. 검색할 클러스터를 선택합니다. 사냥(Hunt) 페이지는 한 번에 하나의 클러스터만 검색할 수 있습니다.</dd>
          <dt><v-icon icon="mdi-eye" /> 뷰</dt>
          <dd>뷰를 적용, 생성 및 편집합니다. <a href="help#views">뷰</a>를 참조하세요.</dd>
          <dt><v-icon icon="mdi-menu-down" /> 작업</dt>
          <dd>세션 페이지 전용입니다. 세션을 내보내거나, 태그를 지정하거나, 제거하거나, 전송합니다. <a href="help#actions">작업</a>을 참조하세요.</dd>
          <dt><v-icon icon="mdi-cog" /> 시각화</dt>
          <dd>
            세션과 SPI 뷰 전용입니다.
            "그래프 및 지도 고정"은 스크롤하는 동안 그래프와 지도(세션 페이지에서는 열 헤더도)를 페이지 상단에 유지합니다.
            "그래프 및 지도 숨기기"는 그래프와 지도를 가져오지 않으므로 대량 쿼리의 속도가 빨라집니다.
            시간 범위가 클러스터에서 기본적으로 그래프를 가져오는 범위보다 길면 버튼이 "시각화 데이터 가져오기"로 바뀌며,
            이 쿼리에 대해서만, 이 브라우저 세션 동안, 또는 이 브라우저에서 항상 그래프를 가져오도록 할 수 있습니다.
          </dd>
        </dl>
        <h6 id="basic">
          <v-icon icon="mdi-magnify" />&nbsp;
          기본 쿼리
        </h6>
        <p>
          검색은 필드 이름, 연산자, 값을 사용하여 수행합니다.
          이를 검색 식이라고도 합니다. (예: <code>ip.src == 1.2.3.4</code>)
        </p>
        <dl class="dl-horizontal">
          <dt>필드</dt>
          <dd>
            지원되는 모든 필드와 연산자 목록은 <a
              href="help#fields"
              class="no-decoration">아래 표</a>를 참조하세요.
          </dd>
          <dt>그룹화</dt>
          <dd>괄호를 사용하여 검색어를 그룹으로 묶을 수 있습니다 (예: <code>field1==value1 &amp;&amp; (field2==value2 || field3==value3)</code>).</dd>
          <dt>논리 연산자</dt>
          <dd>AND (&amp;&amp;)와 OR (||)를 사용하여 검색어를 결합합니다. <code>!</code>로 검색어나 그룹을 부정합니다 (예: <code>!(ip.dst == 10.0.0.0/8)</code>).</dd>
          <dt>OR 목록 쿼리</dt>
          <dd>대괄호와 쉼표로 구분된 값을 사용하여 필드에서 나열된 값 중 하나라도 일치하는 것을 검색합니다 (예: <code>field==[value1,value2,value3]</code>).</dd>
          <dt>AND 목록 쿼리</dt>
          <dd>뒤집힌 대괄호를 사용하여 필드에서 나열된 값이 모두 일치하는 것을 검색합니다 (예: <code>field==]value1,value2,value3[</code>).</dd>
        </dl>
      </div>
      <div>
        <h6 id="timebounding">
          <v-icon icon="mdi-clock-outline" />&nbsp;
          시간 범위
        </h6>
        <p>
          모든 쿼리에는 시작 시간과 종료 시간이 필요합니다.
          "최근 1시간"과 같이 현재 범위를 보여주는 시간 버튼( <v-icon icon="mdi-clock-outline" /> )을 클릭하면 시간 컨트롤이 열립니다:
        </p>
        <dl class="dl-horizontal">
          <dt>프리셋</dt>
          <dd>
            15분부터 1년까지의 상대 범위와 "전체 (주의)"가 있습니다.
            하나를 선택하면 즉시 검색하며, 상대 범위는 새로 검색할 때마다 다시 계산됩니다.
            쿼리 시간 제한보다 긴 프리셋은 표시되지 않습니다.
          </dd>
          <dt>시작 / 종료</dt>
          <dd>
            정확한 시간을 <code>YYYY/MM/DD HH:mm:ss</code> 형식으로 입력하거나 달력 및 시간 선택기를 사용하세요.
            ISO 8601 시간과 뒤에 붙는 시간대(<code>Z</code>, <code>+02:00</code>, <code>EDT</code>, <code>America/New_York</code>)도 사용할 수 있습니다.
            <v-icon icon="mdi-skip-previous" /> 및 <v-icon icon="mdi-skip-next" /> 버튼은 하루의 시작 또는 끝으로 이동합니다.
            정확한 시간은 "검색"을 클릭할 때 적용됩니다.
          </dd>
          <dt>시간 경계</dt>
          <dd>세션을 시간 범위와 어떻게 대조할지 정합니다. 아래를 참조하세요.</dd>
          <dt>간격</dt>
          <dd>
            그래프의 각 막대 또는 점이 나타내는 시간의 크기입니다: 자동, 초, 분, 시간, 일 또는 주.
            자동은 시간 범위에 따라 버킷 크기를 선택합니다.
          </dd>
        </dl>
        <p>
          모든 세션에는 첫 번째 패킷, 마지막 패킷, 데이터베이스 타임스탬프가 있으므로 Arkime은
          세션을 대조하는 방법을 선택할 수 있게 해 줍니다:
        </p>
        <dl class="dl-horizontal">
          <dt>첫 번째 패킷</dt>
          <dd>세션에서 수신한 첫 번째 패킷의 타임스탬프입니다.</dd>
          <dt>마지막 패킷</dt>
          <dd>세션에서 수신한 마지막 패킷의 타임스탬프입니다. 이것이 기본값입니다.</dd>
          <dt>경계 지정됨</dt>
          <dd>세션의 첫 번째 패킷과 마지막 패킷의 타임스탬프가 모두 시간 창 안에 있어야 합니다.</dd>
          <dt>세션 겹침</dt>
          <dd>첫 번째 패킷의 타임스탬프가 시간 창의 끝보다 앞서야 하고, 동시에 마지막 패킷의 타임스탬프가 시간 창의 시작보다 뒤여야 합니다.</dd>
          <dt>데이터베이스</dt>
          <dd>세션이 데이터베이스에 기록된 타임스탬프입니다.  마지막 패킷을 수신한 후 최대 몇 분 뒤일 수 있습니다.</dd>
        </dl>
      </div>
      <div>
        <h6 id="stringSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          문자열 검색
        </h6>
        <p>
          Arkime에서 문자열 필드는 여러 가지 방법으로 검색할 수 있다는 점에서 특별합니다.
          필드가 인덱싱될 때 대소문자가 정규화될 수도 있고 그렇지 않을 수도 있으며, 이는
          <a
            href="help#fields"
            class="no-decoration">아래 필드 표</a>에 설명되어 있습니다.
          문자열 검색의 유형은 다음과 같습니다:
        </p>
        <dl class="dl-horizontal">
          <dt>와일드카드</dt>
          <dd>
            식에 <code>*</code>가 있으면 와일드카드 일치를 사용하는 것으로
            간주합니다. 지원되는 와일드카드는 (빈 문자열을 포함한) 임의의
            문자열과 일치하는 <code>*</code>와
            임의의 한 문자와 일치하는 <code>?</code>입니다. 와일드카드 쿼리는
            전체 텍스트 문자열에 대해 실행되며, 필드에 대소문자 정규화가 사용되는 경우
            정규화 이후의 문자열에 대해 실행됩니다. 예를 들어
            <code>http.uri == "www.f*k.com"</code>은 www.fork.com 또는 www.frack.com을
            포함하는 http.uri 문자열을 찾아냅니다.
          </dd>
          <dt>정규식</dt>
          <dd>
            정규식 쿼리는 슬래시로 감싸야 하며 항상 앵커가
            적용됩니다. 따라서 거의 항상 정규식 쿼리의 앞과 뒤에
            <code>.*</code>를 넣어야 합니다. 정규식 쿼리는
            전체 텍스트 문자열에 대해 실행되며, 필드에 대소문자 정규화가 사용되는 경우 정규화 이후의 문자열에 대해 실행됩니다.
            예: <code>http.uri == /.*www\.f.*k\.com.*/</code>. 정규식은
            Lucene 정규식 구현을 사용하며, 이 구현은 PCRE 기능 대부분을 지원하지 않습니다.
            ES의 <a href="https://www.elastic.co/guide/en/elasticsearch/reference/current/regexp-syntax.html">정규식 구문</a> 가이드를 확인하세요.
          </dd>
          <dt>OR 목록</dt>
          <dd>
            Arkime에서 OR 목록은 여러 개의 OR 쿼리를 간단히 쓰는 방법입니다.
            와일드카드나 정규식 문자열이 포함된 목록은 와일드카드/정규식으로 처리됩니다.
            예를 들어 <code>(protocols == http || protocols == s*)</code> 대신 <code>protocols == [http,s*]</code>를 사용하세요.
            이 쿼리는 protocols 필드에 정확히 'http'인 값이 있거나 's'로 시작하는 값이 있는 모든 세션을 검색합니다.
            OR 목록을 사용하면 <code>||</code>를 사용하는 것보다 시스템이 더 빠르게 처리할 수 있는 경우가 많습니다.
          </dd>
          <dt>AND 목록</dt>
          <dd>
            Arkime에서 AND 목록은 여러 개의 AND 쿼리를 간단히 쓰는 방법입니다.
            와일드카드나 정규식 문자열이 포함된 목록은 와일드카드/정규식으로 처리됩니다.
            예를 들어 <code>(protocols == http &amp;&amp; protocols == s*)</code> 대신 <code>protocols == ]http,s*[</code>를 사용하세요.
            이 쿼리는 protocols 필드에 정확히 'http'인 값과 's'로 시작하는 값이 모두 있는 세션을 검색합니다.
            AND 목록을 사용하면 <code>&amp;&amp;</code>를 사용하는 것보다 시스템이 더 빠르게 처리할 수 있는 경우가 많습니다.
          </dd>
        </dl>
        <h6 id="ipSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          IP 검색
        </h6>
        <p>
          IP 검색은 매우 유연하며 전체 IP 주소, 부분 IP 주소 또는
          CIDR 표기법을 사용하여 수행할 수 있습니다. 포트 번호가
          포함된 필드의 경우, 어떤 IP 표기 뒤에든 콜론(ip4) 또는
          점(ip6)과 포트 번호를 붙여 쿼리를 더 좁힐 수 있습니다. 포트도
          그 자체로 검색할 수 있는 항목이며 직접 검색할 수 있습니다. 예:
          <code>ip == 1.2.3.0/24:80</code>. 이 쿼리는 1.2.3.0/24 CIDR 범위에 속하는 IP 주소가 있고 세션 중에 포트 80을 사용한 모든 세션을 검색합니다.
          IP 검색은 여러 표기법이 섞인 IP 목록으로도 할 수 있으며, OR 목록과 AND 목록이 모두 지원됩니다: <code>ip == [1.2.3.4,5.6.7.8,1.3.0.0/16]</code>
          ipv4 또는 ipv6 트래픽만 찾으려면 해당 토큰을 사용하여 검색할 수 있습니다: <code>ip.src == ipv6</code>
        </p>
        <h6 id="numericSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          숫자 검색
        </h6>
        <p>
          숫자 필드는 기본 쿼리 유형인 같음과 같지 않음 외에 간단한 범위 연산자도
          지원합니다. 예를 들어 전송된 바이트가 10000 이하인 이벤트를 표시하려면
          다음 쿼리를 사용하세요: <code>bytes &lt;= 10000</code>.
          숫자 필드는 OR 목록과 AND 목록도 모두 지원합니다. 예: <code>port == [80,443,23]</code>
        </p>
        <h6 id="dateSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          날짜 검색
        </h6>
        <p>
          날짜 필드는 기본인 같음과 같지 않음 외에 간단한 범위 연산자도
          지원합니다. 예: <code>starttime == "2004/07/31 05:33:41"</code>.
          간단한 OR/AND 쿼리를 위한 OR 목록과 AND 목록도 모두 지원합니다. 예:
          <code>stoptime == ["2004/07/31 05:33:41","2004/07/31 06:33:41"]</code>.
          하지만 일반적으로는 검색창의
          <a
            href="help#timebounding"
            class="no-decoration">시간 범위</a>
          컨트롤을 사용하는 편이 훨씬 쉽습니다.
          <strong>중요</strong>: starttime 또는 stoptime을 사용해도 쿼리의 전체
          <a
            href="help#timebounding"
            class="no-decoration">시간 범위</a>는
          변경되지 <strong>않습니다</strong>.
          마지막으로, Splunk 구문을 사용한 상대 날짜와 선택적 스냅(snap)이
          지원됩니다:
        </p>
        <ul>
          <li>
            문자열을 더하기(+) 또는 빼기(-)로 시작하여 현재 시간으로부터의
            오프셋을 나타냅니다.
          </li>
          <li>
            숫자와 단위로 시간의 양을 지정합니다.
            지원되는 시간 단위는 다음과 같습니다:
            <ul>
              <li>
                <strong>초:</strong> s, sec, secs, second, seconds
              </li>
              <li>
                <strong>분:</strong> m, min, minute, minutes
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
                <strong>월:</strong> mon, month, months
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
        <h6 id="fieldExistsSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          필드 존재 검색
        </h6>
        <p>
          특수 비교 값인 <code>field == EXISTS!</code> 또는 그 부정인 <code>field != EXISTS!</code>를 사용하여
          세션에 필드가 설정되어 있는지 여부를 확인할 수 있습니다.
          예를 들어 인증서에 발급자 일반 이름(common name)은 없지만 발급자 조직 이름(organizational name)은
          있는지 확인하려면 다음 쿼리를 사용할 수 있습니다:
          <code>cert.issuer.cn != EXISTS! &amp;&amp; cert.issuer.on == EXISTS!</code>
        </p>
        <h6 id="shortcutSearch">
          <v-icon icon="mdi-magnify" />&nbsp;
          바로가기
        </h6>
        <p>
          바로가기는 IP 목록처럼 이름이 붙은 값 목록이며, 검색에서 값 대신 사용할 수 있습니다:
          <code>ip.src == $MY_IPS</code>. 검색창에 <code>$</code>를 입력하면 사용할 수 있는 바로가기를 볼 수 있습니다.
          존재하지 않는 바로가기를 사용하면 오류가 발생합니다.
          바로가기는 <a href="help#settings">설정</a>에서 만들고 공유합니다.
        </p>
        <h6 id="examples">
          <v-icon icon="mdi-magnify" />&nbsp;
          예시
        </h6>
        <div class="mt-2">
          러시아(RU) 또는 중국(CN)과 관련되어 있고 포트 80을 사용하며
          호스트 이름에 "com"이 포함된 모든 세션 찾기:
          <pre>(country == RU || country == CN) &amp;&amp; port == 80 &amp;&amp; host == *com</pre>
        </div>
        <div class="mt-2">
          유형이 "text/plain"이고 캐나다(CA)와 관련되어 있으며
          패킷이 20개 미만인 모든 세션 찾기:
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
        Arkime 페이지는 대시보드입니다. 즉, 각각 현재 검색과 시간 범위를 차트로 보여주는 위젯들의 격자입니다.
        모든 위젯은 검색창의 식에 대시보드 필터와 위젯 자체의 필터 또는 뷰를 더하여 검색합니다.
        뷰어를 세션 대신 이 페이지로 열려면
        <a href="help#settings">설정</a>에서 시작 페이지를 Arkime으로 설정하세요.
      </p>
      <p>
        <em>
          <strong>참고:</strong>
          대시보드는 한 번에 제한된 기간만 검색할 수 있습니다 (관리자가
          <code>dashboardMaxQueryDays</code>를 변경하지 않았다면 7일). 시간 범위가 이보다 길거나 전체이면 위젯이 로드되지 않고 그 이유를 설명하는 경고가 표시됩니다.
        </em>
      </p>
      <div>
        <h6 id="dashboards">
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          대시보드
        </h6>
        <p>
          Arkime에는 기본 제공 대시보드가 포함되어 있습니다: 개요, 연결, 프로토콜별 대시보드,
          그리고 분석 폴더의 인증서, 데이터베이스, 파일, 호스트, 멀티캐스트, OT, 라우팅, 보안, 소프트웨어, 터널.
          Suricata, Zeek Intel 같은 플러그인은 해당 필드가 존재하면 자체 대시보드를 추가합니다.
          기본 제공 대시보드는 변경할 수 없지만, 사본을 저장하여 그 사본을 변경할 수 있습니다.
          관리자는 내보낸 <code>*.dashboard.json</code> 파일을 <code>dashboardsDir</code> 디렉터리에 넣어 대시보드를 더 추가할 수 있습니다.
        </p>
        <p>
          이 페이지는 URL에 지정된 대시보드(<code>?dashboard=&lt;id&gt;</code>)를 열고,
          없으면 기본 대시보드를, 그것도 없으면 개요를 엽니다.
          대시보드 메뉴에서 대시보드에 별표를 표시하면 기본 대시보드가 됩니다.
        </p>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-palette" /> 팔레트</dt>
          <dd>차트에 사용할 색상 팔레트를 선택합니다.</dd>
          <dt><v-icon icon="mdi-plus" /> 위젯 추가</dt>
          <dd>위젯을 추가하고 위젯 편집기를 엽니다.</dd>
          <dt><v-icon icon="mdi-content-save" /> 대시보드</dt>
          <dd>
            기본 제공 대시보드와 저장된 대시보드를 (폴더별로 묶어) 나열하며, 클릭하면 해당 대시보드를 불러옵니다.
            여기에서 새 대시보드를 시작하거나, 현재 대시보드를 저장하거나(또는 새 대시보드로 저장하거나),
            대시보드를 JSON으로 가져오거나 내보내고, 모든 차트를 PNG로 내보내고, 브라우저의 인쇄 대화 상자를 사용하여 대시보드를 PDF로 저장하고,
            기본 대시보드를 설정하고(<v-icon icon="mdi-star-outline" />), 자신의 대시보드를 편집하거나 삭제할 수도 있습니다.
            대시보드는 역할 및 사용자와 각각 보기 또는 편집 권한으로 공유할 수 있으며, 폴더로 정리할 수 있습니다.
          </dd>
          <dt><v-icon icon="mdi-cog" /> 설정</dt>
          <dd>
            대시보드 설정입니다. 대시보드 필터는 이 대시보드의 모든 위젯에 추가되는 검색 식입니다.
            필터가 설정되어 있으면 <v-icon icon="mdi-filter-outline" /> 칩에 표시됩니다.
          </dd>
          <dt><v-icon icon="mdi-tune-variant" /> 컨트롤</dt>
          <dd>대시보드의 필터 컨트롤에서 선택한 값을 보여줍니다. <v-icon icon="mdi-close" />를 누르면 선택이 지워집니다.</dd>
          <dt><v-icon icon="mdi-cancel" /> 취소</dt>
          <dd>로드를 취소합니다. 완료되지 않은 위젯은 "실패한 항목 모두 재시도"로 다시 로드할 수 있습니다.</dd>
          <dt><v-icon icon="mdi-refresh-auto" /> 자동 새로 고침</dt>
          <dd>30초에서 1시간 사이의 타이머로 모든 위젯을 다시 로드합니다. 페이지가 숨겨져 있는 동안에는 건너뜁니다.</dd>
        </dl>
        <p>
          자신의 대시보드와 공유받은 대시보드는
          <a href="help#settings">설정</a>에서도 이름을 바꾸고, 다시 공유하고, 순서를 바꾸고, 삭제할 수 있습니다.
        </p>
        <h6 id="widgets">
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          위젯
        </h6>
        <ul>
          <li>위젯의 <v-icon icon="mdi-drag-vertical" />를 끌어 위젯을 옮기고, 오른쪽 또는 아래쪽 가장자리를 끌어 크기를 조정합니다 (너비 1~4열, 높이 1~8행).</li>
          <li>위젯의 제목을 클릭하면 같은 그래프를 SPI 그래프에서 열거나, 같은 세션을 세션 페이지에서 엽니다.</li>
          <li><v-icon icon="mdi-information-outline" />는 위젯이 어떻게 구성되어 있는지 보여줍니다.</li>
          <li>
            <v-icon icon="mdi-dots-vertical" /> 메뉴는 위젯을 편집하거나, SPI 그래프 또는 세션에서 열거나,
            <a href="help#savedGraphs">SPI 그래프의 저장된 그래프</a>로 저장하거나, PNG 또는 CSV로 다운로드하거나, 쿼리에 걸린 시간을 표시하거나, 위젯을 제거합니다.
          </li>
          <li>차트의 값을 클릭하면 <a href="help#valueMenu">값 메뉴</a>가 열립니다. 타임라인 위를 끌면 시간 범위가 변경됩니다.</li>
        </ul>
        <p>
          차트 위젯은 <a href="help#spigraphTypes">SPI 그래프의 그래프 유형</a>과 같습니다
          (단, 테이블은 테이블 (고유)와 테이블 (교차)로 나뉩니다).
          다음 위젯은 대시보드에만 있습니다:
        </p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>지도</dt>
          <dd>세션 또는 임의의 지표에 따라 국가에 음영을 넣은 세계 지도입니다.</dd>
          <dt>메트릭</dt>
          <dd>검색에 대한 큰 숫자 하나, 또는 필드의 상위 값마다 숫자 하나를 표시하며, 선택적으로 추세선과 전날 또는 전주와의 비교를 함께 표시합니다.</dd>
          <dt>게이지</dt>
          <dd>경고 및 심각 수준과 함께 게이지로 그린 지표입니다.</dd>
          <dt>세션 목록</dt>
          <dd>일치하는 세션을 간결한 테이블로 보여주며, 열, 정렬, 행 수를 선택할 수 있습니다.</dd>
          <dt>캡처 통계</dt>
          <dd>캡처 노드의 현재 통계입니다.</dd>
          <dt>시간 정보</dt>
          <dd>검색의 시간 범위와 시간 경계입니다.</dd>
          <dt>Markdown</dt>
          <dd>제목, 굵게, 기울임꼴, 코드, 목록, 링크를 사용할 수 있는 메모입니다.</dd>
          <dt>대시보드</dt>
          <dd>다른 대시보드로 가는 링크입니다.</dd>
          <dt>필터 컨트롤</dt>
          <dd>대시보드를 필터링할 값을 선택할 수 있습니다. 아래를 참조하세요.</dd>
        </dl>
        <p>
          위젯 편집기에서는 위젯의 제목, 보기(유형), 필드(하나 또는 여러 개)를 설정하고, 유형에 따라
          지표와 그 집계 방법(합계, 평균, 최소, 최대, 고유 개수, 중앙값 또는 90, 95, 99번째 백분위수),
          분할 기준이 되는 두 번째 필드, 누적 또는 그룹 막대, 방향, 선형·로그·퍼센트 축,
          전날 또는 전주와의 비교, 경고 및 심각 수준, 숫자 버킷, 표시할 값의 수와 순서,
          위젯 크기, 위젯 자체의 필터 또는 뷰를 설정합니다. SPI 그래프의 저장된 그래프에서 시작할 수도 있습니다.
        </p>
        <h6 id="dashboardVariables">
          <v-icon icon="mdi-tune-variant" />&nbsp;
          필터 컨트롤 &amp; 변수
        </h6>
        <p>
          필터 컨트롤 위젯은 필드의 상위 값 목록(세션 수 포함), 숫자 필드의 범위 슬라이더,
          또는 텍스트 상자(<code>*</code> 와일드카드 사용 가능)입니다.
          선택한 값은 모든 위젯을 필터링하거나, 변수만 설정합니다.
          위젯의 제목이나 필터, 또는 대시보드 필터에서 변수를 <code>${name}</code> 형태로 사용하면 선택한 값으로 치환됩니다.
          아무것도 선택하지 않으면 제목에는 "전체"가 표시되고, 필터에서 변수를 사용하는 부분은 제외됩니다.
          선택한 값은 URL에 유지되므로 필터링된 대시보드를 링크로 공유할 수 있습니다.
          차트의 값을 클릭하면 "이 값으로 대시보드 필터링"이 제공되기도 합니다.
        </p>
      </div>

      <hr>

      <!-- SESSIONS -->
      <h3 id="sessions">
        <v-icon icon="mdi-swap-horizontal" />&nbsp;
        세션
      </h3>
      <p>
        Arkime의 세션 페이지는 분석가가 조사 중인 세션에 대한 대부분의 세부 정보를
        확인하는 곳입니다. <a href="help#search">검색창</a>에 검색을 입력한 다음
        세션을 열어 메타데이터와 패킷을 확인하세요.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-swap-horizontal" />&nbsp;
          페이징
        </h6>
        <p>
          검색창 아래의 페이징 컨트롤로 반환된 세션을 페이지당 10개에서 1,000개(기본값 50개)씩 넘겨 볼 수 있습니다.
          "...개 중 ... 표시 중" 텍스트 위에 마우스를 올리면 전체적으로 몇 개의 세션이 검색되었는지 볼 수 있습니다.
        </p>
        <h6 id="views">
          <v-icon icon="mdi-eye" />&nbsp;
          뷰
        </h6>
        <p>
          "뷰"는 기존 쿼리에 추가되는 검색 식입니다.
          세션 집합을 제한하며 데이터베이스의 뷰와 비슷합니다.
          뷰는 분석가가 정기적으로 실행하게 되는 공통 검색 쿼리에 사용하는 것이 좋습니다.
          뷰는 다른 사용자 및 역할과 공유할 수 있습니다.
        </p>
        <p>
          사용자는 현재 세션 열 구성을 뷰와 함께 저장할 수 있습니다.
          뷰가 열 구성과 함께 저장된 경우, 뷰를 적용하면
          세션 테이블의 열도 함께 업데이트됩니다.
        </p>
        <p>
          또한 검색 식 입력란 오른쪽에 있는 저장 버튼( <v-icon icon="mdi-content-save" /> )을
          클릭하면 검색 식을 뷰로 쉽게 저장할 수 있습니다.
        </p>
        <div class="mt-2">
          뷰를 보려면 눈 모양 버튼
          ( <v-icon icon="mdi-eye" /> )을 클릭하세요. 이 메뉴에서 분석가는 다음을 할 수 있습니다:
          <ul>
            <li>
              뷰의 이름을 클릭하여 뷰를 적용합니다. 그러면 뷰가 현재 쿼리 위에 겹쳐지고 검색이 실행됩니다.
              세션 테이블의 열이 뷰와 함께 저장된 경우 테이블 열이 업데이트됩니다.
              뷰 사용을 중지하려면 "없음"을 클릭하세요. 공유된 뷰는 <v-icon icon="mdi-share-all" />로 표시됩니다.
            </li>
            <li>
              "새 뷰" ( <v-icon icon="mdi-plus-circle" /> )를 클릭하여 현재 쿼리를 새 뷰로 추가합니다.
            </li>
            <li>
              편집 버튼을 클릭하여 뷰를 업데이트합니다.
              ( <v-icon icon="mdi-pencil-box" /> )
              뷰를 만든 사용자나 관리자만 뷰를 편집하거나 삭제할 수 있습니다.
            </li>
            <li>
              삭제 버튼을 클릭하여 뷰를 삭제합니다.
              ( <v-icon icon="mdi-trash-can-outline" /> )
            </li>
            <li>
              식 적용 버튼을 클릭하여 뷰의 검색 식을 검색 식 입력란에
              넣습니다. ( <v-icon
                icon="mdi-share"
                class="mdi-flip-h" /> )
              참고: 검색을 실행하지는 않습니다.
            </li>
            <li>
              열 적용 버튼을 클릭하여 이 뷰의 열 구성을 세션 테이블에
              적용합니다. ( <v-icon icon="mdi-view-column" /> )
              참고: 검색을 실행하고 세션 테이블 열을 업데이트합니다.
            </li>
          </ul>
        </div>
        <h6 id="actions">
          <v-icon icon="mdi-menu-down" />&nbsp;
          작업
        </h6>
        <div>
          검색창 옆의 작업 ( <v-icon icon="mdi-menu-down" /> ) 버튼에는 다음 항목이 있습니다:
          <ol>
            <li>세션의 패킷에 대한 PCAP 내보내기 또는 PCAPNG 내보내기. PCAPNG는 모든 인터페이스와 링크 유형을 유지합니다. 링크 유형이 섞이게 되는 PCAP은 거부됩니다.</li>
            <li>세션의 필드에 대한 CSV 내보내기.</li>
            <li>태그 추가 또는 태그 제거. 태그가 지정된 세션은 나중에 <code>tags == "blah"</code>로 찾을 수 있습니다.</li>
            <li>데이터 제거. 패킷을 스크럽하거나 SPI 데이터를 삭제합니다 (데이터 제거 권한이 있는 경우).</li>
            <li>추가 분석을 위해 세션을 다른 Arkime 클러스터로 전송 (구성된 클러스터마다 항목 하나).</li>
            <li>교차 지점 내보내기. 여러 필드의 고유한 조합 수를 세고 결과를 새 탭에서 엽니다.</li>
            <li>주기적 쿼리 생성. 사냥 페이지의 주기적 쿼리 탭을 새 탭에서 엽니다.</li>
          </ol>
          내보내기, 태그, 제거, 전송 작업은 열려 있는 세션,
          현재 페이지에 표시된 세션, 또는 검색과 일치하는 모든 세션에 적용할 수 있습니다.
          연결된 세그먼트로 분할된 긴 세션의 다른 세그먼트도 포함할 수 있습니다.
        </div>
        <h6 id="visualizations">
          <v-icon icon="mdi-chart-bar" />&nbsp;
          시각화
        </h6>
        <div>
          세션 및 SPI 뷰 페이지는 결과 위에 검색의 타임라인 그래프를 표시합니다.
          그래프 위에 마우스를 올리면 컨트롤이 표시됩니다:
          <ul>
            <li>
              세션 기준으로 보거나, <a href="help#settings">설정</a>에서 선택한 타임라인 데이터 필터 기준으로 봅니다
              (기본값은 패킷, 바이트, 데이터 바이트).
              패킷, 바이트, 데이터 바이트는 출발지와 목적지를 서로 다른 색으로 표시합니다.
            </li>
            <li>선 또는 막대형(Bars) 그래프를 선형 또는 로그(Log) 스케일로 표시합니다.</li>
            <li>
              그래프 위를 클릭한 채 끌면 해당 시간대로 좁혀 들어갑니다.
              참고: 새 쿼리가 실행됩니다.
            </li>
            <li>
              <v-icon icon="mdi-magnify-plus" /> 및 <v-icon icon="mdi-magnify-minus" />는 확대 및 축소하고,
              <v-icon icon="mdi-chevron-left" /> 및 <v-icon icon="mdi-chevron-right" />는 드롭다운에서 선택한 만큼
              시간을 앞뒤로 이동합니다. 참고: 새 쿼리가 실행됩니다.
            </li>
            <li>
              "캡처 재시작"은 약 최근 10일 동안 캡처 노드가 시작될 때마다
              점선을 그립니다.
              이 표시를 활용하여 세션에 대해 잘못된 가정을 하지 않도록 하세요.
              캡처 프로세스가 재시작되면 프로토콜 상태 정보가
              사라지고 세그먼트 수가 다시 시작됩니다.
            </li>
            <li>"전체 기간"은 각 세션을 하나의 시간 버킷에서만 세는 대신 세션이 걸쳐 있는 모든 시간 버킷에서 셉니다.</li>
            <li>점선은 현재 시간을 표시하며, 관리자가 구성한 경우 업무 시간에 음영이 표시됩니다.</li>
          </ul>
          <v-icon icon="mdi-earth" />를 클릭하면 세션의 국가를 보여주는 세계 지도가 열립니다.
          출발지(S), 목적지(D), XFF 국가를 켜고 끌 수 있고, <v-icon icon="mdi-arrow-expand" />로 확장하여 상위 10개를 볼 수 있으며,
          버튼이나 마우스 휠로 확대/축소할 수 있습니다. 국가를 클릭하면 검색에 추가됩니다.
        </div>
        <h6 id="sessionsTable">
          <v-icon icon="mdi-table" />&nbsp;
          세션 테이블
        </h6>
        <p>
          첫 번째 열 헤더에 있는 테이블 옵션 버튼( <v-icon icon="mdi-table-cog" /> )으로 다음을 할 수 있습니다:
        </p>
        <ul>
          <li>표시된 모든 세션 열기(최대 50개) 또는 열려 있는 모든 세션 닫기.</li>
          <li>테이블을 창에 맞추기.</li>
          <li>가시 열 전환 ( <v-icon icon="mdi-view-column" /> ). 필드를 찾을 수 있는 검색 상자가 있습니다.</li>
          <li>
            열을 열 레이아웃으로 저장 ( <v-icon icon="mdi-content-save-plus" /> )하거나, 불러온 레이아웃을 업데이트하거나,
            저장된 레이아웃을 불러옵니다 ( <v-icon icon="mdi-folder-open" /> ). 여기에는 공유받은 레이아웃
            ( <v-icon icon="mdi-account-multiple" /> )과 "Arkime 기본값"도 포함됩니다.
            레이아웃은 <a href="help#settings">설정</a>에서 편집하고 공유합니다.
          </li>
        </ul>
        <p>
          <em>
            <strong>예시:</strong>
            의심스러운 IRC 세션을 조사하는 분석가는 시작 시간, 출발지 IP, 목적지 IP, 목적지 포트, IRC 채널, IRC 닉네임 열만 표시하고,
            이를 레이아웃으로 저장한 다음 다음 조사 때 다시 불러올 수 있습니다.
          </em>
        </p>
        <p>
          항상 마지막에 있는 정보 열은 각 세션에서 눈여겨볼 만한 몇 가지 필드를 보여줍니다.
          정보 열 자체의 <v-icon icon="mdi-table-cog" /> 버튼으로 표시할 필드를 선택, 저장, 불러올 수 있습니다.
        </p>
        <div class="mt-2">
          열 헤더 위에 마우스를 올리고 열 메뉴 ( <v-icon icon="mdi-menu-down" /> ) 버튼을 클릭하면 다음을 할 수 있습니다:
          <ul>
            <li>열 숨기기</li>
            <li>열의 고유 값 내보내기 (개수 포함 또는 미포함, IP 필드의 경우 포트 포함)</li>
            <li>필드를 <a href="help#spigraph">SPI 그래프</a>에서 열기</li>
            <li>검색에 <code>field == EXISTS!</code> 추가</li>
            <li>필드로 피벗. 이 페이지의 모든 값을 검색하는 새 세션 탭이 열립니다</li>
          </ul>
        </div>
        <p>
          열 헤더를 클릭하면 해당 열로 정렬하고, shift-클릭하면 보조 정렬을 추가(또는 제거)합니다.
          열 헤더를 끌어 열을 옮기고, 가장자리를 끌어 크기를 조정합니다.
        </p>
        <p>
          세션이 열려 있는 동안에는 페이지 오른쪽의 <v-icon icon="mdi-chevron-double-left" /> 탭에
          열린 세션이 나열됩니다. 하나를 클릭하면 해당 세션으로 스크롤합니다.
        </p>
        <h6 id="sessionDetail">
          <v-icon icon="mdi-plus" />&nbsp;
          세션 상세 정보
        </h6>
        <p>
          세션 왼쪽의 더하기 버튼을 클릭하면 세션이 열립니다.
          세션 상세 정보에는 최대 세 개의 탭이 있으며, 어느 탭이 먼저 열릴지는 <a href="help#settings">설정</a>에서 지정합니다.
        </p>
        <dl class="dl-horizontal has-icons">
          <dt><v-icon icon="mdi-information-outline" /> 상세 정보</dt>
          <dd>
            세션의 모든 필드를 일반 카드와 각 프로토콜 카드에 차례로 보여줍니다.
            카드의 제목을 클릭하면 카드가 접히고, <v-icon icon="mdi-view-column" /> 버튼으로 1열, 2열 또는 3열로 표시할 수 있습니다.
            각 필드 옆의 레이블 메뉴는 고유 값을 내보내거나, SPI 그래프에서 열거나,
            열 또는 정보 열에서 필드를 전환하거나, 검색에 <code>EXISTS!</code>를 추가합니다.
          </dd>
          <dt><v-icon icon="mdi-package-variant-closed" /> 패킷</dt>
          <dd>
            세션의 패킷입니다. 표시할 패킷 수와 형식(일반, ASCII, UTF-8 또는 HEX)을 선택하고,
            출발지 및 목적지 패킷을 표시하거나 숨길 수 있습니다.
            패킷 옵션 메뉴는 원시 또는 재조합된 패킷, 패킷 정보(타임스탬프), 줄 번호(HEX)를 표시하고,
            데이터 압축을 해제하고, 이미지와 파일을 표시하고(민감한 이미지를 조사하는 경우 주의하세요),
            디코딩(UnXOR, Unbase64)을 적용하고, 패킷을 CyberChef에서 엽니다.
            PCAP을 볼 권한이 없으면 숨겨집니다.
          </dd>
          <dt><v-icon icon="mdi-magnify-scan" /> Shark</dt>
          <dd>
            패킷을 Wireshark 방식으로 분석한 결과로, 크기를 조절할 수 있는 창에 패킷 목록, 프로토콜 트리, 16진수 바이트를 보여줍니다.
            뷰어는 분석을 위해 <a href="https://www.wireshark.org">Wireshark</a>의
            <a href="https://www.wireshark.org/docs/man-pages/tshark.html">tshark</a>를 별도의 프로그램으로 실행합니다.
            뷰어에 tshark가 설치되어 있을 때만 표시됩니다.
            <a
              href="help#credits"
              class="no-decoration">크레딧</a>을 참조하세요.
          </dd>
        </dl>
        <p>
          각 탭에는 찾기 상자( <v-icon icon="mdi-magnify" /> )가 있습니다. 패킷 탭에서는 패킷 내용을 ascii, hex 또는 정규식으로 검색합니다.
          탭 위의 툴바로 다음을 할 수 있습니다:
        </p>
        <ul>
          <li><v-icon icon="mdi-link" /> 세션의 고유 링크(permalink)를 복사하거나, 열거나, 해당 링크로 피벗</li>
          <li><v-icon icon="mdi-download" /> 세션을 PCAP 또는 PCAPNG로 다운로드. 세그먼트로 나뉜 세션의 경우 해당 세그먼트 또는 전체 세션</li>
          <li><v-icon icon="mdi-arrow-up-circle" /> <v-icon icon="mdi-arrow-down-circle" /> 원시 출발지 또는 목적지 데이터 다운로드</li>
          <li><v-icon icon="mdi-source-branch" /> 긴 세션의 모든 세그먼트 검색</li>
          <li><v-icon icon="mdi-cog" /> 이 세션 내보내기, 태그 지정, 제거 또는 전송</li>
        </ul>
        <h6 id="valueMenu">
          <v-icon icon="mdi-menu-down" />&nbsp;
          값 메뉴
        </h6>
        <p>
          Arkime의 거의 모든 곳(세션 테이블, 세션 상세 정보, SPI 뷰, SPI 그래프, Featherprint)에서 필드 값을 클릭하면 해당 값의 메뉴가 열립니다:
        </p>
        <ul>
          <li><strong>그리고</strong>, <strong>그리고 아님</strong>, <strong>또는</strong>, <strong>또는 아님</strong>으로 값을 검색에 추가 (IP 필드의 경우 포트와 함께 추가 가능)</li>
          <li>세션 열기, 새 세션 탭, 또는 이 값만 포함한 새 세션 탭</li>
          <li>값 복사</li>
          <li>관리자가 구성한 값 작업 (예: IP에 대한 Featherprint Lookup)</li>
        </ul>
        <p>시작 시간이나 종료 시간을 클릭하면 검색의 시작 시간 또는 종료 시간이 설정됩니다.</p>
      </div>

      <hr>

      <!-- SPI VIEW -->
      <h3 id="spiview">
        <v-icon icon="mdi-eyedropper" />&nbsp;
        SPI 뷰
      </h3>
      <p>
        SPI(Session Profile Information, 세션 프로필 정보) 뷰는 분석가가 더 자세히 조사하려는 세션의 특정 지표를 깊이 살펴보는 데 사용됩니다.
        선택한 필드의 상위 값을 개수와 함께 보여주므로 데이터에 무엇이 있는지 한눈에 파악할 수 있습니다.
        쿼리를 직접 작성하는 대신, 분석가는 값을 클릭하여 <a href="help#valueMenu">값 메뉴</a>로 검색에 추가할 수 있습니다.
        예를 들어 현재 시간 창 동안 기록된 모든 BASIC 인증 헤더를 보려면 http 카테고리를 열고
        http.authorization 필드를 켜세요. 그런 다음 특정 인증 문자열을 포함하도록 검색을 업데이트하거나,
        와일드카드를 사용하여 특정 유형의 인증 헤더를 모두 볼 수 있습니다 (Basic *, BEARER * 등).
      </p>
      <ul>
        <li>
          필드는 카테고리로 묶여 있습니다. 카테고리의 제목을 클릭하면 열리거나 닫힙니다.
          각 카테고리에는 프로토콜이 개수와 함께 나열되며, "모두 로드"와 "모두 제거"는 해당 카테고리의 모든 필드를 표시하거나 숨깁니다.
        </li>
        <li>
          카테고리에서 필드 이름을 클릭하여 표시하거나 숨길 수 있고, 카테고리 안에서 필드를 검색할 수도 있습니다.
          <v-icon icon="mdi-chevron-double-down" />는 카테고리의 모든 필드를 보여줍니다.
        </li>
        <li>
          표시된 각 필드에는 값이 개수와 함께 나열됩니다. "더 보기" 또는 "간략히"를 클릭하면 값이 100개씩 더 표시되거나 덜 표시됩니다.
          필드의 메뉴로 필드를 숨기거나, 고유 값을 내보내거나, SPI 그래프에서 열거나, 필드로 피벗할 수 있습니다
          (나열된 모든 값을 검색하는 새 세션 탭이 열립니다).
        </li>
        <li><a href="help#visualizations">타임라인 그래프와 지도</a>는 세션 페이지와 똑같이 동작합니다.</li>
      </ul>
      <p>
        <strong>팁:</strong>
        분석가는 필드 구성 저장/불러오기 ( <v-icon icon="mdi-view-column" /> ) 버튼을 클릭하여
        SPI 뷰 페이지에서 표시하거나 숨긴 필드를 저장하거나 불러올 수 있습니다. 이 레이아웃은 <a href="help#settings">설정</a>에서 공유하고 편집할 수 있습니다.
      </p>

      <hr>

      <!-- SPI GRAPH -->
      <h3 id="spigraph">
        <v-icon icon="mdi-chart-bar" />&nbsp;
        SPI 그래프
      </h3>
      <p>
        SPI 그래프 페이지는 임의의 필드의 상위 값을 차트로 보여줍니다. 이 페이지는 활동을 한눈에 살펴보는 데에도,
        심층 분석에도 매우 유용합니다. 예를 들어 현재 시간 창에서 관찰된 http.user 값을 차트로 보려면
        SPI 그래프 필드 상자에 http.user를 입력하세요.
        그래프 유형을 선택할 수 있으며, 연결, 연결 트리, 연결 원형 그래프 유형은 누가 누구와 통신하는지 보여줍니다.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-chart-bar" />&nbsp;
          툴바
        </h6>
        <dl class="dl-horizontal has-icons">
          <dt>그래프 유형</dt>
          <dd>그래프의 유형입니다. <a href="help#spigraphTypes">아래</a>를 참조하세요.</dd>
          <dt><v-icon icon="mdi-content-save" /> 저장된 그래프</dt>
          <dd><a href="help#savedGraphs">저장된 그래프</a> 메뉴입니다.</dd>
          <dt><v-icon icon="mdi-cog" /> 설정</dt>
          <dd>그래프의 모든 설정입니다. <a href="help#spigraphSettings">그래프 설정</a>을 참조하세요.</dd>
          <dt>SPI 그래프</dt>
          <dd>그래프로 그릴 필드입니다. 기본값은 <a href="help#settings">설정</a>에서 지정합니다.</dd>
          <dt>최대 요소 수</dt>
          <dd>필드의 상위 값을 몇 개 표시할지 정합니다. 값이 많은 필드에서 더 많은 값을 보려면 늘리세요.</dd>
          <dt>지표</dt>
          <dd>세션 또는 타임라인 데이터 필터 중 하나입니다 (지원하는 유형에 한함).</dd>
          <dt>다른 필드 추가</dt>
          <dd>
            막대, 도넛형, 와플, 테이블, 트리맵, 생키(Sankey), 매트릭스, 모자이크는 둘 이상의 필드를 그래프로 그릴 수 있습니다.
            추가된 각 필드는 칩으로 표시되며, 끌어서 순서를 바꾸거나 <v-icon icon="mdi-close" />로 제거할 수 있습니다.
          </dd>
          <dt><v-icon icon="mdi-download" /> CSV 내보내기</dt>
          <dd>데이터를 CSV 파일로 내보냅니다 (지원하는 유형에 한함).</dd>
        </dl>
        <h6 id="spigraphTypes">
          <v-icon icon="mdi-chart-bar" />&nbsp;
          그래프 유형
        </h6>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>타임라인</dt>
          <dd>
            상위 값마다 타임라인을 하나씩 그립니다. 레이아웃 옵션은 값마다 타임라인(및 지도)을 하나씩 표시하거나,
            값을 누적, 퍼센트 또는 겹쳐서 표시한 단일 그래프를 보여줍니다. 타임라인 위를 끌면 시간 범위가 변경됩니다.
          </dd>
          <dt>영역</dt>
          <dd>값들의 타임라인을 채워진 영역으로 표시하며, 누적, 퍼센트 또는 겹쳐서 표시합니다.</dd>
          <dt>시간대</dt>
          <dd>일주일의 각 시간을 지표에 따라 색칠하여 전체 검색과 각 상위 값에 대해 보여주므로, 업무 외 시간의 트래픽을 찾아낼 수 있습니다.</dd>
          <dt>히트맵</dt>
          <dd>값마다 행 하나, 시간 버킷마다 열 하나로 구성되며 지표에 따라 음영이 표시됩니다. 셀 위에 마우스를 올리면 개수가 표시됩니다.</dd>
          <dt>막대</dt>
          <dd>값마다 막대 하나를 그립니다. 두 번째 필드를 지정하면 각 막대가 누적 또는 그룹 구간으로 나뉩니다. 막대는 가로로 표시할 수 있습니다.</dd>
          <dt>콤보</dt>
          <dd>상위 값을 한 지표의 막대로 그리고, 다른 지표를 별도의 축을 가진 선으로 함께 그립니다 (예: 세션과 바이트).</dd>
          <dt>분산형</dt>
          <dd>상위 값을 두 지표에 따라 배치하고 선택적으로 세 번째 지표에 따라 크기를 정하여, 동떨어진 값을 찾아냅니다.</dd>
          <dt>도넛형</dt>
          <dd>
            필드마다 하나씩 중첩된 고리로 표시하거나, 첫 번째 필드의 값마다 하나씩 여러 개의 작은 파이로 나누어 표시합니다.
            "기타 표시"는 상위 값에 속하지 않는 나머지 전체에 대한 조각을 추가합니다. 스크롤하여 확대/축소하고 끌어서 이동합니다.
          </dd>
          <dt>태그 클라우드</dt>
          <dd>필드의 값을 개수에 따른 크기로 표시합니다. 단어를 클릭하면 검색에 추가됩니다.</dd>
          <dt>와플</dt>
          <dd>각각 세션의 1%를 나타내는 100개의 사각형을 상위 값에 따라 색칠합니다. 두 번째 필드를 지정하면 그 값마다 와플을 하나씩 그립니다.</dd>
          <dt>테이블</dt>
          <dd>
            값과 개수를 보여줍니다. 필드가 여러 개일 때 교차는 필드들의 조합을 나열하고, 고유는 각 필드의 상위 값을 나란히 나열합니다.
            헤더를 클릭하여 정렬하고, 열을 숨기거나 표시할 수 있습니다.
          </dd>
          <dt>트리맵</dt>
          <dd>개수에 따른 크기의 중첩된 상자로, 필드마다 한 단계씩 표시합니다.</dd>
          <dt>생키(Sankey)</dt>
          <dd>각 필드의 값에서 다음 필드의 값으로 이어지는 흐름을 보여줍니다.</dd>
          <dt>매트릭스</dt>
          <dd>한 필드의 값을 세로로, 두 번째 필드의 값을 가로로 배치하고, 각 셀에는 두 값이 공유하는 세션에 따라 음영을 표시합니다.</dd>
          <dt>모자이크</dt>
          <dd>첫 번째 필드의 값을 세션에서 차지하는 비율만큼의 너비를 가진 열로 표시하고, 각 열을 두 번째 필드의 값으로 나눕니다.</dd>
          <dt>연결</dt>
          <dd>출발지 값과 목적지 값의 포스(force) 그래프입니다. <a href="help#connections">연결 그래프</a>를 참조하세요.</dd>
          <dt>연결 트리</dt>
          <dd>한 호스트에서 누가 무엇에 도달했는지를 홉 단위로 보여줍니다.</dd>
          <dt>연결 원형</dt>
          <dd>호스트를 고리 위에 배치하고 통신한 각 쌍 사이에 호를 그리며, 프로토콜 또는 선택한 필드에 따라 색칠합니다.</dd>
        </dl>
        <p>
          도넛형, 테이블, 트리맵, 생키(Sankey), 매트릭스, 모자이크와 분할된 막대 및 와플 그래프는 세션만 셉니다.
          값 위에 마우스를 올리면 개수와 <a href="help#valueMenu">값 메뉴</a>가 있는 팝업이 표시되며,
          Esc 키 또는 <v-icon icon="mdi-close" />로 닫습니다.
        </p>
        <h6 id="spigraphSettings">
          <v-icon icon="mdi-cog" />&nbsp;
          그래프 설정
        </h6>
        <p>
          <v-icon icon="mdi-cog" /> 버튼은 툴바에 컨트롤이 없는 설정을 포함하여 그래프의 모든 설정을 엽니다.
          이 설정은 대시보드 위젯의 설정과 같으며, 지표의 집계 방법
          (합계, 평균, 최소, 최대, 고유 개수, 중앙값 또는 백분위수), 경고 및 심각 수준, 방향, 축 스케일,
          숫자 버킷, 순서 등이 있습니다.
          타임라인, 영역, 시간대, 히트맵, 콤보, 분산형의 경우 "정렬 기준"(개수 또는 알파벳순)과
          몇 초마다 그래프를 다시 로드하는 "새로고침 주기"도 있습니다.
          적용을 클릭하면 그래프를 다시 그립니다.
        </p>
        <h6 id="savedGraphs">
          <v-icon icon="mdi-content-save" />&nbsp;
          저장된 그래프
        </h6>
        <p>
          <v-icon icon="mdi-content-save" /> 메뉴는 현재 그래프(유형, 필드, 옵션, 검색, 뷰)를 저장하거나,
          불러온 그래프를 업데이트하거나, 저장된 그래프를 불러옵니다. 여기에는 공유받은 그래프( <v-icon icon="mdi-share-all" /> )도 포함됩니다.
          저장된 그래프는 역할 및 사용자와 공유할 수 있고 폴더로 정리할 수 있습니다.
          "현재 그래프를 대시보드에 추가"는 그래프를 <a href="help#arkime">Arkime 대시보드</a>에 위젯으로 추가합니다.
          저장된 그래프는 <a href="help#settings">설정</a>에서도 관리할 수 있습니다.
        </p>
        <h6 id="connections">
          <v-icon icon="mdi-sitemap" />&nbsp;
          연결 그래프
        </h6>
        <p>
          연결 그래프 유형(이전의 연결 페이지를 대체함)은 선택한 출발지 값과 목적지 값 사이의 그래프를 그립니다.
          이 방법으로 관계를 시각적으로 파악할 수 있습니다.
          예를 들어 출발지를 ip.src로, 목적지를 ip.dst:port로 설정하면 어떤 출발지 IP가 어떤 목적지 IP 및 포트 조합과 통신하는지 볼 수 있습니다.
          출발지이기만 한 노드, 목적지이기만 한 노드, 둘 다인 노드는 출발지, 목적지, "출발지 및 목적지" 칩에 표시된 대로 서로 다른 색으로 표시됩니다.
          연결 트리와 연결 원형 그래프 유형은 같은 연결을 다른 방식으로 그립니다.
        </p>
        <p>
          <em>
            <strong>참고:</strong>
            기본 출발지 및 목적지 필드는 일반 설정에서 지정할 수 있습니다 (연결 출발지 및 연결 목적지).
          </em>
        </p>
        <dl class="dl-horizontal has-icons">
          <dt>샘플 크기</dt>
          <dd>그래프를 만드는 데 사용할 세션 수입니다.</dd>
          <dt>최소 연결</dt>
          <dd>두 노드가 표시되기 위한 두 노드 간 최소 세션 수입니다.</dd>
          <dt>가중치</dt>
          <dd>노드와 링크의 크기를 결정하는 기준입니다: 세션, 패킷, 전체 원시 바이트, 전체 데이터 바이트 또는 없음.</dd>
          <dt><v-icon icon="mdi-circle-outline" /> 팝업 필드</dt>
          <dd>
            <v-icon icon="mdi-circle-outline" />는 노드 팝업에 표시할 필드를 선택하고,
            <v-icon icon="mdi-link" />는 링크 팝업에 표시할 필드를 선택합니다.
          </dd>
          <dt>루트 &amp; 깊이</dt>
          <dd>연결 트리 전용입니다. 트리가 시작되는 호스트(기본값은 가장 활발한 출발지)와 따라갈 홉 수입니다. 노드를 클릭하면 그 노드가 루트가 됩니다.</dd>
          <dt>최대 표시 수</dt>
          <dd>연결 원형 전용입니다. 가장 활발한 호스트 중 몇 개를 고리에 표시할지 정합니다. 호스트나 범례의 색상 위에 마우스를 올리면 해당 호만 강조됩니다.</dd>
        </dl>
        <ul>
          <li>
            노드나 링크 위에 마우스를 올리면 세션, 링크 및 선택한 필드가 있는 팝업이 표시됩니다.
            팝업에서 그래프를 다시 그릴 때까지 해당 노드나 링크를 숨길 수 있습니다.
            Esc 키 또는 <v-icon icon="mdi-close" />로 닫습니다.
          </li>
          <li>연결 전용: 노드를 끌면 그 자리에 고정되며, <v-icon icon="mdi-lock-open" />를 클릭하면 모든 노드의 고정이 해제됩니다.</li>
          <li>연결 전용: <v-icon icon="mdi-plus-network" /> 및 <v-icon icon="mdi-minus-network" />는 노드 간 거리를 늘리거나 줄입니다.</li>
          <li><v-icon icon="mdi-format-font-size-increase" /> 및 <v-icon icon="mdi-format-font-size-decrease" />는 노드 레이블의 크기를 변경합니다.</li>
          <li>스크롤하거나 <v-icon icon="mdi-magnify-plus" /> 및 <v-icon icon="mdi-magnify-minus" />를 클릭하여 확대 및 축소합니다.</li>
          <li><v-icon icon="mdi-download" />는 그래프의 PNG를 다운로드합니다.</li>
        </ul>
        <div class="mt-2">
          "기준점(Baseline)" 시간 범위를 설정하면 네트워크에 새로 나타나거나 네트워크에서 사라진
          새 연결 또는 오래된 연결을 강조하여 네트워크의 변화를 보여줍니다.
          각 노드 레이블 옆과 노드 팝업에 각 노드의 상태를 설명하는 표시가 나타납니다:
          <ul>
            <li>새 노드 ( ✨) - 실제 결과에는 있지만 기준점 결과에는 없습니다.</li>
            <li>오래된 노드 ( 🚫) - 기준점 결과에만 있습니다.</li>
            <li>양쪽 노드 - 실제 결과와 기준점 결과 모두에 있습니다.</li>
          </ul>
        </div>
        <div class="mt-2">
          기준점으로 사용할 시간 범위를 선택하면 "기준점 가시성"으로 다음을 표시할 수 있습니다:
          <ul>
            <li>전체 - 모든 노드</li>
            <li>실제 - "현재" 시간대 쿼리 결과에 있는 노드</li>
            <li>기준점 - "기준점" 시간대 쿼리 결과에 있는 노드</li>
            <li>새로운 것만 - "현재" 시간대에는 있지만 "기준점" 시간대에는 없는 노드</li>
            <li>기준점만 - "기준점" 시간대에는 있지만 "현재" 시간대에는 없는 노드</li>
          </ul>
        </div>
      </div>

      <hr>

      <!-- HUNT -->
      <h3 id="hunt">
        <v-icon icon="mdi-eye" />&nbsp;
        사냥(Hunt)
      </h3>
      <p>
        사냥(Hunt) 페이지에는 세션을 살펴보는 시점에 따라 나뉜 두 개의 탭이 있습니다.
        <strong>한 번 검색</strong>( <v-icon icon="mdi-eye" /> )은 이미 있는 세션의 패킷을 검색하고,
        <strong>계속 감시</strong>( <v-icon icon="mdi-autorenew" /> )는 새 세션이 들어올 때마다 계속 확인합니다.
        한 번 검색과 반복 사냥에는 사냥 권한(<code>packetSearch</code>)이 필요하며, 주기적 쿼리는 <code>disableCron</code>으로 숨겨집니다.
      </p>
      <table class="arkime-table mb-3">
        <thead>
          <tr>
            <th>&nbsp;</th>
            <th>대상</th>
            <th>시점</th>
            <th>비용</th>
            <th>일치 시 하는 일</th>
          </tr>
        </thead>
        <tbody>
          <tr>
            <th><v-icon icon="mdi-eye" />&nbsp;사냥 (한 번 검색)</th>
            <td>패킷 내용: 텍스트, hex 또는 정규식</td>
            <td>검색창의 시간 범위에 대해 한 번</td>
            <td>무거움, pcap을 읽으며 한 번에 사냥 하나씩</td>
            <td>huntName 및 huntId 추가, 알림, 탐지 생성 가능</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-eye-refresh" />&nbsp;반복 사냥 (계속 감시)</th>
            <td>식과 일치하는 세션의 패킷 내용</td>
            <td>몇 분마다, 새 세션에 대해</td>
            <td>무거움, 다른 사냥과 번갈아 실행</td>
            <td>사냥과 동일</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-database-refresh" />&nbsp;주기적 쿼리 (계속 감시)</th>
            <td>Arkime이 인덱싱한 세션 필드, 모든 식</td>
            <td>1분마다, 90초 지연된 새 세션에 대해</td>
            <td>가벼움</td>
            <td>태그 지정, 다른 클러스터로 내보내기, 알림, 탐지 생성 가능</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-file-code" />&nbsp;탐지 규칙, 스크립트 및 플러그인</th>
            <td>capture가 보는 그대로의 세션</td>
            <td>패킷이 도착할 때</td>
            <td>가장 가벼움</td>
            <td>탐지 생성</td>
          </tr>
          <tr>
            <th><v-icon icon="mdi-shield-alert" />&nbsp;탐지 페이지</th>
            <td colspan="4">
              검색이 아닙니다. 위의 모든 것이 생성한 항목을 분류(트리아지)하기 위한 목록입니다.
            </td>
          </tr>
        </tbody>
      </table>
      <p>
        탐지를 생성하는 주기적 쿼리와 규칙 파일의 규칙은 비슷해 보일 수 있습니다.
        필요한 필드를 캡처 시점에 알 수 있고 규칙을 파일에 둘 수 있다면 규칙을 사용하세요.
        WISE 필드나 태그처럼 나중에 추가되는 필드를 쓰거나, 규칙 파일에 접근할 수 없는 사용자가 만들어야 한다면 주기적 쿼리를 사용하세요.
      </p>
      <p>
        한 번 검색 탭에서는 세션 패킷 안에서 텍스트를 검색하여 인덱싱이 놓친 것을 찾을 수 있습니다.
        사냥을 시작하려면 탭 오른쪽에 있는 "패킷 검색 작업 생성" 버튼을 클릭하세요.
        양식은 검색할 세션, 즉 식과 시간 범위로 시작합니다.
        이 둘은 세션 페이지의 검색으로 채워져 시작되므로, 먼저 세션 페이지에서 세션 범위를 좁혀 두는 방법도 쓸 수 있습니다.
        그 아래에는 사냥이 검색할 세션 수가 표시되며, 식이나 시간 범위를 바꾸면 갱신됩니다.
        나머지 양식은 아래에 설명되어 있습니다:
      </p>
      <dl class="dl-horizontal dl-horizontal-wide">
        <dt>이름</dt>
        <dd>사냥의 이름 (여러 사냥이 같은 이름을 가질 수 있음)</dd>
        <dt>세션당 검사할 최대 패킷 수</dt>
        <dd>사냥이 각 세션에서 검색할 최대 패킷 수</dd>
        <dt>알림기</dt>
        <dd>오류가 발생했을 때, 일치 항목이 있을 때(10분마다), 또는 사냥이 완료되었을 때 알림을 보낼 선택적 알림기.</dd>
        <dt>설명</dt>
        <dd>사냥에 대한 설명 (공유할 때 유용함)</dd>
        <dt>검색 텍스트</dt>
        <dd>검색할 텍스트로, ascii, 대소문자를 구분하는 ascii, hex, 안전한 정규식 또는 안전한 hex 정규식(RE2 구문)으로 지정</dd>
        <dt>출발지/목적지 패킷 검색</dt>
        <dd>출발지 패킷, 목적지 패킷 또는 둘 다를 검색할지 여부. 하나 이상 선택해야 합니다.</dd>
        <dt>원시/재조합된 패킷 검색</dt>
        <dd>원시 패킷을 검색할지 재조합된 패킷을 검색할지 여부</dd>
        <dt>역할과 공유</dt>
        <dd>결과를 볼 수 있는 역할.</dd>
        <dt>사용자</dt>
        <dd>결과를 볼 수 있도록 사냥에 추가할 사용자의 쉼표로 구분된 목록.</dd>
        <dt>반복</dt>
        <dd>
          한 번만 검색하는 대신 새 세션을 계속 검색하려면, 계속 감시 탭에서 반복 사냥을 만드세요.
        </dd>
        <dt>탐지 생성</dt>
        <dd>
          일치하는 각 세션에 대해 지정한 이름, 심각도 및 기타 설정으로 탐지를 생성합니다.
          데이터베이스가 업그레이드되었을 때 표시되며, 켜거나 변경하려면 <code>detectionsCreateRoles</code> 중 하나(기본값 arkimeAdmin)가 필요합니다.
        </dd>
      </dl>
      <p>
        사냥이 생성되면 <strong>사냥 작업 대기열</strong>에 추가됩니다. 사냥은 한 번에 하나씩 실행되며,
        다른 사냥이 실행될 수 있도록 일시중지할 수 있습니다. 사냥이 완료되면
        <strong>사냥 작업 기록</strong>에 추가됩니다. 여기에서 사냥과 일치한 세션을 열거나,
        선택한 시간 범위에 대해 다시 실행하거나( <v-icon icon="mdi-refresh" /> ), 원래 시간 범위에 대해 반복하거나( <v-icon icon="mdi-repeat" /> ),
        설명과 공유 대상을 변경하거나, 기록에서 삭제할 수 있습니다.
        사냥을 취소할 수도 있습니다. 취소하면 패킷 검색이 중지되고 사냥이 사냥 기록으로 이동합니다.
      </p>
      <p>
        사냥은 일치하는 세션에 <code>huntName</code> 및 <code>huntId</code> 필드를 추가합니다.
        이 필드는 언제든지 세션 검색창에서 검색할 수 있습니다. 기록에서 사냥을 삭제해도
        세션에서 이 필드가 제거되지는 않습니다. 일치 항목이 있고 제거 권한이 있다면
        <v-icon icon="mdi-close" /> 버튼을 클릭하여 이 필드를 제거할 수 있습니다.
      </p>
      <p>
        <strong>정보:</strong> 일반 사용자는 자신의 사냥만 보기/일시중지/삭제할 수 있지만(공유받은 사냥의 결과는 볼 수 있음), 관리자는 모든 사냥을 보기/일시중지/삭제할 수 있습니다.<br>
        <strong>경고:</strong> 많은 세션을 검색하면 패킷 검색에 시간이 오래 걸리고 뷰어가 느려질 수 있습니다.
        100,000개가 넘는 세션을 검색하려고 하면 사용자에게 경고가 표시됩니다. 일반 사용자는 1,000,000개가 넘는
        세션을 검색할 수 없고, 관리자는 10,000,000개가 넘는 세션을 검색할 수 없습니다 (이 값은 설정에서 변경할 수 있습니다).
      </p>
      <h6 id="periodicQueries">
        <v-icon icon="mdi-autorenew" />&nbsp;
        계속 감시
      </h6>
      <p>
        계속 감시 탭에는 감시 항목이 나열됩니다. 세션 필드를 확인하는 주기적 쿼리( <v-icon icon="mdi-database-refresh" /> )와
        패킷 내용까지 검색하는 반복 사냥( <v-icon icon="mdi-eye-refresh" /> )입니다.
        "새 감시"를 누르면 어느 것을 만들지 묻습니다. 감시 항목을 펼치면 변경할 수 있습니다.
        <br>
        반복 사냥은 지정된 시작 시간부터 몇 분마다 식과 일치하는 새 세션을 계속 검색합니다.
        현재보다 몇 분 뒤처져 실행됩니다. 찾는 사이에는 대기하며( <v-icon icon="mdi-timer-sand" /> ),
        일시중지되거나 중지될 때까지 계속됩니다. 중지된 반복 사냥은 한 번 검색 탭의 사냥 기록으로 이동합니다.
        <br>
        주기적 쿼리는 일치하는 세션에 태그를 지정하거나, 태그를 지정하고 다른 클러스터로 전송할 수 있으며,
        일치하는 각 세션에 대해 탐지를 생성하고(<code>detectionsCreateRoles</code> 중 하나 필요, 기본값 arkimeAdmin),
        알림기로 알림을 보낼 수 있습니다. 쿼리는 세션에 대한 모든 업데이트가 완료되도록
        90초 지연된 세션을 대상으로 실행됩니다.
      </p>

      <template v-if="!$constants.DISABLE_DETECTIONS_UI">
        <hr>

        <!-- DETECTIONS -->
        <h3 id="detections">
          <v-icon icon="mdi-shield-alert-outline" />&nbsp;
          탐지
        </h3>
        <p>
          탐지 페이지에는 규칙 파일, 스크립트, 플러그인, 사냥, 주기적 쿼리가 발생시킨 탐지 레코드가 나열됩니다.
          레코드는 한 규칙의 탐지 하나이며, 레코드가 아직 열려 있는 동안 반복되면 새 레코드를 만드는 대신 그 횟수가 늘어납니다.
          이 페이지는 검색창에서 선택한 시간 범위를 검색합니다.
          탐지를 켜는 방법, 샘플 규칙 사용법, 직접 규칙을 작성하는 방법은 <a href="https://arkime.com/detections">arkime.com/detections</a>을(를) 참조하세요.
        </p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>검색</dt>
          <dd>
            레코드에 대한 표현식입니다. 예: <code>severity &gt;= medium &amp;&amp; ip == 10.0.0.0/8</code>.
            입력하는 동안 필드가 자동 완성되며, <v-icon icon="mdi-arrow-expand" />는 더 큰 편집기를 엽니다.
            처음에는 <code>status != archived</code>로 시작하므로 보관된 레코드는 숨겨집니다. 모든 레코드를 보려면 지우십시오.
          </dd>
          <dt>심각도</dt>
          <dd>
            높음, 중간, 낮음, 정보 개수입니다. 하나를 클릭하면 검색에 추가됩니다. 예: <code>severity == high</code>.
          </dd>
          <dt>레코드 / 규칙별</dt>
          <dd>
            레코드는 각 레코드를 나열합니다. 규칙별은 규칙별로 묶어 레코드 수와 전체 횟수를 보여 줍니다.
            규칙을 클릭하면 해당 레코드를 볼 수 있고, 열 머리글을 클릭하면 그 열로 정렬합니다.
          </dd>
          <dt>세부 정보</dt>
          <dd>
            레코드를 펼치면 규칙, 규칙 정의, 규칙 세트, 범주, 참조, 취약점, MITRE ATT&amp;CK 기법,
            범위, 식별자, Community ID, 증거, 분류 기록을 볼 수 있습니다.
            "세션 보기"는 탐지가 발생한 세션으로 세션 페이지를 열며, 옆의 숫자는 그 세션 수입니다.
          </dd>
          <dt>분류</dt>
          <dd>
            레코드를 선택하여 에스컬레이션, 튜닝 필요, 보관 또는 신규로 표시할 수 있으며, 설명은 선택 사항입니다.
            분류는 모두가 공유하며 <code>detectionsTriageRoles</code> 중 하나(기본값 arkimeAdmin)가 필요합니다.
          </dd>
        </dl>
        <p>
          사냥과 주기적 쿼리도 규칙 <code>hunt.&lt;id&gt;</code> 또는 <code>query.&lt;id&gt;</code>로 탐지를 생성할 수 있습니다.
          탐지의 날짜는 세션이 발생한 시점이며, 사냥이나 쿼리를 삭제해도 탐지는 유지됩니다.
        </p>
        <p>
          탐지가 있는 세션에는 <code>detection.id</code>, <code>detection.rule</code>,
          <code>detection.severity</code> 필드가 있으며, Arkime 페이지의 탐지 대시보드가 이를 차트로 보여 줍니다.
        </p>
        <p>
          탐지 메뉴의 점은 사용자가 이 페이지를 마지막으로 연 이후 새 탐지가 있다는 뜻이며, 가장 높은 심각도의 색으로 표시됩니다.
          점을 표시할 가장 낮은 심각도는 설정의 탐지 점에서 정하며, 기본값은 중간입니다.
        </p>
      </template>

      <hr>

      <!-- FEATHERPRINT -->
      <h3 id="featherprint">
        <v-icon icon="mdi-fingerprint" />&nbsp;
        Featherprint
      </h3>
      <p>
        Featherprint는 수동적(passive) 장치 핑거프린팅입니다. Arkime이 이미 캡처하는 ARP, DHCP, DNS/mDNS, NBNS, SSDP
        메타데이터로부터 각 IP에 대한 레코드를 만듭니다. 레코드에는 장치의 MAC 주소(및 이전 MAC), 호스트 이름, 광고된 서비스,
        DHCP 및 SSDP 속성, 최초 및 마지막 발견 시간, 분류(printer, chromecast, windows_pc 등)가 포함됩니다.
        뷰어는 관리자가 구성한 서브넷에 대해 레코드를 최신 상태로 유지하고, 변경 이력을 기록하며,
        새 장치나 변경된 장치에 대해 <a href="help#detections">탐지</a>를 발생시킵니다.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-format-list-bulleted" /> 추적 중인 IP</dt>
        <dd>
          감시 중인 서브넷의 장치를 IP, MAC, 이름, 분류, 마지막 발견 시간과 함께 보여줍니다.
          IP, MAC, 이름, 분류 또는 DHCP 제조사로 필터링하고, 헤더를 클릭하여 정렬하고,
          행을 펼쳐 장치의 세부 정보와 변경 이력을 볼 수 있습니다.
          IP, MAC 또는 이름을 클릭하면 <a href="help#valueMenu">값 메뉴</a>가 열립니다.
          구성된 서브넷이 없으면 이 목록은 비어 있습니다.
          장치가 10,000개를 넘으면 가장 최근에 발견된 10,000개만 나열되며, 페이지에 그 사실이 표시됩니다.
        </dd>
        <dt><v-icon icon="mdi-magnify" /> 조회</dt>
        <dd>
          선택한 시간 범위(15분에서 30일)의 세션으로부터 임의의 IP를 필요할 때 핑거프린팅합니다.
          IP는 재할당되므로 최신 세션부터 읽고, IP가 마지막으로 다른 장치의 MAC에 있었던 지점에서 멈춥니다. 그 장치는 이전 장치로 표시됩니다.
          ARP 스푸핑처럼 현재 MAC과 함께 IP에 응답한 MAC은 충돌하는 장치로 표시되며 읽기를 멈추지 않습니다. 브리지나 프록시 ARP는 한 장치를 두 MAC으로 보여줄 수 있으므로 ARP와 DHCP MAC은 같은 종류끼리만 비교합니다.
          조회 결과는 저장되지 않으며 경보를 발생시키지 않습니다.
          모든 IP의 <a href="help#valueMenu">값 메뉴</a>에는 이 기능을 여는 "Featherprint Lookup" 항목이 있습니다.
        </dd>
        <dt><v-icon icon="mdi-shield-alert-outline" /> 탐지</dt>
        <dd>
          Featherprint의 열린 탐지로 탐지 페이지를 엽니다.
          새 IP나 MAC, 변경된 MAC, 이름 또는 서비스와 같이 새로 나타나거나 변경된 장치는 변경을 보여주는 최신 세션에 탐지를 발생시키며,
          변경 종류마다 <code>featherprint.changeMac</code> 같은 규칙이 있습니다.
          다른 탐지처럼 그곳에서 분류하세요. 출처 "Featherprint" 칩으로 모두 찾을 수 있습니다.
        </dd>
      </dl>
      <p>
        "새로 고침 간격"은 타이머에 따라 페이지를 다시 로드하며, <v-icon icon="mdi-progress-clock" /> 위에 마우스를 올리면
        백그라운드 스캔이 어디까지 진행되었는지 보여줍니다. 추적 중인 IP는 데이터베이스를 버전 89로, 그 탐지는 버전 92로 업그레이드해야 하지만, 조회는 둘 다 없이도 동작합니다.
        구성 방법은 <a href="help#featherprintadmin">Featherprint 관리</a>를 참조하세요.
      </p>

      <hr>

      <!-- FILES -->
      <h3 id="files">
        <v-icon icon="mdi-file-multiple-outline" />&nbsp;
        파일
      </h3>
      <p>
        파일 페이지는 기록된 PCAP 파일을 테이블로 보여줍니다.
        기본적으로 파일 번호, 노드, 이름, 파일 잠금 여부, 첫 날짜, 파일 크기를 표시합니다.
        열 메뉴를 사용하여 마지막 날짜, 패킷, 세션, 인코딩, 압축 등의 열을 더 추가할 수 있습니다.
        파일은 이름으로 검색할 수 있습니다.
      </p>

      <hr>

      <!-- STATS -->
      <h3 id="stats">
        <v-icon icon="mdi-chart-line" />&nbsp;
        통계
      </h3>
      <p>
        캡처 노드와 데이터베이스에 대한 통계를 담은 여러 탭이 있으며, 아래에 차례로 설명되어 있습니다.
        데이터베이스 탭은 클러스터가 사용하는 데이터베이스에 따라 달라집니다.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-chart-areaspline" />&nbsp;
          캡처 그래프
        </h6>
        <p>
          캡처 그래프 탭은 캡처 노드가 하고 있는 일을 나타내는 실시간 그래프를 표시합니다.
          값이 클수록 점점 더 어두운 색으로 겹쳐 그려집니다.
          그래프 위에 마우스를 올리면 특정 시점에 각 캡처 노드가 무엇을 캡처하고 있는지 볼 수 있습니다.
        </p>
        <p>
          <strong>팁:</strong>
          이 그래프는 너비가 1440픽셀입니다 (10초 간격으로 4시간 분량의 데이터).
          가장 보기 좋게 하려면 브라우저 창을 1500픽셀 이상으로 넓히세요. 그렇지 않으면 가로 스크롤 막대가 표시됩니다 (윽).
        </p>
        <p>
          "캡처 재시작"은 캡처 노드가 시작될 때마다 그래프에 점선을 그리며, 점선 위에 마우스를 올리면 시간을 볼 수 있습니다.
          캡처 통계 탭에도 있으며, 테이블의 행을 열었을 때 표시되는 그래프에 적용됩니다.
        </p>
        <h6>
          <v-icon icon="mdi-speedometer" />&nbsp;
          캡처 통계
        </h6>
        <p>
          캡처 통계 탭은 각 캡처 노드의 정보를
          노드 카드로 이루어진 대시보드( <v-icon icon="mdi-view-dashboard-outline" /> ) 또는 테이블( <v-icon icon="mdi-table" /> )로 표시합니다.
          테이블에서는 열 구성 드롭다운을 사용하여 표시할 열을 변경하세요.
        </p>
        <dl class="dl-horizontal">
          <dt>노드</dt>
          <dd>캡처 노드의 이름</dd>
          <dt>시간</dt>
          <dd>캡처 노드가 보고한 시간</dd>
          <dt>세션</dt>
          <dd>현재 메모리에서 모니터링 중인 세션 수</dd>
          <dt>여유 공간</dt>
          <dd>구성된 모든 디스크의 여유 공간</dd>
          <dt>CPU</dt>
          <dd>Arkime이 사용 중인 CPU 비율</dd>
          <dt>메모리</dt>
          <dd>Arkime이 사용 중인 메모리 양</dd>
          <dt>패킷 Q</dt>
          <dd>처리를 기다리는 패킷 수</dd>
          <dt>디스크 Q</dt>
          <dd>디스크에 기록되기를 기다리는 데이터 블록 수</dd>
          <dt>ES Q</dt>
          <dd>전송을 기다리는 데이터베이스 요청 수</dd>
          <dt>패킷/초</dt>
          <dd>수신한 패킷 중 손상되지 않아 packetQ에 추가를 시도한 패킷의 초당 개수</dd>
          <dt>바이트/초</dt>
          <dd>수신한 패킷 중 손상되지 않아 packetQ에 추가를 시도한 모든 패킷의 초당 크기</dd>
          <dt>세션/초</dt>
          <dd>초당 데이터베이스로 전송된 세션 수</dd>
          <dt>패킷 드롭/초</dt>
          <dd>OS 또는 네트워크 카드가 보고한 초당 드롭된 패킷 수 (Arkime은 이 패킷을 전혀 보지 못함)</dd>
          <dt>비트/초</dt>
          <dd>바이트/초와 같지만 초당 비트 단위</dd>
          <dt>기록 바이트/초</dt>
          <dd>Arkime이 디스크에 기록할 모든 패킷의 초당 크기</dd>
          <dt>미기록 바이트/초</dt>
          <dd>Arkime이 처리는 했지만 디스크에 기록하지 않을 모든 패킷의 초당 크기</dd>
          <dt>활성 TCP/UDP/ICMP/SCTP/ESP 세션</dt>
          <dd>Arkime이 현재 모니터링 중인 프로토콜별 세션 수</dd>
          <dt>사용 공간</dt>
          <dd>구성된 모든 디스크에서 사용 중인 공간</dd>
          <dt>ES 상태 응답 MS</dt>
          <dd>데이터베이스 상태 확인에 걸린 시간</dd>
          <dt>닫기 대기 Q</dt>
          <dd>FIN을 수신했으며 실제로 닫혔는지 Arkime이 확인을 기다리고 있는 TCP 세션 수</dd>
          <dt>저장 대기 Q</dt>
          <dd>기록할 준비가 되었지만 비동기 요청(wise, 플러그인)이 끝나기를 기다리는 세션 수</dd>
          <dt>활성 조각</dt>
          <dd>나머지 IP 조각이 도착하기를 기다리는 패킷 수</dd>
          <dt>조각 드롭/초</dt>
          <dd>조각 과부하 또는 타임아웃으로 인해 드롭된 패킷 수</dd>
          <dt>전체 드롭/초</dt>
          <dd>입력 드롭 지표와 과부하 지표의 합계</dd>
          <dt>ES 세션 바이트/초</dt>
          <dd>초당 데이터베이스로 전송된 세션 문서의 크기</dd>
          <dt>과부하 드롭/초</dt>
          <dd>패킷을 처리할 여유가 있는 패킷 큐가 없어 드롭된 패킷 수</dd>
          <dt>중복 드롭/초</dt>
          <dd>초당 드롭된 중복 패킷 수</dd>
          <dt>ES 드롭/초</dt>
          <dd>큐 오버플로로 인해 초당 드롭된 데이터베이스 요청 수</dd>
          <dt>ES 세션 크기/초</dt>
          <dd>데이터베이스로 전송된 세션 문서의 평균 크기</dd>
          <dt>보존 기간</dt>
          <dd>노드의 가장 오래된 PCAP이 얼마나 과거까지 거슬러 올라가는지</dd>
          <dt>시작 시간 / 가동 시간</dt>
          <dd>캡처 프로세스가 시작된 시간과 실행된 기간</dd>
          <dt>Arkime 버전</dt>
          <dd>캡처 노드가 실행 중인 Arkime 버전</dd>
        </dl>
        <p>
          <em>
            <strong>팁:</strong>
            <v-icon icon="mdi-plus" /> 버튼을 클릭하면 테이블 정보에 대한 그래프가 표시됩니다.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-server" />&nbsp;
          ES 노드
        </h6>
        <p>
          ES 노드 탭은 각 OpenSearch/Elasticsearch 노드의 정보를 대시보드 또는 테이블로 표시합니다.
          테이블에서는 열 구성 드롭다운을 사용하여 표시할 열을 변경하세요.
          <code>dbAdmin</code>은 행 메뉴를 사용하여 노드 또는 노드의 IP를 샤드 할당에서 제외하거나 포함할 수 있습니다.
        </p>
        <dl class="dl-horizontal">
          <dt>이름</dt>
          <dd>ES 노드의 이름</dd>
          <dt>문서</dt>
          <dd>이 노드가 수집한 전체 문서 수</dd>
          <dt>사용한 디스크</dt>
          <dd>OpenSearch/Elasticsearch 저장소가 사용한 디스크</dd>
          <dt>여유 디스크</dt>
          <dd>OpenSearch/Elasticsearch 저장소의 여유 디스크</dd>
          <dt>힙(Heap) 크기</dt>
          <dd>사용 중인 JVM 힙 (바이트)</dd>
          <dt>OS 부하</dt>
          <dd>현재 계산된 시스템의 평균 부하</dd>
          <dt>CPU</dt>
          <dd>CPU 사용률 (퍼센트)</dd>
          <dt>읽기/초</dt>
          <dd>OpenSearch/Elasticsearch가 사용하는 모든 장치에서 초당 읽은 바이트 수</dd>
          <dt>쓰기/초</dt>
          <dd>OpenSearch/Elasticsearch가 사용하는 모든 장치에 초당 쓴 바이트 수</dd>
          <dt>검색/초</dt>
          <dd>현재 초당 쿼리 단계 작업 수</dd>
          <dt>스크롤/초</dt>
          <dd>초당 스크롤 작업 수</dd>
          <dt>IP</dt>
          <dd>노드의 IP</dd>
          <dt>IP 제외됨</dt>
          <dd>노드가 현재 IP로 제외되어 있는지 여부</dd>
          <dt>노드 제외됨</dt>
          <dd>노드가 현재 노드 이름으로 제외되어 있는지 여부</dd>
          <dt>Non 힙 크기</dt>
          <dd>힙이 아닌 곳에서 사용 중인 메모리</dd>
          <dt>검색 시간</dt>
          <dd>검색에 소요된 시간</dd>
          <dt>쓰기 작업</dt>
          <dd>완료된 쓰기 작업과 거부된 쓰기 작업, 그리고 쓰기 큐 제한</dd>
          <dt>Hot/Warm &amp; 존(Zone)</dt>
          <dd>노드의 hot/warm 및 존(zone) 속성</dd>
          <dt>샤드 &amp; 세그먼트</dt>
          <dd>노드에 있는 샤드 및 세그먼트 수</dd>
          <dt>가동 시간 &amp; 버전</dt>
          <dd>노드가 실행된 기간과 노드의 버전</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-database" />&nbsp;
          ES 인덱스
        </h6>
        <p>
          ES 인덱스 탭은 각 OpenSearch/Elasticsearch 인덱스의 정보가 담긴 테이블을 표시합니다.
          열 구성 드롭다운을 사용하여 표시할 필드를 변경하세요.
          <code>dbAdmin</code>은 행 메뉴를 사용하여 인덱스를 삭제(데이터 제거 권한 필요), 최적화, 닫기 또는 열기, 축소할 수 있습니다.
        </p>
        <dl class="dl-horizontal">
          <dt>이름</dt>
          <dd>인덱스의 이름</dd>
          <dt>문서</dt>
          <dd>인덱스에 있는 문서 수</dd>
          <dt>디스크 크기</dt>
          <dd>이 인덱스에 대한 OpenSearch/Elasticsearch 저장소의 크기</dd>
          <dt>샤드</dt>
          <dd>이 인덱스에 대해 생성된 샤드 수</dd>
          <dt>세그먼트</dt>
          <dd>이 인덱스의 세그먼트 수</dd>
          <dt>레플리카</dt>
          <dd>이 인덱스에서 기본 샤드의 레플리카 수</dd>
          <dt>메모리</dt>
          <dd>이 인덱스에 사용되는 메모리 양</dd>
          <dt>헬스</dt>
          <dd>인덱스의 상태 (green, yellow 또는 red)</dd>
          <dt>상태</dt>
          <dd>인덱스가 열려 있는지 닫혀 있는지 여부</dd>
          <dt>생성 날짜</dt>
          <dd>인덱스가 생성된 시점</dd>
          <dt>현재 쿼리 단계 작업</dt>
          <dd>인덱스의 기본 샤드에서 현재 실행 중인 검색</dd>
          <dt>UUID</dt>
          <dd>인덱스의 내부 UUID</dd>
          <dt>Hot/Warm</dt>
          <dd>인덱스가 hot 노드에 있는지 warm 노드에 있는지 여부</dd>
          <dt>노드당 샤드</dt>
          <dd>한 노드에 허용되는 인덱스 샤드의 최대 개수</dd>
          <dt>ES 버전</dt>
          <dd>인덱스를 생성한 버전</dd>
          <dt>문서당 디스크</dt>
          <dd>문서당 사용된 평균 디스크</dd>
          <dt>코덱</dt>
          <dd>인덱스의 압축 코덱</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-format-list-checks" />&nbsp;
          ES 작업
        </h6>
        <p>
          ES 작업 탭은 각 OpenSearch/Elasticsearch 작업의 정보가 담긴 테이블을 표시합니다.
          열 구성 드롭다운을 사용하여 표시할 필드를 변경하세요.
        </p>
        <p>
          세션이 OpenSearch/Elasticsearch에 저장되는 경우 이 탭은 이 뷰어가 시작된 후 완료한 최근 세션 검색 100개나 가장 느린 세션 검색 25개도 보여줄 수 있습니다.
          경과 시간은 뷰어가 기다린 시간이고, ES 시간은 OpenSearch/Elasticsearch가 보고한 검색 소요 시간입니다.
          큰 검색의 다음 페이지를 가져오는 요청은 가장 느린 축에 들거나 실패한 경우에만 표시됩니다.
          검색의 텍스트와 오류는 <code>dbAdmin</code>만 볼 수 있습니다.
          뷰어가 백그라운드에서 실행하는 검색은 사용자가 괄호로 묶인 이름으로 표시됩니다. 예: <code>(hunt:userid)</code>, 주기적 쿼리의 <code>(cron:userid)</code>, <code>(featherprint)</code>.
        </p>
        <dl class="dl-horizontal">
          <dt>작업</dt>
          <dd>작업이 수행 중인 동작</dd>
          <dt>설명</dt>
          <dd>수행 중인 동작에 대한 자세한 내용</dd>
          <dt>시작 시간</dt>
          <dd>작업이 시작된 시간 (작업은 완료되면 이 목록에서 제거됨)</dd>
          <dt>가동 시간</dt>
          <dd>작업에 소요된 시간</dd>
          <dt>하위 작업</dt>
          <dd>이 작업과 연결된 하위 작업 수</dd>
          <dt>사용자</dt>
          <dd>작업을 시작한 Arkime 사용자</dd>
          <dt>취소 가능</dt>
          <dd>작업을 중지할 수 있는지 여부</dd>
          <dt>ID</dt>
          <dd>작업 ID</dd>
          <dt>유형</dt>
          <dd>작업의 유형</dd>
        </dl>
        <p>
          <em>
            <strong>팁:</strong>
            <code>dbAdmin</code>은
            <v-icon icon="mdi-delete" /> 버튼을 클릭하여 작업을 취소하거나, "모든 작업 취소"로 취소 가능한 모든 작업을 취소할 수 있습니다.
            의도한 것보다 오래 걸리는 쿼리를 실행했을 때 유용합니다.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-sitemap" />&nbsp;
          ES 샤드
        </h6>
        <p>
          ES 샤드 탭은 ES 인덱스와 노드로 이루어진 매트릭스를 표시합니다.
          각 셀은 해당 인덱스가 해당 노드에 가진 샤드 수를 나타냅니다.
          <span class="arkime-badge arkime-badge--grey">회색</span>은 대체 샤드를 의미하고,
          <span
            class="arkime-badge"
            :style="{backgroundColor: 'rgb(var(--v-theme-primary))', color: 'rgb(var(--v-theme-button-fg))'}">다른 색</span>은 기본 샤드를 의미합니다.
          셀 위에 마우스를 올리면 자세한 정보를 볼 수 있습니다.
          <code>dbAdmin</code>은 샤드가 할당되지 않은 이유를 확인하거나 할당되지 않은 샤드를 삭제할 수 있습니다.
        </p>
        <h6>
          <v-icon icon="mdi-lifebuoy" />&nbsp;
          ES 복구
        </h6>
        <p>
          ES 복구 탭은 각 OpenSearch/Elasticsearch 인덱스 복구의 정보가 담긴 테이블을
          표시합니다.  기본적으로 아직 복구를 기다리는 인덱스의 정보만 표시합니다.
          OpenSearch/Elasticsearch <code>/_cat/recovery</code> API를 간단히 보여주는 화면입니다.
        </p>
        <dl class="dl-horizontal">
          <dt>인덱스</dt>
          <dd>인덱스 이름</dd>
          <dt>샤드</dt>
          <dd>샤드 번호</dd>
          <dt>시간</dt>
          <dd>복구 시간</dd>
          <dt>유형</dt>
          <dd>복구 유형</dd>
          <dt>단계</dt>
          <dd>복구 단계</dd>
          <dt>출발지 호스트</dt>
          <dd>원본 호스트</dd>
          <dt>출발지 노드</dt>
          <dd>원본 노드 이름</dd>
          <dt>목적지 호스트</dt>
          <dd>대상 호스트</dd>
          <dt>목적지 노드</dt>
          <dd>대상 노드 이름</dd>
          <dt>파일</dt>
          <dd>복구할 파일 수</dd>
          <dt>복구된 파일</dt>
          <dd>복구된 파일</dd>
          <dt>파일 %</dt>
          <dd>복구된 파일의 비율</dd>
          <dt>전체 파일</dt>
          <dd>전체 파일 수</dd>
          <dt>바이트</dt>
          <dd>복구할 바이트 수</dd>
          <dt>복구된 바이트</dt>
          <dd>복구된 바이트</dd>
          <dt>바이트 %</dt>
          <dd>복구된 바이트의 비율</dd>
          <dt>전체 바이트</dt>
          <dd>전체 바이트 수</dd>
          <dt>트랜스로그</dt>
          <dd>복구할 트랜스로그 작업 수</dd>
          <dt>복구된 트랜스로그</dt>
          <dd>복구된 트랜스로그 작업</dd>
          <dt>트랜스로그 %</dt>
          <dd>복구된 트랜스로그 작업의 비율</dd>
        </dl>
        <h6>
          <v-icon icon="mdi-database" />&nbsp;
          Arkstore, ClickHouse, PostgreSQL &amp; SQLite
        </h6>
        <p>
          세션이 arkstore에 저장되는 경우 AS 통계 탭은 디스크에서 차지하는 크기, 뷰어의 메모리와 검색,
          각 캐시의 사용량과 적중률을 보여줍니다. 메모리, 검색, 캐시는 뷰어마다 따로 있습니다.
          AS 인덱스 탭은 각 인덱스의 세션 수, 크기, 시간 범위를 보여주고, AS 쿼리 탭은 실행 중이거나 대기 중인 검색을 보여줍니다.
          <code>dbAdmin</code>은 검색을 종료하고 인덱스를 삭제(데이터 제거 권한 필요)할 수 있습니다.
        </p>
        <p>
          세션이 ClickHouse에 저장되는 경우 CH 쿼리 및 CH 파티션 탭은 실행 중인 쿼리와
          각 파티션의 크기, 행 수, 메모리를 보여줍니다. 클러스터 또는 사용자 데이터베이스가 PostgreSQL인 경우 PG 쿼리 및 PG 테이블
          탭은 해당 쿼리와 테이블에 대해 같은 정보를 보여줍니다.
          <code>dbAdmin</code>은 쿼리를 종료하고, 파티션을 최적화하거나 삭제(데이터 제거 권한 필요)하고, 테이블을 vacuum할 수 있습니다.
        </p>
        <p>
          AS 쿼리 및 CH 쿼리 탭은 실행 중인 쿼리 또는 이 뷰어가 시작된 후 완료한 최근 쿼리 100개나 가장 느린 쿼리 25개를 보여줄 수 있습니다.
          쿼리의 텍스트와 오류는 <code>dbAdmin</code>만 볼 수 있습니다.
          뷰어가 백그라운드에서 실행하는 검색은 사용자가 괄호로 묶인 이름으로 표시됩니다. 예: <code>(hunt:userid)</code>, 주기적 쿼리의 <code>(cron:userid)</code>, <code>(featherprint)</code>.
        </p>
        <p>
          클러스터 또는 사용자 데이터베이스가 SQLite인 경우 SQLite 탭은 각 파일의 크기, 디스크의 남은 공간,
          각 테이블의 행 수와 크기를 보여줍니다. 테이블은 최대 1분에 한 번 집계되며, 큰 데이터베이스는 더 드물게 집계됩니다.
        </p>
      </div>

      <hr>

      <!-- HISTORY -->
      <h3 id="history">
        <v-icon icon="mdi-history" />&nbsp;
        기록
      </h3>
      <p>
        기록 페이지에서는 Arkime에서 수행된 작업과 쿼리를 볼 수 있습니다.
        사용자에게는 자신의 기록으로, 관리자에게는 감사(audit) 용도로
        사용할 수 있습니다. 관리자가 아닌 사용자는 자신의 작업만 볼 수 있습니다. 관리자는
        모든 사용자의 작업을 볼 수 있습니다.
      </p>
      <dl class="dl-horizontal has-icons">
        <dt><v-icon icon="mdi-magnify" /> 검색</dt>
        <dd>
          <code>==</code>, <code>!=</code>, <code>&lt;</code>, <code>&gt;</code>가 없는 일반 텍스트는
          표현식, 사용자, API 또는 뷰에 해당 텍스트가 포함된 기록 항목을 찾습니다.
          그 외에는 기록 필드에 대한 표현식입니다. 예:
          <code>api == /api/sessions &amp;&amp; query.time &gt; 1000</code> 또는 <code>records.filtered == 0</code>.
          필드는 <code>user</code>, <code>api</code>, <code>method</code>, <code>page</code>,
          <code>expression</code>, <code>view</code>, <code>view.expression</code>, <code>query</code>,
          <code>range</code> (초), <code>query.time</code> (밀리초), <code>records.returned</code>,
          <code>records.filtered</code>, <code>records.total</code>이며, 관리자는 <code>forced.expression</code>도 검색할 수 있습니다.
          <code>&amp;&amp;</code>, <code>||</code>, <code>!</code> 및 괄호로 조합하고,
          <code>*</code> 및 <code>?</code> 와일드카드, <code>[GET,POST]</code> 같은 목록, <code>/regex/</code>, <code>EXISTS!</code>로 일치시킵니다.
          표현식, 뷰, 쿼리 필드에서 <code>*text*</code>는 대소문자를 구분하지 않습니다.
          입력하는 동안 필드와 값이 자동 완성되며, <v-icon icon="mdi-arrow-expand" />은 더 큰 편집기를 엽니다.
        </dd>
        <dt><v-icon icon="mdi-clock-outline" /> 시간 범위</dt>
        <dd>검색창 아래의 시간 컨트롤을 사용하여 시간 범위로 기록을 필터링합니다.</dd>
        <dt><v-icon icon="mdi-account-circle" /> 모든 기록 / 내 기록</dt>
        <dd>관리자는 모든 사용자의 기록 보기와 자신의 기록만 보기 사이를 전환할 수 있습니다. <code>user ==</code> 또는 <code>user !=</code>가 있는 검색은 사용자를 직접 선택하므로 그동안 버튼이 비활성화됩니다.</dd>
        <dt><v-icon icon="mdi-sort" /> 정렬</dt>
        <dd>열 헤더를 클릭하여 기록을 정렬합니다.</dd>
        <dt><v-icon icon="mdi-plus" /> 펼치기</dt>
        <dd>기록 항목에 대한 자세한 정보를 표시합니다.</dd>
        <dt><v-icon icon="mdi-folder-open" /> 열기</dt>
        <dd>
          기록 항목으로 "이동"하여 해당 작업/쿼리가 실행된 페이지를 엽니다.
          애플리케이션 내 페이지의 주요 GET 요청에 대해서만 사용할 수 있습니다.
        </dd>
        <dt><v-icon icon="mdi-trash-can-outline" /> 삭제</dt>
        <dd>데이터 제거 권한이 있는 관리자는 기록 항목을 삭제할 수 있습니다.</dd>
      </dl>

      <hr>

      <!-- UPLOAD -->
      <h3 id="upload">
        <v-icon icon="mdi-tray-arrow-up" />&nbsp;
        업로드
      </h3>
      <p>
        업로드 페이지는 Arkime이 처리할 PCAP 파일을 업로드하며, 선택적으로 해당 세션에 추가할 태그를 쉼표로 구분하여 지정할 수 있습니다.
        이 페이지는 관리자가 <code>uploadCommand</code>를 구성했고 사용자에게
        <code>uploadRoles</code>(기본값은 arkimeUser) 중 하나가 있을 때만 표시됩니다.
      </p>

      <hr>

      <!-- SETTINGS -->
      <h3 id="settings">
        <v-icon icon="mdi-cog" />&nbsp;
        설정
      </h3>
      <p>
        설정 페이지에서는 사용자별 일반 설정을 관리할 수 있으며, 여러 탭으로 나뉘어 있습니다.
        관리자는 모든 사용자의 설정을 변경할 수 있습니다.
      </p>
      <div>
        <h6>
          <v-icon icon="mdi-cog" />&nbsp;
          일반
        </h6>
        <div>
          여기에서 사용자는 다음을 할 수 있습니다:
          <ul>
            <li>시간대 형식(현지 시간, 현지 시간 + 시간대 또는 UTC)과 밀리초 표시 여부 관리</li>
            <li>시작 페이지 설정 (Arkime, 세션 또는 탐지)</li>
            <li>탐지 메뉴에 점을 표시할 가장 낮은 심각도 설정 (높음, 중간, 낮음, 정보 또는 끔)</li>
            <li>먼저 열리는 세션 상세 정보 탭 설정 (상세 정보, 패킷, Shark 또는 마지막으로 사용한 탭)</li>
            <li>세션 상세 정보의 기본 패킷 형식 설정</li>
            <li>반환되는 기본 패킷 수 설정</li>
            <li>패킷 정보(타임스탬프) 표시 또는 숨김의 기본값 설정</li>
            <li>세션 페이지 로드 시 쿼리 실행 여부 관리</li>
            <li>세션 테이블의 기본 정렬 설정</li>
            <li>기본 SPI 그래프 필드 설정</li>
            <li>SPI 그래프의 연결 그래프에 사용되는 기본 연결 출발지 및 목적지 필드 설정</li>
            <li>타임라인 그래프와 SPI 그래프에서 제공되는 지표인 타임라인 데이터 필터를 최대 4개까지 선택</li>
            <li>세션에서 태그 숨기기</li>
          </ul>
        </div>
        <h6>
          <v-icon icon="mdi-view-dashboard" />&nbsp;
          Arkime 대시보드
        </h6>
        <p>
          여기에서 사용자는 자신이 만들었거나 공유받은
          <a href="help#arkime">대시보드</a>의 이름을 바꾸고, 공유하고, 위젯 순서를 바꾸고, 기본값으로 설정하고, 삭제할 수 있습니다.
          위젯 자체는 Arkime 페이지에서 편집합니다.
        </p>
        <h6>
          <v-icon icon="mdi-view-column" />&nbsp;
          열, 정보 필드 &amp; SPI 뷰 레이아웃
        </h6>
        <p>
          여기에서 사용자는 저장한 세션 테이블 열 레이아웃, 정보 열 필드 레이아웃,
          SPI 뷰 필드 레이아웃을 편집, 공유, 삭제할 수 있으며, 필드 순서(열 레이아웃의 경우 정렬도)를 변경할 수 있습니다.
        </p>
        <h6>
          <v-icon icon="mdi-chart-bar" />&nbsp;
          SPI 그래프
        </h6>
        <p>
          여기에서 사용자는 <a href="help#savedGraphs">SPI 그래프 페이지에서 저장한 그래프</a>를 열고, 편집하고, 공유하고, 삭제할 수 있습니다.
        </p>
        <h6>
          <v-icon icon="mdi-brush" />&nbsp;
          테마
        </h6>
        <p>
          여기에서 사용자는 미리 정의된 여러 사용자 인터페이스 테마와 로고 중에서 선택할 수 있습니다.
          테마는 계정에 저장되며 모든 Arkime 앱에 적용됩니다.
          모험심이 넘치고 조금 위험한 것을 즐긴다면 자신만의 사용자 정의 테마를 만들어 공유할 수도 있습니다.
          <br>
          <em>
            <strong>참고:</strong>
            이 기능은 주의해서 사용하세요. UI를 완전히 사용할 수 없게 만들기 쉽습니다.
          </em>
        </p>
        <h6>
          <v-icon icon="mdi-lock" />&nbsp;
          비밀번호
        </h6>
        <p>
          여기에서 사용자는 비밀번호를 변경할 수 있습니다.
        </p>
        <h6>
          <v-icon icon="mdi-two-factor-authentication" />&nbsp;
          이중 인증
        </h6>
        <p>
          여기에서 관리자는 인증 앱으로 QR 코드를 스캔하여 자신의 계정에 이중 인증을 켜거나,
          코드를 입력하여 끌 수 있습니다.
        </p>
        <h6>
          <v-icon icon="mdi-eye" />&nbsp;
          뷰
        </h6>
        <p>
          여기에서 사용자는 저장된 뷰를 업데이트, 삭제, 복사, 공유하거나 다른 사용자에게 이전하여 관리할 수 있습니다.
          이 섹션에서 새 뷰를 만들 수도 있습니다.
          자세한 내용은 <a
            href="help#views"
            class="no-decoration">뷰</a> 섹션을 참조하세요.
        </p>
        <h6>
          <v-icon icon="mdi-format-list-bulleted" />&nbsp;
          바로가기
        </h6>
        <p>
          여기에서 사용자는 바로가기를 생성, 업데이트, 삭제할 수 있습니다.
          바로가기는 검색 쿼리에서 사용할 수 있는 IP, 문자열 또는 숫자의 목록입니다.
          예를 들어 IP 목록을 만들어 쿼리 식에서
          <code>ip.src == $MY_IPS</code>와 같이 사용할 수 있습니다. 사용자는
          각 사용자의 userId를 나열하여 특정 사용자와 바로가기를 공유할 수 있습니다.
          역할과 공유하면 여러 사용자와 바로가기를 공유할 수
          있습니다. 예를 들어 "arkimeUser" 역할과 공유하면
          Arkime에 접근할 수 있는 모든 사용자와 바로가기가 공유됩니다.
          <br>
          <strong>팁:</strong> 검색 식에서 <code>$</code>를 사용하면 바로가기를
          자동 완성할 수 있습니다.
          <br>
          <strong>참고:</strong> 클러스터가 usersElasticsearch와 cronQueries로
          구성되어 있으면 바로가기가 클러스터 간에 동기화되어
          해당 usersElasticsearch에 접근할 수 있는 모든 클러스터에서 사용할 수 있습니다.
          <a
            href="https://arkime.com/settings#userselasticsearch"
            class="no-decoration">
            자세한 내용은 설정 문서를 참조하세요.
          </a>
          바로가기가 모든 클러스터에 동기화되는 데 최대 1분이 걸릴 수 있습니다.
        </p>
        <h6>
          <v-icon icon="mdi-bell" />&nbsp;
          알림기
        </h6>
        <p>
          여기에서 <strong>관리자</strong> 사용자는 알림기를 생성, 업데이트, 테스트, 공유, 삭제할 수 있습니다.
          사용할 수 있는 알림기는 Slack, Microsoft Teams, 이메일, Twilio, Pushover, Syslog, SNMP입니다.
          알림기는 주기적 쿼리가 일치하는 세션을 찾았거나 사냥에 일치 항목이 있음을 사용자에게 알리는 데 사용할 수 있습니다.
          알림기는 <strong>새로운</strong> 일치 항목이 있으면 <strong>10</strong>분마다 알립니다.
        </p>
      </div>

      <hr>

      <!-- ADMIN -->
      <h3 id="admin">
        <v-icon icon="mdi-shield-crown-outline" />&nbsp;
        관리
      </h3>
      <p>
        네비게이션 바의 시스템 메뉴에 있는 관리 섹션에는 관리 페이지가 있습니다.
        각 페이지는 사용할 수 있는 사용자에게만 나열되며, 사용할 수 있는 페이지가 하나도 없으면 이 섹션이 숨겨집니다.
      </p>
      <div>
        <h6 id="users">
          <v-icon icon="mdi-account-multiple" />&nbsp;
          사용자
        </h6>
        <p>
          사용자 페이지는 <code>usersAdmin</code>이 Arkime 생태계 전체의 사용자와 역할을 추가, 수정, 삭제하는 곳입니다.
          Arkime에는 여러 하위 시스템에 대한 접근을 제어하는 기본 제공 역할이 있습니다.
          다양한 항목을 공유하는 데 사용되는 사용자 정의 역할을 만들 수도 있습니다.
          역할에는 기본적인 상속이 지원되므로, 'team' 역할을 만들고 여기에 cont3xtUser 역할을 할당하면
          새 'team' 역할이 할당된 모든 사용자에게 'cont3xtUser' 역할도 할당됩니다.
          사용자 정의 역할에는 역할 할당자를 지정할 수 있으며, 역할 할당자는 역할 페이지에서 해당 역할에 사용자를 추가하거나 제거할 수 있습니다.
        </p>

        <p>시스템 역할:</p>
        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>superAdmin</dt>
          <dd>모든 시스템 역할이 할당되어 있습니다. 다른 superAdmin만 할당할 수 있습니다. superAdmin이 할당된 사용자만 다른 사용자에게 Admin 역할을 할당할 수 있습니다.</dd>
          <dt>usersAdmin</dt>
          <dd>사용자 페이지를 사용하여 superAdmin 사용자를 제외한 사용자를 추가/수정/삭제할 수 있습니다. usersAdmin이 할당된 사용자는 Admin 역할의 할당을 해제할 수 있지만, 다른 사용자에게 할당할 수는 없습니다.</dd>
          <dt>arkimeAdmin</dt>
          <dd>Arkime 구성을 수행하고 다른 Arkime 사용자의 데이터를 볼 수 있으며, arkimeUser 역할이 자동으로 할당됩니다.</dd>
          <dt>arkimeUser</dt>
          <dd>Arkime 뷰어 애플리케이션을 사용할 수 있습니다</dd>
          <dt>cont3xtAdmin</dt>
          <dd>Cont3xt 구성을 수행하고 다른 Cont3xt 사용자의 데이터를 볼 수 있으며, cont3xtUser 역할이 자동으로 할당됩니다.</dd>
          <dt>cont3xtUser</dt>
          <dd>Cont3xt 애플리케이션을 사용할 수 있습니다</dd>
          <dt>parliamentAdmin</dt>
          <dd>Parliament 구성을 수행할 수 있으며, parliamentUser 역할이 자동으로 할당됩니다.</dd>
          <dt>parliamentUser</dt>
          <dd>Parliament 이슈와 알림을 해제할 수 있습니다. 다른 역할과 달리 Parliament는 대시보드로 사용하는 데 역할 설정이 필요하지 않습니다</dd>
          <dt>wiseAdmin</dt>
          <dd>WISE 구성을 수행할 수 있으며, wiseUser가 자동으로 할당됩니다.</dd>
          <dt>wiseUser</dt>
          <dd>WISE UI를 사용하여 쿼리를 수행하고 통계를 볼 수 있습니다</dd>
          <dt>dbAdmin</dt>
          <dd>데이터베이스 관리 페이지와 ES 인덱스, 샤드, 작업 관련 동작을 사용할 수 있습니다. 뷰어에 들어가려면 누구나 arkimeUser가 필요하므로 arkimeUser와 함께 할당하세요.</dd>
          <dt>mcpUser</dt>
          <dd>앱 자체의 사용자 역할과 함께 MCP(Model Context Protocol) 엔드포인트를 사용할 수 있습니다.</dd>
        </dl>

        <p>
          사용자를 추가할 때마다 기본 권한을 할당하고 때로는 변경해야 합니다.
          역할에서는 각 권한을 상속, 켜짐 또는 꺼짐으로 설정할 수 있습니다.
        </p>

        <dl class="dl-horizontal dl-horizontal-wide">
          <dt>활성화됨</dt>
          <dd>이 사용자/역할을 실제로 사용할 수 있는지 여부</dd>
          <dt>웹 인터페이스</dt>
          <dd>이 사용자가 웹 인터페이스를 사용할 수 있는지, 아니면 API 호출만 할 수 있는지 여부</dd>
          <dt>웹 인증 헤더</dt>
          <dd>이 사용자가 웹 인증 헤더 설정으로 인증될 수 있는지, 아니면 digest로만 인증될 수 있는지 여부</dd>
          <dt>Arkime 이메일 검색 비활성화</dt>
          <dd>사용자가 email.* 검색 조건을 사용할 수 있는지 여부. 세션을 열면 이메일 필드는 여전히 보이지만 검색은 할 수 없습니다.</dd>
          <dt>Arkime 데이터 제거 비활성화</dt>
          <dd>사용자가 태그와 같은 데이터를 제거할 수 있는지 여부</dd>
          <dt>Arkime 사냥(Hunting) 비활성화</dt>
          <dd>사용자가 새 Arkime 사냥을 생성할 수 있는지 여부</dd>
          <dt>Arkime 통계 페이지 숨기기</dt>
          <dd>사용자가 Arkime 통계 탭을 볼 수 있는지 여부</dd>
          <dt>Arkime 파일 페이지 숨기기</dt>
          <dd>사용자가 Arkime 파일 페이지를 볼 수 있는지 여부</dd>
          <dt>Arkime 탐지 숨기기</dt>
          <dd>사용자가 탐지 페이지를 볼 수 있는지 여부. 탐지는 강제 식으로 필터링되지 않습니다</dd>
          <dt>Featherprint 숨기기</dt>
          <dd>사용자가 Featherprint 페이지를 볼 수 있는지 여부. Featherprint 장치와 경고는 강제 식으로 필터링되지 않습니다</dd>
          <dt>Arkime PCAP 숨기기</dt>
          <dd>세션을 열 때 사용자에게 PCAP 섹션이 보이는지 여부</dd>
          <dt>Arkime PCAP 다운로드 비활성화</dt>
          <dd>사용자가 PCAP 파일을 다운로드할 수 있는지 여부</dd>
          <dt>강제 식</dt>
          <dd>모든 쿼리에 자동으로 추가되는 Arkime 검색 식. 접근할 수 있는 세션을 제한하는 데 유용합니다 (예: 특정 노드 또는 IP).</dd>
          <dt>쿼리 시간 제한</dt>
          <dd>쿼리의 최대 시간 창을 제한합니다</dd>
        </dl>
        <p>
          <code>usersAdmin</code>은 사용자의 기록을 보고, 사용자를 CSV로 다운로드하고, (<code>arkimeAdmin</code>이 함께 있으면)
          사용자의 설정을 변경할 수도 있습니다.
          <code>!role</code>을 검색하면 역할이 없는 사용자를 찾을 수 있습니다.
        </p>

        <h6 id="roles">
          <v-icon icon="mdi-account-key" />&nbsp;
          역할
        </h6>
        <p>
          역할 페이지에는 자신이 역할 할당자로 지정된 사용자 정의 역할이 나열되며,
          해당 역할에 사용자를 추가하거나 제거할 수 있습니다.
        </p>

        <h6 id="banner">
          <v-icon icon="mdi-bullhorn" />&nbsp;
          배너
        </h6>
        <p>
          <code>arkimeAdmin</code>은 뷰어 상단에 배너를 표시할 수 있습니다. 배너는 정보, 경고 또는 심각 메시지이며,
          선택적으로 마퀴, 깜빡임 또는 무지개 효과와 표시를 중지할 시각을 지정할 수 있습니다.
          "모든 앱에 동기화" ( <v-icon icon="mdi-sync" /> )는 배너를 Cont3xt, Parliament, WISE에 복사합니다.
          사용자는 배너를 닫을 수 있으며, 배너가 변경되면 다시 나타납니다.
        </p>

        <h6 id="esadmin">
          <v-icon icon="mdi-database-cog" />&nbsp;
          데이터베이스
        </h6>
        <p>
          <code>dbAdmin</code>은 여기에서 디스크 워터마크, 샤드 할당,
          복구 및 재조정 제한, 새 세션 인덱스의 샤드 및 레플리카 수와 같은 OpenSearch/Elasticsearch 클러스터 설정을 변경할 수 있으며,
          실패한 샤드를 재시도하거나, 플러시하거나, 캐시를 삭제하거나, 클러스터의 플러드 상태를 해제할 수 있습니다.
          클러스터가 OpenSearch/Elasticsearch를 사용할 때만 표시됩니다.
          <strong>주의하세요</strong>. 이 설정은 클러스터 전체를 변경합니다.
        </p>

        <h6 id="featherprintadmin">
          <v-icon icon="mdi-fingerprint" />&nbsp;
          Featherprint
        </h6>
        <p>
          <code>arkimeAdmin</code>은 여기에서 <a href="help#featherprint">Featherprint</a> 설정, 기본값, 감시 중인 서브넷을 볼 수 있으며,
          "지금 스캔"을 클릭하여 다음 스캔을 기다리지 않고 백그라운드 스캔을 즉시 실행할 수 있습니다.
          이 페이지는 읽기 전용입니다. 설정은 설정 파일의 <code>featherprint*</code> 설정과
          <code>[featherprint-defaults]</code> 및 <code>[featherprint-subnet]</code> 섹션에서 가져오며,
          이 섹션들은 감시할 서브넷과 어떤 변경이 경보를 발생시키는지를 지정합니다.
          스캔은 주기적 쿼리(<code>cronQueries</code>)를 실행하는 뷰어에서만 실행됩니다.
          경보는 탐지로 발생하며, <code>detectionsTriageRoles</code>는 누가 이를 분류할 수 있는지 제어합니다.
        </p>

        <h6 id="viewconfig">
          <v-icon icon="mdi-cog-outline" />&nbsp;
          설정 보기
        </h6>
        <p>
          뷰어가 실제로 실행 중인 구성을 보여주며, 여기에는 명령줄 <code>-o</code> 재정의와
          환경 변수에서 가져온 설정이 포함되고, 비밀 값은 숨겨집니다.
          키 또는 값으로 필터링하고, 다른 노드와 비교하여 차이점만 볼 수 있습니다.
          누가 볼 수 있는지는 <code>viewConfigMode</code>로 설정합니다: superAdmin(기본값), appAdmin(arkimeAdmin) 또는 off.
          이중 인증을 사용하는 경우 코드를 입력하라는 메시지가 표시됩니다.
        </p>
      </div>

      <hr>

      <!-- HOT KEYS -->
      <h3 id="hotkeys">
        <v-icon icon="mdi-keyboard-outline" />&nbsp;
        키보드 단축키
      </h3>
      <p>
        <code>shift</code>를 누른 채로 키를 누르세요. 입력란에 입력하는 동안에는 단축키가 동작하지 않습니다.
        <code>shift</code>를 누르고 있는 동안 올빼미, 검색, 시간 아이콘에 해당 키가 표시됩니다.
      </p>
      <p>
        <code>'shift + Q'</code> - 쿼리 입력란(또는 Featherprint, 파일, 기록, 통계 페이지의 필터 상자)으로 포커스 이동
        <br>
        <code>'shift + T'</code> - 시간 범위 선택기 열기
        <br>
        <code>'shift + A'</code> - Arkime 페이지로 이동
        <br>
        <code>'shift + S'</code> - 세션 페이지로 이동
        <br>
        <code>'shift + V'</code> - SPI 뷰 페이지로 이동
        <br>
        <code>'shift + G'</code> - SPI 그래프 페이지로 이동
        <br>
        <code>'shift + C'</code> - SPI 그래프의 연결 그래프로 이동
        <br>
        <code>'shift + U'</code> - 사냥(Hunt) 페이지로 이동
        <br>
        <code>'shift + I'</code> - 통계 페이지로 이동
        <br>
        <code>'shift + H'</code> - 이 도움말 페이지로 이동
        <br>
        <code>'shift + enter'</code> - 검색 실행/새로고침
        <br>
        <code>'esc'</code> - 입력란에서 포커스를 제거하고, 팝업을 닫고, 단축키 도움말 대화 상자를 닫음
        <br>
        <code>'?'</code> - 단축키 도움말 대화 상자 표시
      </p>

      <hr>

      <!-- FIELDS -->
      <HelpFields :text="fieldsText">
        <v-icon icon="mdi-format-list-bulleted" />&nbsp;
        필드
      </HelpFields>
    </div> <!-- End of page content -->
  </div> <!-- /help content -->
</template>

<script>
import helpPage from './helpPage.js';

export default {
  name: 'HelpKo',
  mixins: [helpPage],
  data () {
    return {
      // the side nav's text: one for every id in HelpNav.vue
      navTitles: {
        about: '소개',
        links: '링크',
        credits: '크레딧',
        navigation: '탐색',
        search: '검색창',
        searchControls: '컨트롤',
        basic: '기본 쿼리',
        timebounding: '시간 범위',
        stringSearch: '문자열',
        ipSearch: 'IP',
        numericSearch: '숫자',
        dateSearch: '날짜',
        fieldExistsSearch: '필드 존재',
        shortcutSearch: '바로가기',
        examples: '예시',
        arkime: 'Arkime',
        dashboards: '대시보드',
        widgets: '위젯',
        dashboardVariables: '필터 컨트롤',
        sessions: '세션',
        views: '뷰',
        actions: '작업',
        visualizations: '시각화',
        sessionsTable: '세션 테이블',
        sessionDetail: '세션 상세 정보',
        valueMenu: '값 메뉴',
        spiview: 'SPI 뷰',
        spigraph: 'SPI 그래프',
        spigraphTypes: '그래프 유형',
        spigraphSettings: '그래프 설정',
        savedGraphs: '저장된 그래프',
        connections: '연결 그래프',
        hunt: '사냥(Hunt)',
        detections: '탐지',
        featherprint: 'Featherprint',
        files: '파일',
        stats: '통계',
        history: '기록',
        upload: '업로드',
        settings: '설정',
        admin: '관리',
        users: '사용자',
        roles: '역할',
        banner: '배너',
        esadmin: '데이터베이스',
        featherprintadmin: 'Featherprint',
        viewconfig: '설정 보기',
        hotkeys: '단축키',
        fields: '필드'
      },
      // the field list's text (HelpFields.vue)
      fieldsText: {
        name: '이름',
        field: '필드',
        dbField: '데이터베이스 필드',
        operators: '연산자',
        dataType: '데이터 유형',
        what: '설명',
        hideDbFields: '데이터베이스 필드 숨기기',
        displayDbFields: '데이터베이스 필드 표시',
        noResults: '검색과 일치하는 결과가 없습니다',
        // a field's data type
        types: {
          ip: 'ip',
          lotermfield: '소문자 문자열',
          termfield: '대소문자 혼합 문자열',
          uptermfield: '대문자 문자열',
          integer: '정수',
          seconds: '날짜 및 시간'
        }
      },
      // the oldest tshark Arkime takes in each series, as tsharkMinText lists
      // them: keep {version} and {series}
      tsharkText: {
        min: '{series}에서는 {version} 이상',
        minNewest: '{series} 이후 시리즈에서는 {version} 이상'
      }
    };
  }
};
</script>
