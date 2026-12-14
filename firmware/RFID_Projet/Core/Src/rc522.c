/*
 * rc522.c - Driver minimal MFRC522 pour STM32 HAL (lecture d'UID)
 */
#include "rc522.h"
#include <stdio.h>

/* 1 = affiche dans la console la raison d'un échec de lecture (carte vue mais mal lue) */
#define RC522_DEBUG 1

/* Registres MFRC522 */
#define CommandReg     0x01
#define ComIEnReg      0x02
#define ComIrqReg      0x04
#define ErrorReg       0x06
#define FIFODataReg    0x09
#define FIFOLevelReg   0x0A
#define ControlReg     0x0C
#define BitFramingReg  0x0D
#define ModeReg        0x11
#define CollReg        0x0E
#define RFCfgReg       0x26
#define TxControlReg   0x14
#define TxASKReg       0x15
#define TModeReg       0x2A
#define TPrescalerReg  0x2B
#define TReloadRegH    0x2C
#define TReloadRegL    0x2D
#define VersionReg     0x37

/* Commandes MFRC522 */
#define PCD_IDLE        0x00
#define PCD_TRANSCEIVE  0x0C
#define PCD_SOFTRESET   0x0F

/* Commandes carte (PICC) */
#define PICC_REQA       0x26
#define PICC_WUPA       0x52   /* réveille aussi les cartes déjà lues (état READY/HALT) */
#define PICC_ANTICOLL   0x93

static SPI_HandleTypeDef *rc_spi;

static inline void cs_low(void)  { HAL_GPIO_WritePin(RC522_CS_PORT, RC522_CS_PIN, GPIO_PIN_RESET); }
static inline void cs_high(void) { HAL_GPIO_WritePin(RC522_CS_PORT, RC522_CS_PIN, GPIO_PIN_SET); }

static void wr(uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = { (uint8_t)((reg << 1) & 0x7E), val };
    cs_low();
    HAL_SPI_Transmit(rc_spi, buf, 2, 10);
    cs_high();
}

static uint8_t rd(uint8_t reg)
{
    uint8_t tx[2] = { (uint8_t)(((reg << 1) & 0x7E) | 0x80), 0x00 };
    uint8_t rx[2] = { 0 };
    cs_low();
    HAL_SPI_TransmitReceive(rc_spi, tx, rx, 2, 10);
    cs_high();
    return rx[1];
}

static void set_bits(uint8_t reg, uint8_t mask) { wr(reg, rd(reg) | mask); }
static void clr_bits(uint8_t reg, uint8_t mask) { wr(reg, rd(reg) & (uint8_t)~mask); }

/* Envoie des octets à la carte et récupère la réponse */
static RC522_Status transceive(const uint8_t *send, uint8_t sendLen,
                               uint8_t *back, uint8_t backMax, uint16_t *backBits)
{
    uint8_t irq, n, lastBits;
    uint32_t t0;

    wr(ComIEnReg, 0xF7);
    wr(ComIrqReg, 0x7F);            /* efface toutes les interruptions */
    wr(CommandReg, PCD_IDLE);
    wr(FIFOLevelReg, 0x80);         /* vide la FIFO */
    for (uint8_t i = 0; i < sendLen; i++) wr(FIFODataReg, send[i]);

    wr(CommandReg, PCD_TRANSCEIVE);
    set_bits(BitFramingReg, 0x80);  /* StartSend */

    t0 = HAL_GetTick();
    do {
        irq = rd(ComIrqReg);
        if (irq & 0x01) {           /* timer interne écoulé : pas de carte */
            clr_bits(BitFramingReg, 0x80);
            return RC522_NOTAG;
        }
        if (HAL_GetTick() - t0 > 40) {
            clr_bits(BitFramingReg, 0x80);
            return RC522_ERR;
        }
    } while (!(irq & 0x30));        /* RxIRq ou IdleIRq */

    clr_bits(BitFramingReg, 0x80);
    if (rd(ErrorReg) & 0x1B) return RC522_ERR;

    n = rd(FIFOLevelReg);
    lastBits = rd(ControlReg) & 0x07;
    *backBits = lastBits ? (uint16_t)((n - 1) * 8 + lastBits) : (uint16_t)(n * 8);
    if (n > backMax) n = backMax;
    for (uint8_t i = 0; i < n; i++) back[i] = rd(FIFODataReg);
    return RC522_OK;
}

void RC522_Init(SPI_HandleTypeDef *hspi)
{
    rc_spi = hspi;
    cs_high();

    /* Reset matériel */
    HAL_GPIO_WritePin(RC522_RST_PORT, RC522_RST_PIN, GPIO_PIN_RESET);
    HAL_Delay(5);
    HAL_GPIO_WritePin(RC522_RST_PORT, RC522_RST_PIN, GPIO_PIN_SET);
    HAL_Delay(50);

    wr(CommandReg, PCD_SOFTRESET);
    HAL_Delay(50);

    wr(TModeReg, 0x80);       /* timer auto, ~25 ms de timeout */
    wr(TPrescalerReg, 0xA9);
    wr(TReloadRegH, 0x03);
    wr(TReloadRegL, 0xE8);
    wr(TxASKReg, 0x40);       /* modulation 100 % ASK */
    wr(ModeReg, 0x3D);        /* CRC preset 0x6363 */
    wr(RFCfgReg, 0x70);       /* gain de réception maximal (48 dB) : aide les lecteurs clones */
    set_bits(TxControlReg, 0x03);  /* antenne ON */
}

uint8_t RC522_ReadVersion(void) { return rd(VersionReg); }

RC522_Status RC522_ReadUID(uint8_t uid[4])
{
    uint8_t buf[5];
    uint16_t bits;
    RC522_Status st;

    /* 1) Réveil de la carte : WUPA sur 7 bits (répond même si la carte vient d'être lue) */
    uint8_t wupa = PICC_WUPA;
    wr(BitFramingReg, 0x07);
    st = transceive(&wupa, 1, buf, sizeof buf, &bits);
    if (st == RC522_NOTAG) return st;                /* aucune carte : cas normal, silencieux */
    if (st != RC522_OK || bits != 16) {
#if RC522_DEBUG
        printf("RC522: carte vue, reveil rate (st=%d, %u bits, err=0x%02X)\r\n", st, bits, rd(ErrorReg));
#endif
        return RC522_ERR;
    }

    /* 2) Anticollision : récupère l'UID (4 octets) + BCC */
    uint8_t cmd[2] = { PICC_ANTICOLL, 0x20 };
    wr(BitFramingReg, 0x00);
    clr_bits(CollReg, 0x80);
    st = transceive(cmd, 2, buf, sizeof buf, &bits);
    if (st != RC522_OK || bits != 40) {
#if RC522_DEBUG
        printf("RC522: lecture UID ratee (st=%d, %u bits, err=0x%02X)\r\n", st, bits, rd(ErrorReg));
#endif
        return RC522_ERR;
    }

    if ((buf[0] ^ buf[1] ^ buf[2] ^ buf[3]) != buf[4]) {
#if RC522_DEBUG
        printf("RC522: UID abime (controle BCC faux)\r\n");
#endif
        return RC522_ERR;
    }
    for (uint8_t i = 0; i < 4; i++) uid[i] = buf[i];
    return RC522_OK;
}
