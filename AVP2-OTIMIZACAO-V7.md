# AvP2 Xbox 360: v7, superficies e uploads de texturas High

Entrega: `Desktop/AVP2-Xbox360-atualizacao-15-12-v7.rar`, copia na raiz do projeto.
Contem apenas `AVP2/default.xex`, MD5 `42C5A910C901D32D923CA222B9C1DB61`.
ELF correspondente: `build-work/avp2-20261215-v7.elf`. Marcador de boot: `high-surface-v7`.

## Alteracoes

- Copias de superficies sem escala e sem chave de cor usam recorte calculado uma vez e memmove por linha.
  Evita divisoes/coordenadas por pixel e preserva a origem em self-blits com regioes sobrepostas.
- Locks DDLOCK_READONLY nao marcam a superficie como alterada; repetir a mesma chave de cor tambem nao.
  Locks com retangulos invalidos sao recusados e fills com area vazia terminam antes de calcular ponteiros.
- Upload de mipmaps apenas marca a necessidade de invalidar o cache da GPU. A invalidacao ocorre uma vez
  antes do primeiro desenho que usa a textura, mesmo se o sampler ja estiver ligado. Nao muda a resolucao,
  filtragem, os pixels nem o numero de mipmaps. `avp2 perf:` agora informa `invalidacoes` separadamente.
- Se a conversao ou o upload de um nivel falhar, descarta a cadeia parcial e permite nova tentativa.
  Antes, o nivel podia ficar marcado como limpo e a textura incompleta continuar sendo usada.
- Native16 verifica todas as mascaras de cor/alfa de cada mip antes de enviar a cadeia sem conversao.
- Relatorios de alocacao de texturas tem intervalo minimo de 600 quadros, evitando escrita excessiva no log
  em cenas com lightmaps animados e muitas texturas recicladas.

Mantidos o preset Xbox360High, mip original ate o limite de 2048 do port, 720p e correcoes de memoria da v6.
Nenhuma arvore de terceiros foi modificada nesta rodada; patches da v6 continuam validos.

## Verificacoes

- Build Release passou, HEAPPROF/TRACE/TRACE_ENGINE OFF. Arquivo RAR verificado com `Rar t`.
- ASAN/UBSAN: 30000 copias com recortes, coordenadas negativas, pitches com padding e sobreposicao, nos
  formatos de 8/16/32 bits, comparadas com copia de origem preservada (`test_surface_v7.cpp`).
- ASAN/UBSAN: uploads de mips agrupados, uso repetido, atualizacao e handles/residencia invalidos
  (`test_upload_v7.py`); 16 cenarios de falha de alocacao/upload e nova tentativa (`test_surface_failure_v7.py`).
- Regressao: 2 milhoes de operacoes de estado, 10,25 milhoes de vertices, 75 layouts do anel GPU, preset High,
  1000 rebuilds de presets e 80000 operacoes concorrentes do orcamento musical passaram.
- Xenia escondido, videos desligados somente na pasta de teste, limite 5 GB e protecao de 4 GB livres no PC.
  Marine: 95 s totais (~75 s dentro da fase), heap ~155 MB. Alien: 56 s totais (~35 s de fase), heap ~111 MB.
  Sem falhas de memoria registradas nesses trechos; encerramentos programados. Captura Alien inspecionada.
  Predator: 56 s totais (~35 s de fase), heap ~122 MB, sem falhas de memoria; captura inspecionada e
  encerramento programado. Resultado preservado em `build-work/xenia-v7-predator-high.log`.
- Logs: `build-work/xenia-v7-marine-high.log`, `xenia-v7-alien-high.log`, `xenia-v7-predator-high.log`.
  Captura: `build-work/v7-alien-9000.png`.

Ainda nao testada no Xbox/dev kit. Os testes cobrem as aberturas das campanhas, nao combate prolongado,
todos os mapas ou salvar/carregar. FPS do Xenia fora da tela nao garante fluidez no console.
Nao ha arquivos de teste no pacote. Nenhum commit/push.
