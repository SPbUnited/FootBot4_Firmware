# UART с Raspberry Pi

Код: `src/devices/uart_control`. Парная сторона: [`src/protocol/uart.py` в SPbUnited/fb4-runner, dev](https://github.com/SPbUnited/fb4-runner/blob/9bc926b71cfbf609d5c19fed0a72429e69515892/src/protocol/uart.py). Форматы должны совпадать (`static_assert` проверяет размеры в STM32). См. [срез совместимости](releases.md).

UART4, 115200 baud, little-endian. Кадр: `[SYNC][payload][XOR от SYNC и всех байтов payload]`. Синхробайт определяет фиксированную длину, отдельного поля длины или версии нет; `e` = IEEE binary16, `f` = float32, `B`/`?` = один байт.

| Направление | Формат (Python struct) | Поля | Кадр |
|---|---|---|---|
| RPi → STM | `<5eB??BB` | vel_x, vel_y, w, dribbler, kicker [В] (fp16), kicker_mode, angle_mode, beep, robot_id, team | 17 байт, `0xA5` |
| STM → RPi | `<Be??B` | robot_id, напряжение кикера [В] (fp16), ball_deep, ball_front, team | 8 байт, `0xA5` |
| RPi → STM, настройки | `<8f` | angle_k, angle_b, max_linear_vel, max_linear_accel, max_angular_vel, max_angular_accel, wheel_vel_p, wheel_vel_i (float32); NaN: по умолчанию | 34 байта, синхробайт `0x5A` |
| STM → RPi, статус приводов | `<12e` | Для колёс 1–4 по три fp16: supply_voltage [В], pcb_temp [°C], motor_temp [°C]; NaN, если поле не обновлялось > 2 с или ещё не получено | 26 байт, `0x5B`, раз в секунду |

Если формат меняется, прошивку, раннер и teleop надо обновлять вместе: при несовпадающей длине кадры обычно не проходят XOR и не дают рабочей связи. XOR не гарантирует обнаружение всех ошибок; это не проверка версии протокола.

### Кадр настроек

Коэффициенты из стратегии (`SET_COEFFICIENTS` в `robot/control.proto`, поля STM32): `[0x5A][SettingsPacket][XOR]`, 34 байта. Раннер хранит коэффициенты и при наличии хотя бы одного STM32-поля шлёт кадр раз в секунду (и на изменение); после сброса STM получает их снова. `pack_settings` возвращает `None`, если таких полей нет вовсе; не считать это явным сбросом всех параметров.

- `angle_k`, `angle_b`: удержание курса: `w = ошибка × (angle_b + angle_k × |v|)`.
- `max_linear_vel`, `max_linear_accel`, `max_angular_vel`, `max_angular_accel`: ограничения в `Robot::act`.
- `wheel_vel_p`, `wheel_vel_i`: PID скорости колёс в моторах; отправляются по CAN (`setDriveSettings`) только при изменении.

NaN или отрицательное значение: значение по умолчанию (какое было до первого кадра настроек: из `device_manager.cpp` или EEPROM). Так кадр всегда задаёт полный набор, и убранный в стратегии коэффициент возвращается к умолчанию. Изменения пишутся в лог (`Settings from the RPi`). В EEPROM не сохраняется.

Напряжение кикера в обе стороны: вольты на конденсаторе. В команде это цель заряда: `0`: не заряжать, больше 330 В прошивка не даёт (`kicker::MAX_VOLTAGE`), отрицательное и NaN считает нулём. В телеметрии: измеренное напряжение: АЦП × 140 (делитель), предел измерения ≈462 В. Старое радио (nrf) по-прежнему шлёт уровень 0..15; `Robot::set_kicker_setting` переводит его в 100..330 В.

Угол: при `angle_mode = 0` `w`: угловая скорость [рад/с], гироскоп не участвует. При `angle_mode = 1` `w`: поворот [рад] от текущего курса, курс держится по гироскопу (BNO055). `w = 0` значит «держать курс»: цель запоминается в первом таком кадре (после `angle_mode = 0` или ненулевого `w`) и дальше не сдвигается, хотя кадры приходят каждые 10 мс. Раньше каждый кадр ставил цель «текущий курс + 0», и курс медленно уплывал.

После установления связи при отсутствии валидной **команды** `0xA5` более 200 мс (`kLinkTimeout_ms`) `fetch()` вызывает `stop_robot()`: цели скорости и дриблера идут в ноль, режим кикера `DISABLED`, писк выключается, угловая цель переходит в режим скорости. Кадры настроек не освежают watchdog. Не считать это мгновенным обесточиванием или гарантией разряда: `Robot::act` и `Kicker::update` отдельно применяют ограничения, блокировки и управление зарядом.

### beep

Пищалка на PF13 пассивная: звучит, только пока пин переключается. Его переключает прерывание TIM7 на 2 кГц (`src/drivers/buzzer`), главный цикл только включает и выключает звук. Пищит, пока приходят кадры с `beep = 1`, если не звучит тревога ([меню, светодиоды и пищалка](oled-menu.md)).

### robot_id

Авторитетное хранилище id робота: hostname RPi (`fb4-NN`). Меню пишет id в EEPROM STM, но при загрузке эта запись не используется. Обе стороны шлют свой id в каждом кадре:

- После загрузки у STM id нет (`0xFF`), на экране `--`. STM берёт id от RPi с первого кадра.
- Исключение: id поменяли в Settings на OLED. Тогда STM игнорирует id от RPi, пока RPi не пришлёт этот же новый id (RPi берёт id STM, если он отличается дольше 1 с, и переименовывается в `fb4-NN`).
- `robot_id = 0xFF` (и всё больше 15): у отправителя нет id, STM оставляет свой. Так шлёт teleop в режиме UART.

Ограничения:

- Id, выставленный в меню, пока раннер не запущен, живёт до сброса STM (меню записывает его в EEPROM, но загрузка эту запись для id не использует).
- В прежнем интерфейсе была звёздочка `*` для изменённого id, не гаснущая до перезагрузки. В текущем `submitPlayFrame` её нет.

### team

Команда SSL (синяя или жёлтая) нужна RPi, чтобы найти робота в SSL vision. Хранится она в `.env` RPi (`FB4_ROBOT_TEAM`), в STM: только до сброса (`robot_dev.team`), и согласуется так же, как id:

- Значения: `1`: синяя, `2`: жёлтая (как `vision_receiver.Team` раннера), `0xFF`: нет команды. После загрузки у STM команды нет, STM берёт её от RPi с первого кадра.
- В PLAY короткое нажатие третьей кнопки (SELECT, PE9; не +id/−id) переключает жёлтую и синюю; без команды: на жёлтую. Длинное (дольше 0,7 с) не переключает: после 1 с начинается анимация, TEST открывается после ещё 2 с (`waveDurationMs`, всего >3 с).
- Переключённую кнопкой команду STM держит, пока RPi не пришлёт её же: RPi берёт команду STM, если она отличается дольше 1 с, и записывает её в свой `.env`.
- Команда от RPi, кроме `1` и `2` (`0xFF` у teleop), не меняет команду STM.
- Экран PLAY: `ID: 07 BLUE` / `ID: 07 YELLOW`, без команды: только id; экран телеметрии: `B` / `Y` / `-` после id.

## От UDP-команды до выхода на мотор

1. В [runner `src/main.py`](https://github.com/SPbUnited/fb4-runner/blob/9bc926b71cfbf609d5c19fed0a72429e69515892/src/main.py) `Runner.on_command` читает UDP 5555, разбирает `RobotCommand` и проверяет `IsInitialized`. `SET_COEFFICIENTS` обрабатывается отдельно (`tuning.py`); `actions.parse_command` выбирает действие.
2. `Runner.tick` вызывает `actions.step` и пишет `UartCommand.to_bytes()` (`src/protocol/uart.py`) в `FB4_UART_PORT` (по умолчанию `/dev/ttyACM0`). Частота 100 Гц; потеря команд стратегии 0,5 с, vision для глобальных координат 0,3 с (`config.py`, `actions.py`).
3. [`driver_manager.cpp`](../src/drivers/driver_manager.cpp) создаёт `uart4` (PA0/PA1); [`uart.cpp`](../src/drivers/uart/uart.cpp) принимает DMA (кольцевой буфер), `getc` отдаёт байты. Не вызывать повторный `uart4.init()` из `UartControl::init`: RX DMA уже запущен драйвером.
4. [`UartControl::recv_irq`](../src/devices/uart_control/uart_control.cpp) вызывается из mainloop как опрос, а не аппаратный обработчик IRQ. Буфер 256 байт: сохраняет неполный хвост, пропускает шум и неверный XOR; хранит последний корректный кадр каждого входного типа. `fetch` применяет настройки, затем `sync_robot_id`, `sync_team` и `process_command`; после потери команды применяет watchdog.
5. `process_command`: fp16 → float32; линейная скорость локальная [м/с]; `w` [рад/с] или [рад]; dribbler преобразуется в `uint8_t` (уровень, не скорость колеса), множитель `600/16` в `robot_settings`. `to_kicker_mode` явно переводит protobuf 0/1/2/3/4/5 в DISABLED/KICK_FRONT/KICK_UP/AUTOKICK_FRONT/AUTOKICK_UP/AUTOKICK_MOMENTUM; не делать простой cast enum.
6. [`Robot::plan`, `Robot::act`](../src/devices/robot/robot.cpp) держат курс, ограничивают скорость/ускорение; `Chassis::setVel` → `BldcsDriver::setDriveVel`, CAN1 к приводам. Подробнее о механике и блокировках: [архитектура](architecture.md).

## Обратный путь и добавление поля телеметрии

- Быстрый кадр `TxTelemetry` (`uart_control.hpp`, 6 байт payload) заполняет `UartControl::send_telemetry` после `Robot::act`, цель периода 10 мс. Медленный кадр `TxStatus` (`send_status`) берёт CAN-данные `can_drive_voltage`, `can_driver_pcb_temperature`, `can_motor_temperature` и `can_drive_status_ms`. Вход CAN: [`BldcsDriver::pollFeedback`](../src/devices/bldc/bldc.cpp) и обработка регистров `SUPPLY_VOLTAGE_R`, `PCB_TEMPERATURE_R`, `MOTOR_TEMPERATURE_R`.
- `Runner.on_uart` использует `FrameParser(STM_FORMATS).feed`, `Telemetry`/`DriveStatus`, `unpack_status`. [`telemetry_transceiver.py`](https://github.com/SPbUnited/fb4-runner/blob/9bc926b71cfbf609d5c19fed0a72429e69515892/src/telemetry_transceiver.py): `on_telemetry` обновляет `World.stm_time`, собирает `RobotTelemetry` через `build_telemetry_packet`; `on_status` обновляет приводы и время. `fill_raspberry_status` раз в секунду кладёт диагностические поля, не передаёт NaN, отбрасывает состояние приводов старше 3 с. `power_voltage` здесь среднее конечных значений приводов, не фильтр батареи STM32.
- `Runner.send_telemetry` передаёт protobuf по UDP broadcast 5556. Схема [`robot/telemetry.proto`](https://github.com/SPbUnited/ssl_packet_package/blob/309db9adddbd66a08d4b301153ca481bc35732d5/proto/spbunited/robot/telemetry.proto) в закреплённом сабмодуле. PC: [`FB4Decoder.process_telemetry`](https://github.com/SPbUnited/PAcmaCS/blob/b00579b040a917182a4a2a304e977b1a95197aa9/control_decoder/control_models/footbot4.py) пересылает исходные байты, backend `serviz/backend/app/main.py::update_robot_status` разбирает их, `robot_diagnostics.py` собирает значения, frontend `serviz/frontend/src/components/robot_diagnostics.ts` показывает их. Неизвестные скалярные ключи показываются автоматически; для смысловой метки и единиц нужны `statusLabels`, для нового графика отдельная обработка. Если поле нужно самой стратегии, в доступном снимке `strategy` `86eeb81` (другая закреплённая схема `2ddd245e`) искать `bridge/processors/field_creator.py::process_telemetry` и `bridge/auxiliary/rbt.py::Robot/LiteRobot`: явное отображение полей, перенос и сброс по timeout. Не считать этот checkout целевым без проверки.

Для нового поля сначала выбери быстрый или диагностический канал. Меняй структуру, заполняющую функцию, `static_assert`, Python-формат/длину и модель вместе. Если поле нужно стратегии или serviz, добавь новое `optional` с уникальным номером в исходный `.proto`, обнови закреплённую версию пакета и сгенерируй классы у потребителей (`make -C ssl_packet_package build`, в PAcmaCS `make init_proto`). Не редактируй generated-код. Не перенумеровывай существующие protobuf-поля. При добавлении нового типа кадра потребуется отдельный sync/формат и обработчик; существующие кадры можно оставить без изменений. Старый parser может принять sync внутри payload нового кадра: проверяй смесь версий и восстановление синхронизации, не обещай полной совместимости только по отдельному sync.

Если `TEL_FMT` не совпадает, раннер не получает свежий `World.stm_time`, не обновляет `/run/fb4/runner_ok` и обновление может откатиться: это проверка связи, не всех функций робота. Проверки без UART и без платы описаны в [сборке и проверках](build-and-checks.md#проверка-uart-без-платы).
