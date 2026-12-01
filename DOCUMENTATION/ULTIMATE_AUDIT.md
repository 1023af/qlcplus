# QLC+ Ultimate — Auditoria técnica

Data: 2026-12-01 · Base: snapshot do código em `qlcplus-master` (versão declarada 4.14.5 / 5.4.0 GIT), commit `b6f10fc` da branch `main` local.

Legenda de estado:
- **CONFIRMADO**: verificado por leitura do código e/ou reproduzido num teste.
- **SUSPEITO**: indício forte, mas ainda não reproduzido.
- **UPSTREAM**: issue aberta no GitHub `mcallegari/qlcplus` que ainda não verifiquei localmente.
- **JÁ CORRIGIDO**: correção já presente neste snapshot.

> Limitação honesta: nesta primeira passagem **ainda não houve compilação** (o PC não tem Qt/CMake e a distro WSL "Ubuntu" está avariada). Por isso, todos os itens "CONFIRMADO" foram confirmados **por leitura de código**. Nenhum foi ainda reproduzido em execução. Ver §9.

---

## 1. Arquitetura

| Módulo | Ficheiros | Linhas (aprox.) | Papel |
|---|---|---|---|
| `engine/src` | 149 | 53 k | Núcleo: `Doc`, `Fixture`, `Function` (Scene, Chaser, Sequence, EFX, RGBMatrix, Collection, Show, Script, Audio, Video), `MasterTimer`, `Universe`, `GenericFader`, `InputOutputMap` |
| `engine/audio` | 46 | 8 k | Captura/reprodução áudio, espectro, beat tracking |
| `engine/test` | 131 | 32 k | Testes unitários QtTest (≈70 suites) |
| `ui/src` | 244 | 80 k | UI QLC+ 4 (QtWidgets): editores, Virtual Console, Simple Desk, Show Manager |
| `qmlui` | 418 | 145 k | UI QLC+ 5 (QML/Qt Quick + Qt3D): vistas 2D/3D, Tardis (undo/redo), editores |
| `webaccess` | 28 | 9 k | Servidor HTTP/WebSocket próprio (`qhttpserver` + `http_parser`), Web VC, Simple Desk, configuração |
| `plugins` | 198 | 38 k | E/S: Art-Net, E1.31/sACN, OSC, MIDI, DMX USB (FTDI/Enttec), uDMX, HID, OLA, OS2L, GPIO, SPI, UART, Velleman, Peperoni, Loopback, Dummy |
| `fixtureeditor`, `launcher`, `hotplugmonitor`, `main` | — | — | Editor de fixtures, launcher macOS, hotplug USB, ponto de entrada QLC+ 4 |

Fluxo em tempo real: `MasterTimer` (thread própria, 50 Hz por omissão; `mastertimer-unix.cpp` / `mastertimer-win32.cpp`) → `timerTick()` de cada `Function` ativa e de cada `DMXSource` → `GenericFader`/`FadeChannel` escrevem em `Universe` → `InputOutputMap` despacha cada universo para o `OutputPatch` → plugin.

Build: CMake ≥ 3.16, Qt 5 ou Qt 6 (`find_package(QT NAMES Qt5 Qt6)`). A opção `-Dqmlui=ON` compila a UI QML (requer Qt3D e WebSockets). No Windows, o CI oficial usa MSYS2 clang64 + Qt llvm-mingw (`.github/workflows/build.yml`).

Testes: `unittest.sh ui|qmlui [builddir]` copia os recursos e corre `platforms/linux/unittest.sh` (valida as fixtures com `xmllint` e depois corre cada suite em `engine/test`, `ui/test`/`qmlui/test`, `plugins/*/test` e `webaccess/test`). No Windows existe `unittest.bat`.

## 2. Funcionalidades existentes (resumo)

- Funções: Scene, Chaser, Sequence, EFX, RGB Matrix (scripts JS v4 incluídos), Collection, Show (timeline), Script, Audio, Video; Palettes; Channel modifiers; Fixture groups e remapping.
- Consolas: Virtual Console (botões, sliders, XY pad, cue list, speed dial, matrix, frames com páginas, audio triggers, clock, animation); Simple Desk; Grand Master.
- E/S: Art-Net, sACN, OSC, MIDI (incl. MTC/MSC parcial), DMX USB, HID, OLA, OS2L; feedback de input; perfis de input.
- QLC+ 5: vistas 2D/3D com Qt3D, undo/redo (Tardis), Web Access v5.
- Importação de ficheiros Avolites D4, biblioteca de ~146 fabricantes de fixtures.

## 3. Segurança (prioridade máxima)

| ID | Estado | Severidade | Descrição | Local |
|---|---|---|---|---|
| SEC-1 | CONFIRMADO | **Crítica** | **Execução remota de comandos.** Com `-w`/`--web` sem `-wa`, não há autenticação (`m_auth == nullptr`, então `requireAuthLevel` deixa sempre passar). Qualquer cliente na rede pode fazer `POST /loadProject` com um projeto que contenha uma `Script` com `systemcommand:` (`Script::handleSystemCommand` → `QProcess::startDetached`) e iniciá-la por WebSocket (`QLC+API|setFunctionStatus`). | `webaccessbase.cpp:379`, `engine/src/script.cpp:827` |
| SEC-2 | CONFIRMADO | **Alta** | **Sequestro de WebSocket entre sites (CSWSH).** O upgrade para `/qlcplusWS` não valida o cabeçalho `Origin`. Os WebSockets não estão sujeitos a CORS, por isso qualquer página aberta no browser do operador (ou de qualquer máquina na LAN) pode ligar-se a `ws://<ip>:9999/qlcplusWS` e controlar funções, canais e configuração de I/O. Com `-wa`, o browser reenvia as credenciais Basic guardadas em cache. | `webaccessbase.cpp:287,373`, `qhttpserver/*` |
| SEC-3 | CONFIRMADO | **Alta** | **Leitura arbitrária de ficheiros.** Os pedidos `*.jpg/*.jpeg/*.bmp/*.svg` chamam `sendFile(resp, reqUrl, …)` com o caminho do URL tal como vem, ou seja, um caminho absoluto no disco (no Windows, `/c//…` é convertido para `C:\…`). `*.png` tenta o mesmo. Para `*.html/*.js/*.css/*.ico`, `webFilePath(reqUrl.mid(1))` não remove segmentos `..` (`QUrl::setPath` mantém-nos), o que permite sair da pasta web. | `webaccessbase.cpp:200-270, 477-515` |
| SEC-4 | CONFIRMADO | Média | Hash de passwords fraco: SHA-256 de uma só ronda com salt (md5/sha1 continuam aceites); comparação `==` sem tempo constante; Basic auth sobre HTTP sem TLS; sem limite de tentativas. | `webaccessauth.cpp` |
| SEC-5 | CONFIRMADO | Média | Com `-wa` mas sem nenhum utilizador admin no ficheiro de passwords, a autenticação fica **desligada** (`hasAtLeastOneAdmin()==false` → toda a gente é `NOT_PROVIDED_LEVEL` = 100 = super admin). É intencional (bootstrap), mas silencioso. | `webaccessauth.cpp:122` |
| SEC-6 | CONFIRMADO | Média | O servidor escuta em `QHostAddress::Any` sem opção para escutar só em localhost ou numa interface. Não há limite ao tamanho do corpo do pedido (DoS por memória). | `webaccessbase.cpp:174`, `qhttpconnection.cpp` |
| SEC-7 | SUSPEITO | Média | No Windows, `getenv("HOME")` pode ser nulo, e então o ficheiro de passwords por omissão fica em `/.qlcplus/web_passwd` (caminho relativo à raiz da drive). | `webaccessauth.cpp:42` |
| SEC-8 | JÁ CORRIGIDO | — | O upload de fixtures valida o nome do ficheiro (`isPlainUploadedFileName`) e tem teste (`webaccess/test/webaccessupload_test`). Existe também um teste de escaping HTML (`webaccessescaping_test`). | `webaccessupload.cpp` |

### 3.1 Correções em curso (branch `ultimate`, ainda **não compiladas nem testadas**)
- SEC-1: `/loadProject` sem autenticação efetiva recusa (403) projetos com comandos de sistema. Na UI 4 a deteção é do comando `systemcommand` após descodificar entidades XML e percent-encoding. Na UI 5, como os scripts são JavaScript ofuscável, qualquer função Script é recusada. Com `--web-auth` e um admin definido, o comportamento original mantém-se.
- SEC-2: o upgrade WebSocket e todos os pedidos que não são GET exigem `Origin` igual a `Host`. Clientes sem `Origin` (scripts, bridges) continuam a funcionar. *Limitação conhecida:* atrás de um reverse proxy que reescreva o `Host`, o acesso por browser passa a ser recusado.
- SEC-3: os caminhos relativos não podem conter `..`, `\`, `:`, segmentos vazios nem ser absolutos. As imagens por caminho absoluto só são servidas se a página gerada as tiver referenciado (fundos de widgets do VC).
- Testes novos: `webaccess/test/webaccesssecurity_test`. Os testes de webaccess passaram também a correr no `unittest.sh` (antes não corriam).

## 4. Bugs

### 4.1 Issues abertas upstream (GitHub mcallegari/qlcplus, amostra das 40 mais recentes)

| # | Estado | Área | Título (resumo) |
|---|---|---|---|
| 2267 | UPSTREAM | engine/ficheiros | Abrir um script do QLC4 parte todas as referências a nomes de ficheiro |
| 2265 | UPSTREAM | áudio (5.3.1 macOS) | Crash em `setBeatGeneratorType()` ao trocar a fonte de BPM durante captura |
| 2238 | UPSTREAM | qmlui | Scenes com o mesmo nome: renomear/apagar afeta a linha errada |
| 2235 | UPSTREAM | ui | O preview de função pisca a função quando há um slider no VC |
| 2155/2152 | UPSTREAM | engine/show | Funções em Shows não reproduzem bem; Scenes fazem fade num Show sem fade definido |
| 2153 | UPSTREAM | vídeo | A reprodução de vídeo falha ao saltar para a frente e para trás no Show |
| 2059 | UPSTREAM | qmlui | Reordenar funções por drag & drop não funciona |
| 2044 | UPSTREAM | engine | Chasers baseados em Collections fazem crossfade errado |
| 2023 | UPSTREAM | qmlui | Segfault em `VCPage::inputValueChanged` |
| 1798 | confirmado upstream | ui | Ativação de frames em várias páginas |
| 1419 | UPSTREAM | plugin artnet | O passthrough Art-Net → DMX para ao fim de menos de 1 minuto |
| 1145 | confirmado upstream | engine | Não é possível pôr a zero um canal que tem valor por omissão |
| 991 | confirmado upstream | RGB Matrix | Dimmer errado quando um dimmer controla várias heads |
| 786 | confirmado upstream | engine | O fade-out de um canal pode ser interrompido |
| 593 | confirmado upstream | EFX | Pouca precisão do EFX em canais RGB |
| 215 | UPSTREAM | VC | É possível acionar vários botões flash num solo frame |

Plano: reproduzir primeiro as issues do engine (2044, 2152, 1145, 786, 2267) com testes QtTest, que correm sem GUI. As issues de qmlui exigem um build `-Dqmlui=ON` com Qt3D.

### 4.2 Encontrados nesta auditoria
Ver SEC-1 a SEC-7. Bugs funcionais do engine ainda não foram procurados em execução, porque falta o build.

## 5. Desempenho (observações, sem medições ainda)
- O `MasterTimer` corre a 50 Hz fixos. Cada tick percorre todas as funções e fontes ativas sob mutex. Não há métricas de jitter expostas, mas existe `engine/test/universeperf` como base para benchmarks.
- O WebSocket envia mensagens de estado para **todos** os clientes em cada alteração (`sendWebSocketMessage` em ciclo), sem agregação. Com muitos sliders isto pode gerar tráfego elevado.
- `sendFile` lê o ficheiro inteiro para memória em cada pedido, sem cache nem ETag.
- Ainda por medir: custo dos scripts RGB (QJSEngine), número máximo de universos e latência de saída Art-Net/sACN.

## 6. UI/UX
- Há duas UIs mantidas em paralelo (QtWidgets 4.x e QML 5.x), o que duplica o esforço. A qmlui concentra a maioria das issues recentes.
- O Web Access gera HTML por concatenação de strings em C++. Existe um teste de escaping, mas o modelo é frágil.
- Temas: issue 1603 (o tema afeta os widgets do VC); escalamento de ícones em vários ecrãs (2178).

## 7. Funcionalidades profissionais em falta ou parciais
- Sincronização por timecode (LTC/MTC) no Show Manager (issue 1221).
- Modos de mistura (blending) para chasers, sequences e scenes (2154, 2067).
- RDM completo (existe `qlcrdmservice.h`, mas o suporte é parcial).
- Gestão de cues ao estilo de consola (tracking, cue-only, autofollow avançado), executores e playbacks.
- Web Access com TLS, sessões e tokens em vez de Basic auth, API REST/JSON documentada.
- Backup automático e auto-save do projeto, recuperação após crash.
- Telemetria local: latência e jitter do timer, FPS de saída por universo.

## 8. Dívida técnica e compatibilidade
- 48 marcadores TODO/FIXME no código.
- Uso intensivo de `foreach` e de `SIGNAL/SLOT` em strings (sintaxe Qt4). Há código condicional para Qt < 5.10 e Qt 5/6 em paralelo.
- `qhttpserver` embutido e antigo (http_parser), sem limites de tamanho nem validação de Origin.
- A versão do projeto no CMake (`project(... VERSION 4.14.4)`) diverge de `APPVERSION` (4.14.5 / 5.4.0).
- Plataformas: Linux (udev), macOS (IOKit), Windows (MSYS2), Android e iOS (só qmlui). O utilizador usa Windows e Linux Mint, por isso o alvo de testes é Ubuntu 24.04 / Mint 22.

## 9. Ambiente de build (estado em 2026-12-01)
- Windows: sem Qt, CMake, Ninja nem MSYS2. Há VS 2019 Build Tools (MSVC 14.29) e VS 2022 Community (sem C++).
- WSL: a distro "Ubuntu" está registada, mas o disco `ext4.vhdx` desapareceu, por isso não arranca. Falta instalar uma distro nova (Ubuntu-24.04), o que aguarda aprovação do utilizador.
- Decisão do utilizador: build e testes primeiro em Linux (WSL Ubuntu, representativo do Mint). O build nativo Windows fica para depois.

## 10. Prioridades

1. **P0 – Segurança do Web Access**: SEC-1, SEC-2, SEC-3 (Fase 2).
2. **P0 – Build reprodutível e testes verdes** em Linux (Fase 1).
3. **P1 – Bugs do engine com teste de regressão**: 2044, 2152, 1145, 786, 2267.
4. **P1 – Endurecimento do Web Access**: SEC-4 a SEC-7.
5. **P2 – Crashes da qmlui** (2023, 2265) e bugs de UI.
6. **P3 – Funcionalidades profissionais** (timecode, blending, RDM, auto-save).
