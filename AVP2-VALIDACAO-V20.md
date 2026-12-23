# AVP2 v20 — validação parcial, 23/12/2026

Ainda não liberada para Dave. O ZIP v19 da área de trabalho não foi substituído.

## Correções

- Diálogos PCM em streaming: a mandíbula agora consulta a amplitude dos quadros publicados no anel do mixer. A leitura é limitada ao trecho disponível, protegida pelo lock do mixer e não carrega o WAV inteiro. O caminho antigo continua para sons em memória.
- Loading: removido o segundo avanço dos trackers, que ocorria dentro de DrawSFX pelo relógio dos menus. Agora há um único avanço pelo relógio do loading, intervalo limitado, reinício de todos os modelos ScaleFX/character no tempo zero e sem transição anterior. Os primeiros quadros entram no log da campanha.
- Texturas: um upload submete lotes pendentes e espera leitores anteriores da GPU antes de escrever na memória da textura. Falha de fence devolve erro em vez de sobrescrever pixels ainda em uso. Isto endurece a sincronização; não comprova que todo o flicker relatado foi eliminado.

## Evidência

- `build-work/face20-close.png`: nove recortes consecutivos da mesma fala de um Marine, com a boca abrindo e fechando. Testado um interlocutor da abertura, não todos os modelos/falas.
- `build-work/validate20-final-0`, `-2`, `-1`: Marine 102 s, Alien 61 s e Predator 61 s, sem crash; picos do Xenia aproximadamente 1,3 / 1,2 / 1,1 GB. Os trackers dos três loadings registram tempo inicial zero e avanço positivo. Houve mudanças posteriores apenas na versão/roteamento inicial dos logs e remoção da instrumentação temporária.
- `build-work/v20-final-smoke`: binário final sem fixture, 47 s, pico de aproximadamente 1,3 GB. Loading e entrada em jogo/transição, sem crash. `avp2-v20-debug.txt` identifica a compilação.
- `build-work/test_streamjaw20.py`: ASan/UBSan, PCM16 estéreo, PCM8 mono, volta do anel, limites publicados, seek, pausa e EOF. Passou.
- `build-work/test_input20.py`: usa a função real xi_ReadInput. Y gera Activate; depois de remapear, X gera Activate e Y Reload; Back+X seleciona hacking; menus bloqueiam as ações de jogo. Passou com ASan/UBSan.
- `build-work/test_panel20_binding.py`: defaults, presets, customização, persistência e limites. Passou.
- Patches regenerados com `build-work/patch15.py`, dry-run sem erro. `git diff --check` nos arquivos do port alterados nesta etapa sem erro.

## Painel: ainda não aprovado

O mapa original contém a tampa `D-S3hs-panel-0` em (-1126,66,493) e o alvo `H-S3hs-hack-0` em (-1127,70,499). O alvo começa oculto; abrir a tampa envia `Hidden 0`. O hacking dura 2 s e aciona `T-S3hs-Hacked-0`.

Trajetos e testes locais com teleporte chegaram à região, mas o raycast da mira só registrou tipo 0 (cenário comum). Não foi obtida captura com o prompt correto nem comprovação de abertura/hacking com os dois layouts. Não confundir o teste isolado de entrada com validação da interação no mapa.

Fixtures: `build-work/panel-fixture20*.xex`, `panel20-fixture-*`, `panel20-scan`. São exclusivamente de teste. O código temporário foi removido de InterfaceMgr.cpp, o arquivo foi tocado para forçar rebuild e o ELF final não contém `PANEL FIXTURE`/`panelAimLocked`.

## Artefatos locais

- `AVP2/default.xex` e `build-work/avp2-v20-debug.xex`: MD5 `19AFD0A1F350606E68AE5C019969DCA7`.
- `build-work/avp2-v20-debug.elf`: símbolos correspondentes.
- Identificador de execução: `avp2-v20-debug.txt`.

Ainda faltam: prompt e acionamento no painel com Y/X remapeado, mais personagens em close, comparação visual dos loadings com a referência, reprodução das cenas exatas de flicker do Dave e validação no DevKit. O Xenia ainda avisa sobre 95 instruções não emuladas. Testes curtos e métricas do emulador não garantem fluidez nem estabilidade no Xbox 360.
