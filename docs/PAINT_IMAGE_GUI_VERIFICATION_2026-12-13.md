# Congregation 페인팅·이미지 편집 실행 기록

## 범위와 결과

2026-12-13 07:13–07:23 KST에 macOS에서 Congregation GUI로 요청된 페인팅 및 이미지 편집 절차를 직접 수행하였다. 이 문서는 한 차례의 수동 관찰이며 모든 브러시·파일·운영체제에 대한 호환성 시험이나 자동 회귀 시험을 뜻하지 않는다.

- **페인팅: 수행함.** 색을 고른 뒤 브러시로 선을 그리고 지우개로 일부를 지웠으며, 지우기 동작의 실행 취소와 다시 실행을 화면에서 확인하였다. 결과를 `.iisc`로 저장하였다.
- **이미지 편집: 기본 경로 수행함.** PNG와 JPEG를 각각 열고 다른 이미지를 레이어로 가져왔다. 레이어 추가·삭제·순서 변경·불투명도, 사각 선택에서 마스크 만들기, `Average` 필터, `.iisc` 저장과 닫은 뒤 다시 열기, PNG 내보내기를 확인하였다.
- **PSD 열기: 부분적으로 수행함.** 앱이 만든 단순한 두 래스터 레이어 PSD는 다시 열렸다. 다른 두 PSD는 지원하지 않는 레이어 기능이라는 오류로 열리지 않았다. 따라서 일반적인 PSD 호환성이나 모든 PSD의 왕복을 완료했다고 판정할 수 없다.

## 환경과 입력

- 실행한 앱: `Product/Congregation/build/Congregation.app`, 버전 `0.2.3`, 빌드 `6`; 실행 파일 시각은 2026-12-12 08:54:37 KST이다. 프로젝트 소스 HEAD는 `84319e10f60b1dc13697dde7744b0e67ea4b520f`이지만 이 기존 빌드가 해당 HEAD에서 생성되었는지는 확인하지 않았다. 설치된 `/Applications/Congregation.app`은 시험 대상으로 사용하지 않았다.
- 시스템: macOS 27.2.1 (26B131), arm64. 앱은 로컬 편집 가능·라이선스 미확인의 오프라인 상태를 표시하였다. 온라인 서비스와 다른 플랫폼은 시험하지 않았다.
- PNG 입력: [input.png](../resources/verification/2026-12-13-paint-image/input.png), 640×426 RGB. `resources/figma/mountain-study.png`에서 축소한 검증용 파일이다. SHA-256: `51e67b27eafa9915c6f726fc840bd86ea816de8bc2ed3ce70762245b0d5d32b4`.
- JPEG 입력: [input.jpg](../resources/verification/2026-12-13-paint-image/input.jpg), 640×426 RGB. `resources/figma/coastal-house.png`에서 변환·축소한 검증용 파일이다. SHA-256: `bf066cabd871cee02e049fbbfb1870d01c7a081df197b75c20ed785309a2ec2d`.
- 기존 PSD 입력: [AppIcon.psd](../resources/AppIcon.psd), 1024×1024 RGB. SHA-256: `ca920c3f57c4476dc4d90fc40857b50f23732b49862a2af6d61eec69d18f4200`. 원본을 덮어쓰지 않았다.
- 두 축소 입력은 재현을 위한 로컬 검증 리소스로 보존하였다. 이 프로젝트의 `resources/`는 Git에서 제외되므로 이 기록만 커밋해도 입력 이미지가 함께 배포되는 것은 아니다.

## 페인팅 절차

1. 새 문서를 640×480 흰색 캔버스로 만들었다. 타임라인에 `Paint layer`와 `Background`가 표시되었다.
2. 색상 선택기에서 전경색을 `#D11749FF`로 바꾸고 64px 브러시로 한 획을 그렸다. 캔버스에 붉은 분홍색 획이 나타났다.
3. 64px 지우개로 획을 가로질러 일부를 지웠다. 획 중간에 빈 구간이 생겼다.
4. `⌘Z`로 지우기를 취소하여 선이 복원된 것을 확인하고, `⇧⌘Z`로 다시 실행하여 빈 구간이 재현되는 것을 확인하였다. 이번 확인의 실행 취소·다시 실행 대상은 지우개 동작이다.
5. `Save As`로 [painting.iisc](../../../Society.societycontainer/Files/Congregation-Paint-Image-Verification-20261213/painting.iisc)를 저장하였다. 상태에 저장 완료가 표시되었다.

## 이미지 편집 절차

1. `File > Open…`으로 PNG를 열어 산 이미지와 `input.png` 레이어를 확인하였다. `File > Place Embedded…`로 JPEG를 가져오자 사진이 위에 보이고 `input.jpg`가 별도 레이어로 추가되었다.
2. 별도 문서에서 JPEG도 `Open…`으로 열고 PNG를 `Place Embedded…`로 가져와, 두 형식 각각의 열기와 가져오기 경로를 확인하였다.
3. PNG에 JPEG를 가져온 문서에서 `New layer > Raster layer`로 레이어를 하나 추가하고 삭제 버튼으로 제거하였다. 타임라인에서 행의 추가와 제거를 확인하였다.
4. `input.jpg`를 선택하고 `Layer > Arrange > Send Backward`를 적용하자 PNG가 위에 표시되었다. `Bring to Front`로 JPEG를 다시 위로 옮기자 사진이 나타났다.
5. `Rectangular Marquee`로 캔버스 일부를 드래그하고 `Layer > Layer Mask > Reveal Selection`을 실행하였다. `Layer mask created`가 표시되고 선택 사각형 안에는 위 레이어, 바깥에는 아래 레이어가 보였다. 타임라인에 마스크 표시도 나타났다.
6. `input.jpg`의 불투명도를 100%에서 50%로 낮추었다. 타임라인에 50%가 표시되고 선택 영역의 합성이 변하였다.
7. 위 레이어에 `Filter > Blur > Average`를 적용하였다. `Filter applied`가 표시되고 해당 영역의 표시가 바뀌었다.
8. `Save As`로 [image-edited.iisc](../../../Society.societycontainer/Files/Congregation-Paint-Image-Verification-20261213/image-edited.iisc)를 저장하였다. 문서를 닫은 후 다시 열었을 때 두 레이어, JPEG의 50% 불투명도, 마스크 표시와 필터가 반영된 합성이 화면에 유지되었다. 재열기는 저장된 문서를 닫은 다음 파일 열기 대화상자에서 다시 선택하여 수행하였다.
9. `Export`로 [image-edited.png](../../../Society.societycontainer/Files/Congregation-Paint-Image-Verification-20261213/image-edited.png)를 생성하였다. 앱에 `Exported image-edited.png`가 표시되었다. 파일을 별도로 읽어 640×426 RGBA PNG임을 확인하고, 이미지가 재열린 편집 화면의 합성과 시각적으로 일치함을 확인하였다. 픽셀 단위 동일성은 검사하지 않았다.

## PSD와 관찰된 제약

1. 기존 `resources/AppIcon.psd`를 `Open…`으로 열려고 하였으나 `PSD non-pixel or unknown layer flags are not supported`가 표시되었다. 문서는 열리지 않았고 기존 편집 화면은 유지되었다.
2. 페인팅 문서에서 `File > Save a Copy…`로 [painting-layered.psd](../../../Society.societycontainer/Files/Congregation-Paint-Image-Verification-20261213/painting-layered.psd)를 생성하였다. 앱은 PSD 벡터 레이어가 편집 가능한 PDF Smart Object와 래스터 캐시를 사용한다는 저장 완료 메시지를 표시하였다. 이 파일을 다시 열려고 하자 `PSD layer feature is not supported: PlLd`가 표시되며 실패하였다. 어떤 레이어 구조가 오류의 원인인지는 별도 분석하지 않았다.
3. JPEG를 열고 PNG를 가져온 두 래스터 레이어 문서에서 `Save a Copy…`로 [raster-layered.psd](../../../Society.societycontainer/Files/Congregation-Paint-Image-Verification-20261213/raster-layered.psd)를 생성한 뒤 다시 열었다. `Document opened`가 표시되었고 이미지와 `input.png`, `input.jpg` 두 레이어가 나타났다. 이는 이 파일의 열기 성공이며 다른 PSD 형식의 호환성을 보증하지 않는다.
4. 마스크와 필터가 포함된 이미지 편집 문서를 PSD 사본으로 저장하려고 하자 `PSD export cannot preserve native masks, filters, clipping, Fill or Blend If`가 표시되었다. 이 조합은 PSD로 저장되지 않았으며 `.iisc` 원본과 PNG 결과는 보존되었다.
5. 프로젝트 `resources/` 경로로 `.iisc`를 저장하려 했을 때 `Choose a path inside Society Files`가 표시되었다. 이후 Society 컨테이너의 `Files/Congregation-Paint-Image-Verification-20261213/`에 결과를 저장하였다.
6. 오류 알림이 남은 동안 레이어 클릭과 선택 드래그가 반응하지 않은 사례가 있었고, 알림을 모두 닫은 뒤 같은 종류의 조작이 동작하였다. 한 차례의 관찰이며 원인과 반복 재현성은 확인하지 않았다.

## 산출물과 한계

- 결과 디렉터리: [Congregation-Paint-Image-Verification-20261213](../../../Society.societycontainer/Files/Congregation-Paint-Image-Verification-20261213/). 프로젝트 저장소가 아닌 로컬 Society Files에 있으므로 문서만 공유하면 결과 파일은 함께 전달되지 않는다.
- SHA-256: `painting.iisc`는 `94a1928d4222b0bb9dd0adb65ca9e0acb519ab40742f8fc034592bf603bc12ee`, `image-edited.iisc`는 `2778411eeafb6e6e1d58a7084ede719d8ee076760c9874ea21d7135162f7fc27`, `image-edited.png`는 `cb20934133995bf22d031f6cb96ce02ae4020155eb8cda26ee9645d7a5d5c3a3`이다.
- SHA-256: 열기 실패 사례인 `painting-layered.psd`는 `9f83d34e6bf4d703895cc7fe46871025ffd5edc4246f37aea437817d28c11941`, 열린 `raster-layered.psd`는 `8e0a0eddd8efea96c5d6988a49e543f176ee9b143814135cb017f5f34577a23b`이다. 두 파일은 재현 증거로 보존한다.
- 앱의 미저장 문서와 복구 상태를 보존하기 위해 강제 종료하지 않았다. 결과 폴더의 숨김 `*.iisacc-preview` 동반 파일과 `.iisacc-temporary.lock`은 파일 제공자의 자산·잠금 제어에 사용되므로 임의로 삭제하지 않았다.
- 이 기록은 GUI에서 관찰한 결과이며 소스 수정, 새 빌드, 자동화 테스트, 다른 PSD 작성기의 교차 검증을 포함하지 않는다.

---
작성: Codex (GPT-6) · 2026-12-13 07:26 KST

## 작성·변경 기록

- 작성: Codex | 2026-12-13T07:26:00+09:00 | 페인팅과 이미지 편집의 실제 GUI 절차, 결과 및 PSD 호환성 한계를 기록한다.
