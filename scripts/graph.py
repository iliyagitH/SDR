"""Визуализация временных отсчётов I/Q из бинарного .pcm файла."""

import argparse
import os
import sys
import numpy as np
import matplotlib.pyplot as plt


def main():
    parser = argparse.ArgumentParser(description="Отображение I/Q отсчётов из .pcm файла")
    parser.add_argument("pcm_path", nargs="?", default="rxdata.pcm", help="Путь к .pcm файлу")
    parser.add_argument("--start", type=int, default=75100, help="Начальный индекс отсчёта")
    parser.add_argument("--count", type=int, default=300, help="Количество отображаемых отсчётов")
    parser.add_argument("--no-show", action="store_true", help="Не открывать интерактивное окно")
    args = parser.parse_args()

    if not os.path.exists(args.pcm_path):
        print(f"Ошибка: файл '{args.pcm_path}' не найден", file=sys.stderr)
        sys.exit(1)

    raw = np.fromfile(args.pcm_path, dtype=np.int16)
    n_complex = len(raw) // 2
    if n_complex == 0:
        print(f"Ошибка: файл '{args.pcm_path}' не содержит I/Q данных", file=sys.stderr)
        sys.exit(1)

    iq = raw[: n_complex * 2]
    i_ch = iq[0::2]
    q_ch = iq[1::2]

    start = max(0, min(args.start, max(0, n_complex - 1)))
    end = min(n_complex, start + max(1, args.count))
    idx = np.arange(start, end)

    plt.figure(figsize=(10, 4))
    plt.plot(idx, i_ch[start:end], color="blue", label="I")
    plt.plot(idx, q_ch[start:end], color="red", label="Q")
    plt.title(f"Отсчёты I/Q ({os.path.basename(args.pcm_path)})")
    plt.xlabel("Номер отсчёта")
    plt.ylabel("Амплитуда (отсчёты АЦП)")
    plt.grid(True)
    plt.legend(loc="upper right")
    plt.tight_layout()

    if not args.no_show:
        plt.show()


if __name__ == "__main__":
    main()
