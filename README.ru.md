<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/assets/hanza-header-dark.png">
  <source media="(prefers-color-scheme: light)" srcset="docs/assets/hanza-header-light.png">
  <img alt="Ядро Hanza" src="docs/assets/hanza-header-light.png">
</picture>

[🇺🇸 English](README.md) / **🇷🇺 Русский**

Hanza — единый проект экспериментального [микроядра](docs/adr/0001-microkernel.ru.md)
для [ARM64 и x86-64](docs/adr/0003-parallel-architectures.ru.md).
Основная архитектура разработки — ARM64. Сейчас обе сборки запускают
одно и то же [приложение UEFI](boot/uefi/main.c). Ядро пока не загружается.

## Быстрый старт на Apple Silicon

Если установлены Xcode Command Line Tools, Homebrew и Python 3, выполните
эти команды из корня репозитория.

```sh
brew install lld mtools qemu
make test
```

Тесты загружают оба диска в QEMU. Каждая машина должна вывести приветствие
со своей архитектурой, проигнорировать постороннюю клавишу и выключиться
по Enter. Для тестов UTM не требуется. Чтобы увидеть приветствие, выполните
`make run` или `make run-x86_64`. Для выключения нажмите **Enter**.
Чтобы выйти из QEMU напрямую, нажмите **Ctrl+A**, затем строчную **x**.

| Действие | Обе архитектуры | ARM64 | x86-64 |
| --- | --- | --- | --- |
| Собрать приложения EFI | `make` | `make arm64` | `make x86_64` |
| Создать загрузочные диски | `make image` | `make image-arm64` | `make image-x86_64` |
| Запустить в терминале | — | `make run` или `make run-arm64` | `make run-x86_64` |
| Проверить в QEMU | `make test` | `make test-arm64` | `make test-x86_64` |
| Обновить остановленные машины UTM | `make utm` | `make utm-arm64` | `make utm-x86_64` |

## Варианты загрузки

| Архитектура | Каталог сборки | Файл на разделе EFI | QEMU на Apple Silicon |
| --- | --- | --- | --- |
| ARM64 | `build/arm64/` | `/EFI/BOOT/BOOTAA64.EFI` | `virt`, `host`, HVF |
| x86-64 | `build/x86_64/` | `/EFI/BOOT/BOOTX64.EFI` | `q35`, `max`, TCG |

В каждом каталоге хранятся собственные файлы `esp/`, образ `hanza.img`
и после запуска или теста журнал `serial.log` или `test-serial.log`.
Обе машины используют EDK II. QEMU позволяет проверить поведение программы.
Совместимость с физическими компьютерами и производительность на них пока
не проверены. См. [аппаратную независимость](docs/adr/0002-hardware-independence.ru.md).

Для запуска в графическом окне следуйте [руководству по UTM](docs/utm.ru.md).
Когда обе машины остановлены, выполните `make test && make utm`. Нажмите
**Play** у **Hanza** (ARM64) или **Hanza x86-64**. У каждой машины свой диск
вне репозитория. Команда `make clean` удаляет `build/` и сохраняет обе машины.
