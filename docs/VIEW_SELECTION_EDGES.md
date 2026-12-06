# View > Show > Selection Edges 계약

상태: 구현됨. macOS arm64 전체 앱 빌드와 메뉴·캔버스·에이전트 등 헤드리스 검사 8/8, Windows x64 및 Linux x86_64 Wayland·X11 앱 교차 빌드 통과. 대상 OS 실행과 Windows·Linux 독립 배포 패키지는 검증하지 않았다.

`View > Show > Selection Edges`는 현재 픽셀 선택의 경계 표시만 켜거나 끈다. 선택 마스크, 문서 내용·리비전, 저장 데이터, Undo·Redo 및 격자 설정은 바꾸지 않는다. Photoshop의 [선택 경계 표시](https://helpx.adobe.com/photoshop/desktop/make-selections/refine-modify-selections/hide-or-show-selection-edges.html)를 기준으로 하며 새 픽셀 선택이 만들어지면 경계를 다시 표시한다. 같은 범위를 다시 선택해 마스크와 이력이 바뀌지 않은 경우에도 표시를 복원한다. 단순한 레이어나 레이어 마스크 편집 대상 변경은 새 픽셀 선택으로 취급하지 않는다.

`View > Extras`는 개별 경계 설정을 보존하면서 모든 비인쇄 보조 표시를 일시적으로 숨기는 상위 제어다. 경계 설정이 켜져 있어도 Extras가 꺼져 있으면 경계를 그리지 않는다. Quick Mask의 편집 오버레이는 선택 경계가 아니므로 두 표시 설정과 독립적으로 유지한다. 메뉴 체크 상태와 실제 캔버스 표시가 같은 창 세션을 따라야 하며 각 데스크톱 플랫폼에서 같은 계약을 사용한다.

헤드리스 검사는 개별 경계와 격자의 독립성, Extras의 우선 적용, 새 선택과 레이어 선택의 구분, Quick Mask 보존, 문서와 선택 및 이력 불변성을 확인한다. 이 명령은 문서 렌더링이나 내보내기 픽셀을 바꾸지 않는다.

독립 C++ 에이전트 세션과 CLI·Python·MCP는 `set_selection_edges_visible(visible)`로 그 세션의 표시 선호를 설정하고 `state.selection_edges_visible`로 조회한다. 새 픽셀 선택 시 같은 복원 규칙을 적용한다. 이 세션에는 GUI 렌더러가 없으며 다른 GUI 세션의 표시를 변경하지 않는다.
