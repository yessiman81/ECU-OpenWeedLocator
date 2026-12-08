# ECU-OpenWeedLocator

Commande CAN de 3 cartes **ECU24_CAN_MULTI** (STM32G0B1, 24 sorties chacune, soit 72 buses)
à partir d'un **OpenWeedLocator** (OWL) sur Raspberry Pi.

La vision repère les mauvaises herbes, le contrôleur Python envoie l'état des buses
toutes les 10 ms sur le bus CAN, et chaque ECU pilote ses 24 sorties en toute sécurité :
coupure automatique si les commandes s'arrêtent, arrêt d'urgence verrouillé,
surveillance du courant, de la température et de l'alimentation.

```
 Caméra ──► Raspberry Pi (OWL + boom_can.py) ──CAN 500 kbit/s──► ECU 0 ─► 24 buses
                                                         ├──────► ECU 1 ─► 24 buses
                                                         └──────► ECU 2 ─► 24 buses
```

## Contenu du dépôt

| Dossier | Contenu |
|---|---|
| [`firmware/ecu_can.c`](firmware/ecu_can.c) | Protocole CAN v2 côté ECU (STM32G0B1) : réception, sécurité, statut, diagnostic |
| [`controller/boom_can.py`](controller/boom_can.py) | Contrôleur de rampe côté Raspberry Pi (python-can, SocketCAN) |
| [`examples/owl_bridge.py`](examples/owl_bridge.py) | Exemple : convertir les détections OWL en voies de buses |
| [`docs/wiki/`](docs/wiki/) | Documentation complète (copie du wiki GitHub) |

## Notice d'utilisation

### 1. Matériel nécessaire

- Raspberry Pi avec OpenWeedLocator installé.
- Une interface CAN pour le Pi (carte HAT MCP2515/MCP2518FD ou adaptateur USB compatible SocketCAN).
- 3 cartes ECU24_CAN_MULTI, adresse réglée sur SW2 : **0**, **1** et **2**.
- Câble CAN torsadé (CAN_H / CAN_L / GND), **une résistance de 120 Ω à chaque extrémité** du bus.
- Alimentation 24 V pour les buses (seuil bas de 18 V surveillé par l'ECU).

Détails : [Câblage](docs/wiki/Cablage.md).

### 2. Flasher les ECU

`firmware/ecu_can.c` contient la logique du protocole. Il s'intègre dans un projet
STM32CubeIDE pour STM32G0B1 qui fournit la couche matérielle (`hw_outputs_apply`,
`hw_wd_kick`, FDCAN, mesures). Réglez l'adresse de chaque carte sur SW2 avant de la mettre
sous tension. Avant le premier essai, vérifiez sur le schéma le câblage du chien de garde
STWD100 et réglez `WD_DRIVES_NRST` en conséquence.

Détails : [Firmware ECU](docs/wiki/Firmware-ECU.md).

### 3. Préparer le Raspberry Pi

```bash
sudo ip link set can0 up type can bitrate 500000 sample-point 0.875 restart-ms 100
pip install -r controller/requirements.txt
```

### 4. Premier essai

```bash
python3 controller/boom_can.py
```

Le script allume la voie 1 des ECU 0 et 1 et affiche, toutes les 100 ms, le mode, la tension,
le courant, la température et les défauts de chaque ECU. Un ECU qui n'envoie plus de statut
depuis 300 ms est signalé comme absent. `Ctrl+C` envoie un arrêt d'urgence puis ferme le bus.

### 5. Utilisation avec OpenWeedLocator

```python
from boom_can import Boom
boom = Boom("can0")
boom.set_outputs([masque_ecu0, masque_ecu1, masque_ecu2])   # 24 bits par ECU, bit 0 = voie 1
```

Appelez `set_outputs` à chaque image traitée par OWL. Si la vision ne met plus à jour pendant
200 ms, toutes les sorties passent à 0. Un exemple de conversion boîtes → voies est fourni dans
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
| Vision figée depuis 200 ms | Le Pi envoie des sorties à 0 |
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
- [Contrôleur Python](docs/wiki/Controleur-Python.md)
- [Intégration OpenWeedLocator](docs/wiki/Integration-OpenWeedLocator.md)
- [Dépannage](docs/wiki/Depannage.md)

## Avertissement

Ce système commande des actionneurs agricoles. Testez-le à vide (sans produit) avant tout
usage au champ, et gardez un arrêt d'urgence matériel qui coupe l'alimentation 24 V
indépendamment du logiciel.
