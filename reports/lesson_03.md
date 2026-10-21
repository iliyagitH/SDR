# Занятие 3 (22 сентября). Библиотеки SoapySDR и libiio. Инициализация ADALM-Pluto и захват IQ-отсчётов

## Цель работы
Установить программный стек для работы с ADALM-Pluto из кода на C (`libiio`, `libad9361-iio`, `SoapySDR`, `SoapyPlutoSDR`), настроить потоковый приём и передачу IQ-отсчётов через `SoapySDR` и визуализировать захваченные данные.

## Установка библиотек
Для сборки проекта с поддержкой аппаратных меток времени использованы следующие библиотеки:

1. **SoapySDR (`soapy-sdr-0.8.1`):**
   ```bash
   sudo apt-get install python3-pip python3-setuptools cmake g++ libpython3-dev python3-numpy swig python3-matplotlib
   git clone --branch soapy-sdr-0.8.1 https://github.com/TelecomDep/SoapySDR.git
   cd SoapySDR && mkdir build && cd build
   cmake .. && make -j$(nproc)
   sudo make install && sudo ldconfig
   ```

2. **libiio (`v0.24`):**
   ```bash
   sudo apt-get install libxml2 libxml2-dev bison flex libcdk5-dev libusb-1.0-0-dev libaio-dev pkg-config libavahi-common-dev libavahi-client-dev
   git clone --branch v0.24 https://github.com/TelecomDep/libiio.git
   cd libiio && mkdir build && cd build
   cmake .. && make -j$(nproc)
   sudo make install
   ```

3. **libad9361-iio (`v0.3`):**
   ```bash
   git clone --branch v0.3 https://github.com/TelecomDep/libad9361-iio.git
   cd libad9361-iio && mkdir build && cd build
   cmake .. && make -j$(nproc)
   sudo make install && sudo ldconfig
   ```

4. **SoapyPlutoSDR (`sdr_gadget_timestamping`):**
   ```bash
   git clone --branch sdr_gadget_timestamping https://github.com/TelecomDep/SoapyPlutoSDR.git
   cd SoapyPlutoSDR && mkdir build && cd build
   cmake .. && make -j$(nproc)
   sudo make install && sudo ldconfig
   ```

## Программная реализация (`src/main.c`)
Реализован C-проект с конфигурацией сборки [CMakeLists.txt](../CMakeLists.txt) и программой [main.c](../src/main.c), поддерживающей запуск двух плат в ролях `tx` и `rx`:

* **Инициализация и параметры тракта:** устройство открывается через `SoapySDRDevice_make` с драйвером `plutosdr`, флагом `direct=1` и метками времени `timestamp_every=1920`. Частота дискретизации задаётся равной `1 МГц`, формат стримов — `SOAPY_SDR_CS16` (чередующиеся `int16_t` отсчёты I и Q).
* **Разнесение частот:** передатчик настроен на `800 МГц` (TX/RX), приёмник принимает на `800 МГц`, а свой передатчик уводит на `840 МГц`, чтобы его излучение не забивало собственный приёмный тракт.
* **Формат TX-буфера:** первые 12 слов `int16` (6 комплексных сэмплов) отводятся под служебный заголовок с маркерами `0xFFFF` и 64-битной меткой времени `tx_time` (на 4 мс вперёд относительно текущего `timeNs`). Полезная часть заполняется квадратурной синусоидой `10 кГц` (`I = A·cos`, `Q = A·sin`, `A = 2000`, масштабирование на 16 под 12-битный ЦАП).
* **Сброс мусора и запись:** перед основным циклом считываются и отбрасываются первые 128 RX-буферов, затем принятые и отправленные отсчёты сохраняются в `rxdata.pcm` и `txdata.pcm`.

## Анализ результатов
Для просмотра и сравнения сохранённых `.pcm`-файлов подготовлены Python-скрипты [graph.py](../scripts/graph.py) и [graph_compare.py](../scripts/graph_compare.py).

На графике принятого буфера отчётливо виден квадратурный пакет синусоидального сигнала (`I` и `Q` сдвинуты по фазе на 90°, амплитуда около `±1200` отсчётов АЦП при нулевом фоне в паузе).

![Принятый пакет IQ-отсчётов синусоидального сигнала](images/iq_sine_burst.jpg)

## Вывод
Базовая инициализация ADALM-Pluto через `SoapySDR`, передача по аппаратным меткам времени и захват IQ-отсчётов в бинарные `.pcm`-файлы успешно отработаны.
