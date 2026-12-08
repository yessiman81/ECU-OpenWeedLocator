# Dépannage

## Outils utiles

- `boom.snapshot()` et `boom.missing_ecus()` depuis le Python du VENTUNO Q.
- Pour voir les trames, brancher un adaptateur USB-CAN sur un PC Linux en parallèle sur le bus :
  ```bash
  sudo ip link set can0 up type can bitrate 500000
  candump can0                  # toutes les trames (paquet can-utils)
  candump can0,200:7F0          # seulement les STATUS (0x200-0x20F)
  ```
  L'adaptateur ne doit pas ajouter de terminaison s'il est branché au milieu du bus.

## Symptômes

| Symptôme | Causes probables | Que faire |
|---|---|---|
| Aucun ECU ne répond (`missing_ecus()` = [0, 1, 2]) | sketch MCU absent, CAN non initialisé, câble inversé | vérifier que l'application App Lab tourne, CAN_H/CAN_L sur le bornier |
| Erreurs de bus permanentes | terminaisons en trop ou absentes, court-circuit | mesurer ~60 Ω entre CAN_H et CAN_L hors tension |
| Un seul ECU absent | adresse SW2 en double ou erronée, alimentation | vérifier SW2 puis redémarrer la carte |
| ECU en SAFE avec `cmd_timeout` | le MCU n'envoie plus, ou séquence figée | vérifier que l'application tourne ; regarder `0x100+n` au `candump` |
| ECU reste en SAFE alors que les commandes arrivent | CRC faux (`rx_bad` qui monte dans DIAG) | même algorithme CRC des deux côtés, DLC = 8 |
| `seq_error` fréquent | trames perdues, bus perturbé | blindage, longueur des dérivations, TEC/REC dans DIAG |
| ECU en ESTOP | une trame STOP a été envoyée | `set_outputs([0,0,0])` puis `release()` |
| ECU en FAULT | surintensité ou surchauffe | supprimer la cause, puis `release()` (refusé tant que le défaut est présent) |
| `power_low` en 12 V | carte forcée en 24 V, ou démarrage sur une alimentation instable | laisser `V_NOMINAL_V = 0` ou mettre 12 ; vérifier la tension au démarrage |
| `power_low` en 24 V | 24 V sous 18 V, ou 5 V absent | vérifier l'alimentation et les chutes de tension dans le câble |
| Pas d'alarme en 24 V alors que la tension baisse | carte détectée en 12 V au démarrage (tension < 16,5 V à ce moment) | forcer `V_NOMINAL_V = 24` |
| `wd_oe` | le chien de garde a coupé /OE | normal sans commandes si `WD_DRIVES_NRST = 0` |
| Sorties à 0 alors que les ECU sont en RUN | Linux muet depuis plus de 200 ms | vérifier qu'OWL appelle `set_outputs` à chaque image |
| `release()` lève `RuntimeError` | une voie est encore demandée | `set_outputs([0, 0, 0])` d'abord |

## Lire les compteurs DIAG

- `rx_ok` doit augmenter d'environ 100 par seconde.
- `rx_bad` doit rester à 0.
- `tec` / `rec` au-dessus de 96 : bus perturbé. À 255 (TEC) : bus-off imminent.
