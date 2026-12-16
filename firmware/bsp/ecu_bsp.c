#include "ecu_bsp.h"
#include "main.h"          /* généré par CubeMX : HAL + handles */
#include <math.h>

extern SPI_HandleTypeDef   hspi1;
extern ADC_HandleTypeDef   hadc1;
extern FDCAN_HandleTypeDef hfdcan1;

/* ADC en mode scan 3 canaux (IN0, IN1, IN2), DMA circulaire 16 bits, déclenchement continu */
static volatile uint16_t adc_buf[3];
static float f_v, f_i, f_t = 25.0f;
static bool  f_init;

#define PIN_WRITE(pin, st)  HAL_GPIO_WritePin(pin, (st) ? GPIO_PIN_SET : GPIO_PIN_RESET)
/* HAL_GPIO_WritePin(PIN_X, ...) : les macros PIN_* se développent en "port, broche". */

void bsp_init(void) {
    /* État sûr AVANT tout : sorties coupées (ARM_N haut), 595 vidés */
    PIN_WRITE(PIN_ARM_N, 1);
    PIN_WRITE(PIN_SR_CLR, 1);
    PIN_WRITE(PIN_SR_LATCH, 0);
    PIN_WRITE(PIN_CAN_STB, 0);                       /* TCAN1042 en mode normal */
    bsp_set_fault_out(false);

    HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adc_buf, 3);

    FDCAN_FilterTypeDef fl = {0};
    fl.IdType = FDCAN_STANDARD_ID; fl.FilterIndex = 0; fl.FilterType = FDCAN_FILTER_MASK;
    fl.FilterConfig = FDCAN_FILTER_TO_RXFIFO0; fl.FilterID1 = 0x001; fl.FilterID2 = 0x7FF;      /* STOP / RELEASE */
    HAL_FDCAN_ConfigFilter(&hfdcan1, &fl);
    fl.FilterIndex = 1; fl.FilterID1 = 0x100u + bsp_read_ecu_id();                               /* commandes de cet ECU */
    HAL_FDCAN_ConfigFilter(&hfdcan1, &fl);
    HAL_FDCAN_ConfigGlobalFilter(&hfdcan1, FDCAN_REJECT, FDCAN_REJECT, FDCAN_REJECT_REMOTE, FDCAN_REJECT_REMOTE);
    HAL_FDCAN_Start(&hfdcan1);
}

uint8_t bsp_read_ecu_id(void) {
    /* SW2 : ON = broche à la masse -> bit à 1 */
    uint8_t id = 0;
    if (HAL_GPIO_ReadPin(PIN_ADDR0) == GPIO_PIN_RESET) id |= 1;
    if (HAL_GPIO_ReadPin(PIN_ADDR1) == GPIO_PIN_RESET) id |= 2;
    if (HAL_GPIO_ReadPin(PIN_ADDR2) == GPIO_PIN_RESET) id |= 4;
    if (HAL_GPIO_ReadPin(PIN_ADDR3) == GPIO_PIN_RESET) id |= 8;
    return id;
}

/* 3 x 74AHCT595 en série : MOSI -> U9 -> U10 -> U11. L'octet envoyé en premier se retrouve dans U11
 * (voies 17-24), puis U10 (9-16), puis U9 (1-8). Dans un octet : bit 0 = QA, envoyé en dernier (MSB first). */
void hw_outputs_apply(uint32_t outputs24, bool oe_enable) {
    if (!oe_enable) PIN_WRITE(PIN_ARM_N, 1);         /* coupe d'abord, avant de toucher aux données */
    uint8_t tx[3] = { (uint8_t)(outputs24 >> 16), (uint8_t)(outputs24 >> 8), (uint8_t)outputs24 };
    HAL_SPI_Transmit(&hspi1, tx, 3, 2);
    PIN_WRITE(PIN_SR_LATCH, 1);
    __NOP(); __NOP(); __NOP(); __NOP();
    PIN_WRITE(PIN_SR_LATCH, 0);
    if (oe_enable) PIN_WRITE(PIN_ARM_N, 0);          /* autorise : /OE ne passe bas que si 5V, ENABLE_OK et WD_OK sont bons */
}

void hw_wd_kick(void) { HAL_GPIO_TogglePin(PIN_WD_KICK); }

void bsp_set_fault_out(bool fault) {
    PIN_WRITE(PIN_FAULT_OUT, fault ? FAULT_OUT_ACTIVE_LEVEL : !FAULT_OUT_ACTIVE_LEVEL);
}

static float lp(float *s, float x, float a) { *s += a * (x - *s); return *s; }

void bsp_read_meas(float *v_bus, float *i_bus, int16_t *temp_c, bool *oe_ok, bool *pg_5v) {
    float v  = adc_buf[1] * (VDDA_V / 4095.0f) * VBAT_DIV;
    float i  = adc_buf[0] * (VDDA_V / 4095.0f) / SHUNT_GAIN_V_PER_A;
    float vt = adc_buf[2] * (VDDA_V / 4095.0f);
    float t = 25.0f;
    if (vt > 0.05f && vt < VDDA_V - 0.05f) {
        float rntc = NTC_R_PULLUP_OHM * vt / (VDDA_V - vt);                  /* NTC côté GND */
        t = 1.0f / (1.0f / 298.15f + logf(rntc / NTC_R0_OHM) / NTC_BETA) - 273.15f;
    } else {
        t = 125.0f;                                                          /* NTC absente ou en court-circuit : défaut */
    }
    if (!f_init) { f_v = v; f_i = i; f_t = t; f_init = true; }
    *v_bus  = lp(&f_v, v, 0.05f);
    *i_bus  = lp(&f_i, i, 0.2f);
    *temp_c = (int16_t)lroundf(lp(&f_t, t, 0.01f));
    /* V7m : PG_5V, WD_OK et /OE sont relus (PC4, PB12, PB13). */
    bool enable_ok = HAL_GPIO_ReadPin(PIN_ENABLE_OK) == GPIO_PIN_SET;
    bool wd_ok     = HAL_GPIO_ReadPin(PIN_WD_OK)     == GPIO_PIN_SET;
    bool oe_low    = HAL_GPIO_ReadPin(PIN_SR_OE_N)   == GPIO_PIN_RESET;
    bool armed     = HAL_GPIO_ReadPin(PIN_ARM_N)     == GPIO_PIN_RESET;   /* relecture du registre de sortie */
    *pg_5v = HAL_GPIO_ReadPin(PIN_PG_5V) == GPIO_PIN_SET;
    /* chaîne saine : ENABLE_24V et chien de garde présents, et si ARM_N autorise, /OE doit effectivement être bas */
    *oe_ok = enable_ok && wd_ok && (!armed || oe_low);
}

bool bsp_fdcan_tx_free(void) { return HAL_FDCAN_GetTxFifoFreeLevel(&hfdcan1) > 0; }

bool bsp_fdcan_send(uint16_t id, const uint8_t d[8]) {
    if (!bsp_fdcan_tx_free()) return false;
    FDCAN_TxHeaderTypeDef h = {0};
    h.Identifier = id; h.IdType = FDCAN_STANDARD_ID; h.TxFrameType = FDCAN_DATA_FRAME; h.DataLength = FDCAN_DLC_BYTES_8;
    h.ErrorStateIndicator = FDCAN_ESI_ACTIVE; h.BitRateSwitch = FDCAN_BRS_OFF; h.FDFormat = FDCAN_CLASSIC_CAN;
    h.TxEventFifoControl = FDCAN_NO_TX_EVENTS; h.MessageMarker = 0;
    return HAL_FDCAN_AddMessageToTxFifoQ(&hfdcan1, &h, (uint8_t *)d) == HAL_OK;
}

bool bsp_fdcan_rx_pop(uint16_t *id, uint8_t *dlc, uint8_t d[8]) {
    if (HAL_FDCAN_GetRxFifoFillLevel(&hfdcan1, FDCAN_RX_FIFO0) == 0) return false;
    FDCAN_RxHeaderTypeDef h;
    if (HAL_FDCAN_GetRxMessage(&hfdcan1, FDCAN_RX_FIFO0, &h, d) != HAL_OK) return false;
    *id = (uint16_t)h.Identifier;
    *dlc = (uint8_t)(h.DataLength >> 16);            /* DataLength est encodé FDCAN_DLC_BYTES_x = x << 16 */
    return true;
}

void bsp_fdcan_ecr(uint8_t *tec, uint8_t *rec) {
    uint32_t e = hfdcan1.Instance->ECR;
    *tec = (uint8_t)(e & 0xFF);
    *rec = (uint8_t)((e >> 8) & 0x7F);
}
