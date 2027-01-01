# Rylvo · Быстрый старт

Rylvo («Рилво») — прототип 3D-движка с управлением из терминала. В примере `cove.json` есть парусная лодка, маяк и бухта с процедурными горами. Можно менять сцену через JSON, запускать симуляцию и получать кадры с GPU.

## Termux и Linux

Нужны Git, CMake 3.20+, Make, компилятор C++20 и интернет при первой настройке. В Termux используется системный OpenGL ES 3, запускать графическую оболочку не нужно. В Linux для сборки нужны заголовки X11, для рендера — OpenGL 3.3 и дисплей X11 или Xvfb.

```bash
git clone https://github.com/iHOWi2/rylvo.git
cd rylvo
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2
./build/rylvo render examples/cove.json frame.png 1280 720
```

В Termux открыть кадр можно через `termux-open frame.png`. Запуск `./build/rylvo serve examples/cove.json` оставляет движок в памяти. Отправляй по одной команде на строку:

```jsonl
{"op":"inspect","id":"skiff"}
{"op":"patch","data":{"sun":-0.1,"entities":{"skiff":{"velocity":[1,0,0]}}}}
{"op":"step","frames":120}
{"op":"render","file":"moved.png"}
{"op":"save","file":"moved.json"}
```

За 120 тактов лодка пройдёт две единицы по X. Для выхода закрой stdin (Ctrl+D). [Описание команд и полей](protocol.md).

## Windows

Нужны Visual Studio 2022 с компонентами C++, Git, CMake и драйвер OpenGL 3.3. Из каталога проекта в PowerShell:

```powershell
cmake -S . -B build
cmake --build build --config Release --parallel 2
.\build\Release\rylvo.exe play examples/cove.json
```

В Windows и Linux команда `play` открывает окно: WASD — перемещение камеры, стрелки влево и вправо — поворот, Esc — выход. В Termux пока доступен рендер в PNG.

## Измерения

`./build/rylvo bench examples/cove.json 300 1280 720` прогревает рендер и запускает 300 шагов симуляции с отрисовкой. Поле `mean_ms` — среднее время кадра в этой серии. Оно не включает вывод на экран или запись PNG. Сравнивай результаты при одинаковом разрешении, числе кадров и температуре устройства.
