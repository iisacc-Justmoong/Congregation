# 즉시 적용 래스터 필터 계약

상태: Photoshop의 별도 조절 화면 없이 실행되는 `Blur > Average`, `Blur`, `Blur More`, `Noise > Despeckle`, `Pixelate > Facet`, `Fragment`, `Stylize > Find Edges`, `Solarize`, `Video > NTSC Colors`를 데스크톱 메뉴와 독립 에이전트에 연결했다. [Adobe 필터 설명](https://helpx.adobe.com/photoshop/desktop/effects-filters/blur-sharpen-filters/filter-effects-reference.html)을 기준으로 하며 다른 즉시 실행 필터도 별도 검토 대상이다.

각 필터는 현재 프레임의 선택된 가시적 래스터 레이어 하나와 그 전체 이웃을 입력으로 사용한다. 픽셀 선택이 있으면 변형된 레이어 픽셀을 캔버스 좌표로 투영하고, 선택 범위 밖은 보존하며 부분 선택은 원본과 필터 결과를 프리멀티플라이 알파로 결합한다. 선택 영역의 투명도와 색상이 함께 보간되므로 Blur나 Fragment의 불투명도 변화가 사라지지 않는다. 완전히 투명한 결과의 숨겨진 원본 색은 보존한다. Average는 선택 불투명도와 원본 알파를 반영한 평균 색을 선택 범위에 적용하고 기존 알파를 보존하며, 가시적인 입력이 없으면 무변경이다. 투명 픽셀 잠금이 활성화된 경우 기존 알파를 유지하고 원래 투명한 픽셀을 수정하지 않는다.

지원되는 데이터, 가시성·잠금·프레임·메모리 예산과 이력은 [선명하게 필터 계약](FILTER_SHARPEN_IMMEDIATE.md)과 동일하다. 변경은 하나의 Undo/Redo 항목으로 기록하고 무변경이나 실패는 문서·선택·Redo를 보존한다. `iiGraphicAdjust`의 각 필터를 사용하되 Photoshop과 픽셀 단위 일치를 주장하지 않는다.

메뉴와 C++ API, 독립 에이전트, Python, MCP는 동일한 명령·실패·프레임 계약을 사용한다. 각 필터의 결과 및 선택·부분 알파·투명 픽셀 잠금·실패 원자성을 자동으로 검증한다. 실제 OS 메뉴 조작은 별도로 검증하기 전까지 주장하지 않는다.
