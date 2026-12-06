# Image Rotation 메뉴 계약

상태: 고정 각도 회전·반전과 임의 각도 회전을 메뉴와 독립 에이전트에 연결하고 헤드리스 자동 검사를 마쳤다.

Photoshop의 `Image > Image Rotation`을 기준으로 `180°`, `90° Clockwise`, `90° Counter Clockwise`, `Flip Canvas Horizontal`, `Flip Canvas Vertical`은 문서 전체에 즉시 적용한다. `Arbitrary…`는 단순 각도·방향 입력으로 적용한다. [Adobe 설명](https://helpx.adobe.com/photoshop/desktop/crop-resize-transform/crop-straighten/rotate-or-flip-entire-images.html).

전체 캔버스와 레이어, 아트보드 및 활성 선택을 함께 변환하고 하나의 Undo·Redo 항목으로 처리한다. 변환은 원본 래스터 자산을 보존하고 레이어 변환으로 표현하므로 Photoshop의 원본 픽셀 교체와 저장 방식이 다르다. 문서 제한, 잠금, 지원하지 않는 효과, 유효하지 않은 선택, 예산 초과 또는 편집 중인 제스처는 변경 없이 실패해야 한다. 선택 변환은 유한 캔버스에서 최대 64M 샘플로 제한하며, 초과 시 문서와 선택을 모두 보존하고 오류를 반환한다. 선택이 없는 경우 해당 제한을 적용하지 않는다.

GUI 명령은 현재 문서에 적용하며 Quick Mask, 텍스트 입력 및 진행 중인 캔버스 조작과 충돌해서는 안 된다. 같은 명령을 C++ 및 라인 기반 에이전트, Python, MCP로 제공한다. 테스트는 픽셀·선택 좌표, 크기, 잠금과 실패 원자성, Undo·Redo 및 모든 진입점을 검증한다. 앱의 수동 실행이나 플랫폼별 GUI 검증을 뜻하지 않는다.

임의 각도 회전 계약: 각도와 시계·반시계 방향을 입력받고 유효한 유한 값만 허용한다. 0도는 문서·선택·이력을 바꾸지 않는다. 활성 문서가 입력 중 바뀌거나 Quick Mask·캔버스 조작이 진행 중이면 적용하지 않는다. 회전은 기존 iiSharedCanvas 계획과 같은 선택 변환 및 원자적 Undo/Redo 경로를 사용하며, GUI·C++·독립 에이전트·Python·MCP에 노출한다. 자세한 화면 설정이나 미리보기는 추가하지 않는다.

임의 각도의 데스크톱 입력 범위는 -359.99°부터 359.99°까지이며 방향 선택에 따라 부호를 적용한다. C++ 및 에이전트 API는 유한한 부호 있는 시계 방향 각도를 받고 360도의 정수 배수는 성공한 무변경으로 처리한다. 2026-12-04 macOS arm64 전체 앱의 iiSDKBuilder 빌드와 deep strict 서명 검사 및 관련 헤드리스 검사 8/8이 통과했다. 실제 OS의 메뉴와 입력 조작은 검증하지 않았다.

같은 앱 소스로 Windows x64 PE와 Linux x86-64 Wayland·X11 ELF의 iiSDKBuilder 교차 빌드가 통과했고 각 개발 자원 링크 26개를 확인했다. 동영상 가져오기는 끈 구성이다. 실제 대상 OS 실행과 네이티브 입력, Windows ICU DLL 배포 및 Linux 독립 패키지는 확인하지 않았다.
