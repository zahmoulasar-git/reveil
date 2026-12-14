/*
 * badges.c - Stockage des badges dans la dernière page de la flash
 * STM32L475VG : 1 Mo, 2 banques de 512 Ko, pages de 2 Ko.
 * Dernière page = banque 2, page 255 -> adresse 0x080FF800.
 */
#include "badges.h"
#include <string.h>

#ifndef FLASH_ADR_BADGES
#define FLASH_ADR_BADGES  0x080FF800UL
#endif
#define MAGIC_BADGES      0xBADC0DE5UL

typedef struct {
  uint32_t magic;
  uint32_t nombre;
  uint8_t  uid[BADGES_MAX][4];
} StockBadges;   /* 48 octets : un multiple de 8, comme l'exige l'écriture en flash */

static StockBadges stock;

void Badges_Charger(void)
{
  memcpy(&stock, (const void *)FLASH_ADR_BADGES, sizeof stock);
  if (stock.magic != MAGIC_BADGES || stock.nombre > BADGES_MAX) {
    /* Page vierge ou abîmée : on part d'une liste vide */
    memset(&stock, 0, sizeof stock);
    stock.magic = MAGIC_BADGES;
  }
}

static int sauvegarder(void)
{
  FLASH_EraseInitTypeDef efface = {0};
  uint32_t erreur_page = 0;
  const uint64_t *mots = (const uint64_t *)&stock;
  int ok = 0;

  HAL_FLASH_Unlock();
  __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_ALL_ERRORS);

  efface.TypeErase = FLASH_TYPEERASE_PAGES;
  efface.Banks     = FLASH_BANK_2;
  efface.Page      = 255;
  efface.NbPages   = 1;
  if (HAL_FLASHEx_Erase(&efface, &erreur_page) != HAL_OK) ok = -2;

  for (uint32_t i = 0; ok == 0 && i < sizeof stock / 8; i++)
    if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD, FLASH_ADR_BADGES + 8 * i, mots[i]) != HAL_OK)
      ok = -2;

  HAL_FLASH_Lock();
  return ok;
}

static int chercher(const uint8_t uid[4])
{
  for (uint32_t i = 0; i < stock.nombre; i++)
    if (memcmp(stock.uid[i], uid, 4) == 0) return (int)i;
  return -1;
}

int Badges_EstAutorise(const uint8_t uid[4])
{
  return chercher(uid) >= 0;
}

int Badges_Basculer(const uint8_t uid[4])
{
  int pos = chercher(uid);
  int resultat;

  if (pos >= 0) {                           /* badge connu : on le retire        */
    for (uint32_t i = (uint32_t)pos; i + 1 < stock.nombre; i++)
      memcpy(stock.uid[i], stock.uid[i + 1], 4);
    stock.nombre--;
    memset(stock.uid[stock.nombre], 0, 4);
    resultat = -1;
  } else {                                  /* badge inconnu : on l'ajoute       */
    if (stock.nombre >= BADGES_MAX) return 0;
    memcpy(stock.uid[stock.nombre], uid, 4);
    stock.nombre++;
    resultat = 1;
  }
  return sauvegarder() == 0 ? resultat : -2;
}

uint8_t Badges_Nombre(void)
{
  return (uint8_t)stock.nombre;
}
