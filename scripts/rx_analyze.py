"""Анализ принятого .pcm файла: поиск активного участка и усреднённый спектр Уэлча."""

import argparse
import os
import sys
import numpy as np
import matplotlib.pyplot as plt
from scipy import signal

SAMPLE_RATE = 1e6
BLOCK_SIZE = 1920


def main():
    parser = argparse.ArgumentParser(description="Спектральный и временной анализ принятого .pcm")
    parser.add_argument("pcm_path", nargs="?", default="rx_recv.pcm", help="Путь к .pcm файлу")
    parser.add_argument("--no-show", action="store_true", help="Не открывать интерактивное окно")
    args = parser.parse_args()

    if not os.path.exists(args.pcm_path):
        print(f"Ошибка: файл '{args.pcm_path}' не найден", file=sys.stderr)
        sys.exit(1)

    raw_data = np.fromfile(args.pcm_path, dtype=np.int16)
    n_complex = len(raw_data) // 2
    if n_complex == 0:
        print("Ошибка: файл пустой или не содержит I/Q данных", file=sys.stderr)
        sys.exit(1)

    raw_data = raw_data[: n_complex * 2]
    rx_i = raw_data[0::2].astype(np.float32)
    rx_q = raw_data[1::2].astype(np.float32)

    rx_i -= np.mean(rx_i)
    rx_q -= np.mean(rx_q)
    rx_complex = rx_i + 1j * rx_q
    num_samples = len(rx_complex)

    print(f"Файл: {args.pcm_path}")
    print(f"Загружено отсчётов: {num_samples} ({num_samples / SAMPLE_RATE:.2f} с)")

    nperseg = min(8192, num_samples)
    freqs, psd = signal.welch(
        rx_complex, fs=SAMPLE_RATE, nperseg=nperseg, return_onesided=False
    )
    freqs = np.fft.fftshift(freqs) / 1e3
    spectrum_db = 10.0 * np.log10(np.fft.fftshift(psd) + 1e-12)

    search_spectrum = spectrum_db.copy()
    search_spectrum[np.abs(freqs) < 1.0] = -9999.0
    peak_idx = int(np.argmax(search_spectrum))
    max_freq_khz = float(freqs[peak_idx])
    max_power_db = float(spectrum_db[peak_idx])
    noise_floor = float(np.median(spectrum_db))

    print(f"Шумовая полка (медиана): {noise_floor:.2f} дБ")
    print(
        f"Максимум спектра: {max_freq_khz:+.2f} кГц "
        f"(мощность: {max_power_db:.2f} дБ, SNR ~ {max_power_db - noise_floor:.1f} дБ)"
    )

    display_samples = min(400, num_samples)
    n_blocks = max(num_samples // BLOCK_SIZE, 1)
    power = np.array(
        [
            np.mean(np.abs(rx_complex[k * BLOCK_SIZE : (k + 1) * BLOCK_SIZE]) ** 2)
            for k in range(n_blocks)
        ]
    )
    best_block = int(np.argmax(power))
    start = best_block * BLOCK_SIZE + min(100, max(0, num_samples - display_samples))
    if start + display_samples > num_samples:
        start = max(num_samples - display_samples, 0)

    seg = slice(start, start + display_samples)
    peak_amp = float(np.max(np.abs(np.concatenate([rx_i[seg], rx_q[seg]]))))
    print(f"Активный участок: с {start / SAMPLE_RATE:.3f} с, пиковая амплитуда {peak_amp:.0f} / 2047")

    fig, (ax1, ax2) = plt.subplots(2, 1, figsize=(12, 8))

    t_ms = (np.arange(display_samples) / SAMPLE_RATE) * 1e3
    ax1.plot(t_ms, rx_i[seg], label="RX I (Cos)", color="blue")
    ax1.plot(t_ms, rx_q[seg], label="RX Q (Sin)", color="red")
    ax1.set_title(
        f"Принятый сигнал во времени ({display_samples} отсчётов с отметки {start / SAMPLE_RATE:.2f} с)"
    )
    ax1.set_xlabel("Время, мс")
    ax1.set_ylabel("Амплитуда")
    ax1.grid(True)
    ax1.legend(loc="upper right")

    ax2.plot(freqs, spectrum_db, color="darkred", label="Спектр (метод Уэлча)")
    ax2.axvline(
        x=max_freq_khz,
        color="green",
        linestyle="--",
        linewidth=2,
        label=f"Максимум амплитуды: {max_freq_khz:.1f} кГц",
    )
    ax2.set_title(
        f"Анализ спектра: пик на частоте {max_freq_khz:.1f} кГц (мощность {max_power_db:.1f} дБ)",
        color="darkgreen",
        fontweight="bold",
    )
    ax2.set_xlabel("Частота / отстройка, кГц")
    ax2.set_ylabel("Плотность мощности, дБ")
    ax2.grid(True)
    ax2.legend(loc="upper right")

    plt.tight_layout()
    png_name = os.path.splitext(os.path.basename(args.pcm_path))[0] + ".png"
    plt.savefig(png_name, dpi=150)
    print(f"График сохранён в {png_name}")
    if not args.no_show:
        plt.show()


if __name__ == "__main__":
    main()
