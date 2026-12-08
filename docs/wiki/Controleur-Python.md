# Contrôleur sur l'Arduino VENTUNO Q

Le contrôleur est en deux parties, car sur le VENTUNO Q **le CAN est piloté par le MCU
STM32H5** et non par Linux :

| Partie | Fichier | Tourne sur |
|---|---|---|
| Maître CAN temps réel | `controller/ventuno_mcu/ventuno_mcu.ino` | MCU STM32H5 (cœur Arduino Zephyr) |
| Interface Python | `controller/boom_can.py` | Linux (Qualcomm), dans Arduino App Lab |

Les deux communiquent par le **Bridge Arduino** (RPC, messages de 256 octets au plus).

## Installation

1. Ouvrir **Arduino App Lab** sur le VENTUNO Q (ou à distance depuis un PC).
2. Créer une application. Copier `ventuno_mcu.ino` dans la partie *sketch* et
   `boom_can.py` (et éventuellement `examples/owl_bridge.py`) dans la partie *python*.
3. Vérifier que le cœur Arduino Zephyr installé contient la carte VENTUNO Q.
4. Lancer l'application : le sketch est flashé sur le MCU et le Python démarre sous Linux.

### Bibliothèque CAN : point à vérifier

Le sketch utilise l'API de la bibliothèque **Arduino_CAN** (`CAN.begin(CanBitRate::BR_500k)`,
`CanMsg`, `CAN.write`, `CAN.read`). Sa disponibilité sur le VENTUNO Q dépend de la version du
cœur Arduino Zephyr. Si elle manque, seules les trois fonctions `can_port_begin`,
`can_port_send` et `can_port_receive` du sketch sont à réécrire, par exemple avec l'API CAN
de Zephyr. Le reste du programme ne dépend pas de la bibliothèque.

Le port utilisé est le **CAN-FD avec transceiver du bornier à vis**, en CAN classique 500 kbit/s.

## Utilisation en Python

```python
from boom_can import Boom

boom = Boom()
boom.set_outputs([0b101, 0, 1 << 19])     # ECU0 voies 1 et 3, ECU2 voie 20
status, diag = boom.snapshot()            # derniers statuts et diagnostics
print(boom.missing_ecus())                # ECU silencieux depuis plus de 300 ms
boom.estop()                              # arrêt d'urgence
boom.set_outputs([0, 0, 0])
boom.release()                            # réarmement des 3 ECU
boom.close()                              # arrêt d'urgence à la fermeture
```

Dans App Lab, la boucle de l'application se lance avec `App.run(user_loop=loop)` :
voir le bloc `__main__` de `boom_can.py`.

## Référence Python

| Méthode | Description |
|---|---|
| `Boom()` | objet de commande ; l'envoi cyclique tourne déjà sur le MCU |
| `set_outputs(masks24)` | liste de 3 masques (bit 0 = voie 1 … bit 19 = voie 20, bits 20-23 = réserve) ; à appeler à chaque image (au moins toutes les 200 ms) |
| `estop()` | STOP envoyé tout de suite par le MCU, puis toutes les 100 ms |
| `release(ecu_mask=0b111)` | RELEASE ; lève `RuntimeError` si une voie est encore demandée |
| `snapshot()` | `(status, diag)` : dictionnaires indexés par numéro d'ECU |
| `missing_ecus()` | liste des ECU sans statut depuis 300 ms |
| `close()` | arrêt d'urgence |

Contenu d'un statut : `voltage_v`, `current_a`, `temp_c`, `flags` (dictionnaire de booléens),
`seq_echo`, `mode` (`SAFE`, `RUN`, `ESTOP`, `FAULT`), `t` (heure de réception).

## Fonctions Bridge fournies par le sketch

| Nom | Arguments | Retour |
|---|---|---|
| `set_outputs` | 3 masques 24 bits | — (appelée en `notify`) |
| `estop` | — | vrai |
| `release` | masque des ECU (8 bits) | faux si une voie est encore demandée |
| `ecu_status` | n° d'ECU | trame STATUS brute, 8 octets dans un entier 64 bits (octet 0 en poids faible), 0 si jamais reçue |
| `ecu_diag` | n° d'ECU | trame DIAG brute, même format |
| `ecu_age_ms` | n° d'ECU | âge du dernier STATUS en ms, `0xFFFFFFFF` si jamais reçu |

## Constantes

| Constante | Où | Valeur | Rôle |
|---|---|---|---|
| `N_ECU` | sketch et Python | 3 | nombre de cartes |
| `CMD_PERIOD_MS` | sketch | 10 | période des commandes |
| `VISION_TIMEOUT_MS` | sketch | 200 | Linux muet → sorties à 0 |
| `ESTOP_REPEAT_MS` | sketch | 100 | répétition du STOP |
| `STATUS_TIMEOUT_S` | Python | 0,300 | ECU considéré absent |
