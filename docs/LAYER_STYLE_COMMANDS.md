# Layer > Layer Style 즉시 명령 계약

상태: 데스크톱 메뉴와 독립 에이전트에 구현했으며 플랫폼별 검증을 진행 중이다. [Adobe의 스타일 복사·붙여넣기](https://helpx.adobe.com/photoshop/desktop/create-manage-layers/apply-layer-effects/copy-and-paste-layer-styles.html)와 [효과 제거](https://helpx.adobe.com/au/photoshop/desktop/create-manage-layers/apply-layer-effects/remove-layer-effects.html)를 기준으로 한다. 효과별 상세 편집 대화상자는 별도 보류 대상이다.

Copy Layer Style은 활성 레이어 하나의 효과 순서와 활성 상태, 레이어 불투명도·혼합 모드, 채우기 불투명도, Blend If 및 지원하는 고급 혼합 속성을 소유 값으로 복사한다. 대상 레이어의 마스크·필터·클리핑 대상 관계·콘텐츠·변환·이름·가시성은 복사하지 않는다. 스타일 저장값은 창 세션이 소유하고 같은 창의 문서 사이에서 사용한다. 운영체제 이미지 클립보드에는 접근하지 않는다.

Paste Layer Style은 선택한 모든 일반 레이어에 복사한 스타일을 하나의 문서 트랜잭션으로 적용한다. Clear Layer Style은 선택한 레이어의 효과를 제거하며 픽셀·마스크와 혼합 속성은 보존한다. 유효하지 않거나 잠긴 대상이 하나라도 있으면 모두 그대로 둔다. 완료한 각 변경은 한 번의 Undo·Redo로 되돌린다. 빈 선택, 상호작용 중 문서, 선택한 마스크와 지원하지 않는 대상은 거부한다.

현재 iiSharedCanvas의 그룹은 별도 구조 노드이고 스타일 속성을 저장하지 못한다. 따라서 그룹 자체의 스타일 복사·붙여넣기·지우기는 별도 미구현 항목이며, 그룹을 선택했을 때 그 자식에 잘못 적용하지 않는다. 창 사이의 스타일 이동도 추가 구현이 필요하다.

네 데스크톱 메뉴는 동일한 명령과 소유권 검사를 사용한다. C++ 호출은 복사된 데이터와 문서 편집을 명시적으로 주고받으며, 독립 Python·MCP 경로 역시 동일한 트랜잭션을 호출한다. 자동 검사는 다중 선택, 효과와 혼합값, 마스크 및 다른 문서 보존, 잠금과 실패 원자성, Undo·Redo, 빈 스타일, 메뉴 가용성을 확인한다.

검증: macOS iiSDKBuilder 집중 빌드와 자동 검사 6/6, 독립 에이전트 통합을 통과했다. 최신 누적판 전체 빌드·회귀와 이 명령을 포함한 Windows·Linux 교차 빌드는 진행 중이다. 실제 앱, 대상 플랫폼 실행 및 수동 GUI 검사는 하지 않았다.
