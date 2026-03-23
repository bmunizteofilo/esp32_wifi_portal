# ESP32-S3 Wi-Fi Configuration Portal

Portal de provisionamento Wi-Fi para ESP32-S3, com interface web embarcada, modo `AP+STA`, persistência em `NVS`, acesso por `mDNS` e base pronta para controle do dispositivo via HTTP.

## Motivation

Em produtos embarcados, um dos maiores atritos de uso acontece na primeira configuração de rede. Pedir que o usuário recompile firmware, altere constantes em código ou use ferramentas externas para provisionar Wi-Fi cria uma experiência frágil e pouco escalável.

Este projeto foi criado para resolver esse problema de forma prática:

- o ESP32-S3 sobe uma rede Wi-Fi própria para configuração inicial
- o usuário entra nessa rede com celular ou notebook
- abre uma página local no navegador
- informa `SSID` e senha da rede principal
- o dispositivo testa a conexão antes de salvar
- quando conectado, passa a responder também em `http://esp32.local`

O resultado é uma base profissional para produtos que precisam de onboarding simples, reconfiguração remota e uma camada web local para comandos e diagnóstico.

## What This Project Does

O firmware implementa os seguintes comportamentos:

- sobe um `SoftAP` de configuração com o SSID `ESP32S3-Setup`
- mantém o ESP em modo `AP+STA`
- hospeda uma interface HTML local em `http://192.168.4.1`
- recebe credenciais Wi-Fi pelo navegador
- testa novas credenciais antes de gravá-las na `NVS`
- salva a configuração somente após conexão bem-sucedida
- expõe um endpoint de status em JSON
- expõe um endpoint simples para envio de comandos
- publica o hostname local via `mDNS` em `http://esp32.local`
- permite esquecer a rede salva e voltar ao estado de provisionamento

## Features

- `ESP-IDF` com arquitetura modular em C
- Provisionamento Wi-Fi via navegador
- `SoftAP + Station` simultâneos
- Persistência de credenciais em `NVS`
- `mDNS` para acesso sem IP após conexão
- Status em tempo real via polling HTTP
- Botão para mostrar/ocultar senha
- Botão para desconectar e esquecer a rede atual
- Mensagens amigáveis para falhas de conexão
- Base pronta para expansão com controle de hardware

## User Flow

### First-time setup

1. O ESP32-S3 inicializa.
2. A `NVS` é carregada.
3. Se não houver credenciais salvas, o dispositivo sobe apenas o portal de configuração em `AP+STA`, com a STA sem conexão ativa.
4. O usuário se conecta à rede `ESP32S3-Setup`.
5. O usuário abre `http://192.168.4.1`.
6. O usuário informa `SSID` e senha da rede principal.
7. O firmware testa a nova credencial.
8. Se a conexão der certo, as credenciais são gravadas na `NVS`.
9. O portal continua disponível e o dispositivo passa a responder também em `http://esp32.local`.

### Boot with saved credentials

1. O ESP32-S3 inicializa.
2. As credenciais salvas são lidas da `NVS`.
3. O `SoftAP` de configuração é criado.
4. A interface `STA` tenta conectar automaticamente na rede principal.
5. Se receber IP, o serviço `mDNS` é iniciado.
6. Se a conexão falhar, o portal continua acessível em `192.168.4.1`.

### Reconfiguration flow

1. O usuário acessa a página.
2. Envia uma nova credencial.
3. O firmware entra em modo de teste com credencial pendente.
4. Se a nova rede conectar, ela substitui a credencial antiga na `NVS`.
5. Se falhar, a credencial anterior permanece preservada.

### Forget current network

1. O usuário clica em `Desconectar e esquecer rede`.
2. O firmware apaga `SSID` e senha da `NVS`.
3. A STA é desconectada.
4. O portal permanece ativo no `SoftAP`.
5. O dispositivo fica pronto para nova configuração.

## Architecture Overview

O projeto foi dividido em módulos para separar responsabilidades:

- `main.c`
  Responsável apenas pela inicialização de alto nível.
- `wifi_manager.c / wifi_manager.h`
  Responsáveis pelo estado de rede, credenciais, eventos Wi-Fi, `NVS` e `mDNS`.
- `web_portal.c / web_portal.h`
  Responsáveis pelo HTML, endpoints HTTP, parsing de formulário e integração com o gerenciador de Wi-Fi.

Essa divisão foi pensada para facilitar manutenção, testes e evolução do projeto.

## File Structure

```text
.
├── CMakeLists.txt
├── README.md
├── EXPLICACAO_CODIGO.txt
├── dependencies.lock
├── sdkconfig
└── main
    ├── CMakeLists.txt
    ├── idf_component.yml
    ├── main.c
    ├── wifi_manager.h
    ├── wifi_manager.c
    ├── web_portal.h
    └── web_portal.c
```

## Module Responsibilities

### `main/main.c`

Arquivo mínimo de bootstrap.

Responsabilidades:

- inicializar `NVS`
- tratar recuperação de `NVS` inconsistente
- iniciar o módulo de Wi-Fi
- iniciar o portal web
- manter a aplicação viva

Função principal:

- `app_main()`
  Ponto de entrada da aplicação. Faz a orquestração de startup.

### `main/wifi_manager.h`

Contrato público do gerenciamento de Wi-Fi.

Responsabilidades:

- expor limites de buffers usados no estado
- declarar a estrutura pública `wifi_manager_status_t`
- declarar as funções públicas do módulo

Tipos e funções públicas:

- `wifi_manager_status_t`
  Snapshot do estado atual do subsistema de rede.
- `wifi_manager_init()`
  Inicializa AP, STA, handlers, `NVS` em RAM e fluxo de conexão.
- `wifi_manager_submit_credentials()`
  Recebe nova credencial e inicia o teste de conexão.
- `wifi_manager_forget_credentials()`
  Remove a configuração salva e desconecta a STA.
- `wifi_manager_get_status()`
  Entrega o estado atual para o portal web.

### `main/wifi_manager.c`

Implementação central da lógica de rede.

Responsabilidades:

- ler e salvar credenciais na `NVS`
- gerenciar credenciais pendentes
- controlar o modo `AP+STA`
- reagir a eventos Wi-Fi e IP
- iniciar `mDNS`
- traduzir falhas de conexão para mensagens amigáveis
- fornecer o status consolidado da conectividade

Principais funções internas:

- `wifi_save_credentials()`
  Salva `SSID` e senha na `NVS`.
- `wifi_clear_credentials_nvs()`
  Remove credenciais persistidas.
- `wifi_update_error_message()`
  Atualiza a mensagem de status exibida no portal.
- `wifi_disconnect_reason_to_str()`
  Traduz códigos de desconexão do driver Wi-Fi.
- `mdns_start_service()`
  Inicializa o hostname `esp32.local`.
- `wifi_load_credentials()`
  Lê as credenciais salvas e restaura o estado em memória.
- `wifi_event_handler()`
  Núcleo reativo do módulo. Trata eventos do `WIFI_EVENT` e `IP_EVENT`.
- `wifi_apply_sta_config()`
  Aplica a configuração da interface station com credenciais salvas ou pendentes.

Principais funções públicas:

- `wifi_manager_init()`
  Sobe a pilha de rede, cria AP, configura STA e registra handlers.
- `wifi_manager_submit_credentials()`
  Coloca a nova rede em teste sem persistir imediatamente.
- `wifi_manager_forget_credentials()`
  Apaga a configuração salva e limpa a STA.
- `wifi_manager_get_status()`
  Produz um snapshot consumido pela API `/status`.

### `main/web_portal.h`

Contrato público do portal HTTP.

Função pública:

- `web_portal_start()`
  Inicializa o servidor HTTP e registra as rotas.

### `main/web_portal.c`

Implementação da interface web e dos endpoints HTTP.

Responsabilidades:

- servir a página HTML principal
- processar formulários enviados pelo navegador
- transformar o estado de rede em JSON
- integrar interações do frontend com o `wifi_manager`

Principais funções internas:

- `from_hex()`
  Conversão auxiliar para decoding de formulário.
- `url_decode()`
  Decodifica strings no formato URL-encoded.
- `form_get_value()`
  Extrai campos do corpo do formulário HTTP.
- `root_get_handler()`
  Serve a página principal.
- `status_get_handler()`
  Retorna o status da conexão em JSON.
- `wifi_post_handler()`
  Recebe nova credencial Wi-Fi.
- `wifi_forget_post_handler()`
  Apaga a configuração atual.
- `command_post_handler()`
  Recebe comandos simples via HTTP.
- `web_portal_start()`
  Registra todos os endpoints do servidor.

## How the Modules Interact

O relacionamento entre os módulos é intencionalmente simples:

1. `main.c` inicializa `wifi_manager`.
2. `wifi_manager` sobe rede, carrega estado e passa a reagir a eventos.
3. `main.c` inicializa `web_portal`.
4. `web_portal` expõe a interface e chama funções públicas de `wifi_manager`.
5. `wifi_manager` atualiza o estado interno.
6. `web_portal` consulta esse estado para responder `/status`.

Em resumo:

- `main.c` coordena
- `wifi_manager` decide o estado de rede
- `web_portal` apresenta e aciona esse estado

## Runtime State Model

O gerenciador de Wi-Fi trabalha com três conjuntos de dados:

- credencial salva
  Última configuração persistida com sucesso na `NVS`.
- credencial pendente
  Nova credencial em fase de teste, ainda não persistida.
- estado atual
  Conectado, desconectado, testando, contagem de tentativas e última mensagem.

Isso permite um comportamento seguro:

- uma configuração nova não sobrescreve imediatamente uma configuração válida
- se a conexão falhar, o sistema continua acessível pelo portal AP
- o usuário pode corrigir a rede sem “perder” o dispositivo

## HTTP Endpoints

### `GET /`

Retorna a interface HTML principal.

### `GET /status`

Retorna um JSON com o estado atual do Wi-Fi.

Campos relevantes:

- `ap_ssid`
- `saved_ssid`
- `has_credentials`
- `pending_ssid`
- `has_pending_credentials`
- `sta_connected`
- `retry_count`
- `last_error`
- `ip`
- `mdns`

### `POST /wifi`

Recebe:

- `ssid`
- `password`

Comportamento:

- valida o `SSID`
- envia a nova credencial para teste
- só salva se a conexão for concluída com sucesso

### `POST /wifi/forget`

Comportamento:

- remove credenciais da `NVS`
- desconecta a STA
- mantém o AP ativo para reconfiguração

### `POST /command`

Recebe um comando textual simples.

Hoje:

- registra o comando no log
- responde confirmação textual

Esse endpoint existe como base para futura integração com hardware.

## Wi-Fi and Provisioning Strategy

O projeto usa `WIFI_MODE_APSTA`, o que significa:

- o dispositivo mantém sua própria rede de configuração
- ao mesmo tempo tenta operar como station na rede principal

Essa decisão simplifica:

- onboarding inicial
- recuperação após falha de conexão
- reconfiguração em campo

## mDNS Strategy

Depois que a STA recebe IP válido na rede principal, o firmware inicia `mDNS` com:

- hostname: `esp32`
- endpoint: `http://esp32.local`

Enquanto isso não acontece, o acesso garantido continua sendo:

- `http://192.168.4.1`

## Frontend Behavior

O frontend foi mantido propositalmente simples, local e sem dependências externas.

Ele oferece:

- formulário Wi-Fi
- botão de mostrar/ocultar senha
- botão para esquecer rede
- painel resumido de status
- envio de comando simples

Além disso:

- o envio de credenciais usa `fetch`, sem sair da página
- o status é atualizado periodicamente com `GET /status`

## Screenshots

Ainda não há capturas versionadas no repositório.

Sugestão para esta seção no futuro:

- tela inicial do portal em `SoftAP`
- estado `Testando` durante validação de credenciais
- estado `Conectado` com IP e `mDNS`
- ação `Desconectar e esquecer rede`

Quando imagens forem adicionadas, esta seção pode evoluir para algo como:

```text
docs/
└── images/
    ├── portal-home.png
    ├── portal-testing.png
    └── portal-connected.png
```

## Build and Dependencies

### Requirements

- ESP-IDF `v5.5.3`
- target `esp32s3`

### Component dependencies

O projeto utiliza:

- `esp_http_server`
- `esp_wifi`
- `esp_netif`
- `nvs_flash`
- `esp_event`
- `mdns`

O componente `mdns` é declarado via `idf_component.yml` e travado em `dependencies.lock`.

### Build

```bash
idf.py build
```

### Flash

```bash
idf.py -p <PORT> flash monitor
```

## Current Limitations

O projeto já está funcional, mas ainda é uma base de produto e não uma versão final.

Limitações atuais:

- HTML ainda embutido em string C
- sem captive portal
- sem autenticação na página
- endpoint `/command` ainda não aciona hardware real
- sem camada de testes automatizados para os módulos atuais
- hostname `mDNS` ainda fixo

## Suggested Next Steps

- mover HTML/CSS/JS para arquivos externos
- servir estáticos por `SD card` ou `SPIFFS`
- adicionar controle real de GPIO, relé ou atuadores
- implementar reset físico de credenciais
- adicionar captive portal para abertura automática da página
- tornar `hostname` e nome do dispositivo configuráveis
- criar testes para parsing de formulário e lógica de estado

## Roadmap

### Short term

- externalizar o frontend hoje embutido em string C
- adicionar controle real de hardware no endpoint `/command`
- melhorar o diagnóstico visual para erros de autenticação
- atualizar a documentação técnica de acordo com a nova arquitetura modular

### Medium term

- servir arquivos web por `SD card`
- implementar captive portal para onboarding mais transparente
- permitir configuração de `hostname`, nome do dispositivo e SSID do AP
- adicionar reset físico de rede

### Long term

- autenticação da interface web
- WebSocket para comandos em tempo real
- testes automatizados de integração
- painel web mais rico para telemetria e controle

## Contributing

Contribuições são bem-vindas, especialmente em áreas como:

- robustez do fluxo de provisionamento
- melhorias de UX da interface web
- modularização adicional
- integração com hardware real
- documentação e testes

Fluxo sugerido:

1. Crie uma branch para a alteração.
2. Faça mudanças pequenas e coesas.
3. Atualize documentação quando houver alteração de comportamento.
4. Rode `idf.py build` antes de abrir o PR.
5. Descreva claramente o impacto funcional da mudança.

Boas práticas para este repositório:

- preservar a separação entre `wifi_manager` e `web_portal`
- evitar regressões no fluxo de configuração inicial
- manter mensagens de erro compreensíveis para usuário final
- preferir mudanças incrementais e fáceis de revisar

## Changelog

### Current

- projeto reorganizado em módulos `wifi_manager` e `web_portal`
- interface web local com status compacto e responsivo
- credenciais testadas antes de salvar na `NVS`
- suporte a `mDNS` com `http://esp32.local`
- botão para mostrar e ocultar senha
- botão para desconectar e esquecer a rede atual
- documentação Doxygen adicionada aos módulos principais

### Previous baseline

- projeto originado a partir de um exemplo `hello_world` do ESP-IDF
- evolução para portal local de provisionamento Wi-Fi com `AP+STA`

## License

No momento, este repositório ainda não possui um arquivo `LICENSE` dedicado.

Para uso público no GitHub, o recomendado é adicionar explicitamente uma licença, por exemplo:

- `MIT`, se a intenção for máxima simplicidade e adoção
- `Apache-2.0`, se você quiser uma licença permissiva com proteção explícita de patente

Até que isso seja definido, o ideal é considerar o repositório como sem licença explícita para redistribuição.

## Why This Repository Matters

Este repositório não é apenas um exemplo de “página web no ESP32”. Ele serve como uma fundação para produtos embarcados que precisam:

- onboarding simples
- provisionamento local robusto
- fallback de conectividade
- interface web embarcada
- separação de responsabilidades no firmware

Ele foi estruturado para ser compreensível, extensível e pronto para evoluir de protótipo para produto.
