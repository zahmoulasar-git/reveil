/*
 * badges.h - Liste des badges autorisés, gardée dans la mémoire flash
 * (elle reste même après une coupure de courant ou un nouveau programme... tant
 *  qu'on n'efface pas toute la puce).
 */
#ifndef BADGES_H
#define BADGES_H

#include "main.h"
#include <stdint.h>

#define BADGES_MAX  10

void    Badges_Charger(void);                    /* à appeler au démarrage            */
int     Badges_EstAutorise(const uint8_t uid[4]); /* 1 = badge enregistré              */
/* Badge inconnu -> ajouté (retour 1) ; badge connu -> supprimé (retour -1) ;
 * mémoire pleine -> 0 ; erreur d'écriture flash -> -2                                */
int     Badges_Basculer(const uint8_t uid[4]);
uint8_t Badges_Nombre(void);

#endif
