# Architecture

```
            ┌──────────────────────────── Raspberry Pi ─────────────────────────────┐
 Caméra ──► │ OpenWeedLocator (détection) ──set_outputs()──► boom_can.py (Boom)     │
            │                                                 │  BCM noyau : 10 ms │
            └─────────────────────────────────────────────────┼────────────────────┘
                                                              │ CAN 500 kbit/s
              ┌───────────────────────────┬───────────────────┴───────┐
              ▼                           ▼                           ▼
        ECU 0 (SW2=0)               ECU 1 (SW2=1)               ECU 2 (SW2=2)
        STM32G0B1 + 3×74AHCT595     idem                        idem
        24 sorties → buses 1-24     buses 25-48                 buses 49-72
```

## Rôle de chaque élément

### OpenWeedLocator
Analyse chaque image et donne la position des mauvaises herbes. La passerelle
(`examples/owl_bridge.py`) traduit ces positions en un masque de 24 bits par ECU.

### Contrôleur de rampe (`controller/boom_can.py`)
- Envoie une trame de commande par ECU toutes les **10 ms**. L'envoi cyclique est confié au
  noyau Linux (Broadcast Manager de SocketCAN) : la cadence reste régulière même si Python
  est occupé.
- Un fil Python fait avancer le **compteur de séquence** à chaque période. Si ce fil se bloque,
  le compteur se fige et les ECU coupent en 50 ms : un Pi planté ne peut pas laisser les buses
  ouvertes.
- Met toutes les sorties à 0 si la vision n'a rien envoyé depuis **200 ms**.
- Reçoit les statuts et diagnostics des ECU et signale ceux qui ne répondent plus.
- Gère l'arrêt d'urgence et le réarmement.

### ECU24_CAN_MULTI (`firmware/ecu_can.c`)
- Vérifie chaque trame (longueur, CRC-8, séquence).
- Applique les sorties seulement en mode **RUN**.
- Coupe tout si les commandes cessent, sur arrêt d'urgence, ou sur défaut matériel.
- Publie son état (tension, courant, température, défauts, mode) et ses compteurs.
- Rafraîchit le chien de garde matériel STWD100 seulement si la boucle principale tourne.

## Défense en profondeur

| Panne | Qui la détecte | Effet |
|---|---|---|
| Vision bloquée | Pi (200 ms) | sorties à 0 envoyées |
| Programme Python bloqué | ECU (séquence figée, 50 ms) | mode SAFE |
| Câble CAN coupé / Pi éteint | ECU (50 ms) | mode SAFE |
| Firmware ECU bloqué | STWD100 | /OE coupé ou redémarrage |
| Trame corrompue | ECU (CRC) | trame ignorée, comptée |
| Surintensité, surchauffe | ECU | mode FAULT verrouillé |
