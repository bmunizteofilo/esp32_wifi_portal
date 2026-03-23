/**
 * @file wifi_manager.c
 * @brief Implementacao do gerenciamento de Wi-Fi, NVS e mDNS.
 */
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "mdns.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "wifi_manager.h"

#define WIFI_NAMESPACE "wifi_cfg"
#define WIFI_KEY_SSID "ssid"
#define WIFI_KEY_PASS "pass"

#define SOFTAP_SSID "ESP32S3-Setup"
#define SOFTAP_PASS "12345678"
#define SOFTAP_CHANNEL 1
#define SOFTAP_MAX_CONN 4

#define MDNS_HOSTNAME "esp32"
#define MDNS_INSTANCE "ESP32 Web Config"

#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1

static const char *TAG = "wifi_manager";

static EventGroupHandle_t s_wifi_event_group;
static esp_netif_t *s_ap_netif;
static esp_netif_t *s_sta_netif;

static bool s_has_credentials;
static bool s_sta_connected;
static int s_retry_num;
static char s_saved_ssid[WIFI_MANAGER_MAX_SSID_LEN + 1];
static char s_saved_pass[WIFI_MANAGER_MAX_PASS_LEN + 1];
static bool s_has_pending_credentials;
static char s_pending_ssid[WIFI_MANAGER_MAX_SSID_LEN + 1];
static char s_pending_pass[WIFI_MANAGER_MAX_PASS_LEN + 1];
static char s_last_wifi_error[WIFI_MANAGER_MAX_ERROR_LEN];
static bool s_mdns_ready;
static bool s_switching_network;

/**
 * @brief Aplica a configuracao STA atualmente ativa.
 *
 * A funcao escolhe entre credenciais pendentes e credenciais salvas,
 * atualiza a configuracao da interface station e prepara o driver para
 * a proxima tentativa de conexao.
 */
static void wifi_apply_sta_config(void);

/**
 * @brief Persiste SSID e senha na NVS.
 *
 * @param ssid Nome da rede a ser salvo.
 * @param password Senha da rede a ser salva.
 * @return ESP_OK em caso de sucesso.
 */
static esp_err_t wifi_save_credentials(const char *ssid, const char *password)
{
    nvs_handle_t nvs_handle;
    esp_err_t err = nvs_open(WIFI_NAMESPACE, NVS_READWRITE, &nvs_handle);
    if (err != ESP_OK) {
        return err;
    }

    err = nvs_set_str(nvs_handle, WIFI_KEY_SSID, ssid);
    if (err == ESP_OK) {
        err = nvs_set_str(nvs_handle, WIFI_KEY_PASS, password);
    }
    if (err == ESP_OK) {
        err = nvs_commit(nvs_handle);
    }

    nvs_close(nvs_handle);
    return err;
}

/**
 * @brief Remove as credenciais Wi-Fi da NVS.
 *
 * @return ESP_OK em caso de sucesso.
 */
static esp_err_t wifi_clear_credentials_nvs(void)
{
    nvs_handle_t nvs_handle;
    esp_err_t err = nvs_open(WIFI_NAMESPACE, NVS_READWRITE, &nvs_handle);
    if (err != ESP_OK) {
        return err;
    }

    err = nvs_erase_key(nvs_handle, WIFI_KEY_SSID);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        err = ESP_OK;
    }
    if (err == ESP_OK) {
        esp_err_t pass_err = nvs_erase_key(nvs_handle, WIFI_KEY_PASS);
        if (pass_err != ESP_OK && pass_err != ESP_ERR_NVS_NOT_FOUND) {
            err = pass_err;
        }
    }
    if (err == ESP_OK) {
        err = nvs_commit(nvs_handle);
    }

    nvs_close(nvs_handle);
    return err;
}

/**
 * @brief Atualiza a mensagem de status do Wi-Fi em memoria.
 *
 * @param message Texto descritivo do estado atual.
 */
static void wifi_update_error_message(const char *message)
{
    strlcpy(s_last_wifi_error, message, sizeof(s_last_wifi_error));
}

/**
 * @brief Traduz um motivo de desconexao para texto amigavel.
 *
 * @param reason Codigo de desconexao recebido do driver Wi-Fi.
 * @return Texto resumido explicando o problema.
 */
static const char *wifi_disconnect_reason_to_str(wifi_err_reason_t reason)
{
    switch (reason) {
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
        return "Falha no handshake de seguranca. Verifique senha e modo WPA do roteador.";
    case WIFI_REASON_AUTH_EXPIRE:
        return "Falha de autenticacao no Wi-Fi.";
    case WIFI_REASON_AUTH_FAIL:
        return "Senha incorreta ou autenticacao recusada.";
    case WIFI_REASON_NO_AP_FOUND:
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
        return "SSID nao encontrado ou fora de alcance.";
    case WIFI_REASON_ASSOC_FAIL:
        return "Falha ao associar com o roteador.";
    case WIFI_REASON_BEACON_TIMEOUT:
        return "Tempo de espera esgotado ao procurar a rede.";
    case WIFI_REASON_CONNECTION_FAIL:
        return "Nao foi possivel estabelecer a conexao.";
    default:
        return "Falha ao conectar no Wi-Fi.";
    }
}

/**
 * @brief Inicializa o servico mDNS para o hostname local do dispositivo.
 */
static void mdns_start_service(void)
{
    if (s_mdns_ready) {
        return;
    }

    ESP_ERROR_CHECK(mdns_init());
    ESP_ERROR_CHECK(mdns_hostname_set(MDNS_HOSTNAME));
    ESP_ERROR_CHECK(mdns_instance_name_set(MDNS_INSTANCE));
    ESP_ERROR_CHECK(mdns_service_add("ESP32 Config", "_http", "_tcp", 80, NULL, 0));

    s_mdns_ready = true;
    ESP_LOGI(TAG, "mDNS ativo em http://%s.local", MDNS_HOSTNAME);
}

/**
 * @brief Carrega as credenciais previamente salvas na NVS.
 *
 * Tambem reinicializa o estado interno do gerenciador em RAM.
 */
static void wifi_load_credentials(void)
{
    nvs_handle_t nvs_handle;
    size_t ssid_len = sizeof(s_saved_ssid);
    size_t pass_len = sizeof(s_saved_pass);

    s_saved_ssid[0] = '\0';
    s_saved_pass[0] = '\0';
    s_pending_ssid[0] = '\0';
    s_pending_pass[0] = '\0';
    s_has_credentials = false;
    s_has_pending_credentials = false;
    s_sta_connected = false;
    s_switching_network = false;
    s_retry_num = 0;
    wifi_update_error_message("Aguardando configuracao.");

    if (nvs_open(WIFI_NAMESPACE, NVS_READONLY, &nvs_handle) != ESP_OK) {
        ESP_LOGI(TAG, "Nenhuma credencial salva ainda");
        return;
    }

    esp_err_t ssid_err = nvs_get_str(nvs_handle, WIFI_KEY_SSID, s_saved_ssid, &ssid_len);
    esp_err_t pass_err = nvs_get_str(nvs_handle, WIFI_KEY_PASS, s_saved_pass, &pass_len);
    nvs_close(nvs_handle);

    if (ssid_err == ESP_OK && pass_err == ESP_OK && s_saved_ssid[0] != '\0') {
        s_has_credentials = true;
        ESP_LOGI(TAG, "Credenciais carregadas para SSID '%s'", s_saved_ssid);
    } else {
        ESP_LOGI(TAG, "NVS sem credenciais completas");
    }
}

/**
 * @brief Trata eventos do subsistema Wi-Fi e da pilha de IP.
 *
 * @param arg Contexto do handler, nao utilizado.
 * @param event_base Base do evento recebido.
 * @param event_id Identificador numerico do evento.
 * @param event_data Estrutura associada ao evento.
 */
static void wifi_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_STACONNECTED) {
        wifi_event_ap_staconnected_t *event = (wifi_event_ap_staconnected_t *)event_data;
        ESP_LOGI(TAG, "Cliente conectado ao AP, AID=%d", event->aid);
        return;
    }

    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_STADISCONNECTED) {
        wifi_event_ap_stadisconnected_t *event = (wifi_event_ap_stadisconnected_t *)event_data;
        ESP_LOGI(TAG, "Cliente saiu do AP, AID=%d", event->aid);
        return;
    }

    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        if (s_has_credentials) {
            ESP_LOGI(TAG, "STA iniciada, conectando em '%s'", s_saved_ssid);
            wifi_update_error_message("Tentando conectar com credenciais salvas.");
            esp_wifi_connect();
        }
        return;
    }

    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t *event = (wifi_event_sta_disconnected_t *)event_data;
        s_sta_connected = false;
        xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT);

        if (s_switching_network && event->reason == WIFI_REASON_ASSOC_LEAVE) {
            ESP_LOGI(TAG, "Desconectando da rede atual para iniciar a troca de Wi-Fi");
            wifi_update_error_message("Trocando de rede Wi-Fi...");
            s_switching_network = false;
            return;
        }

        wifi_update_error_message(wifi_disconnect_reason_to_str(event->reason));

        if ((s_has_credentials || s_has_pending_credentials) && s_retry_num < 10) {
            s_retry_num++;
            ESP_LOGW(TAG, "Falha no Wi-Fi, tentando novamente (%d/10), motivo=%d", s_retry_num, event->reason);
            esp_wifi_connect();
        } else {
            xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
            ESP_LOGW(TAG, "STA desconectada; portal AP continua disponivel");
        }
        return;
    }

    if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        s_retry_num = 0;
        s_sta_connected = true;
        s_switching_network = false;
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
        xEventGroupClearBits(s_wifi_event_group, WIFI_FAIL_BIT);

        if (s_has_pending_credentials) {
            esp_err_t err = wifi_save_credentials(s_pending_ssid, s_pending_pass);
            if (err == ESP_OK) {
                strlcpy(s_saved_ssid, s_pending_ssid, sizeof(s_saved_ssid));
                strlcpy(s_saved_pass, s_pending_pass, sizeof(s_saved_pass));
                s_has_credentials = true;
                s_has_pending_credentials = false;
                s_pending_ssid[0] = '\0';
                s_pending_pass[0] = '\0';
                ESP_LOGI(TAG, "Novas credenciais confirmadas e salvas na NVS");
            } else {
                ESP_LOGE(TAG, "Conectou, mas falhou ao salvar NVS: %s", esp_err_to_name(err));
                wifi_update_error_message("Conectou, mas houve falha ao salvar na NVS.");
            }
        } else {
            s_has_credentials = true;
        }

        wifi_update_error_message("Conectado ao Wi-Fi com sucesso.");
        mdns_start_service();
        ESP_LOGI(TAG, "Conectado no Wi-Fi da casa. IP: " IPSTR, IP2STR(&event->ip_info.ip));
    }
}

/**
 * @brief Monta e aplica a configuracao da interface station.
 */
static void wifi_apply_sta_config(void)
{
    wifi_config_t sta_config = {
        .sta = {
            .threshold.authmode = WIFI_AUTH_OPEN,
            .sae_pwe_h2e = WPA3_SAE_PWE_BOTH,
            .pmf_cfg = {
                .capable = true,
                .required = false,
            },
        },
    };

    const char *ssid = s_has_pending_credentials ? s_pending_ssid : s_saved_ssid;
    const char *password = s_has_pending_credentials ? s_pending_pass : s_saved_pass;

    strlcpy((char *)sta_config.sta.ssid, ssid, sizeof(sta_config.sta.ssid));
    strlcpy((char *)sta_config.sta.password, password, sizeof(sta_config.sta.password));

    esp_err_t err = esp_wifi_disconnect();
    if (err != ESP_OK && err != ESP_ERR_WIFI_NOT_STARTED && err != ESP_ERR_WIFI_NOT_INIT) {
        ESP_ERROR_CHECK(err);
    }
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta_config));
}

/**
 * @brief Inicializa o gerenciador de Wi-Fi e sobe o modo AP+STA.
 *
 * @return ESP_OK em caso de sucesso.
 */
esp_err_t wifi_manager_init(void)
{
    s_wifi_event_group = xEventGroupCreate();

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_ap_netif = esp_netif_create_default_wifi_ap();
    s_sta_netif = esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT,
                                                        ESP_EVENT_ANY_ID,
                                                        &wifi_event_handler,
                                                        NULL,
                                                        NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT,
                                                        IP_EVENT_STA_GOT_IP,
                                                        &wifi_event_handler,
                                                        NULL,
                                                        NULL));

    wifi_load_credentials();

    wifi_config_t ap_config = {
        .ap = {
            .channel = SOFTAP_CHANNEL,
            .max_connection = SOFTAP_MAX_CONN,
            .authmode = WIFI_AUTH_WPA_WPA2_PSK,
        },
    };

    strlcpy((char *)ap_config.ap.ssid, SOFTAP_SSID, sizeof(ap_config.ap.ssid));
    strlcpy((char *)ap_config.ap.password, SOFTAP_PASS, sizeof(ap_config.ap.password));
    ap_config.ap.ssid_len = strlen(SOFTAP_SSID);

    if (strlen(SOFTAP_PASS) == 0) {
        ap_config.ap.authmode = WIFI_AUTH_OPEN;
    }

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap_config));

    if (s_has_credentials) {
        wifi_apply_sta_config();
    }

    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGI(TAG, "SoftAP ativo. SSID=%s senha=%s", SOFTAP_SSID, SOFTAP_PASS);
    ESP_LOGI(TAG, "Projeto base pronto. No AP use http://192.168.4.1 e, na rede da casa, use http://%s.local", MDNS_HOSTNAME);
    return ESP_OK;
}

/**
 * @brief Inicia o teste de uma nova credencial Wi-Fi.
 *
 * @param ssid Nome da rede a testar.
 * @param password Senha da rede a testar.
 * @return ESP_OK em caso de sucesso ou erro do ESP-IDF.
 */
esp_err_t wifi_manager_submit_credentials(const char *ssid, const char *password)
{
    if (ssid == NULL || ssid[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }

    strlcpy(s_pending_ssid, ssid, sizeof(s_pending_ssid));
    strlcpy(s_pending_pass, password ? password : "", sizeof(s_pending_pass));
    s_has_pending_credentials = true;
    s_switching_network = true;
    s_retry_num = 0;
    s_sta_connected = false;
    xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT);
    wifi_update_error_message("Recebeu novas credenciais. Testando conexao antes de salvar.");

    wifi_apply_sta_config();
    ESP_LOGI(TAG, "Testando novas credenciais de Wi-Fi para: %s", s_pending_ssid);
    return esp_wifi_connect();
}

/**
 * @brief Apaga credenciais persistidas e desconecta a STA.
 *
 * @return ESP_OK em caso de sucesso ou erro do ESP-IDF.
 */
esp_err_t wifi_manager_forget_credentials(void)
{
    esp_err_t err = wifi_clear_credentials_nvs();
    if (err != ESP_OK) {
        return err;
    }

    s_saved_ssid[0] = '\0';
    s_saved_pass[0] = '\0';
    s_pending_ssid[0] = '\0';
    s_pending_pass[0] = '\0';
    s_has_credentials = false;
    s_has_pending_credentials = false;
    s_sta_connected = false;
    s_switching_network = false;
    s_retry_num = 0;
    xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT);
    wifi_update_error_message("Wi-Fi removido. Pronto para nova configuracao.");

    err = esp_wifi_disconnect();
    if (err != ESP_OK && err != ESP_ERR_WIFI_NOT_STARTED && err != ESP_ERR_WIFI_NOT_INIT) {
        ESP_LOGW(TAG, "Falha ao desconectar STA ao esquecer Wi-Fi: %s", esp_err_to_name(err));
    }

    wifi_config_t sta_config = { 0 };
    err = esp_wifi_set_config(WIFI_IF_STA, &sta_config);
    if (err != ESP_OK && err != ESP_ERR_WIFI_NOT_STARTED && err != ESP_ERR_WIFI_NOT_INIT) {
        ESP_LOGW(TAG, "Falha ao limpar configuracao da STA: %s", esp_err_to_name(err));
    }

    ESP_LOGI(TAG, "Credenciais apagadas a pedido do usuario");
    return ESP_OK;
}

/**
 * @brief Preenche uma estrutura com o estado atual do Wi-Fi.
 *
 * @param status Estrutura que recebera o snapshot do estado.
 */
void wifi_manager_get_status(wifi_manager_status_t *status)
{
    if (status == NULL) {
        return;
    }

    memset(status, 0, sizeof(*status));
    strlcpy(status->ap_ssid, SOFTAP_SSID, sizeof(status->ap_ssid));
    strlcpy(status->saved_ssid, s_saved_ssid, sizeof(status->saved_ssid));
    status->has_credentials = s_has_credentials;
    strlcpy(status->pending_ssid, s_pending_ssid, sizeof(status->pending_ssid));
    status->has_pending_credentials = s_has_pending_credentials;
    status->sta_connected = s_sta_connected;
    status->retry_count = s_retry_num;
    strlcpy(status->last_error, s_last_wifi_error, sizeof(status->last_error));
    snprintf(status->mdns, sizeof(status->mdns), "http://%s.local", MDNS_HOSTNAME);
    strlcpy(status->ip, "0.0.0.0", sizeof(status->ip));

    if (s_sta_connected && s_sta_netif != NULL) {
        esp_netif_ip_info_t ip_info;
        if (esp_netif_get_ip_info(s_sta_netif, &ip_info) == ESP_OK) {
            snprintf(status->ip, sizeof(status->ip), IPSTR, IP2STR(&ip_info.ip));
        }
    }
}
