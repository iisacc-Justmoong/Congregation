# 글로벌 메뉴: 상세 조작 화면이 필요한 명령의 보류 목록

이 문서는 사용자가 제공한 글로벌 메뉴 목록 중 호출 후 세부 설정, 미리보기, 입력 또는 캔버스 조작을 위한 별도 인터페이스가 필요한 명령을 이번 목표에서 제외하기 위한 기록이다. 여기 적힌 항목은 미구현이며, 메뉴에 이미 표시되어 있다면 실제 기능이 준비될 때까지 비활성 상태를 유지한다. 단순히 기본값을 적용하거나 아무 일도 하지 않는 동작으로 완성된 것처럼 표시하지 않는다.

판단 기준은 데스크톱 Photoshop의 해당 명령 동작이다. 대화상자와 별도 작업 공간뿐 아니라 변형 핸들·메시처럼 결과를 결정하기 위한 상세 캔버스 조작도 포함한다. 일반 파일 선택이나 단순 이름·숫자 입력만 필요한 명령은 자동으로 제외하지 않는다. 반면 즉시 실행되는 명령, 기존 상태의 전환, 단순 탐색 및 상황에 따라 나타나는 저장·폐기 확인은 자동으로 제외하지 않는다. `…` 표시는 단서일 뿐 판정 근거의 전부가 아니다.

아래 목록에 없는 항목이 구현되었다는 뜻은 아니다. 보류는 해당 명령에 필요한 상세 조작 인터페이스와 그 메뉴 연결에 대한 것이며, 다른 즉시 실행 명령의 SDK 계산과 데이터 모델 구현을 면제하지 않는다. 이 기준은 사용자의 별도 지시가 있기 전까지 이번 목표에 적용한다.

## File

`Open As…`의 파일·형식 선택은 상세 설정 화면으로 간주하지 않으며 데스크톱 메뉴에 구현했다. 형식별 별도 상세 가져오기 화면은 각각 판정한다.
`Save a Copy…`의 저장 대상과 형식 선택은 이번 목표에 포함한다. `.iisc`와 지원되는 비네이티브 사본 형식도 구현했다.
- [ ] `Place Linked…` — 파일 선택 후 크기·위치 변형 핸들과 적용·취소 조작.
- [ ] `File Info…` — 메타데이터 열람·편집 화면.
- [ ] `Print…` — 인쇄 미리보기와 출력 설정.

`Print One Copy`는 기존 인쇄 설정을 사용해 즉시 출력하는 명령이므로 위 `Print…` 보류에 포함하지 않는다. `Open Recent`는 최근 항목을 선택하는 메뉴이므로 상세 설정 화면으로 간주하지 않는다.

## Edit

- [ ] `Fade…`, `Fill…`, `Stroke…` — 적용 옵션.
- [ ] `Search` — 검색어 입력과 명령 결과 선택 화면.
- [ ] `Check Spelling…`, `Find and Replace Text…` — 검사·검색·치환 화면.
- [ ] `Content-Aware Fill…`, `Sky Replacement…` — 마스크·미리보기·결과 조정 작업 공간.
- [ ] `Content-Aware Scale`, `Puppet Warp`, `Perspective Warp`, `Free Transform`, `Transform > Scale/Rotate/Skew/Distort/Perspective/Warp` — 핸들·메시와 적용·취소 조작.
- [ ] `Auto-Align Layers…`, `Auto-Blend Layers…` — 정렬·합성 옵션.
- [ ] `Presets > Preset Manager…` — 프리셋의 유형·목록·파일 관리 화면.
- [ ] `Color Settings…`, `Assign Profile…`, `Convert to Profile…` — 색상 및 프로파일 선택.
- [ ] `Keyboard Shortcuts…`, `Menus…`, `Toolbar…` — 명령 구성 화면.

`Define Brush Preset…`, `Define Pattern…`, `Define Custom Shape…`는 단순 이름 입력이므로 보류하지 않는다. Photoshop의 [브러시 프리셋](https://helpx.adobe.com/au/photoshop/desktop/apply-painting-techniques/brushes-presets/create-brush-tip-image.html), [패턴 프리셋](https://helpx.adobe.com/photoshop/desktop/repair-retouch/clean-restore-images/define-an-image-as-a-preset-pattern.html), [사용자 도형](https://helpx.adobe.com/photoshop/desktop/draw-shapes-paths/create-shapes/draw-custom-shapes.html)을 기준으로 한다. `Transform`, `Paste Special`, `Purge`, `Presets`는 하위 명령마다 판정하며 메뉴 전체를 일괄 보류하지 않는다.

## Select


- [ ] `Color Range…`, `Focus Area…` — 선택 범위와 미리보기 설정.
- [ ] `Select and Mask…` — 선택·마스크 조정 작업 공간.
- [ ] `Transform Selection` — 선택 경계의 변형 핸들과 적용·취소 조작.
- [ ] `Load Selection…`, `Save Selection…` — 대상 문서·채널·결합 방법 선택.

`Modify`는 하위 명령마다 판정한다. `All`, `Reselect`, `All Layers`, `Deselect Layers`, `Isolate Layers`, `Grow`, `Similar`, `Subject`, `Sky` 같은 즉시 선택 명령은 이 목록으로 제외하지 않는다. `Find Layers`는 레이어 패널의 이름 필터에 간단한 검색어를 입력하는 명령이므로 이번 범위에 남긴다. 레이어 이름 검색 경로는 구현되어 있으며 다른 검색 조건은 별도 범위이다. [Photoshop 릴리스 노트](https://helpx.adobe.com/photoshop/desktop/whats-new/photoshop-on-desktop-release-notes.html)는 이 명령의 이름 입력 필드를 명시한다.

## View

- [ ] `32-bit Preview Options…` — 미리보기 설정.
- [ ] `Guides > New Guide…`, `Edit Selected Guides…` — 방향·위치·색상과 색상 선택 화면. [Adobe 안내선 편집](https://helpx.adobe.com/photoshop/desktop/use-grids-measurement-guides/alignment-grids-guides/edit-guides.html)
- [ ] `Guides > New Guide Layout…` — 열·행·여백·간격과 미리보기 설정. [Adobe 안내선 레이아웃](https://helpx.adobe.com/ph_fil/photoshop/how-to/align-objects-guides.html)

`Proof Setup`, `Pixel Aspect Ratio`, `Show`, `Snap To`, `Guides`의 즉시 적용 가능한 항목은 계속 대상이다. 사용자 지정 비율의 이름·숫자 입력, 삭제할 비율의 단순 목록 선택, `Reset Pixel Aspect Ratios…`의 보존·교체 선택은 범위에 남긴다. 안내선 생성·편집에 필요한 상세 화면은 별도로 보류한다. [Adobe 비율 설정](https://helpx.adobe.com/photoshop/desktop/add-video-and-animation/create-animation-frames/create-images-for-videos.html)을 기준으로 한다. `100%`, `200%`, 화면 맞춤과 토글 명령도 계속 대상이다.

## Layer

- [ ] `Export As…` — 내보내기 형식과 미리보기 설정.
- [ ] `Layer Content Options…` — 해당 레이어의 내용 설정.
- [ ] `Lock Layers…` — 잠금 속성 선택.
- [ ] `Layer Style`의 Blending Options 및 개별 효과 편집 — 다중 효과·값과 미리보기 설정. 스타일 복사·붙여넣기·지우기 같은 즉시 명령은 제외하지 않는다. [Adobe 레이어 스타일](https://helpx.adobe.com/photoshop/desktop/create-manage-layers/apply-layer-effects/work-with-layer-styles.html)
- [ ] `New Fill Layer`, `New Adjustment Layer` 중 세부 색·그라디언트·보정 값을 조작하는 하위 명령 — 내용·보정 속성 화면. [Adobe 보정 레이어](https://helpx.adobe.com/photoshop/desktop/adjust-color/color-corrections/apply-color-adjustments-with-adjustments-panel.html)

`Layer Style`, `New Fill Layer`, `New Adjustment Layer`는 상세 스타일이나 내용 설정을 여는 하위 명령을 보류한다. `Layer Mask`, `Vector Mask`, `Video Layers`, `Rasterize`, `Arrange`, `Combine Shapes`, `Align`, `Distribute`, `Matting`은 하위 항목별로 판정한다. 예를 들어 즉시 마스크를 추가하거나 레이어를 배치하는 명령은 일괄 제외하지 않는다. `Rename Layer…`의 단순 인라인 이름 편집과 `Quick Export as JPG`의 저장된 설정 사용 경로도 일괄 제외하지 않는다.

## Image

- [ ] `Image Size…`, `Canvas Size…`, `Trim…` — 크기·경계와 여러 옵션 설정.
- [ ] `Apply Image…`, `Calculations…` — 대상과 합성 옵션.
- [ ] `Apply Data Set…`, `Trap…` — 데이터 집합 또는 출력 옵션.
- [ ] `Adjustments > Brightness/Contrast`, `Levels`, `Curves`, `Exposure`, `Vibrance`, `Hue/Saturation`, `Color Balance`, `Black & White`, `Photo Filter`, `Channel Mixer`, `Color Lookup` — 여러 값과 미리보기 설정.
- [ ] `Adjustments > Posterize`, `Threshold`, `Gradient Map`, `Selective Color`, `Shadows/Highlights`, `HDR Toning`, `Match Color`, `Replace Color`, `Variations` — 결과의 매개변수 또는 미리보기 설정.

`Duplicate…`는 이름과 단일 병합 여부만 지정하는 단순 입력이므로 이번 목표에 포함한다. 별도 미저장 문서를 만들며 원본의 내용과 이력을 보존하도록 구현했다. [Photoshop 이미지 복제](https://helpx.adobe.com/id_id/photoshop/using/creating-opening-importing-images.html)를 기준으로 한다. `Mode`, `Adjustments`, `Image Rotation`, `Variables`, `Analysis`는 하위 명령별로 판정한다. `Image Rotation > Arbitrary…`는 단순 각도와 회전 방향 입력이므로 이번 목표에 포함한다. 상세 조정이 필요한 보정은 별도로 판정한다. [Adobe 회전 계약](https://helpx.adobe.com/photoshop/desktop/crop-resize-transform/crop-straighten/rotate-or-flip-entire-images.html)을 기준으로 한다.

## Sequence

원본 목록의 `Sequence`는 Photoshop의 표준 메뉴가 아니므로 명령명과 일반적인 타임라인 편집 동작을 기준으로 잠정 분류한다. Photoshop에서 확인한 동작이라고 주장하지 않는다.

- [ ] `Sequence Settings…`, `Normalize Mix Track…` — 시퀀스·오디오 설정.
- [ ] `Auto Reframe Sequence…`, `Transcribe Sequence…`, `Simplify Sequence…` — 대상과 처리 옵션.
- [ ] `Add Tracks…`, `Delete Tracks…` — 트랙 수·유형·삭제 범위 선택.

`Go to Gap`, `Captions`는 아직 하위 항목이 정의되지 않아 각 명령별로 판정한다. 렌더, 프레임 이동, 즉시 편집, 배율 및 스냅 전환은 이름만으로 일괄 제외하지 않는다.

## Filter

- [ ] `Gaussian Blur` — 반경과 미리보기 설정.
- [ ] `Generative filter` — 생성 지시와 결과 선택.
- [ ] `Filter Gallery…`, `Adaptive Wide Angle…`, `Lens Correction…`, `Liquify…`, `Vanishing Point…`, `Sharpen > Smart Sharpen`, `Sharpen > Unsharp Mask`, `Noise > Reduce Noise`, `Render > Fibers…`, `Lens Flare…`, `Lighting Effects…` — 필터 설정 또는 전용 작업 공간. [Smart Sharpen](https://helpx.adobe.com/photoshop/desktop/effects-filters/smart-filters/sharpen-controls-with-smart-sharpen.html), [Unsharp Mask](https://helpx.adobe.com/nz/photoshop/desktop/effects-filters/smart-filters/sharpen-images-with-unsharp-mask.html), [Reduce Noise](https://helpx.adobe.com/photoshop/desktop/effects-filters/artistic-stylize-filters/reduce-image-noise-and-jpeg-artifacts.html)는 각각 여러 조절값을 제공한다.
- [ ] `Noise > Add Noise`, `Dust & Scratches`, `Median` — 노이즈·반경·임계값 설정.
- [ ] `Blur > Box Blur`, `Gaussian Blur`, `Lens Blur`, `Motion Blur`, `Radial Blur`, `Shape Blur`, `Smart Blur`, `Surface Blur` — 반경·방향·품질 등 상세 설정.
- [ ] `Pixelate > Color Halftone`, `Crystallize`, `Mezzotint`, `Mosaic`, `Pointillize` — 셀·패턴 등의 상세 설정.
- [ ] `Stylize > Diffuse`, `Emboss`, `Extrude`, `Oil Paint`, `Tiles`, `Trace Contour`, `Wind` — 효과 방식·각도·강도 등의 상세 설정.
- [ ] `Video > De-Interlace` — 제거할 필드와 보간 방법 선택.
- [ ] `Blur Gallery > Field Blur`, `Iris Blur`, `Tilt-Shift`, `Path Blur`, `Spin Blur` — 이미지 위 핀·핸들·경로와 미리보기 조작. [Adobe Blur Gallery](https://helpx.adobe.com/photoshop/desktop/effects-filters/blur-sharpen-filters/use-blur-gallery-depth-of-field-effects.html)
- [ ] `Distort > Displace`, `Shear`, `Wave` — 변위 지도·곡선·파형·경계 처리 설정. [Adobe 왜곡 필터](https://helpx.adobe.com/photoshop/desktop/effects-filters/artistic-stylize-filters/apply-distortion-and-stylize-filters.html)
- [ ] `Other > Custom`, `Maximum`, `Minimum`, `Offset` — 커널·반경과 형태·이동 및 경계 처리 설정. [Adobe 사용자 필터](https://helpx.adobe.com/photoshop/desktop/effects-filters/artistic-stylize-filters/create-a-custom-filter.html), [Adobe 기타 필터](https://helpx.adobe.com/in_hi/photoshop/using/filter-effects-reference.html)

`3D`, `Noise`, `Render`, `Video`, `Sharpen`, `Stylize`, `Distort`, `Pixelate`, `Blur`, `Blur Gallery`, `Other`는 각 하위 필터의 상세 설정 필요 여부로 나눈다. 하위 메뉴가 비어 있다는 이유만으로 즉시 적용 가능한 명령을 제외하지 않는다. `Sharpen > Sharpen`, `Sharpen More`, `Sharpen Edges`는 즉시 적용 항목으로 범위에 남긴다. [Adobe 필터 설명](https://helpx.adobe.com/ro/photoshop/using/filter-effects-reference.html)은 `Sharpen Edges`가 양을 지정하지 않는다고 설명한다.

## 3D

- [ ] `Export 3D Layer…` — 형식·치수·장면·텍스처 등 내보내기 속성 설정.
- [ ] `Generate UVs…`, `Paint Falloff…`, `Simplify Mesh…` — 생성·페인팅·단순화 옵션.
- [ ] `Render Document to File…` — 출력 대상과 렌더 설정.
- [ ] `3D Print Settings…`, `3D Print…` — 출력 설정과 3D 인쇄 작업 화면.

`New 3D Layer from File…`은 단순 파일 선택 후 3D 레이어를 가져오므로 이번 목표에 포함하며 아직 미구현이다. [Adobe 예제](https://www.adobe.com/inspire-archive/september2011/articles/article4/index.html)를 기준으로 한다. `Export 3D Layer…`는 [과거 Photoshop 내보내기 속성](https://helpx.adobe.com/archive/en/photoshop/cc/2015/photoshop_reference.pdf#page=35)의 여러 세부 옵션 때문에 보류한다. `Spherical Panorama`, `New Mesh from Layer`, `Paint System`, `Paint on Target Texture`, `Create Painting Overlay`는 하위 항목별로 판정한다. 나머지 명령은 즉시 결과를 낼 수 있는지에 따라 계속 검토한다. Adobe는 Photoshop의 기존 3D 기능을 제거했으므로 현재 버전만으로 과거 3D 메뉴의 세부 동작을 확인할 수 없는 항목은 과거 문서와 앱의 실제 계약을 별도로 확인한다.

## 판단 근거

- [Photoshop 인쇄](https://helpx.adobe.com/photoshop/desktop/print/print-images-from-photoshop.html): `Print…`의 설정 대화상자와 `Print One Copy`의 즉시 출력 구분.
- [Photoshop 변형](https://helpx.adobe.com/photoshop/desktop/crop-resize-transform/resize-adjust-resolution/transform-images-shapes-and-paths.html): Free Transform의 핸들, 옵션 및 적용·취소.
- [Photoshop Puppet Warp](https://helpx.adobe.com/ca/photoshop/desktop/effects-filters/artistic-stylize-filters/distort-specific-image-areas-with-puppet-warp.html): 메시·핀과 옵션을 사용하는 조작.
- [선택 저장·불러오기](https://helpx.adobe.com/photoshop/desktop/create-masks/layer-masks/save-and-load-selections.html): 메뉴 명령에서 문서와 채널 등의 선택이 필요함.
- [레이어 이름 편집](https://helpx.adobe.com/ph_fil/photoshop/using/layers.html): 레이어 패널에서의 단순 인라인 이름 편집.
- [Quick Export](https://helpx.adobe.com/photoshop/desktop/save-and-export/export-files-to-different-formats/export-your-work-using-the-quick-export-as-option.html): 저장된 설정과 조건부 대상 선택.
- [Photoshop의 기존 3D 기능](https://helpx.adobe.com/photoshop/kb/optional-file-format-plugins.html): 현재 제품에서 기존 3D 기능이 제거된 사실.

`Render > Clouds`와 `Difference Clouds`는 상세 조작 화면 없이 적용하는 항목으로 [별도 계약](FILTER_RENDER_CLOUDS.md)에 따라 구현했다.

`View > Snap`은 격자·문서 경계·다른 레이어에 대한 기본 끌기를 제공한다. All은 현재 지원하는 격자·문서 경계·레이어를 선택한다. 안내선·슬라이스는 상세 화면 제외 대상으로 간주하지 않으며 현재 미구현 상태이다. [맞춤 계약](VIEW_SNAP.md)을 따른다.

`Print One Copy`는 기본 프린터의 현재 설정으로 한 부를 제출하며 상세 인쇄 화면은 여전히 보류한다. 지원하지 않는 용지·페이지 설정과 실제 출력 검증 범위는 [인쇄 계약](FILE_PRINT_ONE_COPY.md)을 따른다.

`Define Brush Preset…`은 단순 이름 입력과 실제 사용자 브러시 저장·선택을 구현했다. `Define Pattern…`은 이름 입력과 실제 패턴 저장·적용을 구현했다. [패턴 계약](EDIT_DEFINE_PATTERN.md)을 따른다. `Define Custom Shape…`은 단순 이름 입력, 벡터 저장 및 적용을 구현했다. [사용자 도형 계약](EDIT_DEFINE_CUSTOM_SHAPE.md)을 따른다.

`Edit > Purge > Undo`는 상세 설정 화면이 필요 없는 명령이다. 간단한 확인 후 공유 Undo·Redo 이력을 정리하며 [별도 계약](EDIT_PURGE_UNDO.md)을 따른다. 다른 Purge 하위 명령의 지원 여부는 별도로 확인한다.

`Select > Subject`와 `Select > Sky`는 제품에 포함된 로컬 모델로 현재 프레임의 선택을 계산한다. 입력 범위와 실패·취소 처리는 [선택 계약](SELECT_SUBJECT_SKY.md)을 따른다.

연결한 Adobe 문서는 각 항목의 판정 근거이며, 버전별 조작 화면 차이는 해당 기능을 구현할 때 다시 확인한다.

도형·영상·벡터 마스크 래스터화, 비디오 캐시·클립보드·전체 정리, 매트 제거, 객체별 마스크와 Defringe 및 Paste Special은 즉시 실행 명령으로 구현했다. 마스크를 보존하는 그룹 해제는 이번 범위의 미구현 항목이다.

Equalize는 선택이 없으면 즉시 실행하며 선택이 있으면 선택 영역 또는 전체 이미지 적용만 묻는다. 상세 조작 화면 보류에 포함하지 않는다.

Layer Style의 복사·붙여넣기·지우기는 일반 레이어에 연결했다. 그룹 자체와 다른 창 사이의 스타일 전달은 이번 목표에 남은 미구현 항목이다.

Combine Shapes의 네 불리언 명령은 조건을 만족하는 정적 벡터 레이어에 연결했다. 다른 스타일·관계와 실제 경로로 평탄화하는 Merge Shape Components는 목표에 남은 미구현 항목이다.

Video Layers는 빈 동적 비트맵 레이어 생성, 유한·청크 비트맵 프레임 삽입·복제·삭제 및 비디오·이미지 시퀀스 가져오기를 연결했다. 비디오 원본 레이어의 프레임 편집 및 나머지 명령은 목표에 남은 미구현 항목이다.
