# LiaDown

Воксельная песочница-разрушение в духе Teardown для Android (и десктопа для отладки).
Свой движок на C++17 + OpenGL ES 3.0 без игровых фреймворков: NativeActivity без Java-кода,
собственный рендерер (тени, воксельные чанки с AO, частицы), процедурный звук и UI.
Модели инструментов и воксельные пропсы сгенерированы через **Sculta** (headless-моделлер, `sculta-3d`).

## Что есть в игре

- **Песочница** — разрушаемый воксельный мир 160×64×160 вокселей (1 воксель = 12.5 см):
  здания, ящики, бочки, генератор, тотем, машина, фонари, кристалл.
- **Миссия «Ликвидация»** — 3 цели (генератор, тотем, кристалл) за 240 секунд.
- **Инструменты**: кувалда, дробовик, ракета (радиус взрыва, цепная детонация бочек), скульптор
  (вырезает/добавляет воксели лучом).
- Осколки с физикой, дым, искры, тряска камеры, вибрация, синтезированные звуки.
- Настройки: качество графики (низкое/среднее/высокое), тени от солнца, чувствительность, звук —
  сохраняются в `settings.cfg` во внутренней папке приложения.

## Управление

| Действие | Как |
|---|---|
| Движение | виртуальный джойстик в левой нижней части экрана |
| Обзор | свайп справа (не по кнопкам) |
| Применить инструмент | тап по зоне обзора или кнопка «ОГОНЬ» |
| Прыжок | кнопка «ВВЕРХ» |
| Сменить инструмент | «пилюли» внизу: КУВАЛДА / ДРОБОВИК / РАКЕТА / СКУЛЬПТОР |
| Пауза / «Назад» | кнопка в правом верхнем углу или системная кнопка «Назад» |

## Структура

```
src/
  common.h           математика, TouchEvent, интерфейс Platform
  main.cpp           общий цикл runGame(Platform&)
  game.cpp/.h        геймплей: меню, инструменты, взрывы, цели, частицы, HUD
  game_impl.h        тело Game::Impl (GameBase), константы, позы инструментов
  world.cpp/.h       воксельный мир, чанки 16³, меширование с AO, carveSphere, штамповка пропсов
  render.cpp/.h      GLES3-рендерер: шейдеры, тени, instanced-частицы, SDF-UI, растровый шрифт
  audio.cpp/.h       синтез всех звуков в память (без аудиофайлов)
  platform_desktop.cpp  отладочный харнесс: EGL pbuffer, скриптовый ввод, скриншоты PPM
  platform_android.cpp  NativeActivity: EGL/GLES3, ввод через AInputQueue+ALooper, AAudio, JNI (вибрация, immersive)
assets/
  models.bin         модели инструментов (LMD1, из Sculta GLB)
  props.bin          воксельные пропсы (LVX1, из Sculta GLB)
  font.bin           растровый шрифт (LDF1, 207 глифов)
scripts/
  models/*.sculta          исходники Sculta: hammer, shotgun, launcher, sculptor
  models/props/*.sculta    crate, barrel, generator, totem, lamp, car
  sculta_pack.mjs          GLB → assets/models.bin + assets/props.bin (Node, без зависимостей)
  gen_font.py              генератор шрифта (PIL + системные TTF)
  gen_icon.py              иконка приложения (res/mipmap-*/ic_launcher.png)
tools/sculta/        локально установленный sculta-3d
AndroidManifest.xml  манифест (package com.liadown.game, minSdk 28, targetSdk 35)
build_apk.sh         сборка APK: NDK clang++ → aapt2 → zip → zipalign → apksigner
```

## Десктопная сборка (для отладки)

Нужны `g++` и `libegl1-mesa-dev`/`libgles2-mesa-dev`.

```bash
g++ -std=c++17 -O2 -Wall -Wno-unused-function -Wno-unused-variable -Isrc \
    src/audio.cpp src/world.cpp src/render.cpp src/game.cpp src/main.cpp src/platform_desktop.cpp \
    -o build/liadown_desktop -lEGL -lGLESv2
```

Запуск: `build/liadown_desktop <script.txt> [outDir]` — харнесс проигрывает скрипт ввода
(`wait N`, `tap x y`, `down/move/up`, `back`, `shot name`, `quit`) в design-координатах 1280×720
и пишет кадры в PPM. Переменные окружения: `LD_W`, `LD_H`, `LD_ASSETS`, `LD_DATA`, `LD_DT`,
`LD_STAY`, `LD_NOHINT` (скрыть подсказку), `LD_SPAWN="vx vy vz yaw pitch"` (старт игрока).
На Android эти переменные не читаются.

## Сборка APK

Нужны Android SDK (platform android-35, build-tools 36), NDK r28+, JDK (`keytool`), `zip`.

```bash
./build_apk.sh                  # arm64-v8a + x86_64 → build/LiaDown.apk
ABIS="arm64-v8a" ./build_apk.sh # только ARM (релиз для устройства)
adb install -r build/LiaDown.apk
```

Скрипт сам компилирует `libliadown.so` для каждого ABI (`-O2 -static-libstdc++ -Wl,-z,max-page-size=16384`),
линкует ресурсы и ассеты через `aapt2`, упаковывает `.so` без сжатия, выравнивает `zipalign -P 16 4`
и подписывает отладочным ключом `build/keystore/debug.keystore`. Случайный пароль ключа
генерируется при первой сборке в `build/keystore/keystore.pass` и в вывод не попадает.
Ключ лежит вне `build/android`, поэтому переживает чистые сборки — подпись не меняется.

### Сборка в облаке (GitHub Actions)

Собирать локально не обязательно: APK собирается в GitHub Actions на `ubuntu-latest`.

1. Workflow `.github/workflows/build-apk.yml` запускается при каждом пуше в `main`
   и вручную: **Actions → Build APK → Run workflow**.
2. Готовый файл лежит в артефактах запуска: **Actions → Build APK → последний запуск → Artifacts → `LiaDown-apk.zip`**.
3. Шаги сборки выполняет `ci_build.sh`: ставит недостающие NDK 28.2.13676358, `build-tools;36.0.0`,
   `platforms;android-35`, Pillow и шрифт DejaVu; генерирует модели/пропсы из `scripts/models/*.sculta`
   через `sculta-3d`, упаковывает `assets/models.bin` и `assets/props.bin`, делает шрифт и иконку,
   затем запускает `build_apk.sh`. Ключ подписи кэшируется (`actions/cache`, `build/keystore`),
   поэтому все облачные сборки имеют одинаковую подпись.
4. В репозитории нет бинарников и сгенерированных файлов — только текстовые исходники
   (см. `.gitignore`); всё остальное пересоздаётся в CI.

## Пересборка ассетов через Sculta

`sculta-3d` установлен локально в `tools/sculta` (npm-пакет `sculta-3d`, WASM).

```bash
S=tools/sculta/node_modules/.bin/sculta-3d
# модель → GLB (+ превью PNG)
$S eval --strict --out build/models/prop_crate.glb --render build/models/prop_crate.png \
    --view quad --size 480 scripts/models/props/crate.sculta
# все GLB из build/models → assets/models.bin и assets/props.bin
node scripts/sculta_pack.mjs build/models assets
python3 scripts/gen_font.py     # шрифт (если менялся набор глифов)
python3 scripts/gen_icon.py     # иконка
```

Соответствие файлов: `scripts/models/*.sculta` → `build/models/<имя>.glb` (инструменты, попадают в `models.bin`),
`scripts/models/props/*.sculta` → `build/models/prop_<имя>.glb` (пропсы, попадают в `props.bin`).
Один воксель пропса = один воксель мира. Координаты Sculta (Z-up) переводятся в glTF Y-up как `(x, z, −y)`;
инструменты моделируются вдоль +X. Цвета вершин пишутся линейными (как палитра вокселей).

## Производительность: что сделано

- Меширование чанков 16³ в фоновом режиме (грязные чанки перестраиваются порциями за кадр),
  загрузка в GL отложенная; AO запечён в цвета вершин.
- Тени — один глубинный проход по чанкам; качество графики переключает тени и дальность прорисовки.
- Частицы/осколки — один instanced-вызов на тип.
- UI рисуется SDF-прямоугольниками и атласом шрифта, без текстурных файлов.
- Звук — AAudio в low-latency режиме, синтез PCM в памяти при старте.

## Проверено / не проверено

- Проверено на десктопе (Mesa/EGL, софтверный растеризатор): меню, все 4 инструмента, разрушение,
  миссия, взрывы, UI.
- Проверено на эмуляторе (x86_64, SwiftShader, разрешение 1280×720): установка и запуск APK,
  чтение ассетов из APK, EGL/ES3-контекст, запуск AAudio, меню, вход в «Играть», переключение
  инструмента (РАКЕТА), выстрел и взрыв с разрушением вокселей, BACK → пауза, BACK → продолжить,
  пауза → «В МЕНЮ». Ввод работает через `AInputQueue` + `ALooper`.
- **Не проверено**: FPS и стабильность на реальном ARM-устройстве с Adreno/Mali (на эмуляторе
  ~10 FPS из-за софтверного SwiftShader на 2 ядрах; сам гость периодически перезагружается по
  Watchdog из-за нехватки памяти хоста — к приложению это отношения не имеет), работа вибрации,
  слышимость звука и сохранение `settings.cfg` на живом устройстве (в эмуляторе экран настроек
  и сохранение проверены только на десктопе).
