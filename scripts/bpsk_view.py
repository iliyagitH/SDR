"""Анализ и декодирование BPSK-передачи из записанных .pcm файлов."""

import argparse
import os
import sys
import numpy as np
import matplotlib.pyplot as plt
from scipy import signal

SAMPLE_RATE = 1e6
SHOW_SAMPLES = 1500
BLOCK_SIZE = 1920
SPS = 10
EST_LEN = 50000


def read_iq(path):
    if not os.path.exists(path):
        print(f"Ошибка: файл '{path}' не найден", file=sys.stderr)
        sys.exit(1)
    raw = np.fromfile(path, dtype=np.int16)
    n_complex = len(raw) // 2
    if n_complex == 0:
        print(f"Ошибка: файл '{path}' пустой", file=sys.stderr)
        sys.exit(1)
    raw = raw[: n_complex * 2].astype(np.float32)
    return raw[0::2], raw[1::2]


def main():
    parser = argparse.ArgumentParser(description="Просмотр и декодирование BPSK из .pcm")
    parser.add_argument("sent_file", nargs="?", default="tx_sent.pcm", help="Файл передатчика")
    parser.add_argument("recv_file", nargs="?", default="rx_recv.pcm", help="Файл приёмника")
    parser.add_argument("--no-show", action="store_true", help="Не открывать интерактивное окно")
    args = parser.parse_args()

    tx_i, tx_q = read_iq(args.sent_file)
    rx_i, rx_q = read_iq(args.recv_file)

    rx_i -= np.mean(rx_i)
    rx_q -= np.mean(rx_q)
    rx = rx_i + 1j * rx_q

    show = min(SHOW_SAMPLES, len(rx), len(tx_i))
    n_blocks = max(len(rx) // BLOCK_SIZE, 1)
    power = [np.mean(np.abs(rx[k * BLOCK_SIZE : (k + 1) * BLOCK_SIZE]) ** 2) for k in range(n_blocks)]
    start = int(np.argmax(power)) * BLOCK_SIZE
    start = min(start, max(len(rx) - show, 0))
    seg = slice(start, start + show)

    peak = float(np.max(np.abs(np.concatenate([rx_i[seg], rx_q[seg]]))))
    print(
        f"Принято {len(rx)} отсчётов ({len(rx) / SAMPLE_RATE:.2f} с), "
        f"активный участок с {start / SAMPLE_RATE:.3f} с, пик {peak:.0f} / 2047"
    )

    est_end = min(len(rx), start + EST_LEN)
    est = rx[start:est_end]
    n_fft = 1 << 20
    sq_spec = np.abs(np.fft.fft(est ** 2, n_fft))
    f2 = float(np.fft.fftfreq(n_fft, 1.0 / SAMPLE_RATE)[int(np.argmax(sq_spec))])
    cfo = f2 / 2.0

    n_all = np.arange(len(rx))
    rx_c = rx * np.exp(-2j * np.pi * cfo * n_all / SAMPLE_RATE)
    print(f"Оценка сдвига частоты (CFO): {cfo / 1e3:+.3f} кГц")

    win = slice(start, est_end)
    dc = np.mean(rx_c[win])
    img_rot = np.exp(-2j * np.pi * (-2.0 * cfo) * n_all / SAMPLE_RATE)
    img = np.mean(rx_c[win] * img_rot[win])
    rx_c = rx_c - dc - img * np.conj(img_rot)

    env = np.convolve(np.abs(rx_c), np.ones(SPS) / SPS, mode="same")
    level = np.percentile(env[win], 90)
    low = (env < 0.5 * level).astype(np.int8)
    edges = np.flatnonzero(np.diff(np.concatenate(([0], low, [0]))))
    low_runs = edges.reshape(-1, 2)
    long_gaps = [(int(g0), int(g1)) for g0, g1 in low_runs if g1 - g0 >= 20 * SPS]
    messages = [
        (long_gaps[k][1], long_gaps[k + 1][0])
        for k in range(len(long_gaps) - 1)
        if long_gaps[k][1] >= start
    ][:5]

    text = None
    first_phi = 0.0
    first_inv = 0
    for idx, (m0, m1) in enumerate(messages):
        n_sym = int(round((m1 - m0) / SPS))
        if n_sym < 8 or m0 + n_sym * SPS > len(rx_c):
            continue
        msg_seg = rx_c[m0 : m0 + n_sym * SPS]
        phi = float(np.angle(np.sum(msg_seg ** 2)) / 2.0)
        msg_seg = msg_seg * np.exp(-1j * phi)
        bits = (np.real(msg_seg[np.arange(n_sym) * SPS + SPS // 2]) > 0).astype(int)
        n_bytes = n_sym // 8
        if n_bytes == 0:
            continue

        best = None
        for inv in (0, 1):
            bb = bits ^ inv
            data = bytes(
                int("".join(map(str, bb[k * 8 : (k + 1) * 8])), 2) for k in range(n_bytes)
            )
            score = sum(32 <= c < 127 for c in data)
            if best is None or score > best[0]:
                best = (score, data, inv, bb)

        decoded = best[1].decode("ascii", errors="replace")
        print(f"Сообщение {idx + 1}: с {m0 / SAMPLE_RATE * 1e3:.2f} мс, {n_sym} симв., \"{decoded}\"")
        if text is None:
            text, first_phi, first_inv = decoded, phi, best[2]

    if text is None:
        print("Не удалось выделить полный кадр сообщения")
    else:
        rx_c = rx_c * np.exp(-1j * first_phi) * (-1 if first_inv else 1)

    nperseg = min(8192, len(rx))
    freqs, psd = signal.welch(rx, fs=SAMPLE_RATE, nperseg=nperseg, return_onesided=False)
    freqs = np.fft.fftshift(freqs) / 1e3
    psd_db = 10.0 * np.log10(np.fft.fftshift(psd) + 1e-12)

    t_ms = np.arange(show) / SAMPLE_RATE * 1e3
    base_name = os.path.splitext(os.path.basename(args.recv_file))[0]

    plt.figure(figsize=(10, 3))
    plt.plot(t_ms, tx_i[:show], color="blue", label="I")
    plt.plot(t_ms, tx_q[:show], color="red", label="Q")
    plt.title(f"Отправленный BPSK-сигнал ({os.path.basename(args.sent_file)})")
    plt.xlabel("Время, мс")
    plt.ylabel("Амплитуда")
    plt.grid(True)
    plt.legend(loc="upper right")
    plt.tight_layout()
    plt.savefig(f"{base_name}_sent.png", dpi=150)

    plt.figure(figsize=(10, 3))
    plt.plot(t_ms, rx_i[seg], color="blue", label="I")
    plt.plot(t_ms, rx_q[seg], color="red", label="Q")
    plt.plot(t_ms, np.abs(rx[seg]), color="gray", alpha=0.6, label="|I + jQ|")
    plt.title(f"Принятый сигнал ({os.path.basename(args.recv_file)})")
    plt.xlabel("Время, мс")
    plt.ylabel("Амплитуда")
    plt.grid(True)
    plt.legend(loc="upper right")
    plt.tight_layout()
    plt.savefig(f"{base_name}_recv.png", dpi=150)

    plt.figure(figsize=(10, 3))
    plt.plot(t_ms, np.real(rx_c[seg]), color="blue", label="I")
    plt.plot(t_ms, np.imag(rx_c[seg]), color="red", label="Q")
    plt.title(
        f"После компенсации CFO ({cfo / 1e3:+.2f} кГц) и фазы"
        + (f': "{text}"' if text else "")
    )
    plt.xlabel("Время, мс")
    plt.ylabel("Амплитуда")
    plt.grid(True)
    plt.legend(loc="upper right")
    plt.tight_layout()
    plt.savefig(f"{base_name}_compensated.png", dpi=150)

    plt.figure(figsize=(10, 4))
    plt.plot(freqs, psd_db, color="darkred")
    plt.title("Спектр принятого сигнала")
    plt.xlabel("Частота / отстройка, кГц")
    plt.ylabel("Мощность, дБ")
    plt.grid(True)
    plt.tight_layout()
    plt.savefig(f"{base_name}_spectrum.png", dpi=150)

    plt.figure(figsize=(6, 6))
    plt.scatter(np.real(rx_c[seg]), np.imag(rx_c[seg]), color="teal", alpha=0.6, s=14, label="I/Q (после CFO)")
    plt.title("I/Q Созвездие")
    plt.xlabel("I (Re)")
    plt.ylabel("Q (Im)")
    plt.axhline(0, color="black", linewidth=0.8, linestyle="--")
    plt.axvline(0, color="black", linewidth=0.8, linestyle="--")
    plt.axis("equal")
    plt.grid(True)
    plt.legend(loc="upper right")
    plt.tight_layout()
    plt.savefig(f"{base_name}_constellation.png", dpi=150)

    if not args.no_show:
        plt.show()


if __name__ == "__main__":
    main()
