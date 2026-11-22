# 우측 패널 상태

Figma의 우측 세그먼트는 Tool, Generation, Asset Library, Brush Library, Channels, Character, Comments, Contents Certificate, Glyph, Gradient, Histogram, History, Info, Materials, Navigator, Paragraph, Path, Pattern, Document Properties, Shapes, Version History 순서다. 각 아이콘은 LVUI 아이콘 카탈로그를 사용한다.

세로 세그먼트는 LVUI 스크롤 뷰 안에 배치되므로 창 높이가 21개 아이콘보다 작아도 마지막 항목까지 이동할 수 있다. 선택 변경은 이전과 새 항목의 상태만 갱신한다.

Tool은 기존 도구 뷰와 모델을 사용하고 Asset Library는 별도의 LVUI 뷰와 소스별 상태 모델을 사용한다. 설계된 나머지 패널은 선택 시 LVUI 뷰를 생성하며, 실제 데이터 제공자가 없는 컨트롤은 Figma의 기본 시각 상태로 표시하되 앱 데이터나 명령에 연결하지 않고 예시 데이터를 실제 문서 값처럼 취급하지 않는다. 위젯 수 제한을 지키기 위해 최근 사용한 설계 패널 두 개를 유지하며 오래 사용하지 않은 비활성 뷰는 해제한다. 해제된 뷰는 다시 선택할 때 생성된다.

Channels·Character·Comments·Contents Certificate·History·Info·Materials·Paragraph·Path·Pattern·Shapes·Version History에는 Figma의 예시값을 시각 구성으로 표시한다. 이는 실제 문서 상태가 아니며 관련 컨트롤은 데이터 연결 전까지 실제 기능을 수행하지 않는다. 원본에 없는 상단 안내 문구는 표시하지 않는다.

공통 선택 상자의 Figma 예시값은 해당 원본 인스턴스의 고유 폭으로 표시한다. 예시 폭이 정의되지 않은 항목은 기본 폭을 사용한다. 공통 패널의 액션 버튼은 원본의 22pt 높이와 항목별 고유 폭으로 왼쪽 정렬하며, 연결되지 않은 명령에는 동작이 없다.

공통 패널은 Figma의 13pt Medium 제목과 섹션 제목, 12pt SemiBold 값 행을 사용하고 같은 섹션의 행 간격을 8pt, 섹션 간 간격을 16pt로 표시한다.

공통 패널의 검색 입력은 각 시안의 안내 문구와 206pt 너비를 유지한다. 아직 제공자에 연결되지 않은 입력란은 읽기 전용이며, Info의 좌표와 선택 크기는 값 대신 단위가 포함된 빈 상태를 표시한다.

Generation의 Image·Video 세그먼트는 각 시안의 필드 목록으로 전환한다. 수치 필드, 토글 및 동작 행은 Figma의 입력·토글 스위치·버튼 형식을 사용하며 제공자에 연결되지 않은 컨트롤의 값은 시각 구성용 예시이며 읽기 전용 입력은 데이터를 변경하지 않는다. 원본에서 비활성인 Refiner switch와 Video의 Seed·Interpolation factor는 비활성 상태로 유지한다. Prompt와 Negative prompt는 편집 가능하며 선택한 모드와 함께 뷰가 해제되어도 현재 앱 세션의 패널 상태에 보존된다. 이 입력은 아직 생성 요청을 실행하지 않으며 앱 재시작을 거쳐 저장되지 않는다.

Document Properties의 Information·Contents·Storage 세그먼트는 각각 설계된 항목을 표시하며 같은 섹션의 행 간격은 Figma에 따라 6pt, 섹션 간 간격은 16pt다. 파일 이름과 캔버스 픽셀 크기는 기존 문서 상태에서 갱신하며, 그 밖의 항목은 아직 데이터에 연결되지 않아 `—`로 표시한다. 새 문서와 캔버스 추가 명령은 File 메뉴에서 사용할 수 있다.

Brush Library는 Figma가 디자인 예시로 구분한 30개 이름을 다섯 그룹으로 표시하고 각 행에 LVUI Mini 목록 항목과 여섯 가지 반복 스트로크 미리보기를 배치한다. 검색 행은 22pt, 라이브러리 선택 행은 20pt로 표시해 첫 그룹의 위치를 시안과 맞춘다. 이 이미지는 실제 엔진의 렌더 결과가 아니며 예시 행은 선택 가능한 브러시 프리셋이 아니다. 검색과 라이브러리 선택도 실제 제공자에 연결되지 않았으며 검색 입력은 읽기 전용이다.

Asset Library는 iiActorObject 템플릿과 Society 소스를 전환하고 각각의 폴더 확장 상태를 유지한다. 디렉터리 행은 Figma의 경량 Mini 목록 항목을 사용하며 패널을 떠나면 행 위젯을 해제하고 돌아올 때 보존된 폴더와 스크롤 위치로 다시 만든다. 패널 안에서 소스를 전환할 때도 각 소스의 스크롤 위치를 별도로 저장하며, 새 행의 콘텐츠 크기가 측정된 뒤 위치를 복원한다. Source 선택 행은 20pt로 표시해 디렉터리의 위치를 Figma와 맞춘다. 템플릿이 설치되거나 번들되지 않은 환경에는 누락 상태를 표시하며, 검색은 아직 연결되지 않아 읽기 전용이다.

Glyph 패널은 Figma의 A–X 표본을 6열 격자로 표시하며 각 글자는 48×40 표면의 가운데에 놓인다. 폰트·문자·선택 값은 시안 예시이며 실제 지원 글리프나 현재 선택이 아니다. Family와 Style 행은 20pt, 삽입 버튼은 87 × 22pt로 표시한다. 글꼴 선택과 삽입은 연결되지 않았고 검색 입력은 읽기 전용이다.

Histogram·Gradient·Navigator의 선택 상자와 입력란은 각각 Figma 인스턴스의 너비를 사용하며 선택 행의 높이는 20pt다. Gradient 정지점은 실제 설정을 유지하며 12pt 행과 8pt 간격으로 표시한다.

Histogram 패널은 Figma의 28개 막대와 구간을 표본으로 표시한다. 막대는 문서 픽셀에서 계산한 결과가 아니고 통계는 비어 있으며, 실제 집계 데이터 제공자가 없으므로 채널·소스·표시 설정은 데이터에 연결되지 않는다.

Navigator의 확대율은 캔버스의 기존 상태를 관찰하고 Fit canvas와 Reset view는 기존 명령을 호출한다. 도형으로 표시된 미리보기는 Figma 예시이며 실제 캔버스 축소판이 아니다. 회전·반전·위치 및 확대 슬라이더는 해당 데이터에 연결되지 않는다.

Gradient 패널의 미리보기는 현재 `GradientSettings`의 색상 정지점을 iiSharedCanvas 렌더러로 계산한 작은 램프다. 유형 선택과 정지점 추가는 같은 설정 객체를 수정하며, 미리보기는 정지점이 바뀐 경우에만 다시 계산한다. 프리셋·각도·불투명도·배율·디더는 이 패널을 위한 독립 설정에 연결되지 않는다.

현재 새 패널은 Figma의 필드 구조를 옮긴 초기 뷰다. 다른 패널의 미리보기와 복잡한 배치는 원본에 일치하지 않는다. 브러시 라이브러리의 실제 프리셋 및 엔진 미리보기, Generation의 실행, 다른 패널의 도메인 데이터 연결도 별도 작업이 필요하다. Generation의 프롬프트 입력 간격과 시안 스위치의 켜짐·꺼짐은 Figma 예시를 반영하며 실제 생성 설정을 나타내지 않는다. Channels·Materials·Pattern·Gradient·Navigator의 시안 슬라이더 손잡이는 실제 설정이 아닌 Figma의 중앙 예시 위치를 표시한다.
