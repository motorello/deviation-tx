# Driving the stock Radiolink AT9/AT10 radio module over SPI2

This folder holds a small standalone test program and notes for talking to the
radio module that ships in a stock Radiolink AT10 (and, by the same wiring, the AT9).
It is **not** part of the Deviation build and nothing in `src/` was changed. It is
meant as a reference for adding a protocol driver for the stock module.

## Background

On a stock transmitter the device on SPI2 / PB12 is not a flash chip and not a bare
CC2500. It is the original Radiolink RF module, a "smart" module that does its own
frequency hopping and protocol handling. It only needs to be fed a frame with the
current channel values over SPI.

`radiolink_cc2500.c` assumes the module was replaced with a bare CC2500 and does the
hopping itself, so it cannot drive the stock module. `FLASH_SPI` on the same chip
select only makes sense with the 4-in-1 modification.

## SPI settings

| Item | Value |
|------|-------|
| Peripheral | SPI2, master |
| Mode | 0 (CPOL 0, CPHA 0), MSB first, 8-bit |
| Clock | fPCLK / 32 (APB1 is 36 MHz when the core runs at 72 MHz) |
| CSN | PB12, software controlled, low for the whole frame |
| SCK / MISO / MOSI | PB13 / PB14 / PB15 |
| Rate | one frame every 10 ms |

## Frame format (41 bytes)

| Bytes | Content |
|-------|---------|
| 0-3 | `AA AA 29 01` |
| 4-23 | ch1..ch10, each a big-endian u16 |
| 24-39 | 8 more big-endian u16 values, see below |
| 40 | 8-bit sum (mod 256) of bytes 4..39 |

Channel values: centre is 2000. The range used by the stock switches and sticks is
612..3388. A receiver outputting SBUS shows these as 306..1694, so the module halves
the value. To drive it from Deviation channel values, map the channel range
(-100%..+100%) linearly onto 612..3388 with 0% at 2000.

Bytes 24-39: the stock firmware fills these with eight further u16 values. They are
probably the failsafe values for ch1..ch8. This was not confirmed. The test program
sends centre (2000) for all of them, except ch5 which is sent low (612), and the
module worked with that.

The module answers on MISO with a frame starting `55 55 xx 33 ...`. Byte 7 of the
reply changes between frames. The test program only logs it; its meaning is not known.

No bind or ID handshake was needed with the module and receiver used in the test.

The stock firmware (V1.4.5a) also contains a second frame type, `AA AA 29 11 ...`,
selected by a flag. It was not needed and is not described here.

## Test program

`stock_module_test.c` is a freestanding program that runs from RAM. It sets the core to
72 MHz, configures SPI2 and USART1, and then sends the frame above every 10 ms while
sweeping the test pattern described in the file header. It logs the state and the
module reply on USART1 at 115200 baud, twice a second. It never writes flash.

Build (any arm-none-eabi-gcc):

    arm-none-eabi-gcc -mcpu=cortex-m3 -mthumb -Os -ffreestanding -nostdlib \
        -Wall -Wextra -Wno-override-init -T link.ld -o stock_module_test.elf \
        stock_module_test.c -lgcc
    arm-none-eabi-objcopy -O binary stock_module_test.elf stock_module_test.bin

It compiles without warnings (about 1 KB of code). It is linked for RAM at
0x2000C000 and can be loaded with the STM32 ROM bootloader, for example:

    stm32flash -b 57600 -w stock_module_test.bin -S 0x2000C000 -g 0x2000C000 /dev/ttyXXX

A reset returns the transmitter to its normal firmware.

## What was and was not tested

Tested: this program, differing from the tested build only in comments and the banner
string, was run from RAM on a stock AT10 with the official V1.4.5a firmware still in
flash. It drove the stock radio module and a bound receiver, and a vehicle connected to
that receiver steered according to the test pattern.

Not tested: nothing here was run inside Deviation. There is no protocol driver in
this change, and the exact channel scaling in Deviation's mixer was not exercised on
hardware. The AT9 was not tested at all. The cleaned-up copy in this folder was
compiled but not re-run on the transmitter.
