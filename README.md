<p align="center">
  <img src="docs/images/logo-owl-ventuno.jpeg" alt="Logo OWL Open Weed Locator sur VENTUNO Q" width="200">
</p>

# ECU-OpenWeedLocator

Commande CAN de 3 cartes **ECU 20 voies** (ECU24_CAN_MULTI, STM32G0B1) : **20 voies** de buses
par ECU, plus **4 voies de réserve** en cas d'avarie, soit 60 buses
à partir d'un **OpenWeedLocator** (OWL) sur **Arduino VENTUNO Q**.

La vision (sous Linux) repère les mauvaises herbes, le MCU du VENTUNO Q envoie l'état des
buses toutes les 10 ms sur le bus CAN, et chaque ECU pilote ses 20 voies en toute sécurité :
coupure automatique si les commandes s'arrêtent, arrêt d'urgence verrouillé,
surveillance du courant, de la température et de l'alimentation (cartes multitension 12-24 V).

![Plaquette « Système de pulvérisation sélective » : rampe avant de 3 m, 60 buses, 2 caméras, 3 ECU et Arduino VENTUNO Q](docs/images/plaquette-a3-paysage.png)

```
 Caméra ──► VENTUNO Q : Linux (OWL + boom_can.py) ─Bridge─► MCU STM32H5 (ventuno_mcu.ino)
                                                                  │ CAN 500 kbit/s
                                         ┌────────────────────────┼────────────────────┐
                                         ▼                        ▼                    ▼
                                  ECU 0 ─► 20 buses        ECU 1 ─► 20 buses    ECU 2 ─► 20 buses
```

## Contenu du dépôt

| Dossier | Contenu |
|---|---|
| [`firmware/ecu_can.c`](firmware/ecu_can.c) | Protocole CAN v2 côté ECU (STM32G0B1) : réception, sécurité, statut, diagnostic |
| [`controller/ventuno_mcu/ventuno_mcu.ino`](controller/ventuno_mcu/ventuno_mcu.ino) | Maître CAN temps réel sur le MCU STM32H5 du VENTUNO Q |
| [`controller/boom_can.py`](controller/boom_can.py) | Interface Python côté Linux du VENTUNO Q (Bridge Arduino) |
| [`examples/owl_bridge.py`](examples/owl_bridge.py) | Exemple : convertir les détections OWL en voies de buses |
| [`docs/wiki/`](docs/wiki/) | Documentation complète (copie du wiki GitHub) |

## Voies et réserve

Chaque ECU est un **ECU 20 voies** : les voies **1 à 20** commandent les buses. La carte a
physiquement 24 sorties ; les **voies 21 à 24 sont gardées en réserve** pour remplacer une voie
en avarie (sortie ou câble défectueux). Le protocole CAN transporte toujours les 24 bits, donc
basculer une buse sur une voie de réserve ne demande qu'un changement de câblage et de
correspondance dans `examples/owl_bridge.py` (`SPARE_MAP`).

## Notice d'utilisation

### 1. Matériel nécessaire

- Un **Arduino VENTUNO Q** (ABX00181) avec OpenWeedLocator et Arduino App Lab. Son port
  CAN-FD du bornier à vis (transceiver et terminaison intégrés) sert de maître du bus.
- 3 cartes ECU24_CAN_MULTI, adresse réglée sur SW2 : **0**, **1** et **2**.
- Câble CAN torsadé (CAN_H / CAN_L / GND). Le VENTUNO Q se place à une extrémité (terminaison
  intégrée), **une résistance de 120 Ω** à l'autre extrémité, sur le dernier ECU.
- Alimentation **12 V ou 24 V** : les ECU sont multitension et adaptent leur seuil d'alarme
  (9 V en 12 V, 18 V en 24 V).

Détails : [Câblage](docs/wiki/Cablage.md).

### 2. Flasher les ECU

`firmware/ecu_can.c` contient la logique du protocole. Il s'intègre dans un projet
STM32CubeIDE pour STM32G0B1 qui fournit la couche matérielle (`hw_outputs_apply`,
`hw_wd_kick`, FDCAN, mesures). Réglez l'adresse de chaque carte sur SW2 avant de la mettre
sous tension. Avant le premier essai, vérifiez sur le schéma le câblage du chien de garde
STWD100 et réglez `WD_DRIVES_NRST` en conséquence.

Détails : [Firmware ECU](docs/wiki/Firmware-ECU.md).

Par défaut (`V_NOMINAL_V = 0`), chaque ECU détecte au démarrage s'il est en 12 V ou en 24 V.

### 3. Préparer le VENTUNO Q

Sur le VENTUNO Q, le CAN est piloté par le MCU STM32H5, pas par Linux. Dans **Arduino App Lab**,
créez une application avec :
- `controller/ventuno_mcu/ventuno_mcu.ino` comme sketch (MCU) ;
- `controller/boom_can.py` côté Python (Linux).

Le sketch utilise l'API de la bibliothèque Arduino_CAN : vérifiez qu'elle est disponible pour le
VENTUNO Q dans votre cœur Arduino Zephyr (sinon, voir [Contrôleur VENTUNO Q](docs/wiki/Controleur-Python.md)).

### 4. Premier essai

Lancez l'application dans App Lab. Le script Python allume la voie 1 des ECU 0 et 1 et affiche, toutes les 100 ms, le mode, la tension,
le courant, la température et les défauts de chaque ECU. Un ECU qui n'envoie plus de statut
depuis 300 ms est signalé comme absent. À l'arrêt de l'application, un arrêt d'urgence est envoyé.

### 5. Utilisation avec OpenWeedLocator

```python
from boom_can import Boom
boom = Boom()
boom.set_outputs([masque_ecu0, masque_ecu1, masque_ecu2])   # un masque par ECU, bit 0 = voie 1 … bit 19 = voie 20
```

Appelez `set_outputs` à chaque image traitée par OWL. Si Linux ne met plus à jour pendant
200 ms, le MCU met toutes les sorties à 0. Un exemple de conversion boîtes → voies est fourni dans
[`examples/owl_bridge.py`](examples/owl_bridge.py).

Détails : [Intégration OpenWeedLocator](docs/wiki/Integration-OpenWeedLocator.md).

### 6. Arrêt d'urgence et réarmement

```python
boom.estop()        # coupe tout, répété toutes les 100 ms
boom.set_outputs([0, 0, 0])
boom.release()      # réarme les 3 ECU (refusé si une voie est encore demandée)
```

Après un réarmement, un ECU attend 3 commandes valides avant de rallumer ses sorties.

## Sécurité, en bref

| Situation | Réaction |
|---|---|
| Plus de commande valide depuis 50 ms | L'ECU coupe ses sorties (mode SAFE) |
| Vision ou Linux figé depuis 200 ms | Le MCU du VENTUNO Q envoie des sorties à 0 |
| MCU du VENTUNO Q bloqué | Séquence figée : les ECU coupent en 50 ms |
| Alimentation basse | Drapeau `power_low` : sous 9 V (réseau 12 V) ou 18 V (réseau 24 V) |
| Trame STOP (ID 0x001) | Coupure immédiate, verrouillée jusqu'au RELEASE |
| Surintensité (> 15 A) ou surchauffe (> 85 °C) | Mode FAULT verrouillé |
| Trame corrompue (CRC-8 faux) | Ignorée et comptée |

Le protocole est décrit trame par trame dans [Protocole CAN](docs/wiki/Protocole-CAN.md).

## Documentation

- [Accueil du wiki](docs/wiki/Home.md)
- [Architecture](docs/wiki/Architecture.md)
- [Protocole CAN v2](docs/wiki/Protocole-CAN.md)
- [Câblage](docs/wiki/Cablage.md)
- [Firmware ECU](docs/wiki/Firmware-ECU.md)
- [Contrôleur VENTUNO Q](docs/wiki/Controleur-Python.md)
- [Intégration OpenWeedLocator](docs/wiki/Integration-OpenWeedLocator.md)
- [Dépannage](docs/wiki/Depannage.md)

## Avertissement

Ce système commande des actionneurs agricoles. Testez-le à vide (sans produit) avant tout
usage au champ, et gardez un arrêt d'urgence matériel qui coupe l'alimentation des buses
indépendamment du logiciel.
