# Congregation: Windows 빌드 및 실행

이 문서는 아래에 명시한 과거 Qt·LVRS 기반 커밋의 Windows 기록이다. 해당 기술과
명령은 과거 상태의 증거이며 현재 LVUI 네이티브 제품의 빌드 지침으로 사용하지 않는다.
현재 플랫폼과 검증 범위는 [빌드 안내](BUILD.md)를 따른다.

Qt Quick와 iiPaintEngine 기반 raster drawing 제품이다.

검증 기록 갱신: `2026-10-19T22:13:55+09:00`. 소스 기준 commit: `773ff7eb0a004feca8d03c24c28f0dd034715192`.

## 현재 검증 상태

실행 미완료이다. 선행 의존성 `iiAcountManager`, `LVRS`, `iiLicenseManager`, `iiUpdateManager`의 검증된 Windows 설치가 준비되지 않아 이번 작업에서는 제품/SDK 구성·빌드·실행을 진행하지 않았다.

## 이 프로젝트의 의존성과 실행 범위

선행 workspace SDK는 다음과 같다. 각각의 Windows 지침에 따라 실행 검증과 설치를 완료한 뒤 진행한다.

- [LVRS](../../../SDK/LVRS/docs/WindowsBuildAndRun.md)
- [iiAcountManager](../../../SDK/iiAcountManager/docs/WindowsBuildAndRun.md)
- [iiFileProvider](../../../SDK/iiFileProvider/docs/WindowsBuildAndRun.md)
- [iiLicenseManager](../../../SDK/iiLicenseManager/docs/WindowsBuildAndRun.md)
- [iiPaintEngine](../../../SDK/iiPaintEngine/docs/WindowsBuildAndRun.md)
- [iiSharedCanvas](../../../SDK/iiSharedCanvas/docs/WindowsBuildAndRun.md)
- [iiUpdateManager](../../../SDK/iiUpdateManager/docs/WindowsBuildAndRun.md)

- Qt Core/Network/Qml/Quick/QuickControls2/Svg/Test, LVRS 및 아래 SDK들이 필요하다.
- 현재 CMake는 iiSharedCanvas 0.11.0 EXACT를 요구한다. 현재 workspace 0.31.1 설치와 일치하지 않는 소스상의 제약이며 이번 실행에서는 선행 SDK 게이트 때문에 configure까지 진행하지 않았다.

프로젝트별 Windows 조건은 다음과 같다.

- 아래 제품 실행 명령은 선행 SDK 설치와 제품 빌드·테스트를 통과한 뒤 사용하는 절차이다. 현재 Windows 제품 실행은 미검증이다.

## 환경 준비

PowerShell에서 이 프로젝트 루트로 이동한 뒤 순서대로 실행한다. workspace 배치는 `Workspace/SDK/<이름>` 또는 `Workspace/Product/<이름>`을 전제로 한다.

검증 도구는 MSVC 19.51 x64, Windows SDK 10.0.28000, CMake 4.4.4, Ninja 1.13.2이다. 개발 shell은 빌드 재현을 위해 Python 3.14.8을 선택하며 시스템 기본 Python 3.15.0과 구분한다.

```powershell
$ErrorActionPreference = 'Stop'
$project = (Get-Location).Path
$workspace = (Resolve-Path -LiteralPath '../..').Path
. (Join-Path $workspace 'Tools/Enter-DevEnvironment.ps1')
Set-Location -LiteralPath $project
$python = (Join-Path $workspace 'Tools/Python314/tools/python.exe').Replace('\', '/')
$toolchain = (Join-Path $workspace 'Tools/vcpkg/scripts/buildsystems/vcpkg.cmake').Replace('\', '/')
$msvcInclude = (Join-Path $workspace 'Tools/WindowsMsvcPrefix.cmake').Replace('\', '/')
$prefix = (Join-Path $env:USERPROFILE '.local/Product/Congregation').Replace('\', '/')
```

`Enter-DevEnvironment.ps1`은 Qt MSVC kit, vcpkg, 설치된 SDK의 검색 경로와 UTF-8 설정을 준비한다. `CMAKE_PREFIX_PATH`의 디렉터리 존재만으로 의존성 검증을 대신하지 않는다. 선행 SDK의 실행 검사와 설치를 먼저 완료해야 한다.

## 구성과 빌드

다음은 선행 의존성을 복구한 뒤 실행할 절차이다. 현재 이 프로젝트에서 성공한 명령이라는 의미는 아니다. 버전 EXACT 요구도 함께 확인한다.

```powershell
$configure = @(
    '-S', '.', '-B', 'build', '-G', 'Ninja'
    '-DCMAKE_BUILD_TYPE=Release'
    '-DCMAKE_C_COMPILER=cl.exe'
    '-DCMAKE_CXX_COMPILER=cl.exe'
    "-DCMAKE_INSTALL_PREFIX=$prefix"
    "-DCMAKE_PREFIX_PATH=$env:CMAKE_PREFIX_PATH"
    "-DCMAKE_TOOLCHAIN_FILE=$toolchain"
    '-DVCPKG_TARGET_TRIPLET=x64-windows'
    "-DCMAKE_PROJECT_INCLUDE=$msvcInclude"
    "-DPython3_EXECUTABLE=$python"
    "-DPython_EXECUTABLE=$python"
    '-DQt6_DIR=C:/Qt/6.8.3/msvc2022_64/lib/cmake/Qt6'
    '-DBUILD_TESTING=ON'
)
& cmake @configure
if ($LASTEXITCODE -ne 0) { throw 'CMake 구성 실패' }
& $python (Join-Path $workspace 'Tools/Configure-WindowsNinja.py') (Join-Path $project 'build')
if ($LASTEXITCODE -ne 0) { throw 'Ninja MSVC 의존성 설정 실패' }
cmake --build build --config Release --parallel 4
if ($LASTEXITCODE -ne 0) { throw '빌드 실패' }
```

모든 생성 파일은 이 프로젝트의 `build/` 아래에 둔다. 기존 캐시가 다른 compiler 또는 generator를 사용한다면 같은 구성 인수에 `--fresh`를 추가하여 다시 구성한다. MSVC 키트와 MinGW 또는 Debug/Release 라이브러리를 혼합하지 않는다.

`WindowsMsvcPrefix.cmake`와 `Configure-WindowsNinja.py`는 MSVC include 출력 언어를 Ninja에 맞추고 UTF-8 실행 manifest를 적용한다. 빌드 병렬도는 4로 제한하며 실행 검사는 직렬로 수행한다.

## 실행과 확인

canvas 문서·PSD 호환성·QML 계약 테스트와 주 앱 시작을 검증하도록 구성한다.

```powershell
$dllDirectories = @(Get-ChildItem -LiteralPath build -Recurse -Filter '*.dll' -File |
    Select-Object -ExpandProperty DirectoryName | Sort-Object -Unique)
$env:PATH = (@($dllDirectories) + @($env:PATH)) -join ';'
$env:QSG_RENDER_LOOP = 'basic'
ctest --test-dir build -C Release --output-on-failure --parallel 1 --no-tests=error
if ($LASTEXITCODE -ne 0) { throw '전체 실행 검사 실패' }
```

현재 선행 의존성이 해결되지 않아 이 빌드의 CTest 목록은 생성되지 않았다. 성공적으로 구성한 뒤 `ctest --test-dir build -N`으로 테스트 등록을 확인한다. 테스트 0개는 실행 성공으로 처리하지 않는다.

전체 테스트가 성공하면 Windows 데스크톱에서 주 앱을 실행한다. offscreen 환경을 앱에 강제로 적용하지 않는다.

```powershell
Remove-Item Env:QT_QPA_PLATFORM -ErrorAction SilentlyContinue
& .\build\Congregation.exe
```

주 창 표시·종료뿐 아니라 제품의 핵심 기능도 실제 데이터와 장치로 확인해야 한다. 현재 문서의 미검증 상태는 이 명령만 제시하여 해소되지 않는다.

## 설치와 배포 범위

위 제품 실행과 전체 테스트를 통과한 뒤 제품 CMake의 설치 규칙을 사용한다. Windows 실행 파일의 설치 위치는 `$prefix/Congregation.exe`이다. 현재 Windows 배포 성공은 미검증이다. Qt 배포 도구만으로 workspace SDK와 제3자 DLL이 모두 포함된다고 가정하지 않는다.

```powershell
cmake --install build --config Release --prefix "$prefix"
if ($LASTEXITCODE -ne 0) { throw '설치 실패' }
```

설치 파일은 `build/install_manifest.txt`와 실제 prefix의 파일을 대조한다. 소비자 실행 시 prefix의 `bin`과 필요한 vcpkg DLL을 검색할 수 있어야 한다.

## 검증 근거

- 빌드 정의: [CMakeLists.txt](../CMakeLists.txt)와 프로젝트 테스트 등록이다.
- 이번 실행 결과: [runtime-verification.json](../../../build/maintenance/20261019-215501-windows-guides/runtime-verification.json)이다.
- 프로젝트별 실행 로그와 JUnit은 같은 검증 디렉터리에 보관한다. 로그의 종료 코드, 실패·skip 목록과 실제 실행 범위를 함께 확인한다.

---

수정: Codex (GPT-6) · 2026-12-13 21:53 KST · 보존된 Windows 기록을 과거 소스에 한정

## 작성·변경 기록
- 변경: Codex | 2026-12-13T21:53:24+09:00 | 보존된 Windows 기록을 과거 소스에 한정.
