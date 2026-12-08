# Protocole CAN v2

## Couche physique

- **500 kbit/s**, point d'échantillonnage **87,5 %**.
- Identifiants **standard 11 bits**, **DLC = 8** obligatoire (toute autre longueur est rejetée).
- Octets multi-octets en **petit-boutiste** (octet de poids faible en premier).

## Identifiants

| ID | Sens | Nom | Période |
|---|---|---|---|
| `0x001` | VENTUNO Q → tous | SAFETY (STOP / RELEASE) | sur événement, STOP répété toutes les 100 ms |
| `0x100 + n` | VENTUNO Q → ECU n | CMD (sorties) | 10 ms |
| `0x200 + n` | ECU n → VENTUNO Q | STATUS | 100 ms, ou plus tôt si les défauts changent (au plus 1 / 10 ms) |
| `0x210 + n` | ECU n → VENTUNO Q | DIAG | 100 ms |

`n` est l'adresse lue sur SW2 au démarrage. Le masque du RELEASE fait 8 bits :
utilisez des adresses de **0 à 7**.

## CRC-8 (trames VENTUNO Q → ECU)

Les trames SAFETY et CMD portent un CRC dans l'octet 7 :

- CRC-8 SAE J1850 : polynôme `0x1D`, valeur initiale `0xFF`, XOR final `0xFF`.
- Calculé sur l'**identifiant** (2 octets, petit-boutiste) puis les **octets 0 à 6**.

Inclure l'identifiant empêche qu'une trame destinée à un ECU soit acceptée par un autre.
Les trames STATUS et DIAG n'ont pas de CRC (l'octet 7 sert aux données).

## Trame CMD `0x100 + n`

| Octet | Contenu |
|---|---|
| 0-2 | Sorties demandées, 24 bits : bits 0-19 = voies 1 à 20, bits 20-23 = voies de réserve 21 à 24 |
| 3-5 | Réservé, 0 |
| 6 | Compteur de séquence (0-255, +1 à chaque période) |
| 7 | CRC-8 |

Règles côté ECU :
- **Même séquence que la précédente** : trame ignorée et le délai de 50 ms n'est **pas** relancé.
  Des données figées ne maintiennent donc pas les sorties.
- **Saut de plus de 4** : trames perdues, drapeau `seq_error` levé (la trame est quand même appliquée).
- En mode SAFE, il faut **3 commandes fraîches** pour passer en RUN.

## Trame SAFETY `0x001`

| Octet | Contenu |
|---|---|
| 0 | `0x01` = STOP, `0x5A` = RELEASE |
| 1 | RELEASE : masque des ECU à réarmer (bit n = ECU n). Ignoré pour STOP. |
| 2-6 | 0 |
| 7 | CRC-8 |

- **STOP** : tous les ECU coupent immédiatement leurs sorties et verrouillent le mode ESTOP.
- **RELEASE** : efface l'ESTOP des ECU visés, et le défaut verrouillé s'il a disparu.
  L'ECU repasse en SAFE puis en RUN après 3 commandes fraîches.

## Trame STATUS `0x200 + n`

| Octet | Contenu | Unité |
|---|---|---|
| 0-1 | Tension du bus 24 V | 10 mV |
| 2-3 | Courant | 10 mA |
| 4 | Température + 40 | °C (0 = −40 °C) |
| 5 | Drapeaux (voir ci-dessous) | |
| 6 | Dernière séquence reçue (écho) | |
| 7 | Mode : 0 SAFE, 1 RUN, 2 ESTOP, 3 FAULT | |

### Drapeaux (octet 5)

| Bit | Nom | Signification |
|---|---|---|
| 0 | `cmd_timeout` | aucune commande fraîche depuis 50 ms |
| 1 | `estop` | arrêt d'urgence verrouillé |
| 2 | `wd_oe` | sortie /OE coupée (chien de garde) |
| 3 | `overcurrent` | courant > 15 A |
| 4 | `overtemp` | température > 85 °C |
| 5 | `power_low` | 5 V absent ou alimentation < 75 % du nominal (9 V en 12 V, 18 V en 24 V) |
| 6 | `seq_error` | trame perdue ou CRC faux depuis le dernier statut |
| 7 | `boot` | moins d'une seconde depuis le démarrage |

## Trame DIAG `0x210 + n`

| Octet | Contenu |
|---|---|
| 0-2 | Sorties réellement appliquées (24 bits) |
| 3-4 | Commandes valides reçues (16 bits, reboucle) |
| 5 | Trames rejetées (CRC/longueur) (8 bits, reboucle) |
| 6 | TEC : compteur d'erreurs d'émission FDCAN |
| 7 | REC : compteur d'erreurs de réception FDCAN |

## Modes de l'ECU

```
           3 commandes fraîches
   SAFE ───────────────────────────► RUN
    ▲  ▲                              │
    │  └──── timeout 50 ms ───────────┘
    │
    │ RELEASE (défaut disparu)
    │
  FAULT ◄── surintensité / surchauffe (depuis n'importe quel mode)
  ESTOP ◄── STOP (depuis n'importe quel mode, prioritaire sur FAULT)
```

Priorité : **ESTOP > FAULT > SAFE/RUN**. Les sorties ne sont actives qu'en RUN.
