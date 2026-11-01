# MegaChess для Knulli (Trimui Smart Pro, Allwinner A133P, 1280x720)

## 1. Сборка (на ПК с Linux, Ubuntu/Debian)
    sudo apt install gcc-aarch64-linux-gnu python3 python3-pil python3-numpy
    unzip megachess_a133p_src.zip && cd megachess
    sh rg35/build_a64.sh
Результат: `rg35/out_a64/megachess` (статический aarch64 ELF, без libc).
Вместо gcc можно clang: `CC="clang --target=aarch64-linux-gnu" sh rg35/build_a64.sh` (нужен lld).

## 2. Установка
    knulli/MegaChess.sh            ->  /userdata/roms/ports/MegaChess.sh
    knulli/MegaChess/              ->  /userdata/roms/ports/MegaChess/
    rg35/out_a64/megachess         ->  /userdata/roms/ports/MegaChess/megachess
Копировать можно по сети (\\KNULLI\share\roms\ports), по SFTP/scp (root, пароль linux) или картой памяти.
Затем в EmulationStation: Меню -> Настройки игр -> Обновить списки игр. MegaChess появится в «Ports».

## Звук
Лаунчер `MegaChess.sh` запускает `aplay` и передаёт ему звук через FIFO `/tmp/megachess_audio`, так что звук идёт через системное
устройство Knulli по умолчанию (даже если звуковую карту держит звуковой сервер). Нужно обязательно копировать **новый** `MegaChess.sh`.
Если `aplay` недоступен, игра пробует писать в ALSA напрямую (карты 0-2).
В `megachess.log` смотрите строки `audio:`.

## Уровни
Уровень 6 - максимальный: 3 минуты на ход (поиск ~11 полуходов на A53). Уровень 5 теперь ограничен 45 секундами
(раньше был без лимита). Остальные уровни без изменений. Ход можно завершить досрочно кнопкой «сейчас» (как и раньше).

## 3. Если что-то не так
- `uname -m` по SSH должно вернуть aarch64. Если armv7l - собирайте `sh rg35/build_arm.sh` (clang + ld.lld).
- Чёрный экран: смотрите `/userdata/roms/ports/MegaChess/megachess.log` (строки `fb:`).
- Нет управления: в игре выберите «Настройки -> Настройка кнопок».
- Звук необязателен: если карта занята системой, в логе будет `audio: none`.
