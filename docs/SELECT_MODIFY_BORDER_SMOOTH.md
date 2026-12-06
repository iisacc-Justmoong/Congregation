# 선택 영역 테두리와 부드럽게 하기 계약

상태: `Select > Modify > Border…`와 `Smooth…`를 데스크톱 메뉴와 독립 에이전트에 연결했다. 두 명령은 각각 숫자 한 개를 입력하므로 상세 조작 화면을 요구하는 보류 항목이 아니다.

`Border…`는 1~200의 정수 너비를 받아 기존 선택 경계 안팎을 둘러싸는 새 선택을 만든다. 예를 들어 너비 20은 경계의 안쪽 10픽셀과 바깥쪽 10픽셀을 선택한다. 기존 iiPaintEngine의 `Border` 형태학 연산은 원래 선택의 안쪽 테두리만 반환하므로 이 메뉴에 그대로 연결할 수 없다. [Adobe의 테두리 선택 설명](https://helpx.adobe.com/ph_fil/photoshop/desktop/make-selections/refine-modify-selections/create-selection-around-selection-border.html)을 기준으로 한다.

`Smooth…`는 1~100의 정수 샘플 반경을 받아 선택 주변에서 선택된 픽셀의 과반수를 기준으로 작은 고립 영역과 들쭉날쭉한 경계를 줄인다. [Adobe의 선택 부드럽게 하기 설명](https://helpx.adobe.com/uk/photoshop/desktop/make-selections/refine-modify-selections/clean-up-stray-pixels-in-color-based-selection.html)을 기준으로 한다. 정사각 이웃에서 중앙값을 사용하며 반투명 선택은 8비트 값의 중앙값으로 처리한다. 캔버스 밖은 0이다. 테두리의 바깥 폭은 너비의 절반을 올림하고 안쪽 폭은 내림하며, 각각 정사각 이웃의 최대값과 최소값 차이로 구한다. Photoshop과 픽셀 단위로 일치한다고 주장하지 않는다.

두 명령의 숫자 입력은 현재 문서와 선택에 묶이며, 입력 중 대상이 바뀐 오래된 요청이나 잘못된 입력은 적용하지 않는다. 획·Quick Mask·다른 캔버스 조작이 진행 중이거나 작업 예산을 초과하면 선택과 이력을 보존한다. 변경은 문서의 픽셀이나 파일을 변경하지 않는 단일 선택 이력 항목이어야 한다. 변경되지 않은 결과는 Redo 이력을 보존한다.

메뉴, C++ API, 독립 에이전트, Python 및 MCP는 같은 입력·실패·Undo/Redo 계약을 사용한다. 밀집 및 타일 선택, 경계 사례, 실패 원자성과 데스크톱 플랫폼 빌드를 자동 검증한다.

iiPaintEngine 0.5.6의 중앙 테두리와 중앙값 연산을 사용한다. 작업은 최대 64 Mi 픽셀, 268,435,456 연산 및 문서 이력 예산으로 제한된다. 타일 선택은 결과 범위와 이웃 입력에 필요한 여유 영역만 처리한다. 예산 초과와 할당 실패는 기존 선택과 이력을 유지한다.
