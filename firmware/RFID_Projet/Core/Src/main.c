/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "ssd1306.h"
#include "rc522.h"
#include "badges.h"
#include <stdio.h>
#include "m24sr.h"
#include <string.h>
#include <stdlib.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
I2C_HandleTypeDef hi2c1;
I2C_HandleTypeDef hi2c2;

RTC_HandleTypeDef hrtc;

SPI_HandleTypeDef hspi1;
SPI_HandleTypeDef hspi3;

TIM_HandleTypeDef htim3;

UART_HandleTypeDef huart1;

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_SPI1_Init(void);
static void MX_TIM3_Init(void);
static void MX_USART1_UART_Init(void);
static void MX_RTC_Init(void);
static void MX_I2C1_Init(void);
static void MX_SPI3_Init(void);
static void MX_I2C2_Init(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
int __io_putchar(int ch)
{
  HAL_UART_Transmit(&huart1, (uint8_t *)&ch, 1, 10);
  return ch;
}

static void buzzer_bip(uint32_t freq_hz, uint32_t duree_ms)
{
  uint32_t periode = 1000000 / freq_hz;
  __HAL_TIM_SET_AUTORELOAD(&htim3, periode - 1);
  __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_3, periode / 2);
  __HAL_TIM_SET_COUNTER(&htim3, 0);
  HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_3);
  HAL_Delay(duree_ms);
  HAL_TIM_PWM_Stop(&htim3, TIM_CHANNEL_3);
}

typedef enum { VEILLE, SONNERIE, CONTROLE } Etat;
#define DELAI_CONTROLE_MS  (5UL * 60UL * 1000UL)   /* contrôle 5 min après l'arrêt */
#define DUREE_CONTROLE_MS  60000UL                 /* 60 s pour repasser le badge */
static uint32_t controle_a = 0;                    /* 0 = pas de contrôle prévu */
static uint32_t debut_controle = 0;
static Etat etat = VEILLE;
static volatile uint8_t alarme_flag = 0;
static uint32_t debut_sonnerie = 0;
static uint8_t alarme_h = 0, alarme_m = 0;
#define RTC_DEJA_REGLEE  0x32F2   /* marque écrite dans la mémoire de sauvegarde de la RTC */
static uint32_t code_jour = 0;      /* code du jeu, nouveau à chaque alarme */
static int      jeu_gagne = 0;      /* 1 = marathon gagné : le badge peut couper */
static uint8_t  alarme_jours = 0x7F;/* bit 0 = lundi ... bit 6 = dimanche */
static uint8_t  alarme_on = 1;

/* Appelée automatiquement par la RTC à l'heure de l'alarme */
void HAL_RTC_AlarmAEventCallback(RTC_HandleTypeDef *hrtc)
{
  alarme_flag = 1;
}

static uint8_t bouton_appuye(void)   /* bouton bleu B1 : 0 V quand on appuie */
{
  return HAL_GPIO_ReadPin(BUTTON_EXTI13_GPIO_Port, BUTTON_EXTI13_Pin) == GPIO_PIN_RESET;
}

static void regler_heure(uint8_t h, uint8_t m, uint8_t s)
{
  RTC_TimeTypeDef t = {0};
  RTC_DateTypeDef d = {0};
  t.Hours = h; t.Minutes = m; t.Seconds = s;
  HAL_RTC_SetTime(&hrtc, &t, RTC_FORMAT_BIN);
  d.WeekDay = RTC_WEEKDAY_MONDAY; d.Month = RTC_MONTH_JANUARY; d.Date = 1; d.Year = 26;
  HAL_RTC_SetDate(&hrtc, &d, RTC_FORMAT_BIN);
  HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR0, RTC_DEJA_REGLEE);
}

/* L'alarme se répète automatiquement chaque jour à la même heure */
static void regler_alarme(uint8_t h, uint8_t m)
{
  RTC_AlarmTypeDef a = {0};
  a.AlarmTime.Hours = h; a.AlarmTime.Minutes = m; a.AlarmTime.Seconds = 0;
  a.AlarmMask = RTC_ALARMMASK_DATEWEEKDAY;
  a.AlarmSubSecondMask = RTC_ALARMSUBSECONDMASK_ALL;
  a.AlarmDateWeekDaySel = RTC_ALARMDATEWEEKDAYSEL_DATE;
  a.AlarmDateWeekDay = 1;
  a.Alarm = RTC_ALARM_A;
  HAL_RTC_SetAlarm_IT(&hrtc, &a, RTC_FORMAT_BIN);
  alarme_h = h;
  alarme_m = m;
  HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR1, ((uint32_t)h << 8) | m);   /* gardée après un RESET */
}

static void melodie_reveil(void)
{
  buzzer_bip(1047, 120);
  buzzer_bip(1319, 120);
  buzzer_bip(1568, 250);
}

/* ---------------- Écrans OLED ---------------- */
static void ecran_veille(uint8_t h, uint8_t m, uint8_t s)
{
  char txt[32];
  SSD1306_Clear();
  SSD1306_DrawStringCentre(0, "REVEIL RFID", 1);
  sprintf(txt, "%02d:%02d", h, m);
  SSD1306_DrawString(8, 16, txt, 3);
  sprintf(txt, ":%02d", s);
  SSD1306_DrawString(100, 30, txt, 1);
  SSD1306_FillRect(0, 50, 128, 1, 1);
  sprintf(txt, "Alarme %02d:%02d", alarme_h, alarme_m);
  SSD1306_DrawStringCentre(55, txt, 1);
  SSD1306_Update();
}

static void ecran_sonnerie(uint32_t secondes)
{
  char txt[32];
  SSD1306_Clear();
  SSD1306_DrawStringCentre(8, "DEBOUT !", 2);
  SSD1306_DrawStringCentre(36, jeu_gagne ? "Passe ton badge !" : "Pose ton telephone", 1);
  sprintf(txt, "Sonne depuis %lu s", (unsigned long)secondes);
  SSD1306_DrawStringCentre(52, txt, 1);
  SSD1306_Update();
  SSD1306_Invert((secondes % 2) == 1);
}

static void ecran_bonjour(uint32_t secondes)
{
  char txt[32];
  SSD1306_Invert(0);
  SSD1306_Clear();
  SSD1306_DrawStringCentre(6, "Bonjour !", 2);
  sprintf(txt, "Reveille en %lu s", (unsigned long)secondes);
  SSD1306_DrawStringCentre(34, txt, 1);
  SSD1306_DrawStringCentre(50, "Bonne journee", 1);
  SSD1306_Update();
}

static void ecran_refuse(void)
{
  SSD1306_Invert(0);
  SSD1306_Clear();
  SSD1306_DrawStringCentre(10, "REFUSE", 2);
  SSD1306_DrawStringCentre(40, "Badge inconnu", 1);
  SSD1306_Update();
}

static void ecran_badges(const char *ligne1, const char *ligne2)
{
  char txt[32];
  SSD1306_Invert(0);
  SSD1306_Clear();
  SSD1306_DrawStringCentre(0, "MODE BADGES", 1);
  SSD1306_FillRect(0, 10, 128, 1, 1);
  SSD1306_DrawStringCentre(18, ligne1, 2);
  SSD1306_DrawStringCentre(40, ligne2, 1);
  sprintf(txt, "%d badge(s) en memoire", Badges_Nombre());
  SSD1306_DrawStringCentre(55, txt, 1);
  SSD1306_Update();
}

/* ---------------- Mode d'ajout / suppression de badges ----------------
 * Entrée : bouton bleu B1 maintenu 3 s pendant la veille.
 * Badge inconnu -> ajouté ; badge déjà connu -> supprimé.
 * Sortie automatique après 10 s sans badge.                              */
static void mode_badges(void)
{
  uint8_t uid[4];
  char txt[32];
  uint32_t derniere_action = HAL_GetTick();

  printf("\r\n--- MODE BADGES : pose un badge (10 s) ---\r\n");
  melodie_reveil();
  ecran_badges("Pose un", "badge (10 s)");
  while (bouton_appuye()) HAL_Delay(10);          /* attend qu'on relâche B1 */

  while (HAL_GetTick() - derniere_action < 10000)
  {
    if (RC522_ReadUID(uid) == RC522_OK)
    {
      int r = Badges_Basculer(uid);
      sprintf(txt, "%02X %02X %02X %02X", uid[0], uid[1], uid[2], uid[3]);
      if (r == 1)       { ecran_badges("AJOUTE", txt);   buzzer_bip(2500, 150); }
      else if (r == -1) { ecran_badges("SUPPRIME", txt); buzzer_bip(800, 300); }
      else if (r == 0)  { ecran_badges("PLEIN", "10 badges max"); buzzer_bip(300, 500); }
      else              { ecran_badges("ERREUR", "ecriture flash"); buzzer_bip(300, 500); }
      printf("Badge %s -> %s\r\n", txt,
             r == 1 ? "AJOUTE" : r == -1 ? "SUPPRIME" : r == 0 ? "memoire pleine" : "ERREUR flash");
      HAL_Delay(1500);                            /* le temps de retirer le badge */
      ecran_badges("Pose un", "badge (10 s)");
      derniere_action = HAL_GetTick();
    }
    HAL_Delay(50);
  }
  printf("--- Fin du mode badges : %d badge(s) ---\r\n\r\n", Badges_Nombre());
  buzzer_bip(1500, 100);
}


/* ================= Liaison NFC avec le téléphone ================= */
#define ADRESSE_JEU  "https://zahmoulasar-git.github.io/reveil/"


/* Écrit l'adresse dans la puce NFC : le jeu (avec code) ou les réglages */
static void nfc_adresse(int avec_code)
{
  char url[80];
  if (avec_code) sprintf(url, ADRESSE_JEU "?code=%06lu", (unsigned long)code_jour);
  else           sprintf(url, ADRESSE_JEU "#reglages");

  for (int essai = 0; essai < 5; essai++)          /* le téléphone peut occuper la puce */
  {
    if (M24SR_WriteURI(url) == 0) { printf("NFC -> %s\r\n", url); return; }
    HAL_Delay(300);
  }
  printf("NFC : echec ecriture (telephone pose dessus ?)\r\n");
}

/* Règle la date et l'heure de l'horloge (RTC) */
static void reglage_rtc(int an, int mois, int jour, int jour_sem, int h, int mi, int s)
{
  RTC_TimeTypeDef t = {0};
  RTC_DateTypeDef d = {0};
  t.Hours = h; t.Minutes = mi; t.Seconds = s;
  t.DayLightSaving = RTC_DAYLIGHTSAVING_NONE;
  t.StoreOperation = RTC_STOREOPERATION_RESET;
  HAL_RTC_SetTime(&hrtc, &t, RTC_FORMAT_BIN);
  d.Year = (uint8_t)(an - 2000); d.Month = mois; d.Date = jour; d.WeekDay = jour_sem;
  HAL_RTC_SetDate(&hrtc, &d, RTC_FORMAT_BIN);
  HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR0, RTC_DEJA_REGLEE);
}

/* L'alarme doit-elle sonner aujourd'hui ? (jours choisis sur le téléphone) */
static int alarme_aujourdhui(void)
{
  RTC_TimeTypeDef t; RTC_DateTypeDef d;
  HAL_RTC_GetTime(&hrtc, &t, RTC_FORMAT_BIN);
  HAL_RTC_GetDate(&hrtc, &d, RTC_FORMAT_BIN);
  if (!alarme_on) return 0;
  if (d.WeekDay < 1 || d.WeekDay > 7) return 1;
  return (alarme_jours >> (d.WeekDay - 1)) & 1;
}

static void demarrer_sonnerie(void)
{
  etat = SONNERIE;
  debut_sonnerie = HAL_GetTick();
  jeu_gagne = 0;
  RTC_TimeTypeDef t; RTC_DateTypeDef d;
  HAL_RTC_GetTime(&hrtc, &t, RTC_FORMAT_BIN);
  HAL_RTC_GetDate(&hrtc, &d, RTC_FORMAT_BIN);
  code_jour = (HAL_GetTick() * 7919u + t.Seconds * 104729u + d.Date * 1299709u) % 1000000u;
  printf("*** ALARME ! Pose ton telephone : code du jeu %06lu ***\r\n", (unsigned long)code_jour);
  nfc_adresse(1);
}

static void ecran_joue_dabord(void)
{
  SSD1306_Invert(0);
  SSD1306_Clear();
  SSD1306_DrawStringCentre(4, "JOUE", 2);
  SSD1306_DrawStringCentre(24, "D'ABORD !", 2);
  SSD1306_DrawStringCentre(52, "Pose ton telephone", 1);
  SSD1306_Update();
}

/* Lit ce que le téléphone a écrit dans la puce NFC */
static void nfc_lire(void)
{
  char txt[64];
  if (M24SR_ReadText(txt, sizeof txt) <= 0) return;   /* vide, adresse, ou téléphone posé */

  if (txt[0] == 'R' && txt[1] == ';')                  /* ---- réglages ---- */
  {
    int v[11] = {0}, i = 0;
    char jours[8] = "1111111";
    char *p = strtok(txt + 2, ";");
    while (p != NULL && i < 11)
    {
      if (i == 9) { strncpy(jours, p, 7); jours[7] = '\0'; }
      else        v[i] = atoi(p);
      i++;
      p = strtok(NULL, ";");
    }
    if (i < 11) return;                                 /* message incomplet */

    reglage_rtc(v[0], v[1], v[2], v[3], v[4], v[5], v[6]);
    regler_alarme(v[7], v[8]);
    alarme_jours = 0;
    for (int k = 0; k < 7; k++) if (jours[k] == '1') alarme_jours |= (uint8_t)(1 << k);
    alarme_on = v[10] ? 1 : 0;
    HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR2, alarme_jours | (alarme_on << 7));   /* gardés après un RESET */

    printf("Telephone : heure %02d:%02d:%02d  date %02d/%02d/%d  alarme %02d:%02d  jours %s  %s\r\n",
           v[4], v[5], v[6], v[2], v[1], v[0], v[7], v[8], jours, alarme_on ? "ON" : "OFF");
    buzzer_bip(2000, 100);
    buzzer_bip(2600, 150);
    nfc_adresse(0);                                     /* remet la page des réglages */
  }
  else if (strncmp(txt, "GAGNE-", 6) == 0)              /* ---- victoire au jeu ---- */
  {
    if (etat == SONNERIE && !jeu_gagne && (uint32_t)atol(txt + 6) == code_jour)
    {
      jeu_gagne = 1;
      printf("Jeu gagne sur le telephone ! Passe ton badge.\r\n");
      buzzer_bip(1500, 100);
      buzzer_bip(2200, 200);
    }
  }
}
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_SPI1_Init();
  MX_TIM3_Init();
  MX_USART1_UART_Init();
  MX_RTC_Init();
  MX_I2C1_Init();
  MX_SPI3_Init();
  MX_I2C2_Init();
  /* USER CODE BEGIN 2 */
  setvbuf(stdout, NULL, _IONBF, 0);
  printf("\r\n=== Reveil RFID ===\r\n");
  RC522_Init(&hspi1);
  printf("Version RC522 : 0x%02X\r\n", RC522_ReadVersion());

  Badges_Charger();
  if (Badges_Nombre() == 0)
  {
	  uint8_t badge_defaut[4] = { 0x93, 0x3B, 0xC0, 0x1A };   /* ton badge (vu dans la console) */
    Badges_Basculer(badge_defaut);
    printf("Badge par defaut ajoute\r\n");
  }
  printf("Badges en memoire : %d\r\n", Badges_Nombre());

  if (HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR0) == RTC_DEJA_REGLEE)
  {
    /* L'horloge a continué de tourner pendant le RESET : on garde l'heure et l'alarme */
    uint32_t a = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR1);
    uint32_t j = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR2);
    if (j != 0) { alarme_jours = j & 0x7F; alarme_on = (j >> 7) & 1; }
    regler_alarme((a >> 8) & 0xFF, a & 0xFF);          /* réactive l'interruption d'alarme */
    RTC_TimeTypeDef t; RTC_DateTypeDef d;
    HAL_RTC_GetTime(&hrtc, &t, RTC_FORMAT_BIN);
    HAL_RTC_GetDate(&hrtc, &d, RTC_FORMAT_BIN);
    printf("Horloge conservee : %02d:%02d:%02d - Alarme : %02d:%02d\r\n",
           t.Hours, t.Minutes, t.Seconds, alarme_h, alarme_m);
  }
  else
  {
    /* Premier démarrage (après une coupure de courant) : heure du PC à la compilation.
       Le téléphone la corrigera (Réglages -> ENREGISTRER).                      */
    const char *heure_pc = __TIME__;
    uint8_t h = (heure_pc[0] - '0') * 10 + (heure_pc[1] - '0');
    uint8_t m = (heure_pc[3] - '0') * 10 + (heure_pc[4] - '0');
    uint8_t s = (heure_pc[6] - '0') * 10 + (heure_pc[7] - '0');
    regler_heure(h, m, s);

    /* Alarme 3 minutes plus tard (pour les tests) */
    uint8_t am = (m + 3) % 60;
    uint8_t ah = (m + 3 >= 60) ? (h + 1) % 24 : h;
    regler_alarme(ah, am);
    printf("Heure : %02d:%02d:%02d - Alarme : %02d:%02d\r\n", h, m, s, ah, am);
  }

  if (SSD1306_Init(&hi2c1) == 0) printf("Ecran OLED : OK\r\n");
  else                           printf("Ecran OLED : NON DETECTE\r\n");

  if (Badges_Nombre() == 0)
    printf("Aucun badge : maintiens le bouton bleu 3 s pour en ajouter.\r\n");
  /* NFC : téléphone posé = page des réglages */
  M24SR_Init(&hi2c2);
  nfc_adresse(0);
  buzzer_bip(2000, 150);
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    uint8_t uid[4];

    if (etat == VEILLE)
    {
      static uint32_t dernier_affichage = 0;
      static uint32_t debut_appui = 0;

      if (HAL_GetTick() - dernier_affichage >= 1000)
      {
        RTC_TimeTypeDef t; RTC_DateTypeDef d;
        HAL_RTC_GetTime(&hrtc, &t, RTC_FORMAT_BIN);
        HAL_RTC_GetDate(&hrtc, &d, RTC_FORMAT_BIN);
        printf("%02d:%02d:%02d   RC522=0x%02X   badges=%d\r\n", t.Hours, t.Minutes, t.Seconds, RC522_ReadVersion(), Badges_Nombre());
        ecran_veille(t.Hours, t.Minutes, t.Seconds);
        dernier_affichage = HAL_GetTick();
      }

      if (RC522_ReadUID(uid) == RC522_OK)
      {
        printf("Badge %02X %02X %02X %02X (%s)\r\n", uid[0], uid[1], uid[2], uid[3],
               Badges_EstAutorise(uid) ? "autorise" : "inconnu");
        HAL_Delay(1000);
      }

      /* Bouton bleu maintenu 3 s -> mode badges */
      if (bouton_appuye())
      {
        if (debut_appui == 0) debut_appui = HAL_GetTick();
        else if (HAL_GetTick() - debut_appui >= 3000)
        {
          mode_badges();
          debut_appui = 0;
          dernier_affichage = 0;          /* réaffiche l'heure tout de suite */
        }
      }
      else debut_appui = 0;
      /* Contrôle de réveil : 5 min après l'arrêt, il faut repasser le badge */
      if (controle_a != 0 && (int32_t)(HAL_GetTick() - controle_a) >= 0)
      {
        controle_a = 0;
        etat = CONTROLE;
        debut_controle = HAL_GetTick();
        printf("*** CONTROLE : tu es reveille ? Repasse ton badge (60 s) ***\r\n");
        buzzer_bip(1200, 200);
      }
      if (alarme_flag)
      {
        alarme_flag = 0;
        if (alarme_aujourdhui()) demarrer_sonnerie();
        else printf("Alarme ignoree aujourd'hui (jour non choisi ou alarme OFF)\r\n");
      }

      /* toutes les 2 s : le téléphone a-t-il envoyé des réglages ? */
      static uint32_t derniere_lecture_nfc = 0;
      if (HAL_GetTick() - derniere_lecture_nfc > 2000)
      {
        derniere_lecture_nfc = HAL_GetTick();
        nfc_lire();
      }
    }
    else if (etat == CONTROLE)
    {
      uint32_t ecoule = HAL_GetTick() - debut_controle;
      char txt[24];
      SSD1306_Invert(0);
      SSD1306_Clear();
      SSD1306_DrawStringCentre(4, "REVEILLE ?", 2);
      SSD1306_DrawStringCentre(30, "Passe ton badge", 1);
      sprintf(txt, "%lu s", (unsigned long)((DUREE_CONTROLE_MS - ecoule) / 1000));
      SSD1306_DrawStringCentre(46, txt, 2);
      SSD1306_Update();

      if ((ecoule / 1000) % 10 == 0) buzzer_bip(1200, 60);    /* petit bip toutes les 10 s */

      if (RC522_ReadUID(uid) == RC522_OK && Badges_EstAutorise(uid))
      {
        printf("Controle reussi : bonne journee !\r\n");
        ecran_bonjour(ecoule / 1000);
        buzzer_bip(2000, 150);
        HAL_Delay(2000);
        etat = VEILLE;
      }
      else if (bouton_appuye())
      {
        printf("Controle annule (bouton B1)\r\n");
        etat = VEILLE;
      }
      else if (ecoule >= DUREE_CONTROLE_MS)
      {
        printf("*** Pas de badge : tu t'es rendormi ! L'ALARME REPART ***\r\n");
        demarrer_sonnerie();     /* nouveau code : il faut rejouer ! */
      }
      HAL_Delay(150);
    }
    else /* SONNERIE */
    {
      uint32_t ecoule = HAL_GetTick() - debut_sonnerie;
      uint32_t niveau = ecoule / 30000;
      if (niveau > 3) niveau = 3;
      ecran_sonnerie(ecoule / 1000);
      buzzer_bip(1500 + niveau * 700, 150);

      /* Pendant la pause, on surveille le badge et le bouton bleu toutes les 50 ms */
      uint32_t debut_pause = HAL_GetTick();
      while (etat == SONNERIE && HAL_GetTick() - debut_pause < 600 - niveau * 150)
      {
        if (RC522_ReadUID(uid) == RC522_OK)
        {
          if (Badges_EstAutorise(uid) && jeu_gagne)
          {
            printf("Badge OK ! Reveille en %lu secondes. Bonjour !\r\n", ecoule / 1000);
            ecran_bonjour(ecoule / 1000);
            melodie_reveil();
            HAL_Delay(3000);
            etat = VEILLE;
            controle_a = HAL_GetTick() + DELAI_CONTROLE_MS;   /* contrôle de réveil */
            nfc_adresse(0);
          }
          else if (Badges_EstAutorise(uid))
          {
            printf("Badge refuse : gagne d'abord le jeu sur le telephone !\r\n");
            ecran_joue_dabord();
            buzzer_bip(300, 500);
          }
          else
          {
            printf("Badge inconnu %02X %02X %02X %02X : refuse !\r\n", uid[0], uid[1], uid[2], uid[3]);
            ecran_refuse();
            buzzer_bip(300, 500);
          }
        }

        /* toutes les secondes : le téléphone a-t-il écrit la victoire ? */
        static uint32_t dernier_nfc = 0;
        if (!jeu_gagne && HAL_GetTick() - dernier_nfc > 1000)
        {
          dernier_nfc = HAL_GetTick();
          nfc_lire();
        }

        if (bouton_appuye())                  /* arrêt de secours (tests) */
        {
          printf("Arret de secours (bouton B1)\r\n");
          SSD1306_Invert(0);
          etat = VEILLE;
        }
        HAL_Delay(50);
      }
    }
    HAL_Delay(50);
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  if (HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure LSE Drive Capability
  */
  HAL_PWR_EnableBkUpAccess();
  __HAL_RCC_LSEDRIVE_CONFIG(RCC_LSEDRIVE_LOW);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_LSE|RCC_OSCILLATORTYPE_MSI;
  RCC_OscInitStruct.LSEState = RCC_LSE_ON;
  RCC_OscInitStruct.MSIState = RCC_MSI_ON;
  RCC_OscInitStruct.MSICalibrationValue = 0;
  RCC_OscInitStruct.MSIClockRange = RCC_MSIRANGE_6;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_MSI;
  RCC_OscInitStruct.PLL.PLLM = 1;
  RCC_OscInitStruct.PLL.PLLN = 40;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV7;
  RCC_OscInitStruct.PLL.PLLQ = RCC_PLLQ_DIV2;
  RCC_OscInitStruct.PLL.PLLR = RCC_PLLR_DIV2;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_4) != HAL_OK)
  {
    Error_Handler();
  }

  /** Enable MSI Auto calibration
  */
  HAL_RCCEx_EnableMSIPLLMode();
}

/**
  * @brief I2C1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_I2C1_Init(void)
{

  /* USER CODE BEGIN I2C1_Init 0 */

  /* USER CODE END I2C1_Init 0 */

  /* USER CODE BEGIN I2C1_Init 1 */

  /* USER CODE END I2C1_Init 1 */
  hi2c1.Instance = I2C1;
  hi2c1.Init.Timing = 0x00F12981;
  hi2c1.Init.OwnAddress1 = 0;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2 = 0;
  hi2c1.Init.OwnAddress2Masks = I2C_OA2_NOMASK;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c1) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Analogue filter
  */
  if (HAL_I2CEx_ConfigAnalogFilter(&hi2c1, I2C_ANALOGFILTER_ENABLE) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Digital filter
  */
  if (HAL_I2CEx_ConfigDigitalFilter(&hi2c1, 0) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN I2C1_Init 2 */

  /* USER CODE END I2C1_Init 2 */

}

/**
  * @brief I2C2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_I2C2_Init(void)
{

  /* USER CODE BEGIN I2C2_Init 0 */

  /* USER CODE END I2C2_Init 0 */

  /* USER CODE BEGIN I2C2_Init 1 */

  /* USER CODE END I2C2_Init 1 */
  hi2c2.Instance = I2C2;
  hi2c2.Init.Timing = 0x10D19CE4;
  hi2c2.Init.OwnAddress1 = 0;
  hi2c2.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c2.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c2.Init.OwnAddress2 = 0;
  hi2c2.Init.OwnAddress2Masks = I2C_OA2_NOMASK;
  hi2c2.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c2.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c2) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Analogue filter
  */
  if (HAL_I2CEx_ConfigAnalogFilter(&hi2c2, I2C_ANALOGFILTER_ENABLE) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Digital filter
  */
  if (HAL_I2CEx_ConfigDigitalFilter(&hi2c2, 0) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN I2C2_Init 2 */

  /* USER CODE END I2C2_Init 2 */

}

/**
  * @brief RTC Initialization Function
  * @param None
  * @retval None
  */
static void MX_RTC_Init(void)
{

  /* USER CODE BEGIN RTC_Init 0 */

  /* USER CODE END RTC_Init 0 */

  RTC_TimeTypeDef sTime = {0};
  RTC_DateTypeDef sDate = {0};
  RTC_AlarmTypeDef sAlarm = {0};

  /* USER CODE BEGIN RTC_Init 1 */

  /* USER CODE END RTC_Init 1 */

  /** Initialize RTC Only
  */
  hrtc.Instance = RTC;
  hrtc.Init.HourFormat = RTC_HOURFORMAT_24;
  hrtc.Init.AsynchPrediv = 127;
  hrtc.Init.SynchPrediv = 255;
  hrtc.Init.OutPut = RTC_OUTPUT_DISABLE;
  hrtc.Init.OutPutRemap = RTC_OUTPUT_REMAP_NONE;
  hrtc.Init.OutPutPolarity = RTC_OUTPUT_POLARITY_HIGH;
  hrtc.Init.OutPutType = RTC_OUTPUT_TYPE_OPENDRAIN;
  if (HAL_RTC_Init(&hrtc) != HAL_OK)
  {
    Error_Handler();
  }

  /* USER CODE BEGIN Check_RTC_BKUP */
  if (HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR0) == RTC_DEJA_REGLEE)
  {
    return;   /* l'horloge a continué de tourner pendant le RESET : on garde l'heure */
  }
  /* USER CODE END Check_RTC_BKUP */

  /** Initialize RTC and set the Time and Date
  */
  sTime.Hours = 0x0;
  sTime.Minutes = 0x0;
  sTime.Seconds = 0x0;
  sTime.DayLightSaving = RTC_DAYLIGHTSAVING_NONE;
  sTime.StoreOperation = RTC_STOREOPERATION_RESET;
  if (HAL_RTC_SetTime(&hrtc, &sTime, RTC_FORMAT_BCD) != HAL_OK)
  {
    Error_Handler();
  }
  sDate.WeekDay = RTC_WEEKDAY_MONDAY;
  sDate.Month = RTC_MONTH_JANUARY;
  sDate.Date = 0x1;
  sDate.Year = 0x0;

  if (HAL_RTC_SetDate(&hrtc, &sDate, RTC_FORMAT_BCD) != HAL_OK)
  {
    Error_Handler();
  }

  /** Enable the Alarm A
  */
  sAlarm.AlarmTime.Hours = 0x0;
  sAlarm.AlarmTime.Minutes = 0x0;
  sAlarm.AlarmTime.Seconds = 0x0;
  sAlarm.AlarmTime.SubSeconds = 0x0;
  sAlarm.AlarmTime.DayLightSaving = RTC_DAYLIGHTSAVING_NONE;
  sAlarm.AlarmTime.StoreOperation = RTC_STOREOPERATION_RESET;
  sAlarm.AlarmMask = RTC_ALARMMASK_NONE;
  sAlarm.AlarmSubSecondMask = RTC_ALARMSUBSECONDMASK_ALL;
  sAlarm.AlarmDateWeekDaySel = RTC_ALARMDATEWEEKDAYSEL_DATE;
  sAlarm.AlarmDateWeekDay = 0x1;
  sAlarm.Alarm = RTC_ALARM_A;
  if (HAL_RTC_SetAlarm_IT(&hrtc, &sAlarm, RTC_FORMAT_BCD) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN RTC_Init 2 */

  /* USER CODE END RTC_Init 2 */

}

/**
  * @brief SPI1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SPI1_Init(void)
{

  /* USER CODE BEGIN SPI1_Init 0 */

  /* USER CODE END SPI1_Init 0 */

  /* USER CODE BEGIN SPI1_Init 1 */

  /* USER CODE END SPI1_Init 1 */
  /* SPI1 parameter configuration*/
  hspi1.Instance = SPI1;
  hspi1.Init.Mode = SPI_MODE_MASTER;
  hspi1.Init.Direction = SPI_DIRECTION_2LINES;
  hspi1.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi1.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi1.Init.CLKPhase = SPI_PHASE_1EDGE;
  hspi1.Init.NSS = SPI_NSS_SOFT;
  hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_16;
  hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi1.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi1.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi1.Init.CRCPolynomial = 7;
  hspi1.Init.CRCLength = SPI_CRC_LENGTH_DATASIZE;
  hspi1.Init.NSSPMode = SPI_NSS_PULSE_DISABLE;
  if (HAL_SPI_Init(&hspi1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN SPI1_Init 2 */

  /* USER CODE END SPI1_Init 2 */

}

/**
  * @brief SPI3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SPI3_Init(void)
{

  /* USER CODE BEGIN SPI3_Init 0 */

  /* USER CODE END SPI3_Init 0 */

  /* USER CODE BEGIN SPI3_Init 1 */

  /* USER CODE END SPI3_Init 1 */
  /* SPI3 parameter configuration*/
  hspi3.Instance = SPI3;
  hspi3.Init.Mode = SPI_MODE_MASTER;
  hspi3.Init.Direction = SPI_DIRECTION_2LINES;
  hspi3.Init.DataSize = SPI_DATASIZE_16BIT;
  hspi3.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi3.Init.CLKPhase = SPI_PHASE_1EDGE;
  hspi3.Init.NSS = SPI_NSS_SOFT;
  hspi3.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_8;
  hspi3.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi3.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi3.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi3.Init.CRCPolynomial = 7;
  hspi3.Init.CRCLength = SPI_CRC_LENGTH_DATASIZE;
  hspi3.Init.NSSPMode = SPI_NSS_PULSE_ENABLE;
  if (HAL_SPI_Init(&hspi3) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN SPI3_Init 2 */

  /* USER CODE END SPI3_Init 2 */

}

/**
  * @brief TIM3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM3_Init(void)
{

  /* USER CODE BEGIN TIM3_Init 0 */

  /* USER CODE END TIM3_Init 0 */

  TIM_MasterConfigTypeDef sMasterConfig = {0};
  TIM_OC_InitTypeDef sConfigOC = {0};

  /* USER CODE BEGIN TIM3_Init 1 */

  /* USER CODE END TIM3_Init 1 */
  htim3.Instance = TIM3;
  htim3.Init.Prescaler = 79;
  htim3.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim3.Init.Period = 499;
  htim3.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
  if (HAL_TIM_PWM_Init(&htim3) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim3, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sConfigOC.OCMode = TIM_OCMODE_PWM1;
  sConfigOC.Pulse = 0;
  sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
  sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
  if (HAL_TIM_PWM_ConfigChannel(&htim3, &sConfigOC, TIM_CHANNEL_3) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM3_Init 2 */

  /* USER CODE END TIM3_Init 2 */
  HAL_TIM_MspPostInit(&htim3);

}

/**
  * @brief USART1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART1_UART_Init(void)
{

  /* USER CODE BEGIN USART1_Init 0 */

  /* USER CODE END USART1_Init 0 */

  /* USER CODE BEGIN USART1_Init 1 */

  /* USER CODE END USART1_Init 1 */
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 115200;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  huart1.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
  huart1.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
  if (HAL_UART_Init(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART1_Init 2 */

  /* USER CODE END USART1_Init 2 */

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOE_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOE, M24SR64_Y_RF_DISABLE_Pin|M24SR64_Y_GPO_Pin|ISM43362_RST_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOA, ARD_D10_Pin|SPBTLE_RF_RST_Pin|ARD_D9_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOA, GPIO_PIN_4, GPIO_PIN_SET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOB, GPIO_PIN_1|SPSGRF_915_SPI3_CSN_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOB, ARD_D8_Pin|ISM43362_BOOT0_Pin|ISM43362_WAKEUP_Pin|led2_Pin
                          |SPSGRF_915_SDN_Pin|ARD_D5_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOD, USB_OTG_FS_PWR_EN_Pin|PMOD_RESET_Pin|STSAFE_A100_RESET_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(SPBTLE_RF_SPI3_CSN_GPIO_Port, SPBTLE_RF_SPI3_CSN_Pin, GPIO_PIN_SET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOC, VL53L0X_XSHUT_Pin|LED3_WIFI__LED4_BLE_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(ISM43362_SPI3_CSN_GPIO_Port, ISM43362_SPI3_CSN_Pin, GPIO_PIN_SET);

  /*Configure GPIO pins : M24SR64_Y_RF_DISABLE_Pin M24SR64_Y_GPO_Pin ISM43362_RST_Pin ISM43362_SPI3_CSN_Pin */
  GPIO_InitStruct.Pin = M24SR64_Y_RF_DISABLE_Pin|M24SR64_Y_GPO_Pin|ISM43362_RST_Pin|ISM43362_SPI3_CSN_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOE, &GPIO_InitStruct);

  /*Configure GPIO pins : USB_OTG_FS_OVRCR_EXTI3_Pin SPSGRF_915_GPIO3_EXTI5_Pin SPBTLE_RF_IRQ_EXTI6_Pin ISM43362_DRDY_EXTI1_Pin */
  GPIO_InitStruct.Pin = USB_OTG_FS_OVRCR_EXTI3_Pin|SPSGRF_915_GPIO3_EXTI5_Pin|SPBTLE_RF_IRQ_EXTI6_Pin|ISM43362_DRDY_EXTI1_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOE, &GPIO_InitStruct);

  /*Configure GPIO pin : BUTTON_EXTI13_Pin */
  GPIO_InitStruct.Pin = BUTTON_EXTI13_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_FALLING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(BUTTON_EXTI13_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : ARD_A5_Pin ARD_A4_Pin ARD_A3_Pin ARD_A2_Pin
                           ARD_A1_Pin ARD_A0_Pin */
  GPIO_InitStruct.Pin = ARD_A5_Pin|ARD_A4_Pin|ARD_A3_Pin|ARD_A2_Pin
                          |ARD_A1_Pin|ARD_A0_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_ANALOG_ADC_CONTROL;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pin : ARD_D1_Pin */
  GPIO_InitStruct.Pin = ARD_D1_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF8_UART4;
  HAL_GPIO_Init(ARD_D1_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : ARD_D10_Pin PA4 SPBTLE_RF_RST_Pin ARD_D9_Pin */
  GPIO_InitStruct.Pin = ARD_D10_Pin|GPIO_PIN_4|SPBTLE_RF_RST_Pin|ARD_D9_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pin : ARD_D4_Pin */
  GPIO_InitStruct.Pin = ARD_D4_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  GPIO_InitStruct.Alternate = GPIO_AF1_TIM2;
  HAL_GPIO_Init(ARD_D4_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : PB1 ARD_D8_Pin ISM43362_BOOT0_Pin ISM43362_WAKEUP_Pin
                           led2_Pin SPSGRF_915_SDN_Pin ARD_D5_Pin SPSGRF_915_SPI3_CSN_Pin */
  GPIO_InitStruct.Pin = GPIO_PIN_1|ARD_D8_Pin|ISM43362_BOOT0_Pin|ISM43362_WAKEUP_Pin
                          |led2_Pin|SPSGRF_915_SDN_Pin|ARD_D5_Pin|SPSGRF_915_SPI3_CSN_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /*Configure GPIO pins : DFSDM1_DATIN2_Pin DFSDM1_CKOUT_Pin */
  GPIO_InitStruct.Pin = DFSDM1_DATIN2_Pin|DFSDM1_CKOUT_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  GPIO_InitStruct.Alternate = GPIO_AF6_DFSDM1;
  HAL_GPIO_Init(GPIOE, &GPIO_InitStruct);

  /*Configure GPIO pins : QUADSPI_CLK_Pin QUADSPI_NCS_Pin OQUADSPI_BK1_IO0_Pin QUADSPI_BK1_IO1_Pin
                           QUAD_SPI_BK1_IO2_Pin QUAD_SPI_BK1_IO3_Pin */
  GPIO_InitStruct.Pin = QUADSPI_CLK_Pin|QUADSPI_NCS_Pin|OQUADSPI_BK1_IO0_Pin|QUADSPI_BK1_IO1_Pin
                          |QUAD_SPI_BK1_IO2_Pin|QUAD_SPI_BK1_IO3_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF10_QUADSPI;
  HAL_GPIO_Init(GPIOE, &GPIO_InitStruct);

  /*Configure GPIO pins : INTERNAL_UART3_TX_Pin INTERNAL_UART3_RX_Pin */
  GPIO_InitStruct.Pin = INTERNAL_UART3_TX_Pin|INTERNAL_UART3_RX_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF7_USART3;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /*Configure GPIO pins : LPS22HB_INT_DRDY_EXTI0_Pin LSM6DSL_INT1_EXTI11_Pin ARD_D2_Pin HTS221_DRDY_EXTI15_Pin
                           PMOD_IRQ_EXTI12_Pin */
  GPIO_InitStruct.Pin = LPS22HB_INT_DRDY_EXTI0_Pin|LSM6DSL_INT1_EXTI11_Pin|ARD_D2_Pin|HTS221_DRDY_EXTI15_Pin
                          |PMOD_IRQ_EXTI12_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /*Configure GPIO pins : USB_OTG_FS_PWR_EN_Pin SPBTLE_RF_SPI3_CSN_Pin PMOD_RESET_Pin STSAFE_A100_RESET_Pin */
  GPIO_InitStruct.Pin = USB_OTG_FS_PWR_EN_Pin|SPBTLE_RF_SPI3_CSN_Pin|PMOD_RESET_Pin|STSAFE_A100_RESET_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /*Configure GPIO pins : VL53L0X_XSHUT_Pin LED3_WIFI__LED4_BLE_Pin */
  GPIO_InitStruct.Pin = VL53L0X_XSHUT_Pin|LED3_WIFI__LED4_BLE_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pins : VL53L0X_GPIO1_EXTI7_Pin LSM3MDL_DRDY_EXTI8_Pin */
  GPIO_InitStruct.Pin = VL53L0X_GPIO1_EXTI7_Pin|LSM3MDL_DRDY_EXTI8_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pin : USB_OTG_FS_VBUS_Pin */
  GPIO_InitStruct.Pin = USB_OTG_FS_VBUS_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(USB_OTG_FS_VBUS_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : USB_OTG_FS_ID_Pin USB_OTG_FS_DM_Pin USB_OTG_FS_DP_Pin */
  GPIO_InitStruct.Pin = USB_OTG_FS_ID_Pin|USB_OTG_FS_DM_Pin|USB_OTG_FS_DP_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF10_OTG_FS;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pin : PMOD_SPI2_SCK_Pin */
  GPIO_InitStruct.Pin = PMOD_SPI2_SCK_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF5_SPI2;
  HAL_GPIO_Init(PMOD_SPI2_SCK_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : PMOD_UART2_CTS_Pin PMOD_UART2_RTS_Pin PMOD_UART2_TX_Pin PMOD_UART2_RX_Pin */
  GPIO_InitStruct.Pin = PMOD_UART2_CTS_Pin|PMOD_UART2_RTS_Pin|PMOD_UART2_TX_Pin|PMOD_UART2_RX_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF7_USART2;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /* EXTI interrupt init*/
  HAL_NVIC_SetPriority(EXTI9_5_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(EXTI9_5_IRQn);

  HAL_NVIC_SetPriority(EXTI15_10_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
