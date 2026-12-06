# 레이어 연결과 연결 레이어 선택

현재 구현은 시각 레이어의 다중 선택과 저장 가능한 연결 관계를 대상으로 한다. `Layer > Link Layers`는 선택한 레이어의 서로 다른 연결 집합을 합치고, 연결된 선택에는 `Unlink Layers`로 표시된다. 연결 해제 시 선택하지 않은 나머지 레이어의 연결은 유지한다. 관계 변경은 문서의 단일 실행 취소·다시 실행 단위이며 같은 연결을 반복 적용해도 새 이력을 만들지 않는다.

`Layer > Select Linked Layers`는 현재 선택과 전이적으로 연결된 시각 레이어를 세션 선택에 추가한다. 선택만 바꾸며 문서와 파일 이력은 변경하지 않는다. 타임라인 행에서 Shift 범위 선택과 Control 또는 Command 개별 선택을 지원하고, 캔버스 이동과 고정 각도 회전·반전은 연결된 대상을 함께 처리한다. 잠긴 대상이 있거나 처리할 수 없는 경우 부분 편집 없이 실패한다. 타임라인의 별도 연결 버튼은 기존 미구현 상태를 유지하며 글로벌 메뉴가 이 명령의 진입점이다.

앱 API와 독립 에이전트는 `select_layers`, `link_layers`, `select_linked_layers`를 제공하고 Python 및 MCP도 같은 계약을 사용한다. 에이전트는 GUI 창의 선택을 바꾸지 않는 독립 문서 세션을 소유한다.

그룹 자체를 선택·연결하는 동작과 연결된 다중 대상의 대화형 크기 조절·회전은 아직 구현하지 않았다. 이들은 상세 인터페이스 보류 목록으로 옮긴 것이 아니며 계속 구현해야 한다. [Adobe 연결 동작](https://helpx.adobe.com/photoshop/desktop/create-manage-layers/transform-manipulate-layers/link-and-unlink-layers.html)을 기준으로 한다.

2026-12-04 macOS 전체 앱 iiSDKBuilder 빌드와 서명 무결성 확인이 통과했고, 선택·연결·해제·잠금·캔버스 이동·고정 변형·메뉴·C++/Python/MCP·픽셀 종횡비 및 작업공간을 포함한 관련 자동 테스트 10개가 통과했다. 같은 앱 소스의 Windows x64와 Linux x86_64 Wayland·X11 교차 빌드가 통과했다. 대상 OS 실행은 확인하지 않았다.
