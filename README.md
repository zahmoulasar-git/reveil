# Réveil RFID — Le défi du matin

Un réveil qu'on ne peut **pas éteindre sans être vraiment réveillé**.
Pour couper l'alarme, il faut gagner un défi de 3 mini-jeux sur son téléphone, puis passer un badge RFID enregistré. Cinq minutes plus tard, le réveil vérifie qu'on ne s'est pas rendormi.

Projet de systèmes embarqués (2026), réalisé en binôme sur une carte **STM32 B-L475E-IOT01A**.

**Jeu en ligne :** <https://zahmoulasar-git.github.io/reveil/>

---

## Fonctionnement

1. **Sonnerie** : à l'heure de l'alarme, le buzzer sonne de plus en plus vite et l'écran clignote.
2. **Téléphone** : on pose un téléphone Android sur le réveil. La puce NFC de la carte lui donne l'adresse du jeu, avec un **code unique** pour cette alarme.
3. **Marathon** : 3 jeux tirés au hasard, de plus en plus difficiles (environ 2 minutes).
4. **Victoire** : on repose le téléphone. La page écrit `GAGNE-<code>` dans la puce NFC.
5. **Badge** : la carte lit la victoire. **Seulement alors**, un badge enregistré coupe l'alarme. Avant, il est refusé.
6. **Contrôle** : 5 minutes après l'arrêt, l'écran affiche « Réveillé ? ». Sans badge dans les 60 secondes, l'alarme repart avec un nouveau code.

L'heure, l'heure d'alarme et les jours actifs se règlent aussi depuis le téléphone, par NFC (page **Réglages** du jeu).

## Matériel

| Élément | Rôle | Liaison |
|---|---|---|
| STM32L475VG (carte B-L475E-IOT01A) | Microcontrôleur Cortex-M4, 80 MHz | — |
| Lecteur RFID RC522 | Lecture des badges 13,56 MHz | SPI1 |
| Puce NFC M24SR (intégrée à la carte) | Échange avec le téléphone | I2C2 |
| Écran OLED 0,96″ SSD1306 | Heure, alarme, messages | I2C1 |
| Buzzer passif + transistor 2N2222 | Sonnerie | PWM TIM3 |
| Horloge RTC + quartz 32,768 kHz | Heure et alarme | interne |
| Bouton bleu B1 | Gestion des badges, arrêt de secours | PC13 |

### Câblage

| Composant | Broche | STM32 |
|---|---|---|
| RC522 | SDA (CS) | PA4 |
| RC522 | SCK / MISO / MOSI | PA5 / PA6 / PA7 |
| RC522 | RST | PB1 |
| RC522 | 3.3V / GND | 3V3 / GND |
| OLED | SCL / SDA | PB8 / PB9 |
| OLED | VCC / GND | 3V3 / GND |
| Buzzer | commande | PB0 → 1 kΩ → base du 2N2222 |
| Buzzer | alimentation | **3V3** (le 5 V crée des parasites sur le RC522) |

## Logiciel

Le firmware est écrit en **C** avec la bibliothèque **STM32 HAL** (STM32CubeMX + STM32CubeIDE).
Il est organisé en **machine à trois états** : `VEILLE` → `SONNERIE` → `VEILLE` → `CONTROLE`.

| Fichier | Contenu |
|---|---|
| `Core/Src/main.c` | Machine à états, alarme RTC, écrans, liaison NFC avec le téléphone |
| `Core/Src/rc522.c` | Pilote du lecteur RFID (WUPA, anticollision, contrôle du BCC) |
| `Core/Src/m24sr.c` | Pilote de la puce NFC (commandes APDU sur I2C, lecture/écriture NDEF) |
| `Core/Src/ssd1306.c` | Pilote de l'écran OLED, police 5×7 |
| `Core/Src/badges.c` | Liste des badges autorisés, en mémoire flash (dernière page) |

### Messages NFC entre le téléphone et le réveil

| Sens | Message (NDEF) | Effet |
|---|---|---|
| Réveil → téléphone | URI `…/reveil/?code=180354` | Ouvre le jeu avec le code de l'alarme |
| Téléphone → réveil | Texte `GAGNE-180354` | Débloque le badge |
| Téléphone → réveil | Texte `R;année;mois;jour;jour_sem;h;min;s;alarme_h;alarme_m;jours;on` | Règle l'heure, l'alarme et les jours |

La page web utilise **Web NFC** (Chrome sur Android) et est servie en HTTPS par GitHub Pages.

## Organisation du dépôt

```
index.html               Le jeu « Défi du matin » (page web, GitHub Pages)
firmware/RFID_Projet/    Projet STM32CubeIDE complet (sauf le dossier Drivers)
```

## Compiler le firmware

1. Ouvrir `firmware/RFID_Projet/RFID_Projet.ioc` dans **STM32CubeMX** et cliquer sur **GENERATE CODE** : cela recrée le dossier `Drivers/` (HAL et CMSIS de ST), qui n'est pas versionné.
2. Dans **STM32CubeIDE** : *File → Import → Existing Projects into Workspace*, puis choisir `firmware/RFID_Projet`.
3. Compiler et lancer sur la carte (*Run As → STM32 C/C++ Application*).
4. Console série : ST-LINK Virtual COM, 115 200 bauds.

Premier badge : maintenir le bouton bleu 3 secondes, puis passer le badge.

## Difficultés rencontrées

- **Module Wi-Fi intégré (ISM43362) défectueux** : il ne répond pas, même avec l'exemple officiel de ST. Toute la communication passe donc par la puce NFC M24SR.
- **Parasites sur le lecteur RC522** pendant la sonnerie : réglés en alimentant le buzzer en 3,3 V.
- **Heure perdue au RESET** : une marque dans les registres de sauvegarde de la RTC permet de garder l'heure et l'alarme.

## Pistes d'amélioration

- Boîtier en forme de pupitre (découpe laser), zone téléphone et zone badge séparées
- Basse consommation (FreeRTOS, mode STOP) et pile pour garder l'heure sans USB
- Code de jeu tiré par le générateur aléatoire matériel (RNG) et victoire signée (HMAC)
- Authentification MIFARE des badges
- Historique des temps de réveil
