# Congregation 네이티브 빌드와 검증

표준 진입점은 `iisdk-builder build --manifest iiSDKBuilder.json --platform host`이다. 기존 `build.sh`와 `build-windows.ps1`은 호환용 직접 빌드 래퍼로 유지한다. CMake는 도메인별 `App/` 소스와 LVUI에서 생성한 C++23을 빌드한다. Qt5·Qt6 탐색과 Qt 코드 생성은 끈다. 실행 중에는 LVUI 컴파일러, 브라우저, WebView, QML 엔진이 필요하지 않다.

iPadOS의 SDK 교차 빌드·Xcode 개발 서명·연결 기기 설치와 실행은 [IPADOS.md](IPADOS.md)를 따른다. 직접 빌드의 활성 `.app`는 macOS와 iPadOS 모두 같은 `build/Congregation.app`을 사용한다. iiSDKBuilder가 SDK를 조립하는 빌드는 키트별 격리 경로에 앱을 만들며 기존 활성 산출물을 바꾸지 않는다.

## 설치 키트

`CONGREGATION_SDK_PREFIX`는 기본 네이티브 키트를 지정하며 CMake는 그 안의 패키지 디렉터리를 우선 선택한다. 계정 API와 함께 독립 `LVUI::Native`, `LVUI::Color` 및 데스크톱에서는 iiGUI 0.6.1 이상의 `iiGUI::iiGUI`가 필요하다. 모바일은 기존 0.5.0 이상의 계약을 유지한다. 0.5.0은 창 appearance의 글꼴 정책을 포함하는 새 C++ ABI이므로 선택한 LVUI·iiGUI의 생성기, 헤더와 라이브러리를 함께 다시 빌드해 일치시킨다. 각 패키지의 CMake 디렉터리와 `LVUI_HOST_COMPILER`를 별도로 지정할 수 있다. 앱은 Qt와 LVRS 패키지 탐색을 끈다. 앱의 편집·화면 타깃에는 iiGUI ABI 식별자를 컴파일 인수로 전달한다.

개발 중 서로 다른 설치 위치에 있는 호환 SDK를 선택할 때는 `CONGREGATION_LVUI_PREFIX`, `CONGREGATION_IIGUI_PREFIX`, `CONGREGATION_COLOR_MANAGER_PREFIX`, `CONGREGATION_CORE_PREFIX`, `CONGREGATION_DOCUMENT_SESSION_PREFIX`를 설정한다. 각각 LVUI, iiGUI, iiColorManager, iiSDKCore, iiDocumentSession의 **설치 접두 경로**이며 지정한 패키지가 없으면 구성에 실패한다. 명시한 패키지는 집계 키트보다 우선하고, iiGUI 설치본에 포함된 lunasvg·plutovg 패키지도 함께 선택한다. `build.sh`와 `build-windows.ps1`은 이 환경 변수를 CMake에 전달한다. iPad 등 교차 빌드에는 대상용 라이브러리와 별개로 호스트에서 실행되는 일치하는 `LVUI_HOST_COMPILER`가 필요하다. 선택한 설치본은 플랫폼·ABI와 헤더 및 라이브러리 버전이 서로 호환되어야 한다.

Rulers 명령 경로에는 iiCommandRegistry 0.1 이상과 라이선스 고지가 필요하다.
해당 플랫폼에 맞는 설치 패키지를 `iiCommandRegistry_DIR` 또는 일반 CMake 패키지
검색 경로로 지정한다. 작업 공간에서 대상 플랫폼용 소스를 앱과 함께 빌드하려면
`CONGREGATION_COMMAND_REGISTRY_SOURCE`에 iiCommandRegistry 소스 루트를 지정할 수 있다.
iPadOS는 정적 라이브러리를 요구한다. 이 선택은 명령 레지스트리 연결에 한정되며
iiDocumentSession의 문서 메뉴 연결을 의미하지 않는다.

이 설정은 CMake 캐시에 유지되므로 이후 셸에서 환경 변수를 생략해도 이전 선택이 남는다. 선택을 바꿀 때는 새 경로를 지정하고, 집계 키트의 패키지로 돌아갈 때는 해당 `CONGREGATION_*_PREFIX`를 CMake 인수 `-D이름=`으로 비운 뒤 다시 구성한다. 집계 키트에 그 패키지가 없으면 이전 패키지의 `*_DIR` 캐시도 비우거나 새 경로를 지정한다.

데스크톱 앱에는 충돌 후 마지막 로컬 문서를 보존하는 `iiSharedCanvasNative` 0.40.1 계열이
필요하다. 모바일 키트는 현재 0.35.43 계열을 사용하며 해당 충돌 복구 API가 없다.
오래된 키트에는 필요한 API 또는 문서 지원이 없으므로
네이티브 SDK와 소비 키트를 갱신한 뒤 빌드한다. 별도 스테이징한 Society 계정 SDK를 사용해야
한다면 `CONGREGATION_ACCOUNT_MANAGER_PREFIX`로 그 설치 접두 경로를 지정한다.
해당 패키지는 나머지 네이티브 키트와 ABI 및 대상 플랫폼이 호환되어야 한다.

키트의 재구성 순서와 고정된 외부 의존성은 `../../SDK/iiSDKBuilder/docs/congregation-native.md`에 있다. 각 수정 SDK의 네이티브 설치 스크립트는 구성·빌드·검사·설치를 수행한다. iiNetwork는 `install.sh`, 나머지 수정 모듈은 `install-native.sh`를 사용한다. macOS 키트는 모든 실행 의존성을 최소 macOS 12.0으로 빌드한다. OpenSSL과 이미지 코덱은 키트 안의 정적 라이브러리이며 시스템 CURL·XML2를 사용한다. MoltenVK와 필요한 동적 SDK는 앱 번들 안에 수집한다.

비디오 가져오기를 켠 데스크톱 빌드는 iiVisualCodec `Video`와 해당 패키지를 컴파일한 FFmpeg ABI에 맞는 공유 백엔드를 함께 선택해야 한다. FFmpeg는 GPL·nonfree 옵션이 꺼진 LGPL 구성이어야 하며, iiVisualCodec은 맞지 않는 라이선스 구성을 실행 시 거부한다. iiSDKBuilder manifest의 `iiVisualCodec_DIR`과 `CMAKE_PREFIX_PATH`에 같은 대상 플랫폼의 코덱 패키지와 FFmpeg 접두 경로를 명시한다. 이전 CMake 캐시의 `VisualFFmpeg` 검색 결과나 셸의 `PKG_CONFIG_PATH`가 다른 설치본을 우선할 수 있으므로 선택을 바꿀 때 캐시를 갱신하고 실제 라이브러리 경로·버전 및 최소 OS를 확인한다. [iiVisualCodec 패키징 계약](../../SDK/iiVisualCodec/docs/Packaging.md)은 백엔드와 라이선스 자료의 준비 방법을 설명한다.

Figma 색상과 이식된 원본 아이콘은 LVUI 설치본에서 제공한다. 과거
`prepare_legacy_style.py`와 LVRS 호환 패키지는 현재 빌드의 입력이 아니다.
호환 범위와 검사는 [UI 스타일 토큰](UI_STYLE_TOKENS.md)에 설명한다.

## macOS

저장소 루트에서 실행한다.

```bash
./build.sh local
```

기본 호출 `./build.sh`도 같은 로컬 네이티브 빌드와 전체 검사를 수행한다. 빌드 결과는 `build/Congregation.app` 하나이다. 현재 소스의 제품 버전은 0.2.0, 번들 빌드 번호는 4이다. 빌드 위치는 저장소의 `build/`로 제한한다.

2026-12-07 macOS arm64 Release는 iiSDKBuilder에서 호환 SDK 경로를 명시하여 빌드했다.
번들 버전, 설치기 계약, 네이티브 패키지 디렉터리와 비디오 번들 선택 검사 및 엔진·서비스
CTest가 통과했다. 이 결과는 작업 디렉터리의 기존 미커밋 변경을 포함한다. 공증된 설치
패키지와 공개 경로의 검증은 [MACOS_INSTALLER.md](MACOS_INSTALLER.md)에 기록한다.

`tests/release_version.json`은 이번 제품 릴리스의 버전과 번들 빌드 번호를 기록한다.
`Congregation.bundle_version`은 CMake의 버전과 실제 앱의 Info.plist가 모두 이 계약과
일치하는지 확인한다. 다음 제품 릴리스에서는 계약과 프로젝트 버전을 함께 갱신한다.
2026-11-23 macOS arm64 Release 앱을 다시 빌드하고 버전 0.1.1 / 빌드 3, 로컬 임시
서명 및 빌드 계약 검사 5개를 확인했다. 실행 파일의 SHA-256은
`01290ab58233d7e2e44c54b1c3154fa62c867b98b5a4f3fdbf167e1c1683e44b`이다.
CMake가 중복된 PaintEngine 검색 경로를 경고했으나, 번들 라이브러리의 Mach-O UUID가
선택한 설치본과 일치함을 확인했다. 앱 실행·설치·공개 배포 검증은 포함하지 않는다.

같은 날 증분 업데이트 SDK를 연결해 macOS arm64 Release를 다시 빌드했다. 새 결과도
0.1.1 / 빌드 3이며 실행 파일 SHA-256은
`6b652ea3134f999baa87c1f6e196d1a720d3150585f0fc582d00713215b000fc`이다.
로컬 임시 서명과 번들·서비스·의존성 관련 검사 4개를 확인했다. 이 결과는 운영 배포용
서명이나 설치 완료가 아니며, Society의 설치 코디네이터가 아직 없어 업데이트 적용은 차단된다.

```bash
CONGREGATION_SDK_PREFIX=/absolute/path/to/native/prefix ./build.sh local
./build.sh --configure-only
./build.sh --no-tests
ctest --test-dir build --output-on-failure
```

`--no-tests`는 반복 개발을 위한 옵션이며 완료 검증을 대신하지 않는다. 오래된 Qt 빌드 캐시에서 처음 전환할 때에는 기존 `build/CMakeCache.txt`와 `build/CMakeFiles`를 `build/native-migration-backup/` 아래에 보존한 뒤 다시 구성한다. 기존 앱과 사용자 파일을 삭제하거나 다른 위치에 활성 `.app` 복사본을 만들지 않는다.

빌드 후 `cmake/package_native_macos.py`가 실행 파일의 전체 동적 의존성을 따라가며 번들 안으로 수집한다. 명시적으로 링크한 iiSDKCore, iiFileProvider, iiPaintEngine과 공유 라이브러리로 선택한 LVUI, iiSharedCanvas, iiAccountManager, iiUpdateManager, iiCommandRegistry, iiGraphicAdjust, iiJson, iiNetwork의 실제 링크 대상 및 디렉터리도 선택 키트와 함께 허용하고 심볼릭 링크의 실제 위치를 확인한다. 정적 SDK는 별도 바이너리로 수집하지 않는다. Qt·LVRS 설치 이름, 허용된 디렉터리 밖의 비시스템 라이브러리, macOS 12.0보다 높은 최소 OS를 선언한 이미지를 거부한다. `Congregation.native_package_directories`는 금지 이름과 정상 라이브러리 이름을 함께 검사한다. 절대 RPATH를 제거하고 번들 상대 경로로 연결하며 외부 라이선스 고지를 포함한 뒤 로컬 임시 서명을 검증한다. 이는 Developer ID 서명·공증·App Store 배포를 수행한 결과가 아니다.

직접 배포용 `Congregation.pkg`의 Developer ID 서명·설치 대상·페이로드 검증과 공증 절차는 [MACOS_INSTALLER.md](MACOS_INSTALLER.md)를 따른다. `CongregationInstaller` 타깃은 정식 앱에서 직접 패키지를 생성한다.

## 검사 계약

- `Congregation.engine`: Core 루프 소유·차용, 작업 수명, 읽기와 변경의 구분이다.
- `Congregation.services`: 저장 설정, 라이선스 정책, 네이티브 협업·오래된 리비전 거부와 서비스 경계이다.
- `Congregation.artwork`: 정규 IISC 저장·재열기, 레이어·벡터·이미지·텍스트·실행 취소, 이전 문서 이행과 읽기 불변식이다.
- `Congregation.lvui_native_boundary`와 `Congregation.independent_*`: 활성 화면의 Qt·LVRS 경계와 LVUI 화면·입력·모델·색상 동기화를 창 없는 위젯 트리에서 검사한다. `independent_*` 대상은 해당 CMake 옵션과 일치하는 iiGUI 테스트 헤더를 지정하면 켤 수 있다.
- `Congregation.canvas_extras`: `CONGREGATION_TEST_INDEPENDENT_MAIN`과 일치하는 iiGUI 테스트 헤더를 지정하면 실제 위젯 트리에서 격자·선택 경계·Quick Mask의 보조 표시 전환을 창 없이 검사한다.
- `Congregation.canvas_reference`, `Congregation.canvas_setup`: Dreamscapes 원본 289개 프리셋·검색·단위 변환·크기 검증을 검사한다.
- `Congregation.canvas_window_native`, `Congregation.canvas_window_vulkan`: 비모달 New canvas 서브윈도우의 실제 메뉴·텍스트 입력·리사이즈·스크롤·키보드 동작을 검사한다. [상세 계약](NEW_CANVAS_WINDOW.md)을 참고한다.
- `Congregation.standalone_native`, `Congregation.standalone_vulkan`: 실제 네이티브 창에서 편집·한글 텍스트·드롭·색상 선택·새 캔버스·환경설정·프로필·내보내기를 실행하고 GPU 결과를 캡처한다.
- macOS의 `Congregation.bundle_relocation`: 정식 앱을 `build/` 안의 임시 위치로 **이동**하여 빈 작업 디렉터리에서 두 렌더러를 실행한다. 동적 로딩 목록이 시스템 또는 옮긴 번들 안에만 있는지 검사하고 `finally`에서 정식 경로로 복원한다. 임시 `.app` 복사본을 남기지 않는다. macOS의 `/System/Volumes/Preboot/Cryptexes/OS/usr/lib/`와 그 시스템 프레임워크 경로는 운영체제 라이브러리로 인정한다. SDK·Homebrew 등 임의 경로는 이 예외에 포함하지 않는다.

네이티브 테스트 파일과 임시 디렉터리는 `resources/` 아래 빌드별 격리 경로에 둔다. `CONGREGATION_TEST_RESOURCES`로 같은 자원 트리 안의 별도 경로를 지정할 수 있으며, 지정 경로의 상위 디렉터리는 미리 존재해야 한다. 자원 트리 밖을 가리키는 링크는 거부한다. 가능한 경우 `build/native-tests`는 그곳을 가리키는 링크이며, 링크 생성 권한이 없는 환경에서도 테스트는 실제 자원 경로를 사용한다. 번들 재배치 검사의 빌드 출력은 `build/standalone-relocation-*`을 사용한다. 로더 경로 덮어쓰기를 제거한다. 네이티브 UI 검사는 그래픽 세션이 있는 macOS 사용자 환경에서 수행한다. 검사 로그와 최소 OS·의존성·재배치 결과는 `build/`에 남긴다. 확정된 수행 결과는 [NATIVE_VERIFICATION.md](NATIVE_VERIFICATION.md)에 기록한다.

Developer ID hardened runtime으로 서명한 앱의 재배치 검사도 지원한다. 이 경우 제한될 수 있는 dyld 환경변수 진단에 의존하지 않고, 실행 중 `lsof` Mach-O 파일 매핑에서 앱과 모든 번들 dylib를 확인한다. 외부 경로와 관측되지 않은 필수 이미지는 실패이다.

수동 실행은 다음과 같다.

```bash
build/Congregation.app/Contents/MacOS/Congregation
build/Congregation.app/Contents/MacOS/Congregation --renderer vulkan
```

## Windows와 Linux

2026-12-13 Windows x64 MSVC Release에서 현재 제품 버전 0.2.2의 앱과 에이전트를
빌드하였다. 배포 런타임만 사용한 실제 네이티브 자체 검사는 Direct3D 11 창에서
그리기, 취소·실행 취소, 레이어, 저장·재열기, PNG·PSD와 입력 경로를 통과하였다.
자막·에이전트 및 리소스 관련 선택 회귀 7건도 통과하였다. Qt는 사용하지 않았다.
사용자별 MSI를 생성하고 272개 파일을 관리 추출하여 원본과 해시를 대조했으며,
추출된 실행 파일의 네이티브 자체 검사와 바로가기 메타데이터도 확인하였다. 이
설치기는 서명되지 않았고 실제 설치나 공개 배포는 아직 검증하지 않았다.
번들된 FFmpeg의 실제 버전·configure 설정과 대응 소스 자료는 별도로 확인해야 하며,
이 실행 검사는 전체 제품 시험 모음이나 모든 하드웨어의 지원을 보증하지 않는다.

Windows는 네이티브 Windows용 SDK 키트를 준비한 뒤 `build-windows.ps1 -SdkPrefix <prefix>`로 구성·빌드·검사한다. Win32·Direct3D11, 네이티브 입력·IME·클립보드·드롭과 대화상자 소스가 연결되어 있다. DLL 수집·서명·설치 패키지 배포의 실제 검증은 별도이다.

Windows의 `Congregation.services` 검사는 공유 iiSharedCanvas를 선택한 경우 링크한
패키지의 DLL 디렉터리를 상속된 `PATH`보다 먼저 검색한다. `Congregation.windows_canvas_runtime`은
실제로 로드한 DLL이 선택된 파일과 같은지 검사한다. 구버전 동명 DLL이 기존 `PATH`에
앞서 있는 조건에서 수정 전 잘못된 파일을 로드하는 것을 재현했고 수정 후 두 검사가
통과했다. 실행 파일 옆의 다른 DLL이 선택되는 경우 별도 런타임 검사는 이를 거부한다.
이 검사는 제품 설치기나 독립 배포본의 완전성 검증을 대신하지 않는다.
MinGW의 이 검사 실행 파일은 유니코드 진입점으로 링크한다. GCC 13.1에서 한글 경로의
정상 선택과 다른 DLL 거부를 확인했으며 전체 MinGW 제품 빌드는 확인하지 않았다.

Linux는 iiGUI의 Wayland 또는 X11/XInput2·XIM 호스트와 Vulkan, XDG portal/GIO를 사용한다. 선택한 백엔드에 맞는 설치 키트 구조를 준비해 `./build.sh local`을 사용한다. Linux OS 접근성 객체 노출에는 미구현 영역이 남아 있다.

Windows·Linux 빌드와 자동 검사는 각 대상의 SDK 키트와 CMake 도구 모음이 필요하다. macOS의 빌드 결과를 다른 OS의 빌드나 실행 성공으로 간주하지 않는다.

이전 Qt·Developer ID·App Store 배포 절차는 [Legacy/BUILD_QT.md](Legacy/BUILD_QT.md)에 이행 당시 자료로 보존한다. 현재 네이티브 빌드 절차로 사용하지 않는다.

## 네이티브 빌드 자동화

이전 Qt 기반 Windows 배포·대응 소스 워크플로는 `docs/Legacy/Automation/`에 원본으로 보존한다.

`Congregation.native_build_surface`는 활성 CMake·빌드 스크립트·워크플로에 Qt 탐색·설치·배포가 다시 들어오는지 검사한다. `Congregation.native_build_surface_contract`는 Qt 설치/탐색 거부와 정상 비활성화 플래그·이행 기록 허용을 별도의 build/ 내부 fixture로 검증한다.

## 네이티브 전이 의존성 검사 계약

구성 디렉터리의 마지막 단계에서 앱과 네이티브 아트워크 대상의 직접·전이 링크를
검사하므로 검사 파일을 포함한 뒤에 추가된 링크도 포함한다. Qt와
LVRS는 CMake 대상 이름, 직접 지정한 라이브러리·링커 옵션, 가져온 대상의 실제
라이브러리 경로 중 어느 경로로도 도달할 수 없어야 한다. 별칭과 링크 전용 래퍼,
설정별 분기 안에 있는 대상도 검사한다. 사용하지 않는 분기라도 Qt·LVRS 참조를
명시하면 플랫폼별 잠재 의존성으로 거절한다. 존재하는 절대 라이브러리 경로의
심볼릭 링크도 실제 파일까지 해석한다. 실제 LVRS가 아닌 `LVRSCompatible`과
이식 자산의 라이선스 고지는 금지하지 않는다.

`Congregation.native_dependency_guard`는 독립적인 CMake fixture로 금지된 직접·전이
대상, 별칭, 경로, 링크 옵션, 조건식과 정상 이름을 각각 검증한다. 이 검사는 구성 시
관찰할 수 있는 CMake 연결과 표현식에 명시된 대상 이름을 대상으로 한다. 외부
아카이브에 숨은 모든 정적 코드의 출처나 사용자 지정 빌드 스크립트가 실행 중에
만드는 임의의 연결까지 증명하지는 않는다. 실행 결과는
[네이티브 검증 기록](NATIVE_VERIFICATION.md)에 따로 기록한다.

macOS 번들 수집기, 설치 패키지의 원본 번들 검사와 실제 로드 이미지 검사는 공통
이름 정책을 사용한다. Qt와 LVRS 본체뿐 아니라 `LVRSCore`, 네이티브 라이브러리와
플러그인 이름도 거절하고, 독립적인 `LVRSCompatible` 같은 유사 이름은 허용한다.
심볼릭 링크는 실제 파일까지 해석해 검사하며, 설치 원본에서 번들 밖을 가리키는
라이브러리 링크는 거절한다. 이 정책은 검사한 파일·설치 이름에 대한 경계이며 임의
이름으로 숨긴 정적 코드의 출처를 식별하는 기능은 아니다.


웹 계정 변경부터 `build.sh`는 전역 CPATH·CPLUS_INCLUDE_PATH·CMAKE 경로와 dyld 라이브러리 덮어쓰기를 자식 빌드에서 제거한다. 선택한 키트의 새 헤더와 다른 설치본의 이전 라이브러리를 섞지 않기 위함이다. iPad 앱과 SDK 빌더도 같은 경로 오염을 제거한다. SDK를 직접 구성할 때도 이 환경 분리를 적용하고 macOS 배포 목표 12.0을 명시한다.

앱 대상은 선택된 `iiUpdateManagerNative`와 `iiAccountManagerNative` 패키지의 헤더를 다른 SDK 키트에 중복된 이전 헤더보다 먼저 탐색한다. 따라서 해당 패키지의 라이브러리와 같은 버전의 API로 컴파일한다.

네이티브 앱 대상은 선택된 `iiJson::iiJson`, `iiNetwork::iiNetwork`, `iiFileProvider::Native`, `iiVisualCodec::Image` 헤더도 집계 키트의 오래된 동명 헤더보다 먼저 탐색한다. 독립적으로 지정한 구현과 집계 키트의 이전 헤더가 섞여 서로 다른 `Value`, 파일 또는 이미지 타입 선언을 사용하는 것을 방지한다. 앱에서 직접 사용하는 이미지 디코딩·축소 API는 `iiVisualCodec::Image`를 명시적으로 연결하며 동영상 가져오기 옵션과 독립적이다.

macOS 번들 의존성 탐색에는 선택한 `Vulkan::Vulkan` 라이브러리 디렉터리도 포함한다. 이는 여러 SDK 접두 경로를 함께 사용할 때 실제로 링크된 Vulkan 로더를 찾기 위한 범위이며 임의의 다른 접두 경로를 허용하지 않는다.

강모 팁과 전체 획 테이퍼에는 iiPaintEngine의 `iiBrushTools` 패키지 0.1.2 이상이 필요하며, 현재 앱은 실시간 획 미리보기를 위해 iiSharedCanvas Native 0.35.38 이상을 요구한다. 선택한 iiSDK 키트에 BrushTools 구성요소와 일치하는 iiPaintEngine 라이브러리를 함께 설치한다. 개발 중에는 `CONGREGATION_PAINT_ENGINE_PREFIX`와 `CONGREGATION_SHARED_CANVAS_PREFIX`로 각각의 검증된 별도 설치본을 지정할 수 있다. macOS 12를 지원하는 앱에 연결할 SDK도 `CMAKE_OSX_DEPLOYMENT_TARGET=12.0`으로 빌드해야 한다.

자석 올가미 경계 추적에는 iiSharedCanvas Native 0.35.18 이상이 필요하다.

비파괴 사각 자르기의 문서 재구성에는 iiSharedCanvas Native 0.35.19 이상이 필요하다.

원근 자르기에는 Qt 없는 iiGraphicAdjust 0.6.2 이상이 필요하다. 개발용 설치본은
`CONGREGATION_GRAPHIC_ADJUST_PREFIX`로 지정할 수 있다. SDK 설치본은
`share/licenses/iiGraphicAdjust`에 자체 MIT 및 Photocraft·Lightcraft 고지를 제공해야 하며,
macOS와 iPadOS 번들에 이 고지를 포함한다.

`Congregation.ui_style_tokens`는 UI 스타일에 지정된 하드코딩 색상과 크기를 검사한다.
그라디언트 정지점처럼 라벨에 표시하는 16진수 색상값은 사용자 데이터로 취급하며,
스타일 필드나 다른 표현의 하드코딩 색상은 계속 거부한다.


iPadOS 빌더 계약 테스트는 장치 연결이나 서명 없이 실행한다. 임시 입력과
패키지 픽스처는 `resources/`에 두고, CMake 시험 출력은 `build/`에 두며
테스트 종료 시 각각 정리한다.

데스크톱 레이어 이름 검색에는 대상 플랫폼의 `iiTextServices` 0.1과 호환 ICU `uc`·`i18n` 헤더 및 라이브러리가 필요하다. 별도 설치 접두 경로는 `CONGREGATION_TEXT_SERVICES_PREFIX`로 선택하며 필요하면 `ICU_ROOT`와 CMake의 ICU 라이브러리 경로를 대상 키트에 맞게 지정한다. macOS 번들은 선택한 ICU 의존성과 iiTextServices·ICU 라이선스 고지를 수집한다. Windows·Linux 개발 자원 링크는 독립 배포 패키지를 대신하지 않는다.

선택 영역 Border·Smooth는 iiPaintEngine 0.5.6 이상과 iiBrushTools 0.1.2가 필요하고, 데스크톱 사본 저장과 PSD 마스크 및 스마트 오브젝트 캐시 가져오기는 iiSharedCanvas Native 0.53.1 이상이 필요하다. 이미지 코덱 정적 링크 충돌을 방지하려면 iiVisualCodec 0.4.4 이상이 필요하며, 병렬 설치본을 사용할 때 `iiVisualCodec_DIR`을 해당 패키지의 `lib/cmake/iiVisualCodec`로 지정할 수 있다. 각 대상 플랫폼에 맞는 SDK 설치 접두 경로를 `CONGREGATION_PAINT_ENGINE_PREFIX`와 `CONGREGATION_SHARED_CANVAS_PREFIX`로 명시할 수 있다. iiSDKBuilder의 `projectBuildDirectory` 애플리케이션 모드는 기존에 구성된 `build/` 캐시가 필요하므로 새 소스는 대상 키트와 도구체인을 지정해 먼저 CMake로 구성한다. macOS에서는 `build.sh --configure-only`도 사용할 수 있다. 서로 다른 플랫폼의 기존 `build/`를 덮어쓰지 않는다.

프로젝트의 `iiSDKBuilder.json`은 iiSDKCore, iiDocumentSession, iiPrint, iiColorManager를 먼저 빌드하고 선택된 호스트 키트에서 앱을 구성한다. 별도 설치된 iiDocumentSession을 고를 때는 builder manifest의 앱 CMake 캐시에 `CONGREGATION_DOCUMENT_SESSION_PREFIX`를 지정한다. 실사용할 각 데스크톱 키트의 SDK와 도구 모음은 명시적으로 준비한다.

표준 SDK 조립 빌드는 저장소 `build/` 안의 키트별 `app/isolated/build/`를 사용한다. 직접 빌드는 기존 `build/`를 사용하며, 빌드 트리 밖이나 그 밖으로 연결되는 심볼릭 링크는 구성 단계에서 거부한다. iiPrint는 앱에 정적 링크하며 iiColorManager와 LittleCMS2는 대상 플랫폼과 macOS 최소 배포 버전에 맞는 개발 자원으로 준비한다.

데스크톱 배포에 포함하는 QuickJS-NG 고지는 저장소의 실제 소스 라이선스에서 빌드
디렉터리로 복사한다. 패키지에 사용하는 파일이 원본과 동일한지 자동 검사한다.
누락되었던 캔버스 카탈로그는 Git 이력의 원본과 기록된 해시로 복원했다. 자막 기본
정책은 공개된 0.2.1 앱 이미지의 SHA-256 검증 후 해당 리소스의 원본 바이트를 복원했으며,
재생 시간과 글꼴·여백 값을 자막 회귀 검사에서 확인한다.
아이콘 원본과 플랫폼별 산출물은 Git 이력의 매니페스트 및 공개 0.2.1 앱에 포함된
macOS 아이콘의 해시를 대조해 복원한다. 플랫폼 리소스의 해시는 기존 검사로 확인한다.
Illustrator 원본 `.ai` 파일은 플랫폼별 줄바꿈 변환이나 텍스트 병합 없이 원본
바이트를 유지하도록 Git에서 바이너리로 취급한다.
  Figma 콘텐츠 이미지 두 개와 플레이헤드 SVG 두 개도 Git 이력의 해시와 공개 0.2.1
  앱의 바이트를 대조해 복원한다. 자동 검사는 해당 매니페스트와 브러시 이미지 여섯 개를 확인한다.
Windows 컴파일러에서도 자막 픽셀의 부호 있는 값과 부호 없는 값을 구분해 처리하며,
음수와 32비트 범위를 벗어난 값은 에이전트 경계에서 거부한다.

표준 iiSDKBuilder 매니페스트는 브러시 메타데이터용 `iiPresetManager`를 소스에서 정적으로 조립한다. 직접 구성할 때는 해당 CMake 패키지를 명시적으로 제공해야 하며 앱의 공개 브러시 값 계약은 iiPaintEngine에만 의존한다. iiPresetManager의 iisacc Apache 2.0 라이선스는 동일한 문구의 번들 `iiPrint-Apache-2.0.txt` 사본으로 함께 제공한다.

2026-12-13 Windows 변경 병합 후 macOS arm64에서 iiSDKBuilder로 앱과 전체 `all` 빌드 단계를 성공시켰다. 빌더는 `all`을 실행 파일 대상으로 분류하지 못해 그 보고서를 실패로 표시했으며, 실제 `Congregation` 대상을 다시 지정한 검증 보고서는 성공했다. 생성 메뉴·캔버스·자막·저장·라이선스와 번들 버전의 관련 자동 시험 23건이 통과했다. 실제 앱 실행, GUI 조작, 모델 추론과 Windows 실행은 수행하지 않았다.

---
수정: Codex (GPT-6) · 2026-12-13 09:45 KST · 데스크톱 PSD 호환성에 필요한 SDK 버전 갱신

수정: Codex (GPT-6) · 2026-12-13 21:49 KST · Windows 빌드 계약, 맥 SDK 요구 사항과 아이콘 원본 보존 방식 병합

## 작성·변경 기록

- 변경: Codex | 2026-12-13T09:45:03+09:00 | 데스크톱 PSD 호환성에 필요한 SDK 버전 갱신.
- 변경: Codex | 2026-12-13T21:49:14+09:00 | 양쪽 빌드 근거와 SDK 버전 요구 사항을 함께 보존한다.
- 변경: Codex | 2026-12-13T23:34:29+09:00 | Windows 병합 후 macOS 전체 빌드와 자동 시험의 실제 범위를 기록한다.
