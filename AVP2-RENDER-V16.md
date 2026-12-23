# AVP2 v16 — névoa, iluminação e skins

Executável render-v16. MD5 8624B8D23E7B6AA2564680D61A05133B. Símbolos em build-work/avp2-v16.elf.

Foram corrigidas causas concretas de defeitos visuais. A versão não encerra todas as pendências do port.

## Correções

- Cinco escritas de alfa da névoa em d3d_draw.cpp usavam o byte 3 do uint32, conforme a memória little-endian do PC. No PowerPC big-endian esse byte é o canal azul. Agora as funções alteram numericamente os bits 24 a 31, preservando RGB.
- Duas rotinas de iluminação dinâmica em d3d_drawsky.cpp e drawworldmodel.cpp ainda acessavam RGB pelos offsets de x86. Esses acessos agora usam os campos tipados de TLRGB, preservando o alfa no layout do Xbox.
- Duas funções de conversão dos mapas de luz dinâmica em 10032583.cpp recebiam um TLRGB, mas liam seus bytes como BGR de x86. Agora usam os campos r, g e b. O caminho antigo podia inclusive interpretar o byte de alfa não inicializado como cor.
- Três montagens de nomes de skins em WeaponModel.cpp passavam CString diretamente aos argumentos variáveis de sprintf. Agora passam o ponteiro de texto explicitamente e usam snprintf com limite do buffer. A mudança cobre criação de arma, troca e recomposição das skins.

O log registra até oito resumos da geometria do céu e até dezesseis materiais de modelos em primeira pessoa. Esses limites evitam despejos contínuos.

## Evidências visuais e materiais

Na abertura do Predator, a captura anterior tem céu preto e a captura após a correção de névoa mostra nuvens. As cenas foram capturadas em momentos próximos, com pequenas diferenças de câmera e animação, portanto não são um teste de diferença pixel a pixel.

- Antes em build-work/baseline16.png.
- Depois em build-work/fogsky16.png.

No Marine, o diagnóstico antes da correção mostra o modelo mknife_pv.abc com slot 1 sem material. Depois, o slot 1 resolve para SKINS\WEAPONS\MARINE\MHANDS_WHITE_PV.DTX, mantendo MKNIFE_PV.DTX no slot 0. Os registros estão em build-work/hand16-0/AVP2/default.log e build-work/release16-0/AVP2/default.log.

O nome MHANDS_WHITE_PV.DTX é o nome do arquivo do jogo, não significa que a mão esteja sendo substituída por uma cor branca.

## Verificações

- Compilação sem erros e sem referências indefinidas.
- test_color16.py verifica 65.536 pares de cores e intensidade, as cinco expressões de escrita de névoa e preservação do alfa, com AddressSanitizer e UndefinedBehaviorSanitizer.
- test_lightmap16.py extrai as duas funções reais de conversão e verifica 65.536 cores em RGB555 e RGB888 com os mesmos sanitizadores. O teste inicialmente assumiu RGB565 e foi corrigido ao conferir o empacotamento original RGB555.
- Os patches do jogo e do motor foram regenerados e passaram no dry-run contra suas bases.
- Testes automatizados anteriores à correção final da skin completaram aproximadamente 75 s em cada campanha. Os testes finais da build com a skin corrigida ficam em build-work/release16-{0,2,1}/AVP2.
- Os testes do Xenia usam som silenciado e comandos simulados. O scanner informa 95 instruções ignoradas. Os testes não cobrem uma campanha completa nem substituem o hardware.

## Pendências

O céu recuperado foi observado na abertura do Predator. A correção da névoa é compartilhada pelas três campanhas, mas ainda falta validar todos os exteriores do Alien e do Marine.

A preservação de alfa e das cores dinâmicas corrige erros que podem provocar sumiços e variação de iluminação. Não foi demonstrada a ausência total de flicker ao longo das campanhas. Materiais que continuarem ausentes precisam ser identificados individualmente.

Continuam pendentes a confirmação visual da animação facial em todos os diálogos, animação contínua durante carregamentos bloqueantes, a cena inicial vazia relatada, prompts contextuais em todos os painéis, localização completa dos menus e validação prolongada de controles e colisões. A v15 já permite personalizar parte dos botões, mas RT, LT e eixos continuam fixos.

Não houve teste novo no dev kit durante esta etapa. Não classificar esta build como definitiva ou perfeita.

Os três testes finais do mesmo executável do ZIP completaram 75 s programados, com picos aproximados de 1,3 GB no Marine, 1,2 GB no Alien e 1,1 GB no Predator. Sem crash observado nesses intervalos. A captura build-work/maos-v16.png mostra detalhe de textura na mão em primeira pessoa. Os hashes dos três executáveis de teste e do arquivo interno do ZIP foram conferidos.
