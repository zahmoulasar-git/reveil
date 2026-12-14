/*
 * m24sr.h - Driver minimal de l'étiquette NFC M24SR64-Y intégrée à la B-L475E-IOT01A
 * Le téléphone écrit un message NDEF (texte) dans l'étiquette par NFC,
 * le STM32 le lit par I2C2 (PB10 = SCL, PB11 = SDA).
 */
#ifndef M24SR_H
#define M24SR_H

#include "main.h"
#include <stdint.h>

#define M24SR_RFDIS_PORT  GPIOE
#define M24SR_RFDIS_PIN   GPIO_PIN_2   /* RF disable : niveau bas = NFC actif */

void M24SR_Init(I2C_HandleTypeDef *hi2c);

/* Lit le premier enregistrement "Texte" NDEF écrit par le téléphone.
 * Retour : longueur du texte (>0), 0 si l'étiquette est vide,
 *          <0 en cas d'erreur (téléphone en cours d'écriture, pas de texte...). */
int  M24SR_ReadText(char *out, uint16_t max);

/* Écrit une adresse web (enregistrement NDEF "URI") dans l'étiquette.
 * Le téléphone Android l'ouvre automatiquement dans Chrome quand on le pose.
 * Retour : 0 = OK, <0 = erreur (téléphone posé dessus pendant l'écriture...). */
int  M24SR_WriteURI(const char *uri);

/* Efface le message NDEF (le code devra être réécrit par le téléphone). */
int  M24SR_Clear(void);

#endif
