# Edit > Transform 고정 회전·반전 계약

상태: 고정 회전·반전을 전체 레이어, 선택 픽셀 및 활성 래스터 마스크의 지원되는 경로에 연결했다. 자세한 대상과 제한은 아래를 따른다.

`Edit > Transform`의 `Rotate 180°`, `Rotate 90° Clockwise`, `Rotate 90° Counter Clockwise`, `Flip Horizontal`, `Flip Vertical`은 현재 선택된 내용의 방향을 정해진 값으로 바꾼다. [Photoshop의 Transform 옵션](https://helpx.adobe.com/photoshop/desktop/crop-resize-transform/transform-manipulate-reshape/transformation-options-in-adobe-photoshop.html)과 [회전·반전 절차](https://helpx.adobe.com/photoshop/desktop/crop-resize-transform/transform-manipulate-reshape/rotate-or-flip-images.html)를 기준으로 한다. 임의의 핸들을 조작하거나 상세 옵션을 정하는 Scale, Rotate, Skew, Distort, Perspective, Warp는 별도 조작 인터페이스가 필요하므로 이번 목표에서 보류한다.

픽셀 선택이 없을 때는 선택된 레이어 내용의 공통 경계 중심을 기준으로 각 레이어를 함께 변환한다. 캔버스 중심으로 이동시키거나 선택하지 않은 레이어, 캔버스 크기 또는 원본 자산을 바꾸지 않는다. 비트맵의 완전 투명한 픽셀은 내용 경계에서 제외하며 캔버스 바깥의 내용은 포함한다. 여러 레이어가 선택된 경우 하나의 변환과 하나의 Undo 단계로 처리한다. 빈 레이어, 잠금, 좌표 오버플로 및 작업량 제한을 검증하고 실패하면 부분 적용하지 않는다.

픽셀 선택이 있으면 선택된 픽셀과 선택 범위를 함께 변환한다. 활성 레이어 마스크를 편집 중이면 그 마스크 또는 선택된 마스크 픽셀을 대상으로 한다. 기존 전체 레이어 전용 API는 픽셀 선택과 마스크 대상을 거부한다. 애니메이션 키프레임, 아트보드, 특수 레이어, 필터·효과 및 복잡한 벡터는 해당 좌표와 내용 보존을 보장할 수 있는 범위에서만 지원한다. 지원하지 않는 입력은 오류를 반환하고 문서·선택·이력·원본을 보존한다.

메뉴, 단축 경로와 C++ 문서 경계는 같은 변환 계약을 사용하며, 독립 에이전트 CLI·Python·MCP는 명시적 방향과 프레임을 전달한다. 자동 검사는 비대칭 픽셀의 중심과 회전 방향, 캔버스 밖 내용, 다중 레이어의 원자성, 선택·마스크 대상, 잠금, Undo·Redo 및 각 플랫폼 메뉴 연결을 검증한다. 실제 OS 창 실행 여부는 빌드·검증 기록과 구분한다.

현재 프레임의 비트맵·지원 벡터·동적 내용은 명시적인 경계와 작업 예산으로 계산한다. 여러 독립 벡터 경로처럼 정확한 변형 중심을 보장할 수 없는 조합은 부분 적용하지 않는다. 픽셀·마스크 경로의 고정밀 보존과 실패 조건은 해당 편집 경계와 자동 검사를 따른다. 대상 OS 실행은 플랫폼 빌드 결과와 별도이다.

2026-12-04 동일한 고정 변형 소스의 Windows x64와 Linux x86_64 Wayland·X11 전체 앱은 iiSDKBuilder 교차 빌드를 통과했다. 대상 OS 실행 및 독립 배포 패키지 검증은 포함되지 않는다.
