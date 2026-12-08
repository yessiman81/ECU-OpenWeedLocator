# Câblage

> Les numéros de broches et de connecteurs dépendent de la révision de la carte
> ECU24_CAN_MULTI : vérifiez-les toujours sur le schéma.

## Bus CAN

```
 Pi (HAT CAN) ──────┬──────────────┬──────────────┬
 [120 Ω]           ECU 0         ECU 1          ECU 2 [120 Ω]
```

- **Topologie en ligne** (pas d'étoile) : le câble passe d'une carte à l'autre.
- **Une résistance de 120 Ω à chaque extrémité**, et seulement là. Bus hors tension, la résistance
  mesurée entre CAN_H et CAN_L doit être d'environ **60 Ω**.
- Paire torsadée pour CAN_H / CAN_L, de préférence blindée sur une rampe agricole.
- Reliez aussi la **masse (GND)** entre le Pi et les ECU.
- Dérivations les plus courtes possible (quelques dizaines de cm au plus à 500 kbit/s).

## Adresse des cartes (SW2)

L'adresse est lue sur SW2 (ADDR0 à ADDR3) **au démarrage** seulement : changez-la carte éteinte.

| ECU | ADDR3 | ADDR2 | ADDR1 | ADDR0 | Commande | Statut | Buses |
|---|---|---|---|---|---|---|---|
| 0 | off | off | off | off | 0x100 | 0x200 | 1-24 |
| 1 | off | off | off | on | 0x101 | 0x201 | 25-48 |
| 2 | off | off | on | off | 0x102 | 0x202 | 49-72 |

Deux cartes avec la même adresse provoquent des erreurs de bus : chaque adresse doit être unique.

## Alimentation

- Circuit **24 V** pour les buses ; l'ECU signale `power_low` sous **18 V**.
- Courant maximal surveillé : **15 A** par carte (`I_MAX_A` dans le firmware, à ajuster selon
  le nombre et le type de buses).
- Prévoyez un **arrêt d'urgence matériel** qui coupe le 24 V indépendamment du logiciel.

## Chien de garde STWD100

Deux câblages sont possibles ; réglez `WD_DRIVES_NRST` dans `firmware/ecu_can.c` :

| Câblage | `WD_DRIVES_NRST` | Comportement |
|---|---|---|
| Sortie du STWD100 sur /OE des 74AHCT595 | `0` | rafraîchi seulement si les commandes sont fraîches : coupure matérielle en plus de la coupure logicielle |
| Sortie du STWD100 sur NRST | `1` | rafraîchi dès que la boucle tourne, pour éviter des redémarrages en boucle quand le bus est coupé |
