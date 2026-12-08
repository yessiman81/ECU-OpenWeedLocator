"""Exemple : relier les détections d'OpenWeedLocator à la rampe CAN.

OWL fournit, pour chaque image, une liste de boîtes (x, y, largeur, hauteur) en pixels.
Cette passerelle découpe la largeur de l'image en voies et allume la voie (buse)
située sous chaque mauvaise herbe détectée.

Hypothèse : 3 ECU 20 voies = 60 buses réparties de gauche à droite sur la largeur
de l'image. Les voies 21 à 24 de chaque ECU sont en réserve en cas d'avarie (SPARE_MAP).
Adapter LANES_USED et l'ordre des ECU à votre rampe.

À lancer sur le VENTUNO Q dans une application App Lab, avec controller/boom_can.py
à côté et controller/ventuno_mcu/ventuno_mcu.ino chargé sur le MCU.
"""
from boom_can import Boom, N_ECU

LANES_PER_ECU = 20                   # voies utilisées par ECU (bits 0-19)
LANES_USED = N_ECU * LANES_PER_ECU   # réduire si toutes les voies ne sont pas câblées

# Bascule d'une voie en avarie sur une voie de réserve (bits 20-23 = voies 21 à 24) :
# {(ecu, bit_en_panne): bit_de_reserve}, par exemple {(0, 7): 20}
SPARE_MAP: dict[tuple[int, int], int] = {}


def boxes_to_masks(boxes, frame_width: int) -> list[int]:
    """Convertit des boîtes (x, y, w, h) en masques, un par ECU (voies 1-20 + réserve)."""
    masks = [0] * N_ECU
    lane_w = frame_width / LANES_USED
    for x, _y, w, _h in boxes:
        first = max(0, int(x // lane_w))
        last = min(LANES_USED - 1, int((x + w - 1) // lane_w))
        for lane in range(first, last + 1):
            ecu, bit = divmod(lane, LANES_PER_ECU)
            bit = SPARE_MAP.get((ecu, bit), bit)
            masks[ecu] |= 1 << bit
    return masks


if __name__ == "__main__":
    import time

    from arduino.app_utils import App

    boom = Boom()
    demo = [(100, 50, 40, 40), (900, 200, 60, 30)]

    # Remplacer cette boucle par l'appel depuis OWL, à l'endroit où il déclenche ses sorties :
    #     boom.set_outputs(boxes_to_masks(boxes, frame_width))
    def loop():
        boom.set_outputs(boxes_to_masks(demo, frame_width=1280))
        time.sleep(0.05)

    try:
        App.run(user_loop=loop)
    finally:
        boom.close()
