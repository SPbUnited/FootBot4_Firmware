# Сборка и проверки без робота

Для документации и большинства изменений логики достаточно локальной проверки. Не подключай плату, не запускай программу раннера с реальным serial, не прошивай и не запускай updater в обычном режиме без отдельного поручения.

## Конфигурация сборки

Рабочая цель в [`platformio.ini`](../platformio.ini): `disco_f429zi`, `platform = ststm32` (в файле не закреплена), `framework = stm32cube`, MCU STM32F429ZIT6, 180 МГц, HSE 12 МГц, `build_type = debug`, `-std=c++1z` (C++17). `STM32F429ZITX_FLASH.ld` уже содержит секции letter-shell. Зависимости исходников включены в `lib/`; активных внешних `lib_deps` нет. Для CI пакета `fb4-robot` проверена отдельная конфигурация PlatformIO `6.2.0`, `ststm32@20.1.0` (см. [релизы](releases.md)). Обычная сборка и CI самой прошивки платформу в этой ветке не фиксируют: одинаковый SHA не гарантирует одинаковый образ при разных инструментах.

```sh
pio --version
pio run -e disco_f429zi
```

Если `pio` не в PATH, в типичной установке PlatformIO IDE на macOS он доступен как `~/.platformio/penv/bin/pio`. Установи недостающие зависимости PlatformIO в согласованном окружении. При аудите `pio run -e disco_f429zi` с копией локального кэша (`ststm32 19.6.0`, Core 6.2.0) остановился до компиляции: требовалось скачать `tool-scons ~4.41101.0`, сеть недоступна (`HTTPClientError`). Сборка не подтверждена. Для выбора программатора в `platformio.ini` активны `upload_protocol = stlink`, `debug_tool = stlink`; закомментированные настройки J-Link показывают альтернативу, не значение по умолчанию. Не выполняй `pio run --target upload` / `pio debug` без согласованного подключения к плате. `monitor_port` лишь локальная настройка `/dev/tty.usbserial-0001`, `monitor_speed = 115200`, UART4 протокольный, а не терминал.

`main.cpp` использует C++; для IRQ с именами, которые ищет стартовый код, требуется `extern "C"`. См. [пример проблемы HAL_Delay](https://community.platformio.org/t/hal-delay-infinite-loop-due-to-return-0-from-hal-gettick/45129). Исторические изменения линкера и include: [заметки](build-notes.md).

## Существующие хост-тесты

```sh
sh tests/host/run.sh
```

Скрипт сам создаёт временный каталог, компилирует `menu_test`, `robot_lock_test`, `screen_test` с `c++ -std=c++17`, без PlatformIO, платы и сети. Не путай `tests/host` с PlatformIO `test/` (его в ветке нет). В рабочей конфигурации на 2026-12-21 (macOS, Apple Clang) исходный `598e324` уже имеет результат: `menu/button tests passed`, затем assertion в `robot_lock_test.cpp:58`, код 134, до screen скрипт не дошёл. Это известное расхождение теста/реализации, не исправлено в документационном изменении. Не объявлять весь набор зелёным и не менять старую конфигурацию ради текста.

Экран можно проверить отдельной существующей командой из `run.sh` (без изменения теста):

```sh
(
  build_dir=$(mktemp -d /tmp/footbot-screen.XXXXXX)
  trap 'rm -rf "$build_dir"' EXIT
  c++ -std=c++17 -Itests/host/ui_fakes -Isrc '-DFIRMWARE_VERSION="very-long-firmware-version-for-scroll-test"' tests/host/screen_test.cpp src/apps/screen/screen.cpp -o "$build_dir/screen_test"
  "$build_dir/screen_test"
)
```

Ожидается `screen integration tests passed (mock OLED/storage)`; это тест фейков, не дисплея. Подробности покрытия и аппаратного этапа в [меню OLED](oled-menu.md).

## Проверка UART без платы

В текущем `tests/host/run.sh` нет C++ теста UART. `uart_test.py` в корне устарел: открывает `/dev/ttyACM0`, посылает команды формата `<5eB?` и читает 5 байт `<Be??` без framing/XOR. Не запускать его как офлайн-тест. `fb4-runner/tests/uart_check.py` также обращается к настоящему UART и может двигать робота.

Без подключения можно проверить Python-кодек обеих сторон формата на совместимом раннере. Подставь локальный checkout SPbUnited/fb4-runner с team (например `dev` `9bc926b`, не старый `master` `fd6683c`). Команда использует только stdlib и `src/protocol/uart.py`, не импортирует `main.py`:

```sh
RUNNER=~/ssl/fb4-runner  # подставить нужную рабочую копию
PYTHONDONTWRITEBYTECODE=1 PYTHONPATH="$RUNNER/src" python3 -B - <<'PY'
import struct, math
from protocol.uart import (pack_command, pack_settings, make_frame, FrameParser,
                           CMD_FMT, TEL_FMT, SETTINGS_FMT, STATUS_FMT, STM_FORMATS)
assert (CMD_FMT, TEL_FMT, SETTINGS_FMT, STATUS_FMT) == ('<5eB??BB', '<Be??B', '<8f', '<12e')
cmd = pack_command(1., -2., .5, 2., 200., 2, True, False, 4, 1)
settings = pack_settings({'angle_k': .3})
assert len(cmd) == 17 and len(settings) == 34
commands = FrameParser({0xA5: CMD_FMT, 0x5A: SETTINGS_FMT})
bad = cmd[:-1] + bytes([cmd[-1] ^ 1])
assert commands.feed(b'noise' + bad + cmd[:4]) == []
frames = commands.feed(cmd[4:] + settings)
assert len(frames) == 2 and frames[0][1][-2:] == (4, 1)
assert math.isnan(frames[1][1][1])
tel = make_frame(struct.pack(TEL_FMT, 4, 200., True, False, 1))
status = make_frame(struct.pack(STATUS_FMT, *([24., 30., 40.] * 4)), 0x5B)
assert (len(tel), len(status)) == (8, 26)
parser = FrameParser(STM_FORMATS)
assert parser.feed(tel[:2]) == []
assert [sync for sync, values in parser.feed(tel[2:] + status)] == [0xA5, 0x5B]
print('UART Python fixtures OK')
PY
```

Это проверка Python и известных размеров/порядка полей, **не исполнение C++ UART-парсера**. Для исправления `UartControl::recv_irq` создай отдельную ручную регрессию: компилируй реальный `src/devices/uart_control/uart_control.cpp` вместе с `lib/half_float/half_float.cpp`, предоставив fake `uart_instance.getc`, `HAL_GetTick`, LED, Robot/BLDC/kicker/buzzer и CAN globals. Не просто копируй алгоритм парсера. Проверяй разбиение во всех позициях, шум/ложный sync, повреждённый XOR, восстановление, несколько команд (последняя побеждает), кадр settings между командами, NaN/defaults, буфер 256 и хвост, id/team и отсутствие команды 200/201 мс (settings не продлевает watchdog). Для телеметрии проверь точные байты STM/RPi, затем protobuf parsing/HasField и потребителей. Реальный UART DMA, time jitter и CAN таким тестом не подтверждаются.

## Где оставлять новые ручные тесты

Для будущих исправлений: корневой `manual_checks/` с узким отдельным скриптом, фикстурами, README с командой и ожидаемым результатом. Каталог сейчас предлагается как соглашение (не создавался при аудите). В этой ветке `platformio.ini` не меняет `src_dir`, `test_dir` и `test_filter`, сборка берёт `src/` и `lib/`; CI выполняет `pio run -e disco_f429zi`, а `tests/host/run.sh` явно перечисляет три теста. Проверяй эти настройки на текущем HEAD до добавления ручной проверки, чтобы новая папка не обнаруживалась автоматически. Старые тесты и конфигурацию не менять; не добавлять автоматических запусков новых тестов.

Результат сборки проверяет компиляцию/линковку и `static_assert`, хост-тест проверяет логику с фейками, фикстура протокола проверяет байты; интеграция на стенде/симуляция/железо отдельны. Не выдавай один результат за другой.
