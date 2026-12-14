/*
 * ssd1306.h - Driver minimal pour écran OLED 0,96" 128x64 I2C (SSD1306)
 * Carte : B-L475E-IOT01A  |  Bus : I2C1 = PB8 (SCL, D15), PB9 (SDA, D14)
 */
#ifndef SSD1306_H
#define SSD1306_H

#include "main.h"
#include <stdint.h>

#define SSD1306_ADDR    (0x3C << 1)   /* si l'écran reste noir, essayer (0x3D << 1) */
#define SSD1306_WIDTH   128
#define SSD1306_HEIGHT  64

int  SSD1306_Init(I2C_HandleTypeDef *hi2c);   /* 0 = OK, -1 = écran non détecté */
void SSD1306_Clear(void);
void SSD1306_Pixel(uint8_t x, uint8_t y, uint8_t allume);
void SSD1306_FillRect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t allume);
/* scale = taille du texte : 1 (petit, 6 px par lettre), 2, 3... */
void SSD1306_DrawString(uint8_t x, uint8_t y, const char *s, uint8_t scale);
/* Largeur en pixels d'un texte, pratique pour le centrer */
uint8_t SSD1306_TextWidth(const char *s, uint8_t scale);
void SSD1306_DrawStringCentre(uint8_t y, const char *s, uint8_t scale);
void SSD1306_Update(void);   /* envoie l'image à l'écran */
void SSD1306_Invert(uint8_t inverse);   /* 1 = couleurs inversées (pour faire clignoter) */

#endif
