"""Прототип петли Костаса 2-го порядка для частотной и фазовой синхронизации QPSK."""

import argparse
import os
import sys
import numpy as np
import matplotlib.pyplot as plt

SAMPLE_RATE = 1e6
SPS = 10


def gardner_best_phase(filt, sps):
    """Поиск оптимальной фазы стробирования по переходу S-кривой Гарднера (+ -> -)."""
    n_sym = (len(filt) - sps - 1) // sps
    half = sps // 2
    x = np.real(filt)
    y = np.imag(filt)
    errs = []
    for tau in range(sps):
        vals = []
        for k in range(1, max(2, (len(filt) - sps - tau - 1) // sps)):
            p = (k - 1) * sps + tau
            m = (k - 1) * sps + half + tau
            c = k * sps + tau
            vals.append(x[m] * (x[p] - x[c]) + y[m] * (y[p] - y[c]))
        errs.append(float(np.mean(vals)) if vals else 0.0)

    best_tau = 0
    best_slope = -1.0
    for i in range(sps):
        j = (i + 1) % sps
        if errs[i] >= 0 and errs[j] < 0:
            slope = errs[i] - errs[j]
            if slope > best_slope:
                best_slope = slope
                best_tau = i if abs(errs[i]) <= abs(errs[j]) else j
    return best_tau


def costas_loop_qpsk(samples, fs_sym, alpha=0.132, beta=0.00932):
    """Нормированная петля Костаса 2-го порядка для QPSK-символов."""
    out = np.zeros(len(samples), dtype=np.complex128)
    freq_log = np.zeros(len(samples), dtype=np.float64)
    phase = 0.0
    freq = 0.0
    for i, s in enumerate(samples):
        y = s * np.exp(-1j * phase)
        out[i] = y
        mag = abs(y)
        if mag > 1e-6:
            re = np.real(y)
            im = np.imag(y)
            s_re = 1.0 if re >= 0 else -1.0
            s_im = 1.0 if im >= 0 else -1.0
            err = (s_re * im - s_im * re) / mag
        else:
            err = 0.0
        freq += beta * err
        phase += freq + alpha * err
        while phase >= 2.0 * np.pi:
            phase -= 2.0 * np.pi
        while phase < 0.0:
            phase += 2.0 * np.pi
        freq_log[i] = freq * fs_sym / (2.0 * np.pi)
    return out, freq_log


def main():
    parser = argparse.ArgumentParser(description="Прототип петли Костаса 2-го порядка (QPSK)")
    parser.add_argument(
        "pcm_path",
        nargs="?",
        default="recorded_data/QPSK/rx_recv.pcm",
        help="Путь к QPSK .pcm дампу",
    )
    parser.add_argument(
        "out_path",
        nargs="?",
        default="costas_loop_sim.png",
        help="Путь для сохранения графика",
    )
    parser.add_argument("--start", type=int, default=300000, help="Начальный отсчёт")
    parser.add_argument("--length", type=int, default=20000, help="Длина окна")
    parser.add_argument("--alpha", type=float, default=0.132, help="Пропорциональный коэффициент")
    parser.add_argument("--beta", type=float, default=0.00932, help="Интегральный коэффициент")
    parser.add_argument("--no-show", action="store_true", help="Не открывать интерактивное окно")
    args = parser.parse_args()

    if not os.path.exists(args.pcm_path):
        print(f"Ошибка: файл '{args.pcm_path}' не найден", file=sys.stderr)
        sys.exit(1)

    raw = np.fromfile(args.pcm_path, dtype=np.int16)
    n_complex = len(raw) // 2
    raw = raw[: n_complex * 2].astype(np.float64)
    rx = (raw[0::2] - np.mean(raw[0::2])) + 1j * (raw[1::2] - np.mean(raw[1::2]))

    start = min(args.start, max(0, len(rx) - args.length))
    seg = rx[start : start + args.length]

    # Согласованный фильтр
    h = np.ones(SPS, dtype=np.float64) / SPS
    filt = np.convolve(seg, h, mode="valid")

    tau = gardner_best_phase(filt, SPS)
    syms = filt[tau::SPS]

    # Оставляем только информационные символы (выше порога шума паузы)
    amp_thr = np.percentile(np.abs(syms), 25) * 0.5
    syms_active = syms[np.abs(syms) > max(amp_thr, 10.0)]

    # Петля Костаса 2-го порядка
    fs_sym = SAMPLE_RATE / SPS
    locked, freq_log = costas_loop_qpsk(syms_active, fs_sym, args.alpha, args.beta)

    # Показываем установившуюся часть созвездия (после первых 10% символов захвата)
    skip = min(len(locked) // 5, 150)
    steady = locked[skip:]
    est_cfo = float(np.median(freq_log[skip:]))

    print(
        f"Оптимальная фаза Гарднера: tau={tau}, символов={len(syms_active)}, "
        f"установившийся сдвиг Костаса={est_cfo:+.1f} Гц"
    )

    lim = float(np.percentile(np.abs(steady), 99) * 1.25)
    lim = max(lim, 100.0)

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(12.2, 5.2))
    fig.suptitle(
        f"Прототип петли Костаса 2-го порядка (QPSK, α={args.alpha}, β={args.beta})",
        fontsize=12.5,
        fontweight="bold",
    )

    ax1.scatter(np.real(syms_active), np.imag(syms_active), s=10, color="#90a4ae", alpha=0.35, label="До петли Костаса")
    ax1.scatter(np.real(steady), np.imag(steady), s=14, color="#00695c", alpha=0.75, label="После захвата")
    ax1.axhline(0, color="#555555", linewidth=0.8, linestyle="--")
    ax1.axvline(0, color="#555555", linewidth=0.8, linestyle="--")
    ax1.set_xlim(-lim, lim)
    ax1.set_ylim(-lim, lim)
    ax1.set_aspect("equal", adjustable="box")
    ax1.set_title("Созвездие QPSK до и после петли Костаса")
    ax1.set_xlabel("Синфазная составляющая I (Re)")
    ax1.set_ylabel("Квадратурная составляющая Q (Im)")
    ax1.grid(True, alpha=0.35)
    ax1.legend(loc="upper right", fontsize=8.5)

    ax2.plot(freq_log, color="#1565c0", linewidth=1.3, label="Оценка частоты (freq_log)")
    ax2.axhline(est_cfo, color="#d84315", linewidth=1.2, linestyle="--", label=f"Медиана: {est_cfo:+.0f} Гц")
    ax2.set_title("Сходимость оценки частотного сдвига")
    ax2.set_xlabel("Номер символа")
    ax2.set_ylabel("Частотный сдвиг, Гц")
    ax2.grid(True, alpha=0.35)
    ax2.legend(loc="best", fontsize=8.5)

    plt.tight_layout(rect=[0, 0, 1, 0.93])
    out_dir = os.path.dirname(os.path.abspath(args.out_path))
    if out_dir:
        os.makedirs(out_dir, exist_ok=True)
    plt.savefig(args.out_path, dpi=150)
    print(f"График сохранён в {args.out_path}")

    if not args.no_show:
        plt.show()


if __name__ == "__main__":
    main()
