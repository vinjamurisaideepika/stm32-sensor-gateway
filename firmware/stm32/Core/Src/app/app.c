/**
 * @file    app.c
 * @brief   Application logic: scheduling, sensor health, output and commands.
 *
 * Architecture (three layers):
 *
 *   +------------------------------------------------------------------+
 *   | Application  app.c (scheduler, health, console commands)         |
 *   |              telemetry / sensor_health / fixed_point  (pure C)   |
 *   +------------------------------------------------------------------+
 *   | Drivers      drv_adc_sensors  drv_vsensor_i2c  drv_vsensor_spi   |
 *   |              vsensor_codec / adc_math (pure C, host-tested)      |
 *   | Comms        uart_console (printf + command input)               |
 *   | Diagnostics  diag (reset cause, HardFault dump, IWDG, DWT)       |
 *   +------------------------------------------------------------------+
 *   | STM32 HAL + CubeMX init code (main.c)                            |
 *   +------------------------------------------------------------------+
 *
 * Interrupts used:
 *   TIM6 update (10 Hz)  -> sets a "tick" counter, the main loop does the work
 *   EXTI15_10 (B1, PC13) -> blue user button: cycle output format
 *   USART2 RX            -> pushes received bytes into a ring buffer
 * ISRs only set flags or copy a byte. All real work happens in app_loop().
 */
#include "app/app.h"
#include "app/diag.h"
#include "app/drv_adc_sensors.h"
#include "app/drv_vsensor_i2c.h"
#include "app/drv_vsensor_spi.h"
#include "app/fixed_point.h"
#include "app/sensor_health.h"
#include "app/telemetry.h"
#include "app/uart_console.h"
#include "main.h" /* CubeMX pin labels: LD2_Pin, B1_Pin, SPI2_CS_Pin ... */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

/* Handles created by CubeMX in main.c */
extern ADC_HandleTypeDef  hadc1;
extern I2C_HandleTypeDef  hi2c1;
extern SPI_HandleTypeDef  hspi2;
extern TIM_HandleTypeDef  htim6;
extern UART_HandleTypeDef huart2;

#define FW_VERSION         "1.1.0"
#define TICK_HZ            10u    /* TIM6 frequency                       */
#define RETRY_PERIOD_TICKS 20u    /* retry an offline sensor every 2 s    */
#define FAIL_THRESHOLD     3u     /* consecutive errors before OFFLINE    */
#define BUTTON_DEBOUNCE_MS 200u

/* I2C1 pins (PB8 = SCL, PB9 = SDA), needed for bus recovery. */
#define I2C1_PORT    GPIOB
#define I2C1_SCL_PIN GPIO_PIN_8
#define I2C1_SDA_PIN GPIO_PIN_9

/* ------------------------------------------------------------- state */
static volatile uint32_t s_ticks;          /* incremented by TIM6 ISR  */
static volatile bool     s_button_pressed; /* set by EXTI ISR          */

static uint32_t     s_last_tick_handled;
static uint32_t     s_sample_period_ticks = 10; /* 1 s by default   */
static uint32_t     s_ticks_since_sample;
static bool         s_streaming = true;
static tlm_format_t s_format    = TLM_TEXT;

static sensor_health_t s_adc, s_i2c, s_spi;

static adc_readings_t     s_adc_data;
static vsensor_i2c_data_t s_i2c_data;
static vsensor_spi_data_t s_spi_data;

/* Timing measured with the DWT cycle counter (microseconds). */
static uint32_t s_sample_us_last, s_sample_us_max;
static uint32_t s_output_us_last, s_output_us_max;

static char s_line_buf[TELEMETRY_LINE_MAX];

/* ---------------------------------------------------- small helpers */
static void print_centi(int32_t v)
{
    char tmp[16];
    (void)fp_format_centi(tmp, sizeof tmp, v);
    printf("%s", tmp);
}

static void report(sensor_health_t *h, HAL_StatusTypeDef st)
{
    switch (health_report(h, st == HAL_OK)) {
    case HEALTH_WENT_ONLINE:
        printf("[info] %s sensor ONLINE\r\n", h->name);
        break;
    case HEALTH_WENT_OFFLINE:
        printf("[warn] %s sensor OFFLINE after %u errors (HAL status %d)\r\n",
               h->name, h->consecutive_fail, (int)st);
        break;
    default:
        break;
    }
}

/* -------------------------------------------------------- sampling */
static void sample_all(uint32_t elapsed_ticks)
{
    uint32_t t0 = diag_cycles();

    report(&s_adc, adc_sensors_read(&s_adc_data));
    if (health_should_try(&s_i2c, elapsed_ticks)) {
        report(&s_i2c, vsensor_i2c_read(&s_i2c_data));
    } else {
        s_i2c.last_ok = false;
    }
    if (health_should_try(&s_spi, elapsed_ticks)) {
        report(&s_spi, vsensor_spi_read(&s_spi_data));
    } else {
        s_spi.last_ok = false;
    }

    s_sample_us_last = diag_cycles_to_us(diag_cycles() - t0);
    if (s_sample_us_last > s_sample_us_max) {
        s_sample_us_max = s_sample_us_last;
    }
}

static void print_sample(void)
{
    telemetry_sample_t t = {0};
    t.t_ms            = HAL_GetTick();
    t.adc_valid       = s_adc.last_ok;
    t.vdda_mv         = s_adc_data.vdda_mv;
    t.mcu_temp_cdeg   = s_adc_data.mcu_temp_cdeg;
    t.diode_mv        = s_adc_data.diode_mv;
    t.diode_temp_cdeg = s_adc_data.diode_temp_cdeg;
    t.divider_mv      = s_adc_data.divider_mv;
    t.i2c_valid       = s_i2c.last_ok;
    t.i2c             = s_i2c_data;
    t.spi_valid       = s_spi.last_ok;
    t.spi             = s_spi_data;

    uint32_t t0 = diag_cycles();
    size_t n = tlm_format(s_line_buf, sizeof s_line_buf, s_format, &t);
    if (n == 0u) {
        printf("[error] telemetry line truncated\r\n");
        return;
    }
    uart_console_write(s_line_buf, n); /* one UART call per line */
    s_output_us_last = diag_cycles_to_us(diag_cycles() - t0);
    if (s_output_us_last > s_output_us_max) {
        s_output_us_max = s_output_us_last;
    }
}

static void set_format(tlm_format_t f)
{
    s_format = f;
    printf("format = %s\r\n", tlm_format_name(f));
    if (f == TLM_CSV) {
        printf("%s", tlm_csv_header());
    }
}

/* -------------------------------------------------------- commands */
static void print_health(const sensor_health_t *h)
{
    printf("  %-4s %-8s ok=%lu err=%lu\r\n", h->name,
           h->state == SENSOR_ONLINE ? "ONLINE" : "OFFLINE",
           (unsigned long)h->ok_count, (unsigned long)h->err_count);
}

static void cmd_help(void)
{
    printf("Commands:\r\n"
           "  help              this list\r\n"
           "  status            sensor health and settings\r\n"
           "  diag              reset cause, last fault, timing, bus error counters\r\n"
           "  read              take one sample now\r\n"
           "  rate <ms>         sample period, 100..10000 ms\r\n"
           "  stream on|off     start/stop periodic output\r\n"
           "  format text|csv|json   output format (button B1 cycles it)\r\n"
           "  cal <temp>        diode calibration, e.g. 'cal 22.5'\r\n"
           "  scan              scan the I2C bus\r\n"
           "  i2creset          run the I2C bus-recovery sequence\r\n"
           "  spi [mode 0..3]   last raw SPI frame / change SPI mode\r\n"
           "  fault <name>      inject a fault (see README debugging labs)\r\n"
           "  clearfault        forget the stored HardFault record\r\n"
           "  reboot            NVIC_SystemReset()\r\n");
}

static void cmd_status(void)
{
    printf("FW %s, uptime %lu ms, period %lu ms, streaming %s, format %s\r\n",
           FW_VERSION, (unsigned long)HAL_GetTick(),
           (unsigned long)(s_sample_period_ticks * 1000u / TICK_HZ),
           s_streaming ? "on" : "off", tlm_format_name(s_format));
    print_health(&s_adc);
    print_health(&s_i2c);
    print_health(&s_spi);
}

static void cmd_diag(void)
{
    const vsensor_i2c_stats_t  *i2c = vsensor_i2c_stats();
    const vsensor_spi_stats_t  *spi = vsensor_spi_stats();
    const uart_console_stats_t *uart = uart_console_stats();
    diag_fault_t f;

    printf("reset cause: %s, boot #%lu\r\n", reset_cause_str(diag_reset_cause()),
           (unsigned long)diag_boot_count());
    if (diag_last_fault(&f)) {
        printf("last HardFault:\r\n");
        diag_print_fault(&f);
    } else {
        printf("last HardFault: none\r\n");
    }
    printf("timing: sample %lu us (max %lu), output %lu us (max %lu)\r\n",
           (unsigned long)s_sample_us_last, (unsigned long)s_sample_us_max,
           (unsigned long)s_output_us_last, (unsigned long)s_output_us_max);
    printf("i2c : reads=%lu hal_err=%lu timeout=%lu busy=%lu range=%lu recover=%lu last_err=0x%lX\r\n",
           (unsigned long)i2c->reads, (unsigned long)i2c->hal_errors,
           (unsigned long)i2c->timeouts, (unsigned long)i2c->busy,
           (unsigned long)i2c->range_errors, (unsigned long)i2c->recoveries,
           (unsigned long)i2c->last_hal_error_code);
    printf("spi : mode=%u frames=%lu hal_err=%lu header=%lu checksum=%lu range=%lu missed=%lu\r\n",
           vsensor_spi_get_mode(), (unsigned long)spi->frames,
           (unsigned long)spi->hal_errors, (unsigned long)spi->header_errors,
           (unsigned long)spi->checksum_errors, (unsigned long)spi->range_errors,
           (unsigned long)spi->missed_frames);
    printf("uart: rx=%lu dropped=%lu errors=%lu overrun=%lu rearmed=%lu last_err=0x%lX\r\n",
           (unsigned long)uart->rx_bytes, (unsigned long)uart->rx_dropped,
           (unsigned long)uart->errors, (unsigned long)uart->overruns,
           (unsigned long)uart->rearms, (unsigned long)uart->last_error_code);
}

static void cmd_spi(const char *arg1, const char *arg2)
{
    if (arg1 != NULL && strcmp(arg1, "mode") == 0 && arg2 != NULL) {
        long mode = strtol(arg2, NULL, 10);
        if (vsensor_spi_set_mode((uint8_t)mode) == HAL_OK && mode >= 0) {
            printf("SPI mode = %ld (CPOL=%ld CPHA=%ld); the emulator expects mode 0\r\n",
                   mode, (mode >> 1) & 1, mode & 1);
        } else {
            printf("error: mode must be 0..3\r\n");
        }
        return;
    }
    const vsensor_spi_stats_t *spi = vsensor_spi_stats();
    printf("last SPI frame:");
    for (uint32_t i = 0; i < VSC_SPI_FRAME_LEN; i++) {
        printf(" %02X", spi->last_raw[i]);
    }
    printf("  (expect A5 <seq> ... <xor>)\r\n");
}

static void handle_command(char *line)
{
    const char *cmd  = strtok(line, " ");
    const char *arg  = strtok(NULL, " ");
    const char *arg2 = strtok(NULL, " ");
    if (cmd == NULL) {
        return;
    }

    if (strcmp(cmd, "help") == 0) {
        cmd_help();
    } else if (strcmp(cmd, "status") == 0) {
        cmd_status();
    } else if (strcmp(cmd, "diag") == 0) {
        cmd_diag();
    } else if (strcmp(cmd, "scan") == 0) {
        i2c_bus_scan(&hi2c1);
    } else if (strcmp(cmd, "i2creset") == 0) {
        (void)vsensor_i2c_bus_recover();
    } else if (strcmp(cmd, "spi") == 0) {
        cmd_spi(arg, arg2);
    } else if (strcmp(cmd, "rate") == 0 && arg != NULL) {
        long ms = strtol(arg, NULL, 10);
        if (ms >= 100 && ms <= 10000) {
            s_sample_period_ticks = (uint32_t)ms * TICK_HZ / 1000u;
            printf("period = %ld ms\r\n", ms);
        } else {
            printf("error: rate must be 100..10000 ms\r\n");
        }
    } else if (strcmp(cmd, "cal") == 0 && arg != NULL) {
        int32_t cdeg;
        if (fp_parse_centi(arg, &cdeg)) {
            adc_sensors_calibrate_diode(cdeg);
            printf("diode calibrated to ");
            print_centi(cdeg);
            printf(" C\r\n");
        } else {
            printf("error: usage 'cal 22.5'\r\n");
        }
    } else if (strcmp(cmd, "stream") == 0 && arg != NULL) {
        s_streaming = (strcmp(arg, "on") == 0);
        printf("streaming %s\r\n", s_streaming ? "on" : "off");
    } else if (strcmp(cmd, "format") == 0 && arg != NULL) {
        if (strcmp(arg, "csv") == 0)       set_format(TLM_CSV);
        else if (strcmp(arg, "json") == 0) set_format(TLM_JSON);
        else if (strcmp(arg, "text") == 0) set_format(TLM_TEXT);
        else printf("error: format text|csv|json\r\n");
    } else if (strcmp(cmd, "csv") == 0) {   /* short aliases */
        set_format(TLM_CSV);
    } else if (strcmp(cmd, "json") == 0) {
        set_format(TLM_JSON);
    } else if (strcmp(cmd, "text") == 0) {
        set_format(TLM_TEXT);
    } else if (strcmp(cmd, "read") == 0) {
        sample_all(RETRY_PERIOD_TICKS);
        print_sample();
    } else if (strcmp(cmd, "fault") == 0) {
        if (arg == NULL || !diag_inject(arg)) {
            diag_print_inject_help();
        }
    } else if (strcmp(cmd, "clearfault") == 0) {
        diag_clear_fault();
        printf("fault record cleared\r\n");
    } else if (strcmp(cmd, "reboot") == 0) {
        printf("rebooting...\r\n");
        HAL_Delay(20);
        NVIC_SystemReset();
    } else {
        printf("unknown command '%s' - type 'help'\r\n", cmd);
    }
}

/* ------------------------------------------------------ LED pattern */
static void update_led(uint32_t ticks)
{
    /* Healthy: 1 Hz blink. Any sensor offline: fast 5 Hz blink. */
    bool degraded = (s_i2c.state == SENSOR_OFFLINE) || (s_spi.state == SENSOR_OFFLINE) ||
                    (s_adc.state == SENSOR_OFFLINE);
    uint32_t half_period = degraded ? 1u : 5u; /* in 100 ms ticks */
    bool on = ((ticks / half_period) % 2u) == 0u;
    HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static void handle_button(void)
{
    /* Lab 4: if the console went deaf, B1 brings it back. */
    if (g_diag_uart_no_rearm || uart_console_rx_dead()) {
        g_diag_uart_no_rearm = false;
        uart_console_rearm();
        printf("[button] UART RX re-armed\r\n");
        return;
    }
    set_format((tlm_format_t)((s_format + 1) % 3));
}

/* =========================================================== public */
void app_init(void)
{
    diag_init();
    uart_console_init(&huart2);
    printf("\r\n=== STM32 Embedded Sensor Gateway v%s (NUCLEO-F446RE) ===\r\n", FW_VERSION);
    printf("SYSCLK = %lu MHz, reset cause: %s, boot #%lu\r\n",
           (unsigned long)(HAL_RCC_GetSysClockFreq() / 1000000u),
           reset_cause_str(diag_reset_cause()), (unsigned long)diag_boot_count());

    diag_fault_t f;
    if (diag_last_fault(&f)) {
        printf("!!! previous run ended in a HardFault:\r\n");
        diag_print_fault(&f);
        printf("    ('clearfault' to forget it)\r\n");
    }

    health_init(&s_adc, "adc", FAIL_THRESHOLD, RETRY_PERIOD_TICKS);
    health_init(&s_i2c, "i2c", FAIL_THRESHOLD, RETRY_PERIOD_TICKS);
    health_init(&s_spi, "spi", FAIL_THRESHOLD, RETRY_PERIOD_TICKS);

    report(&s_adc, adc_sensors_init(&hadc1));
    vsensor_spi_init(&hspi2, SPI2_CS_GPIO_Port, SPI2_CS_Pin);

    HAL_StatusTypeDef st = vsensor_i2c_init(&hi2c1, I2C1_PORT, I2C1_SCL_PIN, I2C1_SDA_PIN);
    printf("I2C sensor @0x%02X: %s\r\n", VSENSOR_I2C_ADDR_7BIT,
           st == HAL_OK ? "found (WHO_AM_I ok)" : "NOT found");
    report(&s_i2c, st);

    vsensor_spi_data_t probe;
    report(&s_spi, vsensor_spi_read(&probe));

    cmd_help();
    diag_wdt_start(DIAG_WDT_TIMEOUT_MS);
    HAL_TIM_Base_Start_IT(&htim6); /* start the 10 Hz scheduler tick */
}

void app_loop(void)
{
    diag_wdt_kick();

    char line[CONSOLE_LINE_MAX];
    if (uart_console_get_line(line, sizeof line)) {
        handle_command(line);
    }

    if (s_button_pressed) {
        s_button_pressed = false;
        handle_button();
    }

    /* Self-check: the HAL stops RX after an error; never stay deaf. */
    if (!g_diag_uart_no_rearm && uart_console_rx_dead()) {
        uart_console_rearm();
        printf("[warn] UART RX was stopped (err 0x%lX) - re-armed\r\n",
               (unsigned long)uart_console_stats()->last_error_code);
    }

    uint32_t now = s_ticks; /* single 32-bit read is atomic on Cortex-M4 */
    uint32_t elapsed = now - s_last_tick_handled;
    if (elapsed == 0u) {
        return;
    }
    s_last_tick_handled = now;
    update_led(now);

    s_ticks_since_sample += elapsed;
    if (s_ticks_since_sample >= s_sample_period_ticks) {
        sample_all(s_ticks_since_sample);
        s_ticks_since_sample = 0;
        if (s_streaming) {
            print_sample();
        }
    }
}

/* ============================================ HAL interrupt callbacks
 * HAL defines these as weak functions; defining them here overrides them. */
/* cppcheck-suppress constParameterPointer ; signature fixed by the HAL */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM6) {
        s_ticks++;
    }
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == B1_Pin) {
        static uint32_t last_press_ms;
        uint32_t now = HAL_GetTick();
        if (now - last_press_ms > BUTTON_DEBOUNCE_MS) { /* simple debounce */
            s_button_pressed = true;
            last_press_ms = now;
        }
    }
}

/* cppcheck-suppress constParameterPointer ; signature fixed by the HAL */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    uart_console_rx_isr(huart);
}

/* cppcheck-suppress constParameterPointer ; signature fixed by the HAL */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    uart_console_error_isr(huart);
}
