# Câblage

> Les numéros de broches et de connecteurs dépendent de la révision de la carte
> ECU24_CAN_MULTI : vérifiez-les toujours sur le schéma.

## Bus CAN

```
 VENTUNO Q (bornier à vis CAN) ─────┬──────────────┬──────────────┬
 [terminaison intégrée]            ECU 0         ECU 1          ECU 2 [120 Ω]
```

- Côté VENTUNO Q, utilisez le **port CAN-FD avec transceiver du bornier à vis** (les autres ports
  CAN du connecteur JOMEGA et des connecteurs UNO n'ont pas de transceiver).
- Ce port a une **terminaison intégrée** (2 × 60,4 Ω + 100 nF, dite « split ») : placez le VENTUNO Q
  **à une extrémité du bus** et n'y ajoutez pas de résistance.
- **Topologie en ligne** (pas d'étoile) : le câble passe d'une carte à l'autre.
- À l'autre extrémité (dernier ECU), **une résistance de 120 Ω**. Bus hors tension, la résistance
  mesurée entre CAN_H et CAN_L doit être d'environ **60 Ω**.
- Vérifiez l'ordre CAN_H / CAN_L / GND du bornier sur le brochage officiel du VENTUNO Q (ABX00181).
- Paire torsadée pour CAN_H / CAN_L, de préférence blindée sur une rampe agricole.
- Reliez aussi la **masse (GND)** entre le VENTUNO Q et les ECU.
- Dérivations les plus courtes possible (quelques dizaines de cm au plus à 500 kbit/s).

## Adresse des cartes (SW2)

L'adresse est lue sur SW2 (ADDR0 à ADDR3) **au démarrage** seulement : changez-la carte éteinte.

| ECU | ADDR3 | ADDR2 | ADDR1 | ADDR0 | Commande | Statut | Buses (voies 1-20) |
|---|---|---|---|---|---|---|---|
| 0 | off | off | off | off | 0x100 | 0x200 | 1-20 |
| 1 | off | off | off | on | 0x101 | 0x201 | 21-40 |
| 2 | off | off | on | off | 0x102 | 0x202 | 41-60 |

Les voies 21 à 24 de chaque ECU sont **en réserve** : laissez-les libres (ou précâblées) pour
pouvoir y basculer une buse si une voie tombe en panne.

Deux cartes avec la même adresse provoquent des erreurs de bus : chaque adresse doit être unique.

## Alimentation

- La carte ECU est **multitension, de 12 à 24 V**. Le seuil de `power_low` s'adapte :
  **9 V** en réseau 12 V, **18 V** en réseau 24 V (détection automatique au démarrage, ou valeur
  forcée par `V_NOMINAL_V`, voir [Firmware ECU](Firmware-ECU.md)).
- Le VENTUNO Q accepte lui aussi 12-24 V (jack 5,5 × 2,1 mm) ou 7-24 V (bornier) : il peut être
  alimenté par le même réseau que les ECU.
- Courant maximal surveillé : **15 A** par carte (`I_MAX_A` dans le firmware, à ajuster selon
  le nombre et le type de buses).
- Prévoyez un **arrêt d'urgence matériel** qui coupe le 24 V indépendamment du logiciel.

## Chien de garde STWD100

Deux câblages sont possibles ; réglez `WD_DRIVES_NRST` dans `firmware/ecu_can.c` :

| Câblage | `WD_DRIVES_NRST` | Comportement |
|---|---|---|
| Sortie du STWD100 sur /OE des 74AHCT595 | `0` | rafraîchi seulement si les commandes sont fraîches : coupure matérielle en plus de la coupure logicielle |
| Sortie du STWD100 sur NRST | `1` | rafraîchi dès que la boucle tourne, pour éviter des redémarrages en boucle quand le bus est coupé |
