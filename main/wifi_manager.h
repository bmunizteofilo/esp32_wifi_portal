/**
 * @file wifi_manager.h
 * @brief Interface publica do gerenciador de Wi-Fi e estado da conexao.
 */
#pragma once

#include <stdbool.h>

#include "esp_err.h"

#define WIFI_MANAGER_MAX_SSID_LEN 32
#define WIFI_MANAGER_MAX_PASS_LEN 64
#define WIFI_MANAGER_MAX_ERROR_LEN 96
#define WIFI_MANAGER_MAX_IP_LEN 16
#define WIFI_MANAGER_MAX_MDNS_LEN 64

/**
 * @brief Snapshot do estado atual do Wi-Fi.
 *
 * Esta estrutura e usada pelo portal web para montar a resposta de status
 * exibida na interface HTML.
 */
typedef struct {
    char ap_ssid[WIFI_MANAGER_MAX_SSID_LEN + 1];
    char saved_ssid[WIFI_MANAGER_MAX_SSID_LEN + 1];
    bool has_credentials;
    char pending_ssid[WIFI_MANAGER_MAX_SSID_LEN + 1];
    bool has_pending_credentials;
    bool sta_connected;
    int retry_count;
    char last_error[WIFI_MANAGER_MAX_ERROR_LEN];
    char ip[WIFI_MANAGER_MAX_IP_LEN];
    char mdns[WIFI_MANAGER_MAX_MDNS_LEN];
} wifi_manager_status_t;

/**
 * @brief Inicializa rede, NVS em RAM, AP+STA e mDNS sob demanda.
 *
 * @return ESP_OK em caso de sucesso.
 */
esp_err_t wifi_manager_init(void);

/**
 * @brief Recebe uma nova credencial e inicia o teste de conexao.
 *
 * A credencial so e persistida na NVS depois que a conexao for concluida
 * com sucesso.
 *
 * @param ssid Nome da rede Wi-Fi.
 * @param password Senha da rede Wi-Fi.
 * @return ESP_OK em caso de sucesso ou erro do ESP-IDF.
 */
esp_err_t wifi_manager_submit_credentials(const char *ssid, const char *password);

/**
 * @brief Desconecta da rede atual e apaga as credenciais salvas.
 *
 * @return ESP_OK em caso de sucesso ou erro do ESP-IDF.
 */
esp_err_t wifi_manager_forget_credentials(void);

/**
 * @brief Copia o estado atual do Wi-Fi para a estrutura informada.
 *
 * @param status Estrutura de saida preenchida pela funcao.
 */
void wifi_manager_get_status(wifi_manager_status_t *status);
