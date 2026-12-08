# Contrôleur Python (`controller/boom_can.py`)

## Installation sur le Raspberry Pi

```bash
# Interface CAN (à refaire à chaque démarrage, ou à mettre dans un service systemd)
sudo ip link set can0 up type can bitrate 500000 sample-point 0.875 restart-ms 100

# Dépendance
pip install -r controller/requirements.txt
```

python-can ne règle pas le débit en SocketCAN : la commande `ip link` est indispensable.
Pour un HAT MCP2515, activez d'abord l'overlay dans `/boot/firmware/config.txt`
(par exemple `dtoverlay=mcp2515-can0,oscillator=16000000,interrupt=25`, selon votre carte), puis redémarrez.

## Utilisation

```python
from boom_can import Boom

boom = Boom("can0")                       # démarre l'envoi cyclique, sorties à 0
boom.set_outputs([0b101, 0, 1 << 23])     # ECU0 voies 1 et 3, ECU2 voie 24
status, diag = boom.snapshot()            # derniers statuts et diagnostics
print(boom.missing_ecus())                # ECU silencieux depuis plus de 300 ms
boom.estop()                              # arrêt d'urgence
boom.set_outputs([0, 0, 0])
boom.release()                            # réarmement des 3 ECU
boom.close()                              # STOP puis fermeture propre
```

## Référence

| Méthode | Description |
|---|---|
| `Boom(channel="can0", interface="socketcan")` | ouvre le bus et lance l'envoi toutes les 10 ms |
| `set_outputs(masks24)` | liste de 3 entiers 24 bits ; à appeler à chaque image |
| `estop()` | envoie STOP tout de suite, puis toutes les 100 ms |
| `release(ecu_mask=0b111)` | RELEASE ; lève `RuntimeError` si une voie est encore demandée |
| `snapshot()` | `(status, diag)` : dictionnaires indexés par numéro d'ECU, sûrs à lire depuis un autre fil |
| `missing_ecus()` | liste des ECU sans statut depuis 300 ms |
| `close()` | arrêt d'urgence, arrêt des tâches, fermeture du bus |

Contenu d'un statut : `voltage_v`, `current_a`, `temp_c`, `flags` (dictionnaire de booléens),
`seq_echo`, `mode` (`SAFE`, `RUN`, `ESTOP`, `FAULT`), `t` (heure de réception).

## Constantes

| Constante | Valeur | Rôle |
|---|---|---|
| `N_ECU` | 3 | nombre de cartes |
| `CMD_PERIOD_S` | 0,010 | période des commandes |
| `VISION_TIMEOUT_S` | 0,200 | vision figée → sorties à 0 |
| `STATUS_TIMEOUT_S` | 0,300 | ECU considéré absent |

## Lancement automatique (systemd)

```ini
# /etc/systemd/system/can0.service
[Unit]
Description=Interface can0
After=network.target

[Service]
Type=oneshot
RemainAfterExit=yes
ExecStart=/sbin/ip link set can0 up type can bitrate 500000 sample-point 0.875 restart-ms 100
ExecStop=/sbin/ip link set can0 down

[Install]
WantedBy=multi-user.target
```

```bash
sudo systemctl enable --now can0.service
```
