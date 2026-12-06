# Edit > Paste Special 계약

상태: 소스에 구현했다. [Photoshop의 Paste In Place](https://helpx.adobe.com/photoshop/desktop/create-manage-layers/create-layer-compositions/copy-and-paste-layers.html)는 복사한 내용을 대상 캔버스의 같은 상대 위치에 새 레이어로 넣는다. [Paste Into와 Paste Outside](https://helpx.adobe.com/photoshop/desktop/make-selections/refine-modify-selections/paste-one-selection-into-or-outside-another.html)는 대상 선택을 편집 가능한 새 레이어 마스크로 사용한다. 이 세 명령은 별도 상세 조작 화면 없이 실행한다.

같은 앱 세션에서 복사 또는 잘라낸 이미지의 원본 캔버스 상대 원점을 클립보드 이미지의 검증 가능한 지문과 함께 보관한다. OS 클립보드가 바뀌면 이전 위치 정보와 이미지 캐시를 함께 폐기한다. 출처 위치를 얻을 수 없는 외부 이미지는 일반 붙여넣기의 대상 위치를 사용한다. 위치 계산은 음수 원점·서로 다른 캔버스 원점·좌표 범위 초과를 검사하며 실패 시 문서와 이력을 변경하지 않는다.

Copy는 화면에 보이는 현재 프레임의 선택된 레이어와 픽셀 선택 범위를 분리된 이미지로 복사하며, 문서와 Undo 이력을 바꾸지 않는다. Copy Merged는 기존의 합성 이미지 복사 경로를 유지한다. 클립보드에는 복사된 영역의 실제 문서 좌표를 기록한다.

Paste Into와 Paste Outside는 현재 문서 선택을 분리된 마스크로 복사하여 새 래스터 레이어에 적용한다. 선택 중심에 내용을 배치하고, 안쪽과 바깥쪽의 부분 선택값을 보존한다. 새 마스크는 붙여넣은 내용과 연결하지 않아 내용을 이동해도 선택 위치에 남는다. 원본 선택과 클립보드 이미지 자체는 수정하지 않는다. 선택이 없거나 입력·작업 예산·문서 상태가 유효하지 않으면 아무것도 게시하지 않는다. 자산, 레이어와 마스크는 단일 문서 트랜잭션으로 추가하고 Undo·Redo 한 번으로 복원한다.

macOS, Windows, Linux 전역 메뉴와 독립 C++·Python·MCP 세션은 동일한 문서 편집 계약을 사용한다. 에이전트에는 PNG 바이트와 문서 좌표를 명시적으로 전달하며 선택적으로 문서 리비전과 이력 세대의 일치를 요구한다. 에이전트 통신은 PNG 입력을 128 KiB, 디코딩 면적을 4,194,304픽셀로 제한하며 시스템 클립보드를 사용하지 않는다. 자동 검사는 위치·캔버스 원점·지문 일치 및 불일치·부분 선택과 반전·마스크 편집 가능성·오류 원자성·Undo·Redo를 확인한다. 시스템 클립보드를 직접 조작하거나 실제 앱과 GUI를 실행하지 않는다.

검증: 현재 누적판의 macOS 집중 자동 검사 16/16을 통과했고 앞선 누적판의 macOS 전체 앱 빌드가 성공했다. 현재 누적판의 전체 빌드·회귀 및 Windows·Linux 교차 빌드는 진행 중이다. 실제 앱, 대상 플랫폼 실행과 수동 GUI 검사는 하지 않았다.
