/* ecu_bsp.h : couche matérielle de la carte ECU24_CAN_MULTI (STM32G0B1RBT6, LQFP64), schéma V7l.
 * À utiliser avec firmware/ecu_can.c (qui attend hw_outputs_apply() et hw_wd_kick()).
 * Projet STM32CubeIDE / CubeMX : voir README_BSP.md (handles hspi1, hadc1, hfdcan1 générés par CubeMX). */
#ifndef ECU_BSP_H
#define ECU_BSP_H
#include <stdint.h>
#include <stdbool.h>

/* ---- Brochage (broche LQFP64 / nom du net / fonction) ---- */
#define PIN_ADC_CURR      /* 17 PA0 */ GPIOA, GPIO_PIN_0   /* ADC_IN0  INA186A1 (gain 25, shunt 5 mΩ) */
#define PIN_ADC_VBAT      /* 18 PA1 */ GPIOA, GPIO_PIN_1   /* ADC_IN1  diviseur 100k / 10k */
#define PIN_ADC_TEMP      /* 19 PA2 */ GPIOA, GPIO_PIN_2   /* ADC_IN2  NTC 10k vers GND, 10k vers 3V3 */
#define PIN_SR_CLR        /* 20 PA3 */ GPIOA, GPIO_PIN_3   /* sortie, actif bas (pull-up 10k vers +5V) */
#define PIN_SR_LATCH      /* 21 PA4 */ GPIOA, GPIO_PIN_4   /* sortie, RCLK des 595 */
/*                           22 PA5 SPI1_SCK, 23 PA6 SPI1_MISO (SR_DATA_TAIL), 24 PA7 SPI1_MOSI : AF0 */
#define PIN_ADDR0         /* 27 PB0 */ GPIOB, GPIO_PIN_0   /* SW2-1, ON = niveau bas */
#define PIN_ADDR1         /* 28 PB1 */ GPIOB, GPIO_PIN_1
#define PIN_ENABLE_OK     /* 29 PB2 */ GPIOB, GPIO_PIN_2   /* entrée : haut = ENABLE_24V présent (optocoupleur) */
#define PIN_ARM_N         /* 30 PB10 */ GPIOB, GPIO_PIN_10 /* sortie : BAS = autorise les sorties, HAUT = coupe */
#define PIN_CAN_STB       /* 42 PA10 */ GPIOA, GPIO_PIN_10 /* sortie TCAN1042 : bas = mode normal */
/*                           43 PA11 FDCAN1_RX (AF3), 44 PA12 FDCAN1_TX (AF3), 45/46 SWDIO/SWCLK */
#define PIN_ADDR2         /* 57 PB3 */ GPIOB, GPIO_PIN_3
#define PIN_ADDR3         /* 58 PB4 */ GPIOB, GPIO_PIN_4
#define PIN_WD_KICK       /* 62 PB8 */ GPIOB, GPIO_PIN_8   /* WDI du STWD100 : une transition = un coup de chien */
#define PIN_PG_5V         /* 25 PC4  */ GPIOC, GPIO_PIN_4   /* entrée, sans pull : haut = 5 V OK (V7m) */
#define PIN_WD_OK         /* 32 PB12 */ GPIOB, GPIO_PIN_12  /* entrée, sans pull : haut = STWD100 satisfait (V7m) */
#define PIN_SR_OE_N       /* 33 PB13 */ GPIOB, GPIO_PIN_13  /* entrée, sans pull : bas = /OE des 595 actif, sorties autorisées (V7m) */
#define PIN_FAULT_OUT     /* 63 PB9 */ GPIOB, GPIO_PIN_9   /* sortie défaut vers J_ECU56 (via 100 ohms) */

#define FAULT_OUT_ACTIVE_LEVEL  1   /* niveau de la broche en défaut : à confirmer avec le récepteur */

/* Échelles de mesure (valeurs du schéma) */
#define VDDA_V            3.3f
#define VBAT_DIV          11.0f      /* (100k + 10k) / 10k */
#define SHUNT_GAIN_V_PER_A 0.125f    /* 5 mΩ x 25 V/V */
#define NTC_R0_OHM        10000.0f
#define NTC_BETA          3950.0f    /* à vérifier sur la fiche de la NTC (C2892549) */
#define NTC_R_PULLUP_OHM  10000.0f


void    bsp_init(void);                    /* après MX_*_Init() : broches au repos, ADC DMA, FDCAN, STB */
uint8_t bsp_read_ecu_id(void);             /* adresse 0-15 lue sur SW2 (ON = 1) */
void    bsp_read_meas(float *v_bus, float *i_bus, int16_t *temp_c, bool *oe_ok, bool *pg_5v);   /* toutes les 1 ms ; remplit la structure Meas de ecu_can.c */
void    bsp_set_fault_out(bool fault);
bool    bsp_fdcan_send(uint16_t id, const uint8_t d[8]);                       /* false si la file d'émission est pleine */
bool    bsp_fdcan_rx_pop(uint16_t *id, uint8_t *dlc, uint8_t d[8]);            /* false s'il n'y a rien */
bool    bsp_fdcan_tx_free(void);
void    bsp_fdcan_ecr(uint8_t *tec, uint8_t *rec);

/* Exigés par ecu_can.c */
void hw_outputs_apply(uint32_t outputs24, bool oe_enable);
void hw_wd_kick(void);
#endif
