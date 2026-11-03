// Полнодуплексная одновременная передача и приём тональных сигналов между двумя ADALM-Pluto.
// Аргумент задаёт частотный план и частоту тона платы:
//   ./pluto_sdr tx <uri>  -> TX 800 МГц (тон 10 кГц), RX 840 МГц (ожидается ~20 кГц)
//   ./pluto_sdr rx <uri>  -> TX 840 МГц (тон 20 кГц), RX 800 МГц (ожидается ~10 кГц)
// Запись ведётся непрерывно до Ctrl+C в файлы <режим>_sent.pcm и <режим>_recv.pcm.

#include <SoapySDR/Device.h>
#include <SoapySDR/Formats.h>
#include <complex.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define SAMPLE_RATE 1e6
#define AMPLITUDE   2000 // Максимум 12-битного ЦАП: 2047
#define PRINT_EVERY 250

#define TX_MODE_TX_FREQ 800e6
#define TX_MODE_RX_FREQ 840e6
#define TX_MODE_TONE    10e3

#define RX_MODE_TX_FREQ 840e6
#define RX_MODE_RX_FREQ 800e6
#define RX_MODE_TONE    20e3

#define RX_GAIN  30.0
#define TX_GAIN -40.0

static volatile sig_atomic_t running = 1;

static void on_sigint(int sig)
{
    (void)sig;
    running = 0;
    signal(SIGINT, SIG_DFL);
}

int main(int argc, char *argv[])
{
    if (argc < 3 || (strcmp(argv[1], "tx") != 0 && strcmp(argv[1], "rx") != 0))
    {
        printf("Использование:\n"
               "  %s tx <uri>  - TX 800 МГц (10 кГц) / RX 840 МГц\n"
               "  %s rx <uri>  - TX 840 МГц (20 кГц) / RX 800 МГц\n",
               argv[0], argv[0]);
        return EXIT_FAILURE;
    }

    int is_tx = (strcmp(argv[1], "tx") == 0);
    const char *mode = argv[1];
    const char *uri = argv[2];

    double tx_freq   = is_tx ? TX_MODE_TX_FREQ : RX_MODE_TX_FREQ;
    double rx_freq   = is_tx ? TX_MODE_RX_FREQ : RX_MODE_RX_FREQ;
    double my_tone   = is_tx ? TX_MODE_TONE    : RX_MODE_TONE;
    double peer_tone = is_tx ? RX_MODE_TONE    : TX_MODE_TONE;

    printf("Режим: %s, устройство: %s\n", mode, uri);
    printf("TX %.0f МГц (тон %.0f кГц), RX %.0f МГц (ожидаем %.0f кГц)\n",
           tx_freq / 1e6, my_tone / 1e3, rx_freq / 1e6, peer_tone / 1e3);
    signal(SIGINT, on_sigint);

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

    int16_t *tx_buff   = (int16_t *)malloc(2 * tx_mtu * sizeof(int16_t));
    int16_t *rx_buffer = (int16_t *)malloc(2 * rx_mtu * sizeof(int16_t));
    int16_t *sent_buff = (int16_t *)malloc(2 * tx_mtu * sizeof(int16_t));
    if (tx_buff == NULL || rx_buffer == NULL || sent_buff == NULL)
    {
        printf("Ошибка выделения памяти под буферы\n");
        free(tx_buff);
        free(rx_buffer);
        free(sent_buff);
        SoapySDRDevice_closeStream(sdr, rxStream);
        SoapySDRDevice_closeStream(sdr, txStream);
        SoapySDRDevice_unmake(sdr);
        return EXIT_FAILURE;
    }

    for (size_t i = 0; i < 2; i++)
    {
        tx_buff[i]      = (int16_t)0xffff;
        tx_buff[10 + i] = (int16_t)0xffff;
    }

    SoapySDRDevice_activateStream(sdr, rxStream, 0, 0, 0);
    SoapySDRDevice_activateStream(sdr, txStream, 0, 0, 0);

    const long timeoutUs = 400000;

    for (size_t buffers_read = 0; buffers_read < 128 && running;)
    {
        void *buffs[] = {rx_buffer};
        int flags = 0;
        long long timeNs = 0;
        int sr = SoapySDRDevice_readStream(sdr, rxStream, buffs, rx_mtu, &flags, &timeNs, timeoutUs);
        if (sr < 0)
            continue;
        buffers_read++;
    }

    char sent_name[64];
    char recv_name[64];
    snprintf(sent_name, sizeof(sent_name), "%s_sent.pcm", mode);
    snprintf(recv_name, sizeof(recv_name), "%s_recv.pcm", mode);

    FILE *sent_file = fopen(sent_name, "wb");
    FILE *recv_file = fopen(recv_name, "wb");
    if (sent_file == NULL || recv_file == NULL)
        printf("Предупреждение: не удалось открыть файлы %s / %s\n", sent_name, recv_name);

    long long last_time = 0;
    size_t sample_idx = 0;
    int peak = 0;
    double complex rot = 0.0 + 0.0 * I;

    printf("Полнодуплексный обмен запущен (Ctrl+C для остановки)...\n");

    for (size_t buffers_read = 0; running; buffers_read++)
    {
        void *rx_buffs[] = {rx_buffer};
        int flags = 0;
        long long timeNs = 0;

        int sr = SoapySDRDevice_readStream(sdr, rxStream, rx_buffs, rx_mtu, &flags, &timeNs, timeoutUs);
        if (sr < 0)
            continue;

        if (recv_file != NULL)
            fwrite(rx_buffer, 2 * sizeof(int16_t), (size_t)sr, recv_file);

        for (int i = 0; i < 2 * sr; i++)
        {
            int val = abs(rx_buffer[i]);
            if (val > peak)
                peak = val;
        }

        for (int i = 1; i < sr; i++)
        {
            double complex cur  = (double)rx_buffer[2 * i]       + (double)rx_buffer[2 * i + 1] * I;
            double complex prev = (double)rx_buffer[2 * (i - 1)] + (double)rx_buffer[2 * (i - 1) + 1] * I;
            rot += cur * conj(prev);
        }

        if (buffers_read % PRINT_EVERY == 0)
        {
            double f_khz = (cabs(rot) > 1e-12) ? (carg(rot) * SAMPLE_RATE / (2.0 * M_PI) / 1e3) : 0.0;
            printf("Buffer %zu | TimeDiff: %lld | RX пик: %4d / 2047 | Тон: %+.2f кГц (ждём ~%.0f кГц)%s\n",
                   buffers_read, timeNs - last_time, peak, f_khz, peer_tone / 1e3,
                   peak < 100 ? " - низкий уровень сигнала" : "");
            peak = 0;
            rot = 0.0 + 0.0 * I;
        }
        last_time = timeNs;

        long long tx_time = timeNs + 4000000LL;
        for (size_t i = 0; i < 8; i++)
        {
            uint8_t ts_byte = (uint8_t)((tx_time >> (i * 8)) & 0xff);
            tx_buff[2 + i] = (int16_t)((int32_t)ts_byte * 16);
        }

        for (size_t i = 12; i < 2 * tx_mtu; i += 2, sample_idx++)
        {
            double phase = 2.0 * M_PI * my_tone * (double)sample_idx / SAMPLE_RATE;
            int32_t i_val = (int32_t)(AMPLITUDE * cos(phase));
            int32_t q_val = (int32_t)(AMPLITUDE * sin(phase));
            tx_buff[i]     = (int16_t)(i_val * 16);
            tx_buff[i + 1] = (int16_t)(q_val * 16);
        }

        if (sent_file != NULL)
        {
            size_t cnt = 0;
            for (size_t i = 12; i < 2 * tx_mtu; i++)
                sent_buff[cnt++] = (int16_t)(tx_buff[i] / 16);
            fwrite(sent_buff, sizeof(int16_t), cnt, sent_file);
        }

        const void *tx_buffs[] = {tx_buff};
        int tx_flags = SOAPY_SDR_HAS_TIME;
        int st = SoapySDRDevice_writeStream(
            sdr, txStream, tx_buffs, tx_mtu, &tx_flags, tx_time, timeoutUs);
        if (st < 0 || (size_t)st != tx_mtu)
            printf("TX Failed: %d\n", st);
    }

    if (sent_file != NULL) fclose(sent_file);
    if (recv_file != NULL) fclose(recv_file);

    printf("\nОстановка... Записаны файлы %s и %s\n", sent_name, recv_name);

    SoapySDRDevice_deactivateStream(sdr, rxStream, 0, 0);
    SoapySDRDevice_deactivateStream(sdr, txStream, 0, 0);
    SoapySDRDevice_closeStream(sdr, rxStream);
    SoapySDRDevice_closeStream(sdr, txStream);
    SoapySDRDevice_unmake(sdr);

    free(tx_buff);
    free(rx_buffer);
    free(sent_buff);

    return EXIT_SUCCESS;
}
