# View > Flip Horizontal 계약

상태: 구현 및 macOS arm64 헤드리스 자동 검사 완료. Windows x64와 Linux x86_64 Wayland·X11 교차 빌드도 완료했다.

`View > Flip Horizontal`은 현재 작업 영역에서 캔버스의 표시 방향만 좌우 반전하는 즉시 전환 명령이다. [Adobe 커뮤니티의 Photoshop 동작 설명](https://community.adobe.com/questions-712/the-images-in-layer-panel-are-flipped-and-in-my-canvas-it-shows-in-the-other-direction-1106539)과 [표시 전환에 대한 설명](https://community.adobe.com/questions-712/help-photoshop-keeps-saving-my-art-flipped-horizontally-1089326)을 기준으로 한다. 이미지, 레이어, 저장 파일, 복사·내보내기 결과 또는 문서 Undo·Redo는 변경하지 않는다. `Image > Image Rotation > Flip Canvas Horizontal` 및 `Edit > Transform > Flip Horizontal`과는 별개의 기능이다.

화면 배율과 현재 화면 중심의 문서 위치를 보존하며 두 번 호출하면 원래 표시로 돌아온다. 문서 내용, 선택 경계, Quick Mask, 안내선, 격자, 캔버스와 아트보드 및 조작 미리보기는 같은 변환을 사용해야 한다. 눈금의 좌표는 반전된 화면 위치와 일치하면서 숫자 자체는 읽을 수 있어야 한다. 브러시 커서·방향성은 반전된 그리기 결과와 일치해야 한다.

포인터 입력은 표시 변환의 역변환을 사용해야 한다. 선택·획·드래그·자르기·스포이드 등은 사용자가 실제로 가리키는 문서 좌표를 변경하며, 확대와 이동 및 레이어 맞춤도 반전 상태에서 올바르게 동작해야 한다. 획이나 자르기 등 진행 중인 조작 중 호출되면 기존 조작을 보존하거나 명확히 거부하며 좌표계를 중간에 바꾸지 않는다.

상태는 창 또는 독립 세션에 속하며 문서 내용과 수명을 공유하지 않는다. C++ 뷰 경계 및 독립 CLI·Python·MCP는 명시적인 설정·조회 수단을 제공하고 서로 다른 세션을 간섭하지 않는다. 플랫폼에 연결된 메뉴는 실제 표시 및 입력 경로가 준비되기 전에는 비활성 상태로 유지한다.

헤드리스 자동 검사는 비대칭 이미지와 복원, 포인터 좌표, 확대·이동과 외부 이미지 드롭이 사용하는 좌표 계산, 선택 및 Quick Mask 오버레이, 입력 진행 중 거부, 문서 스냅샷·이력 불변성, 메뉴와 독립 에이전트 경로를 확인했다. 앱 직접 실행, GUI 수동 조작, 별도의 저장·내보내기 파일 비교 및 대상 OS 실행은 검증하지 않았다.

메뉴와 뷰모델은 창마다 하나의 반전 상태를 사용한다. 포인터와 외부 이미지 드롭은 같은 화면-문서 좌표 변환을 사용하며, 진행 중인 조작으로 전환이 거부되면 뷰모델도 실제 표시 상태로 복원한다. 독립 에이전트의 `set_view_flipped`와 `state.view_flipped`는 에이전트 세션의 상태이며 다른 GUI 창을 조작하지 않는다.

2026-12-04 Windows PE 및 Linux Wayland·X11 ELF 전체 앱은 iiSDKBuilder 교차 빌드에 성공했고 각 빌드의 개발 리소스 링크 26개가 유효했다. 이 결과는 대상 운영체제 실행이나 독립 배포 패키지 검증을 의미하지 않는다.
