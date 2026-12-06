# Image > Adjustments의 즉시 색상 보정 계약

상태: 소스에 구현했다. [Photoshop의 Invert와 Desaturate](https://helpx.adobe.com/photoshop/desktop/adjust-color/color-effects-techniques/apply-special-color-effects-to-images.html)는 상세 조작 화면 없이 현재 레이어에 적용하므로 이번 목표에 포함한다. `Invert`는 RGB 각 채널의 부호를 반전하고 `Desaturate`는 HSL 명도의 회색을 적용한다. 부분 투명도와 완전 투명 픽셀의 숨은 색상은 보존한다.

현재 프레임의 하나의 보이는 래스터 레이어만 편집한다. 재생 위치가 구간 끝에 있으면 화면에 보이는 마지막 프레임을 편집한다. 선택이 있으면 문서 좌표의 부분 선택값만큼 결과를 혼합하고 선택 자체는 유지한다. 잠금, 잘못된 프레임, 여러 레이어 선택, 지원하지 않는 자산과 실패는 문서·원본 자산·이력을 바꾸지 않는다. 공유 래스터와 다른 프레임은 변경하지 않으며, 결과는 하나의 문서 트랜잭션으로 게시해 Undo·Redo를 지원한다. 동일 결과는 이력을 추가하지 않는다.

네 데스크톱 메뉴 경로와 C++·독립 Python·MCP 세션은 iiGraphicAdjust의 동일한 보정 기능을 사용한다. 단축키는 Invert의 Command/Control+I 및 Desaturate의 Command/Control+Shift+U이다. 선택을 적용한 Equalize는 Photoshop에서 계산 범위 선택을 요구하며 별도로 처리한다. 매개변수·미리보기 화면이 필요한 보정은 상세 조작 화면 보류 목록에 둔다.

자동 검사는 원색과 부분 투명도, 숨은 색상, 부분 선택, 선택 없는 상태, 공유 자산, 잠금, 잘못된 프레임, 타일 경계, Undo·Redo 및 네 메뉴 백엔드와 독립 에이전트의 일치를 확인한다. 시스템 리소스나 실제 앱과 GUI는 실행하지 않는다.

검증: 현재 누적판의 macOS 집중 자동 검사 16/16을 통과했고 앞선 누적판의 macOS 전체 앱 빌드가 성공했다. 현재 누적판의 전체 빌드·회귀 및 Windows·Linux 교차 빌드는 진행 중이다. 실제 앱, 대상 플랫폼 실행과 수동 GUI 검사는 하지 않았다.

Equalize의 선택 및 전체 이미지 적용 범위와 에이전트 계약은 [별도 문서](IMAGE_EQUALIZE.md)를 따른다.
