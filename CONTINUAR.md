# Continuar o port AvP 1 & 2 para Xbox 360

Resumo para retomar o trabalho em outra conversa. Detalhes técnicos de cada parte: [docs/STATUS.md](docs/STATUS.md).

## Onde está

- **Pasta:** `C:\PortXbox360` (no WSL: `/mnt/c/PortXbox360`)
- **GitHub:** https://github.com/Matherzinho/Alien-VS-Predator-1-and-2-port-for-Xbox-360 (branch `main`, commit
  `5058291`), mais o commit do `avp2-source.patch`.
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
    `avp2-source.patch`.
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
| AvP 2 (`platform/xbox360/avp2/`) | compila e linka (10 MB). Já tem: Win32 (`xbox/win32_xbox.cpp`), renderizador (`d3d7/`: o `d3d.ren` do próprio AvP 2 sobre um Direct3D 7 para o Xenos), controle (`xbox/input_xbox.cpp`), som (`xbox/mss_xbox.cpp`, mixer 48 kHz) e ordem dos bytes dos arquivos (`iltstream.h` e outros). **Nunca foi testado no console nem no Xenia.** |

## Pendente, em ordem

1. ~~Patch do código oficial do AvP 2~~ **feito:** `platform/xbox360/avp2/patches/avp2-source.patch` (61 arquivos),
   gerado de `si_avp2_sourcecode_v1/proj` (original) contra `proj/` (editado) por `build-work/mksrcpatch.sh`, que
   também confere 0 diferenças. O `build.sh` usa `si_avp2_sourcecode_v1/proj` por padrão. Depois de editar `proj/`,
   rode `wsl -e bash build-work/mksrcpatch.sh` de novo.
2. **Testar o AvP 1 no console** e trazer `avp1_log.txt`, `avp1.log`, `avp1_stderr.txt` e `avp1_stdout.txt` da pasta
   do jogo. Teste também abrindo o `avp1.xex` direto, sem passar pelo menu. Um `net_log.txt` ao lado do `.xex` com
   `<IP do PC> <porta>` manda o log por UDP para o PC.
3. **Testar o AvP 2** e corrigir o que aparecer:
   - **No AvP 2 inteiro:** o carregamento do primeiro mapa;
   - **Imagem:** cores, faces descartadas do lado errado, névoa, DXT;
   - **Controle:** sentido da mira e menus;
   - **Som:** esquerda/direita invertidos.
   - O AvP 2 precisa de `ltmsg.dll` e `cres.dll` do PC na pasta `avp2\` (os textos vêm deles).
4. **Música e vídeos do AvP 2 (feitos, compilam, não testados):**
   - **Música:** `xbox/ltdirectmusic_xbox.cpp` lê o arquivo de controle do nível (intensidades, transições) e toca os
     segmentos com o dmusic (GothicKit, `dmusic-master/` + `patches/dmusic.patch`: big-endian, tracks `seqt` e `mute`,
     aviso de fim de segmento), mixado a 48 kHz no `mss_xbox.cpp`. Motifs, segmentos secundários, reverb e curvas do
     `seqt` ainda não tocam.
   - **Vídeos:** os 4 logos `.bik`; `xbox/bink_xbox.cpp` (BinkVideoMgr) + `xbox/bink_ff.c` sobre um FFmpeg 7.1 só com
     Bink (`tools/ffmpeg_xsdk.sh`, feito pelo `build.sh`), imagem 4:3 com barras laterais, som no mixer.
   - **A melhorar:** o FFmpeg traz ~15 MB de tabelas de FFT estáticas (`ff_tx_tab_*`), o `avp2.xex` foi de 10 para
     29 MB.
5. **Partes que faltam no AvP 2:**
   - Lock do alvo de render (capturas de tela e efeitos que leem a tela);
   - MP3 (`AIL_decompress_ASI`);
   - texto via `HLTFONT` (`text_mgr_xbox.cpp` só mede, não desenha);
   - a tela de controles personalizados;
   - vibração.
6. **Vários:** música e FMV do AvP 1; demos gravadas do AvP 2 (`client/demomgr.cpp`, ainda em little-endian).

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
- **O que não vai para o GitHub (`.gitignore`):** dados e ISOs dos jogos, `proj/`, `Lith22tools/`, o código de
  terceiros e o AvP1 antigo (`3dc/`, `AvP_vc/`).
