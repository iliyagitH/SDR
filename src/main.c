// Полнодуплексная передача и приём BPSK/QPSK-сообщений между двумя ADALM-Pluto.
// Запуск:
//   ./pluto_sdr tx <uri> [текст] [bpsk|qpsk]  - TX 800 МГц / RX 840 МГц
//   ./pluto_sdr rx <uri> [текст] [bpsk|qpsk]  - TX 840 МГц / RX 800 МГц
// По умолчанию используются сообщения "Hello from TX" / "Hello from RX" и модуляция bpsk.

#include <SoapySDR/Device.h>
#include <SoapySDR/Formats.h>
#include <complex.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define SAMPLE_RATE 1e6
#define AMPLITUDE   2000 // Максимум 12-битного ЦАП: 2047
#define PRINT_EVERY 250

#define SPS         10   // Отсчётов на символ (100 ксимв/с при 1 МГц)
#define GAP_SYMBOLS 32   // Межкадровая пауза в символах

#define TX_MODE_TX_FREQ 800e6
#define TX_MODE_RX_FREQ 840e6
#define TX_MODE_MSG     "Hello from TX"

#define RX_MODE_TX_FREQ 840e6
#define RX_MODE_RX_FREQ 800e6
#define RX_MODE_MSG     "Hello from RX"

#define RX_GAIN  30.0
#define TX_GAIN -40.0

static volatile sig_atomic_t running = 1;

static void on_sigint(int sig)
{
    (void)sig;
    running = 0;
    signal(SIGINT, SIG_DFL);
}

// Генерация случайной битовой последовательности для тестовых прогонов
static void generate_random_bits(int *bits, size_t n_bits)
{
    srand((unsigned int)time(NULL));
    for (size_t i = 0; i < n_bits; i++)
        bits[i] = rand() % 2;
}

// Перевод ASCII-строки в массив бит (старший бит байта первым)
static size_t message_to_bits(const char *msg, int *bits)
{
    size_t len = strlen(msg);
    for (size_t c = 0; c < len; c++)
    {
        for (int b = 7; b >= 0; b--)
            bits[c * 8 + (size_t)(7 - b)] = ((unsigned char)msg[c] >> b) & 1;
    }
    return len * 8;
}

// BPSK: 1 бит -> комплексный символ (-1 + 0j для 0, +1 + 0j для 1)
static size_t modulate_bpsk(const int *bits, size_t n_bits, double complex *symbols)
{
    for (size_t i = 0; i < n_bits; i++)
    {
        double re = bits[i] ? 1.0 : -1.0;
        symbols[i] = re + 0.0 * I;
    }
    return n_bits;
}

// QPSK: 2 бита -> комплексный символ (+-1 +- 1j)
static size_t modulate_qpsk(const int *bits, size_t n_bits, double complex *symbols)
{
    size_t n_symbols = n_bits / 2;
    for (size_t i = 0; i < n_symbols; i++)
    {
        double re = bits[2 * i]     ? 1.0 : -1.0;
        double im = bits[2 * i + 1] ? 1.0 : -1.0;
        symbols[i] = re + im * I;
    }
    return n_symbols;
}

// Расширение символов нулями: между символами вставляется (sps - 1) нулевых отсчётов
static void upsample(const double complex *symbols, size_t n_symbols, int sps, double complex *out)
{
    size_t total = n_symbols * (size_t)sps;
    for (size_t i = 0; i < total; i++)
        out[i] = 0.0 + 0.0 * I;
    for (size_t i = 0; i < n_symbols; i++)
        out[i * (size_t)sps] = symbols[i];
}

// Дискретная свёртка комплексного сигнала x с вещественной импульсной характеристикой h
static void convolve(const double complex *x, size_t len_x, const double *h, size_t len_h, double complex *y)
{
    size_t len_y = len_x + len_h - 1;
    for (size_t n = 0; n < len_y; n++)
    {
        double complex acc = 0.0 + 0.0 * I;
        for (size_t k = 0; k < len_x; k++)
        {
            if (n >= k && (n - k) < len_h)
                acc += x[k] * h[n - k];
        }
        y[n] = acc;
    }
}

// Формирование baseband IQ-сигнала (пары int16 [I, Q]) с паузой из нулей в конце.
// В *out_msg_samples записывается длина полезной части, в *out_total_samples — полная длина с паузой.
static int16_t *build_tx_signal(const char *msg, int use_qpsk, size_t *out_msg_samples, size_t *out_total_samples)
{
    size_t msg_bytes = strlen(msg);
    size_t max_bits = msg_bytes * 8;
    if (max_bits == 0)
        return NULL;

    int *bits = (int *)malloc(max_bits * sizeof(int));
    double complex *symbols = (double complex *)malloc(max_bits * sizeof(double complex));
    if (bits == NULL || symbols == NULL)
    {
        free(bits);
        free(symbols);
        return NULL;
    }

    size_t n_bits = message_to_bits(msg, bits);
    (void)generate_random_bits;

    size_t n_symbols = use_qpsk
        ? modulate_qpsk(bits, n_bits, symbols)
        : modulate_bpsk(bits, n_bits, symbols);

    if (n_symbols == 0)
    {
        free(bits);
        free(symbols);
        return NULL;
    }

    size_t up_len = n_symbols * (size_t)SPS;
    size_t y_len  = up_len + (size_t)SPS - 1;
    double complex *up = (double complex *)malloc(up_len * sizeof(double complex));
    double complex *y  = (double complex *)malloc(y_len * sizeof(double complex));
    if (up == NULL || y == NULL)
    {
        free(bits);
        free(symbols);
        free(up);
        free(y);
        return NULL;
    }

    upsample(symbols, n_symbols, SPS, up);

    double h[SPS];
    for (int i = 0; i < SPS; i++)
        h[i] = 1.0;
    convolve(up, up_len, h, SPS, y);

    size_t gap = (size_t)GAP_SYMBOLS * (size_t)SPS;
    size_t total_samples = y_len + gap;
    int16_t *signal_out = (int16_t *)calloc(2 * total_samples, sizeof(int16_t));
    if (signal_out == NULL)
    {
        free(bits);
        free(symbols);
        free(up);
        free(y);
        return NULL;
    }

    for (size_t i = 0; i < y_len; i++)
    {
        signal_out[2 * i]     = (int16_t)(AMPLITUDE * creal(y[i]));
        signal_out[2 * i + 1] = (int16_t)(AMPLITUDE * cimag(y[i]));
    }

    printf("Модуляция: %s\n", use_qpsk ? "QPSK" : "BPSK");
    printf("Сообщение: \"%s\" (%zu байт, %zu бит, %zu символов)\nБиты: ",
           msg, msg_bytes, n_bits, n_symbols);
    for (size_t i = 0; i < n_bits; i++)
        printf("%d%s", bits[i], (i % 8 == 7) ? " " : "");
    printf("\n");
    printf("Длина сигнала: %zu отсчётов (%.2f мс), пауза %zu отсчётов\n",
           total_samples, (double)total_samples / SAMPLE_RATE * 1e3, gap);

    free(bits);
    free(symbols);
    free(up);
    free(y);

    *out_msg_samples = y_len;
    *out_total_samples = total_samples;
    return signal_out;
}

int main(int argc, char *argv[])
{
    if (argc < 3 || (strcmp(argv[1], "tx") != 0 && strcmp(argv[1], "rx") != 0))
    {
        printf("Использование:\n"
               "  %s tx <uri> [текст] [bpsk|qpsk]\n"
               "  %s rx <uri> [текст] [bpsk|qpsk]\n",
               argv[0], argv[0]);
        return EXIT_FAILURE;
    }

    int is_tx = (strcmp(argv[1], "tx") == 0);
    const char *mode = argv[1];
    const char *uri = argv[2];
    const char *msg = (argc >= 4) ? argv[3] : (is_tx ? TX_MODE_MSG : RX_MODE_MSG);
    if (strlen(msg) == 0)
    {
        printf("Ошибка: пустое сообщение\n");
        return EXIT_FAILURE;
    }

    int use_qpsk = 0;
    if (argc >= 5)
    {
        if (strcmp(argv[4], "qpsk") == 0 || strcmp(argv[4], "QPSK") == 0)
            use_qpsk = 1;
        else if (strcmp(argv[4], "bpsk") != 0 && strcmp(argv[4], "BPSK") != 0)
        {
            printf("Неизвестная модуляция '%s'. Используйте bpsk или qpsk.\n", argv[4]);
            return EXIT_FAILURE;
        }
    }

    double tx_freq = is_tx ? TX_MODE_TX_FREQ : RX_MODE_TX_FREQ;
    double rx_freq = is_tx ? TX_MODE_RX_FREQ : RX_MODE_RX_FREQ;

    printf("Режим: %s, устройство: %s\n", mode, uri);
    printf("TX %.0f МГц, RX %.0f МГц, %s, %d отсчётов/символ\n",
           tx_freq / 1e6, rx_freq / 1e6, use_qpsk ? "QPSK" : "BPSK", SPS);
    signal(SIGINT, on_sigint);

    size_t msg_len = 0;
    size_t sig_len = 0;
    int16_t *tx_signal = build_tx_signal(msg, use_qpsk, &msg_len, &sig_len);
    if (tx_signal == NULL)
    {
        printf("Ошибка формирования сигнала передачи\n");
        return EXIT_FAILURE;
    }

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
        free(tx_signal);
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
        free(tx_signal);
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
        free(tx_signal);
        return EXIT_FAILURE;
    }

    size_t rx_mtu = SoapySDRDevice_getStreamMTU(sdr, rxStream);
    size_t tx_mtu = SoapySDRDevice_getStreamMTU(sdr, txStream);
    printf("MTU - TX: %zu, RX: %zu\n", tx_mtu, rx_mtu);
    if (tx_mtu <= 6)
    {
        printf("Ошибка: некорректный размер MTU передатчика (%zu)\n", tx_mtu);
        SoapySDRDevice_closeStream(sdr, rxStream);
        SoapySDRDevice_closeStream(sdr, txStream);
        SoapySDRDevice_unmake(sdr);
        free(tx_signal);
        return EXIT_FAILURE;
    }

    size_t payload = tx_mtu - 6;
    int one_per_buffer = (sig_len <= payload);
    if (one_per_buffer)
        printf("Кадр (%zu отсчётов) целиком помещается в начале буфера (полезных %zu)\n",
               msg_len, payload);
    else
        printf("Внимание: кадр длиннее буфера (%zu > %zu), передача идёт по кругу через стыки буферов\n",
               sig_len, payload);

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
        free(tx_signal);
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

    long long last_time = 0;
    size_t sig_pos = 0;
    int peak = 0;
    double complex rot = 0.0 + 0.0 * I;

    printf("Обмен запущен (Ctrl+C для остановки)...\n");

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
            printf("Buffer %zu | TimeDiff: %lld | RX пик: %4d / 2047 | CFO ~%+.2f кГц%s\n",
                   buffers_read, timeNs - last_time, peak, f_khz,
                   peak < 20 ? " (низкий уровень)" : "");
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

        for (size_t i = 12, j = 0; i < 2 * tx_mtu; i += 2, j++)
        {
            int16_t v_i = 0;
            int16_t v_q = 0;

            if (one_per_buffer)
            {
                if (j < msg_len)
                {
                    v_i = tx_signal[2 * j];
                    v_q = tx_signal[2 * j + 1];
                }
            }
            else
            {
                v_i = tx_signal[2 * sig_pos];
                v_q = tx_signal[2 * sig_pos + 1];
                sig_pos = (sig_pos + 1) % sig_len;
            }

            tx_buff[i]     = (int16_t)((int32_t)v_i * 16);
            tx_buff[i + 1] = (int16_t)((int32_t)v_q * 16);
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
    free(tx_signal);

    return EXIT_SUCCESS;
}
