# AVP2 Xbox 360 — stream-v11

O ZIP contém apenas AVP2/default.xex. MD5 conferido após compactação em 6284B00C677B1F02D6576F7F45202064. Símbolos em build-work/avp2-v11.elf.

O mixer evita interpolação em 48 kHz com posição inteira. A leitura de WAV descarta quadros parciais, preenche silêncio de 8 bits com 128 e invalida a posição após falha de leitura ou busca. Foram mantidas as texturas High.

## Verificação

- build-work/test_stream11.py passou em 40 mil blocos com e sem sanitizadores e verificou leituras incompletas, falha de busca, falta de dados, fim e limite de repetição. No PC, 100 mil blocos estéreo a 48 kHz levaram 90,8 ms na v10 e 30,5 ms na v11 sem sanitizadores. Isso não mede FPS.
- build-work/test_mixer_20261215.py passou em 96 mil blocos.
- build-work/check11.py confirmou posições e mira variadas e flags de disparo com comandos simulados nas três campanhas. Xenia sem saída sonora. Alien atingiu o limite do processo de 5 GB aos 65 s. Marine e Predator chegaram ao fim do teste aos 68 s. Sem validação auditiva ou teste prolongado no dev kit.
