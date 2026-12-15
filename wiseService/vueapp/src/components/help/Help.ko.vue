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
        title="소개" />
      <v-list-item
        href="help#links"
        prepend-icon="mdi-link"
        title="링크" />
      <v-list-item
        href="help#getStarted"
        prepend-icon="mdi-play-circle"
        title="시작하기" />
      <v-list-item
        href="help#query"
        prepend-icon="mdi-magnify"
        title="쿼리" />
      <v-list-item
        href="help#stats"
        prepend-icon="mdi-chart-bar"
        title="통계" />
      <v-list-item
        href="help#sources"
        title="소스"
        class="nested" />
      <v-list-item
        href="help#types"
        title="유형"
        class="nested" />
      <v-list-item
        href="help#config"
        prepend-icon="mdi-cog"
        title="구성" />
      <v-list-item
        href="help#configWiseService"
        title="WISE 서비스"
        class="nested" />
      <v-list-item
        href="help#configCache"
        title="WISE 캐시"
        class="nested" />
      <v-list-item
        href="help#configSources"
        title="WISE 소스"
        class="nested" />
      <v-list-item
        href="help#settings"
        prepend-icon="mdi-cog-outline"
        title="설정" />
    </v-list> <!-- /side navbar -->

    <!-- page content -->
    <div class="mt-5 ms-4 me-4 navbar-offset">
      <h3 id="about">
        <v-icon
          icon="mdi-help-circle"
          class="me-2" />
        소개
      </h3>
      <p class="lead">
        <strong>
          WISE
        </strong>
      </p>
      <p class="lead">
        WISE는 데이터 피드를 Arkime에 통합하는 프레임워크이며,
        통합된 피드는 세션 메타데이터를 보강하는 데 사용됩니다.
        데이터 피드는 로컬 파일, 원격 URL 또는 OpenDNS, Emerging Threats Pro 등의
        상용 서비스에서 가져올 수 있습니다.
        데이터 피드는 거의 모든 Arkime 필드를 설정할 수 있고, 새로운 Arkime 필드를 만들 수도 있습니다.
        WISE는 tagger 플러그인의 더 나은 차세대 버전이라고 생각하면 됩니다.
      </p>

      <v-divider class="my-3" />

      <h3 id="links">
        <v-icon
          icon="mdi-link"
          class="me-2" />
        링크
      </h3>
      <div class="wise-help-links">
        <a href="https://arkime.com/wise">WISE의 모든 것</a> |
        <a href="https://arkime.com/wisesources">WISE 소스 만들기</a> |
        <a href="https://arkime.com/wiseapi">WISE API</a>
      </div>

      <v-divider class="my-3" />

      <h3 id="getStarted">
        <v-icon
          icon="mdi-play-circle"
          class="me-2" />
        시작하기
      </h3>

      <div>
        WISE를 Arkime과 함께 사용하도록 설정하려면 여러 단계를 거쳐야 합니다.
        <ol>
          <li>
            config.ini에서 몇 가지를 변경해야 합니다.
            plugins 줄에 wise.so를 추가합니다.
            wiseURL이 WISE 호스트와 포트를 가리키도록 설정합니다.
            viewerPlugins 줄에 wise.js를 추가합니다.
            더 많은 옵션은 <a
              href="https://arkime.com/wise"
              class="no-decoration"
              target="_blank">
              arkime.com/wise</a>를 참조하세요.
            예시:
            <pre>
              plugins=wise.so
              viewerPlugins=wise.js
              wiseURL=http://localhost:8081
            </pre>
          </li>
          <li>
            wise.ini 파일이나 설정 빌더를 사용하여 WISE 서비스에 소스를 등록해야 합니다
          </li>
          <li>
            새 config.ini로 모든 capture 및 viewer 프로세스를 재시작해야 합니다
          </li>
        </ol>
      </div>

      <v-divider class="my-3" />

      <h3 id="query">
        <v-icon
          icon="mdi-magnify"
          class="me-2" />
        쿼리
      </h3>

      <p>
        WISE UI의 쿼리 페이지에서는 지표를 검색하고 WISE가 해당 지표에 대해 알고 있는 내용을 테스트할 수 있습니다.
        이는 기본적으로 capture가 WISE 플러그인을 사용할 때 하는 일과 같지만, 사용자가 쓰기 편한 방식으로 제공됩니다.
      </p>
      <p>
        소스 하나를 선택하거나 전체 소스를 검색하고, 지표의 유형(ip, domain, md5 등)을 선택한 다음
        조회할 값을 입력하세요. 결과는 테이블, JSON 또는 CSV로 볼 수 있습니다.
      </p>

      <v-divider class="my-3" />

      <h3 id="stats">
        <v-icon
          icon="mdi-chart-bar"
          class="me-2" />
        통계
      </h3>

      <p>
        통계 페이지는 WISE 구성에 대한 통계를 표시합니다.
      </p>

      <h6 id="sources">
        소스
      </h6>
      <p>
        소스 탭에는 WISE 소스 목록과 함께 각 소스가 처리한 요청 수,
        캐시가 사용된 횟수, 최근 평균 응답 시간, 각 소스가 보유한 항목 수가 표시됩니다.
      </p>

      <h6 id="types">
        유형
      </h6>
      <p>
        유형 탭에는 지표 유형(ip, domain, md5 등)별 요청 수, 찾은 수, 캐시 수가 표시됩니다.
      </p>

      <v-divider class="my-3" />

      <h3 id="config">
        <v-icon
          icon="mdi-cog"
          class="me-2" />
        구성
      </h3>

      <p>
        구성 페이지에서는 WISE 서비스, 캐시 및 WISE 소스를 구성할 수 있습니다.
        <br>
        <strong>참고:</strong> 이 페이지에서 변경 사항을 저장하려면 WISE를 <code>--webconfig</code> 옵션으로
        시작해야 하며, 변경할 때마다 설정 핀 코드를 입력해야 합니다.
        핀 코드는 WISE를 실행할 때 생성되는 로그에서
        찾을 수 있습니다. 다음 문구를 찾아보세요: <code>IMPORTANT - Config pin code is</code>
        <br>
        새로 추가하거나 바꾼 URL, 호스트, 파일 경로는 신뢰 파일
        <code>/opt/arkime/etc/wise.webconfig.yml</code> 또는 <code>--webconfig-trust</code>로 지정한 파일에 있어야 합니다.
        이 파일이 없으면 localhost, 127.0.0.1, ::1과 <code>/opt/arkime/etc/wise</code>만 신뢰합니다.
      </p>

      <h6 id="configWiseService">
        WISE 서비스 구성
      </h6>
      <p>
        wiseService 탭에서 WISE 서비스를 설정할 수 있습니다.
        인증, 사용자 데이터베이스, sourcePath 설정에는 자물쇠가 있으며, 이 페이지가 아닌 WISE 설정 파일에서만 변경할 수 있습니다.
      </p>

      <h6 id="configCache">
        WISE 캐시 구성
      </h6>
      <p>
        cache 탭에서는 캐시를 지원하는 소스의 결과를 WISE가 어떻게 캐시할지
        구성할 수 있습니다. redis 구성은 WISE 서버가 여러 대이거나
        캐시할 결과가 많을 때 특히 유용합니다.
      </p>

      <h6 id="configSources">
        WISE 소스 구성
      </h6>
      <p>
        이 페이지의 나머지 탭에는 WISE 소스가 나열됩니다.
        소스를 수동으로 만들고 구성하는 대신 이 도구를 사용하세요.
      </p>

      <div class="ms-4">
        <h6>
          <v-icon
            icon="mdi-plus"
            class="me-2" />
          소스 추가
        </h6>
        <p>
          소스를 추가하려면 "생성"을 클릭하기만 하면 됩니다. 그런 다음 해당 소스나
          이미 추가된 다른 소스를 계속 구성할 수 있습니다.
        </p>
        <h6>
          <v-icon
            icon="mdi-download"
            class="me-2" />
          설정 가져오기
        </h6>
        <p>
          "가져오기" 버튼을 클릭하여 JSON 또는 INI 설정을 가져올 수도
          있습니다. 설정 파일을 텍스트 영역에 붙여넣은 다음 계속해서
          구성하세요.
        </p>
        <h6>
          <v-icon
            icon="mdi-pencil"
            class="me-2" />
          소스 편집
        </h6>
        <p>
          편집할 수 있는 소스(예: 파일 소스)의 경우 "편집"을 클릭하여 WISE 소스 파일을 직접 편집할 수 있습니다. 파일이
          변경되면 자동으로 다시 로드되며, 해당 데이터가 즉시 WISE에
          로드되기 시작합니다.
        </p>
        <h6>
          <v-icon
            icon="mdi-eye"
            class="me-2" />
          소스 보기
        </h6>
        <p>
          보기를 지원하는 소스의 경우 "표시"를 클릭하여 소스가 로드한 데이터를 볼 수 있습니다.
        </p>
      </div>

      <v-divider class="my-3" />

      <h3 id="settings">
        <v-icon
          icon="mdi-cog-outline"
          class="me-2" />
        설정
      </h3>

      <p>
        설정 페이지에서는 테마를 선택하거나 직접 만들 수 있습니다.
        테마는 계정에 저장되며 모든 Arkime 앱에 적용됩니다.
      </p>
    </div> <!-- /page content -->
  </div>
</template>
