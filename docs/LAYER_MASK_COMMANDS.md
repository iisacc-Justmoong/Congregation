# 레이어 마스크 명령

## 동작 계약

상태: 구현 및 헤드리스 자동 검사 완료. `Layer > Layer Mask`에서 Reveal All과 Hide All은
현재 픽셀 선택과 관계없이 전체 레이어를 각각 드러내거나 가리는 마스크를
만든다. Reveal Selection과 Hide Selection은 현재 캔버스 선택의 피복값과
그 반대값으로 마스크를 만든다. 선택이 없으면 선택 기반 명령은 거부한다.

선택과 현재 프레임의 레이어 변환을 문서 좌표에서 레이어 좌표로 변환해
회색조 마스크를 만든다. 마스크의 바깥 영역도 명령의 드러냄 또는 숨김
의도에 맞게 유지한다. 이미 마스크가 있으면 메뉴의 생성 명령은 거부하고
기존 마스크를 보존한다. 기존 타임라인 버튼은 선택이 있으면 그 선택을,
없으면 전체 표시를 사용하며 기존 마스크가 있을 때는 편집 대상으로 선택한다.

Delete는 마스크만 제거하고 다른 레이어가 공유하는 마스크 자산은 보존한다.
Enable과 Disable은 마스크 픽셀을 보존하면서 렌더링 참여만 바꾼다. 변경은
각각 실행 취소할 수 있고 재실행할 수 있으며, 이미 요청한 상태인 명령은
이력과 리비전을 바꾸지 않는다. Quick Mask나 페인트 획 진행 중에는 문서
마스크를 변경하지 않는다. Apply는 지원되는 래스터 마스크를 적용하고
From Transparency는 픽셀 알파를 새 마스크로 옮긴다.

C++ 편집 경계, 독립 에이전트 CLI, Python과 MCP는 같은 초기화 방식과
활성화 명령을 사용한다. 독립 에이전트는 명시적으로 저장하기 전 원본을
수정하지 않는다.

참고: [Adobe Photoshop 레이어 마스크 추가](https://helpx.adobe.com/photoshop/desktop/create-masks/layer-masks/add-layer-masks.html),
[마스크 활성화](https://helpx.adobe.com/in/photoshop/desktop/create-masks/layer-masks/disable-or-enable-layer-masks.html)

래스터 및 벡터 마스크 메뉴 명령은 텍스트 편집 포커스와 Quick Mask가 활성화된 동안 문서 마스크를 변경하지 않는다.

`Apply`의 동작 계약: 선택된 픽셀 레이어의 마스크 피복을 원본 알파에 반영하고 마스크 참조를 제거한다. 다른 레이어와 공유한 픽셀·마스크 자산은 보존하며 전체 변경은 하나의 실행 취소 단위로 처리한다. 마스크 좌표 변환·채널·농도·반전·페더·바깥 피복과 애니메이션, 잠금, 데이터 예산은 결과의 정확성을 확인한 뒤 지원한다. 지원하지 않는 경우 원본과 이력을 바꾸지 않고 거부한다. 현재 단일 정적 비트맵의 활성·페더 0 래스터 마스크를 지원하며 복잡한 효과, 아트보드 또는 동작 키프레임 등은 변경 없이 거부한다. [Adobe 마스크 적용](https://helpx.adobe.com/uk/photoshop/desktop/create-masks/layer-masks/apply-or-delete-layer-masks.html).

`From Transparency`의 동작 계약: 선택 레이어의 기존 알파를 편집 가능한 마스크 피복으로 옮기고 픽셀 색상은 유지하면서 알파를 불투명으로 만들어 보이는 합성을 보존한다. 공유 자산과 현재 선택을 보존하며 하나의 실행 취소 단위로 기록한다. 기존 마스크, 잠금, 애니메이션과 자원 예산은 명시적으로 처리해야 한다. 현재 단일 정적 비트맵을 지원하며 기존 마스크나 잠금, 활성 필터·효과, 애니메이션 비트맵은 원본을 유지하고 거부한다. [Adobe Photoshop CS6 마스크 참조](https://help.adobe.com/archive/en/photoshop/cs6/photoshop_reference.pdf#page=184).

Apply는 마스크의 밝기·알파 채널, 좌표 변환, 연결 여부, 바깥 피복, 반전과 농도를 원본 픽셀 중심에서 계산한다. 복사 대상 식별자는 작업 세션과 리비전으로 구분해 독립 세션과 Undo 후 재적용의 충돌을 피한다. C++ 편집 경계와 CLI·Python·MCP `apply_layer_mask`는 동일한 작업을 호출한다. 페더·비활성 마스크·애니메이션 비트맵·아트보드 및 활성 필터나 효과는 아직 지원하지 않는다.

From Transparency는 원본의 각 알파를 불투명 회색조 마스크에 기록하고 픽셀 RGB를 보존한 채 알파를 불투명으로 만든다. 복사된 픽셀과 새 마스크는 하나의 이력으로 저장되며 다른 레이어가 공유하는 자산과 현재 픽셀 선택을 보존한다. C++ 및 독립 CLI·Python·MCP의 `create_mask_from_transparency`가 같은 작업을 사용한다.

2026-12-04 동일한 레이어 마스크 적용 소스의 Windows x64와 Linux x86_64 Wayland·X11 전체 앱은 iiSDKBuilder 교차 빌드를 통과했다. 대상 OS 실행 및 독립 배포 패키지 검증은 포함되지 않는다.

2026-12-04 동일한 투명도에서 레이어 마스크를 생성하는 소스의 Windows x64와 Linux x86_64 Wayland·X11 전체 앱은 iiSDKBuilder 교차 빌드를 통과했다. 대상 OS 실행 및 독립 배포 패키지 검증은 포함되지 않는다.
