"""Сравнение отправленного (txdata.pcm) и принятого (rxdata.pcm) I/Q сигналов."""

import argparse
import os
import sys
import numpy as np
import matplotlib.pyplot as plt

N_DISPLAY = 400
RX_START_DEFAULT = 50000
SAMPLE_RATE = 1e6
TONE_FREQ = 10e3
AMPLITUDE = 2000


def read_iq(path):
    raw = np.fromfile(path, dtype=np.int16)
    n_complex = len(raw) // 2
    if n_complex == 0:
        print(f"Ошибка: файл '{path}' пуст или повреждён", file=sys.stderr)
        sys.exit(1)
    raw = raw[: n_complex * 2]
    return raw[0::2], raw[1::2]


def main():
    parser = argparse.ArgumentParser(description="Сравнение отправленного и принятого I/Q сигнала")
    parser.add_argument("tx_file", nargs="?", default="txdata.pcm", help="Файл передатчика")
    parser.add_argument("rx_file", nargs="?", default="rxdata.pcm", help="Файл приёмника")
    parser.add_argument("--rx-start", type=int, default=RX_START_DEFAULT, help="Смещение по RX")
    parser.add_argument("--out", default="compare.png", help="Имя выходного PNG файла")
    parser.add_argument("--no-show", action="store_true", help="Не открывать интерактивное окно")
    args = parser.parse_args()

    if not os.path.exists(args.rx_file):
        print(f"Ошибка: файл '{args.rx_file}' не найден", file=sys.stderr)
        sys.exit(1)

    rx_i, rx_q = read_iq(args.rx_file)

    if os.path.exists(args.tx_file):
        tx_i, tx_q = read_iq(args.tx_file)
        tx_title = f"Отправленный сигнал ({os.path.basename(args.tx_file)})"
    else:
        n_gen = np.arange(N_DISPLAY)
        tx_i = AMPLITUDE * np.cos(2 * np.pi * TONE_FREQ * n_gen / SAMPLE_RATE)
        tx_q = AMPLITUDE * np.sin(2 * np.pi * TONE_FREQ * n_gen / SAMPLE_RATE)
        tx_title = "Отправленный сигнал (расчётная синусоида)"

    n = min(N_DISPLAY, len(tx_i), len(rx_i))
    rx_start = args.rx_start if args.rx_start + n <= len(rx_i) else 0
    t_ms = np.arange(n) / SAMPLE_RATE * 1e3

    fig, axs = plt.subplots(2, 1, figsize=(11, 7), layout="constrained")

    axs[0].plot(t_ms, tx_i[:n], color="blue", label="I")
    axs[0].plot(t_ms, tx_q[:n], color="red", label="Q")
    axs[0].set_title(tx_title)

    axs[1].plot(t_ms, rx_i[rx_start : rx_start + n], color="blue", label="I")
    axs[1].plot(t_ms, rx_q[rx_start : rx_start + n], color="red", label="Q")
    axs[1].set_title(f"Принятый сигнал ({os.path.basename(args.rx_file)})")

    for ax in axs:
        ax.set_xlabel("Время, мс")
        ax.set_ylabel("Амплитуда, отсчёты АЦП/ЦАП")
        ax.grid(True)
        ax.legend(loc="upper right")

    plt.savefig(args.out, dpi=150)
    if not args.no_show:
        plt.show()


if __name__ == "__main__":
    main()
