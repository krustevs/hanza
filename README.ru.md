<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/assets/hanza-header-dark.png">
  <source media="(prefers-color-scheme: light)" srcset="docs/assets/hanza-header-light.png">
  <img alt="Ядро Hanza" src="docs/assets/hanza-header-light.png">
</picture>

[🇺🇸 English](README.md) / **🇷🇺 Русский**

Экспериментальное ядро операционной системы для ARM64.

## Запуск первого ARM64-приложения UEFI

Для сборки необходимы Make, Clang, lld-link, mtools и qemu-system-aarch64 с прошивкой EDK II (`edk2-aarch64-code.fd`). На macOS с установленными Xcode Command Line Tools остальные инструменты можно установить командой `brew install lld mtools qemu`.

| Команда | Результат |
| --- | --- |
| `make` | Компилирует и компонует `build/esp/EFI/BOOT/BOOTAA64.EFI`. |
| `make image` | Упаковывает приложение в `build/hanza.img` — необработанный (raw) образ диска объёмом 64 МиБ с системным разделом EFI в формате FAT32. |
| `make utm` | Собирает проект и обновляет остановленную [виртуальную машину Hanza в UTM](docs/utm.ru.md) на macOS. Для загрузки нажмите Play в UTM. |
| `make run` | Собирает и загружает диск в режиме только для чтения на платформе QEMU virt в терминале. |
| `make test` | С помощью Python 3 проверяет приветствие, ожидание ввода с клавиатуры и выключение в QEMU без графического окна. См. `build/test-serial.log`. |

Приложение выводит приветствие и ожидает нажатия Enter. Ядро пока не загружается.

```text
Hanza
Hello from ARM64 UEFI!

Press Enter to shut down.
```

Нажмите Enter, чтобы выключить гостевую систему. Чтобы выйти из QEMU напрямую, нажмите Ctrl+A, затем X (строчная буква x). Журнал последовательной консоли можно проверить командой `grep -A1 '^Hanza' build/serial.log`. Для удаления результатов сборки выполните `make clean`.

Виртуальная машина UTM хранит собственный загрузочный диск вне репозитория и сохраняется после `make clean`. Эту копию обновляет только команда `make utm`.
