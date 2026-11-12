"""Расчёт и построение S-кривой детектора ошибки символьной синхронизации Гарднера."""

import argparse
import os
import sys
import numpy as np
import matplotlib.pyplot as plt

SPS = 10
BLOCK_SIZE = 1920


def gardner_ted_mean(sig, sps, tau):
    """Средняя ошибка Гарднера для заданного фазового сдвига tau (0..sps-1)."""
    n_sym = (len(sig) - sps - tau - 1) // sps
    if n_sym < 2:
        return 0.0
    x = np.real(sig)
    y = np.imag(sig)
    errs = []
    half = sps // 2
    for k in range(1, n_sym):
        prev_i = (k - 1) * sps + tau
        mid_i = (k - 1) * sps + half + tau
        curr_i = k * sps + tau
        e = x[mid_i] * (x[prev_i] - x[curr_i]) + y[mid_i] * (y[prev_i] - y[curr_i])
        errs.append(e)
    return float(np.mean(errs))


def main():
    parser = argparse.ArgumentParser(description="Построение S-кривой Гарднера по .pcm дампу")
    parser.add_argument(
        "pcm_path",
        nargs="?",
        default="recorded_data/QPSK/rx_recv.pcm",
        help="Путь к .pcm файлу",
    )
    parser.add_argument(
        "out_path",
        nargs="?",
        default="gardner_scurve.png",
        help="Путь для сохранения графика",
    )
    parser.add_argument("--start", type=int, default=300000, help="Начальный отсчёт окна")
    parser.add_argument("--length", type=int, default=15000, help="Длина окна анализа")
    parser.add_argument("--no-show", action="store_true", help="Не открывать интерактивное окно")
    args = parser.parse_args()

    if not os.path.exists(args.pcm_path):
        print(f"Ошибка: файл '{args.pcm_path}' не найден", file=sys.stderr)
        sys.exit(1)

    raw = np.fromfile(args.pcm_path, dtype=np.int16)
    n_complex = len(raw) // 2
    if n_complex < SPS * 20:
        print("Ошибка: недостаточно данных для расчёта", file=sys.stderr)
        sys.exit(1)

    raw = raw[: n_complex * 2].astype(np.float64)
    rx = (raw[0::2] - np.mean(raw[0::2])) + 1j * (raw[1::2] - np.mean(raw[1::2]))

    start = args.start
    if start + args.length > len(rx):
        n_blocks = max(len(rx) // BLOCK_SIZE, 1)
        power = np.array(
            [np.mean(np.abs(rx[k * BLOCK_SIZE : (k + 1) * BLOCK_SIZE]) ** 2) for k in range(n_blocks)]
        )
        start = int(np.argmax(power)) * BLOCK_SIZE

    seg = rx[start : min(len(rx), start + args.length)]

    # Согласованный фильтр (прямоугольное окно длиной SPS, без нормировки для наглядного масштаба)
    h = np.ones(SPS, dtype=np.float64)
    filt = np.convolve(seg, h, mode="valid")

    phases = np.arange(SPS)
    errors = np.array([gardner_ted_mean(filt, SPS, int(tau)) for tau in phases])

    # Поиск перехода через ноль с '+' на '-' (устойчивая точка синхронизации)
    opt_phase = None
    best_slope = -1.0
    for i in range(SPS):
        j = (i + 1) % SPS
        if errors[i] >= 0 and errors[j] < 0:
            slope = errors[i] - errors[j]
            if slope > best_slope:
                best_slope = slope
                opt_phase = i if abs(errors[i]) <= abs(errors[j]) else j

    if opt_phase is None:
        opt_phase = int(np.argmin(np.abs(errors)))

    print(f"Файл: {args.pcm_path} (окно [{start}..{start + len(seg)}])")
    for p, e in zip(phases, errors):
        print(f"  tau = {p}: e = {e:+.1f}")
    print(f"Оптимальная фаза стробирования (переход + -> -): tau = {opt_phase}")

    plt.figure(figsize=(8.8, 4.8))
    plt.axhline(0, color="#444444", linewidth=1.0, linestyle="--", label="Нулевой уровень")
    plt.plot(phases, errors, color="#00695c", linewidth=2.2, marker="o", markersize=7, label="Средняя ошибка Гарднера e(τ)")
    plt.scatter([opt_phase], [errors[opt_phase]], color="#d84315", s=110, zorder=5, label=f"Выбранная фаза: τ = {opt_phase}")

    plt.xticks(phases)
    plt.title(f"S-кривая детектора ошибки Гарднера ({os.path.basename(args.pcm_path)}, SPS={SPS})", fontsize=12, fontweight="bold")
    plt.xlabel("Фаза стробирования τ (сдвиг отсчёта)")
    plt.ylabel("Средняя ошибка e(τ)")
    plt.grid(True, alpha=0.35)
    plt.legend(loc="best")
    plt.tight_layout()

    out_dir = os.path.dirname(os.path.abspath(args.out_path))
    if out_dir:
        os.makedirs(out_dir, exist_ok=True)
    plt.savefig(args.out_path, dpi=150)
    print(f"График сохранён в {args.out_path}")

    if not args.no_show:
        plt.show()


if __name__ == "__main__":
    main()
