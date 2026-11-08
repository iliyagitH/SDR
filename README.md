# SDR Lab Works (ADALM-Pluto)

Репозиторий с лабораторными работами, отчётами и программными реализациями приёмо-передающего тракта на базе программно-определяемого радио (SDR) **ADALM-Pluto**.

**Автор:** Луценко Илья Максимович, группа ИКС-431 (СибГУТИ, кафедра ТС и ВС)

---

## Возможности проекта
- **GNU Radio (`src/fm_receiver.grc`):** моделирование широкополосного FM-приёмника с фильтрацией, децимацией и контролем спектра в реальном времени.
- **Низкоуровневое управление SDR (`src/main.c`):** работа с двумя платами ADALM-Pluto через `SoapySDR` и `libiio`, аппаратные метки времени, полнодуплексный обмен на частотах `800 / 840 МГц`.
- **Цифровая модуляция (BPSK / QPSK):** преобразование ASCII-текста в биты, модуляция, `upsampling` (`SPS = 10`), формирующая свёртка, запись сырых I/Q-дампов в `.pcm`.
- **Анализ и DSP на Python (`scripts/`):** спектральная оценка методом Уэлча, оценка и компенсация сдвига частоты (CFO), декодирование BPSK, подбор фазы стробирования после согласованного фильтра.

---

## Структура репозитория
- `src/` — схема GNU Radio (`fm_receiver.grc`) и исходный код трансивера на C (`main.c`).
- `scripts/` — Python-скрипты для визуализации, спектрального анализа, декодирования BPSK и оценки фазы стробирования.
- `reports/` — отчёты по занятиям 1–9 и иллюстрации (`reports/images/`).
- `recorded_data/` — записанные в эфире `.pcm`-дампы (`BPSK/` и `QPSK/`).
- `third_party/` — внешние SDR-зависимости (`libiio`, `libad9361-iio`, `SoapySDR`, `SoapyPlutoSDR`), подключённые как Git submodules.

---

## Сборка и запуск

### 1. Инициализация зависимостей и сборка
```bash
git submodule update --init --recursive
mkdir build && cd build
cmake ..
make -j$(nproc)
```

### 2. Запуск полнодуплексного обмена BPSK / QPSK
```bash
# Плата 1 (TX 800 МГц, RX 840 МГц)
./pluto_sdr tx usb:1.7.5 "Hello from TX" bpsk

# Плата 2 (TX 840 МГц, RX 800 МГц)
./pluto_sdr rx usb:1.9.5 "Hello from RX" qpsk
```

### 3. Анализ записанных `.pcm`-дампов
```bash
python3 scripts/rx_analyze.py recorded_data/BPSK/rx_recv.pcm
python3 scripts/bpsk_view.py recorded_data/BPSK/tx_sent.pcm recorded_data/BPSK/rx_recv.pcm
python3 scripts/phase_sync_check.py recorded_data/BPSK/rx_recv.pcm
```
