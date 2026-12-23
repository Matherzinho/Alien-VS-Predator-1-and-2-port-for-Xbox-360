# AVP2 v15 — correções parciais e pendências

Executável controls-v15. MD5 919923F38A3F57EEE18C52CE4834D528. Esta versão não encerra todos os defeitos visuais relatados. O dump recebido é da v14, conferida por três comparações de bytes entre a memória do dump e o ELF retido.

## Crash e IA

O dump informa c0050013 no kernel. A pilha da thread de jogo recuperada da Memory64List inclui CAISense::RemoveInstance e CAISense::UpdateAllInstances. As descrições de pilha da ThreadList não continham esses bytes. Foram corrigidos quatro laços que apagavam o nó de uma árvore e depois incrementavam o iterador invalidado, em AISense.cpp, AISenseHear.cpp e AISenseSee.cpp. O incremento agora acontece antes da remoção. Isso corrige um uso de memória liberada no caminho observado. Ainda falta reproduzir o crash completo do vídeo no hardware para estabelecer se há outras causas.

## Controles e menus

Opções agora inclui idioma como primeira entrada e uma página de controle Xbox 360. Há perfis independentes para Alien, Marine e Predator, layouts Standard e Alternate e edição de 14 botões ou combinações. RT, LT e eixos permanecem fixos nesta implementação. A espécie ativa seleciona automaticamente o perfil. As opções ficam em game:\controller.cfg. A versão inicial vem em inglês quando esse arquivo não existe.

Back + X seleciona hacking no Marine e a ação correspondente no Predator. No Alien seleciona pounce. Back + B seleciona cloak. A seleção de armas continua em LB e RB. Alterações de layout podem mudar os botões. Os prompts de treinamento que contêm defaults H, E, V, T, Z, Q, C, F e LEFT SHIFT consultam o layout atual. Isso não cobre todos os textos do jogo nem cria ainda um prompt contextual para cada painel interativo.

Português e espanhol possuem uma tradução inicial de rótulos principais. Telas e descrições ainda contêm inglês. Alguns rótulos são criados antes da troca e precisam reabrir a tela ou reiniciar para atualizar. A tradução completa de todos os menus continua pendente. O jogo e os diálogos não foram traduzidos.

## Gráficos, animação e loading

O renderizador deixa de forçar filtro linear nas fontes e respeita a filtragem pedida pelo motor. Esse ajuste evita uma fonte de vazamento entre glifos, mas precisa de comparação no console para confirmar as linhas verticais relatadas.

Instalar ou remover um callback de controle facial agora invalida a pose armazenada do modelo. Isso corrige uma condição de cache, sem confirmar a animação da boca durante todos os diálogos.

A tela de loading é atualizada na thread principal quando o carregamento devolve o controle ao cliente. A thread concorrente continua desativada. Carregamentos síncronos ainda podem congelar a animação. As três animações de loading não foram validadas integralmente.

Continuam pendentes céu ausente, texturas da mão, chão e outros materiais, flicker, cenas escuras e a cena inicial vazia. Não foram incluídas mudanças especulativas nos materiais para mascarar esses sintomas.

## Testes

build-work/test_ai15.cpp passou com AddressSanitizer, UndefinedBehaviorSanitizer e iteradores de depuração em um milhão de entradas, usando o padrão de remoção corrigido. O teste cobre o iterador, não toda a IA.
build-work/test_options15.py extrai as funções reais do controle e verifica padrões, espécie, layout, personalização, persistência e limites.
As duas árvores de patches foram regeneradas e passaram em patch --dry-run contra suas bases.
Compilação sem erros ou símbolos indefinidos. O scanner do Xenia continua indicando 95 instruções ignoradas.
Os testes de campanha usam comandos simulados e som silenciado. Não equivalem a uma campanha completa no dev kit.

Os vídeos foram amostrados visualmente. A ferramenta não permitiu analisar as falas.

Os testes finais das três campanhas duraram 85 s programados cada, com movimento, mira e disparos simulados. Os três processos chegaram ao fim do tempo, com picos aproximados de 1,3 GB no Marine e 1,2 GB no Alien e no Predator, sem crash observado. Logs em build-work/final15-{0,2,1}/AVP2. A configuração default do teste não exercitou todos os botões personalizados nem reproduziu integralmente o crash do vídeo.

O ZIP da Área de Trabalho contém apenas AVP2/default.xex. O arquivo interno foi comparado pelo MD5 com o executável usado nos testes.


A build final recebeu ajustes apenas no menu após os testes das campanhas. A reconstrução preserva os controles fixos, ocorre no próximo Render e mantém a seleção. O teste final do menu durou 36 s programados, abriu o editor e trocou o perfil de Alien para Marine. A captura está em build-work/editor15-ok.png. O hash final acima corresponde a essa build. Os testes de campanha usaram a build anterior a esses últimos ajustes de navegação.
