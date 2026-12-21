# Работа с FootBot4_Firmware

Репозиторий STM32 колёсного FootBot 4 (SSL), не Booster K1 / PAcmaHS. Документы описывают `fb4/uart-canfuoco`, где управление идёт через Raspberry Pi (UART4) и CANFuoco. Не считать `main` / `main_rev1.1` эквивалентными. [README](README.md) для знакомства, [архитектура](docs/architecture.md) для общей схемы.

## Маршруты по задачам

| Что нужно изменить | Где начать (файл и символ) | Чем проверить без робота |
|---|---|---|
| Добавить телеметрию STM → PC | [`uart_control.hpp`](src/devices/uart_control/uart_control.hpp): `TxTelemetry` / `TxStatus`; [`uart_control.cpp`](src/devices/uart_control/uart_control.cpp): `send_telemetry` / `send_status`; [полный маршрут до protobuf и serviz](docs/uart-protocol.md#обратный-путь-и-добавление-поля-телеметрии) | Размеры, фикстуры байтов обеих сторон, protobuf round-trip; сборка |
| UART-парсер, watchdog, команды | [`uart_control.cpp`](src/devices/uart_control/uart_control.cpp): `recv_irq`, `fetch`, `process_command`, `stop_robot`; [`uart.cpp`](src/drivers/uart/uart.cpp): `getc` | [Офлайн UART](docs/build-and-checks.md#проверка-uart-без-платы), не `uart_test.py` |
| Движение, угол, предельные скорости | [`robot.cpp`](src/devices/robot/robot.cpp): `sense`, `plan`, `act`; [`device_manager.cpp`](src/devices/device_manager.cpp): `robot_settings`; [`chassis.cpp`](src/devices/chassis/chassis.cpp): `setVel` | Хост-проверка логики; сборка |
| CAN-приводы, коэффициенты и температуры | [`bldc.cpp`](src/devices/bldc/bldc.cpp): `pollFeedback`, `setDriveSettings`, `setDriveVel`; [`can.cpp`](src/drivers/can/can.cpp) | Фикстуры CAN и проверка целевой сборки; аппаратные свойства отдельно |
| Питание, кикер или датчик мяча | [`battery.cpp`](src/devices/battery/battery.cpp), [`kicker.cpp`](src/devices/kicker/kicker.cpp), [`Robot::act`](src/devices/robot/robot.cpp), [плата и пороги](docs/hardware.md) | Хост-фикстуры, сборка; реальный силовой стенд только отдельно |
| OLED, кнопки, тесты, блокировки | [`menu.hpp`](src/apps/screen/menu.hpp), [`screen.cpp`](src/apps/screen/screen.cpp): `update`, `Robot::set_control_locked`, [меню](docs/oled-menu.md) | `sh tests/host/run.sh` (см. известное состояние), сборка |
| Пины и периферия | [`driver_manager.cpp`](src/drivers/driver_manager.cpp), [`device_manager.cpp`](src/devices/device_manager.cpp), [плата](docs/hardware.md) | Сверка схемы и конфигурации, сборка |
| Какой STM32-бинарник попадёт в пакет | [`platformio.ini`](platformio.ini), [`get_version.py`](get_version.py), [релизы](docs/releases.md): проверять тег **fb4-robot**, не произвольный HEAD раннера/CI asset | Сверить gitlink + `firmware.json` и хеш `firmware.bin`; для готового пакета manifest и байты |
| CI / версия прошивки | [`.github/workflows/release.yml`](.github/workflows/release.yml), [сборка](docs/build-and-checks.md) | `pio run -e disco_f429zi`; пуш запускает CI с созданием релиза даже для документации |

## Границы ответственности и версии

- STM32: сенсоры, исполнительные механизмы, локальное управление, CAN, аварийные условия, UART. UART4 занят RPi; не включай на нём shell и logger, не ориентируйся на неактивный NRF24.
- [fb4-runner](https://github.com/SPbUnited/fb4-runner): UDP/vision, действия, UART-кодек, protobuf, пульс. Проверяй именно совместимую ветку/коммит. Master `fd6683c` без team несовместим с firmware `598e324`; `dev` `9bc926b` на момент аудита совместим. См. [срез версий](docs/releases.md#срез-совместимости-на-2026-12-21).
- [ssl_packet_package](https://github.com/SPbUnited/ssl_packet_package) задаёт protobuf на сетевом стыке; [PAcmaCS](https://github.com/SPbUnited/PAcmaCS) управляет/показывает диагностику и собирает пакеты; [fb4-robot](https://github.com/SPbUnited/fb4-robot) хранит релизные gitlinks и байты; [fb4-updater](https://github.com/SPbUnited/fb4-updater) ставит и откатывает пакет. Соседние проекты читать для проверки, не менять без отдельного поручения. Старая схема `runner/firmware/` не действует для новых тегов.

## Рабочие правила

1. До правок проверь ветку, SHA, remotes, рабочие изменения и закреплённые зависимости. Выбирай базу для конкретного репозитория и задачи, не универсальный `dev`.
2. Работай в отдельной ветке или worktree. Не переключай общий checkout, не очищай и не перезаписывай чужие правки.
3. При делегировании укажи базовый SHA, рабочую папку, границы файлов и ожидаемые проверки. Назначь одного ответственного за интеграцию и пуш.
4. Для исправления бага сначала воспроизведи сбой, затем подготовь воспроизводимый регрессионный тест. По возможности покажи падение до фикса и прохождение после. Сохраняй полезные тесты/фикстуры в каталоге `manual_checks/` с командой запуска и ожидаемым результатом; агент запускает их локально. Не подключай новые тесты к CI, общему автопрогону, default test target или автоматическому обнаружению. Проверь, что каталог не подхватывается шаблонами (см. [проверки](docs/build-and-checks.md)). Старые автотесты и конфигурацию не меняй.
5. Выбирай проверку по типу правки: для протокола обе стороны стыка, для логики хост-проверки, для сборки целевая конфигурация. Ради текста не поднимай стенд.
6. Различай сборку, проверку на фикстуре, симуляцию и проверку на железе. Содержимое пакета не доказывает версию на роботе. Не соединяйся с роботом, не прошивай и не запускай обновление без согласования отдельно.
7. Под конец крупной работы перепиши устаревшие разделы в той же ветке до пуша; перед релизом сверь ещё раз. Проверяй команды, параметры по умолчанию, ограничения, связи компонентов и способы проверки по итоговому коду. Убирай устаревшие шаги, не дублируй их. Если мелкая правка ничего из описанного не меняет, документацию не трогай.
8. Если коммиты согласованы, делай один логический результат на коммит. Фикс и его ручная проверка обычно идут вместе. Добавляй только свои файлы или фрагменты, проверяй staged diff.
9. Названия веток: `feat/`, `fix/`, `docs/`, `ci/`, `test/`, `refactor/` или `chore/` + короткое английское имя. Не используй имена агентов, моделей и инструментов.
10. При разрешённом пуше явно укажи репозиторий и целевую ветку, после пуша сверь удалённый SHA с локальным. Не делай force-push, merge или релиз без отдельного указания. Учти автоматический release workflow на push.
11. В отчёте перечисли результат, реально выполненные команды, окружение и ограничения. Отдельно укажи, что не проверено и почему.
12. Останавливай только свои процессы, контейнеры и стенды. Не трогай пользовательские или чужие сессии.
