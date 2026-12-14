/*
 * rc522.h - Driver minimal MFRC522 (RFID 13,56 MHz) pour STM32 HAL
 * Carte : B-L475E-IOT01A  |  Bus : SPI1 = PA5 (SCK), PA6 (MISO), PA7 (MOSI)
 */
#ifndef RC522_H
#define RC522_H

#include "main.h"
#include <stdint.h>

/* ---- Brochage (connecteur Arduino de la B-L475E-IOT01A) ---- */
#define RC522_CS_PORT   GPIOA
#define RC522_CS_PIN    GPIO_PIN_4    /* D7  (SDA/SS) */
#define RC522_RST_PORT  GPIOB
#define RC522_RST_PIN   GPIO_PIN_1    /* D6  (RST) */

typedef enum { RC522_OK = 0, RC522_NOTAG, RC522_ERR } RC522_Status;

void         RC522_Init(SPI_HandleTypeDef *hspi);
uint8_t      RC522_ReadVersion(void);            /* 0x91 ou 0x92 si le module répond */
RC522_Status RC522_ReadUID(uint8_t uid[4]);      /* lit l'UID (4 octets) d'une carte MIFARE */

#endif
