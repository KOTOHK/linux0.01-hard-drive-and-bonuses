# Linux 0.01 Retro Distribution

Мини-дистрибутив Linux на базе **ядра Linux 0.01** (первый публичный релиз,
ноябрь 1991) с историческим userland и несколькими собственными утилитами.

Ядро собирается из оригинального архива `linux-0.01.tar.gz` с портом
совместимости под современный GCC и нашими доработками. Корневая файловая
система - Minix v1 на образе `hd_oldlinux.img` (oldlinux.org), дополненная
конфигурацией, device-узлами и нашими ELF-программами.

## Что внутри

```
distro/
  Image             1.44 МБ загрузочная флоппи-дискета с ядром 0.01 (serial)
  Image.vga         вариант ядра с VGA-консолью и клавиатурой
  hd_oldlinux.img   корневой диск Minix v1 (~40 МБ), только ФС
  hd_boot.img       загрузочный диск: MBR-загрузчик + ядро + Minix-раздел
  hd_boot.vmdk      тот же загрузочный диск для VMware
  hd_boot.vdi       тот же загрузочный диск для VirtualBox
  system.bin        ядра (build inputs) для сборки hd_boot.img
  system.vga.bin
  share/            файлы, попадающие в /share (например test.mp3)
  bin/              наши freestanding-утилиты: hello, grep, clear, fm, net, gfx, sound, mp3
```

В системе уже есть 113 исторических утилит (`sh` = GNU bash 3.2, `vim`,
`make`, `tar`, `as`, `ld`, `ls`, `cat`, `sed`-подобных нет и т.д.),
компилятор отсутствует.

Дополнительно настроено:

- `/etc` (`motd`, `profile`, `passwd`, `group`, `hostname`, `rc`);
- `/dev`: `tty1`, `tty2`, `console`, `null`, `zero`, `full`, `hd0..hd3`,
  `fd0`, `fd1`;
- `/tmp`, `/var`, `/usr`, `/usr/bin`, `/usr/local`;
- `/doc/README`;
- собственные программы `/bin/hello`, `/bin/grep`, `/bin/clear`.

## Быстрый старт (Windows, QEMU)

```powershell
.\scripts\run-01.ps1
```

Скрипт запускает QEMU с последовательной консолью в текущем терминале.
Выход из QEMU - `Ctrl-A X`. Без дискеты, прямо с жёсткого диска:

```powershell
.\scripts\run-01.ps1 -Disk
```

Необязательный `-Vga` переключает на VGA-окно, `-Net`/`-Sound` добавляют
SLIP-порт и SB16.

Для подключения по TCP:

```powershell
.\scripts\run-01.ps1 -Tcp
```

и затем подключиться к `127.0.0.1:4444` (например, `telnet`/`nc` или
`python scripts/serial01.py "ls"`).

Требуется `qemu-system-i386`. Скрипт ищет его в `C:\qemu`, `tools\qemu`
или `PATH`.

После загрузки появляется приглашение:

```
retro#
```

Вход выполнен как `root`, пароля нет.

## Ручной запуск QEMU

```sh
qemu-system-i386 \
  -drive format=raw,file=Image,index=0,if=floppy -boot a \
  -drive format=raw,file=hd_oldlinux.img,index=1,if=ide \
  -m 8 -machine pc -nic none -display none -serial stdio
```

На Windows QEMU не умеет открывать файлы по путям с не-ASCII символами,
поэтому `run-01.ps1` предварительно копирует образы во временный
ASCII-каталог.

## Загрузка с диска

`distro/hd_boot.img` - самодостаточный загрузочный диск: MBR-загрузчик
(`boot/boot_hd.asm`, NASM) читает ядро с LBA 1, используя CHS-геометрию BIOS,
после чего ядро монтирует Minix-раздел, сдвинутый на LBA 1024. Адресация идёт
через таблицу разделов (`ROOT_DEV=0x301`), поэтому сдвиг прозрачен. Дискета не
нужна.

Пересборка (нужен `nasm`):

```sh
python3 scripts/make-boot-disk.py --base distro/hd_oldlinux.img \
  --kernel distro/system.vga.bin --out distro/hd_boot.img
```

На Windows: `--nasm C:\mingw32\bin\nasm.exe`.

## Полезное в системе

```sh
ls /bin                 # список утилит
grep -n root /etc/passwd
hello
cat /etc/motd
vim /etc/profile        # редактор есть
make                    # make есть, компилятора нет
as, ld                  # ассемблер и линковщик есть
```

## Клавиатура

В VGA-сборке (`Image.vga`) используется US-раскладка: таблицы
`key_map`/`shift_map` в `kernel/keyboard.s` заменены скриптом
`scripts/patch_keyboard_us.py`. В serial-сборке раскладку задаёт терминал
хоста, ядро получает уже готовые символы.

## Оконный интерфейс

В образе есть `fm` - полноэкранный файловый менеджер с окнами и диалогами
в стиле Norton Commander:

```sh
fm          # текущий каталог
fm /etc     # другой каталог
```

Управление: стрелки, Enter/v - открыть каталог или посмотреть файл,
Backspace - вверх, `h` - помощь, `q` - выход. Это текстовый VT102-интерфейс,
а не X11: ядро 0.01 умеет только текстовый VGA-режим. Полноценная
графика потребовала бы framebuffer-драйвера и гораздо большего объёма работ.

## Сеть (TCP/IP)

В ядре 0.01 сетевого стека нет, поэтому в дистрибутив добавлен минимальный
userland-стек IPv4/ICMP/UDP/TCP поверх SLIP на COM2.

Терминал 1 - хост-пир:

```powershell
python scripts\slip_peer.py 127.0.0.1 4445
```

Терминал 2 - QEMU с подключённым COM2:

```powershell
.\scripts\run-01.ps1 -Net        # или .\scripts\run-01.ps1 -Vga -Net
```

В гостевой оболочке:

```sh
net ping        # ICMP echo к 10.0.0.2
net udp HI      # UDP echo на порт 7
net tcp HI      # TCP echo на порт 7
net web http://example.com/   # открыть страницу как текст
```

Адреса: гость `10.0.0.1`, хост-пир `10.0.0.2`. Это демонстрационный стек:
без сокетного API, Ethernet/ARP, ретрансмиссий и скользящего окна.
Полноценный TCP/IP в ядре (как в Linux 0.95+) - отдельный крупный проект.

`net web` - это текстовый клиент: страницу скачивает хост-пир (поэтому
работают и `https://`-ссылки, TLS завершается на хосте), а гость получает
готовый HTML и показывает текст без тегов, CSS и картинок. Ссылки не
кликабельны, JavaScript не выполняется.

## Графика (VGA 640×480×16)

В ядро добавлен драйвер `/dev/vga` (`src/kernel/vga.c`), который умеет
переключать VGA в режим 12h (640×480, 4 плоскости, 16 цветов) и отдавать
пользователю плоскости по одной через `ioctl`/`write`.

Демо `gfx` рисует «рабочий стол» с окнами, шрифтом 8×8 и палитрой:

```sh
gfx
```

Управление: стрелки двигают окно, `q` — выход и восстановление текстового
режима. Запускать лучше с VGA-окном:

```powershell
.\scripts\run-01.ps1 -Vga
```

`/dev/vga` не зависит от консоли: программу можно запустить и из serial-
сессии, но смотреть на результат придётся в VGA-окне или через screendump
QEMU (`scripts/ppm2png.py` переводит его в PNG).

## Другие платформы

Инструкции для 86Box, PCem/PCbox, VirtualBox и VMware Workstation плюс
готовые VMDK/VDI-образы: [docs/PLATFORMS.md](docs/PLATFORMS.md).

## Звук и MP3

В ядро добавлен драйвер Sound Blaster 16 (`/dev/dsp`, 8-битный mono PCM
через DMA). Утилиты:

```sh
sound tone 440 1000        # тон 440 Гц, 1 секунда
sound play file.wav       # проиграть WAV
mp3 /share/test.mp3       # MP3 -> /tmp/out.wav
mp3 play /share/test.mp3  # MP3 -> SB16
```

В QEMU нужен эмулятор SB16 и аудиобэкенд:

```powershell
.\scripts\run-01.ps1 -Vga -Sound
```

или вручную `-audiodev wav,id=snd0,path=audio.wav -device sb16,audiodev=snd0`.

Декодер MP3 (minimp3) использует x87-float. В QEMU с FPU три секунды MP3
декодируются примерно за секунду; на реальном 386DX без сопроцессора он
не пойдёт, а с 387 будет заметно медленнее. Выход 8-битный mono, так что
звук демонстрационный.

## Как править образ диска из Windows

Windows не умеет монтировать Minix v1, поэтому «подключить образ как диск» не
получится. В проекте есть собственный редактор `scripts/minixfs.py` — он
работает с образом напрямую, без Linux и драйверов.

```powershell
copy distro\hd_oldlinux.img C:\vm\work.img

python scripts\minixfs.py C:\vm\work.img ls /etc
python scripts\minixfs.py C:\vm\work.img tree /bin
python scripts\minixfs.py C:\vm\work.img get /etc/motd C:\vm\motd.txt
python scripts\minixfs.py C:\vm\work.img put C:\vm\motd.txt /etc/motd2 644
python scripts\minixfs.py C:\vm\work.img rm /etc/motd2
python scripts\minixfs.py C:\vm\work.img mkdir /share/new
python scripts\minixfs.py C:\vm\work.img rmdir /share/new
python scripts\minixfs.py C:\vm\work.img dev /dev/dsp 11 0
python scripts\minixfs.py C:\vm\work.img verify
```

Для VMDK/VDI сначала сконвертируйте в raw и обратно (QEMU):

```powershell
& C:\qemu\qemu-img.exe convert -O raw distro\hd_oldlinux.vmdk C:\vm\work.img
# ... правки через minixfs.py ...
& C:\qemu\qemu-img.exe convert -O vmdk C:\vm\work.img distro\hd_oldlinux.vmdk
& C:\qemu\qemu-img.exe convert -O vdi  C:\vm\work.img distro\hd_oldlinux.vdi
```

Важно:
- перед правкой остановите QEMU/VMware/VirtualBox/эмулятор;
- работайте с копией: у файловой системы нет журнала, прерывание записи
  может испортить образ;
- после правки raw-образа VMDK/VDI нужно переконвертировать заново.

Альтернатива для уже запущенной системы: загрузить файл в гостя через
serial (`scripts/upload01.py`) и пользоваться обычными `cp`/`rm` внутри 0.01.

## Важно

- Не выходите из shell командой `exit`: shell - PID 1, после его
  завершения ядро 0.01 останавливается. Завершайте QEMU (`Ctrl-A X`).
- В этом ядре нет TCP/IP, мыши и современных syscall'ов (`mknod`,
  `rename` и др. не реализованы). Файлы в образ добавляются offline-
  инструментом `scripts/minixfs.py`.
- Консоль выведена на COM1 патчем ядра; VGA-вывод в этой сборке не
  используется. Это удобно для QEMU без графического окна.
- Ядро 0.01 однозадачное по современным меркам, без защиты памяти
  в привычном понимании. Не используйте как что-то кроме ретро-стенда.

## Сборка

Нужен Linux-сборщик (проверено на Debian 12) с:

```sh
sudo apt install build-essential gcc-multilib bin86 make patch python3
```

Порядок:

```sh
# 1. userland -> distro/bin
bash scripts/build-userland.sh

# 2. ядро -> distro/Image и distro/Image.vga
bash scripts/build-kernel.sh

# 3. корневой образ -> distro/hd_oldlinux.img
python3 scripts/make-distro.py
```

Исходный корневой образ `src/oldlinux/hd_oldlinux.img` должен
присутствовать (это распакованный `hd_oldlinux.img` из oldlinux.org,
SHA-256 zip-архива: `1c4ac3fc6e38ab55731b2e1c1ec268c095cdd4c1329f6e523606483510b76078`).

Для разработки в Linux можно поднять Debian-ВМ скриптом
`scripts/run-vm.ps1` (QEMU + SSH на `127.0.0.1:2222`, ключ
`tools/vm_key`, cloud-init seed в `tools/seed`).

## Структура проекта

```
distro/                 готовый дистрибутив (образы и бинарники)
boot/
  boot_hd.asm           MBR-загрузчик для загрузки с жёсткого диска
scripts/
  run-01.ps1            запуск дистрибутива в QEMU
  run-vm.ps1            запуск Debian-сборщика
  build-kernel.sh       сборка ядра 0.01 (в Linux)
  build-userland.sh     сборка пользовательских программ (в Linux)
  make-distro.py        сборка корневого Minix-образа
  make-boot-disk.py     сборка загрузочного диска (MBR + ядро + раздел)
  minixfs.py            читатель/писатель Minix v1
  serial01.py           отправка команд в консоль 0.01
  slip_peer.py          хост-пир SLIP + ICMP/UDP/TCP
  upload01.py           загрузка файла в гостя через serial
  qemu01.py             управление QEMU-монитором (VGA/регистры)
  ppm2png.py            конвертация screendump QEMU в PNG
src/
  linux/                оригинальный linux-0.01.tar.gz распакованный
  linux-0.01-qemu/      база порта под современный GCC
  kernel/vga.c          драйвер /dev/vga (копируется при сборке)
  patches/              наши патчи и изменённые файлы
  oldlinux/             базовый root-образ
userland/               исходники наших программ для 0.01
tools/                  seed/ключ для сборочной ВМ
```

## Происхождение и лицензии

- Linux 0.01: (C) Linus Torvalds, GNU GPL.
- Порт совместимости: `joeangel/linux-0.01`, производная от
  `OS-LAB-DaejinUniv/oslab-linux`; см. README исходного репозитория.
- `hd_oldlinux.img`: проект oldlinux.org / OS-LAB; лицензии входящих
  в него программ - соответствующие (в основном GPL).
- Наши патчи и утилиты (`userland/`, `scripts/`): GNU GPL v2.
