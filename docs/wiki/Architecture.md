# Architecture

```
          ┌─────────────────────────── Arduino VENTUNO Q ───────────────────────────┐
          │  Linux (Qualcomm)                         MCU STM32H5                   │
 Caméra ─►│  OpenWeedLocator ─► boom_can.py ─Bridge─► ventuno_mcu.ino ─ CAN-FD PHY ─┼─┐
          │  (détection)        set_outputs()  (RPC)  10 ms, séquence, CRC          │ │
          └──────────────────────────────────────────────────────────────────────────┘ │
                       CAN 500 kbit/s (bornier à vis, terminaison intégrée)            │
              ┌───────────────────────────┬────────────────────────────────────────────┘
              ▼                           ▼                           ▼
        ECU 0 (SW2=0)               ECU 1 (SW2=1)               ECU 2 (SW2=2)
        STM32G0B1 + 3×74AHCT595     idem                        idem
        24 sorties → buses 1-24     buses 25-48                 buses 49-72
```

## Rôle de chaque élément

### OpenWeedLocator (Linux du VENTUNO Q)
Analyse chaque image et donne la position des mauvaises herbes. La passerelle
(`examples/owl_bridge.py`) traduit ces positions en un masque de 24 bits par ECU.

### Contrôleur de rampe, partie Linux (`controller/boom_can.py`)
- Transmet les masques au MCU par le **Bridge Arduino** (RPC entre Linux et le MCU).
- Relit les statuts et diagnostics des ECU, signale ceux qui ne répondent plus.
- Commande l'arrêt d'urgence et le réarmement.

Sur le VENTUNO Q, les ports CAN-FD sont pilotés par le MCU : Linux n'a pas d'interface `can0`.

### Contrôleur de rampe, partie MCU (`controller/ventuno_mcu/ventuno_mcu.ino`)
- Envoie une trame de commande par ECU toutes les **10 ms**, avec compteur de séquence et CRC-8.
  Le temps réel est assuré par le MCU, pas par Linux.
- Met toutes les sorties à 0 si Linux n'a rien envoyé depuis **200 ms** (vision figée,
  programme Python bloqué, Linux redémarré).
- Si la boucle du MCU se bloque, le compteur se fige et les ECU coupent en 50 ms.
- Répète la trame STOP toutes les 100 ms pendant un arrêt d'urgence.

### ECU24_CAN_MULTI (`firmware/ecu_can.c`)
- Carte **multitension 12-24 V**.
- Vérifie chaque trame (longueur, CRC-8, séquence).
- Applique les sorties seulement en mode **RUN**.
- Coupe tout si les commandes cessent, sur arrêt d'urgence, ou sur défaut matériel.
- Publie son état (tension, courant, température, défauts, mode) et ses compteurs.
- Rafraîchit le chien de garde matériel STWD100 seulement si la boucle principale tourne.

## Défense en profondeur

| Panne | Qui la détecte | Effet |
|---|---|---|
| Vision ou Python bloqué, Linux planté | MCU du VENTUNO Q (200 ms) | sorties à 0 envoyées |
| MCU du VENTUNO Q bloqué | ECU (séquence figée, 50 ms) | mode SAFE |
| Câble CAN coupé / VENTUNO Q éteint | ECU (50 ms) | mode SAFE |
| Firmware ECU bloqué | STWD100 | /OE coupé ou redémarrage |
| Trame corrompue | ECU (CRC) | trame ignorée, comptée |
| Surintensité, surchauffe | ECU | mode FAULT verrouillé |
| Alimentation trop basse | ECU | drapeau `power_low` (9 V en 12 V, 18 V en 24 V) |
