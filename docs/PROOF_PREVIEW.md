# 화면 교정과 색역 경고 계약

상태: 지원되는 창별 교정 프리셋, Proof Colors와 색역 경고를 메뉴·캔버스 및 독립 에이전트에 연결했다. [Photoshop 교정](https://helpx.adobe.com/lu_en/photoshop/using/proofing-colors.html)은 창별 교정 프리셋을 선택하고 `Proof Colors`로 화면 시뮬레이션을 전환한다. [색역 경고](https://helpx.adobe.com/photoshop/desktop/adjust-color/color-modes/identify-and-correct-out-of-gamut-colors.html)는 선택된 출력 조건에서 재현할 수 없는 픽셀을 덮어 표시한다. `Proof Setup > Custom…`의 상세 설정 화면은 별도로 보류한다.

기존 프리셋 선택, 교정 전환 및 색역 경고 전환은 즉시 실행하는 명령이다. 창마다 독립된 교정 프리셋과 표시 상태를 소유하고 메뉴의 체크 상태를 갱신한다. 색상 변환은 문서 프레임의 합성 결과에만 적용하며 문서 픽셀, 레이어, 파일, 선택 및 실행 취소 이력을 변경하지 않는다. 선택 테두리, 안내선, 격자, 슬라이스, 도구와 UI 색상은 교정 대상이 아니다.

렌더링된 입력의 색 공간, 표시 출력 프로파일, 교정 출력 프로파일, 렌더링 의도와 검정점 보정은 창 소유자가 명시한다. iiColorManager의 `SoftProofTransform`과 `GamutWarningMaskGenerator`를 사용하며 경고 색과 투명도는 교체 가능한 리소스 정책에서 받는다. 특정 프린터나 모니터의 프로파일을 보유하지 않으면서 정확한 장치 교정이라고 주장하지 않는다. 프로파일 누락·불일치·손상과 연산 예산 초과는 기존 화면과 상태를 보존한 채 오류로 보고한다.

작업 색상 공간과 프리셋은 명시적이고 검증 가능한 ICC 프로파일 데이터에만 연결한다. `Working CMYK`, 분판, 기존 RGB, 모니터 RGB 및 색각 보정 프리셋은 각 프로파일과 표시 의미가 구현·검증된 경우에만 활성화한다. 교정 후보인 FOGRA39L CMYK 프로파일은 [CTAN colorprofiles](https://ctan.org/tex-archive/support/colorprofiles) 원본이며 SHA-256은 `b35713ef7eff09349d4c3249e5f377736d06d8a2671c54712971a3546bf17c57`이다. 원본 라이선스와 제작자 고지는 `resources/licenses/FOGRA39L-CTAN-README.txt`에 보존한다. 다른 출력 조건을 현재 작업 조건인 것처럼 표시하지 않는다. 창 크기·배율·프레임·편집·프로파일 변경에 따라 표시 캐시를 무효화한다.

C++와 독립 Python·MCP 에이전트는 명시적인 색상 데이터와 한도를 전달하고 변환 결과 또는 오류를 받는다. 테스트는 원본 불변성, 두 창의 독립 상태, RGB와 CMYK 교정의 색상 차이, 실제 색역 밖 픽셀·알파, 프리셋 전환, 캐시 무효화, 비호환·누락 프로파일과 예산 실패를 확인한다. 타깃 운영체제 교차 빌드와 실제 실행 검증은 구분한다.
