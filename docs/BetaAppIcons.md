# Congregation 베타 앱 아이콘

베타 아이콘은 정식 아이콘을 대체하지 않는 별도 빌드 입력이다. 원본 시안은
`resources/AppIcon/Beta/Congregation-beta-concept.png`, 플랫폼별 결과는
`resources/AppIcon/Beta/generated/`에 둔다. 시안은 기존 아이콘을 바탕으로
이미지 생성 도구가 다시 그린 것이므로 원본 벡터와 선·비율이 완전히 같지는 않다.

선택 디렉터리에는 `common/Congregation.png`, `macos/Appicon.icns`,
`windows/Appicon.ico`와 원본·결과 SHA-256을 기록한 `manifest.json`이 필요하다.
베타 구성의 예시는 다음과 같다.

```sh
cmake -S . -B build -DCONGREGATION_APP_ICON_VARIANT_DIRECTORY="$PWD/resources/AppIcon/Beta/generated"
cmake --build build --config Release --target Congregation
ctest --test-dir build -C Release -R 'Congregation.(app_icon|beta_app_icon)' --output-on-failure
```

`CONGREGATION_APP_ICON_VARIANT_DIRECTORY`를 지정하지 않은 새 구성은 기존 정식
아이콘을 사용한다. 기존 캐시에서 정식 아이콘으로 돌아가려면 구성할 때
`-U CONGREGATION_APP_ICON_VARIANT_DIRECTORY`를 사용한다. 선택한 세트는
macOS 번들과 Windows 실행 파일 리소스에 적용된다. 패키지 서명, Apple 공증,
Microsoft Store 제출은 아이콘 선택과 별도로 검증한다.
