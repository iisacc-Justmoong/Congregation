# Select > Deselect Layers 계약

상태: 단일 및 전체 레이어 선택 해제 구현. 자동 검사와 플랫폼 빌드 범위는 검증 문서를 따른다.

`Select > Deselect Layers`는 현재 선택된 모든 레이어의 선택을 해제한다. [Photoshop의 레이어 선택 명령](https://helpx.adobe.com/photoshop/desktop/create-manage-layers/transform-manipulate-layers/select-layers.html)을 기준으로 하며 픽셀 선택 영역을 해제하는 `Select > Deselect`와는 별개다. 선택 집합과 활성 레이어, 마스크 편집 대상을 비운다. 이미 선택이 없다면 성공하는 무변경 작업이다.

레이어, 픽셀 선택, 합성 결과, 문서 리비전, 원본 파일과 Undo·Redo 이력은 보존한다. 진행 중인 스트로크나 확정되지 않은 Quick Mask 등 작업은 취소하거나 커밋하지 않고 명령을 거부한다. 레이어 목록과 선택된 내용 인스펙터는 선택 해제를 관찰하며, 다시 레이어를 선택하면 기존 편집 경로를 정상적으로 사용할 수 있어야 한다. 레이어 격리 필터가 켜져 있으면 선택한 레이어가 없으므로 해당 필터의 결과는 비어 있고 필터 자체는 사용자가 해제할 수 있다.

메뉴와 독립 에이전트 세션의 C++·CLI·Python·MCP 경로는 같은 계약을 사용한다. 자동 검사는 선택 해제·반복 호출·다시 선택, 선택 마스크 및 문서 보존, Undo·Redo 보존, 작업 중 거부와 메뉴 전달을 확인한다. 전체 레이어 선택으로 만든 다중 선택도 함께 해제한다.
