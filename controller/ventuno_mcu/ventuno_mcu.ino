/* ventuno_mcu.ino : maître CAN de la rampe, sur le MCU STM32H5 de l'Arduino VENTUNO Q.
 *
 * Sur le VENTUNO Q, les ports CAN-FD sont pilotés par le MCU, pas par Linux : il n'y a pas
 * d'interface can0 côté Linux. Ce programme tourne donc sur le MCU et :
 *   - envoie la commande de chaque ECU toutes les 10 ms (compteur de séquence + CRC-8) ;
 *   - met toutes les sorties à 0 si Linux (OWL) n'a rien envoyé depuis 200 ms ;
 *   - gère l'arrêt d'urgence (STOP répété toutes les 100 ms) et le réarmement ;
 *   - garde le dernier STATUS et le dernier DIAG de chaque ECU pour Linux.
 * Linux lui parle par le Bridge Arduino (RPC) : voir controller/boom_can.py.
 *
 * Bus utilisé : le port CAN-FD avec transceiver, sur le bornier à vis, en CAN classique
 * 500 kbit/s. Ce port a une terminaison intégrée : placer le VENTUNO Q en bout de bus.
 *
 * À CONFIRMER : l'API CAN ci-dessous suit la bibliothèque Arduino_CAN (CanMsg, CAN.begin,
 * CAN.write, CAN.available, CAN.read), comme sur l'UNO R4. Vérifier qu'elle est disponible
 * pour le VENTUNO Q dans le cœur Arduino Zephyr installé ; sinon, ne réécrire que les trois
 * fonctions can_port_*() avec l'API CAN de Zephyr.
 */
#include <Arduino_RouterBridge.h>
#include <Arduino_CAN.h>

static const uint8_t  N_ECU            = 3;
static const uint16_t ID_SAFETY        = 0x001;
static const uint16_t ID_CMD           = 0x100;
static const uint16_t ID_STATUS        = 0x200;
static const uint16_t ID_DIAG          = 0x210;
static const uint32_t CMD_PERIOD_MS    = 10;
static const uint32_t VISION_TIMEOUT_MS = 200;   /* sorties à 0 si Linux ne met plus à jour */
static const uint32_t ESTOP_REPEAT_MS  = 100;
static const uint8_t  SAFETY_STOP      = 0x01;
static const uint8_t  SAFETY_RELEASE   = 0x5A;

static uint32_t req_outputs[N_ECU];   /* dernier masque demandé par Linux */
static uint32_t last_vision_ms;
static bool     vision_seen;
static bool     estop_active;
static uint32_t last_estop_ms;
static uint32_t next_cmd_ms;
static uint8_t  seq;

static uint8_t  status_raw[N_ECU][8];
static uint8_t  diag_raw[N_ECU][8];
static uint32_t status_ms[N_ECU];
static bool     status_seen[N_ECU];
static bool     diag_seen[N_ECU];

/* ---------- Couche CAN (seul endroit qui dépend de la bibliothèque) ---------- */

static bool can_port_begin() {
    return CAN.begin(CanBitRate::BR_500k);
}

static void can_port_send(uint16_t id, const uint8_t d[8]) {
    CanMsg msg(CanStandardId(id), 8, d);
    CAN.write(msg);
}

/* Vrai si une trame standard de 8 octets a été lue */
static bool can_port_receive(uint16_t *id, uint8_t d[8]) {
    while (CAN.available()) {
        CanMsg msg = CAN.read();
        if (!msg.isStandardId() || msg.data_length != 8) {
            continue;
        }
        *id = (uint16_t)msg.getStandardId();
        memcpy(d, msg.data, 8);
        return true;
    }
    return false;
}

/* ---------- Protocole CAN v2 ---------- */

/* CRC-8 SAE J1850 (poly 0x1D, init 0xFF, XOR final 0xFF) sur l'ID (2 octets LE) + 7 octets */
static uint8_t crc8_j1850(uint16_t id, const uint8_t *d, uint8_t n) {
    uint8_t crc = 0xFF;
    for (uint8_t k = 0; k < (uint8_t)(n + 2); k++) {
        uint8_t b = (k == 0) ? (uint8_t)id : (k == 1) ? (uint8_t)(id >> 8) : d[k - 2];
        crc ^= b;
        for (uint8_t i = 0; i < 8; i++) {
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x1D) : (uint8_t)(crc << 1);
        }
    }
    return (uint8_t)(crc ^ 0xFF);
}

static void send_with_crc(uint16_t id, uint8_t d[8]) {
    d[7] = crc8_j1850(id, d, 7);
    can_port_send(id, d);
}

static void send_safety(uint8_t code, uint8_t mask) {
    uint8_t d[8] = {code, mask, 0, 0, 0, 0, 0, 0};
    send_with_crc(ID_SAFETY, d);
}

static void send_commands(uint32_t now) {
    bool stale = !vision_seen || (uint32_t)(now - last_vision_ms) > VISION_TIMEOUT_MS;
    bool blocked = stale || estop_active;
    seq++;
    for (uint8_t n = 0; n < N_ECU; n++) {
        uint32_t out = blocked ? 0u : (req_outputs[n] & 0xFFFFFFu);
        uint8_t d[8] = {(uint8_t)out, (uint8_t)(out >> 8), (uint8_t)(out >> 16), 0, 0, 0, seq, 0};
        send_with_crc((uint16_t)(ID_CMD + n), d);
    }
}

static void on_frame(uint16_t id, const uint8_t d[8], uint32_t now) {
    if (id >= ID_STATUS && id < ID_STATUS + N_ECU) {
        uint8_t n = (uint8_t)(id - ID_STATUS);
        memcpy(status_raw[n], d, 8);
        status_ms[n] = now;
        status_seen[n] = true;
    } else if (id >= ID_DIAG && id < ID_DIAG + N_ECU) {
        uint8_t n = (uint8_t)(id - ID_DIAG);
        memcpy(diag_raw[n], d, 8);
        diag_seen[n] = true;
    }
}

static uint64_t pack8(const uint8_t d[8]) {
    uint64_t v = 0;
    for (int8_t k = 7; k >= 0; k--) {
        v = (v << 8) | d[k];
    }
    return v;   /* octet 0 en poids faible */
}

/* ---------- Fonctions appelées depuis Linux par le Bridge ---------- */

/* Appelée à chaque image traitée par la vision */
void set_outputs(uint32_t m0, uint32_t m1, uint32_t m2) {
    req_outputs[0] = m0 & 0xFFFFFFu;
    req_outputs[1] = m1 & 0xFFFFFFu;
    req_outputs[2] = m2 & 0xFFFFFFu;
    last_vision_ms = millis();
    vision_seen = true;
}

/* Arrêt d'urgence : envoyé tout de suite, puis répété toutes les 100 ms */
bool estop() {
    for (uint8_t n = 0; n < N_ECU; n++) {
        req_outputs[n] = 0;
    }
    if (!estop_active) {
        estop_active = true;
        send_safety(SAFETY_STOP, 0);
        last_estop_ms = millis();
    }
    return true;
}

/* Réarmement : refusé (faux) tant qu'une voie est demandée */
bool release(uint8_t ecu_mask) {
    for (uint8_t n = 0; n < N_ECU; n++) {
        if (req_outputs[n] != 0) {
            return false;
        }
    }
    estop_active = false;
    send_safety(SAFETY_RELEASE, ecu_mask);
    return true;
}

/* Dernière trame STATUS / DIAG brute (8 octets, octet 0 en poids faible), 0 si jamais reçue */
uint64_t ecu_status(uint8_t n) { return (n < N_ECU && status_seen[n]) ? pack8(status_raw[n]) : 0; }
uint64_t ecu_diag(uint8_t n)   { return (n < N_ECU && diag_seen[n]) ? pack8(diag_raw[n]) : 0; }

/* Âge du dernier STATUS en ms, 0xFFFFFFFF si jamais reçu */
uint32_t ecu_age_ms(uint8_t n) {
    if (n >= N_ECU || !status_seen[n]) {
        return 0xFFFFFFFFu;
    }
    return (uint32_t)(millis() - status_ms[n]);
}

/* ---------- Arduino ---------- */

void setup() {
    can_port_begin();
    Bridge.begin();
    /* provide_safe : exécuté entre deux passages de loop(), jamais en même temps que lui */
    Bridge.provide_safe("set_outputs", set_outputs);
    Bridge.provide_safe("estop", estop);
    Bridge.provide_safe("release", release);
    Bridge.provide_safe("ecu_status", ecu_status);
    Bridge.provide_safe("ecu_diag", ecu_diag);
    Bridge.provide_safe("ecu_age_ms", ecu_age_ms);
    next_cmd_ms = millis();
}

/* loop() doit rester court : pas de delay(). Si loop() se bloque, le compteur de séquence
 * se fige et les ECU coupent leurs sorties en 50 ms. */
void loop() {
    uint32_t now = millis();
    uint16_t id;
    uint8_t d[8];
    while (can_port_receive(&id, d)) {
        on_frame(id, d, now);
    }
    if ((int32_t)(now - next_cmd_ms) >= 0) {
        next_cmd_ms += CMD_PERIOD_MS;
        if ((int32_t)(now - next_cmd_ms) >= 0) {
            next_cmd_ms = now + CMD_PERIOD_MS;          /* retard : on repart sans rattrapage */
        }
        send_commands(now);
    }
    if (estop_active && (uint32_t)(now - last_estop_ms) >= ESTOP_REPEAT_MS) {
        send_safety(SAFETY_STOP, 0);
        last_estop_ms = now;
    }
}
