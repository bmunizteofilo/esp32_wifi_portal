/**
 * @file main.c
 * @brief Ponto de entrada da aplicacao ESP32-S3.
 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "nvs_flash.h"

#include "web_portal.h"
#include "wifi_manager.h"

/**
 * @brief Inicializa NVS, Wi-Fi e o portal web.
 *
 * Esta funcao prepara o armazenamento nao volatil, sobe o gerenciador
 * de Wi-Fi e inicia o servidor HTTP. Depois disso, mantem a tarefa
 * principal viva em um loop com delay.
 */
void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    ESP_ERROR_CHECK(wifi_manager_init());
    ESP_ERROR_CHECK(web_portal_start());

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}
