// Односторонняя передача комплексной синусоиды между двумя ADALM-Pluto по эфиру.
// Запуск в двух терминалах:
//   ./pluto_sdr tx [uri]  - передатчик (TX 800 МГц, RX 800 МГц), сохраняет txdata.pcm
//   ./pluto_sdr rx [uri]  - приёмник   (RX 800 МГц, TX 840 МГц), сохраняет rxdata.pcm
// Если uri не указан, используются значения TX_URI / RX_URI по умолчанию.

#include <SoapySDR/Device.h>
#include <SoapySDR/Formats.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define TX_URI "usb:1.4.5"
#define RX_URI "usb:1.5.5"

#define SAMPLE_RATE 1e6

// Частотный план: TX платы 1 и RX платы 2 настроены на 800 МГц,
// неактивный TX второй платы отведён на 840 МГц для исключения самопомехи.
#define TX_MODE_TX_FREQ 800e6
#define TX_MODE_RX_FREQ 800e6
#define RX_MODE_TX_FREQ 840e6
#define RX_MODE_RX_FREQ 800e6

#define RX_GAIN 30.0
#define TX_GAIN -40.0

#define TONE_FREQ 10e3
#define AMPLITUDE 2000 // Максимум 12-битного ЦАП: 2047

#define FLUSH_BUFFERS   128
#define TX_ITERATIONS   5000
#define TX_SAVE_BUFFERS 100
#define RX_ITERATIONS   100

// Заполнение буфера передачи отсчётами комплексной синусоиды (I = cos, Q = sin).
// Первые 12 слов int16 (6 комплексных сэмплов) отведены под служебный заголовок.
static void fill_sine(int16_t *tx_buff, size_t tx_mtu)
{
    static size_t sample_idx = 0;
    for (size_t i = 12; i < 2 * tx_mtu; i += 2, sample_idx++)
    {
        double phase = 2.0 * M_PI * TONE_FREQ * (double)sample_idx / SAMPLE_RATE;
        int32_t i_val = (int32_t)(AMPLITUDE * cos(phase));
        int32_t q_val = (int32_t)(AMPLITUDE * sin(phase));
        tx_buff[i]     = (int16_t)(i_val * 16); // Выравнивание 12 бит в старшие разряды int16
        tx_buff[i + 1] = (int16_t)(q_val * 16);
    }
}

int main(int argc, char *argv[])
{
    int is_tx = 0;
    if (argc >= 2 && strcmp(argv[1], "tx") == 0)
    {
        is_tx = 1;
    }
    else if (argc >= 2 && strcmp(argv[1], "rx") == 0)
    {
        is_tx = 0;
    }
    else
    {
        printf("Использование:\n"
               "  %s tx [uri]  - передатчик (по умолчанию %s)\n"
               "  %s rx [uri]  - приёмник (по умолчанию %s)\n",
               argv[0], TX_URI, argv[0], RX_URI);
        return EXIT_FAILURE;
    }

    const char *uri = (argc >= 3) ? argv[2] : (is_tx ? TX_URI : RX_URI);
    double tx_freq = is_tx ? TX_MODE_TX_FREQ : RX_MODE_TX_FREQ;
    double rx_freq = is_tx ? TX_MODE_RX_FREQ : RX_MODE_RX_FREQ;

    printf("Режим: %s, устройство: %s, TX %.0f МГц, RX %.0f МГц\n",
           is_tx ? "TX" : "RX", uri, tx_freq / 1e6, rx_freq / 1e6);

    SoapySDRKwargs args = {0};
    SoapySDRKwargs_set(&args, "driver", "plutosdr");
    SoapySDRKwargs_set(&args, "uri", uri);
    SoapySDRKwargs_set(&args, "direct", "1");
    SoapySDRKwargs_set(&args, "timestamp_every", "1920");
    SoapySDRKwargs_set(&args, "loopback", "0");
    SoapySDRDevice *sdr = SoapySDRDevice_make(&args);
    SoapySDRKwargs_clear(&args);

    if (sdr == NULL)
    {
        printf("SoapySDRDevice_make fail: %s\n", SoapySDRDevice_lastError());
        return EXIT_FAILURE;
    }

    if (SoapySDRDevice_setSampleRate(sdr, SOAPY_SDR_RX, 0, SAMPLE_RATE) != 0)
        printf("setSampleRate rx fail: %s\n", SoapySDRDevice_lastError());
    if (SoapySDRDevice_setFrequency(sdr, SOAPY_SDR_RX, 0, rx_freq, NULL) != 0)
        printf("setFrequency rx fail: %s\n", SoapySDRDevice_lastError());
    if (SoapySDRDevice_setSampleRate(sdr, SOAPY_SDR_TX, 0, SAMPLE_RATE) != 0)
        printf("setSampleRate tx fail: %s\n", SoapySDRDevice_lastError());
    if (SoapySDRDevice_setFrequency(sdr, SOAPY_SDR_TX, 0, tx_freq, NULL) != 0)
        printf("setFrequency tx fail: %s\n", SoapySDRDevice_lastError());

    size_t channels[] = {0};
    size_t channel_count = sizeof(channels) / sizeof(channels[0]);

    SoapySDRStream *rxStream = SoapySDRDevice_setupStream(
        sdr, SOAPY_SDR_RX, SOAPY_SDR_CS16, channels, channel_count, NULL);
    if (rxStream == NULL)
    {
        printf("setupStream rx fail: %s\n", SoapySDRDevice_lastError());
        SoapySDRDevice_unmake(sdr);
        return EXIT_FAILURE;
    }

    if (SoapySDRDevice_setGain(sdr, SOAPY_SDR_RX, channels[0], RX_GAIN) != 0)
        printf("setGain rx fail: %s\n", SoapySDRDevice_lastError());
    if (SoapySDRDevice_setGain(sdr, SOAPY_SDR_TX, channels[0], TX_GAIN) != 0)
        printf("setGain tx fail: %s\n", SoapySDRDevice_lastError());

    SoapySDRStream *txStream = SoapySDRDevice_setupStream(
        sdr, SOAPY_SDR_TX, SOAPY_SDR_CS16, channels, channel_count, NULL);
    if (txStream == NULL)
    {
        printf("setupStream tx fail: %s\n", SoapySDRDevice_lastError());
        SoapySDRDevice_closeStream(sdr, rxStream);
        SoapySDRDevice_unmake(sdr);
        return EXIT_FAILURE;
    }

    size_t rx_mtu = SoapySDRDevice_getStreamMTU(sdr, rxStream);
    size_t tx_mtu = SoapySDRDevice_getStreamMTU(sdr, txStream);
    printf("MTU - TX: %zu, RX: %zu\n", tx_mtu, rx_mtu);

    int16_t *tx_buff = (int16_t *)malloc(2 * tx_mtu * sizeof(int16_t));
    int16_t *rx_buffer = (int16_t *)malloc(2 * rx_mtu * sizeof(int16_t));
    if (tx_buff == NULL || rx_buffer == NULL)
    {
        printf("Ошибка выделения памяти под буферы\n");
        free(tx_buff);
        free(rx_buffer);
        SoapySDRDevice_closeStream(sdr, rxStream);
        SoapySDRDevice_closeStream(sdr, txStream);
        SoapySDRDevice_unmake(sdr);
        return EXIT_FAILURE;
    }

    // Фиксированные маркеры заголовка: FFFF FFFF [TS_0..7] FFFF FFFF
    for (size_t i = 0; i < 2; i++)
    {
        tx_buff[i]      = (int16_t)0xffff;
        tx_buff[10 + i] = (int16_t)0xffff;
    }

    SoapySDRDevice_activateStream(sdr, rxStream, 0, 0, 0);
    SoapySDRDevice_activateStream(sdr, txStream, 0, 0, 0);

    const long timeoutUs = 400000;

    // Сброс начальных буферов приёмника после запуска потока
    size_t flush_fails = 0;
    for (size_t buffers_read = 0; buffers_read < FLUSH_BUFFERS;)
    {
        void *buffs[] = {rx_buffer};
        int flags = 0;
        long long timeNs = 0;
        int sr = SoapySDRDevice_readStream(sdr, rxStream, buffs, rx_mtu, &flags, &timeNs, timeoutUs);
        if (sr < 0)
        {
            if (++flush_fails >= 20)
            {
                printf("Ошибка чтения при сбросе буферов (%d). Проверьте URI устройства.\n", sr);
                break;
            }
            continue;
        }
        buffers_read++;
    }

    const char *out_name = is_tx ? "txdata.pcm" : "rxdata.pcm";
    FILE *file = fopen(out_name, "wb");
    if (file == NULL)
        printf("Не удалось открыть файл %s для записи\n", out_name);

    size_t iteration_count = is_tx ? TX_ITERATIONS : RX_ITERATIONS;
    size_t fails = 0;
    size_t sent = 0;
    size_t total_rx = 0;
    long long last_time = 0;

    printf(is_tx ? "TX: передача тона %.0f Гц...\n" : "RX: приём отсчётов...\n", TONE_FREQ);

    for (size_t it = 0; it < iteration_count; it++)
    {
        void *rx_buffs[] = {rx_buffer};
        int flags = 0;
        long long timeNs = 0;
        int sr = SoapySDRDevice_readStream(sdr, rxStream, rx_buffs, rx_mtu, &flags, &timeNs, timeoutUs);
        if (sr < 0)
        {
            printf("readStream error: %d\n", sr);
            if (++fails >= 10)
            {
                printf("Превышено число ошибок чтения, остановка.\n");
                break;
            }
            continue;
        }

        if (!is_tx)
        {
            if (file != NULL)
                fwrite(rx_buffer, 2 * sizeof(int16_t), (size_t)sr, file);
            total_rx += (size_t)sr;
            if (it % 10 == 0)
                printf("Buffer %zu | Samples: %d | Time: %lld | Diff: %lld\n",
                       it, sr, timeNs, timeNs - last_time);
            last_time = timeNs;
            continue;
        }

        // Планируем передачу буфера на 4 мс вперёд относительно текущей метки времени RX
        long long tx_time = timeNs + 4000000LL;
        for (size_t i = 0; i < 8; i++)
        {
            uint8_t ts_byte = (uint8_t)((tx_time >> (i * 8)) & 0xff);
            tx_buff[2 + i] = (int16_t)((int32_t)ts_byte * 16);
        }

        fill_sine(tx_buff, tx_mtu);

        if (file != NULL && it < TX_SAVE_BUFFERS)
        {
            for (size_t i = 12; i < 2 * tx_mtu; i++)
            {
                int16_t v = (int16_t)(tx_buff[i] / 16);
                fwrite(&v, sizeof(int16_t), 1, file);
            }
        }

        const void *tx_buffs[] = {tx_buff};
        int tx_flags = SOAPY_SDR_HAS_TIME;
        int st = SoapySDRDevice_writeStream(
            sdr, txStream, tx_buffs, tx_mtu, &tx_flags, tx_time, timeoutUs);
        if (st < 0 || (size_t)st != tx_mtu)
            printf("TX Failed: %d\n", st);
        else
            sent++;

        if (it % 500 == 0)
            printf("TX: буфер %zu, время платы %lld\n", it, timeNs);
    }

    if (file != NULL)
        fclose(file);

    if (is_tx)
        printf("TX: отправлено буферов: %zu\n", sent);
    else
        printf("RX: записано сэмплов в %s: %zu\n", out_name, total_rx);

    SoapySDRDevice_deactivateStream(sdr, rxStream, 0, 0);
    SoapySDRDevice_deactivateStream(sdr, txStream, 0, 0);
    SoapySDRDevice_closeStream(sdr, rxStream);
    SoapySDRDevice_closeStream(sdr, txStream);
    SoapySDRDevice_unmake(sdr);

    free(tx_buff);
    free(rx_buffer);

    return EXIT_SUCCESS;
}
