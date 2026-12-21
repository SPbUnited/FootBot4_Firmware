# Прошивка FootBot 4 (STM32)

Низкоуровневая прошивка колёсного робота Small Size League команды SPbUnited. Ветка `fb4/uart-canfuoco` принимает команды от Raspberry Pi, управляет четырьмя колёсами, дриблером и кикером, читает датчики, проверяет батарею и возвращает телеметрию.

Это не код стратегии, не Linux-раннер и не апдейтер. Цепочка управления: стратегия / PAcmaCS → UDP → [fb4-runner](https://github.com/SPbUnited/fb4-runner) → UART4 → STM32 → CANFuoco-приводы и периферия. Обратная телеметрия идёт через раннер в сеть. Релизы собираются в связке с [fb4-robot](https://github.com/SPbUnited/fb4-robot), устанавливает их [fb4-updater](https://github.com/SPbUnited/fb4-updater).

Первым делом проверь ветку: `main`, `main_rev1.1` и `fb4/uart-canfuoco` не взаимозаменяемы. Сборка и UART-контракт ниже относятся именно к последней.

## Быстрый старт без робота

Из корня отдельной рабочей копии нужной ветки (PlatformIO Core установлен):

```sh
git status --short --branch
git rev-parse HEAD
pio run -e disco_f429zi
```

Результат сборки: `.pio/build/disco_f429zi/firmware.bin` и `firmware.elf`. Подключение к плате не требуется. По умолчанию SWD ST-Link, не J-Link. Не запускай `upload`, debug с платой, `uart_test.py` или сборщик релиза для проверки документации. Сборка не подтверждает работоспособность на железе.

## Документация

| Задача | Куда идти |
|---|---|
| Найти правильный слой для изменения и правила работы | [AGENTS.md](AGENTS.md) |
| Понять цикл управления, драйверы и настройки | [Архитектура](docs/architecture.md) |
| UART, команды, телеметрия, id/team, стык с protobuf и runner | [UART-протокол](docs/uart-protocol.md) |
| Распиновка, питание, ревизии и защита батареи | [Плата управления](docs/hardware.md) |
| OLED, меню тестов, блокировки, светодиоды и пищалка | [Меню OLED](docs/oled-menu.md) |
| Сборка, хост-тесты и ограничения проверок | [Сборка и проверки](docs/build-and-checks.md) |
| Версия бинарника, CI, пакет обновления и откат | [Релизы и версии](docs/releases.md) |
| История настройки letter-shell, логгера, include path | [Заметки о сборке](docs/build-notes.md) |

Стек: PlatformIO, STM32Cube HAL, C++17, letter-shell + extensions (shell в этой ветке не запущен). Схему технологий и организацию исходников см. в архитектуре.
