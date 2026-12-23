# AvP2 Xbox 360: v6, crash do dev kit e texturas High

Entrega: `Desktop/AVP2-Xbox360-atualizacao-15-12-v6.rar`, com copia na raiz do projeto.
Contem apenas `AVP2/default.xex`. MD5 do xex: `8046368FA79C856AE9CFEC6978F4D207`.
Mesmo xex em `AVP2/default.xex` e `build/avp2.xex`; ELF: `build-work/avp2-20261215-v6.elf`.
Identificacao no log: `build 2026-12-15 high-memory-v6`.

## Diagnostico dos arquivos recebidos

`Downloads/default.log`, 288629 bytes, e `Downloads/default.xex.dmp`, 477050264 bytes, de 15/12/2026.
O log tem diagnosticos antigos (vigia/perfil, sem marcador v4/v5), erros de alocacao `0xC0000017` e falhas
durante o carregamento de bancos da musica M1Theme. O dump termina em `c0000005`, endereco `8262aa78`:
`stw r7,0(r9)` com destino zero, apos um ramo que detectou ponteiro nulo. E uma falha de escrita apos OOM.
Os trechos de codigo nao correspondem aos ELFs retidos v4/v5; nao atribuir nomes de funcoes a esses enderecos
usando o ELF atual. Inspecao: `build-work/diagnose_dump_v6.py` e `dump-v6-code.bin`.

## Correcoes de memoria

- Testes de falha de alocacao reproduziram crash no caminho de limpeza da biblioteca de musica: ao falhar a
  alocacao de um vetor de instrumentos, `DmBand_release` percorria esse vetor nulo. Os caminhos equivalentes
  dos instrumentos, regioes e articuladores DLS tambem receberam protecao.
- Corrigida a propriedade das referencias quando a insercao no cache DLS/style falha: liberar o objeto sem
  deixar referencia extra ou ponteiro pendente para o chamador.
- Corrigidos vazamentos de notas/curvas e patterns quando a insercao nas listas do style falha.
- DirectMusic e os buffers lidos pelo resolver usam um orcamento compartilhado de 64 MB, com contagem atomica.
  Ao falhar um carregamento por memoria, parar as tentativas seguintes, liberar o nivel musical e retornar erro.
  A fase pode continuar sem essa trilha em vez de consumir a memoria restante. Isto nao limita todo o audio:
  os streams WAV/Miles e algumas estruturas do sintetizador ficam fora desse orcamento.
- O callback `cm_OnMemoryFailure` deixou de apenas imprimir: encaminha a falha final para a saida de OOM do motor,
  respeitando a guarda de thread ja existente. As otimizacoes anteriores de streaming/cache continuam presentes.
- Corrigida a propriedade dos presets de desempenho: a lista agora guarda copias, pois Term/rebuild apagam as entradas.
  Antes, esses caminhos podiam tentar apagar presets estaticos.

## Texturas

Havia um limite efetivo de 256x256, independente do nome do preset: os globais de largura/altura maximas estavam
separados da estrutura GetCaps na reconstrucao e continuavam zerados. A selecao de mip usava o fallback 256.
Agora esses globais recebem explicitamente os limites do dispositivo (2048x2048) e o shim anuncia superficies maiores
que a tela. A selecao de textura usa o mip original, com reducao apenas se necessario para caber no limite do port.

Os presets de PC nomeiam desempenho: `.DefaultExtraLow` tinha os valores de maior qualidade. Por isso foi criado
o preset `.Xbox360High`, copiando esses valores (DetailLevel 4, GroupOffset -1, 32BitTextures/Lightmaps 1, Trilinear 1).
Ele e aplicado no inicio, mesmo com um autoexec antigo. Nao e necessario substituir o autoexec do console.
O log confirmou a mudanca de `source=512x512 selected=256x256 mip=1` para `source=512x512 selected=512x512 mip=0`.

## Validacao

- Build Release passou; HEAPPROF, TRACE e TRACE_ENGINE OFF. RAR passou em `Rar t` e so contem o xex.
- `build-work/test_music_v6.c`: carregamento real de AMBIENT1.SGT e suas dependencias M1Theme com ASAN;
  falha injetada em cada um dos 618 pontos de alocacao do carregamento, depois orcamentos de 32 KB a 64 MB.
  Todos passaram sem crash nem memoria pendente. Log: `build-work/music-v6-faults.log`.
- `build-work/test_quality_v6.py`: ASAN/UBSAN, preset High, 1000 reconstrucoes/limpeza da lista de presets,
  selecao de mip para texturas de 128 a 4096 e 80000 operacoes concorrentes no orcamento musical.
- Xenia escondido, teto de 5 GB e protecao de 4 GB livres no PC, videos desligados apenas na pasta de teste:
  Marine, 92 s totais/~75 s de fase, heap ~155 MB; Predator, 55 s/~35 s de fase, ~122 MB;
  Alien, 57 s/~35 s de fase, ~111 MB. Encerramentos programados, sem falhas de memoria registradas nesses trechos.
  Musica pronta, consumo contabilizado ~6,5 MB (Marine) e ~6,3 MB (Predator), abaixo de 64 MB.
- Teste integrado de recuperacao: `music_budget_kb.txt` com 32 KB SOMENTE na pasta de teste, interrompeu o
  carregamento musical, liberou o nivel e manteve a fase Marine em execucao por ~25 s apos o loading.
  Esse teste precedeu o ajuste final do limite de textura; o codigo de recuperacao de musica e o mesmo.
- Logs: `build-work/xenia-v6-marine-high.log`, `xenia-v6-predator-high.log`, `xenia-v6-alien-high.log`,
  `xenia-v6-music-budget32.log`. Config High verificada: `build-work/v6-high-verified.cfg`.
  Capturas inspecionadas: `build-work/v6-marine-12000.png`, `v6-predator-9000.png`.
- Patches NOLF, dmusic e proj regenerados; aplicacao reproduziu as arvores locais com zero diferencas.

Nao testado no dev kit apos estas correcoes. Xenia nao substitui a validacao do hardware, pula instrucoes listadas
no build e usa renderizacao fora da tela. Nao foram validados combate prolongado, todos os mapas, transicoes e
salvar/carregar. Nao prometer funcionamento perfeito nem FPS do console com base nestes testes.
Nenhum commit/push. Nenhum autoinput, dump_frames ou music_budget_kb na entrega.
