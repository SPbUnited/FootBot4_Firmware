# Архитектура прошивки

Если задача про движение, периферию, UART или сбой на STM32, проследи путь от входа к исполнительному механизму. В этой ветке решения стратегии и визуальная локализация остаются на RPi/ПК, а STM32 исполняет команды и управляет устройствами.

```mermaid
flowchart LR
    PC[Стратегия / PAcmaCS] -->|UDP RobotCommand| RPi[fb4-runner]
    RPi -->|UART4| RX[UartControl]
    RX --> Robot[Robot sense / plan / act]
    Robot --> Chassis[Chassis]
    Chassis --> CAN[BLDC CANFuoco]
    Robot --> Kicker[Кикер / дриблер]
    CAN --> Robot
    IMU[BNO055] --> Robot
    Robot -->|состояние| TX[UartControl send_telemetry / send_status]
    TX -->|UART4| RPi
    RPi -->|UDP RobotTelemetry| PC
    OLED[OLED / кнопки] --> Robot
    CAN --> Battery[BatteryMonitor]
    Battery --> Robot
```

Точная схема UART и внешних сообщений: [протокол](uart-protocol.md). Пины и питание: [плата](hardware.md).

## Запуск и частоты

[`src/main.cpp`](../src/main.cpp) выполняет `HAL_Init()`, `drivers::init()`, `devices::init(driver_status)` и `kernel::scheduler::init()`. Менеджеры собирают глобальные экземпляры драйверов и устройств, включая `robot_dev`, `uart_control_dev`, `bldcs_drv`, `battery_dev`, `kicker_drv`. В `devices::init` инициализируются OLED, BNO055, CAN-приводы и настройки EEPROM; UART уже запущен в `drivers::init`.

[`scheduler.cpp`](../src/kernel/scheduler/scheduler.cpp) кооперативно исполняет `tasks[]` в PLAY и TEST:

| Задача | Период / роль |
|---|---|
| `mainloop` | 10 мс (`Ts_us`, `system_clock.hpp`), sense → UART recv/fetch → plan → act → send_telemetry |
| `setting_broadcaster` | 2 Гц, циклически обновляет настройки приводов |
| `screen` | 100 Гц опрос кнопок, обычно не более 10 Гц отправка OLED |
| `monitor_reset` | 1 Гц; сбрасывает окна накопленных метрик после >100 исполнений |

После прохода по задачам `yield()` опрашивает CAN feedback, обновляет индикаторы, тревогу и окно счётчиков CAN. Это не RTOS; плановые периоды не доказывают реальные дедлайны. `mainloop_monitor_cycles`, `mainloop_monitor_stage` и `kernel::scheduler::get_tasks()` доступны для диагностики отладчиком.

## Карта кода

| Путь | Ответственность / точки входа |
|---|---|
| [`src/apps/mainloop`](../src/apps/mainloop) | `loop()` оркестрирует управление |
| [`src/devices/robot`](../src/devices/robot) | `Robot::sense` (измерения), `plan` (локальная/глобальная цель, удержание угла, тест-квадрат), `act` (ограничения и механизмы), `set_control_locked` |
| [`src/devices/chassis`](../src/devices/chassis) | `Chassis::setVel` преобразует скорость корпуса в скорости 4 колёс |
| [`src/devices/odom`](../src/devices/odom), [`src/devices/imu`](../src/devices/imu) | Одометрия, BNO055 через UART1, углы в рад, угловая скорость в рад/с |
| [`src/devices/bldc`](../src/devices/bldc) | `BldcsDriver`: регистры CANFuoco, скорости колёс и дриблера, настройки/feedback, мониторинг напряжения и температур |
| [`src/devices/kicker`](../src/devices/kicker), [`src/devices/battery`](../src/devices/battery) | `Kicker::update` и `BatteryMonitor::update`: датчики мяча, заряд/удар, фильтр и состояния защиты |
| [`src/devices/uart_control`](../src/devices/uart_control) | `UartControl`: кодек, parser, watchdog, id/team, телеметрия, настройки |
| [`src/apps/screen`](../src/apps/screen), [`src/devices/oled`](../src/devices/oled) | Меню, экран, локальные тесты; асинхронная DMA-передача |
| [`src/drivers`](../src/drivers) | HAL-обёртки UART, CAN, I2C, GPIO, ADC, SPI, PWM/пищалка, защёлка, системные часы; пины в `driver_manager.cpp` |
| [`src/devices/device_manager.cpp`](../src/devices/device_manager.cpp) | Композиция и значения по умолчанию; EEPROM в `devices/eeprom` |
| [`src/kernel`](../src/kernel) | Кооперативное расписание, таймеры, reboot |
| [`lib`](../lib) | Вендорные исходники, включая half-float, letter-shell и расширения, OLED, flash, vt-linalg, математические библиотеки |
| [`tests/host`](../tests/host) | Уже существующие хост-тесты с фейками, не проверяют реальную периферию |
| [`back_upmain.cpp`](../back_upmain.cpp), `nrf24`, `nrfm_decoder`, `*.shell.cpp` | Исторические/неактивные пути; не считать `back_upmain.cpp` точкой входа, NRF24 и shell не запускаются |

## Параметры движения и приоритеты

В [`device_manager.cpp`](../src/devices/device_manager.cpp) `robot_settings`: `angle_k=0.3`, `angle_b=5.5`, `max_linear_vel=3.2` м/с, `max_linear_accel=5.0` м/с², `max_angular_vel=10.0` рад/с, `max_angular_accel=100.0` рад/с². Это исходные значения в коде, отдельные настройки EEPROM могут их изменить, а UART `SettingsPacket` переопределяет восемь коэффициентов в RAM. После сброса STM32 настройки заново шлёт раннер. `chassis_config`: углы колёс 1.0472, 2.4433, −2.4433, −1.0472 рад; эффективный радиус 0.034×4/5 м, радиус робота 0.0765 м. `bldcs_config`: wheel P/I NaN (значение привода, если нет переопределения), ток 1.3 A в движении, 0 A после 10 с простоя. `Robot::act` ограничивает и сглаживает движение, `Chassis::setVel` раскладывает его на колёса, драйвер выставляет CAN-регистры.

При изменении управления проверяй не только штатный путь. `UartControl::fetch` имеет собственный watchdog; `Robot::set_control_locked` убирает прежние цели при входе/выходе из блокировки меню; тесты меню имеют отдельные уставки. Остановка по батарее выше меню и команд раннера, физическое выключение через bootstrap отдельно. Точную семантику кикера и батареи см. в [плате](hardware.md), а меню в [OLED](oled-menu.md). Не приравнивай ограничение скоростей или `DISABLED` к отключению питания.

## Технологии и история организации

В исходном README в качестве ориентира приведён [Pitchfork Layout](https://github.com/vector-of-bool/pitchfork) ([архивная ссылка из прежнего README](https://web.archive.org/web/20231210061404/https://api.csswg.org/bikeshed/?force=1&url=https://raw.githubusercontent.com/vector-of-bool/pitchfork/develop/data/spec.bs), доступ к архиву при аудите не подтверждён). Дерево технологий из исходного README (историческая карта, фактическое исполнение сверять с кодом):

![Дерево технологий](tech_tree.excalidraw.png)
