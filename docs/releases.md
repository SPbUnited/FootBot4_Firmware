# Релизы, бинарник STM32 и версия на роботе

Если нужно узнать, что попадёт в обновление, сначала выясни, **какой релиз или пакет выбран**. HEAD этой прошивки, файл после локальной сборки, GitHub Release самой прошивки, совместный пакет FB4 и байты в реальном STM32 могут быть разными.

## Сборка прошивки и её CI

`pio run -e disco_f429zi` создаёт `.pio/build/disco_f429zi/firmware.bin` и `firmware.elf`. [`get_version.py`](../get_version.py) при сборке задаёт `FIRMWARE_VERSION`: сначала переменная окружения, иначе `git describe --tags --always --dirty`, fallback `dev-YYMMDD`. Строка используется в `devices::init_message` и System → версия на OLED (`screen.cpp`). Совпадение строки версии не удостоверяет совпадение байтов.

[`.github/workflows/release.yml`](../.github/workflows/release.yml) запускается при push **любой ветки** и вручную. Он выбирает следующий тег `v0.0.N` для `main`, `<branch с / заменённым на ->-v0.0.N` для других (например `fb4-uart-canfuoco-v0.0.N`), задаёт `FIRMWARE_VERSION`, строит `disco_f429zi`, получает HEX из ELF, сохраняет `dist/firmware-<tag>.{bin,elf,hex}`, CI artifact, Git tag и GitHub Release. Поэтому простой push текста тоже запускает создание прошивочного релиза, даже если исходники не менялись. Этот CI не создаёт совместный тег FB4 и не устанавливает ничего на робота.

## Где искать точный бинарник совместного пакета

С 2026-12-12 обычный релиз = тег `fb4-r<N>-<ГГММДД>` (первые `r1`–`r3` без даты) в [SPbUnited/fb4-robot](https://github.com/SPbUnited/fb4-robot). Это другой репозиторий: коммит содержит `runner`, `firmware`, `updater` (gitlink на три точных коммита), `firmware.bin` (байты STM32), `firmware.json` (repo, branch, commit, name, sha256, size, crc32). `commit` должен совпадать с gitlink `firmware`. Не подменяй этот образ последним CI asset из FootBot4_Firmware.

Проверка **существующего тега** в правильном локальном checkout `SPbUnited/fb4-robot`, где есть его git-объекты (не старый одноимённый receiver):

```sh
R=~/fb4-robot  # подставить checkout релизного репозитория
TAG=fb4-r6-261212
# Только чтение, без сборки и железа:
git -C "$R" remote -v
git -C "$R" rev-parse "$TAG^{commit}"
git -C "$R" ls-tree "$TAG" runner firmware updater
git -C "$R" show "$TAG:firmware.json"
git -C "$R" show "$TAG:firmware.bin" | python3 -c 'import sys, hashlib, zlib; b=sys.stdin.buffer.read(); print("size",len(b),"sha256",hashlib.sha256(b).hexdigest(),"crc32",zlib.crc32(b))'
```

Сравни метаданные с gitlink, SHA256, размером и CRC32 ровно этих байтов. В готовом пакете PAcmaCS (`fb4_update.releases_dir`, обычно `fb4_releases/<release>/`) источником является лежащий рядом с `manifest.json` файл `firmware.bin`, включая urgent (у него нет обычного тега). Из каталога пакета:

```sh
python3 - <<'PY'
import hashlib, json, pathlib, zlib
m = json.loads(pathlib.Path('manifest.json').read_text())
b = pathlib.Path('firmware.bin').read_bytes()
actual = dict(size=len(b), sha256=hashlib.sha256(b).hexdigest(), crc32=zlib.crc32(b))
print(m['release'], m['firmware']['name'], actual)
assert all(m['firmware'][key] == value for key, value in actual.items())
PY
```

Для обычного релиза также сравни данные с тегом. `fb4_releases/selected` в PAcmaCS задаёт выбранный пакет, не обязательно последний. Для ещё несобранного образа точные байты неизвестны: нужны состояние исходников и инструментов. Команда `make fb4-release` может коммитить/тегировать/пушить чекауты, а Deploy обновляет роботов; это не проверка документации и не команда чтения.

## Сборщик, апдейтер и откат: куда идти

- В STM32 находится исходник образа. [fb4-robot CI](https://github.com/SPbUnited/fb4-robot/blob/68b978c94f250dc8c99f16475bb8d6349d01ef37/.github/workflows/build-firmware.yml) проверяет через [`.github/build_firmware.py`](https://github.com/SPbUnited/fb4-robot/blob/68b978c94f250dc8c99f16475bb8d6349d01ef37/.github/build_firmware.py) `built()` (SHA256 и `commit == submodule_commit()`); при несовпадении собирает указанный firmware commit, `write()` проверяет `check_image` (размер 8 B–2 MiB, stack pointer в RAM, reset vector в образе/Thumb), пишет `firmware.bin`/`.json`. В workflow PlatformIO `6.2.0`, `ststm32@20.1.0`. Это связано с версией через `git describe`, не CI тегом самой прошивки.
- Согласно [README fb4-robot](https://github.com/SPbUnited/fb4-robot/blob/68b978c94f250dc8c99f16475bb8d6349d01ef37/README.md), PAcmaCS `make fb4-release` / Build / Deploy собирает и тегирует связанный релиз; без поля Firmware может использовать уже готовый образ из правильного `fb4-robot`. Rebuild использует тег без пересборки. Источник реализации актуального сборщика нужно найти отдельно: локальный `PAcmaCS update_robot` `b00579b` всё ещё использует старую схему `runner/firmware/` (`fb4_update/make_release.py::FIRMWARE_BIN`, `read_firmware`, `new_release`, `rebuild`, `write_release`), не считать её действующей после миграции. Конфигурация `fb4_update.firmware_branch` требует `fb4/uart-canfuoco` для новой сборки (не `main`). До 2026-12-12 бинарник и метаданные действительно жили в `firmware/` fb4-runner, релизы тегировались там. Старые `r1`–`r4` перенесены в fb4-robot; legacy-теги раннера сохраняются.
- [fb4-updater `updater.py`](https://github.com/SPbUnited/fb4-updater/blob/987ffdd34297e8e8f6bdf8f1b6bd046943d89beb/updater.py): получает HTTP `/manifest.json`, `/files/...`, `/firmware.bin`, проверяет размер и хеш, собирает релиз, сравнивает flash с образом, останавливает health unit перед записью, переключает `current`, проверяет пульс `/run/fb4/runner_ok`, при неуспехе возвращает предыдущий релиз и его прошивку. [`stm32.py`](https://github.com/SPbUnited/fb4-updater/blob/987ffdd34297e8e8f6bdf8f1b6bd046943d89beb/stm32.py): `check_image`, `has_image`, `write` (ST-Link / `st-flash`). Источник правил упаковки/перезапуска: `release.json` раннера; состояние релиза в `/root/fb4/state.json`. Не редактируй файлы релизов или state для подмены версии. [README updater](https://github.com/SPbUnited/fb4-updater/blob/987ffdd34297e8e8f6bdf8f1b6bd046943d89beb/README.md) владеет процедурами обновления и отката; `--dry-run` моделирует updater, не реальный flash. Не запускать update/rollback в рамках проверки документации.

Версия прошивки в медленной телеметрии `RaspberryStatus.firmware` и `firmware_crc` приходит из state релиза через runner `src/versions.py`, а не считывается с МК. После ручной прошивки метаданные могут отставать. OLED System показывает встроенную строку прошивки; строго подтвердить фактические байты можно только независимо по железу в отдельной согласованной проверке. Содержимое git или пакета этого не доказывает.

## Срез совместимости на 2026-12-21

Проверено по указанным локальным checkout и GitHub refs; SHA это снимок, не требование отката. Перед новой работой перепроверяй ветку, upstream, gitlinks и форматы.

| Репозиторий / ref | SHA | Вывод |
|---|---|---|
| `SPbUnited/FootBot4_Firmware` `fb4/uart-canfuoco` | `598e324` | UART CMD 17 B, TEL 8 B, settings 34 B, status 26 B; team добавлен в оба быстрых кадра. Зависимости `lib/` в git, сабмодулей нет. |
| `SPbUnited/fb4-runner` `master` | `fd6683c` | `ssl_packet_package` `5c1394f`; CMD 16 B, TEL 7 B (без team), поэтому несовместим с `598e324`. Содержит старый `firmware/firmware.json`: образ `d551f76`, не SHA рабочей копии STM32. Локально сверены 85936 байт, SHA256 и CRC32 с JSON. |
| `SPbUnited/fb4-runner` `dev` | `9bc926b` | `ssl_packet_package` `309db9a`; CMD/TEL с team, нет `firmware/`; использует `fb4-robot`. |
| `SPbUnited/fb4-updater` `main` | `987ffdd` | Python stdlib, актуальный для r6; не определяет, какой исходник прошивки собирать. |
| `SPbUnited/PAcmaCS` `update_robot` | `b00579b` | `ssl_packet_package` `309db9a`; UART-стык через runner. Сборщик в доступном снимке до миграции. |
| `SPbUnited/fb4-robot` `fb4-r6-261212` | `68b978c` | Тег с runner `2cc0797`, firmware `598e324`, updater `987ffdd`. |

У [тега r6](https://github.com/SPbUnited/fb4-robot/tree/fb4-r6-261212) `firmware.json` указывает `fb4/uart-canfuoco 598e324`, размер 102504 байт, SHA256 `72626312cd79a83ece75b077f33128ccbc07a836dc464f752862dcdbbba7c398`, CRC32 `4150241747` (`0xf75fa9d3`). По записи в документации runner от 2026-12-12, r6 тогда был установлен на fb4-04; текущую установленную версию не подтверждали. Байты тега получены через GitHub и SHA256, размер, CRC32 независимо сверены с метаданными. Известная совместимость форматов не равна аппаратной проверке. Отдельно проверяй teleop (его локального актуального кода в аудите не нашли).
