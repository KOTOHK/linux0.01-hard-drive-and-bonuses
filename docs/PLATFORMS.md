# Запуск в разных эмуляторах и виртуальных машинах

Дистрибутив рассчитан на **легаси-оборудование** (BIOS, а не UEFI):

- CPU: i386-совместимый (386/486 и новее);
- RAM: 8–16 МБ (ядро 0.01 не умеет больше 16 МБ);
- видео: стандартный VGA;
- IDE-контроллер;
- PS/2-клавиатура.

Дискета не обязательна: `hd_boot.img` — самодостаточный загрузочный диск
(MBR-загрузчик + ядро + Minix root-раздел).

```
hd_boot.img   загрузочный диск, raw (86Box, PCem, PCbox, QEMU)
hd_boot.vmdk  тот же диск для VMware
hd_boot.vdi   тот же диск для VirtualBox
Image         дискета с serial-консолью (альтернативный способ)
Image.vga     дискета с VGA-консолью
hd_oldlinux.img  только корневая ФС (для floppy boot и как вход сборки)
```

Загрузочный диск подключается как **первый IDE-диск (primary master)**.
Драйвер ядра работает через LBA28, поэтому геометрия диска не важна.
Для 86Box/PCem при ручной геометрии (Type 47) задайте ёмкость не меньше
82924 секторов (например 1024 цилиндра / 4 головы / 21 сектор).
Версия на дискете нужна, только если хочется загрузиться с флоппи.

## 86Box

1. Новая машина 386/486 (например, Socket 3 ASUS PVI-486SP3), CPU 486DX.
2. Memory: 8 MB.
3. Video: VGA.
4. HDD: IDE primary master → `hd_boot.img`.
5. Boot order: C: (дискета не нужна).
6. Для serial-консоли вместо этого вставьте `Image` в A: и подключите COM1
   к терминалу.

## PCem / PCbox

1. Машина 386/486 (например, Award 486), BIOS для 486.
2. RAM 8 MB, Video VGA.
3. HDD: IDE 0 → `hd_boot.img`.
4. Boot sequence C:.

## VirtualBox

```powershell
VBoxManage createvm --name Linux01Retro --ostype Other_32 --register
VBoxManage modifyvm Linux01Retro --memory 16 --firmware bios --ioapic off `
    --vram 8 --graphicscontroller vga --boot1 disk --nic none
VBoxManage storagectl Linux01Retro --name IDE --add ide
VBoxManage storageattach Linux01Retro --storagectl IDE --device 0 --port 0 `
    --type hdd --medium distro\hd_boot.vdi
VBoxManage startvm Linux01Retro
```

Важно: firmware **BIOS** (не EFI), graphics controller **VGA** (не VMSVGA),
диск на **IDE** (не SATA/AHCI/NVMe). Для serial-сборки с дискеты:

```powershell
VBoxManage storagectl Linux01Retro --name Floppy --add floppy
VBoxManage storageattach Linux01Retro --storagectl Floppy --device 0 --port 0 `
    --type fdd --medium distro\Image
VBoxManage modifyvm Linux01Retro --boot1 floppy --uart1 0x3F8 4 `
    --uartmode1 file C:\vm\com1.log
```

## VMware Workstation

1. New VM → «I will install the operating system later» → **Other 32-bit**.
2. RAM 16 МБ (если Workstation не даёт меньше 32 МБ, ставьте 32 МБ: ядро
   само ограничится 16 МБ).
3. Firmware: **BIOS**, не UEFI.
4. Disk: «Use an existing virtual disk» → `distro/hd_boot.vmdk`,
   контроллер **IDE**, primary master.
5. Boot order: hard disk first. Дискета не нужна.
6. 3D-ускорение выключить.

## QEMU (эталонная конфигурация)

```sh
qemu-system-i386 \
  -drive format=raw,file=hd_boot.img,index=0,if=ide \
  -m 8 -machine pc -nic none -display none -serial none
```

На Windows удобнее:

```powershell
.\scripts\run-01.ps1 -Disk
```

Для VGA-окна уберите `-display none` (или используйте `-Vga` без `-Disk`).

## Что проверено

- QEMU: `hd_boot.img` загружается **без дискеты** до `retro#`;
  проверены оба варианта ядра (serial и VGA), команда `hello` работает.
- VMDK и VDI: `qemu-img check` без ошибок, обратная конвертация в raw
  побайтно совпадает с `hd_boot.img`.
- 86Box, PCem/PCbox, VirtualBox и VMware Workstation в этой среде запустить
  нельзя, поэтому их конфигурации выше даны по требованиям ядра, а не
  проверены.

## Ограничения

- Сеть: встроенного TCP/IP нет; SLIP-стек требует второго COM-порта,
  подключённого к `scripts/slip_peer.py`.
- Мышь не поддерживается.
- Максимум 16 МБ RAM и только легаси BIOS.
