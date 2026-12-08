# Intégration avec OpenWeedLocator

OpenWeedLocator (OWL) détecte les mauvaises herbes dans l'image et, d'origine, commande des
relais par des GPIO. Ici, OWL tourne sous Linux sur l'**Arduino VENTUNO Q** et commande la rampe
CAN : 60 buses (3 ECU 20 voies) au lieu de quelques relais, avec la surveillance des ECU en plus.

Le VENTUNO Q doit pouvoir faire tourner OWL (Python, OpenCV) sous Linux : vérifiez la
compatibilité de la version d'OWL et de la caméra (USB ou MIPI CSI) avant le montage.

## Principe

1. OWL donne, pour chaque image, la liste des boîtes détectées `(x, y, largeur, hauteur)`.
2. La largeur de l'image est découpée en 60 bandes verticales, une par buse.
3. Chaque boîte allume les bandes qu'elle recouvre.
4. Les 60 bits sont répartis en 3 masques (voies 1 à 20 de chaque ECU) et envoyés par `boom.set_outputs()`.

## Voies de réserve

Si une voie tombe en panne, câblez la buse sur une voie de réserve (21 à 24) du même ECU et
déclarez la bascule dans `SPARE_MAP` de `examples/owl_bridge.py` :

```python
SPARE_MAP = {(0, 7): 20}   # ECU 0 : la voie 8 (bit 7) passe sur la voie de réserve 21 (bit 20)
```

La fonction `boxes_to_masks()` de [`examples/owl_bridge.py`](../../examples/owl_bridge.py) fait les étapes 2 à 4.

## Branchement dans OWL

À l'endroit où OWL déclenche ses sorties pour une image (son gestionnaire de relais),
remplacez l'appel aux GPIO par :

```python
import sys
sys.path.insert(0, "/chemin/vers/ECU-OpenWeedLocator/controller")
sys.path.insert(0, "/chemin/vers/ECU-OpenWeedLocator/examples")
from boom_can import Boom
from owl_bridge import boxes_to_masks

boom = Boom()                  # une seule fois, au démarrage d'OWL

# à chaque image traitée :
boom.set_outputs(boxes_to_masks(boxes, frame_width))
```

Et appelez `boom.close()` à l'arrêt d'OWL. Le module `boom_can.py` passe par le Bridge
Arduino : OWL doit tourner dans l'application App Lab qui contient aussi le sketch
`ventuno_mcu.ino` (voir [Contrôleur](Controleur-Python.md)).

L'emplacement exact dépend de la version d'OWL installée : cherchez le code qui reçoit les
boîtes détectées et appelle le contrôleur de relais.

## Réglages pratiques

- **Correspondance caméra / rampe** : si la caméra ne voit qu'une partie de la rampe,
  réduisez `LANES_USED` ou décalez les voies dans `boxes_to_masks()`.
- **Ordre des ECU** : si l'ECU 0 est à droite de l'image, inversez l'index des voies
  (`lane = LANES_USED - 1 - lane`).
- **Délai d'ouverture** : la buse est derrière la caméra. Si la distance et la vitesse
  l'exigent, retardez l'envoi du masque (file d'attente horodatée) ou prolongez l'ouverture.
- **Fréquence** : appelez `set_outputs` au moins toutes les 200 ms, sinon toutes les sorties
  passent à 0 (c'est voulu : vision figée = pas de pulvérisation). Ce délai est surveillé par le MCU.
