/*
 This project is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 Deviation is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with Deviation.  If not, see <http://www.gnu.org/licenses/>.
 */

/* Standalone, RAM-only test program for the stock Radiolink radio module (a transmitter with the original
   module, not a bare CC2500). It is not part of the Deviation build. See README.md in this folder.

   It sets up SPI2 (PB12 = CSN, PB13 = SCK, PB14 = MISO, PB15 = MOSI) and sends one 41-byte channel
   frame every 10 ms:
     bytes 0..3   AA AA 29 01
     bytes 4..23  ch1..ch10, big-endian u16 (centre 2000, stock range 612..3388)
     bytes 24..39 8 more big-endian u16 values (probably failsafe for ch1..ch8; not confirmed)
     byte 40      8-bit sum of bytes 4..39
   The module's reply (55 55 xx 33 ...) is logged to USART1 (115200) twice a second.

   Test pattern (repeats every 8 s): centre 3 s, ch1 and ch4 to 1000 for 2 s, to 3000 for 2 s,
   centre 1 s. ch5 is low for the first 2 s of each cycle, then high. ch9 is held high and ch10 low,
   because the receiver used in the test needed that. All other channels stay at centre.

   Never touches flash. Load into RAM with the ROM bootloader, for example:
     stm32flash -b 57600 -w test.bin -S 0x2000C000 -g 0x2000C000 /dev/ttyXXX */
#include <stdint.h>
#define REG(a) (*(volatile uint32_t *)(a))
#define RCC_CR 0x40021000u
#define RCC_CFGR 0x40021004u
#define RCC_APB2ENR 0x40021018u
#define RCC_APB1ENR 0x4002101Cu
#define FLASH_ACR 0x40022000u
#define GPIOA_CRH 0x40010804u
#define GPIOB_CRH 0x40010C04u
#define GPIOB_ODR 0x40010C0Cu
#define GPIOB_BSRR 0x40010C10u
#define GPIOB_BRR 0x40010C14u
#define SPI2_CR1 0x40003800u
#define SPI2_SR 0x40003808u
#define SPI2_DR 0x4000380Cu
#define U_SR 0x40013800u
#define U_DR 0x40013804u
#define U_BRR 0x40013808u
#define U_CR1 0x4001380Cu
#define SYST_CSR 0xE000E010u
#define SYST_RVR 0xE000E014u
#define SYST_CVR 0xE000E018u
#define CENTRE 2000u
#define LEFT 1000u
#define RIGHT 3000u
#define LOWEST 612u
#define HIGHEST 3388u

void reset(void);
__attribute__((section(".vec"), used)) const uint32_t vec[2] = {0x20010000u, (uint32_t)reset};

static uint32_t sysclk = 8000000u;
static void putc_(char c) { uint32_t n = 200000u; while (!(REG(U_SR) & 0x80u) && --n) { } REG(U_DR) = (uint8_t)c; }
static void puts_(const char *s) { while (*s) putc_(*s++); }
static void hex2(uint8_t v) { const char *h = "0123456789ABCDEF"; putc_(h[v >> 4]); putc_(h[v & 15u]); }
static void dec(uint32_t v) { char b[11]; int i = 10; b[i] = 0; do { b[--i] = (char)('0' + v % 10u); v /= 10u; } while (v); puts_(&b[i]); }

static void clock_72mhz(void) {
    REG(RCC_CR) |= 1u << 16;                                   /* HSE on */
    uint32_t n = 0;
    while (!(REG(RCC_CR) & (1u << 17)) && ++n < 2000000u) { }
    if (!(REG(RCC_CR) & (1u << 17))) return;                   /* stay on HSI 8 MHz */
    REG(FLASH_ACR) = 0x12u;                                    /* prefetch, 2 wait states */
    REG(RCC_CFGR) = (7u << 18) | (1u << 16) | (4u << 8);       /* PLL x9 from HSE, APB1 /2 */
    REG(RCC_CR) |= 1u << 24;
    n = 0; while (!(REG(RCC_CR) & (1u << 25)) && ++n < 2000000u) { }
    if (!(REG(RCC_CR) & (1u << 25))) return;
    REG(RCC_CFGR) |= 2u; while (((REG(RCC_CFGR) >> 2) & 3u) != 2u) { }
    sysclk = 72000000u;
}
static void uart_init(void) {
    REG(RCC_APB2ENR) |= (1u << 0) | (1u << 2) | (1u << 14);
    REG(GPIOA_CRH) = (REG(GPIOA_CRH) & ~0xFF0u) | 0x4B0u;
    REG(U_CR1) = 0; REG(U_BRR) = (sysclk + 57600u) / 115200u; REG(U_CR1) = (1u << 13) | (1u << 3) | (1u << 2);
}
static void spi_init(void) {                                   /* mirrors stock 0x0801A4AC + baud select 4 */
    REG(RCC_APB2ENR) |= (1u << 0) | (1u << 3);
    REG(RCC_APB1ENR) |= 1u << 14;
    uint32_t crh = REG(GPIOB_CRH);
    crh = (crh & 0x000FFFFFu) | 0xAAA00000u;                   /* PB13..15 AF push-pull 2 MHz */
    crh = (crh & ~0x000FF000u) | 0x00022000u;                  /* PB11, PB12 output push-pull 2 MHz */
    REG(GPIOB_CRH) = crh;
    REG(GPIOB_BSRR) = (1u << 11) | (1u << 12) | (1u << 13) | (1u << 14) | (1u << 15);
    REG(SPI2_CR1) = 0x200u | 0x100u | 4u | (4u << 3);          /* SSM, SSI, master, fPCLK/32, mode 0 */
    REG(SPI2_CR1) |= 0x40u;
}
static int xfer(uint8_t b, uint8_t *in) {
    uint32_t n = 0;
    while (!(REG(SPI2_SR) & 2u)) if (++n > 100000u) return 0;
    REG(SPI2_DR) = b;
    n = 0;
    while (!(REG(SPI2_SR) & 1u)) if (++n > 100000u) return 0;
    *in = (uint8_t)REG(SPI2_DR);
    return 1;
}
static void delay_ms(uint32_t ms) {
    REG(SYST_RVR) = sysclk / 1000u - 1u; REG(SYST_CVR) = 0; REG(SYST_CSR) = 5u;
    while (ms--) { while (!(REG(SYST_CSR) & (1u << 16))) { } }
}

void reset(void) {
    clock_72mhz();
    uart_init();
    puts_("\r\nRadiolink stock module SPI test, sysclk="); dec(sysclk); puts_("\r\n");
    spi_init();
    delay_ms(500);
    uint8_t tx[41], rx[41];
    uint32_t t = 0, frames = 0, errs = 0;
    for (;;) {
        uint32_t phase = t % 8000u, steer;
        if (phase < 3000u) steer = CENTRE; else if (phase < 5000u) steer = LEFT; else if (phase < 7000u) steer = RIGHT; else steer = CENTRE;
        uint16_t ch[10];
        for (int i = 0; i < 10; i++) ch[i] = CENTRE;
        ch[0] = (uint16_t)steer; ch[3] = (uint16_t)steer;
        ch[4] = (phase < 2000u) ? LOWEST : HIGHEST;           /* ch5: low for the first 2 s of each cycle, then high */
        ch[8] = HIGHEST;                                       /* ch9 held high (needed by the test receiver) */
        ch[9] = LOWEST;                                        /* ch10 low */
        tx[0] = 0xAA; tx[1] = 0xAA; tx[2] = 0x29; tx[3] = 0x01;
        for (int i = 0; i < 10; i++) { tx[4 + 2 * i] = (uint8_t)(ch[i] >> 8); tx[5 + 2 * i] = (uint8_t)ch[i]; }
        for (int i = 0; i < 8; i++) { uint16_t v = (i == 4) ? LOWEST : CENTRE; /* if these are failsafe values: ch5 low */ tx[24 + 2 * i] = (uint8_t)(v >> 8); tx[25 + 2 * i] = (uint8_t)v; }
        uint8_t sum = 0; for (int i = 4; i < 40; i++) sum = (uint8_t)(sum + tx[i]); tx[40] = sum;
        REG(GPIOB_BRR) = 1u << 12;
        int ok = 1; for (int i = 0; i < 41; i++) ok &= xfer(tx[i], &rx[i]);
        REG(GPIOB_BSRR) = 1u << 12;
        frames++; if (!ok) errs++;
        if ((frames % 50u) == 1u) {                            /* twice a second: state + module reply */
            puts_("t="); dec(t); puts_(" steer="); dec(steer); puts_(" err="); dec(errs); puts_(" rx:");
            for (int i = 0; i < 41; i++) { putc_(' '); hex2(rx[i]); }
            puts_("\r\n");
        }
        delay_ms(10); t += 10u;
    }
}
