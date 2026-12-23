# AVP2 Xbox 360 v13 — memória da campanha Alien

## Diagnóstico

No Xenia Canary o display do xsdk falhou com 0xC00000B5. O port passou a renderizar em uma textura de 1280 × 720. A v12 esperava pela GPU, mas não avisava o emulador da apresentação de quadros nesse caminho. O crescimento de vários GiB ocorreu na memória privada do processo no PC. O heap ativo do jogo se manteve perto de 149 MiB durante a jogabilidade.

Na v13 o caminho fora da tela chama xsdk_gpu_swap a cada oito quadros antes da sincronização da textura. A apresentação normal no console continua usando xsdk_present_end. A declaração da função acompanha a ABI privada em xsdk/src/gpu_private.h e precisa ser conferida se o SDK mudar. O log agora inclui a memória total reservada pelo alocador e o espaço livre dentro dela.

## Controles experimentais

- A v12 atingiu 6.191 MiB sem leitura de volta da GPU e 6.184 MiB com leitura completa. Desativar a leitura não resolveu.
- Na cópia de diagnóstico sem envio de desenhos entre os segundos 12 e 24 do renderizador, o processo passou de 2.095 para 2.119 MiB entre os segundos 15 e 24 do PC. Retomados os desenhos, chegou a 2.917 MiB no segundo 38. Essa interrupção não faz parte da v13.
- Só com a mudança de apresentação, o teste sem leitura de volta chegou ao fim de 85 segundos com pico de 1.239 MiB.
- Os testes usaram controle simulado, som silenciado e perfis separados. Os registros estão em build-work/alien-*/AVP2. O arquivo host.csv contém segundo, memória privada em MiB, conjunto de trabalho em MiB e número de handles. Use build-work/compare13.ps1 para comparar as medições.
- O scanner do Xenia apontou 95 instruções ignoradas. A verificação no emulador não cobre todo o comportamento do hardware. O teste não exclui vazamentos em outras fases ou após várias horas.

Executável MD5 24F3DAA2A7DE308FD23A3A1FA4BAC1FE. Símbolos em build-work/avp2-v13.elf. ZIP conferido com apenas AVP2/default.xex.

## Comparação final com leitura completa

| Memória privada do Xenia em MiB | 15 s | 30 s | 55 s | 70 s | 130 s |
|---|---:|---:|---:|---:|---:|
| v12 | 2117 | 3311 | 4712 | 6184 | encerrado pelo limite |
| v13 | 1085 | 1152 | 1253 | 1254 | 1254 |

A v13 completou 135 s programados. O heap ativo na jogabilidade variou de 152.242 a 153.690 KiB. Houve um aumento final de cerca de 1,2 MiB dentro da mesma arena de 155.376 KiB. Sem evidência de crescimento contínuo ou falhas de alocação nesse intervalo.
