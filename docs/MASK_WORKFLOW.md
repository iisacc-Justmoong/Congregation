# 레이어 마스크와 클리핑 편집 계약

이 문서는 타임라인의 레이어 마스크 버튼, 클리핑 마스크 버튼, 레이어 행의 마스크 버튼과 휴지통의 동작을 설명한다. 화면 기준은 [Congregation 타임라인](https://www.figma.com/design/r4E0PNUdZuo6dEiMEitF2I/Congregation?node-id=353-4887)의 한국어 Annotation이다.

레이어 마스크 버튼은 선택한 아트워크 레이어에 독립적인 래스터 마스크가 없으면 생성하고 해당 마스크를 편집 대상으로 선택한다. 픽셀 선택이 없으면 전체 표시로 초기화하고, 선택이 있으면 선택 범위의 부분 커버리지까지 반영한다. 기존 래스터 마스크가 있으면 새로 만들지 않고 편집 대상으로 선택한다. 오디오와 비아트워크 레이어는 문서를 바꾸지 않고 실패 이유를 알린다.

마스크가 있는 행의 마스크 버튼은 그 마스크를, 레이어 이름은 콘텐츠를 편집 대상으로 선택한다. 현재 편집 대상에 기존 선택 강조를 표시한다. 마스크 편집의 브러시 색은 밝기와 알파를 통해 표시 정도를 바꾸며, 콘텐츠 픽셀을 수정하지 않는다. 마스크 편집에서 지우개는 흰색을 칠해 표시 범위를 복원한다. 선택된 마스크를 타임라인 휴지통으로 삭제할 때는 레이어를 보존한다. 콘텐츠가 선택되어 있으면 기존 레이어 삭제 동작을 유지한다.

클리핑 버튼은 선택 레이어의 클리핑을 적용하거나 해제한다. Layer 메뉴의 Create Clipping Mask는 적용만 하며 이미 적용된 경우 문서를 바꾸지 않는다. 같은 아트보드 구성의 아래쪽 기본 레이어가 없으면 적용을 거부하고 문서를 변경하지 않는다. 이어진 클리핑 레이어들은 기본 레이어의 알파를 따른다.

마스크와 클리핑 변경은 문서의 정규 iiSharedCanvas 표현을 사용하고 기존 문서 변경 이벤트와 이력을 통과한다. 공유 마스크를 편집하면 먼저 분리해 다른 레이어의 마스크를 보존한다. 삭제한 마스크 에셋은 다른 참조가 없을 때만 제거한다. 마스크 생성에 필요한 픽셀 메모리가 설정된 이력 예산을 넘으면 변경을 거부한다.

휘도 채널과 알파 채널 래스터 마스크를 편집할 수 있다. 알파 채널 마스크는 첫 유효 획에서 표시 정도가 같은 불투명 회색 마스크로 변환하며, 이 변환과 획은 하나의 이력으로 되돌린다. 벡터·필터·마스크 스택의 편집 인터페이스는 추가하지 않았다. Layer > Layer Mask에서 전체와 선택 영역의 표시·숨김 마스크를 만들고 삭제·활성화·비활성화할 수 있다. Apply와 From Transparency는 지원되는 래스터 내용에 연결되어 있다. 자세한 동작은 [레이어 마스크 명령](LAYER_MASK_COMMANDS.md)을 따른다.

에이전트 인터페이스는 독립적인 작업 문서 세션에서 파일 열기, 레이어 선택, 선택 영역 지정, 마스크 생성·선택·그리기·삭제·활성화, 저장본 되돌리기, 선택 영역 자르기, 캔버스 내용 전체 표시·회전·반전, 자동 색상 보정, 레이어 이름 변경·정렬·연결·평탄화·병합, 레이어 CSS·SVG 조회, 클리핑 설정, 이력과 명시적 저장을 제공한다. `state`는 문서 레이어의 ID·이름·마스크·클리핑 상태를 아래에서 위 순서로 반환한다. C++ 세션을 JSON 줄 기반 CLI로 노출하고 Python API와 표준 입출력 MCP 도구가 같은 세션을 호출한다. 이 세션은 이미 열린 GUI 문서를 제어하지 않으며 저장 명령 전에는 원본 파일을 덮어쓰지 않는다. 같은 경로에 저장할 때 원본 바이트의 변경을 검사하고 파일 공급자의 낙관적 교체를 사용한다. 외부 편집기와 실시간으로 동기화하지는 않는다.

macOS 빌드의 MCP 진입점은 `python3 -B build/Congregation.app/Contents/Resources/congregation_mask.py --mcp`이다. Python 소비자는 같은 파일의 `MaskSession`을 사용하며, `open`, `state`, `revert`, `select_layer`, `select_rectangle`, `create_layer_mask`, `set_layer_mask_enabled`, `crop_to_selection`, `reveal_all`, `orient_canvas`, `rename_layer`, `arrange_layer`, `layout_layers`, `select_layers`, `link_layers`, `select_linked_layers`, `flatten_image`, `merge_down`, `merge_visible`, `auto_adjust`, `layer_css`, `layer_svg`, `select_layer_mask`, `paint_layer_mask`, `set_clipping_mask`, `remove_layer_mask`, `undo`, `redo`, `save` 메서드를 호출한다. 네이티브 줄 기반 인터페이스는 `Congregation --mask-agent`이며 각 줄의 `method`와 `params`에 같은 동작을 전달한다.

자동 검사는 버튼별 명령 전달, 마스크 생성과 편집 대상 전환, 선택 범위의 부분 알파, 기존 알파 채널 마스크의 보존과 변환, 콘텐츠와 마스크의 독립성, 클리핑 체인과 기본 레이어 부재, 실행 취소·다시 실행, 저장·재열기, 독립 에이전트 세션과 Python·MCP 요청을 다룬다. 앱 실행과 플랫폼별 시각 검증은 별도이다.

독립 세션의 `grow_selection`과 `similar_selection`은 기존 선택의 색상을 기준으로 영역을 추가한다. 두 메서드와 같은 이름의 MCP 도구는 `frame`, 0..1의 `tolerance`, `current_layer`, `antialias`를 선택적으로 받으며 기본값은 각각 0, 0, false, false이다. 선택 변경은 세션 이력으로 되돌릴 수 있고 `state.has_selection`에서 활성 선택을 확인한다. 빈 선택, 유효하지 않은 인수와 처리 예산 초과는 선택을 변경하지 않는다. 세션의 원본 파일은 명시적 저장 전까지 변경하지 않는다.

## 헤드리스 편집 명령과 스키마

레이어 생성·복제·삭제·이름 변경, 일반 브러시 획, 자동 보정·샤픈·래스터 필터, 사본 저장, Undo·Redo의 대표 경로는 GUI와 독립 세션이 같은 C++ `execute_edit_command` 요청·결과 경계를 사용한다. 호출자는 문서 소유자와 실행 순서를 관리하며 요청은 GUI 이벤트나 창 객체를 필요로 하지 않는다. 이 경계가 현재 `Artwork` 라이브러리 전체의 iiGUI 링크 의존성까지 제거한 것은 아니다.

이 편집 경로는 iiPaintEngine의 독립 비트맵 파일용 `BitmapPaintSession`을 사용하지 않는다. 그 별도 세션은 획을 이력에 확정한 뒤 자동 저장에 실패할 수 있으며, C++ 결과는 `accepted=false`, `committed=true`를 함께 반환한다. C API 호출자는 오류와 `IIPPaintUpdate.committed`를 함께 확인하고, Python 호출자는 `EngineError.update.committed`를 확인해야 한다. 이 경우 실패만 보고 획을 재실행하면 중복 편집이 될 수 있다.

데스크톱 빌드의 `CONGREGATION_BUILD_AGENT` 옵션은 독립 실행 파일 `CongregationAgent`를 만든다. 이 프로세스는 창이나 GUI 이벤트 루프 없이 독립 문서 세션을 소유한다. 직접 네이티브 JSON 줄 프로토콜을 이용할 때는 기존에 존재하는 임시 작업 디렉터리를 명시한다.

```sh
/path/to/CongregationAgent --mask-agent --mask-agent-root /path/to/existing-directory
```

Python 어댑터는 같은 독립 실행 파일을 사용하여 스키마를 검증하는 JSON 줄 CLI, 명령 목록과 MCP 서버를 제공한다. 다음 명령의 마지막 옵션을 각각 `--json-stdin`, `--list-tools`, `--mcp`로 선택한다. JSON 줄 CLI의 입력은 `{"method":"create_document","params":{"width":64,"height":64}}`처럼 한 줄에 한 요청이다. Python에서는 `MaskSession(..., temporary_root=...)`의 `call(method, **params)`를 사용할 수 있다.

```sh
python3 -B /path/to/congregation_mask.py \
  --executable /path/to/CongregationAgent \
  --temporary-root /path/to/existing-directory --list-tools
```

설치 규칙은 실행 파일을 `bin/`, 어댑터를 `share/Congregation/agent/`에 배치한다. 그 위치의 어댑터는 설치 접두부의 실행 파일을 찾으며, `--executable` 또는 `CONGREGATION_AGENT_EXECUTABLE`로 명시할 수도 있다. 각 세션은 자신의 작업 문서와 임시 파일을 소유하고 GUI에서 열린 문서와 상태를 공유하지 않는다. 원본 저장이나 사본 내보내기는 명시적으로 요청해야 한다.

- `add_layer`는 빈 래스터·벡터·애니메이션 래스터·애니메이션 벡터·오디오 레이어를 만든다. `duplicate_layer`와 `delete_layer`는 현재 선택된 레이어의 명시적인 `layer_id`를 요구한다.
- `paint_stroke`는 현재 선택된 래스터 레이어 ID, 프레임, 브러시 크기와 ARGB 색상, 2개 이상 4096개 이하의 샘플을 받는다. 샘플에는 문서 좌표 `x`, `y`, 감소하지 않는 초 단위 `time`, 0부터 1까지의 `pressure`가 필요하다. 기울기·회전·접선 압력은 선택 사항이다. 완성된 획은 하나의 이력으로 되돌릴 수 있으며, 획이 시작된 뒤 실패하면 미완성 획을 취소한다.
- 핵심 편집 요청은 선택적인 `document_id`, `expected_revision`, `expected_generation`으로 문서와 이력 상태를 검사할 수 있다. 대상 선택이나 기대 상태가 바뀌면 해당 편집을 거부한다. 결과의 `changed`는 리비전 변경 여부이며 `committed`는 문서를 변경하며 완료된 브러시 획을 뜻한다.
- JSON CLI의 `--list-tools`와 MCP `tools/list`는 실행 중인 네이티브 작업자의 기능을 반영한 같은 입력 스키마를 제공한다. 비활성 컴파일 기능은 목록에서 제외한다. 핵심 편집 및 빠른 JPG 내보내기는 결과 스키마와 MCP `structuredContent`도 제공한다. 빠른 내보내기 중 일부 파일이 이미 생성된 뒤 실패하면 오류의 `written` 경로를 보존한다.

macOS arm64에서 표준 iiSDKBuilder의 컴파일 전용 구성과 전체 빌드를 완료했다. GUI 창 실행과 실제 모델 추론을 제외한 자동 회귀 440건, 별도로 실행한 공통 명령·CLI·MCP 집중 검사 2건이 통과했다. 집중 검사는 같은 편집 결과와 Undo, 오래된 리비전 거부, 사본 저장 실패 시의 상태 보존과 오류 일치, 부분 JPG 게시 오류의 경로 전달을 확인했다. 부분 게시 오류 검사는 주입한 실패 응답을 사용한다. GUI 수동 실행, Windows·Linux 실행 및 패키징은 이 검증에 포함하지 않는다.

## 선택 픽셀 명령

독립 에이전트 세션은 현재 레이어와 지정 프레임에서 `clear_pixels`와 `cut_pixels`를 호출한다. 이 명령은 GUI에서 열린 문서나 운영체제 클립보드를 조작하지 않고 세션의 작업 파일만 편집하며, 원본 문서는 기존 `save` 호출 전까지 변경하지 않는다. Cut은 선택된 이미지를 PNG와 문서 좌표로 명시적으로 반환하고 결과 크기 제한이나 인코딩 실패 시 편집을 게시하지 않는다. PNG가 1 MiB를 넘으면 게시 전에 거부한다. Python `cut_pixels`는 PNG 바이트와 원점·상태를 반환하고, MCP `cut_pixels`는 PNG 이미지 콘텐츠와 원점·상태를 반환한다. Python과 MCP의 `clear_pixels`도 같은 Undo·Redo 계약을 제공한다. 네이티브 및 Python·MCP 헤드리스 검사를 통과했으며 이 검사는 실제 운영체제 클립보드나 GUI 문서를 제어하지 않는다.

줄 기반 에이전트·Python·MCP는 `create_vector_mask`, `set_vector_mask_enabled`, `remove_vector_mask`를 제공한다. 생성에는 호출자가 고유한 자산 ID를 주며 변경은 이력과 렌더러에 반영된다. 벡터 경로 편집과 Current Path 명령은 포함하지 않는다.

에이전트 CLI·Python·MCP의 `purge_histories`는 호출자가 명시적으로 선택한 세션의 모든 열린 문서에서 실행 취소·다시 실행을 되돌릴 수 없이 비우며 문서와 리비전은 변경하지 않는다.

에이전트 CLI·Python·MCP의 `set_layer_isolation`은 그 에이전트가 소유한 세션의 목록 필터만 변경한다. `state`의 `layer_isolation`과 `visible_layers`는 필터 상태와 표시 순서를 반환하며 GUI 세션과 별개이다.

독립 에이전트 CLI·Python·MCP의 `deselect_layers`는 해당 세션에서 레이어와 마스크 편집 대상을 해제한다. 픽셀 선택과 문서 및 이력을 바꾸지 않고, 레이어 격리 상태에서 보이는 목록은 비운다.

독립 에이전트 CLI·Python·MCP의 `find_layers(query)`와 `clear_layer_filter()`는 그 세션의 레이어 목록 필터를 변경한다. `state`는 검색 활성 상태, 검색어, 표시 레이어를 반환하며 GUI 문서를 제어하거나 문서·이력을 편집하지 않는다.

독립 에이전트의 `set_selection_edges_visible(visible)`은 해당 세션의 선택 경계 표시 선호만 바꾸고 `state.selection_edges_visible`로 값을 반환한다. 새 픽셀 선택은 선호를 다시 켠다. 이 세션에는 GUI 렌더러가 없고 다른 GUI 창을 제어하지 않는다.

독립 에이전트는 `select_all_layers`, `translate_layers`, `merge_layers`와 `state.selected_layer_ids`를 사용할 수 있다. 각 요청은 해당 세션의 문서만 소유하며 네이티브 GUI 창을 제어하지 않는다.

독립 에이전트는 `transform_layers`에 방향과 프레임을 전달할 수 있다. 현재 활성 픽셀 선택이나 레이어 마스크를 대상으로 하는 변형은 미구현이며 전체 레이어를 임의로 바꾸지 않고 오류를 반환한다.

독립 세션은 `set_view_flipped`와 `state.view_flipped`로 표시 방향 상태를 설정·조회한다. 이 상태는 독립 세션 소유이며 네이티브 GUI 창을 제어하거나 문서를 변경하지 않는다.

독립 세션의 `apply_layer_mask`는 지원되는 래스터 마스크를 선택 레이어의 복사된 픽셀 알파에 적용하고 마스크 참조를 제거한다. 공유 자산과 선택을 보존하며 Undo·Redo가 가능하다. 상세 지원 범위는 [레이어 마스크 명령](LAYER_MASK_COMMANDS.md)을 따른다.

`create_mask_from_transparency`는 지원되는 비트맵의 투명도를 새 편집 가능 마스크로 옮기는 독립 세션 명령이다. 정확한 지원 및 거부 범위는 [레이어 마스크 명령](LAYER_MASK_COMMANDS.md)을 따른다.

독립 에이전트의 `set_pixel_aspect_ratio`는 양의 정수 분자·분모를 문서에 기록하며 `set_pixel_aspect_correction`은 에이전트 세션의 표시 상태만 바꾼다. GUI 창과 독립된 상태이며 자세한 계약은 [픽셀 종횡비](VIEW_PIXEL_ASPECT.md)를 따른다.

독립 세션의 `save_copy`는 현재 문서의 `.iisc` 사본을 저장하면서 열린 원본과 세션 이력은 유지한다. 지원 범위의 래스터 마스크를 편집 가능한 PSD 사용자 마스크로 저장할 수 있다. `open`이 지원되는 스마트 오브젝트를 래스터 캐시로 읽으면 원본 객체의 편집 가능 소스가 보존되지 않는다는 경고를 응답의 `warnings`에 반환한다. 같은 계약과 지원되는 비네이티브 형식 및 변환 경고를 Python과 MCP가 노출한다. 실제 OS 선택기 동작은 검증하지 않았다. [사본 저장](FILE_SAVE_COPY.md)을 따른다.

독립 세션의 `rotate_canvas`는 부호 있는 시계 방향 각도로 문서와 활성 선택을 함께 회전하며 Python과 MCP에도 같은 명령을 제공한다. [이미지 회전 계약](IMAGE_ORIENTATION_MENU.md)을 따른다.

독립 세션은 명시적인 ID와 이름을 받는 `group_layers`, `ungroup_layers`, `set_group_visible`을 제공하고 그룹·레이어 관계를 상태로 반환한다. Python과 MCP도 같은 명령을 제공하며 지원 제한은 [레이어 그룹 계약](LAYER_GROUP_COMMANDS.md)을 따른다.

독립 세션의 `feather_selection(radius)`는 현재 선택을 부드럽게 하며 Python과 MCP에도 노출된다. 값과 예산의 제한, 선택 이력은 [선택 영역 페더 계약](SELECT_MODIFY_FEATHER.md)을 따른다.

독립 세션의 `resize_selection`은 선택 확장과 축소를 제공하며 Python·MCP도 같은 정수 입력과 실패·Undo/Redo 계약을 사용한다. 커널과 경계 처리는 [확장·축소 계약](SELECT_MODIFY_EXPAND_CONTRACT.md)을 따른다.

독립 세션의 `border_selection(width)`와 `smooth_selection(radius)`는 같은 선택 연산을 수행하며 Python과 MCP에도 노출된다. [선택 영역 계약](SELECT_MODIFY_BORDER_SMOOTH.md)을 따른다.

독립 세션은 `sharpen(operation, frame)`과 `raster_filter(operation, frame)`을 C++·Python·MCP에 제공한다. 메뉴와 같은 선택·잠금·실패·Undo/Redo 계약은 [필터 명세](FILTER_IMMEDIATE.md)에 기록한다.

독립 세션은 `quick_export_jpg`를 C++·Python·MCP에 제공하며 출력 경로, 경고와 게시 중 실패한 경우 이미 생성한 경로를 반환한다. [빠른 내보내기 계약](LAYER_QUICK_EXPORT_JPG.md)을 따른다.

독립 데스크톱 세션은 `open_as`, `document_state`, `create_document`, `activate_document`, `close_document`, `close_all_documents`, `close_other_documents`, `decide_document_close`, `restore_recent_documents`와 안전한 `save`를 C++ 요청·Python·MCP로 제공한다. GUI 창과 문서 소유권은 공유하지 않는다.

독립 세션의 `duplicate_document`는 문서 ID, 이름, 병합 여부와 선택적인 기대 리비전을 받아 새 미저장 문서를 연다. GUI 문서와 소유권을 공유하지 않는다.

독립 세션은 픽셀 비율 카탈로그를 관리하고 `render_clouds`에 색상·시드를 명시한다. GUI 창이나 다른 세션의 상태를 변경하지 않는다.

독립 C++·Python·MCP 에이전트의 `purge_undo`는 자신의 열린 문서에 한해 공유 Undo·Redo 이력을 정리한다. GUI의 문서나 운영체제 클립보드는 접근하지 않는다.

독립 C++·Python·MCP 에이전트의 패턴 정의·적용은 명시적인 문서 세션과 호출자가 소유한 프리셋 저장소만 사용한다. 타일의 색상과 알파를 보존하며 문서 적용은 실행 취소할 수 있다.

독립 C++·Python·MCP 에이전트의 피사체·하늘 선택은 명시적인 문서 세션과 로컬 모델 리소스를 사용한다. 추론 실패나 오래된 문서 리비전은 기존 선택을 보존한다.

독립 C++·Python·MCP 에이전트의 맞춤 대상 All은 자신의 설정에서 현재 사용 가능한 문서 경계·레이어·표시 격자를 선택한다. 문서와 이력은 변경하지 않는다.

독립 C++·Python·MCP 에이전트는 명시적인 문서 세션과 프리셋 저장소에서 사용자 도형을 저장하고 적용한다. 픽셀 선택은 불투명도 마스크로 보존하며 실패 시 문서와 저장소를 유지한다.

객체별 편집 가능한 그룹 마스크와 Paste Special 마스크를 지원한다. 원본 선택과 공유 자산을 보존하고 실패 시 이력을 변경하지 않는다.

---
수정: Codex (GPT-6) · 2026-12-13 09:45 KST · PSD 마스크 사본과 스마트 오브젝트 가져오기 경고 기록

## 작성·변경 기록

- 변경: Codex (GPT-6) | 2026-12-11T13:48:39+09:00 | 공통 편집 경계와 독립 CLI·MCP 계약 및 자동 회귀 결과 추가.
- 변경: Codex (GPT-6) | 2026-12-11T13:55:30+09:00 | 비트맵 자동 저장 실패의 확정 상태와 저장 실패 비교 검사 명시.
- 변경: Codex | 2026-12-13T09:45:03+09:00 | PSD 마스크 사본과 스마트 오브젝트 가져오기 경고 기록.
