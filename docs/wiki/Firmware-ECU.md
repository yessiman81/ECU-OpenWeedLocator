# Firmware ECU

`firmware/ecu_can.c` contient **toute la logique du protocole**, indépendante du matériel.
Il s'intègre dans un projet STM32CubeIDE (STM32G0B1) qui fournit la couche matérielle.

## Fonctions à fournir par la couche matérielle

| Fonction | Rôle |
|---|---|
| `void hw_outputs_apply(uint32_t outputs24, bool oe_enable)` | écrire les 24 bits dans les 74AHCT595 et piloter la broche /OE |
| `void hw_wd_kick(void)` | envoyer une impulsion sur WDI du STWD100 |

Et à remplir dans une structure `Meas` à chaque milliseconde : tension 24 V (`v_bus`),
courant (`i_bus`), température (`temp_c`), état de /OE (`oe_ok`), présence du 5 V (`pg_5v`).

## Fonctions fournies par `ecu_can.c`

| Fonction | Quand l'appeler |
|---|---|
| `ecu_init(&ecu, id_sw2, now)` | au démarrage, avec l'adresse lue sur SW2 |
| `ecu_on_frame(&ecu, id, dlc, data, now)` | pour chaque trame reçue (retirée de la file remplie par l'IRQ FDCAN) |
| `ecu_tick_1ms(&ecu, &meas, now)` | toutes les 1 ms, **après** avoir vidé la file de réception |
| `ecu_status_due(&ecu, &meas, now)` | à chaque tick : vrai quand un STATUS doit partir |
| `ecu_build_status(&ecu, &meas, now, &id, data)` | seulement quand la trame entre vraiment dans la file d'émission (cet appel consomme les événements) |
| `ecu_build_diag(&ecu, tec, rec, &id, data)` | toutes les 100 ms, avec TEC/REC lus dans `FDCAN_ECR` |

## Boucle principale type

```c
Ecu ecu;
ecu_init(&ecu, read_sw2(), millis());

for (;;) {
    uint32_t now = millis();
    CanFrame f;
    while (rx_queue_pop(&f)) {
        ecu_on_frame(&ecu, f.id, f.dlc, f.data, now);
    }
    if (tick_1ms_elapsed()) {
        Meas m = read_measurements();
        ecu_tick_1ms(&ecu, &m, now);

        if (ecu_status_due(&ecu, &m, now) && fdcan_tx_free()) {
            uint16_t id; uint8_t d[8];
            ecu_build_status(&ecu, &m, now, &id, d);
            fdcan_send(id, d);
        }
        if (every_100ms()) {
            uint16_t id; uint8_t d[8];
            ecu_build_diag(&ecu, fdcan_tec(), fdcan_rec(), &id, d);
            fdcan_send(id, d);
        }
    }
}
```

`read_sw2`, `millis`, `rx_queue_pop`, etc. sont des noms d'exemple à remplacer par ceux de votre projet.

## Alimentation 12-24 V

La carte fonctionne en **12 V comme en 24 V**. Le seuil du drapeau `power_low` suit la
tension nominale :

| Réseau | Seuil `power_low` |
|---|---|
| 12 V | 9 V |
| 24 V | 18 V |

Avec `V_NOMINAL_V = 0` (par défaut), l'ECU mesure sa tension **une seule fois**, 1 s après le
démarrage et dès qu'elle dépasse 9 V : au-dessus de 16,5 V il retient 24 V, sinon 12 V.
`ecu_supply_nominal()` renvoie la valeur retenue (0 tant qu'elle n'est pas détectée).
Si une batterie 24 V peut être très déchargée au démarrage, forcez `V_NOMINAL_V = 24` ;
sur un tracteur 12 V, vous pouvez forcer `V_NOMINAL_V = 12`.

## Réglage du FDCAN

- Mode CAN classique (pas CAN FD), 500 kbit/s, point d'échantillonnage 87,5 %.
- Filtres conseillés : accepter seulement `0x001` et `0x100 + ecu_id`.
- Activer la récupération automatique après bus-off.

## Paramètres à ajuster

| Constante | Défaut | Rôle |
|---|---|---|
| `CMD_TIMEOUT_MS` | 50 | délai sans commande avant coupure |
| `CMD_ARM_FRAMES` | 3 | commandes fraîches pour passer en RUN |
| `SEQ_MAX_GAP` | 4 | saut de séquence toléré |
| `I_MAX_A` | 15.0 | courant maximal (selon les buses) |
| `T_MAX_C` | 85 | température maximale |
| `V_NOMINAL_V` | 0 | alimentation : 0 = détection automatique, 12 ou 24 = forcé |
| `V_AUTO_SPLIT_V` | 16.5 | détection : au-dessus 24 V, en dessous 12 V |
| `V_MIN_RATIO` | 0.75 | seuil de `power_low` = 75 % du nominal (9 V / 18 V) |
| `V_MIN_FLOOR_V` | 9.0 | seuil appliqué avant la détection |
| `WD_DRIVES_NRST` | 0 | câblage du STWD100 (voir [Câblage](Cablage.md)) |

## Flasher

1. Ouvrir le projet dans STM32CubeIDE, compiler en *Release*.
2. Brancher une sonde ST-LINK sur le connecteur SWD de la carte.
3. *Run → Debug* (ou STM32CubeProgrammer) pour écrire le binaire.
4. Régler SW2, mettre sous tension : l'ECU démarre en mode SAFE, drapeau `boot` levé pendant 1 s.

## Couche matérielle STM32G0B1 (`firmware/bsp/`)

`ecu_bsp.c/.h` implémente `hw_outputs_apply`, `hw_wd_kick` et les mesures pour la carte ECU24 ; `main_ecu.c` assemble le tout avec `ecu_can.c`. Voir `firmware/bsp/README_BSP.md` pour le brochage et la configuration CubeMX. Depuis la carte V7m, `PG_5V` (PC4), `WD_OK` (PB12) et `/OE` (PB13) sont relus par le microcontrôleur.
