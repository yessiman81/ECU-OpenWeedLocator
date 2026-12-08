"""Contrôleur de rampe : protocole CAN v2 vers 3 ECU24_CAN_MULTI.

Régler l'interface avant de lancer (python-can ne règle pas le débit en SocketCAN) :
    sudo ip link set can0 up type can bitrate 500000 sample-point 0.875 restart-ms 100
"""
import struct
import threading
import time

import can

N_ECU = 3
ID_SAFETY, ID_CMD, ID_STATUS, ID_DIAG = 0x001, 0x100, 0x200, 0x210
CMD_PERIOD_S = 0.010
VISION_TIMEOUT_S = 0.200   # sorties à 0 si la vision ne met plus à jour
STATUS_TIMEOUT_S = 0.300   # ECU considéré absent
SAFETY_STOP, SAFETY_RELEASE = 0x01, 0x5A
FLAG_NAMES = ("cmd_timeout", "estop", "wd_oe", "overcurrent",
              "overtemp", "power_low", "seq_error", "boot")
MODES = {0: "SAFE", 1: "RUN", 2: "ESTOP", 3: "FAULT"}


def crc8_j1850(can_id: int, payload: bytes) -> int:
    crc = 0xFF
    for b in bytes((can_id & 0xFF, can_id >> 8)) + payload:
        crc ^= b
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1D) & 0xFF if crc & 0x80 else (crc << 1) & 0xFF
    return crc ^ 0xFF


def make_frame(can_id: int, payload7: bytes) -> can.Message:
    data = payload7 + bytes([crc8_j1850(can_id, payload7)])
    return can.Message(arbitration_id=can_id, data=data, is_extended_id=False)


def cmd_frame(ecu: int, outputs24: int, seq: int) -> can.Message:
    payload = (outputs24 & 0xFFFFFF).to_bytes(3, "little") + bytes([0, 0, 0, seq & 0xFF])
    return make_frame(ID_CMD + ecu, payload)


def parse_status(msg: can.Message) -> dict:
    v, i, t, flags, seq_echo, mode = struct.unpack("<HHBBBB", msg.data)
    return {
        "voltage_v": v / 100, "current_a": i / 100, "temp_c": t - 40,
        "flags": {name: bool(flags >> bit & 1) for bit, name in enumerate(FLAG_NAMES)},
        "seq_echo": seq_echo, "mode": MODES.get(mode, f"?{mode}"),
    }


def parse_diag(msg: can.Message) -> dict:
    d = msg.data
    return {"outputs24": int.from_bytes(d[0:3], "little"),
            "rx_ok": d[3] | d[4] << 8, "rx_bad": d[5], "tec": d[6], "rec": d[7]}


class Boom:
    def __init__(self, channel: str = "can0", interface: str = "socketcan"):
        self.bus = can.Bus(channel=channel, interface=interface)
        self._lock = threading.Lock()
        self._outputs = [0] * N_ECU
        self._vision_t = 0.0
        self._seq = 0
        self._estop_task = None
        # Écrits par le fil du Notifier, lus par l'application : toujours sous _rx_lock.
        self._rx_lock = threading.Lock()
        self._status: dict[int, dict] = {}
        self._diag: dict[int, dict] = {}
        # Envoi cyclique par le noyau (BCM) : cadence de 10 ms sans gigue Python.
        self._cmd_tasks = [self.bus.send_periodic(cmd_frame(n, 0, 0), CMD_PERIOD_S)
                           for n in range(N_ECU)]
        self._notifier = can.Notifier(self.bus, [self._on_rx])
        self._running = True
        self._thread = threading.Thread(target=self._refresh_loop, daemon=True)
        self._thread.start()

    # Appelé par la vision à chaque image traitée
    def set_outputs(self, masks24: list[int]) -> None:
        with self._lock:
            self._outputs = [m & 0xFFFFFF for m in masks24]
            self._vision_t = time.monotonic()

    # Fait avancer le compteur toutes les 10 ms. Si ce fil s'arrête,
    # le compteur se fige et les ECU coupent en 50 ms.
    def _refresh_loop(self) -> None:
        next_t = time.monotonic()
        while self._running:
            with self._lock:
                stale = time.monotonic() - self._vision_t > VISION_TIMEOUT_S
                blocked = stale or self._estop_task is not None
                outputs = [0] * N_ECU if blocked else list(self._outputs)
                self._seq = (self._seq + 1) & 0xFF
                seq = self._seq
            for n, task in enumerate(self._cmd_tasks):
                task.modify_data(cmd_frame(n, outputs[n], seq))
            next_t = max(next_t + CMD_PERIOD_S, time.monotonic())
            time.sleep(max(0.0, next_t - time.monotonic()))

    def estop(self) -> None:
        """Arrêt d'urgence : envoyé tout de suite, puis répété toutes les 100 ms."""
        with self._lock:
            self._outputs = [0] * N_ECU
            if self._estop_task is None:
                msg = make_frame(ID_SAFETY, bytes([SAFETY_STOP, 0, 0, 0, 0, 0, 0]))
                self.bus.send(msg)
                self._estop_task = self.bus.send_periodic(msg, 0.100)

    def release(self, ecu_mask: int = 0b111) -> None:
        """Réarmement : refusé tant qu'une voie est demandée."""
        with self._lock:
            if any(self._outputs):
                raise RuntimeError("Mettre toutes les voies à 0 avant de réarmer.")
            if self._estop_task is not None:
                self._estop_task.stop()
                self._estop_task = None
        self.bus.send(make_frame(ID_SAFETY, bytes([SAFETY_RELEASE, ecu_mask, 0, 0, 0, 0, 0])))

    def _on_rx(self, msg: can.Message) -> None:
        if msg.is_extended_id or msg.dlc != 8:
            return
        can_id = msg.arbitration_id
        if ID_STATUS <= can_id < ID_STATUS + N_ECU:
            st = {**parse_status(msg), "t": time.monotonic()}   # décodé hors verrou
            with self._rx_lock:
                self._status[can_id - ID_STATUS] = st
        elif ID_DIAG <= can_id < ID_DIAG + N_ECU:
            dg = parse_diag(msg)
            with self._rx_lock:
                self._diag[can_id - ID_DIAG] = dg

    def snapshot(self) -> tuple[dict[int, dict], dict[int, dict]]:
        """Copie cohérente des derniers statuts et diagnostics, sûre à lire depuis un autre fil."""
        with self._rx_lock:
            return dict(self._status), dict(self._diag)

    def missing_ecus(self) -> list[int]:
        status, _ = self.snapshot()
        now = time.monotonic()
        return [n for n in range(N_ECU)
                if now - status.get(n, {}).get("t", 0.0) > STATUS_TIMEOUT_S]

    def close(self) -> None:
        self.estop()
        self._running = False
        self._thread.join(timeout=0.1)
        for task in self._cmd_tasks:
            task.stop()
        self._notifier.stop()
        self.bus.shutdown()


if __name__ == "__main__":
    boom = Boom("can0")
    try:
        while True:
            boom.set_outputs([1 << 0, 1 << 0, 0])   # voie 1 de l'ECU 0 et de l'ECU 1
            status, diag = boom.snapshot()
            for n, st in sorted(status.items()):
                actifs = [k for k, v in st["flags"].items() if v]
                print(f"ECU {n} {st['mode']:5} {st['voltage_v']:5.2f} V "
                      f"{st['current_a']:5.2f} A {st['temp_c']:3} °C {actifs}")
            absents = boom.missing_ecus()
            if absents:
                print("ECU absents :", absents)
            time.sleep(0.1)
    finally:
        boom.close()
