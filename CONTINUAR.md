# Continuar o port AvP 1 & 2 para Xbox 360

> Ultima entrega: v7 (15/12), otimizacoes nas copias de superficies e invalidacao de texturas por cadeia de mips,
> correcoes de locks de leitura e upload parcial. High/720p mantidos, build e testes passaram.
> Ver `AVP2-OTIMIZACAO-V7.md` e `CONTINUAR-AVP2.md`. Validacao no console continua pendente.

> Ultima entrega: v6 (15/12), corrigindo falhas de limpeza de bancos musicais sob OOM e o teto indevido de texturas
> de 256x256. Preset Xbox360High, limite musical de 64 MB, falhas de carga recuperaveis. Testados 618 pontos de falha
> de alocacao e as tres campanhas no Xenia. Ver `AVP2-CORRECAO-V6.md`. Ainda falta validar no dev kit.

> Ultima entrega: v5 de 15/12, com otimizacoes de estados/vertices do renderizador e cache REZ, reserva conjunta
> de vertices/indices na GPU e tempos de quadro no log. Build e testes ASAN/UBSAN passaram; aberturas Marine,
> Alien e Predator rodaram no Xenia. Ainda nao testada no Xbox 360. Ver `AVP2-OTIMIZACAO-V5.md` e `CONTINUAR-AVP2.md`.

> Atualizacao 15/12/2026: v4 entregue com otimizacao do mixer PCM, identificacao do build no log,
> testes diferenciais ASAN/UBSAN e entrada na fase Marine no Xenia. Teste interrompido pela protecao de RAM do PC;
> ainda nao validada no console. Estado completo e hash em `CONTINUAR-AVP2.md`, secao 2.

> **LEIA PRIMEIRO: "Resultado da sessão de 26/11" logo abaixo, depois "Sessão de 26/11" (o pedido do usuário).** O resto é o estado de 12/11.

## Resultado da sessão de 26/11 (AvP2 no Xenia)

**O AvP2 agora inicia no Xenia, passa pelo init do motor e do shell, e roda o laço principal (~600 quadros/s) desenhando
o menu principal (fundo com planeta/nebulosa, renderizado correto, com cores certas).** O que falta para "jogável": texto
e botões do menu (`text_mgr_xbox.cpp` só mede), escala da tela (hoje o menu fica em ~640x360 no meio dos 1280x720), entrar
no jogo/fase, controle, som. Nunca testado no console de verdade.

**Atualização (menu com texto):** o texto do menu estava ausente porque `FormatMessage` do shim era um stub (todas as strings do
`cres.dll` viravam NULL). Agora implementado em `win32_xbox.cpp` (FROM_STRING + ALLOCATE_BUFFER, `%1..%9`, `!fmt!`).
O menu principal sai completo no Xenia (título, Single Player/Continue/Multiplayer/Options/Profile/Quit, ajuda, versão).
Ainda não testei navegação (teclado no Xenia não chegou ao jogo no teste com SendKeys) nem iniciar uma fase. Logs de
diagnóstico `avp2: ...` (capados) continuam no código. Ferramentas novas: `tools/rez_extract.py`, `tools/pe_strings.py`.

**Rodada 3 (menu -> Single Player -> fase):** com `AVP2\autoinput.txt` (linhas `<ms> <BOTAO>`: UP DOWN LEFT RIGHT A B START;
sobrepõe o controle em `input_xbox.cpp`) dá para navegar sem teclado. Resultado: **A em "Single Player" começa uma fase**
(`ChangeState 6 -> 2 (carga) -> 1 (jogando)`, servidor+cliente locais sobem, modelos `.abc` carregam, música pede os `.dls`).
Corrigido nesta rodada: leech dos modelos (servidor e cliente) era um stub: modelos apagados continuavam no cache e eram
apagados de novo (double free -> laço no `free`/`FindAnim` com `NumAnims` lixo); carga de animações 10x mais leve
(`AnimNode::Load` lê todos os keyframes de uma vez). Proteções: `FindAnimInfo`, `TransformMaker::Recurse` (ciclo), `FindBinding`.
**Limites do Xenia:** (1) o display não abre (precisa de `dump_frames.txt` + `--readback_resolve=full` para ver imagem);
(2) o Xenia **não emula `rldic`** (o `xenia_scan` do build lista 85 instruções em funções do jogo/motor, ex.
`CServerMgr::InitWorldObjects`, `ApplyAnimInfo`, `ParticleSystem`): resultados nessas funções são pouco confiáveis e há
travas só no Xenia (por vezes, a carga de `SP_MARINE.ABC` não termina; com `-DAVP2_TRACE=ON` termina). No console elas rodam.
`tools/xenia_test.ps1` automatiza o teste (espera um padrão no log). **Próximo passo real: testar no console.**
Faltam no `AVP2\`: pasta `Music\` (os `.dls`/`.sgt` da trilha; não existe em `AvP360_Xbox360\avp2`) e `Sounds`/`Movies` completos.
Memória: heap do jogo ~23 MB no menu (limite do xsdk ~440 MB), longe do teto.

**Pasta pronta:** `C:\PortXbox360\AVP2\` (só `default.xex` + dados; os `.rez` são hardlinks NTFS dos de
`AvP360_Xbox360\avp2\`, 0 bytes extras; `Profiles\default.prf` foi escrito à mão, o original não existe em lugar nenhum;
`Movies\` tem os 4 logos). No `.gitignore`: `/AVP/` e `/AVP2/`. Para o console, copie a pasta inteira (vira cópia real).

**Correções feitas (todas em arquivos já versionados/patcheados; patches regenerados com `mkpatches.sh` e `mksrcpatch.sh`):**
- `client_xbox.cpp`: lista de `-rez` com os nomes reais (`avp2 avp2l sounds avp2dll alien marine predator dialogue avp2sp
  avp2x avp2p1 custom`); `chdir` para `game:\avp2` e, se não existir, `game:\` (standalone); **não lança mais o menu ao sair**.
- `rezmgr.cpp` (NOLF-Reconstructed): `StrToType`/`TypeToStr` dependiam da ordem dos bytes; no PowerPC o `cshell.dll` nunca
  era achado dentro do `.rez` (`ClientMgr::Init` dava 0x4C). Agora por deslocamento de bits.
- `win32_xbox.cpp`: `pe_open` recusa `(HINSTANCE)1` (o jogo usa isso como "instância do exe"; desreferenciar matava a thread em
  silêncio); `LoadImage` devolve um handle fictício (o cursor do mouse falhava o `InterfaceMgr::Init`).
- `lithbitmapfont.cpp` (nolfsrc): `FontData.fnt` do PC é little-endian; `LoadOffsets` agora troca os bytes e `SaveOffsets` nunca
  mexe no arquivo.
- `d3d7/xdev.c`: **`TRIANGLE_FAN` e `TRIANGLE_STRIP` têm números trocados entre o D3D (5=strip, 6=fan) e o xsdk (5=fan,
  6=strip)**; quads saíam em "gravata".
- `ProfileMgr.cpp` (`proj/`): `FindBinding` com guarda contra contagem inválida (perfil não inicializado girava 2^31 vezes).
- Logs `avp2: ...` (stderr -> `game:\default.log`) em `cf_AddResourceTrees`, `cf_CopyFile`, `ClientMgr::Init`, `ci_ShutdownWithMessage`,
  `CUserProfile::Init`, e marcadores de quadro no laço. `terminate` handler imprime a pilha (resolva com `bash build-work/a2l.sh <end>`).

**Como testar no Xenia (cópia em `C:\xenia-avp\`, config com `allow_game_relative_writes = true`):**
```powershell
C:\xenia-avp\xenia_canary.exe --readback_resolve=full C:\PortXbox360\AVP2\default.xex
```
- Com escrita liberada o log fica em `AVP2\default.log` e o jogo cria `Profiles\Player_0.txt`, `Save\`, reescreve `autoexec.cfg`
  (o hardlink é refeito, o original em `AvP360_Xbox360\avp2\` não é alterado; **apague `Save\`, `Profiles\Player_0.txt` e refaça o
  hardlink do `autoexec.cfg` antes de levar para o console**).
- **Xenia não abre o display do xsdk** ("LUT autofill didn't finish"): o jogo cai no modo "fora da tela", a janela do Xenia fica
  preta. Para ver a imagem: crie `AVP2\dump_frames.txt`; `xdev.c` grava `shot_1500/6000/20000.tga` (untile do Xenos + bswap) e
  `--readback_resolve=full` é obrigatório (senão sai preto). Converta com System.Drawing (TGA 32 bits, origem topo-esquerda).
- **Laço infinito/trava silenciosa:** `cmake -DAVP2_TRACE=ON` em `~/avp360-work/b2` instrumenta cshell/motor/lithshared
  (`-finstrument-functions`); o vigia em `client_xbox.cpp` imprime as últimas funções da thread do jogo a cada 25 s. Volte com
  `-DAVP2_TRACE=OFF` antes de gerar o `.xex` final (ele fica 10% maior e mais lento).
- Build rápido de desenvolvimento: `wsl -e bash build-work/full.sh` e `cp ~/avp360-work/b2/avp2.xex .../AVP2/default.xex`.
  (`dobuild.sh` = `build.sh` completo, ~10 min.)

**Próximos passos (em ordem):** (1) texto/botões do menu e escala 1280x720; (2) chegar a uma fase (precisa de entrada: no Xenia
o teclado vira controle quando a janela tem foco); (3) `build.sh` montar `AVP2\` e `AVP\` sozinho (hoje a pasta `AVP2\` foi
montada à mão) e opção CMake para o `default.xex` standalone do menu/AvP1; (4) **AvP1 (`AVP\`) ainda não foi tocado**:
reconstruir com o patch atual, ajustar `AVP1_GAME_ROOT` para os dados ao lado do `default.xex`, rodar no Xenia e corrigir o
`exit(1)` de `InitGameDirectories`; (5) reintegrar o menu; `git push` (commit `e71155d` + estas mudanças; **nada foi commitado nesta sessão**).

## Sessão de 26/11: o que o usuário pediu e onde parei

**Pedido do usuário (ordem dele):**
1. O menu abre no console, mas **abrir o AvP1 ou o AvP2 pelo menu trava o console**. Corrigir.
2. **Guardar o sistema de menu** (código em `src/` fica no repositório, só deixa de ser usado) e focar em fazer os dois
   jogos funcionarem sozinhos. Depois o menu é reintegrado.
3. Criar duas pastas em `C:\PortXbox360`, cada uma **só com o necessário para rodar**, nada a mais:
   - `AVP\` = AvP1: `default.xex` (o avp1) + os dados do jogo;
   - `AVP2\` = AvP2: `default.xex` (o avp2) + os `.rez` e arquivos do jogo.
   (Nomes literais pedidos pelo usuário. Ao sair do jogo, **não** lançar o `AvP360.xex`: só sair.)
4. **Foco no AvP2**: garantir que **inicia no Xenia, é funcional e jogável**. AvP1 depois.

**Nada foi alterado no código nesta sessão** (só leitura e diagnóstico; `build-work/env.sh` é rascunho). O que existe:
`build/*.xex` de 05/11, commit local `e71155d` ainda **não enviado** ao GitHub, e `CONTINUAR.md` e
`platform/xbox360/avp1/patches/avp1.patch` modificados e não commitados.

### Diagnóstico dos logs do console (`Desktop\drive-download-20261126T142218Z-1-001\`)

- **`avp2.log`**: `NtCreateFile(game:\ltmsg.dll) failed` -> `avp2: dsi_Init falhou (ltmsg)` -> sai e lança o `AvP360.xex`.
  Ou seja, não trava: **falha ao iniciar porque o `ltmsg.dll` não existe**. Ele não está em lugar nenhum do projeto
  (nem em `AvP360_Xbox360/avp2`, nem na pasta Gold Edition, que é um instalador `.exe` + `.rar` de ~300 MB).
  **Correção planejada:** em `NOLF-Reconstructed-master/src/kernel/sys/win/dsys_interface.cpp` (`dsi_Init`, ~linha 121,
  `g_hResourceModule = LoadLibrary("ltmsg.dll")`) não falhar quando faltar, sob `#if defined(AVP_XBOX360)`: ele só dá as
  mensagens de erro do motor. (Os textos do jogo vêm do `cres.dll` dentro do `AVP2DLL.REZ`, que o shim já lê.)
  Depois regenerar `avp2-reconstructed.patch` com `bash build-work/mkpatches.sh`.
- **`avp1.log` / `avp1_log.txt`**: `iniciando (NakedAVP ...)` e depois `exit: status 1`, **sem** "etapa: diretorios".
  O `exit(1)` está em `InitGameDirectories` (`engine/core/files.c`, "last chance sanity check", que exige
  `<dir>/avp_huds/alien.rif`, `avp_rifs/temple.rif` e `fastfile/ffinfo.txt`). O `avp1.xex` que está no console é
  **anterior** ao patch atual, que já loga o motivo (`dados do AvP1 nao encontrados em ...`); o
  `avp1_stderr.txt` do console não foi trazido. O `gamedatapath` hoje é `"avp1"` (pasta `game:\avp1`): na pasta
  standalone os dados ficam **ao lado do `default.xex`**, então o caminho muda (`AVP1_GAME_ROOT` em
  `platform/xbox360/avp1/include/avp1_xbox_prefix.h`; conferir como o `path.c` do xsdk trata `"."`).
- **`AvP360.log`/`default.log`**: o menu funciona; as linhas `NtCreateFile ... 0xC0000034` são sondagens normais.
  No console do usuário o `avp2\` **não existe** (`AvP2=missing`), só `avp1\`.

### Xenia (já instalado, NÃO baixar)

- Executável: `C:\Users\Usuário\Documents\Codex\2026-11-11\referenced-chatgpt-conversation-this-is-an\work\xenia\app\xenia_canary.exe`
  (Xenia Canary oficial, release `02d2cb5` de 24/03/2026, instalação **portátil**: `portable.txt`, config em
  `xenia-canary.config.toml`, log em `xenia.log`). O usuário usa esse Xenia (rodou o `AvP360.xex` e o projeto LCS nele).
  Ideal: **copiar** `xenia_canary.exe`, `portable.txt`, `LICENSE` e o `.toml` para `C:\xenia-avp\` e testar nessa
  cópia, para não mexer na instalação dele.
- **Cuidado com acentos:** no PowerShell, `'C:\Users\Usuário\...'` literal falha em silêncio (encoding); use
  `$env:USERPROFILE`. No WSL o caminho é `/mnt/c/Users/Usuário/...`.
- Uso (docs do xsdk, `~/xsdk/docs/GETTING_STARTED.md` seção 9): `xenia_canary.exe C:\caminho\default.xex`. O Xenia fica
  aberto depois que o título sai. Opções úteis: `--readback_resolve=full`, `--async_shader_compilation=false`.
  `game:\` = a pasta do `.xex`, **somente leitura** no Xenia (`allow_game_relative_writes=false`): o log do título vai
  para o `cache` do Xenia (`cache\<nome>.log`), o `DbgPrint` para o `xenia.log`. Dá para ligar `log_level=3`.
- Ver a imagem: capturar a janela do Xenia pelo PowerShell (System.Drawing/CopyFromScreen ou PrintWindow). Não usar
  `headless=true` se quiser ver a tela.
- O Xenia **não é o console** (o xsdk avisa): serve para achar crash na inicialização e laço que não retorna.

### Dados do AvP2 e a lista de `-rez` (PENDENTE, importante)

- Dados de teste: `C:\PortXbox360\AvP360_Xbox360\avp2\` (3,0 GB): `AVP2.REZ` (1,1 GB), `SOUNDS.REZ` (620 MB),
  `AVP2X.REZ` (321 MB), `ALIEN.REZ`, `MARINE.REZ`, `PREDATOR.REZ`, `DIALOGUE.REZ`, `AVP2DLL.REZ`, `AVP2L.REZ`,
  `AVP2P1.REZ`, `AVP2SP.REZ`, `autoexec.cfg`, `FontData.fnt`, `console.PCX`, `childmodel.map`, `Movies\*.bik`,
  `PrimalHunt\` (outra cópia de `AVP2DLL/AVP2L/AVP2P1/AVP2X/DIALOGUE.REZ` + `AVP2P.REZ`), `d3d.ren` e `server.dll`
  (esses dois **não são necessários**: o renderizador e a lógica estão dentro do `.xex`).
- **A lista de `-rez` em `platform/xbox360/avp2/xbox/client_xbox.cpp` (`g_XboxArgs`) foi chutada**:
  `avp2.rez avp2l.rez sound.rez avp2dll.rez avp2p.rez avp2p1.rez avp2p5.rez custom`. Pelos nomes reais, `sound.rez` deveria
  ser `SOUNDS.REZ`, e `AVP2P.REZ` só existe em `PrimalHunt\`. O servidor dedicado oficial
  (`si_avp2_sourcecode_v1/proj/AVP2/AVP2Serv/ServerDlg.cpp:1381-1409`) usa: `avp2.rez avp2dll.rez avp2l.rez sounds.rez`
  (+ `multi.rez`), depois `custom.rez avp2p.rez avp2p1.rez ... avp2p8.rez`. Falta decidir a lista/ordem certa para o
  cliente (a ordem importa: o último sobrescreve), com ou sem Primal Hunt, e conferir em `CClientMgr::Init`
  (`NOLF-Reconstructed-master/src/client/clientmgr.cpp:266`, `cf_AddResourceTrees`) se `.rez` inexistente é erro.
- **Ideia para a pasta `AVP2\`:** usar **hardlinks NTFS** (`New-Item -ItemType HardLink`, mesmo volume C:) para os `.rez`:
  instantâneo e sem gastar 3 GB; para o console o usuário copia a pasta normalmente. Adicionar `/AVP/` e `/AVP2/` ao
  `.gitignore` (têm dados do jogo).
- No standalone os dados ficam **na raiz** ao lado do `default.xex` (`game:\`), como no PC; o shim (`win32_xbox.cpp`) já
  converte `\` e `./`. Se o usuário puser os dados em `game:\avp2\`, fazer `chdir` para lá.

### Plano (em ordem)

1. **Build standalone**: opção do CMake/`build.sh` para gerar `default.xex` de cada jogo **sem** o menu e **sem**
   `avp360_return_to_menu()` / `xsdk_launch(AvP360.xex)` (`client_xbox.cpp` do AvP2 e o `main` do `avp1.patch`).
   O `build.sh` deve montar `AVP\` e `AVP2\`. O menu fica no repositório (`src/`), fora do build padrão.
2. Corrigir `dsi_Init` (sem `ltmsg.dll`), acertar a lista de `-rez`, montar `AVP2\`.
3. **Rodar o AvP2 no Xenia** num laço: rodar com limite de tempo, ler `xenia.log` e o log do título, capturar a tela,
   corrigir. Nunca foi executado em lugar nenhum: espere muitos problemas em cadeia (carga dos `.rez`, `cres.dll`,
   carga do mapa, renderizador, controle, som, música, vídeos). Meta: **menu do jogo e uma fase jogável**.
4. AvP1: reconstruir com o patch atual, montar `AVP\` (dados mínimos: `AvP_Huds`, `AvP_Rifs`, `fastfile`,
   `language.txt`/`English`, sons e música `.wav`; **sem** `FMVs` nem outros idiomas, se não forem usados), rodar no Xenia,
   ler `avp1_stderr.txt`/`avp1_log.txt` e corrigir o `exit(1)`.
5. Só depois: reintegrar o menu; enviar ao GitHub (`git push` no WSL; cuidado com o que entra, ver "Armadilhas").

---

## Estado de 12/11 (mantido para referência)

Resumo para retomar o trabalho em outra conversa. Detalhes técnicos de cada parte: [docs/STATUS.md](docs/STATUS.md).

## Onde está

- **Pasta:** `C:\PortXbox360` (no WSL: `/mnt/c/PortXbox360`)
- **GitHub:** https://github.com/Matherzinho/Alien-VS-Predator-1-and-2-port-for-Xbox-360 (branch `main`).
  No GitHub está o `5058291`. O commit local `e71155d` (música DirectMusic, vídeos Bink, `avp2-source.patch`, menu em
  inglês) **ainda não foi enviado**: rode `git push` no WSL (ver "Pendente 1").
- **Toolchain (WSL Debian, usuário Matheus):** `~/xsdk`, `~/xsdk-gcc` (powerpc-xsdk-elf, GCC 15), `~/SDL-xenon`
- **Saída:** `build/` (`default.xex`, `AvP360.xex`, `avp1.xex`, `avp2.xex`); `AvP360_Xbox360/` é a pasta de teste com
  os dados dos jogos (`avp1\`, `avp2\`) e recebe os `.xex` também.

## Como compilar

```bash
cd /mnt/c/PortXbox360
XSDK_HOME=$HOME ./build.sh
```

O `build.sh` compila os três `.xex` e copia para `build/` e `AvP360_Xbox360/`:

- **AvP 1:** NakedAVP em commit fixo + `platform/xbox360/avp1/patches/avp1.patch`.
- **AvP 2:**
  - AVP2 Reconstructed (`Kizaing/NOLF-Reconstructed` @ `2da3a8f`) + `avp2-reconstructed.patch`;
  - lithshared do `nolffan/nolfsrc` @ `c004af6` + `nolfsrc-lithshared.patch`;
  - código oficial do AvP 2 v1.0.9.6 original (`si_avp2_sourcecode_v1/proj`, ou `AVP2_SOURCE`) +
    `avp2-source.patch`;
  - dmusic (`GothicKit/dmusic` @ `b73b270`) + `dmusic.patch`, para a música;
  - FFmpeg `n7.1` só com Bink (`tools/ffmpeg_xsdk.sh`), para os vídeos.
  - Os commits fixos ficam em `platform/xbox360/avp2/patches/*.base`.
- **As árvores do AvP 2 precisam ficar em `/mnt/c/...`:** o código mistura maiúsculas e minúsculas nos nomes dos
  arquivos (`Stdafx.cpp` / `StdAfx.cpp`).

Atalhos de desenvolvimento, usando as árvores locais já editadas em vez das baixadas:

- **AvP 2:** `bash build-work/full.sh` compila e linka em `~/avp360-work/b2` e resume os erros. Depois copie o
  `avp2.xex` para `build/`.
- **AvP 1:** edite `build-work/nakedavp/` e rode `bash build-work/regen.sh save` **antes** do `build.sh`, porque o
  `build.sh` recria essa pasta.
- **Auditoria de endian:** `bash build-work/audit.sh` compila com `-DAVP360_STREAM_AUDIT` e lista os structs lidos
  inteiros pelos streams.

## Estado

| Parte | Estado |
|---|---|
| Menu (`src/`) | ok. Escolhe o jogo e abre o `.xex` dele. Inglês por padrão (português/espanhol como opção), `avp_options.cfg`. |
| AvP 1 (`platform/xbox360/avp1/`) | compila. **Crashou no console ao abrir pelo menu** (sem log). Já tem: pilha de 16 MB (`avp1_entry.c`), logs por etapa em `game:\avp1_log.txt`, log do xsdk em `game:\avp1.log`. Falta: o log do teste, música e FMV. |
| AvP 2 (`platform/xbox360/avp2/`) | compila e linka (29 MB, por causa do FFmpeg). Já tem: música DirectMusic e vídeos Bink (ver item 5), Win32 (`xbox/win32_xbox.cpp`), renderizador (`d3d7/`: o `d3d.ren` do próprio AvP 2 sobre um Direct3D 7 para o Xenos), controle (`xbox/input_xbox.cpp`), som (`xbox/mss_xbox.cpp`, mixer 48 kHz) e ordem dos bytes dos arquivos (`iltstream.h` e outros). **Nunca foi testado no console nem no Xenia.** |

## Pendente, em ordem

1. **Enviar o commit `e71155d` ao GitHub:** `cd /mnt/c/PortXbox360 && git push` no WSL. Antes, confira com
   `git status` que nada de outros projetos entrou (ver "Armadilhas": Star Fox e Doom 64 estão nesta pasta).
2. ~~Patch do código oficial do AvP 2~~ **feito:** `platform/xbox360/avp2/patches/avp2-source.patch` (61 arquivos),
   gerado de `si_avp2_sourcecode_v1/proj` (original) contra `proj/` (editado) por `build-work/mksrcpatch.sh`, que
   também confere 0 diferenças. O `build.sh` usa `si_avp2_sourcecode_v1/proj` por padrão. Depois de editar `proj/`,
   rode `wsl -e bash build-work/mksrcpatch.sh` de novo.
3. **Testar o AvP 1 no console** e trazer `avp1_log.txt`, `avp1.log`, `avp1_stderr.txt` e `avp1_stdout.txt` da pasta
   do jogo. Teste também abrindo o `avp1.xex` direto, sem passar pelo menu. Um `net_log.txt` ao lado do `.xex` com
   `<IP do PC> <porta>` manda o log por UDP para o PC.
4. **Testar o AvP 2** e corrigir o que aparecer:
   - **No AvP 2 inteiro:** o carregamento do primeiro mapa;
   - **Imagem:** cores, faces descartadas do lado errado, névoa, DXT;
   - **Controle:** sentido da mira e menus;
   - **Som:** esquerda/direita invertidos.
   - O AvP 2 precisa de `ltmsg.dll` e `cres.dll` do PC na pasta `avp2\` (os textos vêm deles).
5. **Música e vídeos do AvP 2 (feitos, compilam, não testados):**
   - **Música:** `xbox/ltdirectmusic_xbox.cpp` lê o arquivo de controle do nível (intensidades, transições) e toca os
     segmentos com o dmusic (GothicKit, `dmusic-master/` + `patches/dmusic.patch`: big-endian, tracks `seqt` e `mute`,
     aviso de fim de segmento), mixado a 48 kHz no `mss_xbox.cpp`. Motifs, segmentos secundários, reverb e curvas do
     `seqt` ainda não tocam.
   - **Vídeos:** os 4 logos `.bik`; `xbox/bink_xbox.cpp` (BinkVideoMgr) + `xbox/bink_ff.c` sobre um FFmpeg 7.1 só com
     Bink (`tools/ffmpeg_xsdk.sh`, feito pelo `build.sh`), imagem 4:3 com barras laterais, som no mixer.
   - **A melhorar:** o FFmpeg traz ~15 MB de tabelas de FFT estáticas (`ff_tx_tab_*`), o `avp2.xex` foi de 10 para
     29 MB.
6. **Partes que faltam no AvP 2:**
   - Lock do alvo de render (capturas de tela e efeitos que leem a tela);
   - MP3 (`AIL_decompress_ASI`);
   - texto via `HLTFONT` (`text_mgr_xbox.cpp` só mede, não desenha);
   - a tela de controles personalizados;
   - vibração.
7. **Vários:** música e FMV do AvP 1; demos gravadas do AvP 2 (`client/demomgr.cpp`, ainda em little-endian).

## Armadilhas já conhecidas

- **PowerShell e `bash -c`:** o PowerShell estraga as aspas do `bash -c`. Escreva o script num arquivo `.sh` (em
  `build-work/`) e rode com `wsl -e bash arquivo.sh`.
- **Cabeçalhos que colidem:** os do xsdk (`kernel.h`, `gpu.h`...) não podem ser incluídos junto com o `windows.h` do
  shim. Por isso `d3d7/xdev.c`, `xbox/xpad.c` e `xbox/xaudio.c` são C puro e ficam fora dos módulos.
- **Shaders (xsc):** o compilador não aceita chamadas de função nem `discard` ao lado de outros `if`. Use macros e
  aritmética (ver `d3d7/tl.frag`).
- **A libc do xsdk** não tem `fnmatch` nem `rmdir`.
- **Pilha:** a thread principal de um `.xex` do xsdk tem 1 MB de pilha. Os dois jogos rodam numa thread de 16 MB.
- **DLLs do AvP 2:** `cshell`, `object` e `d3d.ren` viram objetos `ld -r` isolados (`avp2_module()` no
  `CMakeLists.txt`) e são achados pelo `LoadLibrary` do shim.
- **Globais do `d3dren`:** os que o decomp só declara foram gerados por `tools/d3dren_globals.py`, que lê os padrões do
  `d3d.ren` original em `AvP360_Xbox360/avp2/`.
- **Edições no código de terceiros:** são feitas no lugar (`NOLF-Reconstructed-master/`, `nolfsrc-master/`, `proj/`),
  quase sempre dentro de `#if defined(AVP_XBOX360)`. Depois de editar, regenere os patches com
  `bash build-work/mkpatches.sh`.
- **O que não vai para o GitHub (`.gitignore`):** dados e ISOs dos jogos, `proj/`, `si_avp2_sourcecode_v1/`,
  `Lith22tools/`, o código de terceiros (`NOLF-Reconstructed-master/`, `nolfsrc-master/`, `dmusic-master/`) e o AvP1
  antigo (`3dc/`, `AvP_vc/`).
- **Outros projetos na mesma pasta:** `starfox360/`, `starfox360-teste1/`, `Doom 64/`, os `.rar`, `refs/` (tem ROM) e
  `docs/PORT_PLAYBOOK.md` / `docs/STARFOX_STATUS.md` não são do AvP e **não estão no `.gitignore`**. Nunca use
  `git add -A` ou `git add .` aqui: adicione só os caminhos do AvP (como faz `build-work/commit.sh`), ou mova esses
  projetos para outra pasta.
- **`AVP-master/`** tem só o README do AvP2 Source; a cópia completa usada é `si_avp2_sourcecode_v1/`.

## Sessão de 2026-11-12 (parar aqui, retomar amanhã)

Teste no console: o menu abriu, mas AvP1 e AvP2 derrubavam o console. Logs analisados e correções feitas (tudo salvo em disco, **nada commitado**):

- **AvP1** saía com status 1 logo após "avp1 iniciando": `check_game_directory` (build-work/nakedavp/src/engine/core/files.c) usava opendir/readdir. Agora usa stat direto sob `AVP_XBOX360` e loga em `avp1_log.txt` o que faltou. Patch regenerado (`regen.sh save`). **Não testado** depois disso.
- **AvP2:**
  - `win32_xbox.cpp`: `LoadLibrary` procura também em `game:\avp2\`; `ltmsg.dll`/`cres.dll`/`sres.dll` ausentes viram módulo vazio (só guardam textos de erro). Não há esses DLLs em nenhum lugar do PC.
  - `client_xbox.cpp`: loga o erro de `ClientMgr::Init` e (novo) `chdir("game:\\avp2")` no início do `main`, porque os .rez eram procurados em `game:\`. Era isso que dava `Init falhou 0x1B` no Xenia. **Esse último build (chdir) foi interrompido**: rode `wsl -e bash build-work/dobuild.sh` (usa XSDK_HOME=$HOME, log em /tmp/avp_build.log) e teste.
- **Xenia** (canary): `C:\Users\Usuário\Documents\Codex\2026-11-11\referenced-chatgpt-conversation-this-is-an\work\xenia\app\xenia_canary.exe <xex>`. `game:` é só leitura lá; os logs vão para `...\xenia\app\cache\avp2.log` (e avp1_log.txt). `--log_file=... --log_level=3` mostra as chamadas NtCreateFile.
- **Próximos passos:** rodar `avp2.xex` e `avp1.xex` no Xenia, ler os logs em `cache\`, corrigir o que aparecer; depois rodar `mksrcpatch.sh`/`mkpatches.sh` se editar árvores de terceiros; commitar só os caminhos do AvP.
- No console real: copiar a pasta `avp2\` inteira (a cópia do console não tinha).

**Controle (02/12):** mapeamento em input_xbox.cpp: LS mover (empurrar ate o fim = correr), RS mirar, RT atirar, LT tiro alternativo, A pular, B agachar, X recarregar, Y ativar, LB/RB arma anterior/proxima, D-pad cima visao/baixo lanterna/esq medcomp/dir energia, LS clique wall-walk, RS clique zoom, Back placar, Start pausa. Nos menus: D-pad/LS navegam, A seleciona, B volta. Barra de dicas com icones A/B nas cores do 360 (draw_controller_hints em d3d7_xenos.cpp). Nao testado com controle fisico.

**Widescreen (02/12):** 3D em Hor+ (FOV horizontal recalculado pelo aspecto do retangulo em clientmgr.cpp, sem esticar); UI/HUD 2D ampliados 1,5x sem distorcer em xdev.c (retangulos 2D alinhados aos eixos: dentro da area central 640x480 crescem a partir do centro, fora dela ficam presos a borda). Menus: 960x720 centralizados (pillarbox, fundo 4:3 original). HUD em jogo NAO verificado (nao consegui chegar a uma fase renderizada no Xenia); se algo ficar fora da tela, ajustar ui_scale_verts. Fundos 16:9 reais exigiriam arte nova.

**10/12, primeiro teste no console:** ClientMgr::Init dava 0x4C porque o console nao monta cache: (copia do cshell.dll falhava). GetTempPath em win32_xbox.cpp agora usa game:\temp\ quando cache: nao grava. Para reproduzir no Xenia: mount_cache = false no toml de C:\xenia-avp.

**10/12, 2o teste no console:** bootou, desenhou o 1o quadro e caiu com 0x80000002 (alinhamento) em default.xex+0x60bac0: lfs desalinhado em d3d_texture.cpp (escala de detalhe do .dtx, tambem em little-endian). Corrigido (DtxDetailScale). Para achar outros: bash build-work/unaligned.sh; endereco = 0x82000000 + module offset, resolver com build-work/a2l.sh. O Xenia NAO acusa acesso desalinhado.

**11/12, 3o teste no console:** chegou ao menu. Corrigidos dos dumps (tools/xdmp.py le o .dmp do Xenon Error Reporting e mostra excecao + pilha): (1) crash ao carregar o Single Player em FUN_10001420 (d3dren): o gerador de UV por vertice (env map) era chamado so com o destino (resto do __fastcall do x86) e lia lixo; agora recebe drawer+vertice+destino (unk/10001000.cpp). (2) crash na tela Display (SetRenderer com indice -1: lista so aceitava 4:3); agora aceita 16:9 e protege o indice. (3) item selecionado do menu invisivel: CLTGUITextItemCtrl::Render usa DrawMenu com o estado quando a fonte e de menu.

**11/12, 4o teste:** fase carregava e caia em sm_ConnectClientToWorld (CPacket::WriteType/ReadType gravavam float desalinhado: agora memcpy em packet.h). Videos: Update devolvia LT_FINISHED via contagem de quadros = 1 (bink_ff.c le a contagem do cabecalho .bik), BACKBUFFER hook cai para g_pBackBuffer, video em tela cheia 16:9 com corte (sem barras), fora da escala 1,5x da UI. FillRect na tela (destaques de listas, ex. dificuldade) vai direto ao renderizador (xdev_fill_screen). Dificuldade NAO verificada no Xenia.

**14/12, 5o teste (2 dumps, c0000005 em 0x8262aa70 / 0x8262aa78):** falta de memoria (milhares de "sbrk commit failed"). Do heap de 386 MB, ~190 MB eram WAVs de MUSIC/WAVETRACKS inteiros e ~90 MB bancos DLS repetidos. Corrigido: musica WAV em streaming (mss_xbox.cpp, anel + thread de leitura), cache de DLS por nome de arquivo (dmusic Loader.c). **Threads:** no 360 uma thread nova fica no nucleo de quem a criou; tudo rodava na thread de hardware 0. Agora xthread_move (xaudio.c): jogo 0, audio/musica 2, filmes 4, leitura de musica 5. **Filmes:** decodificacao e conversao em outra thread com fila de 4 quadros (bink_ff.c), FFmpeg -O3 sem --enable-small, superficies de 32 bits sobem direto, texturas livres reaproveitadas (xdev.c). Tela de loading parada por padrao (a thread dela desenhava junto com o carregamento, sem trava); DynamicLoadScreen 1 reativa. Dicas A/B somem no loading e em jogo. O player foi testado no host com ASAN/TSAN. NAO testado no Xenia (o usuario parou: PC sem memoria) nem no console.
## 14/12 (tarde) - salvar/carregar, falta de memoria, HUD 16:9 e menus do controle

NADA disto rodou no console nem no Xenia: so compilacao, leitura do codigo e testes no PC (musica e cache).

- Saves: `game_serialize.cpp` gravava a contagem de world models e o CRC sem trocar os bytes e lia trocando: nenhum save
  carregava, e a volta a uma fase (keepalive) tambem nao. `IsInvalid()` do CLTMessage_Stream diz ao jogo que a mensagem e
  de save (ids de serializacao). O save e montado na memoria e trocado por `.tmp` + rename. Saves feitos antes nao servem.
- Sem memoria: `xbox/xmsg.c` mostra a caixa do sistema e o jogo sai limpo; `dsi_OnMemoryFailure` so faz longjmp na thread
  do jogo; `-fcheck-new`.
- Tela 2D virtual de 853x480 (`AVP360_UI_W/H` no prefixo, `XDEV_UI_W/H` em xdev.h): `g_ScreenSurface` tem esse tamanho, o
  motor marca os desenhos 2D com `xdev_ui(1/0)` e xdev.c amplia 1,5x. Retangulos de camera estao nessas coordenadas e
  cm_Render converte. `avp360_WideFov` e o unico Hor+ (cm_Render e Get3DCameraPt). `xdev_overlay` nao existe mais.
  Os modelos 3D dos menus usam `GetSceneRatio()` (altura). 2D com filtro; `avp360_BleedEdges` evita borda magenta.
- Menus: sem multiplayer; Controls abre a tela do mouse refeita (inverter, sensibilidade, mapa dos botoes); criar perfil da
  um nome sozinho; textos trocados em `pad_text` (win32_xbox.cpp). A sensibilidade e o zoom agora valem no analogico.
- RunLock (ligado de fabrica) invertia andar/correr no analogico: ignorado em PlayerMovement.cpp.

## 14/12 (noite) - memoria, travadinhas, paredes pretas (v3)

Rodado no Xenia (fase 1 do fuzileiro, 4 min parado na abertura, log limpo). NAO rodado no console.

- **Memoria:** heap na fase 329 -> 136 MB. O mapa pre-carrega 542 WAVs inteiros (~225 MB): agora PCM >= 128 KB sem cue, e
  tudo que passa de 48 MB, toca em streaming (soundbuffer.cpp, `avp360_open_pcm_stream` em mss_xbox.cpp). Use-after-free
  corrigido: `Unload` avisa o SoundMgr (`ForgetSampleBuffer`). Texturas pequenas saem de paginas de 4 KB (antes >= 64 KB cada).
  `cmake -DAVP2_HEAPPROF=ON` liga o relatorio de quem segura o heap (deixa o jogo lento; DESLIGAR na versao final).
- **Disco:** cache de 24 MB com leitura adiantada progressiva (xfcache.c); janela de 4 KB nas leituras miudas (rezfile.cpp):
  5,2 M -> 21 mil leituras no loading.
- **GPU/CPU:** poligonos seguidos de mesmo estado saem num envio so (`xdev_batch`): 2240 -> 129 desenhos por quadro.
- **Paredes pretas:** `FUN_100099b9` (unk/100098d0.cpp) tinha os dois ramos finais trocados (bug da reconstrucao): toda
  superficie com lightmap era projetada duas vezes e sumia. Caixas pretas: `(uint16)m_pLMAnimRefs[j]` em tagnodes.cpp pegava
  a metade errada em big endian.
- Teste: `build-work/btest.sh` (compila e instala) e `tools/xenia_test.ps1`. Captura: criar `AVP2\dump_frames.txt` (so quadros
  multiplos de 3000).
