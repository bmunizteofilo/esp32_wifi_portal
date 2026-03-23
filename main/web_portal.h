/**
 * @file web_portal.h
 * @brief Interface publica do portal HTTP embarcado.
 */
#pragma once

#include "esp_err.h"

/**
 * @brief Inicia o servidor HTTP e registra as rotas do portal.
 *
 * @return ESP_OK em caso de sucesso.
 */
esp_err_t web_portal_start(void);
