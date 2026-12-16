/* main_ecu.c : boucle principale de l'ECU. Inclure ecu_can.c dans cette unité de compilation
 * (les types Ecu et Meas y sont définis) ; ne pas le compiler séparément. */
#include "main.h"
#include "ecu_can.c"
#include "ecu_bsp.h"

void ecu_main(void) {          /* à appeler depuis main() après MX_*_Init() */
    bsp_init();
    Ecu ecu;
    ecu_init(&ecu, bsp_read_ecu_id(), HAL_GetTick());
    uint32_t next_tick = HAL_GetTick() + 1u, next_diag = HAL_GetTick() + 100u;

    for (;;) {
        uint32_t now = HAL_GetTick();
        uint16_t id; uint8_t dlc; uint8_t d[8];
        while (bsp_fdcan_rx_pop(&id, &dlc, d)) ecu_on_frame(&ecu, id, dlc, d, now);

        if ((int32_t)(now - next_tick) >= 0) {
            next_tick = now + 1u;
            Meas m; bsp_read_meas(&m.v_bus, &m.i_bus, &m.temp_c, &m.oe_ok, &m.pg_5v);
            ecu_tick_1ms(&ecu, &m, now);

            /* Chien de garde (WD_DRIVES_NRST = 0) : rafraîchi seulement tant que les commandes sont fraîches.
             * Sinon le STWD100 coupe /OE par le matériel ; il se réarme au premier coup de chien suivant. */
            { static uint32_t last; if (!ecu.timeout && (now - last) >= 20u) { last = now; hw_wd_kick(); } }

            bsp_set_fault_out(ecu.mode == MODE_FAULT || ecu.mode == MODE_ESTOP);

            uint16_t sid; uint8_t sd[8];
            if (ecu_status_due(&ecu, &m, now) && bsp_fdcan_tx_free()) { ecu_build_status(&ecu, &m, now, &sid, sd); bsp_fdcan_send(sid, sd); }
            if ((int32_t)(now - next_diag) >= 0 && bsp_fdcan_tx_free()) {
                next_diag = now + 100u; uint8_t tec, rec; bsp_fdcan_ecr(&tec, &rec);
                ecu_build_diag(&ecu, tec, rec, &sid, sd); bsp_fdcan_send(sid, sd);
            }
        }
    }
}
