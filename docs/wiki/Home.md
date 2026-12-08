# ECU-OpenWeedLocator : wiki

Bienvenue dans la documentation du projet **ECU-OpenWeedLocator** : la commande de
60 buses de pulvérisation (3 **ECU 20 voies**, chacun avec 4 voies de réserve en cas d'avarie) par un
OpenWeedLocator tournant sur un **Arduino VENTUNO Q**, à travers un bus CAN.

## Par où commencer

1. [Architecture](Architecture.md) : vue d'ensemble du système et rôle de chaque élément.
2. [Câblage](Cablage.md) : bus CAN, terminaisons, alimentation, adresses des cartes.
3. [Firmware ECU](Firmware-ECU.md) : intégrer `ecu_can.c` dans le projet STM32 et flasher.
4. [Contrôleur VENTUNO Q](Controleur-Python.md) : programme MCU et Python sur l'Arduino VENTUNO Q.
5. [Intégration OpenWeedLocator](Integration-OpenWeedLocator.md) : relier les détections aux buses.
6. [Protocole CAN v2](Protocole-CAN.md) : référence trame par trame.
7. [Dépannage](Depannage.md) : symptômes courants et solutions.

## Chiffres clés

| Paramètre | Valeur |
|---|---|
| Débit CAN | 500 kbit/s, point d'échantillonnage 87,5 % |
| Identifiants | Standard 11 bits, 8 octets de données |
| Intégrité | CRC-8 SAE J1850 + compteur de séquence |
| Période de commande | 10 ms par ECU |
| Coupure si commandes absentes | 50 ms |
| Coupure si vision figée | 200 ms (MCU du VENTUNO Q) |
| Alimentation ECU | 12 à 24 V (seuil bas 9 V ou 18 V) |
| Statut ECU | toutes les 100 ms, ou dès qu'un défaut change |
