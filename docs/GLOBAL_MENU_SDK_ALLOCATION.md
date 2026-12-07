# Congregation 글로벌 메뉴의 iiSDK 모듈 배정

기준일: 2026-11-25. [글로벌 메뉴 정의](../App/Application/AppMenu.h)의 현재 작업 트리와 관련 SDK 소스를 정적으로 검토한 배정 제안이다. 앱을 실행하여 메뉴를 조작한 결과는 아니며, 설치된 빌드와 현재 작업 트리는 다를 수 있다.

상세한 대화상자·작업 공간·조작 화면이 필요해 이번 목표에서 제외한 명령은 [별도 보류 목록](GLOBAL_MENU_UI_DEFERRALS.md)을 따른다. 아래 배정은 각 명령의 소유 책임을 설명하며, 보류 항목을 이번 목표에 다시 포함하지 않는다. 현재 Edit 이력 정리, Image 자동 보정·Reveal All 및 Layer의 벡터 마스크·평탄화·병합·CSS·SVG 연결과 제한은 제품 런타임 문서 및 각 명령 계약을 따른다.

2026-11-25 당시 메뉴 정의의 비활성 명령 162개와 빈 하위 메뉴 49개, 합계 211개를 각각 한 번씩 주 담당 모듈에 배정했다. 당시 기존 모듈에는 137개, 신규 제안 모듈에는 74개를 배정했다. Help의 `Help unavailable`은 기능이 아닌 상태 행이므로 211개에 포함하지 않고 별도로 기록한다. 메뉴 항목 뒤의 **†**는 당시 하위 명령 없이 `No commands available`만 있는 분류이다. 분류의 세부 기능은 아직 정의되지 않았으므로 해당 배정은 잠정적이다.

기존 모듈 배정은 당시 소스 존재를 뜻하며, 그 명령의 API나 Congregation 연결이 완성되었다는 뜻은 아니다. 신규 이름은 당시 책임 배정 제안이었으며 이후 소스 현황은 아래 별도 기록을 따른다.

Sequence의 Zoom In·Zoom Out은 현재 Congregation의 타임라인 뷰모델과 기존 확대 슬라이더에 연결한다. 아래 `iiViewport` 배정은 향후 모듈 책임에 대한 제안이며 해당 SDK가 구현되었다는 뜻은 아니다.

Edit의 Toggle Last State는 Congregation의 기존 문서·선택 이력과 iiSharedCanvas의 Quick Mask 이력을 사용한다. 이력 이동은 해당 세션의 상태만 전환하며 별도의 상세 조작 화면을 열지 않는다.

View > Show > Grid와 View > Extras는 기존 캔버스 뷰와 작업 공간 뷰모델을 사용한다. 격자 메뉴와 도구 모음은 같은 개별 표시 상태를 공유하며 Extras는 격자와 선택 경계의 전체 표시만 제어한다. 아래 `iiViewport`는 향후 담당 모듈의 제안이며 해당 SDK가 구현되었다는 뜻은 아니다.

View > Fit Artboard on Screen은 iiSharedCanvas의 레이어 소속과 아트보드 경계를 현재 캔버스 뷰가 화면 좌표로 변환한다. 별도의 `iiViewport` SDK 구현을 뜻하지 않는다.

주 담당 외에도 Congregation이 문서·선택·현재 프레임을 전달하고 명령, 변경 이력, LVUI 뷰모델, 파일 접근과 오류 처리를 연결한다. SDK 간 직접 참조를 새로 추가하지 않고 앱이 독립 인터페이스와 콜백을 조합한다. 파일 생성과 게시는 iiFileProvider를 사용한다. 이 원칙은 기존 구현의 모든 의존성 전환이 완료되었다는 주장이 아니다. [SDK 독립성 지침](../../../SDK/AGENT.md)

## 1. 기존 모듈에 배정한 기능

### iiSharedCanvas

문서·레이어·마스크와 저장할 선택 정보, 변경 이력 및 영상 편집 타임라인 모델을 담당한다. 필요하면 기존 API를 확장한다.

- **File > Place Linked…**
- **File > File Info…**
- **Edit > Toggle Last State**
- **Select > All Layers**
- **Select > Deselect Layers**
- **Select > Find Layers**
- **Select > Isolate Layers**
- **Select > Load Selection…**
- **Select > Save Selection…**
- **View > Pixel Aspect Ratio** †
- **Layer > Copy CSS**
- **Layer > Copy SVG**
- **Layer > Rename Layer…**
- **Layer > Layer Style** †
- **Layer > New Fill Layer** †
- **Layer > New Adjustment Layer** †
- **Layer > Layer Content Options…**
- **Layer > Layer Mask** †
- **Layer > Vector Mask** †
- **Layer > Video Layers** †
- **Layer > Rasterize** †
- **Layer > New Layer-Based Slice**
- **Layer > Group Layers**
- **Layer > Ungroup Layers**
- **Layer > Arrange** †
- **Layer > Combine Shapes** †
- **Layer > Align** †
- **Layer > Distribute** †
- **Layer > Lock Layers…**
- **Layer > Link Layers**
- **Layer > Select Linked Layers**
- **Layer > Merge Layers**
- **Layer > Merge Visible**
- **Layer > Flatten Image**
- **Image > Image Size…**
- **Image > Canvas Size…**
- **Image > Image Rotation** †
- **Image > Crop**
- **Image > Trim…**
- **Image > Reveal All**
- **Image > Duplicate…**
- **Image > Apply Image…**
- **Image > Calculations…**
- **Sequence > Sequence Settings…**
- **Sequence > Match Frame**
- **Sequence > Reverse Match Frame**
- **Sequence > Add Edit**
- **Sequence > Add Edit to All Tracks**
- **Sequence > Trim Edit**
- **Sequence > Extend Selected Edit to Playhead**
- **Sequence > Apply Video Transition**
- **Sequence > Apply Audio Transition**
- **Sequence > Apply Default Transitions to Selection**
- **Sequence > Lift**
- **Sequence > Extract**
- **Sequence > Close Gap**
- **Sequence > Go to Gap** †
- **Sequence > Linked Selection**
- **Sequence > Make Subsequence**
- **Sequence > Simplify Sequence…**
- **Sequence > Add Tracks…**
- **Sequence > Delete Tracks…**
- **Sequence > Captions** †
- **Sequence > Selection Follows Playhead**
- **Sequence > Show Through Edits**

### iiPaintEngine

비트맵 선택·변형·획·채우기와 브러시 프리셋의 계산을 담당한다.

- **Edit > Fade…**
- **Edit > Cut**
- **Edit > Paste Special** †
- **Edit > Clear**
- **Edit > Fill…**
- **Edit > Stroke…**
- **Edit > Free Transform**
- **Edit > Transform** †
- **Edit > Define Brush Preset…**
- **Select > All**
- **Select > Reselect**
- **Select > Select and Mask…**
- **Select > Modify** †
- **Select > Grow**
- **Select > Similar**
- **Select > Transform Selection**

### iiGraphicAdjust

이미지 조정·효과와 변형 알고리즘을 담당한다. 일부 명령은 새 알고리즘이나 앱 연결이 필요하다.

- **Edit > Content-Aware Fill…**
- **Edit > Content-Aware Scale**
- **Edit > Puppet Warp**
- **Edit > Perspective Warp**
- **Edit > Auto-Align Layers…**
- **Edit > Auto-Blend Layers…**
- **Edit > Sky Replacement…**
- **Select > Color Range…**
- **View > 32-bit Preview Options…**
- **Layer > Matting** †
- **Image > Adjustments** †
- **Image > Auto Tone**
- **Image > Auto Contrast**
- **Image > Auto Color**
- **Image > Analysis** †
- **Filter > Gaussian Blur**
- **Filter > Filter Gallery…**
- **Filter > Adaptive Wide Angle…**
- **Filter > Lens Correction…**
- **Filter > Liquify…**
- **Filter > Vanishing Point…**
- **Filter > Noise** †
- **Filter > Render** †
- **Filter > Video** †
- **Filter > Sharpen** †
- **Filter > Stylize** †
- **Filter > Distort** †
- **Filter > Pixelate** †
- **Filter > Blur** †
- **Filter > Blur Gallery** †
- **Filter > Other** †

### iiColorManager

문서 색상 모드, 프로파일·교정 설정과 색상 관리 계약을 담당한다. 임의의 ICC 프로파일 변환과 교정은 현재 제공 범위에 맞춰 확장해야 한다.

- **Edit > Color Settings…**
- **Edit > Assign Profile…**
- **Edit > Convert to Profile…**
- **View > Proof Setup** †
- **View > Proof Colors**
- **View > Gamut Warning**
- **Image > Mode** †

### iiVisualCodec

이미지·영상·Vision·공간 영상·3D 자산 및 CAD의 해당 구성요소를 담당한다. 기능별 모델, 알고리즘, 플랫폼 지원은 별도 확인이 필요하다.

- **File > Import** †
- **Select > Focus Area…** — `iiVisualCodec::OpenCV`
- **Select > Subject** — `iiVisualCodec::Vision`
- **Select > Sky** — `iiVisualCodec::Vision`
- **Select > New 3D Extrusion** — `iiVisualCodec::CAD`
- **Layer > Quick Export as JPG** — `iiVisualCodec::Image`
- **Layer > Export As…** — `iiVisualCodec::Image`
- **Layer > Mask All Objects** — `iiVisualCodec::Vision`
- **Sequence > Auto Reframe Sequence…** — `iiVisualCodec::Vision`
- **3D > New 3D Layer from File…** — `iiVisualCodec::Asset3D`
- **3D > Export 3D Layer…** — `iiVisualCodec::Asset3D`
- **3D > Spherical Panorama** † — `iiVisualCodec::Spatial`
- **3D > New 3D Extrusion from Selected Layer** — `iiVisualCodec::CAD`
- **3D > New 3D Extrusion from Selected Path** — `iiVisualCodec::CAD`
- **3D > New 3D Extrusion from Current Selection** — `iiVisualCodec::CAD`

### iiResource

정리할 자원의 식별과 계약을 담당한다. 실제 캐시 삭제는 자원을 소유한 모듈이 수행한다.

- **Edit > Purge** †

### iiNetwork

콘텐츠 다운로드의 네트워크 전송을 담당한다. 저장은 앱이 iiFileProvider와 연결한다.

- **3D > Download Content…**

### iiLocalDiffusion

사용자가 선택한 지원 백엔드를 통한 생성형 이미지 처리 인터페이스를 담당한다.

- **Filter > Generative filter**

### 활성화되어 있지만 불완전한 메뉴 경로

아래 항목은 위의 211개 비활성 명령·빈 하위 메뉴와 별도로 관리한다. 기능을 실제 수정할 때에는 주 담당 SDK뿐 아니라 Congregation의 연결도 함께 확인해야 한다.

- **iiSharedCanvas · iiGUI — Edit > Copy / Copy Merged:** 현재는 동일한 액션으로 연결되어 선택 영역과 선택 레이어를 사용하지 않고 프레임 0의 합성 이미지를 복사한다. 현재 프레임과 복사 대상을 구분해 생성하고 클립보드로 전달하도록 배정한다. [명령 연결](../App/Application/AppMenu.h) · [복사 처리](../App/Application/Application.cpp)
- **iiGUI — Edit > Undo / Redo / Copy / Copy Merged / Paste:** 텍스트 입력 위젯이 포커스를 유지한 채 메뉴 명령이 전달되면 현재 처리기는 명령을 텍스트 입력으로 전달하지 않고 반환한다. 앱이 입력 대상과 캔버스 대상을 구분하고 iiGUI가 해당 입력 대상으로 전달하는 경계를 담당한다. 키보드 입력 경로와 구분한다. [명령 처리](../App/Application/Application.cpp)
- **iiSharedCanvas · iiVisualCodec — File > Export > Export…:** 현재 비트맵 내보내기는 프레임 0을 사용한다. Congregation이 현재 프레임을 지정하고 렌더와 인코딩을 연결하도록 배정한다. [내보내기 구현](../App/Canvas/Artwork.cpp)
- **iiGUI · iiFileProvider — iPad의 File > Save As… 및 첫 Save:** 현재 명시적 파일명 저장 경로가 중단된다. 파일 선택과 저장 연결을 배정한다. 이미 저장 가능한 경로가 있는 Save는 별도 경로이다. [파일 대화상자 처리](../App/Application/Application.cpp)
- **iiGUI · iiVisualCodec — iPad의 File > Export > Export…:** 현재 폴더 선택 뒤 `Canvas.png`라는 고정 이름을 사용한다. 파일명과 형식 선택 및 선택한 형식의 인코딩을 배정한다. [앱의 기본 파일명](../App/Application/Application.cpp) · [UIKit 파일 선택기](../../../SDK/iiGUI/src/Platform/HostIOS.mm)
- **iiGUI — iPad·Android의 View > Screen Mode > Presentation 및 Window > Presentation:** 현재 앱은 상태를 변경한 뒤 호스트 전체 화면 전환을 요청하나, 해당 호스트는 전환을 지원하지 않는다. 앱이 플랫폼의 지원 범위에 따라 UI 상태와 창 동작을 조합하도록 배정한다. [앱 명령](../App/Application/Application.cpp) · [iPad 호스트](../../../SDK/iiGUI/src/Platform/HostIOS.mm) · [Android 호스트](../../../SDK/iiGUI/src/Platform/HostAndroid.cpp)
- **iiGUI · iiFileProvider — Android의 New document…, Add canvas…, Open…, Save As…, 첫 Save, Export…, Place Embedded…, Image > Place image…, Edit > Preferences > Preferences…:** 현재 Android 호스트의 보조 창과 문서 선택기가 미지원이므로 이 경로를 완료할 수 없다. 플랫폼 화면·선택기와 파일 처리를 배정한다. 앱은 필요에 맞게 화면을 연결한다. [Android 호스트](../../../SDK/iiGUI/src/Platform/HostAndroid.cpp) · [앱의 창과 파일 연결](../App/Application/Application.cpp)

## 2. 신규 제안 모듈에 배정한 기능

아래는 2026-11-25 작업 공간에서 해당 이름의 모듈을 확인하지 못해 새로 제안한 책임이다. 현재 소스와 설치·검증 상태는 날짜가 붙은 후속 기록을 따른다.

2026-12-03 현재 위 문장은 2026-11-25의 배정 당시 상태이다. 이후
`iiCommandRegistry`와 `iiDocumentSession` 소스가 추가되었다. Congregation의 Rulers
메뉴와 단축키는 앱이 소유한 같은 명령 ID와 편집기 대상을 명령 레지스트리로
해결한다. 문서 세션의 Close All,
Close Others, Save a Copy, Revert는 독립 SDK 계약으로 구현되었다. 앱의 Revert는
기존 Artwork 경로로 연결되었고 Save a Copy는 `.iisc`와 지원되는 래스터·PSD 사본을 앱 메뉴와 에이전트에 연결했다. 나머지 세션 명령은 계속 구현해야 한다.

같은 날 `Select > All / Reselect`와 `View > 100% / 200%`는 기존 캔버스 선택·배율
경로에 연결했다. Reselect의 이전 선택은 문서 수명과 캔버스 경계에 묶고 희소 마스크를
공유한다. X11·Wayland에서는 시스템 메뉴 서비스의 유무와 무관하게 창 안의 공통
LVUI 메뉴를 표시한다. 이 연결은 나머지 미구현 명령이나 새로 제안한 iiViewport가
완성되었다는 뜻이 아니다. 플랫폼별 빌드·실제 동작 검증은 별도로 기록한다.

### iiDocumentSession

열린 문서 집합, 최근 문서와 저장·닫기 절차의 공통 계약을 담당한다.
현재 계약과 실패·취소 처리는 [iiDocumentSession](../../../SDK/iiDocumentSession/docs/Contract.md)을 따른다.

- **File > Open As…**
- **File > Open Recent** †
- **File > Close**
- **File > Close All**
- **File > Close Others**
- **File > Save a Copy…**
- **File > Revert**

### iiAutomation

명령 시퀀스, 일괄 실행과 교체 가능한 스크립트 실행 인터페이스를 담당한다.

- **File > Automate** †
- **File > Scripts** †

### iiPrint

2D 인쇄 설정, 출력 작업과 인쇄 준비를 담당한다.

- **File > Print…**
- **File > Print One Copy**
- **Image > Trap…**

### iiCommandRegistry

명령 검색, 단축키와 메뉴·도구 모음 구성을 담당한다.
현재 계약과 Rulers의 실제 앱 어댑터는 [iiCommandRegistry](../../../SDK/iiCommandRegistry/docs/Contract.md)와
[Rulers 연결](../App/Application/RulerCommands.cpp)을 따른다. 텍스트 검색과 렌더링은 포함하지 않는다.

- **Edit > Search** — 명령 검색으로 잠정 해석; 문서 텍스트 검색은 iiTextServices에 배정
- **Edit > Keyboard Shortcuts…**
- **Edit > Menus…**
- **Edit > Toolbar…**

### iiTextServices

맞춤법 검사와 텍스트 검색·치환을 담당한다.

- **Edit > Check Spelling…**
- **Edit > Find and Replace Text…**

### iiPresetManager

종류에 종속되지 않는 프리셋 식별, 분류와 버전 관리를 담당한다.

- **Edit > Define Pattern…**
- **Edit > Define Custom Shape…**
- **Edit > Presets** †

### iiViewport

캔버스·타임라인의 좌표 변환, 배율, 표시 범위와 스냅 계산을 담당한다.

- **View > Pixel Aspect Ratio Correction**
- **View > Fit Layer on Screen**
- **View > Fit Artboard on Screen**
- **View > 100%**
- **View > 200%**
- **View > Print Size**
- **View > Actual Size**
- **View > Flip Horizontal**
- **View > Pattern Preview**
- **View > Extras**
- **View > Show** †
- **View > Snap**
- **View > Snap To** †
- **View > Guides** †
- **View > Lock Slices**
- **View > Clear Slices**
- **Sequence > Zoom In**
- **Sequence > Zoom Out**
- **Sequence > Snap in Timeline**

### iiDocumentVariables

문서 변수, 데이터 집합과 반복 출력용 값 결합을 담당한다.

- **Image > Variables** †
- **Image > Apply Data Set…**

### iiTimelineRender

시퀀스의 범위별 렌더 작업과 렌더 결과 관리를 담당한다.

- **Sequence > Render Effects in Work Area**
- **Sequence > Render Entire Work Area**
- **Sequence > Render Selection**
- **Sequence > Delete Render Files**
- **Sequence > Delete Work Area Render Files**

### iiAudioProcessing

오디오 믹싱, 전환 처리와 정규화를 담당한다.

- **Sequence > Render Audio**
- **Sequence > Normalize Mix Track…**

### iiSpeechRecognition

교체 가능한 음성 인식 백엔드와 시간 정보가 있는 전사 결과를 담당한다.

- **Sequence > Transcribe Sequence…**

### ii3DScene

장면 객체, 계층, 배치와 표면 페인팅 대상을 담당한다.

- **3D > Merge 3D Layers**
- **3D > Group Objects**
- **3D > Group All Objects in Scene**
- **3D > Move Objects to Ground Plane**
- **3D > Pack Objects on Ground Plane**
- **3D > New Tiled Painting from Layer**
- **3D > Paint Falloff…**
- **3D > Paint System** †
- **3D > Paint on Target Texture** †
- **3D > Select Paintable Areas**
- **3D > Create Painting Overlay** †
- **3D > Sketch with Current Brush**

### iiMeshProcessing

메시 생성·편집, UV, 단면과 단순화를 담당한다.

- **3D > New Mesh from Layer** †
- **3D > Generate UVs…**
- **3D > Split Extrusion**
- **3D > Apply Cross Section to Scene**
- **3D > Unify Scene for 3D Printing**
- **3D > Simplify Mesh…**
- **3D > Make Work Path from 3D Layer**

### ii3DRender

장면 렌더링과 렌더 결과 생성을 담당한다.

- **Filter > 3D** †
- **3D > Render 3D Layer**
- **3D > Render Document to File…**

### ii3DPrinting

3D 인쇄 설정, 출력 데이터 준비와 장치 전달을 담당한다.

- **3D > 3D Print Settings…**
- **3D > 3D Print…**

### iiHelp

문맥별 도움말 문서의 탐색과 연결을 담당한다. 실제 도움말 내용은 Congregation이 제공한다.

- **Help > 도움말** — 현재는 `Help unavailable` 상태 행만 있으며 세부 명령은 없다.

## 관련 근거와 확인 범위

- [Congregation 글로벌 메뉴 표시 계약](GlobalApplicationToolbar.md)
- [iiSharedCanvas의 영상 편집 타임라인](../../../SDK/iiSharedCanvas/README.md): `TimelineProject`와 문서 소유 미디어는 `.iisc`에 저장할 수 있다. 모델은 시퀀스 렌더러나 오디오 믹서가 아니다.
- [iiGraphicAdjust의 필터·변형 범위](../../../SDK/iiGraphicAdjust/README.md): 기존 계산 기반의 재사용 가능 범위를 확인한다.
- [iiVisualCodec의 구성요소](../../../SDK/iiVisualCodec/README.md): Image, Video, Vision, OpenCV, Geometry, Asset3D, CAD 등의 분리를 확인한다.
- [iiColorManager의 현재 색상 관리 범위](../../../SDK/iiColorManager/README.md): 임의 문서·ICC 프로파일 변환 전체가 이미 지원된다고 전제하지 않는다.
- [iiPaintEngine 브러시 구성요소](../../../SDK/iiPaintEngine/README.md): `iiBrushTools`는 별도 신규 모듈 대신 `iiPaintEngine::BrushTools`와 기존 호환 패키지를 기준으로 한다.
- [레이어 마스크 작업 계약](MASK_WORKFLOW.md): Layer > Layer Mask의 마스크 생성·적용·삭제·활성화는 제품 메뉴에 연결되어 있다.
- 생성형 기능은 폐기된 ONNX 및 ONNX Runtime을 다시 도입하지 않고 지원 중인 백엔드와 명시적으로 제공된 모델을 사용하도록 설계한다.

2026-12-04 현재 당시 별표로 제안된 모듈 중 `ii3DPrinting`, `ii3DRender`, `ii3DScene`, `iiAudioProcessing`, `iiAutomation`, `iiCommandRegistry`, `iiDocumentSession`, `iiDocumentVariables`, `iiPresetManager`, `iiPrint`, `iiSpeechRecognition`, `iiTextServices`, `iiTimelineRender`의 SDK 소스와 CMake 프로젝트가 존재한다. `iiHelp`, `iiMeshProcessing`, `iiViewport`는 같은 위치에서 프로젝트를 확인하지 못했다. 소스의 존재만으로 설치, 플랫폼별 검증 또는 Congregation 메뉴 연결을 뜻하지 않는다.

`Select > Isolate Layers`는 선택된 시각 레이어와 그룹의 자손 및 필요한 상위 그룹을 목록에 표시한다. Shift 및 Control/Command로 레이어와 그룹 행을 선택한다.

`Select > Deselect Layers`는 선택 집합과 활성 레이어 및 마스크 편집 대상을 해제한다. 문서나 픽셀 선택은 변경하지 않는다.

`Select > Find Layers`의 데스크톱 이름 검색은 `iiTextServices`와 타임라인 목록 투영을 사용한다. 색상·종류·효과 등의 다른 검색 조건은 구현하지 않았다.

`View > Show > Selection Edges`는 기존 캔버스 선택 오버레이와 창별 표시 상태를 사용하며 선택 마스크와 문서 이력을 바꾸지 않는다.

`Select > All Layers`의 선택 집합은 문서 세션 상태이고, 일괄 정렬·이동·병합은 `iiSharedCanvas`의 문서 편집과 트랜잭션 검증을 사용한다. 지원하지 않는 다중 대상 명령은 거부한다.

Congregation의 고정 `Edit > Transform`은 앱의 경계 계획과 `iiSharedCanvas` 문서 트랜잭션을 사용한다. 선택 픽셀·마스크·전체 레이어 경로와 미지원 대상은 제품 계약에 기록하며 상세 조작 변형은 별도 보류한다.

`View > Flip Horizontal`의 현재 창별 뷰 상태, 캔버스 렌더·입력 연결과 독립 에이전트 상태는 Congregation에서 구현했다. 별도 `iiViewport` 모듈은 제안된 배정이며 이를 이미 구현된 SDK로 간주하지 않는다.

`File > Open Recent`는 최근에 성공적으로 연 파일을 순서가 있는 하위 메뉴에 표시한다. 기존 문서는 미저장 내용을 보존해 활성화하고 새 파일은 독립 세션으로 연다. 최근 목록의 저장·복구와 누락 파일·열기 실패는 명시적으로 처리한다. [Adobe의 최근 파일 열기](https://helpx.adobe.com/photoshop/desktop/create-open-import-images/import-files/open-and-import-files-in-photoshop.html).

`Layer > Layer Mask > Apply`는 Congregation의 문서 편집 경계와 메뉴·독립 에이전트에 연결됐다. 정적·애니메이션 비트맵 및 비활성·페더 마스크의 검사 범위와 다른 입력의 제한은 [마스크 명령 계약](LAYER_MASK_COMMANDS.md)을 따른다.

`View > Pixel Aspect Ratio`와 `Pixel Aspect Ratio Correction`의 계약: 미리 정의된 비율을 선택하면 문서의 양의 유리수 픽셀 종횡비만 실행 취소 가능한 문서 변경으로 기록하며 원본 픽셀은 재배열하지 않는다. 보정 전환은 창별 표시 상태로서 가로 표시 배율, 입력의 역변환, 맞춤·줌·반전과 오버레이를 함께 적용하고 문서나 이력을 변경하지 않는다. 비정방 픽셀 문서의 초기 보정은 켠다. 사용자 정의와 삭제는 단순 입력·선택이므로 범위에 포함한다. Congregation은 기본 프리셋과 사용자 정의·삭제·초기화, 표시 보정, 메뉴 및 독립 에이전트 경로를 연결했다. 자석 올가미의 두 축 보정은 남아 있다. iiSharedCanvas는 비율 메타데이터와 표시 크기 계산을 제공한다. [Adobe 비디오 픽셀 비율](https://helpx.adobe.com/photoshop/desktop/add-video-and-animation/create-animation-frames/create-images-for-videos.html).

`Layer > Layer Mask > From Transparency`의 정적 비트맵 경로는 Congregation의 문서 편집·메뉴 및 독립 에이전트에 구현했다. 범용 애니메이션 및 효과가 있는 레이어의 변환은 계속 남아 있다.

픽셀 종횡비의 기본 프리셋 명세는 Square `1/1`, D1/DV NTSC `10/11`, D1/DV PAL `768/702`, D1/DV NTSC Widescreen `40/33`, HDV `4/3`, D1/DV PAL Widescreen `1024/702`, Anamorphic `2/1`, DVCPRO HD 1080 `3/2`이다. 메뉴 표시 소수는 반올림하되 문서에는 정확한 유리수를 저장한다. 동등한 기약·비기약 분수는 같은 메뉴 선택으로 판정한다. [Adobe Premiere SDK의 방송 비율 명세](https://ioconsolerykerprodcdn.azureedge.net/static/installers/pr/plugin_sdk/cc_2019/doc/Premiere_SDK_Guide.pdf#page=61)를 참고한다. 프리셋 초기화는 비율 메타데이터를 수정하지 않고 기본 목록 복구 및 사용자 프리셋 보존·제거 선택을 다룬다.

`Layer > Link Layers`와 `Select Linked Layers`는 시각 레이어와 그룹의 문서 저장 연결, 전이적 선택, 이동과 고정 회전·반전을 지원한다. 그룹 마스크와 숨겨진 자손도 함께 변환하며 연결 편집은 실행 취소할 수 있다. 다중 대상 대화형 크기·회전은 상세 조작 화면 보류 대상이다. 상세 계약은 [레이어 연결](LAYER_LINK_COMMANDS.md)을 따른다. [Adobe의 연결 및 선택 계약](https://helpx.adobe.com/photoshop/desktop/create-manage-layers/transform-manipulate-layers/link-and-unlink-layers.html).

`Layer > Align`의 여섯 방향과 `Distribute`의 여덟 방향은 iiSharedCanvas 계산을 재사용한다. 선택한 각 그룹은 자손과 마스크를 보존하는 하나의 대상으로 계산하며 레이어와 함께 정렬·분포할 수 있다. 경계 근사와 상충하는 연결 이동은 [제품 계약](LAYER_ALIGNMENT.md)을 따른다.

2026-12-04 즉시 적용 가능한 선명하게 세 종류와 기본 Blur·Noise·Pixelate·Stylize·Video 필터 일부를 iiGraphicAdjust 계산과 iiSharedCanvas 이력에 연결했다. 지원되는 명령과 데이터 제약은 [필터 계약](FILTER_IMMEDIATE.md)을 따른다.

2026-12-04 선택 레이어와 그룹의 JPG 빠른 내보내기를 렌더링, 파일 제공자 및 iiSharedCanvas의 이미지 인코딩에 연결했다. 지원 범위와 손실은 [빠른 내보내기 계약](LAYER_QUICK_EXPORT_JPG.md)에 기록한다.

2026-12-05 `iiDocumentSession` 0.1.1과 iiSharedCanvas·iiFileProvider를 사용해 데스크톱의 형식 지정 열기, 최근 문서, 여러 문서 전환, 안전한 저장 및 일괄 닫기를 연결했다. SDK 책임 배정과 제품의 실제 지원 범위는 [문서 세션 계약](FILE_DOCUMENT_SESSIONS.md)을 따른다.

`Image > Duplicate…`는 iiSharedCanvas의 문서 값과 프레임 렌더링, iiDocumentSession의 독립 문서 소유권을 조합한다. 실제 지원 범위와 병합 자원 제한은 [문서 세션 계약](FILE_DOCUMENT_SESSIONS.md)을 따른다.

다중 문서 이력 정리는 iiDocumentSession과 각 문서 소유자가 담당하며 Clouds는 iiGraphicAdjust를 호출한다. 메뉴는 iiGUI가 공개한 한도와 이전 버전의 512항목 한도를 각각 존중한다.

격자·문서 경계·다른 레이어·안내선·레이어 기반 슬라이스 맞춤은 Congregation의 좌표 계산과 iiGUI 입력으로 연결한다. 별도 `iiViewport` 모듈은 제안 상태이다. [맞춤 계약](VIEW_SNAP.md)을 따른다.

`File > Print One Copy`는 현재 iiPrint의 배치와 iiSharedCanvas 문서 사본, iiColorManager의 CUPS 프로파일 검증 및 iiGUI 메뉴를 Congregation 플랫폼 어댑터가 조합한다. `Print…`와 `Trap…`의 상세 조작 기능을 구현했다는 뜻은 아니다. [인쇄 계약](FILE_PRINT_ONE_COPY.md)을 따른다.

`View > Snap To > Layers`는 iiSharedCanvas의 레이어·프레임·그룹 데이터와 투명 경계 검사를 사용하며 창별 설정과 끌기 결과는 Congregation이 조정한다. 가시 콘텐츠의 지원 제한과 독립 에이전트 경계는 [맞춤 계약](VIEW_SNAP.md)을 따른다.

`Edit > Define Brush Preset…`은 iiSharedCanvas의 선택·합성, iiPaintEngine의 브러시 캡처·직렬화, iiPresetManager의 식별·충돌 계약을 사용한다. 저장·목록과 사용자 작업 흐름은 Congregation이 소유한다.

`Edit > Purge`의 Undo·Clipboard·Video Cache·All은 앱이 소유한 이력·클립보드·영상 캐시와 확인 경로에 연결되어 있다. iiResource는 선택된 임시 자원의 계획과 검증을 담당한다.

`Edit > Define Pattern…`은 iiSharedCanvas 합성 결과를 iiPresetManager 기반의 앱 소유 저장소에 보존하고, 저장된 타일을 선택해 반복 래스터 레이어로 적용한다. 자세한 범위와 검증은 [패턴 계약](EDIT_DEFINE_PATTERN.md)을 따른다.

`Select > Subject`와 `Select > Sky`는 iiSharedCanvas의 현재 프레임과 iiVisualCodec의 로컬 의미 분할을 사용한다. 모델, 실행 예산 및 검증 범위는 [선택 계약](SELECT_SUBJECT_SKY.md)을 따른다.

`View > Snap To > All`은 사용 가능한 격자·문서 경계·레이어·안내선·슬라이스 대상을 선택한다. [맞춤 계약](VIEW_SNAP.md)을 따른다.

`Edit > Define Custom Shape…`은 iiPresetManager와 iiSharedCanvas의 독립적인 벡터 페이로드를 사용해 경로를 보존한다. 저장·적용과 제한은 [사용자 도형 계약](EDIT_DEFINE_CUSTOM_SHAPE.md)을 따른다.

도형·영상·벡터 마스크 래스터화와 객체 그룹 마스크는 iiSharedCanvas를 사용한다. 객체 분할은 iiVisualCodec, Defringe와 색상 보정은 iiGraphicAdjust, 클립보드 및 캐시 정리는 각 소유자의 자원을 사용한다.

Equalize의 선택 가중 히스토그램은 iiGraphicAdjust를 사용하고 문서 편집과 이력은 iiSharedCanvas를 사용한다.

일반 레이어와 선택 그룹의 스타일 복사·붙여넣기·지우기는 iiSharedCanvas의 효과·혼합값과 문서 이력을 사용한다. 데스크톱 전용 클립보드 형식으로 창 사이에 스타일을 전달한다.

Combine Shapes는 iiSharedCanvas ShapeCombinationPlan과 문서 이력으로 벡터 불리언 식을 보존한다. Merge Shape Components는 설정된 오차·연산 예산 안에서 식을 실제 경로로 평탄화한다.

Video Layers의 빈 레이어와 프레임 편집은 iiSharedCanvas의 유한·청크 동적 래스터, 타임라인, 자산 참조 및 문서 이력을 사용한다. 원본 비디오 레이어의 프레임 순서는 iiSharedCanvas 0.41.0의 비디오 프레임 계획기와 1.31 직렬화로 기록한다. 비디오는 iiVisualCodec::Video로 디코딩하며 이미지 시퀀스는 iiFileProvider와 iiSharedCanvas 이미지 디코더로 독립 래스터 자산과 키프레임을 만든다.

Sequence > Snap in Timeline은 iiSharedCanvas 문서와 독립 시퀀스 타이밍을 투영하고 창이 배율·허용 거리를 제공한다. 제품은 같은 종류의 트랙 내 또는 트랙 간 선택 클립 양쪽 경계 맞춤, 목적지 미리보기와 단일 이력 게시를 조정하며 Python·MCP에도 독립 세션 API를 제공한다. 드래그의 기존 클립 덮어쓰기와 남은 구간 보존을 지원한다. [타임라인 맞춤](SEQUENCE_TIMELINE_SNAP.md).

Sequence > Go to Gap은 캔버스의 시각·오디오 타이밍을 iiSharedCanvas TimelineGapIndex에 투영하며 독립 시퀀스에서는 전체 또는 선택 트랙의 한 프레임 이상 구간과 표시 가능한 첫 프레임을 계산한다. 창은 재생 위치만 변경하고 Python·MCP는 명시적인 독립 시퀀스 탐색을 제공한다. [빈 구간 탐색](SEQUENCE_GO_TO_GAP.md).

타임라인 뷰는 표현 가능한 정수 프레임 범위에서 긴 문서와 빈 구간을 다루고, 재생 범위 밖 프레임 경계는 맞춤 후보에서 제외한다. [재생 범위](SEQUENCE_TIMELINE_RANGE.md).
