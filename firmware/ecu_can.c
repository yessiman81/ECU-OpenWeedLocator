/* ecu_can.c : protocole CAN v2, ECU 20 voies (carte ECU24_CAN_MULTI, STM32G0B1), multitension 12-24 V.
 * 20 voies utilisées (bits 0-19) + 4 voies de réserve en cas d'avarie (bits 20-23). */
#include <stdint.h>
#include <stdbool.h>

#define CAN_ID_SAFETY       0x001u
#define CAN_ID_CMD_BASE     0x100u   /* + ecu_id */
#define CAN_ID_STATUS_BASE  0x200u   /* + ecu_id */
#define CAN_ID_DIAG_BASE    0x210u   /* + ecu_id */

#define CMD_TIMEOUT_MS      50u
#define CMD_ARM_FRAMES      3u       /* commandes fraîches avant de passer en RUN */
#define SEQ_MAX_GAP         4u       /* au-delà : trames perdues, signalé */

#define SAFETY_STOP         0x01u
#define SAFETY_RELEASE      0x5Au

#define I_MAX_A             15.0f    /* à ajuster selon les buses */
#define T_MAX_C             85
/* Carte multitension 12-24 V : le seuil de power_low suit la tension nominale.
 * V_NOMINAL_V = 0  : détection automatique, une fois, à la fin du démarrage (1 s) ;
 *             = 12 : forcé en 12 V (seuil 9 V) ;
 *             = 24 : forcé en 24 V (seuil 18 V).
 * Forcer la valeur si la tension peut être basse au démarrage (batterie faible en 24 V). */
#define V_NOMINAL_V         0
#define V_AUTO_SPLIT_V      16.5f    /* auto : au-dessus réseau 24 V, en dessous réseau 12 V */
#define V_MIN_RATIO         0.75f    /* seuil bas = 75 % du nominal : 9 V en 12 V, 18 V en 24 V */
#define V_MIN_FLOOR_V       9.0f     /* seuil tant que la détection n'est pas faite */

/* Câblage du STWD100 (à vérifier sur le schéma) :
 * 0 = sa sortie coupe /OE des 595 : on ne le rafraîchit que si les commandes sont fraîches,
 *     ce qui ajoute une coupure matérielle à la coupure logicielle.
 * 1 = sa sortie va sur NRST : on le rafraîchit dès que la boucle tourne, sinon une perte
 *     de bus ferait redémarrer la carte en boucle. */
#define WD_DRIVES_NRST      0
#define STATUS_PERIOD_MS    100u
#define STATUS_MIN_GAP_MS   10u      /* statut anticipé sur changement de flags, au plus 1 / 10 ms */

enum {
    F_CMD_TIMEOUT = 1u << 0, F_ESTOP     = 1u << 1, F_WD_OE     = 1u << 2, F_OVERCURRENT = 1u << 3,
    F_OVERTEMP    = 1u << 4, F_POWER_LOW = 1u << 5, F_SEQ_ERROR = 1u << 6, F_BOOT        = 1u << 7,
};

typedef enum { MODE_SAFE = 0, MODE_RUN = 1, MODE_ESTOP = 2, MODE_FAULT = 3 } EcuMode;

typedef struct {
    float   v_bus, i_bus;
    int16_t temp_c;
    bool    oe_ok, pg_5v;
} Meas;

typedef struct {
    uint8_t  ecu_id;          /* lu sur SW2 (ADDR0..ADDR3) au démarrage */
    EcuMode  mode;
    uint32_t outputs24;       /* état réellement appliqué aux 74AHCT595 */
    uint32_t last_fresh_ms;
    uint32_t boot_ms;
    uint8_t  last_seq;
    bool     seq_known;
    bool     timeout;
    bool     hw_fault;        /* défaut mesuré maintenant */
    bool     estop_latched;   /* levé par STOP, effacé seulement par RELEASE */
    bool     fault_latched;   /* levé par hw_fault, effacé par RELEASE si le défaut a disparu */
    uint8_t  last_flags;
    uint32_t last_status_ms;
    uint8_t  arm_count;
    uint8_t  events;          /* F_SEQ_ERROR depuis le dernier statut */
    uint16_t rx_ok;
    uint8_t  rx_bad;
    uint8_t  v_nominal;       /* 12 ou 24, 0 tant que la détection automatique n'est pas faite */
    float    v_min;           /* seuil de power_low en vigueur */
} Ecu;

/* Fournies par la couche matérielle */
void hw_outputs_apply(uint32_t outputs24, bool oe_enable);   /* registres 595 + broche OE */
void hw_wd_kick(void);                                         /* impulsion WDI du STWD100 */

/* CRC-8 SAE J1850 (poly 0x1D, init 0xFF, XOR final 0xFF) sur l'ID (2 octets LE) + n octets */
static uint8_t crc8_j1850(uint16_t id, const uint8_t *d, uint8_t n) {
    uint8_t crc = 0xFFu;
    for (uint8_t k = 0u; k < (uint8_t)(n + 2u); k++) {
        uint8_t b = (k == 0u) ? (uint8_t)id : (k == 1u) ? (uint8_t)(id >> 8) : d[k - 2u];
        crc ^= b;
        for (uint8_t i = 0u; i < 8u; i++) {
            crc = (crc & 0x80u) ? (uint8_t)((crc << 1) ^ 0x1Du) : (uint8_t)(crc << 1);
        }
    }
    return (uint8_t)(crc ^ 0xFFu);
}

static bool frame_ok(uint16_t id, uint8_t dlc, const uint8_t d[8]) {
    return (dlc == 8u) && (crc8_j1850(id, d, 7u) == d[7]);
}

void ecu_init(Ecu *e, uint8_t ecu_id, uint32_t now) {
    *e = (Ecu){0};
    e->ecu_id = ecu_id;
    e->mode = MODE_SAFE;
    e->timeout = true;
    e->boot_ms = now;
    e->last_fresh_ms = now - CMD_TIMEOUT_MS - 1u;    /* démarre en timeout */
    e->v_nominal = (uint8_t)V_NOMINAL_V;
    e->v_min = (V_NOMINAL_V != 0) ? V_MIN_RATIO * (float)V_NOMINAL_V : V_MIN_FLOOR_V;
    hw_outputs_apply(0u, false);                      /* 595 à 0, OE inactif */
}

static void on_cmd(Ecu *e, const uint8_t d[8], uint32_t now) {
    uint8_t seq = d[6];
    if (e->seq_known) {
        uint8_t gap = (uint8_t)(seq - e->last_seq);
        if (gap == 0u) {
            return;                                   /* donnée figée : ne réarme pas le timeout */
        }
        if (gap > SEQ_MAX_GAP) {
            e->events |= F_SEQ_ERROR;
        }
    }
    e->last_seq = seq;
    e->seq_known = true;
    e->last_fresh_ms = now;
    e->rx_ok++;

    uint32_t req = (uint32_t)d[0] | ((uint32_t)d[1] << 8) | ((uint32_t)d[2] << 16);
    if (e->mode == MODE_SAFE && ++e->arm_count >= CMD_ARM_FRAMES) {
        e->mode = MODE_RUN;
    }
    e->outputs24 = (e->mode == MODE_RUN) ? req : 0u;
}

/* Le mode découle des verrous, dans cet ordre de priorité : ESTOP > FAULT > SAFE/RUN.
 * Un défaut qui apparaît ou disparaît ne peut donc jamais masquer un ESTOP verrouillé. */
static void update_mode(Ecu *e) {
    if (e->estop_latched) {
        e->mode = MODE_ESTOP;
    } else if (e->fault_latched) {
        e->mode = MODE_FAULT;
    } else if (e->mode == MODE_ESTOP || e->mode == MODE_FAULT) {
        e->mode = MODE_SAFE;                          /* 3 commandes fraîches pour revenir en RUN */
        e->arm_count = 0u;
    }
    if (e->mode != MODE_RUN) {
        e->outputs24 = 0u;
    }
}

static void on_safety(Ecu *e, const uint8_t d[8]) {
    if (d[0] == SAFETY_STOP) {
        e->estop_latched = true;
        hw_outputs_apply(0u, false);                  /* coupure immédiate, sans attendre le tick */
    } else if (d[0] == SAFETY_RELEASE && (d[1] & (1u << e->ecu_id))) {
        e->estop_latched = false;
        if (!e->hw_fault) {
            e->fault_latched = false;                 /* un défaut encore présent reste verrouillé */
        }
    }
    update_mode(e);
}

/* Boucle principale : pour chaque trame retirée de la file remplie par l'IRQ FDCAN */
void ecu_on_frame(Ecu *e, uint16_t id, uint8_t dlc, const uint8_t d[8], uint32_t now) {
    bool mine = (id == CAN_ID_SAFETY) || (id == CAN_ID_CMD_BASE + e->ecu_id);
    if (!mine) {
        return;                                       /* normalement déjà filtré par le FDCAN */
    }
    if (!frame_ok(id, dlc, d)) {
        e->rx_bad++;
        e->events |= F_SEQ_ERROR;
        return;
    }
    if (id == CAN_ID_SAFETY) {
        on_safety(e, d);
    } else {
        on_cmd(e, d, now);
    }
}

/* Détection 12 / 24 V : une seule fois, après le démarrage, sur une alimentation présente */
static void detect_supply(Ecu *e, const Meas *m, uint32_t now) {
    if (e->v_nominal != 0u || (uint32_t)(now - e->boot_ms) < 1000u || m->v_bus < V_MIN_FLOOR_V) {
        return;
    }
    e->v_nominal = (m->v_bus > V_AUTO_SPLIT_V) ? 24u : 12u;
    e->v_min = V_MIN_RATIO * (float)e->v_nominal;
}

/* Tension nominale retenue (12 ou 24), 0 si pas encore détectée */
uint8_t ecu_supply_nominal(const Ecu *e) {
    return e->v_nominal;
}

/* Boucle principale, toutes les 1 ms, après avoir vidé la file de trames */
void ecu_tick_1ms(Ecu *e, const Meas *m, uint32_t now) {
    detect_supply(e, m, now);
    e->timeout = (uint32_t)(now - e->last_fresh_ms) > CMD_TIMEOUT_MS;
    if (e->timeout) {
        e->arm_count = 0u;
        if (e->mode == MODE_RUN) {
            e->mode = MODE_SAFE;
        }
    }
    e->hw_fault = (m->i_bus > I_MAX_A) || (m->temp_c > T_MAX_C);
    if (e->hw_fault) {
        e->fault_latched = true;
    }
    update_mode(e);
    hw_outputs_apply(e->outputs24, e->mode == MODE_RUN);

    /* Appelée seulement si la boucle principale tourne : un firmware bloqué n'arrive jamais ici. */
    if (WD_DRIVES_NRST || !e->timeout) {
        hw_wd_kick();
    }
}

static uint16_t to_u16(float x) {
    if (x <= 0.0f) {
        return 0u;
    }
    if (x >= 65535.0f) {
        return 65535u;
    }
    return (uint16_t)(x + 0.5f);
}

static uint8_t status_flags(const Ecu *e, const Meas *m, uint32_t now) {
    uint8_t f = e->events;
    if (e->timeout)                           { f |= F_CMD_TIMEOUT; }
    if (e->estop_latched)                     { f |= F_ESTOP; }
    if (!m->oe_ok)                            { f |= F_WD_OE; }
    if (m->i_bus > I_MAX_A)                   { f |= F_OVERCURRENT; }
    if (m->temp_c > T_MAX_C)                  { f |= F_OVERTEMP; }
    if (!m->pg_5v || m->v_bus < e->v_min)     { f |= F_POWER_LOW; }
    if ((uint32_t)(now - e->boot_ms) < 1000u) { f |= F_BOOT; }
    return f;
}

/* Vrai quand il faut envoyer 0x200 + n : toutes les 100 ms, ou plus tôt (au plus 1 / 10 ms)
 * si les flags ont changé. Un F_SEQ_ERROR isolé part donc dans les 10 ms. */
bool ecu_status_due(const Ecu *e, const Meas *m, uint32_t now) {
    uint32_t age = (uint32_t)(now - e->last_status_ms);
    if (age >= STATUS_PERIOD_MS) {
        return true;
    }
    return (age >= STATUS_MIN_GAP_MS) && (status_flags(e, m, now) != e->last_flags);
}

/* À appeler seulement quand la trame part vraiment dans la file d'émission FDCAN :
 * c'est cet appel qui consomme e->events. File pleine : ne pas l'appeler, réessayer. */
void ecu_build_status(Ecu *e, const Meas *m, uint32_t now, uint16_t *id, uint8_t d[8]) {
    uint16_t v = to_u16(m->v_bus * 100.0f);           /* 10 mV */
    uint16_t i = to_u16(m->i_bus * 100.0f);           /* 10 mA */
    int16_t  t = (int16_t)(m->temp_c + 40);
    if (t < 0) {
        t = 0;
    }
    if (t > 255) {
        t = 255;
    }

    uint8_t f = status_flags(e, m, now);
    e->events = 0u;
    e->last_flags = status_flags(e, m, now);          /* référence sans les événements consommés */
    e->last_status_ms = now;

    *id  = (uint16_t)(CAN_ID_STATUS_BASE + e->ecu_id);
    d[0] = (uint8_t)v;
    d[1] = (uint8_t)(v >> 8);
    d[2] = (uint8_t)i;
    d[3] = (uint8_t)(i >> 8);
    d[4] = (uint8_t)t;
    d[5] = f;
    d[6] = e->last_seq;
    d[7] = (uint8_t)e->mode;
}

/* Toutes les 100 ms ; tec et rec lus dans le registre FDCAN_ECR */
void ecu_build_diag(const Ecu *e, uint8_t tec, uint8_t rec, uint16_t *id, uint8_t d[8]) {
    *id  = (uint16_t)(CAN_ID_DIAG_BASE + e->ecu_id);
    d[0] = (uint8_t)e->outputs24;
    d[1] = (uint8_t)(e->outputs24 >> 8);
    d[2] = (uint8_t)(e->outputs24 >> 16);
    d[3] = (uint8_t)e->rx_ok;
    d[4] = (uint8_t)(e->rx_ok >> 8);
    d[5] = e->rx_bad;
    d[6] = tec;
    d[7] = rec;
}
