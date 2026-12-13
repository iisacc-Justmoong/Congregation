# Congregation macOS 설치 패키지

현재 네이티브 실행 소스와 `build/Congregation.app`을 사용한다. 이전 `dist/`의 Qt 앱은
패키징 입력으로 사용하지 않는다. 결과는 `build/Congregation.pkg`이며 설치 경로는
`/Applications/iisacc Congregation.app`이다. 현재 소스의 제품 버전은 0.2.2, 번들 빌드 번호는
5이다. Xcode의 Release 구성도 같은 정식 `build/Congregation.app`에 출력하므로,
설치기가 이전 구성의 앱을 실수로 선택하지 않는다.

패키지 생성 시 정식 빌드 번들을 `iisacc Congregation.app`으로 잠시 이름만 바꿔 `pkgbuild`에 전달하고, 성공하거나 실패해도 원래 빌드 이름으로 복구한다. 동일 이름의 다른 파일이 이미 있으면 시작하지 않으며, 원래 경로가 작업 중 다시 생기면 덮어쓰지 않고 임시 이름의 번들을 보존한다. 번들 식별자와 내부 실행 파일명은 바꾸지 않는다. 기존 `Congregation.app` 설치의 이름 전환이나 중복 처리와 실제 설치는 별도로 검증해야 한다.

2026-12-07 macOS arm64용 0.2.0 / 빌드 4 설치기를 Developer ID로 서명하고 Apple
공증·티켓 검증·Gatekeeper 설치 평가를 통과했다. 결과는
`build/iiSDKBuilder-release-0.2.0/artifacts/Congregation.pkg`이며 141,459,694바이트,
SHA-256은 `cc6eae963d6c6e7c21100a8553cf0aa77e758dab3666b5e1ab7a950da16f5415`이다.
동일한 파일을 공개·비공개 아카이브에 업로드했고 공개 HTTPS에서 전체 크기와 해시를
대조했다. 이 설치기는 신규 설치 채널의 산출물이며, 기존 1.0.2 업데이트 카탈로그에서
0.2.0으로의 증분 업데이트를 제공한다는 의미는 아니다.

같은 날 0.2.0 카탈로그를 포함한 Society 빌드에서 신규 설치를 요청하고 macOS 관리자
인증을 거쳐 이 기기의 `/Applications/Congregation.app`에 설치했다. Society는 완료 후
Installed와 Open을 표시했다. 설치된 번들의 식별자·버전·빌드 번호와 패키지 영수증의
0.2.0을 확인했고, 번들 서명 및 Gatekeeper 실행 평가가 통과했다. Congregation 앱의
직접 실행은 이 확인에 포함하지 않는다.

2026-10-30 생성한 1.0.1 / 빌드 2 패키지는 Developer ID 서명, Apple 공증과
Gatekeeper 설치 평가를 통과했다. `build/installer/verification.json`에 SHA-256과
페이로드 검증 결과가 있다. 이 패키지에는 당시 작업 디렉터리의 다른 미커밋 편집기 변경도
포함된다. 이 버전은 한때 업데이트 카탈로그에 등록됐다가 웹 로그인으로 방향을
바꾸면서 제거됐다. 1.0.2 / 빌드 3은 Apple 공증과 Gatekeeper 검증을 통과했으며,
2026-10-30 macOS ARM64 운영 업데이트 카탈로그에 등록됐다. 설치기는 23,248,683바이트,
SHA-256은 `29001c86383ad7db9a33f5ef7df3ed818fe7cf22ed3099ea2dcba06e28e46d2c`이다.
서버가 해당 객체의 무결성과 서명 URL 범위 다운로드를 확인했다. 실제 업데이트 설치는
별도로 검증해야 한다.

## 2026-10-24 생성 결과

2026-10-24에 생성한 `build/Congregation.pkg`는 버전 1.0.0 / 빌드 1의 Apple Silicon(arm64) 앱을 포함했다. 이는 1.0.1 릴리스의 증거가 아니다.
설치 요구 조건은 macOS 12.0 이상이며 파일 크기는 19,434,089바이트이다.
Developer ID Application·Installer 서명과 신뢰 타임스탬프를 적용했다. Xcode의
로그인 계정으로 PKG 자체의 공증 티켓을 받아 부착했으며 `stapler validate`와
Gatekeeper install 평가에서 `accepted / Notarized Developer ID`를 확인했다.
압축 페이로드의 일반 파일 38개는 서명된 원본과 SHA-256이 일치한다.

최종 체크섬은 `build/Congregation.pkg.sha256`을 따른다. 생성·설치 정책·파일 해시·공증
결과는 `build/installer/verification.json`, 티켓과 Gatekeeper 로그는
`build/installer/xcode/`에 보존한다. 이 결과는 설치 파일 생성·검증의 증거이며 이 Mac의
`/Applications`에 앱을 설치한 기록은 아니다.

제품 검사 12개 항목을 확인했으며, 설치 계약 10개 세부 검사와 Metal·Vulkan의 최종
재배치 실행도 통과했다. 전체 실행의 11개 통과 기록에 보완한 계약·재배치 검사의 최종
통과 기록을 합친 결과이다. 실행 출처는 `docs/NATIVE_VERIFICATION.md`와
`build/installer/verification.json`에 구분하여 기록한다.

## 생성

먼저 `./build.sh local`로 현재 소스를 빌드·검사한다. 이후 다음을 실행한다.

```sh
cmake --build build --target CongregationInstaller
```

또는 빌드가 끝난 정식 앱에 다음 스크립트를 실행할 수 있다.

```sh
python3 -B packaging/macos/create_installer.py --xcode
```

앱은 Developer ID Application 인증서와 hardened runtime·신뢰 타임스탬프로 서명한다.
PKG는 Developer ID Installer 인증서와 신뢰 타임스탬프로 서명한다. 인증서 이름은
`--app-identity`와 `--installer-identity`로 선택할 수 있다. App Store용 샌드박스
entitlements나 Apple Distribution 인증서는 이 직접 배포 경로에 사용하지 않는다.

`--xcode`는 Xcode에 로그인된 개발자 계정과 `xcodebuild -exportArchive`의 Developer ID
업로드를 사용한다. 별도의 notarytool 비밀번호 프로필이 필요하지 않다. 최종 서명 PKG를
임시 제출 앱의 SharedSupport에 넣어 중첩 컨테이너로 제출하고, PKG 자체의 티켓을
받는다. 제출 앱은 배포하지 않는다. 원본 앱은 먼저 ZIP·CRC·파일 해시로 보존하며
성공·실패 모두 원래 서명 바이트로 복구한다. Xcode가 생성한 제출본도 압축 증거만
보관하므로 작업 후 `build/`에는 정식 `.app` 디렉터리 하나만 남는다.

공증 완료 전 업로드 성공을 배포 완료로 취급하지 않는다. 최종 PKG에 대한 티켓 부착,
티켓 검증 및 Gatekeeper의 install 평가가 모두 성공해야 한다. 이미 서명·검증된
`build/Congregation.pkg`만 공증할 때에는 다음을 실행한다.

```sh
python3 -B packaging/macos/xcode_notarization.py
```

키체인 공증 프로필이 있는 자동화 환경에서는 `--xcode` 대신 `--notary-profile <profile>`을 사용한다.
이 옵션은 완성된 PKG를 Apple에 제출하고 Accepted 결과·티켓 부착·Gatekeeper 설치
평가까지 확인한다. 비밀번호와 개인 키는 인수나 저장소에 기록하지 않는다.

서명과 공증은 별개이다. `build/installer/verification.json`의 `gatekeeper_ready`가
true일 때만 서명·공증이 모두 끝난 배포물로 취급한다. 공증 인증을 사용할 수 없는
경우에는 `--xcode`와 `--notary-profile`을 생략하여 서명된 PKG와 명시적인 미공증
상태만 생성할 수 있다. `CongregationInstaller` 타깃은 Xcode 공증 경로를 사용한다.

## 설치와 검증 계약

- 현재 앱을 복사하지 않고 `pkgbuild --component`로 직접 읽는다. 검사도 압축 Payload를
  메모리에서 읽어 별도 `.app` 디렉터리를 만들지 않는다.
- `/Applications`의 기존 번들을 교체하는 upgrade 동작을 사용한다. Qt 시대의 불필요한
  프레임워크가 기존 설치에 남지 않도록 병합형 update를 사용하지 않는다.
- 번들 재탐색을 끄고 같은 식별자·버전 조건을 검증한다. 현재 개발 앱이나 다른 위치의
  앱을 찾아 덮어쓰는 relocation을 허용하지 않는다.
- 실행 파일의 실제 아키텍처와 최소 macOS 버전을 Installer 요구 조건으로 넣는다.
- 번들 런타임의 Qt·외부 개발 경로 의존성을 거부한다. PKG 내부 모든 파일의 SHA-256,
  심볼릭 링크와 실행 권한을 서명된 원본과 대조한다.
- 빌드된 앱의 복사된 리소스에 남은 다운로드 quarantine만 서명 전에 제거한다. SDK
  원본과 사용자 문서는 변경하지 않는다. 압축 페이로드의 AppleDouble 메타데이터는
  대상 경로·형식·범위를 검사하고 quarantine 항목이 포함되면 거부한다.
- 검증된 임시 PKG만 `build/Congregation.pkg`로 교체한다. 이전 결과는 그때까지 보존한다.
- 체크섬은 `build/Congregation.pkg.sha256`, 상세 기록은
  `build/installer/verification.json`에 작성한다.

`Congregation.native_installer_contract`는 cpio 형식·정렬, 잘린 파일, 중복·탈출 경로,
오래된 실행 파일, 누락·추가 파일과 실행 권한, 설치 교체 정책, quarantine 차단과
Xcode 실패 시 원본 복구를 검사한다. `Congregation.bundle_version`은 빌드된 Info.plist의
제품 버전과 빌드 번호가 설정값에 일치하는지 검사한다. 실제 생성 과정은 Apple
도구의 설치 메타데이터와 PKG 서명을 추가 확인한다. 패키지를 생성하는 작업은 이 Mac에
앱을 설치하거나 현재 실행 중인 앱을 재시작하지 않는다.

배포용 hardened runtime은 `DYLD_PRINT_LIBRARIES`를 무시할 수 있다. 재배치 실행 검사는
실행 중 프로세스의 `lsof` 파일 매핑에서 실제 Mach-O를 읽어 앱과 포함된 모든 dylib를
확인한다. 외부 SDK 경로가 없고 필수 번들 이미지가 모두 관측되어야 통과한다. 별도
디버깅 권한이나 런타임 보안 완화는 필요하지 않다.
재배치 실행의 임시 앱과 데이터는 `resources/`의 임시 디렉터리에 두고 검사 후 정리한다.
OS가 매핑한 삭제된 임시 데이터와 보호된 `/private/var/db/`, `/private/var/folders/` 상태·캐시 파일은 코드로
분류하지 않는다. 필수 앱 이미지 누락과 읽을 수 없는 외부 라이브러리는 실패로 유지한다.

공식 참고 자료는 [Apple의 공증 워크플로](https://developer.apple.com/documentation/security/customizing-the-notarization-workflow)와
[Xcode Developer ID 업로드](https://help.apple.com/xcode/mac/current/en.lproj/dev88332a81e.html)이다.
Apple은 중첩 컨테이너에도 별도의 티켓을 생성한다. 이 구현은 최종 PKG에 티켓을
실제로 부착하고 검증한 결과를 완료 기준으로 삼는다.

## 2026-12-12 기존 이름의 증분 전환 후보

`resources/iiSDKBuilder/macos-arm64-name-target.json`은 `iisacc Congregation` 설치 이름, 버전 0.2.3과 번들 빌드 6을 지정하는 릴리스 후보이다. 기본 빌드 계약 0.2.2와 빌드 5는 유지하며, 후보 매니페스트는 별도의 0.2.3 / 6 버전 계약을 사용한다. 패키징과 앱 실행을 끈 iiSDKBuilder 빌드와 전체 빌드, 후보 번들 버전 검사를 통과했다. 번들 식별자와 내부 실행 파일명은 유지한다.

Society가 관리하는 사용자 소유 비공개 폴더에서 기존 `Congregation.app`의 기준 이미지와 서명, 종료 및 잠금을 검증할 수 있을 때 `iiapp1` 증분을 적용한 다음 새 이름으로 원자적으로 옮긴다. 이전 앱은 복구 지점으로 보존하고 같은 이름의 대상은 덮어쓰지 않는다. 공유 `/Applications`의 이전 앱은 구버전이 다른 사용자 세션의 실행을 막는 공용 잠금에 참여하지 않으므로 자동 교체하지 않는다. 실제 이 Mac의 해당 앱은 root 소유 0.2.2이며 변경하지 않았다.

macOS arm64 전체 빌드와 설치기 계약·번들 버전·아이콘 관련 자동 검사 4건이 통과했다. 격리된 이름 이전 시험은 Society와 iiUpdateManager에서 수행했다. 로컬 후보에 타임스탬프 없는 Developer ID 서명을 적용한 뒤 기존 0.2.2와 후보의 코드 서명·번들 식별자·버전을 iiUpdateManager로 확인했다. 실제 설치 앱을 읽기 전용 기준으로 만든 62,316,733바이트 증분은 0.2.3 이미지로 재구성되었고 기준은 재검사에서도 동일했다. 기준 이미지 SHA-256은 `339389f0b5a87407b11464381b107a0bde71e1437ae47787da1f90226dd779b7`, 대상 이미지 SHA-256은 `308ce7f9ce602dd2980f0dca80780716bcfb09618b83eae78c0f8f3acb413031`, 변경분 SHA-256은 `66c429c3b2ba96803d3aa0d4c08998181ff41a120edb4611c618a315766aad14`이다. 이미지와 변경분은 시험 후 정리했으며 복원한 앱 트리의 서명이나 실제 설치는 검증하지 않았다. 공증, 게시와 실제 설치 이전은 수행하지 않았다.

---
수정: Codex (OpenAI Codex) · 2026-12-12 07:55 KST · macOS 설치 이름과 패키징 복구 계약을 갱신한다.

## 작성·변경 기록

- 변경: Codex | 2026-12-12T07:55:52+09:00 | macOS 설치 이름과 패키징 복구 계약을 갱신한다.

---
수정: Codex (GPT-6) · 2026-12-12 08:39 KST · Congregation 이름 전환 후보와 공유 설치 경계 기록

- 변경: Codex | 2026-12-12T08:39:46+09:00 | Congregation 이름 전환 후보와 공유 설치 경계 기록.

---
수정: Codex (GPT-6) · 2026-12-12 08:57 KST · 후보 버전 계약과 서명·실제 기준 이미지 검증 결과 갱신

- 변경: Codex | 2026-12-12T08:57:02+09:00 | 후보 버전 계약과 서명·실제 기준 이미지 검증 결과 갱신.
