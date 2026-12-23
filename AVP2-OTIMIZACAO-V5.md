# AVP2 Xbox 360: v5 de 15/12/2026

Entrega: `Desktop/AVP2-Xbox360-atualizacao-15-12-v5.rar`, com copia na raiz do projeto.
Contem apenas `AVP2/default.xex`. MD5 do xex: `C86123A5BECF881746F6E23EE9FEEEAC`.
ELF correspondente: `build-work/avp2-20261215-v5.elf`.

## Mudancas

- Renderizador: estados de render e textura usam contadores de diferencas em relacao ao ultimo desenho.
  Alterar e restaurar um estado antes do desenho nao exige comparar os arrays inteiros. Invalidacao por
  quadro, superficie, textura e viewport continua valendo.
- Vertices: quatro formatos pretransformados comuns usam conversao especializada, com decisoes de layout
  fora do loop. Cores, especular, UVs e a selecao de coordenadas do segundo estagio foram preservadas.
- Cache REZ: busca de blocos por tabela hash, mantendo a politica de descarte, leitura antecipada e limite
  de 24 MB. Evitar a varredura dos 384 blocos reduz trabalho sob a trava compartilhada pelas threads de leitura.
- GPU: vertices e indices do mesmo desenho sao reservados juntos no anel. Desenhos grandes demais para
  a reserva conjunta sao recusados antes de escrever; o anel nao pode virar entre as duas partes.
- Log: linhas `avp2 perf:` a cada cinco segundos mostram FPS observado, tempo medio/maximo de Update,
  quantidade de Updates acima de 16,7 e 33,3 ms, espera acumulada em fences/present e uploads de textura.
  Trocar entre entrada de jogo e menus reinicia a janela para separar loading de gameplay.
  As esperas sao totais do intervalo, nao tempo de execucao da GPU nem valores por quadro.
- Inclui as correcoes de memoria anteriores e o mixer da v4. Configuracao grafica e resolucao mantidas.

## Validacao

- Build Release passou; HEAPPROF, TRACE e TRACE_ENGINE desligados. `Rar t` passou.
- `build-work/test_render_v5.py`: ASAN/UBSAN, 2.000.000 operacoes de estado iguais ao renderizador anterior;
  10.255.068 vertices iguais byte a byte, nos quatro layouts e com selecao de UVs.
- `build-work/test_cache_v5.c`: ASAN/UBSAN, 64.000 leituras em quatro threads com descarte, trim, fechamento,
  reabertura e EOF; 500.000 leituras pequenas em cache verificadas. Mesmo teste passou no cache anterior.
- Microbenchmarks instrumentados no host: cache 161,0 -> 25,3 ms; vertices 442,6 -> 291,3 ms.
  Sao medidas de rotinas isoladas no PC com sanitizers, nao ganhos de FPS no PowerPC/Xbox 360.
- `build-work/test_ring_v5.py`: ASAN/UBSAN, 75 layouts aceitos verificados, mais rejeicoes por tamanho,
  incluindo limites do anel, indices pares/impares e conteudo dos vertices.
- ThreadSanitizer nao iniciou neste WSL (`unexpected memory mapping`); nao foi uma verificacao TSAN concluida.

Xenia escondido, videos desligados apenas na pasta de teste:

| Campanha | Teste total | Tempo aproximado dentro da fase | Heap observado | Encerramento |
|---|---:|---:|---:|---|
| Marine | 71 s | 50 s | 136 MB | Protecao do limite de 3 GB do emulador |
| Alien | 57 s | 35 s | 100 MB | Tempo programado apos entrada na fase |
| Predator | 55 s | 35 s | 110 MB | Tempo programado apos entrada na fase |

Nenhuma falha de memoria do jogo registrada nesses trechos. Alien e Predator tiveram capturas inspecionadas.
Logs: `build-work/xenia-v5-marine.log`, `xenia-v5-alien.log`, `xenia-v5-predator.log`.
Capturas: `build-work/v5-alien-9000.png`, `v5-predator-9000.png`.

Ainda nao testado no console. Estes testes cobrem as aberturas das tres campanhas, sem validar combate prolongado,
todos os mapas, transicoes ou salvar/carregar. Xenia usa o backend fora da tela e pula 95 instrucoes listadas no build;
seu FPS nao comprova o FPS do console. Para confirmar fluidez no Xbox, testar esta v5 e analisar seu `default.log`,
especialmente as linhas de desempenho durante gameplay e os contadores de falha de memoria.

Nenhuma arvore de terceiros foi modificada nesta sessao; nao houve commit ou push.
