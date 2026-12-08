# Dépannage

## Outils utiles

```bash
ip -details -statistics link show can0   # état du bus, erreurs, bus-off
candump can0                              # toutes les trames (paquet can-utils)
candump can0,200:7F0                      # seulement les STATUS (0x200-0x20F)
```

## Symptômes

| Symptôme | Causes probables | Que faire |
|---|---|---|
| Aucun ECU ne répond (`missing_ecus()` = [0, 1, 2]) | `can0` pas monté, mauvais débit, câble inversé | `ip link` avec `bitrate 500000`, vérifier CAN_H/CAN_L |
| `can0` passe en BUS-OFF | terminaisons absentes, débit différent, court-circuit | mesurer ~60 Ω entre CAN_H et CAN_L hors tension |
| Un seul ECU absent | adresse SW2 en double ou erronée, alimentation | vérifier SW2 puis redémarrer la carte |
| ECU en SAFE avec `cmd_timeout` | commandes absentes ou séquence figée | vérifier que `boom_can.py` tourne ; regarder `candump` sur `0x100+n` |
| ECU reste en SAFE alors que les commandes arrivent | CRC faux (`rx_bad` qui monte dans DIAG) | même algorithme CRC des deux côtés, DLC = 8 |
| `seq_error` fréquent | trames perdues, bus chargé ou perturbé | blindage, longueur des dérivations, TEC/REC dans DIAG |
| ECU en ESTOP | une trame STOP a été envoyée | `set_outputs([0,0,0])` puis `release()` |
| ECU en FAULT | surintensité ou surchauffe | supprimer la cause, puis `release()` (refusé tant que le défaut est présent) |
| `power_low` | 24 V sous 18 V ou 5 V absent | vérifier l'alimentation et les chutes de tension dans le câble |
| `wd_oe` | le chien de garde a coupé /OE | normal sans commandes si `WD_DRIVES_NRST = 0` |
| Sorties à 0 alors que les ECU sont en RUN | vision figée plus de 200 ms | vérifier qu'OWL appelle `set_outputs` à chaque image |
| `release()` lève `RuntimeError` | une voie est encore demandée | `set_outputs([0, 0, 0])` d'abord |

## Lire les compteurs DIAG

- `rx_ok` doit augmenter d'environ 100 par seconde.
- `rx_bad` doit rester à 0.
- `tec` / `rec` au-dessus de 96 : bus perturbé. À 255 (TEC) : bus-off imminent.
