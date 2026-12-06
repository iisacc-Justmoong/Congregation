# Select > All Layers 계약

상태: 구현됨. macOS arm64 앱 빌드와 관련 헤드리스 검사 11/11, Windows x64 및 Linux x86_64 Wayland·X11 앱 교차 빌드 통과. 대상 OS 실행과 Windows·Linux 독립 배포 패키지는 검증하지 않았다.

`Select > All Layers`는 문서의 시각 레이어를 모두 선택한다. 각 레이어의 표시 여부나 잠금 여부와 관계없이 선택하며 오디오 트랙은 포함하지 않는다. 문서 모델에는 Photoshop의 특수 Background 레이어에 해당하는 별도 구분이 없으므로 이름만 보고 제외하지 않는다. [Photoshop의 레이어 선택](https://helpx.adobe.com/uk/photoshop/desktop/create-manage-layers/transform-manipulate-layers/select-layers.html)과 [단축키](https://helpx.adobe.com/content/dam/help/en/photoshop/using/default-keyboard-shortcuts/photoshop-keyboard-shortcuts.pdf#page=27)를 기준으로 한다.

선택 집합과 하나의 활성 편집 레이어를 구분한다. 기존 활성 레이어가 시각 레이어면 유지하고, 그렇지 않으면 맨 위 시각 레이어를 활성화한다. 선택 집합이 비어 있으면 활성 레이어도 비운다. All Layers는 개별 마스크 편집 대상을 해제하지만 픽셀 선택 마스크를 변경하지 않는다. 같은 선택을 반복하면 부수 효과가 없다. 진행 중인 획이나 Quick Mask 조작은 중단하지 않고 명령을 거부한다.

레이어 패널은 선택된 각 행을 표시한다. 검색 필터는 표시 행만 제한하며 선택 집합을 변경하지 않는다. Isolate Layers는 선택된 시각 레이어 전체를 표시한다. 레이어 행의 단일 선택과 마스크 선택은 기존 다중 선택을 하나의 대상으로 교체하며 Deselect Layers는 전체 선택과 활성 대상을 비운다. 문서 교체는 이전 선택을 가져오지 않는다.

선택은 세션 상태이므로 파일, 문서 내용·리비전, 픽셀 선택과 Undo·Redo 이력을 변경하지 않는다. 문서의 구조가 바뀌면 삭제된 식별자를 제외하고 새 문서에 이전 식별자를 재사용하지 않는다. 선택한 레이어에 적용되는 병합·순서 변경·이동 등은 선택 집합 전체를 다루거나 현재 지원하지 않는 입력을 명확히 거부해야 한다. 단일 활성 레이어만 바꾸고 다중 작업이 성공한 것처럼 보고하지 않는다.

독립 에이전트 세션의 C++·CLI·Python·MCP는 `select_all_layers`, `translate_layers`, `merge_layers`와 `state.selected_layer_ids`를 노출하며 GUI 창의 선택에 접근하지 않는다. 자동 검사는 메뉴와 단축키, 모든 행의 선택 표시, 선택·검색·격리의 상호 작용, 마스크 및 이력 보존, 지원되는 다중 명령과 실패의 원자성을 포함한다.

현재 선택 명령은 전체 시각 레이어 집합과 Shift 또는 Control/Command를 이용한 여러 시각 행 선택을 지원한다. 그룹 자체 선택과 다중 임의 회전·크기 조절은 아직 지원하지 않는다. 지원되는 정적 레이어의 고정 회전·반전은 전체 선택 집합에 적용된다. 다중 선택 상태에서 단일 대상 삭제·복제·이름·마스크·클리핑·CSS/SVG 내보내기는 부분 적용하지 않고 거부한다. 병합은 지원되는 가시 비트맵의 전체 프레임을 검증하고, 잠긴 레이어를 포함한 이동은 전부 되돌린다.
