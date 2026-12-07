# Прошивка для FootBot 4
Программатор JLink. Чтобы поменять на ST-Link, надо изменить параметр в platformio.ini

## Важные моменты
Так как main - это cpp файл, то для корректной работы прерываний требуется extern "C". https://community.platformio.org/t/hal-delay-infinite-loop-due-to-return-0-from-hal-gettick/45129
## Стек: 
1. Platformio
2. HAL
3. letter-shell + extensions

## Стуктура исходного кода

https://web.archive.org/web/20231210061404/https://api.csswg.org/bikeshed/?force=1&url=https://raw.githubusercontent.com/vector-of-bool/pitchfork/develop/data/spec.bs

## Дерево технологий

![](docs/tech_tree.excalidraw.png)

## Плата управления

По схеме «ТРЛЕ.Э125.99.06.00Э3 Плата управления» (ООО «КРАВТ», `robot_main_controller*.SchDoc`, 5 листов: главный, МК, питание, периферия, разъёмы). Самого PDF в репозитории нет. МК — STM32F429ZIT6.

### Питание и выключение

- Батарея 6S LiPo входит на разъём X6 (XT30, цепь `+6S` = `VCC`). `VCC` есть и на X2 (контакты 5, 6, 8, 9) — разъёме к силовой плате (плата кикера), — и на X8 (5 × VCC, 5 × GND).
- Из `VCC` два LMR14050 делают +5 В (DD2, «питание Raspberry Pi CM4», 4,95 В) и +3,3 В (DD5, периферия, 3,23 В). Их EN соединён с VIN, поэтому порога отключения по батарее у них нет: электроника тянет LiPo до глубокого разряда, если её не выключить.
- `PGOOD_3,3V` заведён на PE12, прошивка его не читает. Метка `PGOOD_5V` у PE13 цепью ни с чем не соединена.
- **Напряжение батареи на АЦП МК не заведено:** делителя на `VCC` на схеме нет. Прошивка знает батарею только по `SUPPLY_VOLTAGE_R` приводов по CAN (см. «Контроль батареи»). Единственный работающий аналоговый вход — PC1 (`CHG_LEVEL`): напряжение конденсаторов кикера, ADC1 IN11.
- **Выключение — защёлкой на силовой плате**, её схемы здесь нет.
  - Кнопка питания SW4 стоит на плате управления, её контакты (`BTN_1`, `BTN_2`) уходят по X2.3/X2.4 на силовую плату.
  - МК держит питание выходом PC10 (`PWR_ON_TRG`, X2.20). `drivers::bootstrap` ставит его в 1 при старте, а `turn_off()` сбрасывает в 0.
  - Кнопку МК видит на PC11 (`BTN_MON`, X2.7; по прошивке нажата = 0): тогда `Robot::act` вызывает `turn_off()`.
  - Кнопкой питания RPi выключается без shutdown, так же её выключит и защёлка.

### Разъёмы

| Разъём | Что | Контакты |
|---|---|---|
| X2, IDC 1,27 мм 2×13 | силовая плата (кикер, датчики мяча, CAN, питание) | 1/2 BALL1 TX/RX, 3/4 BTN1/BTN2, 5/6/8/9 VCC, 7 BTN_MON, 10/14/19/23/25 GND, 11/12 BALL2 TX/RX, 13/26 CAN L/H, 15 CHARGE_EN, 16 DSG_EN, 17 STR_STRAIGHT, 18 STR_UP, 20 PWR_ON_TRG, 21 CHG_FAULT, 22 CHG_DONE, 24 CHG_LEVEL |
| X3 | «Отладочный CAN» | 1 CAN_L, 2 GND, 3 CAN_H |
| X4 | «Отладочный UART» = UART4 | 1 TX, 2 GND, 3 RX |
| X5 | плата датчиков цвета «для определения адреса» | VCC, I2C1, RESET, HALL, ADR_LED_1/2 |
| X6 | батарея, XT30 | +6S, GND |
| X8 | питание наружу | 5 × VCC, 5 × GND |
| X9 | Raspberry Pi | GND, MISO, MOSI, SCK, CS (SPI1), TX, RX (USART6), IO1/IO2 (PB0/PB1), GND |
| X10 | SWD МК | +3,3V, SWCLK, GND, SWDIO, NRST, TRACE (SWO) |
| X1, X7 | USB-C: встроенный ST-Link (STM32F103CBT6) и DFU МК (PA11/PA12) | |
| X12 | OLED 0,91″ 128×32 (SSD1315) | GND, VCC, SCL, SDA |
| X14, X16 | NRF24: приём и передача | |

На CAN стоит трансивер SN65HVD233 с терминатором 120 Ом на самой плате.

### Выводы МК

| Вывод | Цепь по схеме | В прошивке |
|---|---|---|
| PA0 TX / PA1 RX | UART4 `MCU_DEBUG_UART` → X4 | **линия к RPi** (`uart_control`, 115200) |
| PG14 TX / PG9 RX | USART6 `RPi_UART` → X9 | не используется |
| PA5/PA6/PA7, PA4 | SPI1 и `RPi_CS` → X9 | не используется |
| PB0, PB1 | `RPi_PIN1/2` → X9 IO1/IO2 | не используется |
| PA9 TX / PA10 RX | USART1 → BNO055 | IMU, 115200 |
| PB6, PB7 | `IMU_RES`, `IMU_INT` | не используются: IMU сбрасывается командой по UART |
| PF0 SDA / PF1 SCL | I2C2 → OLED | экран; в `driver_manager.cpp` `sclPin`/`sdaPin` названы наоборот, но работает, так как у обоих AF4 |
| PD0 RX / PD1 TX | CAN1 → SN65HVD233 | приводы, 500 кбит/с |
| PD6 | `CAN_LBK` (петля трансивера) | не настроен |
| PB10, PC2, PC3 | SPI2 (SCK, MISO, MOSI) → NRF24 | радио выключено |
| PB12, PB15, PD8 | NRF приёма: CS, IRQ, CE | PB15 — EXTI, радио выключено |
| PB11, PB13, PB14 | NRF передачи: CS, IRQ, CE | не используются |
| PE2, PE5, PE6, PE3 | SPI4 → SD-карта (SCK, MISO, MOSI, CS) | не используется |
| PB8, PB9 | I2C1 → X5 | не используется. По схеме SDA → PB8, SCL → PB9, а у STM32 I2C1_SCL — PB8, I2C1_SDA — PB9: проверить перед использованием |
| PG12, PG13, PB4, PB5 | X5: RESET, HALL, ADR_LED_1, ADR_LED_2 | не используются |
| PF5 | `FLYBACK_CHARGE_EN` → X2.15 | кикер: заряд (`CHARGE`, активен 0) |
| PF6 | `FLYBACK_DISCHARGE_EN` → X2.16 | кикер: разряд (`DISCHARGE`, активен 0) |
| PF11 | `KICKER_STRIKE_STRAIGHT` → X2.17 | удар прямо (`STRAIGHT`, активен 0) |
| PF12 | `KICKER_STRIKE_UP` → X2.18 | удар вверх (`CHIP`, активен 0) |
| PC1 | `FLYBACK_CHARGE_LEVEL` → X2.24 | АЦП: напряжение конденсаторов, × 140 (`Kicker::get_voltage`) |
| PC0 | `FLYBACK_CHARGE_DONE` → X2.22 | не используется. На листе МК метка `CHG_LEVEL` стоит у PC0, но главный лист и работа кикера говорят: уровень на PC1 |
| PA15 | `FLYBACK_CHARGE_FAULT` → X2.21 | не используется |
| PF7, PF8 | `BS1_SOURCE`, `BS1_SINK` (BALL1 TX/RX) | PF7 — вход `CHECKER_FRONT`, PF8 — выход `FRONT_LED` |
| PF10, PF9 | `BS2_SOURCE`, `BS2_SINK` (BALL2 TX/RX) | PF10 — вход `CHECKER_DEEP`, PF9 — выход `DEEP_LED` |
| PE11 | `BTN_ADR_UP` | `BUTTON_ADDR_UP`: id + 1 |
| PE10 | `BTN_ADR_DOWN` | `BUTTON_ADDR_DOWN`: id − 1 |
| PE9 | `BTN_CAP_DSG`: по схеме кнопка разряда конденсаторов | `BUTTON_SELECT`: удержание сохраняет настройки в EEPROM |
| PF13 | `BUZZER` (через транзистор VT1) | пищалка, тон с TIM7 |
| PG2…PG6 | `DRV1…DRV5_STATUS_LED` | `LED_DRV1…5` |
| PD15 | `MCU_OK_LED` | `LED_STM32`, мигает в `screen` |
| PG7, PG8 | `DATA_TX/RX_STATUS_LED` | `LED_DATA_TRANSFER_STATUS_1/2` |
| PC10 | `PWR_ON_TRG` | `bootstrap`: защёлка питания |
| PC11 | `BTN_MON` | `BUTTON_TURN_OFF` |
| PE12 | `PGOOD_3,3V` | не используется |
| PA13, PA14, NRST, PB3 | SWD, SWO → X10 и встроенный ST-Link | прошивка |
| PA2/PA3, PC5, PE7/PE8 | ESP32-C6: USART2, EN, LP UART (на схеме пометка «убрать есп») | не используется |

Кнопки `BTN_ADR_*` и `BTN_CAP_DSG` замыкают на +3,3 В: нажата = 1. Любая из трёх в режиме PLAY запускает тест-квадрат (`Robot::plan`).

### Расхождения схемы и прошивки

- **RPi.** По схеме RPi подключается к X9: USART6 (PG14/PG9), SPI1, PB0/PB1. Прошивка и fb4-runner работают с RPi по UART4 (PA0/PA1), а он по схеме выведен на X4 «Отладочный UART». Значит, на роботе RPi подключена кабелем к X4, или плата отличается от схемы: проверить на роботе. Отсюда правило: shell и logger на UART4 не включать.
- **Датчики мяча.** По названию `*_SOURCE` — излучатель (выход), `*_SINK` — приёмник (вход). Прошивка же делает входами `SOURCE` (PF7, PF10). На листе разъёмов у `BALL1_TX/RX` и у `CHARGE_EN/DSG_EN` есть пометки «ПОМЕНЯЛА МЕСТАМИ».
- **PE9** на схеме — кнопка разряда конденсаторов, в прошивке — «select».
- **Тактирование.** По схеме у МК резонатор BQ1 CSTCE16M0V53C на 16 МГц. Прошивка считает HSE равным 12 МГц (`HSE_VALUE`, `PLLM = 6` в `system_clock.hpp`). С 16 МГц ядро шло бы на 240 МГц вместо 180, а UART и CAN — на треть быстрее. Раз связь с RPi и приводами работает, на плате, видимо, 12 МГц: проверить, если меняется плата.

## Контроль батареи

`src/devices/battery`. Напряжение — медиана свежих (не старше 2 с) показаний `SUPPLY_VOLTAGE_R` четырёх приводов в пределах 5…40 В, через фильтр с постоянной времени 2 с: под нагрузкой оно проседает.

Четыре режима по мере разряда 6S:

| Режим | Когда | Что происходит |
|---|---|---|
| обычный | — | — |
| предупреждение | ниже 21,0 В (3,5 В/банку) 2 с; гаснет выше 21,5 В | правая колонка экрана раз в секунду показывает «LOW», значок батареи и напряжение; id остаётся на экране, робот играет |
| остановка | ниже 19,8 В (3,3 В/банку) 5 с; до перезагрузки, потому что без нагрузки напряжение поднимается | колёса тормозят с `max_linear_accel`, дриблер встаёт, кикер разряжается, команды RPi и тест-квадрат не действуют, через 10 с ток приводов 0 А; весь экран мигает «LOW BAT / STOPPED x.x V / CHANGE BATTERY» |
| выключение | после остановки ниже 19,2 В (3,2 В/банку без нагрузки) 10 с, отсчёт не раньше остановки | `Robot::act` снимает `PWR_ON_TRG` (PC10), как кнопка питания: выключается весь робот вместе с RPi; на экране «POWER OFF IN n s» |

Если от приводов нет свежих показаний, предупреждения и выключения нет, а уже наступившая остановка остаётся. На стенде от блока питания ниже 19,8 В робот тоже остановится. Пороги заданы в `battery.hpp`.

## Заметки

### Компиляция letter-shell

Для компиляции letter-shell потребовались некоторые танцы с бубном. Во первых, для экспорта функций необходимо модифицировать файл линковки `.ld`.

Иначе комипилятор ругается на:

```
.pio/build/disco_f429zi/lib117/libletter-shell.a(shell.o): In function `shellInit':
shell.c:(.text.shellInit+0x7c): undefined reference to `_shell_command_start'
shell.c:(.text.shellInit+0x80): undefined reference to `_shell_command_end'
collect2: error: ld returned 1 exit status
```

Конкретно, интересующий файл лежал по пути `~/.platformio/packages/tool-ldscripts-ststm32/stm32f4/STM32F429ZITX_FLASH.ld`. Его надо скопировать в наш проект:

```bash
cp ~/.platformio/packages/tool-ldscripts-ststm32/stm32f4/STM32F429ZITX_FLASH.ld .
```

И в нем надо добавить строки:

```diff
  /* Constant data goes into FLASH */
  .rodata :
  {
    . = ALIGN(4);
    *(.rodata)         /* .rodata sections (constants, strings, etc.) */
    *(.rodata*)        /* .rodata* sections (constants, strings, etc.) */
    . = ALIGN(4);
+   _shell_command_start = .;
+   KEEP (*(shellCommand))
+   _shell_command_end = .;
    . = ALIGN(4);
  } >FLASH
```

После чего в `platformio.ini` надо указать этот кастомный файл:

```diff
...

+board_build.ldscript = STM32F429ZITX_FLASH.ld
```

### Компиляция log

При компиляции библиотек platformio, судя по всему, смотрит только на файлы из папки `src`. Файлы логгера находились в папке `extensions/log`, поэтому функции логгера не компилировались. Чтобы они смогли автоматически компилироваться нужные расширения были перенесены в директорию `src/extensions/`. Так они автоматически подхватываются и компилируются.

### Include path

Чтобы была возможность однокнопочного подключения заголовочных файлов, необходимо их пути добавить в флаги компиляции. Кроме как в `platformio.ini`, это можно сделать и в файле `library.json` в поле `build`, например вот так:

```json
{
    "name": "letter-shell",
    "version": "3.2.4",
    "keywords": "shell, embedded, command line, cli, console",
    "description": "Letter shell for embedded systems",
    "repository": {
        "type": "git",
        "url": "https://github.com/NevermindZZT/letter-shell.git"
    },
    "frameworks": "stm32cube",
    "platforms": "ststm32",
    "build": {
        "libArchive": false,
        "flags": [
            "-Isrc/",
            "-Isrc/extensions/cpp_support",
            "-Isrc/extensions/log"
        ]
    }
}
```

## UART с Raspberry Pi

Код: `src/devices/uart_control`. Парная сторона — `src/protocol/uart.py` в [fb4-runner](https://github.com/sigizmund993/fb4-runner); форматы должны совпадать (размер пакета проверяет `static_assert`).

Кадр в обе стороны: `[0xA5][payload][XOR от 0xA5 и payload]`.

| Направление | Формат (Python struct) | Поля | Кадр |
|---|---|---|---|
| RPi → STM | `<5eB??B` | vel_x, vel_y, w, dribbler, kicker [В] (fp16), kicker_mode, angle_mode, beep, robot_id | 16 байт |
| STM → RPi | `<Be??` | robot_id, напряжение кикера [В] (fp16), ball_deep, ball_front | 7 байт |
| RPi → STM, настройки | `<8f` | angle_k, angle_b, max_linear_vel, max_linear_accel, max_angular_vel, max_angular_accel, wheel_vel_p, wheel_vel_i (float32); NaN — по умолчанию | 34 байта, синхробайт `0x5A` |

Если формат меняется, прошивку, раннер и teleop надо обновлять вместе: кадры другой длины не распознаются, и робот стоит.

### Кадр настроек

Коэффициенты из стратегии (`SET_COEFFICIENTS` в `robot/control.proto`, поля STM32): `[0x5A][SettingsPacket][XOR]`, 34 байта. Раннер хранит коэффициенты и шлёт этот кадр раз в секунду, так что после сброса STM получает их снова.

- `angle_k`, `angle_b` — удержание курса: `w = ошибка × (angle_b + angle_k × |v|)`.
- `max_linear_vel`, `max_linear_accel`, `max_angular_vel`, `max_angular_accel` — ограничения в `Robot::act`.
- `wheel_vel_p`, `wheel_vel_i` — PID скорости колёс в моторах; отправляются по CAN (`setDriveSettings`) только при изменении.

NaN или отрицательное значение — значение по умолчанию (какое было до первого кадра настроек: из `device_manager.cpp` или EEPROM). Так кадр всегда задаёт полный набор, и убранный в стратегии коэффициент возвращается к умолчанию. Изменения пишутся в лог (`Settings from the RPi`). В EEPROM не сохраняется.

Напряжение кикера в обе стороны — вольты на конденсаторе. В команде это цель заряда: `0` — не заряжать, больше 330 В прошивка не даёт (`kicker::MAX_VOLTAGE`), отрицательное и NaN считает нулём. В телеметрии — измеренное напряжение: АЦП × 140 (делитель), предел измерения ≈462 В. Старое радио (nrf) по-прежнему шлёт уровень 0..15; `Robot::set_kicker_setting` переводит его в 100..330 В.

Угол: при `angle_mode = 0` `w` — угловая скорость [рад/с], гироскоп не участвует. При `angle_mode = 1` `w` — поворот [рад] от текущего курса, курс держится по гироскопу (BNO055). `w = 0` значит «держать курс»: цель запоминается в первом таком кадре (после `angle_mode = 0` или ненулевого `w`) и дальше не сдвигается, хотя кадры приходят каждые 10 мс. Раньше каждый кадр ставил цель «текущий курс + 0», и курс медленно уплывал.

Если 200 мс не приходит ни одного корректного кадра, робот останавливается (скорости, дриблер, кикер, писк) и переходит в `angle_mode = 0`, курс больше не держит.

### beep

Пищалка на PF13 пассивная: звучит, только пока пин переключается. Его переключает прерывание TIM7 на 2 кГц (`src/drivers/buzzer`), главный цикл только включает и выключает звук. Пищит, пока приходят кадры с `beep = 1`.

### robot_id

Id робота хранится только в hostname RPi (`fb4-NN`), в EEPROM STM его нет: id из EEPROM при загрузке не читается. Обе стороны шлют свой id в каждом кадре:

- После загрузки у STM id нет (`0xFF`), на экране `--`. STM берёт id от RPi с первого кадра.
- Исключение — id поменяли кнопками. Тогда STM игнорирует id от RPi, пока RPi не пришлёт этот же новый id (RPi берёт id STM, если он отличается дольше 1 с, и переименовывается в `fb4-NN`).
- `robot_id = 0xFF` (и всё больше 15) — у отправителя нет id, STM оставляет свой. Так шлёт teleop в режиме UART.

Ограничения:

- Id, выставленный кнопками, пока раннер не запущен, живёт до сброса STM.
- Звёздочка `*` на экране («id изменён кнопками») не гаснет до перезагрузки, даже когда RPi уже принял id.
