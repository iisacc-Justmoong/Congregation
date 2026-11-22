# 브러시 블렌딩 모드

Brush 도구의 설정에서 Normal, Multiply, Screen, Overlay를 선택한다. 이 값은 레이어 합성 모드와 별개로 브러시가 칠하는 픽셀의 합성 방식에 적용된다. 기본값은 Normal이다.

선택기는 기존 `brush-blend-mode` 도구 설정을 사용한다. 설정 저장 시 다른 도구 파라미터와 함께 보존되며 `ToolSettings::brush`가 활성 브러시의 래스터라이저에 전달한다. 다른 브러시 계열의 기존 블렌딩 선택기는 해당 도구별 설정을 유지한다.
