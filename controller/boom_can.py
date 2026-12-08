"""Contrôleur de rampe côté Linux de l'Arduino VENTUNO Q : protocole CAN v2 vers 3 ECU24_CAN_MULTI.

Sur le VENTUNO Q, le CAN est piloté par le MCU STM32H5, pas par Linux. Ce module ne touche
donc pas au bus : il parle par le Bridge Arduino (RPC) au programme
controller/ventuno_mcu/ventuno_mcu.ino, qui envoie les trames toutes les 10 ms.

À lancer dans une application Arduino App Lab (module arduino.app_utils).
"""
import time

from arduino.app_utils import App, Bridge

N_ECU = 3
STATUS_TIMEOUT_S = 0.300   # ECU considéré absent
FLAG_NAMES = ("cmd_timeout", "estop", "wd_oe", "overcurrent",
              "overtemp", "power_low", "seq_error", "boot")
MODES = {0: "SAFE", 1: "RUN", 2: "ESTOP", 3: "FAULT"}
NEVER = 0xFFFFFFFF


def parse_status(data: bytes) -> dict:
    v = data[0] | data[1] << 8
    i = data[2] | data[3] << 8
    t, flags, seq_echo, mode = data[4], data[5], data[6], data[7]
    return {
        "voltage_v": v / 100, "current_a": i / 100, "temp_c": t - 40,
        "flags": {name: bool(flags >> bit & 1) for bit, name in enumerate(FLAG_NAMES)},
        "seq_echo": seq_echo, "mode": MODES.get(mode, f"?{mode}"),
    }


def parse_diag(data: bytes) -> dict:
    return {"outputs24": int.from_bytes(data[0:3], "little"),
            "rx_ok": data[3] | data[4] << 8, "rx_bad": data[5], "tec": data[6], "rec": data[7]}


class Boom:
    """Même interface que la version précédente ; le temps réel est assuré par le MCU."""

    # Appelé par la vision à chaque image traitée. Le MCU met tout à 0 sans appel pendant 200 ms.
    def set_outputs(self, masks24: list[int]) -> None:
        m = [x & 0xFFFFFF for x in masks24] + [0] * (N_ECU - len(masks24))
        Bridge.notify("set_outputs", m[0], m[1], m[2])

    def estop(self) -> None:
        """Arrêt d'urgence : envoyé tout de suite par le MCU, puis répété toutes les 100 ms."""
        Bridge.call("estop")

    def release(self, ecu_mask: int = 0b111) -> None:
        """Réarmement : refusé tant qu'une voie est demandée."""
        if not Bridge.call("release", ecu_mask & 0xFF):
            raise RuntimeError("Mettre toutes les voies à 0 avant de réarmer.")

    def snapshot(self) -> tuple[dict[int, dict], dict[int, dict]]:
        """Derniers statuts et diagnostics reçus par le MCU."""
        status, diag = {}, {}
        now = time.monotonic()
        for n in range(N_ECU):
            age_ms = Bridge.call("ecu_age_ms", n)
            if age_ms != NEVER:
                raw = int(Bridge.call("ecu_status", n)).to_bytes(8, "little")
                status[n] = {**parse_status(raw), "t": now - age_ms / 1000}
                raw = int(Bridge.call("ecu_diag", n)).to_bytes(8, "little")
                if any(raw):
                    diag[n] = parse_diag(raw)
        return status, diag

    def missing_ecus(self) -> list[int]:
        """ECU sans STATUS depuis plus de 300 ms (ou jamais vus)."""
        return [n for n in range(N_ECU)
                if Bridge.call("ecu_age_ms", n) > STATUS_TIMEOUT_S * 1000]

    def close(self) -> None:
        self.estop()


if __name__ == "__main__":
    boom = Boom()

    def loop():
        boom.set_outputs([1 << 0, 1 << 0, 0])   # voie 1 de l'ECU 0 et de l'ECU 1
        status, _diag = boom.snapshot()
        for n, st in sorted(status.items()):
            actifs = [k for k, v in st["flags"].items() if v]
            print(f"ECU {n} {st['mode']:5} {st['voltage_v']:5.2f} V "
                  f"{st['current_a']:5.2f} A {st['temp_c']:3} °C {actifs}")
        absents = boom.missing_ecus()
        if absents:
            print("ECU absents :", absents)
        time.sleep(0.1)

    try:
        App.run(user_loop=loop)
    finally:
        boom.close()
