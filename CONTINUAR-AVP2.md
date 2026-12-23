> Atualização 23/12/2026: ver AVP2-VALIDACAO-V20.md. v20 compilada em AVP2/default.xex e build-work/avp2-v20-debug.xex (MD5 19AFD0A1F350606E68AE5C019969DCA7), ELF correspondente preservado. Boca de um Marine validada em close após corrigir diálogos em streaming. Loadings sem duplo avanço, trackers desde zero nas três campanhas. Sincronização de uploads reforçada. Painel ainda SEM validação de prompt/acionamento no mapa. Fixtures temporárias removidas do código final. NÃO substituir o ZIP v19 como se a validação estivesse concluída.
# Port do AvP2 para Xbox 360: como continuar (para outra conta / outro agente)

Arquivo autossuficiente. Quem pegar o trabalho não tem as memórias da conta anterior: tudo que importa está aqui.
O histórico completo, sessão por sessão, fica em `CONTINUAR.md` (só consulte se precisar de um detalhe antigo).

## 1. Quem é o usuário e como trabalhar

- Fala português do Brasil, informal. **Responda em PT-BR.** Quer trabalho eficiente, sem enrolação.
- Faz ports para Xbox 360 desbloqueado (RGH/JTAG) com o **xsdk** (homebrew). Testa em console de verdade (às vezes de um amigo).
  Ports dele de referência: github.com/Matherzinho (Zelda OoT/MM HD, Killer Instinct, zelda3, Smash 64).
- Objetivo do AvP2: pasta `AVP2\` independente, qualidade de "jogo oficial de XBLA", controle do 360 com ícones,
  widescreen de verdade, vídeos/música/som funcionando, liso e sem crash. **AvP2 primeiro** (Primal Hunt e AvP1 depois).
- Entrega de teste: um `.rar` na Área de Trabalho com `AVP2\default.xex` (ele só troca o xex no console).
- **Xenia só escondido**, nunca janela visível, e com teto de RAM (o PC dele já quase travou com 16 GB de Xenia).
  Use `tools/xenia_test.ps1` (abre escondido, sem som, mata o Xenia se passar de 8 GB ou o PC ficar com < 4 GB livres).
  Feche só processos que você mesmo abriu.
- Seja honesto: diga sempre o que foi testado só no Xenia e o que ninguém testou no console.

## 2. Estado atual (15/12/2026)

**Ultima entrega: v7**, `Desktop\AVP2-Xbox360-atualizacao-15-12-v7.rar`, copia na raiz, apenas `AVP2\default.xex`.
MD5 `42C5A910C901D32D923CA222B9C1DB61`. ELF `build-work/avp2-20261215-v7.elf`. Ver `AVP2-OTIMIZACAO-V7.md`.

- High e 720p mantidos. Copias sem escala usam linhas; self-blits preservam origem; locks de leitura e chaves
  inalteradas nao sujam a textura. Native16 verifica todas as mascaras dos mips.
- Uploads de mips agrupam invalidacao GPU antes do uso; upload parcial falho e descartado para tentar novamente.
  Logs de alocacao menos frequentes; `avp2 perf:` tem contador `invalidacoes`.
- Build e testes ASAN/UBSAN de copia, upload, falhas e regressao passaram. Xenia: Marine (~75 s fase, ~155 MB),
  Alien (~35 s, ~111 MB), Predator (~35 s, ~122 MB); sem falhas de memoria nos trechos verificados.
- Nao testado no console, nao garantir FPS por Xenia. Sem mudancas em terceiros/paches nesta rodada; nenhum commit/push.

### Entrega anterior (v6)

**Ultima entrega: v6**, `Desktop\AVP2-Xbox360-atualizacao-15-12-v6.rar` (tambem na raiz), apenas `AVP2\default.xex`,
MD5 `8046368FA79C856AE9CFEC6978F4D207`. Substitui v5/v4/v3. ELF: `build-work/avp2-20261215-v6.elf`.
Leia `AVP2-CORRECAO-V6.md` para diagnostico do dump, correcoes e limites dos testes.

- Novo dump `Downloads/default.xex.dmp`: `c0000005` em `8262aa78`, escrita em zero apos OOM. Log sem marcador v4/v5,
  com diagnosticos antigos e falhas ao carregar musica. Nao corresponde aos ELFs retidos; nao simbolizar com o ELF atual.
- Reproduzidos crashes/vazamentos na limpeza de bancos musicais quando uma alocacao falha; corrigidos.
  DirectMusic/resolver agora tem orcamento de 64 MB; falha de carga libera o nivel musical e permite seguir sem a trilha.
  Callback de OOM final encaminha para a saida protegida do motor. Presets de desempenho passaram a ter propriedade correta.
- **High real:** corrigidos globais de caps que zerados impunham 256x256; mip base e limite 2048 do port. Preset `.Xbox360High`
  usa os valores de maior qualidade (os nomes antigos de PC eram de desempenho). Log provou 512x512 -> 512x512, mip 0.
- Testes: 618 falhas de alocacao injetadas na musica + orcamentos 32 KB..64 MB passaram sem crash/vazamento (ASAN).
  Testes ASAN/UBSAN de qualidade/presets/limites e 80 mil operacoes concorrentes passaram. Patches regenerados, zero diferencas.
- Build Release, HEAPPROF/TRACE/TRACE_ENGINE OFF. Xenia com High: Marine ~75 s dentro da fase (~155 MB heap),
  Predator ~35 s (~122 MB), Alien ~35 s (~111 MB), sem falhas de memoria registradas. Capturas Marine/Predator inspecionadas.
  Teste separado com musica limitada a 32 KB seguiu na fase apos liberar a carga musical.
- Apenas o xex deve ser trocado no console. Sem arquivos de teste no pacote. Ainda NAO validado no dev kit apos as correcoes.

### Entrega anterior (v5)

**Ultima entrega: v5**, `Desktop\AVP2-Xbox360-atualizacao-15-12-v5.rar` (tambem na raiz do projeto),
apenas `AVP2\default.xex`, MD5 `C86123A5BECF881746F6E23EE9FEEEAC`. Substitui v4/v3.
Detalhes e limites dos testes: `AVP2-OTIMIZACAO-V5.md`. ELF: `build-work/avp2-20261215-v5.elf`.

- Otimizacoes novas: comparacao incremental de estados D3D, conversao especializada de vertices TL,
  busca hash no cache REZ, reserva conjunta de vertices/indices para nao virar o anel entre eles.
- `avp2 perf:` registra tempos e contadores a cada 5 s. FPS no Xenia fora da tela NAO comprova FPS no console.
- Build Release passou, HEAPPROF/TRACE/TRACE_ENGINE OFF. Testes ASAN/UBSAN de estados, vertices, cache e anel passaram;
  TSAN nao iniciou no WSL. Nenhuma arvore de terceiros alterada; nenhum commit/push.
- Xenia: entrou nas fases Marine (~50 s dentro da fase, heap ~136 MB), Alien (~35 s, ~100 MB) e Predator
  (~35 s, ~110 MB), sem falhas de memoria do jogo. Marine terminou no teto de RAM de 3 GB do emulador;
  Alien/Predator no tempo programado (teto 5 GB). Capturas Alien/Predator inspecionadas.
- Sem autoinput/dump_frames nas pastas de entrega. NoMovies 1 vale apenas na pasta de teste em build-work.
  Ainda falta teste real no Xbox 360; nao prometer fluidez garantida com base no Xenia.

### Entrega anterior (v4)

**Atualizacao desta sessao: v4 pronta.** `Desktop\AVP2-Xbox360-atualizacao-15-12-v4.rar` (copia tambem na raiz do projeto)
contem somente `AVP2\default.xex`, MD5 `C95B795FF168E8E111A4D35BCDD283C2`. Substitui a v3 abaixo.
O mesmo executavel esta em `AVP2\default.xex` e `build\avp2.xex`; ELF correspondente: `build-work/avp2-20261215-v4.elf`.

- Mixer: PCM a 48 kHz com posicao inteira usa leitura direta e processamento por trechos entre limites de loop.
  Sons com ganho zero avancam sem ler/interpolar PCM; mantidos loops finitos, trecho final e posicao de reproducao.
  PCM sem quadros termina sem acessar o buffer. Log de boot identifica `2026-12-15 mixer-v4` e data/hora da compilacao.
- Validacao: build Release passou, `AVP2_HEAPPROF=OFF`, `AVP2_TRACE=OFF`. Comparacao com o mixer anterior em host,
  ASAN/UBSAN: 96.000 blocos / 24.576.000 quadros estereo, sem diferencas de estado ou audio (tolerancia 1e-6).
  Script `build-work/test_mixer_20261215.py`, baseline `build-work/mss-before-20261215.cpp`.
- Xenia escondido, limite de 3 GB: entrou na fase 1 Marine, heap ~135.570 KB, sem falhas de memoria do jogo.
  Teste de 44 s totais encerrado pela protecao do PC ao chegar a ~4 GB livres (pico Xenia 1,9 GB).
  A fase rodou apenas cerca de 25 s; isto NAO e um teste prolongado nem teste no console. Videos desativados SOMENTE
  na pasta de teste `build-work/test-20261215-v4/AVP2`. Log preservado em `build-work/xenia-v4-20261215.log`.
  Nao repetir testes enquanto a RAM do PC estiver apertada; nao fechar processos do usuario.
- Arquivos recebidos em Downloads: log com falta de memoria durante carga de musica; dump termina com `c00000fd`
  (estouro de pilha). O codigo no dump difere dos ELFs retidos (0/4 trechos correspondentes), portanto NAO atribuir
  seus enderecos a funcoes do ELF atual. Ver `build-work/inspect_dump_20261215.py`.
- RAR passou em `Rar t`, so inclui o xex e a pasta AVP2. Sem autoinput ou dump_frames na pasta de entrega.
  Nenhuma modificacao em arvores de terceiros nesta sessao, nenhum commit/push. Ainda falta testar a v4 no console.

### Estado anterior (v3, substituida pela v4)

- **Última entrega:** `Desktop\AVP2-Xbox360-atualizacao-14-12-v3.rar` (só o `default.xex`, MD5 `BCD1C8B7BAC00D0398A400A8F4AADDB4`,
  igual a `AVP2\default.xex` e `build\avp2.xex`). As versões anteriores (v2, sem sufixo, "test me") estão obsoletas.
- **Ainda não testada no console.** Primeira coisa a fazer: perguntar o resultado (passa do loading? fluidez? som? salvar/carregar?).
  Se cair, pedir o `default.log` e o dump (`.dmp` do Xenon Error Reporting).
- No Xenia: intro (logos), menu, Single Player, loading e a fase 1 do fuzileiro rodando 4 min estável, sem falha de memória.
  Visto só a abertura da fase 1 do Marine. **Não vistos:** Alien, Predator, troca de fase, salvar/carregar, HUD em jogo de perto.
- Números no Xenia: heap na fase ~136 MB (era 329 MB), ~470 MB livres de título; loading com 21 mil leituras (eram 5,2 milhões);
  ~120-130 desenhos por quadro (eram até 2240). Saves antigos não carregam (formato corrigido).
- `avpintro.bik` não existe na pasta `AVP2\Movies` do usuário (o jogo pula; os 4 logos existem).

## 3. Onde fica cada coisa

| Caminho | O que é |
|---|---|
| `C:\PortXbox360\` | raiz do projeto (git só dentro do WSL; tem outros projetos na pasta: **nunca** `git add -A`, use `build-work/commit.sh`) |
| `platform/xbox360/avp2/` | código do port: `CMakeLists.txt`, `xbox/` (shims Win32, memória, som, filmes, controle), `d3d7/` (D3D7/DDraw sobre o Xenos), `include/avp2_xbox_prefix.h`, `patches/` |
| `NOLF-Reconstructed-master/` | motor LithTech do AvP2 (decompilado) + renderizador `src/d3dren`. Editado no lugar; vira `patches/avp2-reconstructed.patch` |
| `nolfsrc-master/` | lithshared mais antigo (fontes etc.) → `patches/nolfsrc-lithshared.patch` |
| `proj/` | código do jogo AvP2 (cshell/object) → `patches/avp2-source.patch` |
| `dmusic-master/` | DirectMusic (GothicKit) → `patches/dmusic.patch` |
| `AVP2\` | pasta pronta do jogo (`default.xex` + `.REZ` em hardlink, `Movies`, `Profiles`). Log do Xenia sai em `AVP2\default.log` |
| `CONTINUAR.md` | histórico detalhado de todas as sessões |
| `C:\xenia-avp\` | Xenia canary usado nos testes (`allow_game_relative_writes = true`) |
| WSL Debian (usuário `Matheus`) | `~/xsdk`, `~/xsdk-gcc` (toolchain), `~/avp360-work/b2` (pasta de build ninja), `~/avp360-work/ext` (ffmpeg, dmusic) |

## 4. Compilar e testar

Tudo de dentro do PowerShell, começando com `cd C:\PortXbox360;`. Python só existe no WSL.

```powershell
wsl -e bash /mnt/c/PortXbox360/build-work/btest.sh
```
Compila (ninja em `~/avp360-work/b2`, log `~/b2full.log`), sai com erro se falhar, copia o xex para `AVP2\default.xex` e o ELF
para `~/t/prof.elf`. Nunca rode dois builds ao mesmo tempo. Depois copie também para `build\avp2.xex`.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\xenia_test.ps1 -MaxSec 170 -Until 'ChangeState 2 -> 1' -ExtraSec 60
```
`ChangeState 2 -> 1` = terminou o loading e entrou na fase. Para chegar lá sozinho, o jogo lê `AVP2\autoinput.txt`
(linhas `<ms> <BOTAO>`, botões UP DOWN LEFT RIGHT A B START). **Apague `autoinput.txt` antes de entregar.**

**Capturas de tela:** crie `AVP2\dump_frames.txt`; o jogo grava `AVP2\shot_<quadro>.tga` nos quadros 1500 e múltiplos de 3000.
Converta para PNG com `build-work/tga.py` (sem PIL): `wsl -e python3 /mnt/c/PortXbox360/build-work/tga.py <pasta_saida> 15000`.
Apague `dump_frames.txt` e `shot_*.tga` antes de entregar.

**Endereços de crash:** `~/xsdk-gcc/bin/powerpc-xsdk-elf-addr2line -f -C -e ~/t/prof.elf <end>` (ou `build-work/a2l.sh`);
endereço = 0x82000000 + offset do módulo. Dumps do console: `tools/xdmp.py`. Acessos desalinhados (o Xenia não acusa, o console
cai com 0x80000002): `build-work/unaligned.sh`.

**Opções de CMake (em `~/avp360-work/b2`):** `-DAVP2_HEAPPROF=ON` relatório de quem segura o heap (deixa lento, **sempre OFF na
entrega**; está OFF agora); `-DAVP2_TRACE=ON` rastreio de funções + watchdog para travas. Logs barulhentos usam `avp360_trace(...)`,
que só imprime com `AVP2_TRACE_LOG`.

**Depois de editar qualquer árvore de terceiros (NOLF, nolfsrc, proj, dmusic):**
```powershell
wsl -e bash -c "cd /mnt/c/PortXbox360; bash build-work/mkpatches.sh; bash build-work/mksrcpatch.sh"
```
Os dois devem terminar com `diferencas depois de aplicar: 0`.

**Empacotar:** copie só `AVP2\default.xex` para uma pasta temporária `...\AVP2\`, depois
`& "C:\Program Files\WinRAR\Rar.exe" a -ep1 -r -idq <Desktop\nome.rar> "<temp>\AVP2"` e confira com `Rar t`.

## 5. Coisas que já pegaram (para não repetir)

- **Ordem de bytes:** dados do PC são little-endian (REZ, DTX, ABC, mundo `.dat`, `FontData.fnt`, `.prf`, saves). Desconfie de
  casts como `(uint16)valor32` ou de ler meia palavra de um par: no 360 pegam a metade errada (foi a causa das caixas pretas em
  `src/d3dren/sys/d3d/tagnodes.cpp`).
- **Bugs da reconstrução:** o código decompilado pode ter ramos trocados (as paredes pretas vinham de `FUN_100099b9` em
  `src/d3dren/unk/100098d0.cpp` desenhando o ramo errado). Compare com a função "irmã" quando algo some na tela.
- **xsdk × D3D:** números de `TRIANGLE_FAN`/`TRIANGLE_STRIP` são trocados; enums de blend/comparação começam em 1 no D3D.
- **Threads:** no 360 uma thread nova fica no núcleo de quem a criou. Distribuição: jogo HW 0, áudio 2, filmes 4, leitura de
  música/streams/cache 5 (`xthread_move`).
- **Memória:** sem arquivo de paginação, 512 MB. Sons grandes tocam em streaming (`soundbuffer.cpp`, `mss_xbox.cpp`), música WAV em
  streaming, bancos DLS com cache por nome, texturas pequenas em páginas de 4 KB (`xdev.c`), cache de disco de 24 MB (`xfcache.c`).
  Sem memória: caixa do sistema e saída limpa (`xbox/xmsg.c`).
- **Limites do Xenia:** o display do xsdk não abre (tudo é desenhado fora da tela; daí as capturas TGA); o Xenia não emula `rldic`
  (o build lista ~95 funções afetadas), então travas só no Xenia nessas funções podem não existir no console.
- Não inclua `xsdk/kernel.h` junto do shim `windows.h`. Scripts bash: escreva em arquivo (`build-work/qN.sh`) e rode com
  `wsl -e bash`; bash inline pelo PowerShell estraga as aspas.

## 6. Próximos passos sugeridos

1. Pegar o resultado do console da v3 e corrigir o que aparecer (log + dump).
2. Testar no Xenia: fases do Alien e do Predator, troca de fase, salvar/carregar, HUD 16:9 em jogo.
3. Melhorias possíveis: reduzir as 3537 idas ao disco do loading (modelos lidos pelo servidor e pelo cliente); mixer de som mais
   rápido. (A cópia em memória da tela e do back buffer já só é criada se alguém travar a superfície.)
4. Depois: Primal Hunt (AVP2P1.REZ) e o AvP1 (NakedAVP em `platform/xbox360/avp1`, parado desde novembro).
