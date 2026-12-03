# 글로벌 메뉴: 상세 조작 화면이 필요한 명령의 보류 목록

이 문서는 사용자가 제공한 글로벌 메뉴 목록 중 호출 후 세부 설정, 미리보기, 입력 또는 캔버스 조작을 위한 별도 인터페이스가 필요한 명령을 이번 목표에서 제외하기 위한 기록이다. 여기 적힌 항목은 미구현이며, 메뉴에 이미 표시되어 있다면 실제 기능이 준비될 때까지 비활성 상태를 유지한다. 단순히 기본값을 적용하거나 아무 일도 하지 않는 동작으로 완성된 것처럼 표시하지 않는다.

판단 기준은 데스크톱 Photoshop의 해당 명령 동작이다. 대화상자와 별도 작업 공간뿐 아니라 변형 핸들·메시처럼 결과를 결정하기 위한 상세 캔버스 조작도 포함한다. 파일이나 저장 대상을 직접 선택해야 하는 명령도 여기에 기록한다. 반면 즉시 실행되는 명령, 기존 상태의 전환, 단순 탐색 및 상황에 따라 나타나는 저장·폐기 확인은 자동으로 제외하지 않는다. `…` 표시는 단서일 뿐 판정 근거의 전부가 아니다.

아래 목록에 없는 항목이 구현되었다는 뜻은 아니다. 보류는 해당 명령에 필요한 상세 조작 인터페이스와 그 메뉴 연결에 대한 것이며, 다른 즉시 실행 명령의 SDK 계산과 데이터 모델 구현을 면제하지 않는다. 이 기준은 사용자의 별도 지시가 있기 전까지 이번 목표에 적용한다.

## File

- [ ] `Open As…` — 형식과 파일 선택.
- [ ] `Save a Copy…` — 별도 저장 대상 선택.
- [ ] `Place Linked…` — 연결할 파일 선택.
- [ ] `File Info…` — 메타데이터 열람·편집 화면.
- [ ] `Print…` — 인쇄 미리보기와 출력 설정.

`Print One Copy`는 기존 인쇄 설정을 사용해 즉시 출력하는 명령이므로 위 `Print…` 보류에 포함하지 않는다. `Open Recent`는 최근 항목을 선택하는 메뉴이므로 상세 설정 화면으로 간주하지 않는다.

## Edit

- [ ] `Fade…`, `Fill…`, `Stroke…` — 적용 옵션.
- [ ] `Search` — 검색어 입력과 명령 결과 선택 화면.
- [ ] `Check Spelling…`, `Find and Replace Text…` — 검사·검색·치환 화면.
- [ ] `Content-Aware Fill…`, `Sky Replacement…` — 마스크·미리보기·결과 조정 작업 공간.
- [ ] `Content-Aware Scale`, `Puppet Warp`, `Perspective Warp`, `Free Transform` — 핸들·메시와 적용·취소 조작.
- [ ] `Auto-Align Layers…`, `Auto-Blend Layers…` — 정렬·합성 옵션.
- [ ] `Define Brush Preset…`, `Define Pattern…`, `Define Custom Shape…` — 프리셋 이름과 관련 설정.
- [ ] `Color Settings…`, `Assign Profile…`, `Convert to Profile…` — 색상 및 프로파일 선택.
- [ ] `Keyboard Shortcuts…`, `Menus…`, `Toolbar…` — 명령 구성 화면.

`Transform`, `Paste Special`, `Purge`, `Presets`는 하위 항목이 아직 정의되지 않은 메뉴이다. 각 하위 명령을 정의할 때 같은 기준으로 판정하며, 메뉴 전체를 일괄 보류하지 않는다.

## Select

- [ ] `Find Layers` — 레이어 검색 조건을 입력하는 인터페이스.
- [ ] `Color Range…`, `Focus Area…` — 선택 범위와 미리보기 설정.
- [ ] `Select and Mask…` — 선택·마스크 조정 작업 공간.
- [ ] `Transform Selection` — 선택 경계의 변형 핸들과 적용·취소 조작.
- [ ] `Load Selection…`, `Save Selection…` — 대상 문서·채널·결합 방법 선택.

`Modify`는 하위 명령마다 판정한다. `All`, `Reselect`, `All Layers`, `Deselect Layers`, `Isolate Layers`, `Grow`, `Similar`, `Subject`, `Sky` 같은 즉시 선택 명령은 이 목록으로 제외하지 않는다.

## View

- [ ] `32-bit Preview Options…` — 미리보기 설정.

`Proof Setup`, `Pixel Aspect Ratio`, `Show`, `Snap To`, `Guides`의 즉시 적용 가능한 항목은 계속 대상이다. 이 분류 안에서 사용자 지정 값이나 새 안내선 설정 화면을 여는 하위 항목만 보류한다. `100%`, `200%`, 화면 맞춤과 토글 명령도 계속 대상이다.

## Layer

- [ ] `Export As…` — 내보내기 형식과 미리보기 설정.
- [ ] `Layer Content Options…` — 해당 레이어의 내용 설정.
- [ ] `Lock Layers…` — 잠금 속성 선택.

`Layer Style`, `New Fill Layer`, `New Adjustment Layer`는 상세 스타일이나 내용 설정을 여는 하위 명령을 보류한다. `Layer Mask`, `Vector Mask`, `Video Layers`, `Rasterize`, `Arrange`, `Combine Shapes`, `Align`, `Distribute`, `Matting`은 하위 항목별로 판정한다. 예를 들어 즉시 마스크를 추가하거나 레이어를 배치하는 명령은 일괄 제외하지 않는다. `Rename Layer…`의 단순 인라인 이름 편집과 `Quick Export as JPG`의 저장된 설정 사용 경로도 일괄 제외하지 않는다.

## Image

- [ ] `Image Size…`, `Canvas Size…`, `Trim…` — 크기와 경계 옵션.
- [ ] `Duplicate…`, `Apply Image…`, `Calculations…` — 대상과 합성 옵션.
- [ ] `Apply Data Set…`, `Trap…` — 데이터 집합 또는 출력 옵션.

`Mode`, `Adjustments`, `Image Rotation`, `Variables`, `Analysis`는 하위 명령별로 판정한다. 대화상자가 필요한 보정과 임의 각도 입력은 보류하고, 자동 보정이나 정해진 회전처럼 즉시 실행 가능한 항목은 계속 대상이다.

## Sequence

원본 목록의 `Sequence`는 Photoshop의 표준 메뉴가 아니므로 명령명과 일반적인 타임라인 편집 동작을 기준으로 잠정 분류한다. Photoshop에서 확인한 동작이라고 주장하지 않는다.

- [ ] `Sequence Settings…`, `Normalize Mix Track…` — 시퀀스·오디오 설정.
- [ ] `Auto Reframe Sequence…`, `Transcribe Sequence…`, `Simplify Sequence…` — 대상과 처리 옵션.
- [ ] `Add Tracks…`, `Delete Tracks…` — 트랙 수·유형·삭제 범위 선택.

`Go to Gap`, `Captions`는 아직 하위 항목이 정의되지 않아 각 명령별로 판정한다. 렌더, 프레임 이동, 즉시 편집, 배율 및 스냅 전환은 이름만으로 일괄 제외하지 않는다.

## Filter

- [ ] `Gaussian Blur` — 반경과 미리보기 설정.
- [ ] `Generative filter` — 생성 지시와 결과 선택.
- [ ] `Filter Gallery…`, `Adaptive Wide Angle…`, `Lens Correction…`, `Liquify…`, `Vanishing Point…` — 필터 설정 또는 전용 작업 공간.

`3D`, `Noise`, `Render`, `Video`, `Sharpen`, `Stylize`, `Distort`, `Pixelate`, `Blur`, `Blur Gallery`, `Other`는 각 하위 필터의 상세 설정 필요 여부로 나눈다. 하위 메뉴가 비어 있다는 이유만으로 즉시 적용 가능한 명령을 제외하지 않는다.

## 3D

- [ ] `New 3D Layer from File…`, `Export 3D Layer…` — 파일과 형식 선택.
- [ ] `Generate UVs…`, `Paint Falloff…`, `Simplify Mesh…` — 생성·페인팅·단순화 옵션.
- [ ] `Render Document to File…` — 출력 대상과 렌더 설정.
- [ ] `3D Print Settings…`, `3D Print…` — 출력 설정과 3D 인쇄 작업 화면.

`Spherical Panorama`, `New Mesh from Layer`, `Paint System`, `Paint on Target Texture`, `Create Painting Overlay`는 하위 항목별로 판정한다. 나머지 명령은 즉시 결과를 낼 수 있는지에 따라 계속 검토한다. Adobe는 Photoshop의 기존 3D 기능을 제거했으므로 현재 버전만으로 과거 3D 메뉴의 세부 동작을 확인할 수 없는 항목은 과거 문서와 앱의 실제 계약을 별도로 확인한다.

## 판단 근거

- [Photoshop 인쇄](https://helpx.adobe.com/photoshop/desktop/print/print-images-from-photoshop.html): `Print…`의 설정 대화상자와 `Print One Copy`의 즉시 출력 구분.
- [Photoshop 변형](https://helpx.adobe.com/photoshop/desktop/crop-resize-transform/resize-adjust-resolution/transform-images-shapes-and-paths.html): Free Transform의 핸들, 옵션 및 적용·취소.
- [Photoshop Puppet Warp](https://helpx.adobe.com/ca/photoshop/desktop/effects-filters/artistic-stylize-filters/distort-specific-image-areas-with-puppet-warp.html): 메시·핀과 옵션을 사용하는 조작.
- [선택 저장·불러오기](https://helpx.adobe.com/photoshop/desktop/create-masks/layer-masks/save-and-load-selections.html): 메뉴 명령에서 문서와 채널 등의 선택이 필요함.
- [레이어 이름 편집](https://helpx.adobe.com/ph_fil/photoshop/using/layers.html): 레이어 패널에서의 단순 인라인 이름 편집.
- [Quick Export](https://helpx.adobe.com/photoshop/desktop/save-and-export/export-files-to-different-formats/export-your-work-using-the-quick-export-as-option.html): 저장된 설정과 조건부 대상 선택.
- [Photoshop의 기존 3D 기능](https://helpx.adobe.com/photoshop/kb/optional-file-format-plugins.html): 현재 제품에서 기존 3D 기능이 제거된 사실.
