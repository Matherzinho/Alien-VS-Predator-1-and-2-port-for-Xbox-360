# AVP2 Xbox 360 v9 • 17/12/2026

Executável 958F19A310F1C5EB57246AB15BE0AC1C (MD5), símbolos build-work/avp2-20261217-v9.elf. Marcadores controls-v9 e avp2-v9.txt. Pacote AVP2-Xbox360-17-12-v9.rar com AVP2/default.xex. Preservar dados e saves. Para testar, iniciar uma campanha nova. Um Reload.sav de uma versão anterior reproduziu atributos infinitos na leitura dos personagens. A v9 corrige a leitura dos arquivos de configuração e não migra saves.

## Investigação

Os três logs de 16/12 e os dois marcadores confirmam a v8. Quatro regiões de código de default.xex1.dmp coincidem com o ELF v8, inclusive a instrução 0x8260b5a4. A exceção c0000005 foi uma leitura nula na chamada virtual de PFormat::Init. O desenho de iluminação dinâmica em 10007930.cpp usava uma estrutura substituta de bytes sem construir PFormat. Agora usa a definição de lightmap.h. A correção foi compilada e exercitada no emulador. A reprodução exata no hardware ainda falta.

No teste de movimento, flags=41 e a direção mudava mas o jogador ficava parado. A aceleração era -inf e o deslocamento NaN. CButeMgr::GetDouble recusava inteiros e retornava -DBL_MAX. Agora aceita valores numéricos e usa fallback finito. Corrigida também a saída sem deslocamento de UpdateMovement. O analógico direito independe da opção MouseLook do PC. Start usa a tecla de pular durante as cenas e libera a tecla ao soltar. Quando não há mais gatilho de cena em execução, um novo pedido de pular desativa câmeras externas que ficaram ligadas no modo solo. Isso pode afetar uma câmera roteirizada sem gatilho, por isso use Start apenas para pular. Y ativa objetos.

A mandíbula lê PCM de 16 bits little-endian e de 8 bits sem sinal centralizado em 128. Há ajuste de amplitude e correções na reutilização de controles e nos índices. O log jaw confirma cálculo da amplitude, não a qualidade visual de cada rosto. A animação depende de modelo com LowerJaw e diálogo marcado para sincronização.

Na troca de mapa, TinySoundFont liberava com free um objeto alocado com cabeçalho privado de DirectMusic. Corrigido o par de alocação e liberação. A fila de música agora mantém e libera referências dos segmentos, inclusive quando o próximo evento ainda não deve tocar. O teste build-work/test_music_v9.c revelou 6.448.672 bytes retidos antes da correção da fila. Depois passaram dez ciclos de carga, reprodução e descarte com sanitizadores e saldo zero no alocador. Passaram também 618 falhas injetadas e o teste de qualidade High. Patches regenerados e reaplicados com zero diferenças.


## Validação final

O escurecimento de saída no Marine pausava a partida antes da troca de mapa. No Xbox 360 a saída agora chama diretamente HandleLoadNewLevel, sem o fade final. As três campanhas passaram da abertura. Teste no Xenia com entrada simulada em pastas independentes. Os logs build-work/v9-release-{0,1,2}/AVP2/default.log mostram 14 posições distintas no Marine, 19 no Predador e 28 no Alien com comando de corrida ativo, além de variação do eixo de mira. Amplitudes da mandíbula registradas em Marine e Predador. Marine e Predador terminaram pelo tempo de 70 e 69 segundos. O teste Alien terminou aos 61 segundos pelo limite de 5 GB do emulador no PC. Sem erro de memória registrado pelo jogo nesses trechos. Faltam teste físico, inspeção visual dos rostos e sessões longas. O scanner aponta 95 instruções ignoradas pelo Xenia. O RAR foi extraído e o XEX conferido contra os três testes.
