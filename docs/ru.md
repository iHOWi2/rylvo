# Rylvo · Быстрый старт

Rylvo («Рилво») — прототип 3D-движка с управлением из терминала. [Tarn](../examples/tarn.json) — горное озеро днём, [Cove](../examples/cove.json) — бухта с маяком и парусником на рассвете. Можно менять сцену через JSON, запускать симуляцию и получать кадры с GPU.

![Горное озеро Tarn, кадр Rylvo на Android](../assets/tarn.svg)

## Termux и Linux

Нужны Git, CMake 3.20+, Make, компилятор C++20 и интернет при первой настройке. В Termux используется системный OpenGL ES 3, запускать графическую оболочку не нужно. В Linux для сборки нужны заголовки X11, для рендера — OpenGL 3.3 и дисплей X11 или Xvfb.

```bash
git clone https://github.com/iHOWi2/rylvo.git
cd rylvo
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2
./build/rylvo render examples/cove.json frame.png 1280 720
./build/rylvo render examples/tarn.json tarn.png 1920 1080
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

В режиме `serve` команда `{"op":"patch","data":{"daylight":1,"fov":34}}` включает дневное освещение и сужает поле зрения. `daylight` меняется от 0 (рассвет) до 1 (день), вертикальный угол `fov` — от 20° до 85°. Для лесистого холма с каменистым берегом используй `kind: "woodland"`.

## Windows

Нужны Visual Studio 2022 с компонентами C++, Git, CMake и драйвер OpenGL 3.3. Из каталога проекта в PowerShell:

```powershell
cmake -S . -B build
cmake --build build --config Release --parallel 2
.\build\Release\rylvo.exe play examples/cove.json
```

В Windows и Linux команда `play` открывает окно: WASD — перемещение камеры, стрелки влево и вправо — поворот, Esc — выход. В Termux пока доступен рендер в PNG.

## Измерения

`./build/rylvo bench examples/cove.json 300 1280 720` прогревает рендер одним кадром и запускает 300 шагов симуляции с отрисовкой. Движок ждёт завершения работы GPU каждые восемь кадров и в конце серии. `1000 / mean_ms` — среднее число кадров в секунду без вывода на экран, чтения пикселей и записи PNG. `samples` показывает кратность сглаживания, `submitted_triangles` — число треугольников после отсечения за пределами обзора в основном проходе.

Камера при замере неподвижна. В Tarn вода движется, а карту теней и отражение можно использовать повторно. В Cove из-за движения лодки они обновляются каждый кадр. Сравнивай результаты при одинаковой сцене, разрешении, числе кадров и температуре устройства.

На TECNO KJ6 (Mali-G57 MC2) с 4× MSAA за 300 кадров получились такие средние значения без вывода на экран:

| Сцена | 1280×720 | 1920×1080 |
| --- | ---: | ---: |
| Tarn | 15,06 мс (66,4 кадра/с) | 29,74 мс (33,6 кадра/с) |
| Cove | 16,11 мс (62,1 кадра/с) | 24,88 мс (40,2 кадра/с) |
