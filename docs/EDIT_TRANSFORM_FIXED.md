# Edit > Transform 고정 회전·반전 계약

상태: 지원되는 레이어 대상 고정 회전·반전 구현. macOS arm64 앱 빌드와 관련 헤드리스 검사 8/8 통과. 픽셀 선택·마스크 및 아래 특수 내용은 미완료다.

`Edit > Transform`의 `Rotate 180°`, `Rotate 90° Clockwise`, `Rotate 90° Counter Clockwise`, `Flip Horizontal`, `Flip Vertical`은 현재 선택된 내용의 방향을 정해진 값으로 바꾼다. [Photoshop의 Transform 옵션](https://helpx.adobe.com/photoshop/desktop/crop-resize-transform/transform-manipulate-reshape/transformation-options-in-adobe-photoshop.html)과 [회전·반전 절차](https://helpx.adobe.com/photoshop/desktop/crop-resize-transform/transform-manipulate-reshape/rotate-or-flip-images.html)를 기준으로 한다. 임의의 핸들을 조작하거나 상세 옵션을 정하는 Scale, Rotate, Skew, Distort, Perspective, Warp는 별도 조작 인터페이스가 필요하므로 이번 목표에서 보류한다.

픽셀 선택이 없을 때는 선택된 레이어 내용의 공통 경계 중심을 기준으로 각 레이어를 함께 변환한다. 캔버스 중심으로 이동시키거나 선택하지 않은 레이어, 캔버스 크기 또는 원본 자산을 바꾸지 않는다. 비트맵의 완전 투명한 픽셀은 내용 경계에서 제외하며 캔버스 바깥의 내용은 포함한다. 여러 레이어가 선택된 경우 하나의 변환과 하나의 Undo 단계로 처리한다. 빈 레이어, 잠금, 좌표 오버플로 및 작업량 제한을 검증하고 실패하면 부분 적용하지 않는다.

픽셀 선택이 있으면 선택된 픽셀과 선택 범위를 함께 변환해야 한다. 활성 레이어 마스크를 편집 중이면 그 마스크를 대상으로 해야 하며, 이를 레이어 전체의 변환으로 대체하지 않는다. 두 대상은 아직 구현하지 않았으므로 현재 오류를 반환하고 상태를 보존한다. 애니메이션 키프레임, 아트보드, 특수 레이어, 필터·효과 및 복잡한 벡터는 해당 좌표와 내용 보존을 증명할 수 있을 때만 지원한다. 아직 지원하지 않는 입력은 오류를 반환하고 문서·선택·이력·원본을 보존한다.

메뉴, 단축 경로와 C++ 문서 경계는 같은 변환 계약을 사용하며, 독립 에이전트 CLI·Python·MCP는 명시적 방향과 프레임을 전달한다. 자동 검사는 비대칭 픽셀의 중심과 회전 방향, 캔버스 밖 내용, 다중 레이어의 원자성, 선택·마스크 대상, 잠금, Undo·Redo 및 각 플랫폼 메뉴 연결을 검증한다. 실제 OS 창 실행 여부는 빌드·검증 기록과 구분한다.

구현은 현재 프레임의 정적 비트맵과 단순 단색 사각 배경에 대해 정확한 알파 경계를 찾고 선택된 레이어를 하나의 Undo 단계로 바꾼다. 빈 대상만 선택하거나 작업 예산을 넘은 경우, 아트보드·애니메이션·효과·복잡한 벡터·특수 레이어는 실패한다. 작업 환경은 대상 OS에서 직접 실행하지 않았으며 플랫폼 빌드 결과는 별도로 기록한다.

2026-12-04 동일한 고정 변형 소스의 Windows x64와 Linux x86_64 Wayland·X11 전체 앱은 iiSDKBuilder 교차 빌드를 통과했다. 대상 OS 실행 및 독립 배포 패키지 검증은 포함되지 않는다.
