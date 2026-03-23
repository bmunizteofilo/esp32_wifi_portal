/**
 * @file web_portal.c
 * @brief Implementacao do portal HTTP embarcado e da interface HTML.
 */
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "esp_http_server.h"
#include "esp_log.h"

#include "web_portal.h"
#include "wifi_manager.h"

static const char *TAG = "web_portal";
static httpd_handle_t s_http_server;

static const char *INDEX_HTML =
"<!DOCTYPE html>"
"<html lang='pt-BR'>"
"<head>"
"<meta charset='utf-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>ESP32 Wi-Fi</title>"
"<style>"
":root{color-scheme:light;font-family:Verdana,Geneva,sans-serif;}"
"body{margin:0;background:#eef3f7;color:#1f2933;}"
".wrap{max-width:760px;margin:0 auto;padding:18px;}"
".card{background:#fff;border-radius:18px;padding:18px;box-shadow:0 12px 36px rgba(15,23,42,.10);margin-bottom:16px;}"
"h1{margin-top:0;color:#0f4c5c;}label{display:block;margin:14px 0 6px;font-weight:700;}"
"input,button{width:100%;padding:12px 14px;border-radius:12px;border:1px solid #cdd6df;font-size:16px;box-sizing:border-box;}"
"button{background:#0f4c5c;color:#fff;border:none;font-weight:700;cursor:pointer;margin-top:16px;}"
"button.alt{background:#2f855a;}pre{background:#0b1f2a;color:#d7f0ff;padding:14px;border-radius:12px;overflow:auto;}"
".button-danger{background:#b42318;}"
".muted{color:#52606d;font-size:14px;}.row{display:grid;gap:16px;}"
".password-wrap{position:relative;}"
".password-wrap input{padding-right:52px;}"
".toggle-pass{position:absolute;right:8px;top:50%;transform:translateY(-50%);width:38px;height:38px;border:none;background:transparent;color:#7b8794;cursor:pointer;margin:0;padding:0;display:flex;align-items:center;justify-content:center;}"
".toggle-pass svg{width:18px;height:18px;stroke:currentColor;fill:none;stroke-width:1.8;stroke-linecap:round;stroke-linejoin:round;}"
".toggle-pass:hover{color:#52606d;}"
".status-box{background:#f6f9fc;border:1px solid #d9e2ec;border-radius:12px;padding:12px 14px;line-height:1.45;font-size:14px;}"
".status-box strong{color:#102a43;display:block;margin-bottom:4px;}"
".status-line{margin:6px 0;word-break:break-word;}"
".status-badge{display:inline-block;padding:5px 10px;border-radius:999px;font-size:12px;font-weight:700;margin-bottom:8px;}"
".status-ok{background:#d9fbe7;color:#166534;}"
".status-warn{background:#fff4d6;color:#92400e;}"
".status-error{background:#ffe1e1;color:#b42318;}"
".notice{margin-top:12px;padding:10px 12px;border-radius:12px;background:#e6fffa;color:#0f4c5c;font-size:14px;display:none;}"
".notice.show{display:block;}"
"@media(min-width:760px){.row{grid-template-columns:1fr 1fr;}}"
"</style>"
"</head>"
"<body>"
"<div class='wrap'>"
"<div class='card'>"
"<h1>Configurar ESP32-S3</h1>"
"<p>Conecte o ESP ao Wi-Fi da sua casa e depois envie comandos para ele.</p>"
"<form id='wifi-form'>"
"<label for='ssid'>SSID</label>"
"<input id='ssid' name='ssid' maxlength='32' placeholder='Nome da rede'>"
"<label for='password'>Senha</label>"
"<div class='password-wrap'>"
"<input id='password' name='password' type='password' maxlength='64' placeholder='Senha do Wi-Fi'>"
"<button id='toggle-password' class='toggle-pass' type='button' aria-label='Mostrar senha' title='Mostrar senha'>"
"<svg viewBox='0 0 24 24' aria-hidden='true'><path d='M2 12s3.5-6 10-6 10 6 10 6-3.5 6-10 6-10-6-10-6Z'/><circle cx='12' cy='12' r='3'/></svg>"
"</button>"
"</div>"
"<button type='submit'>Salvar e conectar</button>"
"</form>"
"<button id='forget-wifi' class='button-danger' type='button'>Desconectar e esquecer rede</button>"
"<div id='wifi-result' class='notice'>Processando...</div>"
"<p class='muted'>AP de configuracao: <strong>ESP32S3-Setup</strong></p>"
"</div>"
"<div class='row'>"
"<div class='card'>"
"<h2>Status</h2>"
"<div id='status' class='status-box'>Carregando...</div>"
"</div>"
"<div class='card'>"
"<h2>Comando</h2>"
"<form id='cmd-form'>"
"<label for='command'>Texto do comando</label>"
"<input id='command' name='command' maxlength='120' placeholder='Ex.: ligar led'>"
"<button class='alt' type='submit'>Enviar comando</button>"
"</form>"
"<pre id='cmd-result'>Aguardando envio.</pre>"
"</div>"
"</div>"
"</div>"
"<script>"
"function setNotice(text){"
"  const box=document.getElementById('wifi-result');"
"  box.textContent=text;"
"  box.classList.add('show');"
"}"
"function renderStatus(data){"
"  const connected=data.sta_connected ? 'Conectado' : 'Nao conectado';"
"  const currentSsid=data.pending_ssid || data.saved_ssid || '-';"
"  const mode=data.has_pending_credentials ? 'Testando nova configuracao' : 'Configuracao atual';"
"  const statusClass=data.sta_connected ? 'status-ok' : (data.has_pending_credentials ? 'status-warn' : 'status-error');"
"  const badgeText=data.sta_connected ? 'Conectado' : (data.has_pending_credentials ? 'Testando' : 'Sem conexao');"
"  document.getElementById('status').innerHTML="
"    '<div class=\"status-badge '+statusClass+'\">'+badgeText+'</div>' +"
"    '<div class=\"status-line\"><strong>Estado</strong>'+connected+'</div>' +"
"    '<div class=\"status-line\"><strong>Wi-Fi</strong>'+currentSsid+'</div>' +"
"    '<div class=\"status-line\"><strong>IP</strong>'+(data.ip || '-')+'</div>' +"
"    '<div class=\"status-line\"><strong>mDNS</strong>'+(data.sta_connected ? data.mdns : 'Disponivel apos conectar')+'</div>' +"
"    '<div class=\"status-line\"><strong>Modo</strong>'+mode+'</div>' +"
"    '<div class=\"status-line\"><strong>Mensagem</strong>'+(data.last_error || '-')+'</div>';"
"}"
"async function refreshStatus(){"
"  try{"
"    const res=await fetch('/status');"
"    const data=await res.json();"
"    renderStatus(data);"
"  }catch(e){"
"    document.getElementById('status').textContent='Falha ao ler status: '+e;"
"  }"
"}"
"document.getElementById('wifi-form').addEventListener('submit', async (ev)=>{"
"  ev.preventDefault();"
"  const form=new FormData(ev.target);"
"  const body=new URLSearchParams(form);"
"  setNotice('Testando conexao. As credenciais so serao salvas se funcionar.');"
"  const res=await fetch('/wifi',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body});"
"  setNotice(await res.text());"
"  refreshStatus();"
"});"
"document.getElementById('toggle-password').addEventListener('click', ()=>{"
"  const input=document.getElementById('password');"
"  const button=document.getElementById('toggle-password');"
"  const showing=input.type==='text';"
"  input.type=showing ? 'password' : 'text';"
"  button.setAttribute('aria-label', showing ? 'Mostrar senha' : 'Ocultar senha');"
"  button.setAttribute('title', showing ? 'Mostrar senha' : 'Ocultar senha');"
"  button.innerHTML=showing"
"    ? \"<svg viewBox='0 0 24 24' aria-hidden='true'><path d='M2 12s3.5-6 10-6 10 6 10 6-3.5 6-10 6-10-6-10-6Z'/><circle cx='12' cy='12' r='3'/></svg>\""
"    : \"<svg viewBox='0 0 24 24' aria-hidden='true'><path d='M2 12s3.5-6 10-6 10 6 10 6-3.5 6-10 6-10-6-10-6Z'/><circle cx='12' cy='12' r='3'/><path d='M4 20 20 4'/></svg>\";"
"});"
"document.getElementById('forget-wifi').addEventListener('click', async ()=>{"
"  setNotice('Removendo configuracao de Wi-Fi...');"
"  const res=await fetch('/wifi/forget',{method:'POST'});"
"  setNotice(await res.text());"
"  refreshStatus();"
"});"
"document.getElementById('cmd-form').addEventListener('submit', async (ev)=>{"
"  ev.preventDefault();"
"  const command=document.getElementById('command').value;"
"  const res=await fetch('/command',{method:'POST',headers:{'Content-Type':'text/plain'},body:command});"
"  document.getElementById('cmd-result').textContent=await res.text();"
"  refreshStatus();"
"});"
"refreshStatus();"
"setInterval(refreshStatus,3000);"
"</script>"
"</body>"
"</html>";

/**
 * @brief Converte um caractere hexadecimal para valor numerico.
 *
 * @param ch Caractere hexadecimal ASCII.
 * @return Valor numerico correspondente.
 */
static char from_hex(char ch)
{
    if (isdigit((unsigned char)ch)) {
        return (char)(ch - '0');
    }

    ch = (char)tolower((unsigned char)ch);
    return (char)(10 + ch - 'a');
}

/**
 * @brief Decodifica texto no formato URL-encoded.
 *
 * @param dst Buffer de destino.
 * @param dst_len Tamanho do buffer de destino.
 * @param src Texto codificado.
 */
static void url_decode(char *dst, size_t dst_len, const char *src)
{
    size_t di = 0;

    for (size_t si = 0; src[si] != '\0' && di + 1 < dst_len; ++si) {
        if (src[si] == '+') {
            dst[di++] = ' ';
        } else if (src[si] == '%' && isxdigit((unsigned char)src[si + 1]) &&
                   isxdigit((unsigned char)src[si + 2])) {
            dst[di++] = (char)((from_hex(src[si + 1]) << 4) | from_hex(src[si + 2]));
            si += 2;
        } else {
            dst[di++] = src[si];
        }
    }

    dst[di] = '\0';
}

/**
 * @brief Extrai um campo de um corpo `application/x-www-form-urlencoded`.
 *
 * @param body Corpo bruto recebido via POST.
 * @param key Nome da chave procurada.
 * @param out Buffer de saida.
 * @param out_len Tamanho do buffer de saida.
 * @return `true` quando o campo foi encontrado.
 */
static bool form_get_value(const char *body, const char *key, char *out, size_t out_len)
{
    const char *cursor = body;
    const size_t key_len = strlen(key);

    while (cursor && *cursor != '\0') {
        const char *next = strchr(cursor, '&');
        const size_t pair_len = next ? (size_t)(next - cursor) : strlen(cursor);

        if (pair_len > key_len + 1 && strncmp(cursor, key, key_len) == 0 && cursor[key_len] == '=') {
            char encoded[128];
            size_t copy_len = pair_len - key_len - 1;
            if (copy_len >= sizeof(encoded)) {
                copy_len = sizeof(encoded) - 1;
            }
            memcpy(encoded, cursor + key_len + 1, copy_len);
            encoded[copy_len] = '\0';
            url_decode(out, out_len, encoded);
            return true;
        }

        cursor = next ? next + 1 : NULL;
    }

    if (out_len > 0) {
        out[0] = '\0';
    }
    return false;
}

/**
 * @brief Responde com a pagina HTML principal.
 *
 * @param req Requisicao HTTP atual.
 * @return Resultado da resposta HTTP.
 */
static esp_err_t root_get_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

/**
 * @brief Retorna o estado atual do Wi-Fi em JSON.
 *
 * @param req Requisicao HTTP atual.
 * @return Resultado da resposta HTTP.
 */
static esp_err_t status_get_handler(httpd_req_t *req)
{
    wifi_manager_status_t status;
    char json[512];

    wifi_manager_get_status(&status);
    snprintf(json,
             sizeof(json),
             "{\"ap_ssid\":\"%s\",\"saved_ssid\":\"%s\",\"has_credentials\":%s,"
             "\"pending_ssid\":\"%s\",\"has_pending_credentials\":%s,"
             "\"sta_connected\":%s,\"retry_count\":%d,\"last_error\":\"%s\","
             "\"ip\":\"%s\",\"mdns\":\"%s\"}",
             status.ap_ssid,
             status.saved_ssid,
             status.has_credentials ? "true" : "false",
             status.pending_ssid,
             status.has_pending_credentials ? "true" : "false",
             status.sta_connected ? "true" : "false",
             status.retry_count,
             status.last_error,
             status.ip,
             status.mdns);

    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

/**
 * @brief Recebe SSID e senha enviados pelo formulario principal.
 *
 * @param req Requisicao HTTP atual.
 * @return Resultado da resposta HTTP.
 */
static esp_err_t wifi_post_handler(httpd_req_t *req)
{
    if (req->content_len <= 0 || req->content_len > 256) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Corpo invalido");
        return ESP_FAIL;
    }

    char body[257];
    int received = httpd_req_recv(req, body, req->content_len);
    if (received <= 0) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Falha ao ler corpo");
        return ESP_FAIL;
    }
    body[received] = '\0';

    char ssid[WIFI_MANAGER_MAX_SSID_LEN + 1];
    char password[WIFI_MANAGER_MAX_PASS_LEN + 1];

    form_get_value(body, "ssid", ssid, sizeof(ssid));
    form_get_value(body, "password", password, sizeof(password));

    esp_err_t err = wifi_manager_submit_credentials(ssid, password);
    if (err != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "SSID obrigatorio");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    return httpd_resp_sendstr(req, "Teste iniciado. Se conectar, o ESP salva a nova configuracao.");
}

/**
 * @brief Apaga a rede salva e desconecta a STA.
 *
 * @param req Requisicao HTTP atual.
 * @return Resultado da resposta HTTP.
 */
static esp_err_t wifi_forget_post_handler(httpd_req_t *req)
{
    esp_err_t err = wifi_manager_forget_credentials();
    if (err != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Falha ao limpar credenciais");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    return httpd_resp_sendstr(req, "Rede esquecida. O portal continua pronto para nova configuracao.");
}

/**
 * @brief Recebe comandos simples enviados pela interface web.
 *
 * @param req Requisicao HTTP atual.
 * @return Resultado da resposta HTTP.
 */
static esp_err_t command_post_handler(httpd_req_t *req)
{
    if (req->content_len <= 0 || req->content_len > 128) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Comando invalido");
        return ESP_FAIL;
    }

    char command[129];
    int received = httpd_req_recv(req, command, req->content_len);
    if (received <= 0) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Falha ao ler comando");
        return ESP_FAIL;
    }
    command[received] = '\0';

    ESP_LOGI(TAG, "Comando recebido via HTTP: %s", command);
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    return httpd_resp_sendstr(req, "Comando recebido pelo ESP.");
}

/**
 * @brief Sobe o servidor HTTP e registra as rotas do portal.
 *
 * @return ESP_OK em caso de sucesso.
 */
esp_err_t web_portal_start(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.uri_match_fn = httpd_uri_match_wildcard;

    ESP_ERROR_CHECK(httpd_start(&s_http_server, &config));

    httpd_uri_t root = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = root_get_handler,
        .user_ctx = NULL,
    };

    httpd_uri_t status = {
        .uri = "/status",
        .method = HTTP_GET,
        .handler = status_get_handler,
        .user_ctx = NULL,
    };

    httpd_uri_t wifi = {
        .uri = "/wifi",
        .method = HTTP_POST,
        .handler = wifi_post_handler,
        .user_ctx = NULL,
    };

    httpd_uri_t wifi_forget = {
        .uri = "/wifi/forget",
        .method = HTTP_POST,
        .handler = wifi_forget_post_handler,
        .user_ctx = NULL,
    };

    httpd_uri_t command = {
        .uri = "/command",
        .method = HTTP_POST,
        .handler = command_post_handler,
        .user_ctx = NULL,
    };

    ESP_ERROR_CHECK(httpd_register_uri_handler(s_http_server, &root));
    ESP_ERROR_CHECK(httpd_register_uri_handler(s_http_server, &status));
    ESP_ERROR_CHECK(httpd_register_uri_handler(s_http_server, &wifi));
    ESP_ERROR_CHECK(httpd_register_uri_handler(s_http_server, &wifi_forget));
    ESP_ERROR_CHECK(httpd_register_uri_handler(s_http_server, &command));
    return ESP_OK;
}
