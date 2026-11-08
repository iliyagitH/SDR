"""Согласованная фильтрация и сравнение фаз стробирования (0..SPS-1) по записанному .pcm файлу."""

import argparse
import os
import sys
import numpy as np
import matplotlib.pyplot as plt

SAMPLE_RATE = 1e6
SPS = 10
BLOCK_SIZE = 1920


def main():
    parser = argparse.ArgumentParser(
        description="Построение созвездий для всех фаз стробирования после согласованного фильтра"
    )
    parser.add_argument(
        "pcm_path",
        nargs="?",
        default="recorded_data/BPSK/rx_recv.pcm",
        help="Путь к принятому .pcm файлу",
    )
    parser.add_argument(
        "out_path",
        nargs="?",
        default="matched_filter_phases.png",
        help="Путь для сохранения графика",
    )
    parser.add_argument("--no-show", action="store_true", help="Не открывать интерактивное окно")
    args = parser.parse_args()

    if not os.path.exists(args.pcm_path):
        print(f"Ошибка: файл '{args.pcm_path}' не найден", file=sys.stderr)
        sys.exit(1)

    raw = np.fromfile(args.pcm_path, dtype=np.int16)
    n_complex = len(raw) // 2
    if n_complex < SPS * 10:
        print("Ошибка: недостаточно I/Q данных для анализа", file=sys.stderr)
        sys.exit(1)

    raw = raw[: n_complex * 2].astype(np.float64)
    rx = (raw[0::2] - np.mean(raw[0::2])) + 1j * (raw[1::2] - np.mean(raw[1::2]))

    # Поиск активного участка с полезным сигналом
    n_blocks = max(len(rx) // BLOCK_SIZE, 1)
    power = np.array(
        [np.mean(np.abs(rx[k * BLOCK_SIZE : (k + 1) * BLOCK_SIZE]) ** 2) for k in range(n_blocks)]
    )
    start = int(np.argmax(power)) * BLOCK_SIZE
    window_len = min(20000, len(rx) - start)
    seg = rx[start : start + window_len]

    # Грубая оценка и компенсация сдвига частоты (CFO) через возведение в квадрат (для BPSK)
    n_fft = 1 << 18
    sq_spec = np.abs(np.fft.fft(seg ** 2, n_fft))
    f2 = float(np.fft.fftfreq(n_fft, 1.0 / SAMPLE_RATE)[int(np.argmax(sq_spec))])
    cfo = f2 / 2.0
    seg_comp = seg * np.exp(-2j * np.pi * cfo * np.arange(len(seg)) / SAMPLE_RATE)

    # Согласованная фильтрация прямоугольным импульсом длиной SPS (нормализация на SPS)
    h = np.ones(SPS, dtype=np.float64) / SPS
    matched = np.convolve(seg_comp, h, mode="valid")

    # Поворот на среднюю фазу символов для выравнивания вдоль оси I
    phi = float(np.angle(np.sum(matched ** 2)) / 2.0)
    matched *= np.exp(-1j * phi)

    # Оставляем участок с активными пакетами
    active = matched[: min(5000, len(matched))]
    max_lim = float(np.percentile(np.abs(active), 99.5) * 1.15)
    max_lim = max(max_lim, 1.0)

    fig, axes = plt.subplots(2, 5, figsize=(15, 6.2), sharex=True, sharey=True)
    fig.suptitle(
        f"Согласованный фильтр: выбор фазы стробирования (SPS={SPS}, CFO={cfo / 1e3:+.2f} кГц)",
        fontsize=13,
        fontweight="bold",
    )

    best_phase = 0
    best_score = -1.0

    for phase in range(SPS):
        ax = axes[phase // 5, phase % 5]
        pts = active[phase::SPS]

        # Оцениваем чёткость разделения символов: отношение среднего |Re| к разбросу вокруг кластеров
        re = np.real(pts)
        im = np.imag(pts)
        sig_pts = pts[np.abs(pts) > 0.3 * max_lim]
        if len(sig_pts) > 0:
            score = float(np.mean(np.abs(np.real(sig_pts))) / (np.std(np.abs(sig_pts)) + 1e-6))
            if score > best_score:
                best_score = score
                best_phase = phase

        ax.scatter(re, im, s=10, color="#00796b", alpha=0.55, edgecolors="none")
        ax.axhline(0, color="#555555", linewidth=0.7, linestyle="--")
        ax.axvline(0, color="#555555", linewidth=0.7, linestyle="--")
        ax.set_xlim(-max_lim, max_lim)
        ax.set_ylim(-max_lim, max_lim)
        ax.set_aspect("equal", adjustable="box")
        ax.grid(True, alpha=0.35)
        ax.set_title(f"Сдвиг фазы: {phase}", fontsize=10)
        if phase // 5 == 1:
            ax.set_xlabel("I")
        if phase % 5 == 0:
            ax.set_ylabel("Q")

    print(f"Оценка оптимальной фазы стробирования: {best_phase} (индекс резкости: {best_score:.2f})")

    plt.subplots_adjust(top=0.86, bottom=0.09, left=0.06, right=0.98, hspace=0.28, wspace=0.14)
    out_dir = os.path.dirname(os.path.abspath(args.out_path))
    if out_dir:
        os.makedirs(out_dir, exist_ok=True)
    plt.savefig(args.out_path, dpi=150)
    print(f"График сохранён в {args.out_path}")

    if not args.no_show:
        plt.show()


if __name__ == "__main__":
    main()
