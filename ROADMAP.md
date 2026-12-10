# QLC+ Ultimate — Roadmap

Branch de trabalho: `ultimate`. O código original está preservado no commit `Baseline` da branch `main`.
Detalhes técnicos: [DOCUMENTATION/ULTIMATE_AUDIT.md](DOCUMENTATION/ULTIMATE_AUDIT.md).

> Os títulos das Fases 3 a 13 são uma proposta de organização que o utilizador deve confirmar ou ajustar segundo o pedido original.

## ✅ Concluído
- Fase 0: backup em git (`main` = original, `ultimate` = trabalho) e auditoria inicial (`ULTIMATE_AUDIT.md`).
- Fase 2 (parte): correções de segurança do Web Access (SEC-1/2/3) **compiladas e testadas** em Linux (Qt 6.4, `-Werror`): `webaccesssecurity_test` 15/15.
- Cabos FTDI genéricos (Open DMX): buffer duplo com mutex (sem frames rasgados), `timeBeginPeriod(1)` no Windows (sem busy-loop a 100% CPU), reconexão automática após ~0,5 s sem resposta, contador de reconexões na info do dispositivo. *Compilado; não testado em hardware.*
- Sound-to-light estilo consola: ganho, attack e release por barra nos Audio Triggers (UI 4), guardados no projeto só quando usados (projetos antigos inalterados). Testes `audioenvelope_test` 8/8 e `audiobar_test` 11/11.
- Página web **/live** (embutida no programa, funciona em telemóvel/tablet): modo **DJ** (strobe segurar/liga-desliga com velocidade, blinder, tap tempo → BPM, Grand Master, blackout, grelha de funções por tipo), modo **Teatro** (GO/BACK/STOP de chasers, teclado: Espaço/←/Esc/B) e modo **Testes** (localizar fixture, faders por canal, todas on, release). Strobe/blinder/testes usam fader com prioridade Flashing: ficam por cima do show e o release volta ao estado anterior. Testado: `webaccesslive_test` 12/12 + teste real HTTP/WebSocket.
- Servidor web: pedidos com corpo > 64 MB são cortados (proteção DoS); pedidos HTTP malformados fecham a ligação.
- /live DJ: **cores para todas as fixtures** (12 cores + cor livre; RGB, RGBW, CMY e roda de cores pela cor mais próxima), **strobe por software** (até 12 Hz) para fixtures sem canal de strobe, **botões flash** (segurar = função a fundo). Os valores do Live forçam-se por cima do HTP (flag Override). Testado: `webaccesslive_test` 18/18 + teste real (strobe 255/0 por cima de cena a 100, flash 0→100→0).
- /live DJ: **moving heads** (posições centro/cima/baixo/esquerda/direita/leque, movimentos círculo/oito/onda com tamanho, velocidade e desfasamento entre cabeças, pan/tilt 16-bit) e **efeitos de dimmer** (chase, onda, aleatório, pulso) sincronizados ao BPM do TAP. Testado: `webaccesslive_test` 23/23, página validada em DOM simulado, pulso real a 120 BPM.
- /live: **grupos e seleção** (barra com os Fixture Groups do projeto + escolha fixture a fixture; cada efeito fica com os alvos escolhidos quando foi ligado; cor por fixture, ex. frente vermelha + trás azul) e **STORE → cena** (grava o look atual, incluindo movimento congelado, como Scene nova). Testado: `webaccesslive_test` 25/25 + Store real com o programa a correr.
- /live Teatro: **cue stack com tracking** (cues 1, 1.5, 2…; só grava o que muda; fade de entrada e de saída separados; follow automático; notas por cue; GO/BACK/IR/RELEASE; barra de progresso; folha de cues com edição). Guarda-se no projeto como Chaser normal (nota do passo = `número|nome|notas`). Testado: `theatrecueengine_test` 9/9, `webaccesslive_test` 26/26 (incl. gravar/ler projeto) e playback real (0→200 em 1 s, 200→60 em 2 s, BACK e RELEASE limpos).
- **Pré-peça agendada** (tipo Agenda do grandMA): cor (7 cores + qualquer), nível e fade; ACENDER AGORA / APAGAR; «acender às» e «apagar às» guardados no projeto (`live.agenda`, máx. 10, hora HH:mm validada, verificado a cada 5 s, uma vez por minuto; não acende por cima de uma peça a tocar). Só nas luzes da peça (não as «Fora da peça»). Misturada por cima da cue: um GO faz crossfade da pré-peça para a cue sem passar por preto; «Começar peça» apaga-a com o fade dele antes da cue 1. `preshow|on|#cor|nível|s`, `preshow|off|s`, `agenda|get/set`; campo 15 do cuestate; «PRÉ-PEÇA» no /deixas. Testado: 59/59, fuzz e Chrome real (disparou sozinha às 16:28:03).
- **Ecrã de deixas para o som** (`/deixas`, só leitura: só envia `cueview`; peça, cue N/total, AGORA com a deixa e barra, PRÓXIMA com a deixa em grande, mais 2 a seguir, relógios da peça e da cue, faixas de intervalo / «a peça começa em», ENSAIO/BLACKOUT/HOLD, pisca a verde a cada mudança; antes de começar mostra a lista do Guião), **▶ Começar peça** (`cuestart|fid|fade|espera`: a luz de serviço sai em fade, espera, tira o blackout e vai à cue 1; para o intervalo; 2.º toque cancela; contagem no Teatro, modo espetáculo e /deixas; campo 14 do cuestate) e **cascata por zona** (`cascade` em segundos em cada cena do Guião, negativo = da última zona para a primeira; guardada na nota do passo como `cascade=id:ms,...`; o motor do Teatro atrasa cada luz; fades rápidos e BACK ignoram; campo no editor da página e do QLC+5; aparece na folha de cues). Testado: 57/57 + 13/13 do motor, Chrome real (2 páginas) e QLC+5 real.
- Funções vistas noutras mesas: **fade a preto** tipo «panic» do QLab (o Grand Master desce em 1/3/5/8 s e acaba em blackout com o GM reposto; 2.º toque = preto já; BLACKOUT a meio cancela; `panic|s`), **sneak** do ETC Eos (o que o telemóvel mostra vai a fade para o que a cue em palco manda e depois devolve os canais; botões SNEAK no Luzes, ↩ DEVAGAR na barra «o telemóvel está a controlar» e no Teatro; `sneak|s`), **IR para a cue em X s** do Eos (`cuegotonum|fid|nº|s`, vazio = fade da cue) e **bloqueio com PIN** tipo Lightkey (🔒 no topo, teclado de 4 números, aguenta recarregar a página, `/live?desbloquear` se esquecer). Testado: 56/56 e Chrome real.
- Teatro: **GO à mão** (fader no modo espetáculo e no Teatro: o primeiro movimento dá GO à próxima cue à espera do fader, que leva o crossfade até 100%; soltar a meio deixa a transição parada; `cuemanualgo|fid|nível`), **intervalo / cronómetro** com os minutos que se escolhem (+/−1 min, parar, luz de serviço opcional que volta ao que estava, faixa grande no modo espetáculo que fica laranja no último minuto e pisca a vermelho a contar o atraso, vibra no telemóvel; `interval|start|s|luz`, `add`, `stop`; campos 11–13 do cuestate) e **registo do espetáculo** (cada mudança de cue com hora, GO/BACK/salto, intervalos; começa no 1.º GO, acaba no RELEASE, guarda os últimos 10 em `live.showlog`; relatório imprimível `/showlog/<id>/<n>` com duração total, sem intervalo, por ato, cue a cue e diferença para a média dos ensaios). Testado: 55/55 e Chrome real com a Festa.
- Teatro: **palco virtual AGORA / A SEGUIR** (o pano preto iluminado por baixo com a cor e o brilho de cada luz: agora a partir do DMX que sai, a seguir a partir das zonas do Guião ou dos valores da próxima cue; ordem da aba Palco), **modo espetáculo** em ecrã inteiro (GO gigante, cue atual, próxima cue com a deixa em grande, fade e efeito, os dois palcos, BACK/HOLD/BLACKOUT, ecrã sempre ligado, sair só a manter 1 s) e **✅ verificar peça** antes do espetáculo (saídas DMX, endereços, blackout/GM, cues vazias, iguais à anterior, números repetidos, sem deixa, fades muito longos, follow na última cue, strobe rápido, Guião mudado depois do Criar no QLC+, notas de ensaio por resolver, projeto por gravar). Comandos `cuepreview|fid` e `showcheck|fid`. Testado: 54/54 e Chrome real com o projeto da Festa.
- Teatro: **modo ensaio** (cronometra cada cue até ao GO seguinte, sem contar saltos nem BACK; último tempo e média; notas rápidas na cue em palco com ✓/apagar; histórico dos últimos 10 ensaios; **fades rápidos** opcionais que saltam sem fade, desligados sozinhos ao sair do ensaio; guardado no projeto em `live.rehearsal`) e **folha de cues para imprimir** (`/cuesheet/<id>` e botão 🖨 no Guião do QLC+5: nº, nome, deixa, cor por zona com nome da cor, efeito, nível, fade, tempo de ensaio, notas, coluna ✓; legenda das zonas; A4). Corrigido: nomes "3.º ano" perdiam o número. Testado: `webaccesslive_test` 53/53, Chrome real (ensaio, notas, folha) e QLC+5 real (botão gera e abre a folha).
- Teatro (extra): **HOLD/RESUME** do fade (congela também os follows), **crossfade manual** com fader (cada GO espera pelo fader; follows correm a tempo), **delay** por cue, **IR para cue** por número, **UPDATE** da cue em palco, **pré-visualização blind** do look completo de uma cue, **relógio** do espetáculo e da cue, **proteção contra GO duplo** (400 ms) e **luz de serviço** (tudo a branco, por cima de tudo, sem strobe). Testado: `theatrecueengine_test` 12/12, `webaccesslive_test` 27/27 e real (fader 0/50/100 % → 0/100/200, HOLD congela, luz de serviço 255).
- /live **Palco** (planta 2D: arrastar luzes, zonas com nome/cor/tamanho, 9 zonas padrão Fundo/Meio/Proscénio × PD/Centro/PE; tocar numa zona seleciona as luzes lá dentro; cores e localizar direto no palco) e **Guião** (colar texto ou carregar .txt, apontamentos por linha com cue, zona e nota; tocar na cue faz GOTO; tocar na zona seleciona as luzes; segue a cue atual a verde e a próxima a amarelo; apontamentos reencontram a linha se o texto mudar). Guardado no projeto em `<ExtraData>` (novo no Doc, retrocompatível). Testado: `doc_test` 32/32, `webaccesslive_test` 28/28, página em DOM simulado.
- **Guardar automático e versões** (estilo Word): autosave 30 s depois de cada mudança, agora também em modo Operate; antes de cada Gravar fica uma cópia "manual"; de 5 em 5 minutos o autosave vira versão "auto" (20 de cada tipo, pasta `<projeto>.qxw versoes`); ao abrir um projeto com autosave mais recente pergunta se queres recuperar; projetos nunca gravados recuperam no arranque; botão **Versões anteriores** para abrir qualquer versão sem perder o trabalho atual. Testado: `projectbackup_test` 8/8 e real em Operate (autosave + versão criados).
- **Build corrigida**: o Music Reactive do outro agente não estava no CMake do `qlcplusaudio` (a ligação falhava em Qt 6) e os testes dele não estavam registados. Corrigido; `audioreactive` 13/13, `musicreactive` 14/14, `sceneassistant` 17/17, `musicreactivewindow` 3/3, `sceneassistantdialog` 5/5.
- /live **Ferramentas**: diagnóstico "esta luz não acende" (universos com luzes mas sem saída, endereços sobrepostos, luzes fora dos 512, blackout ligado, Grand Master em baixo), **monitor DMX** dos 512 canais em tempo real (toque num canal = a que luz pertence) e **percorrer luzes** uma a uma para identificar qual é qual. Testado: `webaccesslive_test` 29/29 + real.

## 🔄 Em curso
- **Fase 1 — Estabilização**: ambiente de build Linux (WSL Ubuntu 24.04 ≈ Linux Mint 22), compilação com Qt 6 + CMake + Ninja, `unittest.sh` a passar e falhas reais corrigidas. *Bloqueado: a distro WSL está avariada e a instalação de uma nova aguarda aprovação.*
- **Fase 2 — Correções críticas**: segurança do Web Access (RCE via projeto + `systemcommand`, validação de Origin no WebSocket, leitura arbitrária de ficheiros, path traversal), com testes automáticos. Depois, bugs do engine com teste de regressão (issues 2044, 2152, 1145, 786, 2267).

## 📋 Planeado
| Fase | Tema |
|---|---|
| 3 | Endurecimento do Web Access: hash PBKDF2, comparação em tempo constante, rate limiting, bind configurável, limite de tamanho do corpo, TLS opcional |
| 4 | Desempenho do engine: métricas de jitter do MasterTimer, benchmarks (`universeperf`), otimização de fades e RGB scripts |
| 5 | Fiabilidade ao vivo: auto-save, backups rotativos, recuperação após crash, watchdog de saídas |
| 6 | Correções de UI 4 (QtWidgets) e qmlui (crashes 2023, 2265, 2238, 2059) |
| 7 | UI/UX: temas, escalamento HiDPI/multi-ecrã, atalhos de teclado (1443), acessibilidade |
| 8 | Funcionalidades de consola: cue lists avançadas (tracking, autofollow), executores, playbacks |
| 9 | Timecode: sincronização LTC/MTC no Show Manager (1221) |
| 10 | Modos de mistura (blending) em Chaser, Sequence, Scene e RGB Matrix (2154, 2067) |
| 11 | Protocolos: RDM, melhorias Art-Net/sACN (passthrough 1419), Enttec Pro MK2 input (2264) |
| 12 | API remota documentada (REST/WebSocket JSON) e Web UI moderna |
| 13 | Empacotamento e lançamento: build nativo Windows (MSYS2/llvm-mingw), .deb para Mint, CI e documentação de utilizador |

## QLC+ 5 (qmlui) — paridade com o QLC+ 4
- Envelope de áudio (ganho/ataque/release) nas barras do Audio Triggers (botão de onda nas propriedades).
- Autosave com versões: cópia antes de cada gravação, snapshot a cada 5 min, menu Ficheiro → "Previous versions...".
- Recuperação: ao abrir um projeto com autosave mais recente aparece a pergunta para recuperar.
- /live (DJ, Teatro, Palco, Guião, Testes, Ferramentas) já é comum aos dois.
- Music Reactive (menu ⋮ → "Music Reactive"): fonte de áudio, medidores graves/médios/agudos/volume, LED de batida, BPM, sensibilidade, ganho automático, limiar, sincronizar tempo, regras Flash/Toggle/Intensidade. Mesma config do projeto que o QLC+ 4.
- Scene Assistant (menu ⋮ → "Scene Assistant"): motor local offline ou Claude (chave API partilhada com o QLC+ 4); propõe cenas/chasers/EFX/coleções e cria-as no Function Manager.
- ClaudeSceneBackend passou para o engine (sceneassistant.h), usado pelo 4 e pelo 5.
- Botões à vista: QLC+ 5 barra de cima → "Live", "Music", "Assistant"; QLC+ 4 barra de ferramentas → Live console (Ctrl+Shift+L). O Live liga o servidor web sozinho e abre /live no browser.
- Scene Assistant: cores no plural, "pars vermelhos e moving heads azuis" separa por tipo, strobe/piscar, chaser/festa sem cores = arco-íris, moving heads com pan/tilt fora das cabeças agora reconhecidos.
- /live 100% responsivo: no telemóvel as abas ficam em baixo (com ícones), "Dimmer geral" (grand master) + BLACKOUT sempre visíveis no topo.
- Nova aba "Luzes" (a primeira): escolhe uma luz (ou várias / todas / por grupo), intensidade 0-100% com atalhos, 12 cores + cor livre, Localizar, Largar. Comando servidor fxset|ids|color/level/release e looks.
- Ajuda "Como usar" em cada aba (fecha-se e fica lembrado).
- Music Reactive (Windows, System sound): o áudio do WASAPI vai em lotes para o ecrã e os temporizadores não congelarem (barras paradas, "No audio arriving", Stop sem efeito).
- Luzes: tom/saturação contínuos, branco quente↔frio, 8 efeitos por luz (strobe, respirar, arco-íris, vela, fogo, relâmpago, polícia) com velocidade, transições 0–5 s, Memórias (looks guardados no projeto, chamados com um toque, sincronizados entre telemóveis).
- Cues e STORE gravam o que está em palco (cenas, VC, Simple Desk e Live).
- Linha de comandos estilo grandMA (aba ⌨️ Comandos).
- Executores (aba 🎚️): páginas de 10 faders com GO/FLASH, ligados a cenas, chasers, memórias ou peças.
- Fader "Todas as luzes": acende todas as luzes de uma vez; o Dimmer geral fica como teto.
- Leitor com as luzes (/player): o PC do som toca a música no browser e o Show do QLC+ segue pela rede (timecode simples).
- Show Manager profissional: ritmo detetado da música (grelha exata + marcadores das partes), encaixe nas batidas, loop, atalhos, luzes geradas a partir da música, gravação ao vivo com pads.
- Guião → Luzes também dentro do QLC+ 5 (menu Guião), com cenas editáveis antes de criar.
- 🎛️ CRIAR NO QLC+: cenas do guião viram Scenes/Sequences + cue list 🎬 editáveis no QLC+; o Teatro toca cues de funções.
- Guião → Luzes (regras locais ou IA), PRÓXIMA CENA, memórias 🎬; 🎲 Surpresa na Caverna. Só QLC+ 5 daqui em diante.
- Cores como no QLC+ (macros desligadas, RGB puro), dimmer da página junta-se ao QLC+ e botão DEVOLVER AO QLC.
- Efeitos novos: ping-pong, alternado, encher, faíscas, rampa, saltar cores, onda de cor.
- Efeitos ao ritmo (♪ AO RITMO + TAP) e cores rápidas na Caverna.
- Linha de comandos: `Executor 3 At 50`, `Executor 3 Go`, `Bpm 120`, `Sync On`.
- Modo Caverna (🦇): ecrã cheio para o espetáculo, ecrã sempre ligado, sair a segurar 1 s.
- Luz de sala (🚨): tudo a branco 100% acima de tudo; volta ao estado anterior ao desligar.
- 🤖 Piloto automático: muda cores e efeito sozinho ao ritmo (1/2/4/8/16 compassos, estilos Festa/Calmo/Mistura), nunca repete a cor; nas luzes escolhidas ou em todas (Caverna). Comandos `Auto On 8 Festa`, `Auto Next`, `Auto Off`.
- BUILD ⇢ DROP: segurar acelera o strobe durante 8 batidas; largar = tudo a fundo uma batida e look novo (o piloto recomeça a frase no drop). Comando `Drop`.
- Correção: canais LTP (strobe, macros de cor) largados pelo Live voltam ao valor por defeito — antes a luz podia ficar a piscar depois de DEVOLVER.
- Guião: **zonas de luzes** (até 4, com nome; cada cue tem uma cor por zona; luz nova entra na zona 1; "Fora da peça" para luzes que as cues não tocam). Sem zonas fica a regra antiga (uma sim, uma não).
- Guião: **editor de cues completo** no QLC+5 (janela Guião) e no /live (aba Guião): nome, deixa, cor por zona (paleta, off ou qualquer cor), efeito, velocidade, nível, fade; subir/descer, duplicar, nova cue a seguir, apagar.
- Guião: **📷 gravar a cue a partir do palco** — lê o que está a sair e guarda a cor de cada zona e o nível (comando `designcapture|n`).
- Teatro: **retomar** — cada GO fica guardado fora do projeto; se o QLC+ fechar a meio, ao abrir a peça aparece "⟲ RETOMAR NA CUE n" (12 h; RELEASE esquece).
- Correção: recriar a peça (mesmo id da cue list e das funções) com o Teatro a correr continuava a tocar os looks antigos; agora compara o conteúdo das cues, fica na mesma cue e toca o look novo.
- Correção: a página /live apagava as zonas ao guardar o guião (só guardava título, texto, notas e cues).
- Correção: cues com efeito (Sequence) no Teatro e na lista de cues nativa já não levam o fade da cue em cada passo (os saltos de cor ficavam um arco-íris lento).
- Correção: o monitor DMX do /live lia a trama a meio do tick e mostrava zeros soltos; agora lê a última trama enviada.
- Correção: instalador Windows sem `libwinpthread-1.dll` — o plugin de áudio não carregava (sem MP3/WAV no Show Manager). O CI agora verifica as DLLs e descodifica um MP3 de teste.
