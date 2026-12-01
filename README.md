# MegaChess для Knulli (Trimui Smart Pro)

Порт шахмат MegaChess на приставку **Trimui Smart Pro** (Allwinner A133P, AArch64, экран 1280×720) под **Knulli**.
Статический бинарник без libc: рисует прямо в `/dev/fb0`, управление через evdev, звук через `aplay`.

## Что сделано
- Нативный экран 1280×720: интерфейс масштабируется ×1.5 (960×720 по центру), в полноэкранном режиме доска 720×720.
- Фигуры перегенерированы в 84×84 (4 набора), сглаженный шрифт.
- Уровни сложности 1–6: на уровне 6 ИИ думает до 3 минут, на уровне 5 - до 45 секунд.
- Плавная анимация хода (по времени, с easing, кэш кадра).
- Звук: игра пишет PCM в FIFO `/tmp/megachess_audio`, `aplay` в лаунчере играет его через системное устройство.

## Сборка (Linux, Ubuntu/Debian)
    sudo apt install gcc-aarch64-linux-gnu python3 python3-pil python3-numpy
    sh rg35/build_a64.sh
Результат: `rg35/out_a64/megachess`. Вместо gcc можно clang: `CC="clang --target=aarch64-linux-gnu" sh rg35/build_a64.sh`.

## Установка на Knulli
    knulli/MegaChess.sh        ->  /userdata/roms/ports/MegaChess.sh
    knulli/MegaChess/          ->  /userdata/roms/ports/MegaChess/
    rg35/out_a64/megachess     ->  /userdata/roms/ports/MegaChess/megachess
Затем в EmulationStation: Меню -> Настройки игр -> Обновить списки игр. Подробности: `INSTALL_KNULLI_RU.md`.

## Структура
- `megachess.c`, `megachess.h` - шахматный движок (целочисленный C, без libc)
- `rg35/app.c` - интерфейс и игровая логика
- `rg35/plat_a64.c`, `rg35/rt64.c` - платформенный слой и мини-рантайм для aarch64 (Knulli/A133P)
- `rg35/plat_arm.c`, `rg35/rt.c` - исходный 32-битный слой для RG35XX
- `rg35/plat_host.c` - хостовая версия для отладки (скриншоты, WAV-дамп)
- `rg35/gen_sprites.py` - генератор спрайтов (`SPR_SIZE=84`)
- `knulli/` - лаунчер и папка для установки

Авторство: шахматный движок и основная игровая логика разработаны мной. Первоначальная версия была создана для GarlicOS, после чего проект был адаптирован и расширен для KNULLI/AArch64. 
