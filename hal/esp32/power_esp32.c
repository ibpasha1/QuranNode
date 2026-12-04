// power_esp32.c — soft-latch power, "off" on USB, and the battery gauge for the
// custom mainboard.
//
// Power on the mainboard is a latch: holding the centre button turns Q_PWR on in
// hardware, and the firmware keeps it on by driving PIN_PWR_HOLD high. Dropping
// that pin is the only way to switch off. Three things complicate it:
//
//   * USB holds the latch on in hardware (so flashing survives resets), so with a
//     cable in "off" cannot cut power. We deep-sleep instead — backlight off,
//     centre button wakes — and the cell still charges.
//   * PIN_PWR_HOLD floats across esp_restart(), which on battery would turn an
//     OTA reboot into a power-off. A shutdown handler pins it high through the reset.
//   * A flat cell: the LP603449's own protection is the only hardware cut-off, so
//     we read VSYS through the 100k/100k divider and switch off before it trips.
//
// All of it is harmless on the devkit rig (no latch, no divider): power-off there
// is just the deep sleep, and the gauge disables itself when it finds no divider.
#include "pin_config.h"

#include <stdbool.h>
#include <stdint.h>
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "PWR";

#define BAT_ADC_CHANNEL   ADC_CHANNEL_2      // GPIO3 = ADC1_CH2
#define BAT_SAMPLE_MS     2000
#define BAT_LOW_MV        3300               // switch off below this ...
#define BAT_LOW_SAMPLES   5                  // ... for this many samples in a row
#define BAT_SANE_MIN_MV   2500               // under this it is not a Li-ion cell

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t         s_cali;
static bool s_bat_ok;          // divider found at boot
static int  s_bat_mv;          // last reading, 0 = unknown
static int  s_bat_low_run;

// Plugged-in inference (no VBUS pin): a cell on its own only discharges, so a
// voltage rising or sitting at the full-charge plateau means a cable is in.
#define PLUG_FULL_MV   4150    // CV plateau / just-charged: treat as plugged
#define PLUG_FLOOR_MV  4050    // below this AND falling: on battery
#define PLUG_TREND_MV    12    // mV change over the window that counts as a trend
#define PLUG_WINDOW      15    // samples per trend window (~30 s at BAT_SAMPLE_MS)
static bool s_plugged;
static int  s_ref_mv;          // smoothed voltage captured at the window start
static int  s_ref_run;         // samples since that capture

// Keep PIN_PWR_HOLD high across a software reset. esp_restart() runs this.
static void hold_through_restart(void) { gpio_hold_en(PIN_PWR_HOLD); }

// First thing in app_main: latch power on so the user can let go of the button,
// and undo whatever a previous restart / deep sleep left held.
void power_esp32_latch(void)
{
    gpio_set_direction(PIN_PWR_HOLD, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_PWR_HOLD, 1);
    gpio_hold_dis(PIN_PWR_HOLD);
    gpio_hold_dis(PIN_DISP_BL);
    esp_register_shutdown_handler(hold_through_restart);
}

static int pin_mv(void)
{
    int raw = 0, mv = 0;
    if (adc_oneshot_read(s_adc, BAT_ADC_CHANNEL, &raw) != ESP_OK) return -1;
    if (s_cali && adc_cali_raw_to_voltage(s_cali, raw, &mv) == ESP_OK) return mv;
    return raw * 3100 / 4095;                 // uncalibrated fallback, 11 dB range
}

void power_esp32_init(void)
{
    adc_oneshot_unit_init_cfg_t uc = { .unit_id = ADC_UNIT_1 };
    if (adc_oneshot_new_unit(&uc, &s_adc) != ESP_OK) return;
    adc_oneshot_chan_cfg_t cc = { .atten = ADC_ATTEN_DB_11, .bitwidth = ADC_BITWIDTH_DEFAULT };
    if (adc_oneshot_config_channel(s_adc, BAT_ADC_CHANNEL, &cc) != ESP_OK) return;
    adc_cali_curve_fitting_config_t cal = {
        .unit_id = ADC_UNIT_1, .atten = ADC_ATTEN_DB_11, .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    if (adc_cali_create_scheme_curve_fitting(&cal, &s_cali) != ESP_OK) s_cali = NULL;

    // Is the divider there? Lean on the pin with the internal pull-down: a floating
    // pin (devkit) collapses to 0 V, the 50k divider only sags to ~1 V.
    gpio_set_pull_mode(PIN_BAT_ADC, GPIO_PULLDOWN_ONLY);
    vTaskDelay(pdMS_TO_TICKS(30));
    int loaded = pin_mv();
    gpio_set_pull_mode(PIN_BAT_ADC, GPIO_FLOATING);
    s_bat_ok = loaded > 300;
    ESP_LOGI(TAG, "battery sense %s (pin %d mV under pull-down)",
             s_bat_ok ? "present" : "not fitted — gauge off", loaded);
}

int power_esp32_battery_mv(void) { return s_bat_ok ? s_bat_mv : 0; }

// --- Portable HAL power interface (hal/hal.h) -----------------------------
int hal_power_battery_mv(void) { return s_bat_ok ? s_bat_mv : 0; }

int hal_power_battery_pct(void)
{
    if (!s_bat_ok || s_bat_mv <= 0) return -1;
    // Coarse linear SoC over the usable Li-ion band (3300 mV empty cutoff ->
    // 4150 mV full). Good enough for a glanceable dock indicator.
    if (s_bat_mv >= PLUG_FULL_MV) return 100;
    if (s_bat_mv <= BAT_LOW_MV)   return 0;
    return (s_bat_mv - BAT_LOW_MV) * 100 / (PLUG_FULL_MV - BAT_LOW_MV);
}

bool hal_power_is_plugged(void) { return s_bat_ok ? s_plugged : false; }

// "Off". On battery, dropping the latch kills the rail the moment the centre
// button is released (the button itself holds Q_PWR on while pressed). If we are
// still running after that, USB is holding the latch: deep-sleep until the centre
// button is pressed again.
void power_esp32_off(void)
{
    ESP_LOGW(TAG, "power off");
    gpio_set_level(PIN_AMP_EN, 0);
    gpio_reset_pin(PIN_DISP_BL);              // take the pin back from LEDC
    gpio_set_direction(PIN_DISP_BL, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_DISP_BL, 0);
    gpio_set_level(PIN_PWR_HOLD, 0);

    while (gpio_get_level(PIN_SW_MID) == 0) vTaskDelay(pdMS_TO_TICKS(20));
    vTaskDelay(pdMS_TO_TICKS(400));           // on battery the rail is gone by now

    gpio_hold_en(PIN_DISP_BL);                // RTC pad: stays low through deep sleep
    gpio_pullup_en(PIN_SW_MID);
    esp_sleep_enable_ext0_wakeup(PIN_SW_MID, 0);
    esp_deep_sleep_start();
}

// Called from the input poll (every frame); samples the cell every BAT_SAMPLE_MS.
void power_esp32_tick(void)
{
    static int64_t next_us;
    if (!s_bat_ok) return;
    int64_t now = esp_timer_get_time();
    if (now < next_us) return;
    next_us = now + BAT_SAMPLE_MS * 1000LL;

    int mv = pin_mv();
    if (mv < 0) return;
    mv = (int)(mv * BAT_ADC_DIVIDER);
    s_bat_mv = s_bat_mv ? (s_bat_mv * 3 + mv) / 4 : mv;

    // Plugged-in inference off the smoothed voltage. The full-charge plateau is
    // an immediate "plugged"; otherwise compare against a reference captured a
    // window ago so slow charge/discharge trends resolve with built-in hysteresis.
    if (s_ref_mv == 0) s_ref_mv = s_bat_mv;
    if (s_bat_mv >= PLUG_FULL_MV) s_plugged = true;
    if (++s_ref_run >= PLUG_WINDOW) {
        int trend = s_bat_mv - s_ref_mv;
        if (trend >= PLUG_TREND_MV)                                  s_plugged = true;
        else if (s_bat_mv < PLUG_FLOOR_MV && trend <= -PLUG_TREND_MV) s_plugged = false;
        // A steady reading in the PLUG_FLOOR..PLUG_FULL band keeps the last state.
        s_ref_mv = s_bat_mv;
        s_ref_run = 0;
    }

    if (mv > BAT_SANE_MIN_MV && mv < BAT_LOW_MV) {
        if (++s_bat_low_run >= BAT_LOW_SAMPLES) {
            ESP_LOGW(TAG, "battery low (%d mV) — switching off", mv);
            power_esp32_off();
        }
    } else {
        s_bat_low_run = 0;
    }
}
