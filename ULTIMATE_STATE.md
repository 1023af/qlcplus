# QLC+ Ultimate — estado do projeto

Branch `ultimate` em https://github.com/1023af/qlcplus. Atualizado a cada etapa.
O `ROADMAP.md` tem o histórico das funções. Este ficheiro diz o que está feito,
o que está testado, o que falha e o que vem a seguir.

## Build e testes (último ponto de controlo)

| O quê | Estado |
|---|---|
| QLC+ 5 (qmlui), gcc, `-Werror` | compila |
| QLC+ 4 (ui), gcc, `-Werror` | compila |
| Árvore toda com clang `-Werror` | compila (incluindo `alsamidi`, corrigido) |
| CI GitHub (Windows v5, llvm-mingw, Qt 6.10) | verde; verifica as DLLs do áudio e descodifica um MP3 de teste |
| Testes automáticos (`./unittest.sh qmlui build5`, 90 executáveis) | todos passam; `inputoutputmap` só falha a correr como root (passa como utilizador normal) |
| `webaccesslive_test` | 63/63 (Audio Lab: histórico, conselho de EQ, comandos; zonas, gravar cue do palco, retomar, peça recriada a correr, piloto automático, build/drop, canais LTP largados, leitor sincronizado, Guião → Luzes + funções QLC+, Live, cues, efeitos, memórias, linha de comandos, emergência, executores, fader Todas as luzes, efeitos ao ritmo, cores/macros, devolver ao QLC) |
| `musicreactive_test` / `audioreactive_test` | 14/14 e 13/13 |
| `sceneassistant_test` | 19/19 |

Para correr os testes como no CI: cada `*_test` a partir da pasta da fonte
(ver `/tmp/runtests.sh` na máquina de desenvolvimento; usa `QT_QPA_PLATFORM=offscreen`).

## O que está feito e como foi verificado

**Live (página web `/live`, QLC+ 4 e 5)**: `webaccess/res/live.html`, `webaccess/src/webaccesslive.*`, `theatrecueengine.*`, `livecommandline.*`
- Luzes: seleção, intensidade, cor (fixa, tom/saturação, quente/frio), 8 efeitos, transições, memórias, localizar e largar. Testes unitários, DMX verificado com o QLC+ 5 a correr.
- Comandos (grandMA): ver abaixo. Testes unitários, DMX verificado no browser em ecrã de telemóvel.
- DJ, Teatro (cues com tracking, fades, follow, delay, manual, preview, relógio), Palco 2D, Guião, Testes, Ferramentas (diagnóstico, monitor DMX). Testes unitários.
- Cues e STORE gravam o palco real (universos), não só o programador do Live.
- Telemóvel: abas em baixo, dimmer geral e blackout sempre visíveis. Verificado com screenshots a 390 px e 1366 px.

**Linha de comandos** (`webaccess/src/livecommandline.*`, aba ⌨️ Comandos)
- `Fixture 1 Thru 4 + 6 - 2 At 50`, `Group 1 At Full`, `Fixture "Par 1"`, `At +10`
- `Color Red|#ff8800`, `Effect Fire 60`, `Position Home`
- `Off`, `Clear`, `ClearAll`/`Release`, `Blackout [On|Off]`, `Master 80`, `Fade 2`
- `Go`, `Go-`, `Goto Cue 5`
- `Store Cue 5 "Nome" Fade 2`, `Store Scene "x"`, `Store Memory "x"`, `Memory 2|"x"`
- `Park`, `Unpark`, `Macro 1 = ...; ...`, `Macro 1`, `Macro Delete 1`, `Set $v = 50`
- Aliases PT/EN (F, G, T, @, Cor, Efeito, Gravar…), `;` para encadear, sugestões por contexto, histórico, realce de sintaxe e teclado tátil.
- Tudo passa por `WebAccessLive`: é saída DMX real.

**Executores** (aba 🎚️ Executores, comandos `exfader`/`exgo`/`exflash`/`exstate`/`exrelease`, páginas em `live.exec`)
- 10 por página e várias páginas. Cada executor tem fader, GO e FLASH (a segurar).
- Uma função (cena, chaser, EFX…) arranca com intensidade por override, como no Virtual Console.
- Uma memória dá cor e intensidade por fader (HTP entre executores). O programador do Live tem prioridade.
- Uma peça: o GO passa à cue seguinte.
- Testes unitários. DMX verificado no browser.

**Fader "Todas as luzes"** (barra de cima, Caverna e linha de comandos `All At 60` / `All 0`, comando `alllevel`): acende todas as luzes a branco ao nível escolhido, por cima do show. A 0 larga e as luzes voltam ao show. O **Dimmer geral** (Grand Master) continua a ser um teto: só reduz o que está aceso. Estado: campo 14 do `LIVE|state|`.

**Só QLC+ 5** a partir de agora (pedido do ManoDre): o CI só compila o instalador do QLC+ 5; o QLC+ 4 deixa de receber funções novas.

**✨ Guião → Luzes** (aba Guião + Caverna; `webaccess/src/scriptlighting.*`, comandos `scriptdesign|local/ai|texto` e `designget`): divide o guião em cenas (CENA/ACTO/QUADRO/SCENE/ACT/#, ou parágrafos, máx. 12) e dá a cada cena um look pelo ambiente das palavras (noite, fogo, vela, tempestade, festa, amor, tristeza, dia, natureza, medo, perseguição, magia, tensão, final; PT e EN, sem acentos). Um prompt curto ("terror numa floresta, começa calma e acaba numa festa, 6 cenas") dá um arco: abertura suave, ambientes pela ordem em que são ditos, clímax a fundo, final a apagar. 🤖 COM IA usa a chave da Claude do Assistente de Cenas (`sceneassistant/apikey`) e pede JSON com cenas/linhas. As cenas ficam no `live.script` (campo `design`), com 💡 nas linhas do guião; PRÓXIMA CENA / ◀ CENA na aba e na Caverna; GUARDAR COMO MEMÓRIAS cria memórias 🎬 (com fade). Pares alternam cor principal/segunda cor.

**🎛️ CRIAR NO QLC+** (comando `designcreate`, `WebAccessLive::createDesignFunctions`): as cenas do Guião → Luzes passam a funções a sério do projeto, na pasta `Guião/<peça>`: uma Scene por look parado (cor alternada entre pars, macros a 0), Scene com o canal de strobe para strobe em pars que o têm, e uma Sequence em loop "(efeito)" + Scene "(base)" para os outros efeitos (suaves: 12-16 passos com crossfade; secos: amostrados a 40 ms com frames iguais juntos). Por cima, um Chaser "🎬 <peça>" em modo cue list (SingleShot, fade por passo, hold infinito, nota no formato do Teatro). Correr de novo substitui a pasta. Editável no QLC+, usável na Virtual Console; testado a tocar sozinho pelo QLC+.

**Leitor com as luzes / timecode pela rede** (`/player`, `webaccess/res/player.html`, `webaccess/src/showsync.*`, comandos `syncshows` e `sync|show|play/pause/stop|ms`): para dois PCs (luzes + som ligado à mesa). No PC do som abre-se `http://<pc-das-luzes>:9999/player` num browser (Linux ou Windows, sem instalar nada), escolhem-se as músicas desse PC (ligam-se ao Show pelo nome do Audio, ou à mão), o som sai por lá e a página manda a posição a cada 250 ms. O Show do QLC+ arranca, pausa, salta e para com a música; corrige quando se afasta mais de 150 ms; as faixas com Audio do Show ficam em mute enquanto segue (repostas no fim; faixas já mutadas ficam). Setlist com passagem automática, atraso das luzes ±500 ms guardado no browser. Testado em Chrome: as luzes seguem play, saltos, pausa e stop.

**Show Manager profissional (QLC+ 5)**:
- *Ritmo da música* (botão ♪ Ritmo; `engine/audio/src/musicanalysis.*`, compilado no motor): análise offline da música inteira com o extrator de ataques do BeatTracker, BPM com casas decimais e primeira batida ajustados à música toda (sem deriva), compasso 1 onde a música começa, energia por batida e partes (intro, verso, subida, refrão, drop, pausa, final, frases de 8 compassos). Corre numa thread. Grava no Show `<BeatGrid BPM Offset BeatsPerBar>` e um `<Marker Time Name Color>` por parte. Popup para empurrar a grelha (±10 ms, ±1 batida), ×2/÷2, analisar de novo, tirar.
- Régua com números de compasso, linhas de batida/compasso na timeline, íman para encaixar nas batidas (arrastar itens e largar funções), marcadores (bandeira, tecla M, clique = ir, duplo clique = renomear/mover/apagar, ←/→ saltar), loop da parte entre marcadores (L, ou 8 compassos sem marcadores), atalhos Espaço/Home/Enter/+/−/Ctrl+C, clicar na timeline também salta em modo BPM, blocos novos com a cor da luz que fazem.
- *Luzes da música* (varinha): faixa "💡 Luzes da música" com um look por parte no ritmo (cenas calmas em intro/pausa/final, crossfade por compasso no verso, chase a subir na subida, cor nova a cada batida no drop, pulso no refrão), estilo Festa ou Suave, funções na pasta Música/<show>, substitui a anterior. Testado no DMX: o drop bate a cada batida com cores diferentes por par.
- *Gravar ao vivo* (botão ● e painel de pads): pads com as funções do projeto (páginas de 10, teclas 1-0), cada toque acende a luz e grava um bloco na faixa "⏺ Gravação N" encaixado na batida, fechando o anterior; o mesmo pad ou Esc acaba; começa a tocar se estava parado. Testado: grava e depois toca igual.
- Testes: `musicanalysis_test` (músicas sintéticas a 126,5 e 92 BPM: BPM exato, primeira batida a 2 ms, partes certas), `show_test::beatGridAndMarkers`.

**Guião → Luzes dentro do QLC+ 5** (menu de cima "Guião" e Actions → "Guião → Luzes"; `qml/popup/PopupScriptLights.qml`, `LiveTools::design*`): prompt ou guião guardado (o mesmo `live.script` da página, as cenas são partilhadas), ✨ Criar cenas (regras) ou 🤖 Com IA (chave do Assistant), lista editável por cena (2 cores clicáveis com a paleta do QLC+, efeito, nível %, fade s, título, tirar) e 🎛️ Criar no QLC+ (`WebAccessLive::createDesignFunctions`, agora static com `Doc*`). Testado no ecrã (Xvfb): cria as funções, o editor de cue list mostra as cenas com fade e hold infinito.

**Teatro toca cues de funções**: uma cue cujo passo é uma função que não é Scene (Sequence, EFX, RGB Matrix…) arranca essa função com o fade da cue e larga os canais do motor de cues; ao sair da cue a função para. Sequences "(efeito)" não aparecem na lista de peças.

**Correção**: capacidades de shutter chamadas "No strobe"/"off" já não contam como strobe.

**🎲 Surpresa** na Caverna: um look ao calhas (2 cores da paleta + efeito) para improvisar.

**Cores iguais às do QLC+** (testado no real: só o vermelho batia certo): a cor vai para os LEDs tal como é (como o colour tool do QLC+), o LED branco só para brancos e pastéis, e os canais de macros de cor / programas auto-som / modo ficam em "no function" quando a luz tem RGB (nas beamZ BT270 o canal "Colour" ganhava ao RGB). Paleta rápida = a paleta base do QLC+ (FF0000, FF9900, FFFF00, 00FF00, 00FFFF, 0000FF, 9900FF, FF00FF + branco).

**O telemóvel não esmaga o QLC+**: o nível de dimmer da página junta-se ao do QLC+ (HTP, vale o mais alto); cores, efeitos e transições continuam por cima. Barra amarela "Telemóvel a controlar N luzes" + **↩ DEVOLVER AO QLC** (comando `giveback`: larga luzes, efeitos, executores e luz de sala). `Release`/`Devolver` na linha de comandos faz o mesmo. Estado: campo 16 do `LIVE|state|`.

**Mais efeitos para improvisar**: dimmer (aba DJ) ping-pong, alternado, encher, faíscas, rampa; luzes "Saltar cores" (paleta do QLC+, uma por batida, cada luz uma à frente) e "Onda de cor" (a cor e a oposta a rolar pelas luzes). Todos seguem o ♪ AO RITMO.

**Efeitos ao ritmo** (botão ♪ AO RITMO no painel da luz e na Caverna, comando `fxsync`, `Sync On/Off` e `Bpm 120` na linha de comandos): strobe dá um flash por batida, respirar uma respiração a cada 2 batidas, arco-íris dá a volta em 8 batidas, polícia troca a cada meia batida. O TAP é o mesmo em todo o lado (DJ, painel da luz, Caverna). Estado: campo 15 do `LIVE|state|`.

**Executores na linha de comandos**: `Executor 3 At 50`, `Exec 3 At +10`, `Executor 3 Go`, `Executor 3 Off`, `Executor 2.4 At Full` (página 2). Lê as páginas de `live.exec`.

**Modo Caverna** (botão 🦇): ecrã cheio, BLACKOUT, SALA, dimmer grande, GO/BACK com a cue atual e a seguinte, strobe e blinder a segurar, memórias, executores. Mantém o ecrã ligado (Wake Lock). Para sair é preciso segurar 1 s. Espaço = GO. Tem também TAP/BPM, ♪ AO RITMO e as cores rápidas para todas as luzes (acendem a 100% se o fader TODAS estiver no show; SHOW larga a cor).

**Luz de sala / emergência** (🚨): todas as luzes a branco 100%, acima de tudo: blackout desligado, dimmer geral a 100%, efeitos e strobe suspensos. Ao desligar volta tudo como estava. Também por comando: `Emergency` / `Sala`. Testado.

**🎤 Audio Lab** (`/audiolab`, `webaccess/res/audiolab.html`, `webaccess/src/audiolab.*`, comando `audio`): só som, nunca mexe nas luzes nem na mesa.
- *Captar com o telemóvel na plateia* (iPhone): o browser só dá o micro em https ou localhost, por isso o PC do QLC+ corre `tailscale serve --bg 9999` e o telemóvel abre `https://<pc>.<tailnet>.ts.net/audiolab` (certificado verdadeiro; o Origin/Host do Tailscale Serve passa na verificação de origem, testado). No próprio PC: `http://localhost:9999/audiolab`. O PC da sala de som vê o mesmo pelo IP. Se o iPhone cortar o micro (ecrã bloqueado, chamada, outra app) a página para e avisa. Escolhe a entrada (micro, USB, line-in da mesa); eco, supressão de ruído e ganho automático desligados.
- *RTA* 20 Hz–20 kHz (FFT 16384 a 48 kHz, ~2,9 Hz por bin; calibrado: seno a fundo = 0 dBFS), vista linha ou 1/3 de oitava, picos a cair 6 dB/s, waterfall dos últimos ~8 s, medidor de nível com CLIP.
- *Detetor de feedback* (no browser, 20 análises/s): picos 60 Hz–16 kHz muito acima da vizinhança de 1/3 de oitava (PNPR), frequência pela parábola, Q pela largura a −3 dB, sem série harmónica à volta (f/2, 2f, 3f, 4/5…: nota de música/voz), seguidos no tempo (±1 %). Amarelo = suspeito (estreito, estável, ≥0,35 s); vermelho = FEEDBACK (deriva <0,25 %, ≥1 s sem cair ou ≥0,8 s a crescer ≥6 dB/s). Sensibilidade baixa/normal/alta.
- *Alarme* grande com o conselho: corte (−3/−6/−9 dB conforme as vezes que já apareceu), Q (6–20), valor para o MID da mesa analógica, banda do EQ gráfico de 31 bandas; notas para graves (HPF) e agudos (HI).
- *Histórico com todos os picos*: cada frequência guarda quantas vezes foi feedback, ressoou ou foi só suspeita (`hist|add|f|dB|Q|fb/maybe/ring`, até 100 por perfil; os suspeitos são os primeiros a sair). Filtro Todos/Feedback/Ressoa/Suspeitos; «Para a mesa» só usa feedbacks e ressonâncias.
- *Perfis* por micro e sala («Mic roxo · Salão»): cada um com as suas frequências e notas (ganho, HPF, posição), guardados no PC do QLC+ (QSettings `audiolab/profiles`, até 40), fora do projeto, para a peça seguinte; linha «Para a mesa» com os cortes do perfil do grave ao agudo; ＋ NOVO pode copiar o perfil atual; trocar de perfil num telemóvel muda em todas as páginas. O histórico da 1.ª versão (no projeto) passa para «Geral».
- *Detetor pro*: além de PNPR, harmónicos, deriva e persistência, mede o MSD (desvio da inclinação: um feedback cresce em linha reta em dB, a música oscila) e dá a confiança (%) de cada pico; apanha o feedback a crescer mais cedo. Deteta também frequências que **ressoam** (pico estreito, não musical, que morre devagar −3 a −30 dB/s, ≥2 vezes em 2 min): «ressoa (quase feedback)», a laranja.
- *Congelar e comparar*: ❄️ congelar o RTA (os alarmes continuam), cursor com frequência e dB (rato ou toque), média rápida/lenta/∞, suavização 1/12, 1/6, 1/3 de oitava, 💾 curvas guardadas no perfil (até 8, sobrepostas a tracejado, ligar/desligar, apagar).
- *Assistente de ring-out* (🎯): passo a passo partilhado por todos os aparelhos (telemóvel que mede + PC da mesa): preparar → subir o ganho → a página apanha o feedback → «corta X dB, Q, MID, banda» → ✓ CORTEI (marca ✓ no histórico; a mesma frequência outra vez = corte mais fundo) / ✗ não era → … → resumo com a margem ganha (a partir dos valores do fader, opcionais) e o fader máximo recomendado; 📝 guarda o resumo nas notas do perfil. Estado só em memória (`audio|ring`).
- *Telemóvel ou PC*: ao abrir pergunta (e lembra): TELEMÓVEL — CAPTAR (micro, alarme, RTA, ring-out) ou PC — VER E CONTROLAR (nunca usa o micro; vê o que o telemóvel mede, histórico, perfis, curvas e gerador). Botão no topo para trocar; `?modo=pc|telemovel` no link.
- *Gerador* (só no PC): ruído rosa (filtro de Paul Kellet) e branco com RMS calibrado, tom e sweep logarítmico 20 Hz–20 kHz em 10 s; nível −60 a −6 dBFS (máx.), entra sempre a subir desde o silêncio em 1,5 s, confirmação na 1.ª vez, escolha da saída (Chrome/Edge), pára sozinho aos 5 min. O telemóvel mostra «■ PARAR RUÍDO» quando o PC está a tocar (`audio|gen`).
- *Fiabilidade*: o telemóvel lê o que o micro faz mesmo (`getSettings`): «medição: boa / limitada» (eco, supressão de ruído ou ganho automático ligados) e «micro sem sinal» após 5 s de silêncio, também visto no PC. O PC mostra «há X s» e, se o telemóvel deixar de mandar sem PARAR, mostra «SEM DADOS DO TELEMÓVEL» e um aviso grande. O telemóvel avisa se as medições deixarem de chegar ao servidor (eco dos próprios frames).
- *Alarme com gráfico*: linha do nível do pico nos últimos ~3 s.
- *Ring-out*: ↶ desfazer o último corte; ~4 s depois de ✓ CORTEI confirma se o pico desceu (≥6 dB) ou se continua lá.
- *Modo ESPETÁCULO* (botão no topo, lembrado por aparelho): só o alarme, «✓ Tudo calmo» / «À espera do telemóvel» e o nível em grande.
- *Histórico* do perfil ativo (até 60 frequências, junta a 3 %): vezes, nível máximo, última vez, ✓ corrigido na mesa (volta a vermelho se reaparecer), apagar, limpar. Marcas tracejadas no RTA.
- *Partilha*: o PC que capta manda ~5 frames/s (`audio|frame|json`, 240 pontos + 1/3 oitava + candidatos); todas as páginas `/audiolab` (telemóvel, PC do som) veem o mesmo; o `/deixas` mostra a faixa vermelha «FEEDBACK … · MID … · corta 3 a 6 dB». Cartão na aba Ferramentas do `/live`.
- Testado: `webaccesslive_test::audioLab` e Chrome com micro falso (ficheiros WAV sintéticos): seno a −6 dBFS lido a −7 dBFS; espetáculo com música + feedback a 2,52 kHz (a crescer) e 630 Hz (fixo) → os dois a vermelho, notas da música não; música sozinha (órgão, voz com vibrato, piano, flauta longa) → nenhum FEEDBACK. Alarme no /deixas e partilha para outro PC verificados; simulado um iPhone a captar por um endereço seguro e o PC a ver (alarme e histórico iguais nos dois, aviso quando o micro cai).
- Não testado num micro real nem com feedback real numa sala.

**Programa**
- Music Reactive QLC+ 4/5 (`engine/audio/src/audioreactive*`, `musicreactive*`, `ui/src/musicreactivewindow.*`, `qmlui/livetools.*`)
- Scene Assistant 4/5 (`engine/src/sceneassistant.*`, `ui/src/sceneassistantdialog.*`, `qmlui/livetools.*`)
- Envelope de áudio nos Audio Triggers 4/5
- Autosave, versões e recuperação 4/5 (`engine/src/projectbackup.*`)
- FTDI: envio mais estável e religação (`plugins/dmxusb/src/enttecdmxusbopen.*`)
- Botões Live, Music e Assistant na barra do QLC+ 5; ação Live console no QLC+ 4

## Problemas conhecidos

1. **Music Reactive no PC do utilizador (Windows, "System sound" do HyperX)**: o áudio não chegava e o Stop não respondia.
   - Causa confirmada na 1.ª versão: cerca de 100 eventos/s entre threads deixavam o Windows sem desenhar o ecrã nem disparar temporizadores. Corrigido em `2c859c1`.
   - Em `852fe0b` a captura passou a ser por recolha (*pull*): sem eventos entre threads, o Stop nunca bloqueia mais de 1,5 s e o thread é abandonado em segurança se o driver ficar preso.
   - Não se sabe se o utilizador já testou um build com estas correções. A linha **Diagnostic** mostra o hash do build, os pacotes, os frames, o silêncio e os erros WASAPI.
   - **Por verificar no PC real.**
2. O WASAPI só é compilado e testado no CI e com verificação de sintaxe MinGW. Não há testes de execução em Windows.
3. `Position` na linha de comandos usa a seleção partilhada do DJ (comando `select`).

## Roadmap por prioridades

1. **Confirmar o Music Reactive no PC real** com o build novo: ler a linha Diagnostic, corrigir a causa que ela mostrar.
2. **Executores, 2.ª parte**: Swop/Temp, masters de grupo e velocidade, executores no QLC+ 5 nativo, MIDI e OSC para os faders.
3. **Caverna, 2.ª parte**: grupos rápidos e escolher a peça dentro do modo (BPM/TAP e cores já feitos).
4. **Teatro** (§6): importar o guião de DOCX/PDF, aviso de cue sem tempo ou vazia, part cues e prioridades (folha de cues e modo ensaio: feitos).
5. **Efeitos** (§5): editor com fase, espalhamento, asas, blocos, direção e curvas, sobre os efeitos por luz e o `dimfx` atuais, com gravação e associação a executores.
6. **Protocolos** (§8): OSC de entrada para a linha de comandos (Companion/TouchOSC), MIDI para executores. Art-Net e sACN já existem no QLC+: validar e documentar.
7. **Scene Assistant** (§12): cues e paletas a partir de texto, sempre com aprovação antes de ir para palco.
8. **Visualizador 3D** (§7) e **workspaces** (§9): avaliar o 3D que o QLC+ 5 já tem (Qt3D) antes de qualquer coisa nova.

## Próxima tarefa

Prioridade 1 assim que o utilizador tiver o build novo instalado. Depois: executores, 2.ª parte.
