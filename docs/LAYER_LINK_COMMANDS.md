# 레이어 연결과 연결 레이어 선택

`Layer > Link Layers`는 선택한 시각 레이어와 그룹의 서로 다른 연결 집합을 합치고, 연결된 선택에는 `Unlink Layers`로 표시된다. 연결 해제와 노드 삭제·그룹 해제는 선택하지 않은 나머지 연결 집합을 유지한다. 관계 변경은 문서의 단일 실행 취소·다시 실행 단위이며 같은 연결을 반복 적용해도 새 이력을 만들지 않는다.

`Layer > Select Linked Layers`는 현재 선택과 전이적으로 연결된 레이어·그룹을 세션 선택에 추가한다. 선택만 바꾸며 문서와 파일 이력은 변경하지 않는다. 타임라인 행은 Shift 범위 선택과 Control 또는 Command 개별 선택을 지원한다. 이동과 고정 각도 회전·반전은 연결 그룹의 숨겨진 자손과 그룹 마스크도 함께 처리한다. 잠긴 대상이나 충돌은 부분 편집 없이 거부한다. 타임라인의 별도 연결 버튼은 기존 미구현 상태이며 글로벌 메뉴가 진입점이다.

앱 API와 독립 에이전트는 `select_layer_nodes`, `link_layers`, `select_linked_layers`, `translate_layers`, `transform_layers` 및 선택 행 가시성 변경을 제공하고 Python과 MCP도 같은 계약을 사용한다. 스크립트의 독립 문서 세션은 논리적 그룹 선택을 보존하며 GUI 창의 문서를 직접 변경하지 않는다.

그룹 연결과 변환된 그룹 마스크는 IISC 1.45에서 보존한다. 이전 문서의 그룹 마스크는 항등 좌표로 읽으며 이전 형식에 새 관계나 변환을 조용히 기록하지 않는다. 연결된 다중 대상의 핸들을 이용한 대화형 크기 조절·회전은 상세 조작 인터페이스 보류 대상이다. [Adobe 연결 동작](https://helpx.adobe.com/photoshop/desktop/create-manage-layers/transform-manipulate-layers/link-and-unlink-layers.html)을 기준으로 한다.

각 플랫폼 빌드와 자동 검사의 현재 결과 및 실제 앱 실행 여부는 [네이티브 검증 기록](NATIVE_VERIFICATION.md)을 따른다.
