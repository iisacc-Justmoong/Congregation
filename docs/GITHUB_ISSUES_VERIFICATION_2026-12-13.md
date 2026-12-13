# GitHub 이슈 조치와 검증 기록

2026-12-13에 Congregation 저장소의 열린 이슈 #2부터 #5까지를 확인하고 관련 제품과 SDK 코드를 조치하였다. #3부터 #5는 완료 상태로 닫았다. #2는 한 차례 닫은 후 강제 차단 화면의 닫기 경로가 빠진 것을 발견하여 다시 열고 추가 수정하였다. 현재 상태는 해당 이슈에서 확인한다. 아래 결과는 이 날짜에 검증한 소스와 시험 빌드의 기록이며 설치된 앱의 교체나 새 배포를 뜻하지 않는다.

## 버전 설명: #5

[이슈 #5](https://github.com/iisacc-Justmoong/Congregation/issues/5)는 기본 소스 버전 0.2.2·빌드 5, macOS 배포 이름 지정용 0.2.3·빌드 6 설정, 과거에 공개된 v1.0.0과 앞으로 계획된 1.0을 문서에서 구별하고 자동 검사를 추가하였다. [제품 PR #6](https://github.com/iisacc-Justmoong/Congregation/pull/6)이 병합되었다.

## Society 데몬 시작: #3

[이슈 #3](https://github.com/iisacc-Justmoong/Congregation/issues/3)의 원인은 실제 설치 경로가 `/Applications/Society/Society.app/Contents/MacOS/SocietyDaemon`인데 기존 탐색이 해당 제품 디렉터리를 고려하지 않은 것이었다. 사용자별·시스템 설치 경로와 기존 독립 경로를 지원하며 잘못된 명시 경로는 거부하도록 [iiAccountManager PR #3](https://github.com/iisacc-Justmoong/iiAccountManager/pull/3)을 병합하였다.

경로 자동 검사와 서명된 라이선스 시뮬레이션이 통과하였다. 사용자가 실행을 허용한 뒤 격리된 브로커 설정과 저장 경로로 시험할 때 실제 설치된 Society 데몬이 `--license-broker`로 자식 프로세스에 시작되었고, 계정 미연결 상태가 반환되었다. 그 시험의 자식 프로세스만 종료하였다. 실제 계정의 구매 또는 활성화 성공은 시험하지 않았다.

## 주 디스플레이 배치: #4

[이슈 #4](https://github.com/iisacc-Justmoong/Congregation/issues/4)는 독립 macOS 주 창의 초기 배치를 메뉴 막대가 있는 주 화면 기준으로 바꾸어 조치하였다. 위치 계산과 음수 좌표, 큰 창의 제목 표시줄에 대한 검사를 포함한 [iiGUI PR #2](https://github.com/iisacc-Justmoong/iiGUI/pull/2)가 병합되었다.

실제 디스플레이 3대가 연결된 환경에서 같은 iiGUI 호스트로 만든 시험 창은 주 디스플레이에 열렸다. 이 측정은 별도 SDK 호스트 시험 창의 결과이며, Congregation 창의 화면 식별자를 직접 기록한 결과는 아니다.

## 계정 미연결 상태와 종료: #2

[이슈 #2](https://github.com/iisacc-Justmoong/Congregation/issues/2)는 Society 권한의 이전 응답 `sign_in_required`를 `society_account_required`로 정규화하여 계정 미연결 시에도 로컬 편집이 가능하도록 [제품 PR #7](https://github.com/iisacc-Justmoong/Congregation/pull/7)을 병합하였다. 웹 권한의 로그인 필요 상태와 서명된 라이선스 미소유 응답은 각각 기존 제한을 유지한다. 비동기 UI 서비스 및 라이선스 표시 검사가 통과하였다.

강제 차단 화면을 살펴보니 기존 안내에는 닫기 동작이 없었다. [LVUI Figma 시트](https://www.figma.com/design/r4E0PNUdZuo6dEiMEitF2I/Congregation?node-id=648-26398)에 동작을 기록하고 `Later`를 추가하였다. 안내를 닫아도 서명된 라이선스 거부와 편집 권한 판정은 바뀌지 않으며, 뒤에 대기 중이던 별도 문서 확인창도 유지한다. 포인터 누름·놓음으로 버튼 액션을 전달하는 `Congregation.license_actions`와 관련 판정 검사가 통과하였다.

종료 Apple 이벤트가 실제 닫기를 허용한 경우에도 취소 오류를 반환하던 iiGUI 경로는 [iiGUI PR #3](https://github.com/iisacc-Justmoong/iiGUI/pull/3)으로 수정하였다. 독립 호스트와 Core 애플리케이션 구동 호스트에 동일 프로세스 또는 별도 프로세스가 보낸 종료 이벤트에 대해 허용 시 성공, 문서 닫기 거부 시 `userCanceledErr`를 반환하는지 검사하였다. 관련 회귀 검사 10건이 모두 통과하였다.

격리된 Congregation 자동 자체 검사의 캔버스 준비 도중에 시험 프로세스로 종료 이벤트를 보낸 시도는 `-128`을 반환하고 자체 검사를 중단시켰다. 이는 활성 작업 중의 거부 사례로, 실제 제품의 준비가 완료된 유휴 상태에서 외부 AppleScript 종료가 성공함을 보여 주는 증거는 아니다. 해당 성공 응답은 같은 Core 애플리케이션 구동 방식을 사용하는 iiGUI 시험 호스트에서 별도 프로세스로 확인하였다.

## 최종 빌드와 앱 자체 검사

- iiSDKBuilder로 수정된 iiGUI 및 Congregation macOS 시험 번들을 빌드하였다. 시험 번들은 0.2.2·빌드 5이고 코드 서명 검사를 통과하였다.
- Congregation의 `license_actions`, `license_presentation`, `version_documentation`, `async_license`, `services` 검사 5건과 위 iiGUI 관련 검사 10건이 통과하였다. UI 검사에는 같은 버전 iiGUI의 헤드리스 시험 API를 사용하였다.
- `Congregation.independent_main_window`는 캔버스와 타임라인의 좌표 기대값이 현재 측정값과 달라 실패하였다. 안내 수정 전 `Main.lvui`와 수정 전 테스트를 같은 SDK로 별도 컴파일해도 캔버스 `54,28,1571,710`, 타임라인 `54,764,1571,296`과 같은 실패가 재현되었다. 현재 [Figma 작업 화면](https://www.figma.com/design/r4E0PNUdZuo6dEiMEitF2I/Congregation?node-id=83-6969)의 작업 영역 가로 위치와 폭은 측정값의 54와 1571에 해당한다. 이 검사는 통과한 것으로 처리하지 않았다.
- 사용자 허용 후 격리 디렉터리로 시험 번들의 `--self-test`를 실행하였다. 화면 표시용 상태를 강제로 차단으로 바꾸고 프로그램에서 `Later`를 활성화한 뒤 안내가 사라지는 화면을 캡처하였다. 이는 실제 미보유 계정의 서버 검증 시험이 아니다. Metal 하드웨어 렌더링, 브러시 입력 경로, 실행 취소, 레이어, 저장 후 다시 열기, PNG와 PSD 관련 자체 검사도 성공을 보고하고 정상 종료하였다. 실제 펜 장치 입력은 이 시험의 범위가 아니었다.
- 이 자체 검사는 앱의 내부 자동화 결과이다. 외부 편집기와의 모든 PSD 호환성이나 설치본의 갱신을 입증하지 않는다.

## GitHub와 Gitea 동기화 상태

GitHub PR은 병합되었으나, 동시에 푸시하도록 설정된 로컬 Gitea는 SQLite 데이터베이스 손상으로 기동하지 못하여 그 시점의 미러 푸시가 실패하였다. 원본을 보존한 복구 후보는 SQLite 무결성 및 디스크의 저장소 디렉터리 363개 대조를 통과했지만, 손상으로 읽을 수 없는 메타데이터의 완전성은 입증되지 않았다. 복구 후보 적용과 미러 재동기화 여부는 별도로 확인해야 한다.

---
작성: Codex (GPT-6) · 2026-12-13 11:30 KST
수정: Codex (GPT-6) · 2026-12-13 11:59 KST · 조기 종결 정정, 안내 닫기와 기존 화면 회귀 실패 기록

## 작성·변경 기록

- 작성: Codex | 2026-12-13T11:30:00+09:00 | GitHub 이슈 네 건의 수정, 자동 검사, 실제 실행 범위와 미러 복구 제약을 기록.
- 변경: Codex | 2026-12-13T11:59:00+09:00 | 재개방 이유, Later 검증과 변경 전에도 발생한 화면 좌표 검사 실패를 기록.
