# Couche matérielle ECU24_CAN_MULTI (STM32G0B1RBT6) — V7l

Fichiers : `ecu_bsp.h`, `ecu_bsp.c` (broches, 595, watchdog, mesures, FDCAN), `main_ecu.c` (boucle principale).
Ils se combinent avec `firmware/ecu_can.c` du dépôt ECU-OpenWeedLocator (inchangé).
**Non testés sur la carte** : seule la syntaxe a été vérifiée (compilation avec des déclarations HAL factices).

## Brochage (tiré du PCB V7l)
| LQFP64 | Broche | Net | Fonction |
|---|---|---|---|
| 17 / 18 / 19 | PA0 / PA1 / PA2 | ADC_CURR / ADC_VBAT / ADC_TEMP | ADC_IN0 / IN1 / IN2 |
| 20 / 21 | PA3 / PA4 | SR_CLR / SR_LATCH | sorties (SR_CLR actif bas, au repos haut) |
| 22 / 23 / 24 | PA5 / PA6 / PA7 | SPI1_SCK / SR_DATA_TAIL / SPI1_MOSI | SPI1 AF0 |
| 27 / 28 / 57 / 58 | PB0 / PB1 / PB3 / PB4 | ADDR0..3 | entrées SW2 (ON = bas) |
| 29 | PB2 | ENABLE_OK | entrée (haut = ENABLE_24V présent) |
| 25 | PC4 | PG_5V | entrée sans pull (haut = 5 V OK) — carte V7m |
| 32 | PB12 | WD_OK | entrée sans pull (haut = chien de garde satisfait) — carte V7m |
| 33 | PB13 | SR_OE_N | entrée sans pull (bas = /OE actif) — carte V7m |
| 30 | PB10 | ARM_N | sortie : bas = autorise, haut = coupe |
| 42 | PA10 | CAN_STB | sortie, bas = TCAN1042 en mode normal |
| 43 / 44 | PA11 / PA12 | CAN_RX / CAN_TX | FDCAN1 AF3 |
| 62 | PB8 | WD_KICK | WDI du STWD100 |
| 63 | PB9 | FAULT_OUT | sortie défaut (niveau actif réglé par `FAULT_OUT_ACTIVE_LEVEL`) |
| 45 / 46 / 12 | PA13 / PA14 / NRST | SWDIO / SWCLK / NRST | connecteur J1 |

## Configuration CubeMX
- **Horloge** : HSE 8 MHz (cristal Y1), PLL → 64 MHz.
- **FDCAN1** : classique (pas FD), horloge noyau = HSE 8 MHz, prédiviseur 1, Seg1 = 13, Seg2 = 2, SJW = 1 → 16 tq, **500 kbit/s, point d'échantillonnage 87,5 %**. Récupération automatique bus-off activée.
- **SPI1** : maître, 8 bits, MSB first, CPOL bas, CPHA 1er front, NSS logiciel, **8 MHz** (prédiviseur 8). Mode full duplex.
- **ADC1** : 12 bits, scan 3 canaux (IN0, IN1, IN2), continu, **DMA circulaire 16 bits**, temps d'échantillonnage long (160,5 cycles : la source VBAT fait ≈ 9 kΩ).
- **GPIO** : sorties push-pull, **niveaux initiaux : ARM_N = haut, SR_CLR = haut, SR_LATCH = bas, CAN_STB = bas, WD_KICK = bas**. ADDR0..3 et ENABLE_OK en entrée sans pull (pull-ups/pull-downs sur la carte).
- Générer le code, appeler `ecu_main()` depuis `main()` après les `MX_*_Init()`.

## Comportement de sécurité
- Au reset, ARM_N flotte et son pull-up (RARM1) le tient haut : sorties coupées. `hw_outputs_apply(…, false)` remet ARM_N haut avant d'écrire les 595.
- `/OE` des 595 = NAND(PG_5V, ENABLE_OK, WD_OK) : les sorties ne s'activent que si le 5 V, ENABLE_24V et le chien de garde sont bons **et** ARM_N est bas.
- Le STWD100 n'est rafraîchi que tant que les commandes CAN sont fraîches (`WD_DRIVES_NRST = 0`) ; sinon il coupe `/OE` en matériel.

## Points à vérifier avant le premier essai
1. Ordre des voies : `bit i` → `VALVE_(i+1)` (U9 = 1-8, U10 = 9-16, U11 = 17-24). Vérifier avec `MAPPAGE_SORTIES_V4.csv`.
2. `FAULT_OUT_ACTIVE_LEVEL` : niveau attendu par le récepteur de FAULT_OUT.
3. `NTC_BETA` (3950 supposé) pour la NTC C2892549.
4. Seuil d'ADC : VDDA est pris à 3,3 V ; pour plus de précision, utiliser VREFINT.
5. **Carte V7m et plus** : `PG_5V`, `WD_OK` et `/OE` sont relus (PC4, PB12, PB13, entrées sans pull). `pg_5v` = niveau de PC4 ; `oe_ok` = ENABLE_OK et WD_OK présents, et /OE réellement bas quand ARM_N autorise (sinon drapeau `F_WD_OE`). Sur une carte V7l ou antérieure, ces trois broches ne sont pas câblées : remettre `pg_5v = true` et `oe_ok = ENABLE_OK`.
6. Premier essai **sans vannes** ni 24 V (LED seulement), puis avec la protection de courant.
7. BOOT0 est partagé avec SWCLK (PA14) : si la puce démarre en bootloader, ajouter 10 kΩ vers GND ou régler nBOOT_SEL.
