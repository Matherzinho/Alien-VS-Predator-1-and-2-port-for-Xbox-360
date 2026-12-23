# AVP2 v17 — prompts Xbox e contagem dos controles de ossos

Build prompts-v17. MD5 F1FCC21161DB794A74A1943652258C90. Símbolos em build-work/avp2-v17.elf. Inclui as correções gráficas e de skins da v16.

O aviso do print foi reescrito. Agora informa Hold Back para objetivos e Back + Y para dispensar o aviso. A captura build-work/prompts17.png confirma o texto em execução no Xenia.

Foram cobertos os 16 padrões de teclas default encontrados nos recursos de treinamento originais. A conversão consulta o layout ativo ao carregar o recurso. O teste percorre os 62 recursos de treinamento e verifica limites dos buffers. Isso cobre o catálogo original analisado, sem garantir todos os textos de mods ou recursos traduzidos.

Back + Y envia SPACE para dispensar avisos durante o jogo e para a função de pular cutscene nos estados sem dicas de menu. O comando Interact não é acionado junto. Back continua mostrando objetivos quando mantido sozinho. Back + LS ativa taunt, Back + RS recolhe o disco, Back + D-pad Down seleciona flare, Back + D-pad Up seleciona a lanterna. Os atalhos fixos são escolhas desta implementação. O layout configurável da v15 continua disponível, com RT, LT e eixos fixos. Alguns comandos de espécie não fazem sentido nas demais espécies.

As contagens de controles de ossos são recalculadas a partir dos controles ativos antes e depois da atualização. Foram acrescentados limites na remoção para impedir contagens negativas. O teste anterior registrou um osso com 228 controles. Após a correção, o mesmo caminho registra 1, com rotações variáveis durante a fala. O log é limitado a doze registros.

Isso demonstra a aplicação dos controles ao esqueleto. Ainda falta uma comparação visual detalhada da boca em cada modelo e diálogo. O teste de contagem extrai o método real e verifica dez mil reconstruções, remoção e índice inválido com AddressSanitizer e UndefinedBehaviorSanitizer.

O teste inicial dos prompts no Marine durou 60 s sem crash observado, antes das últimas adições de atalhos e da correção dos contadores. O teste facial sem pular a abertura do Predator usa a build final e fica em build-work/jawfixed17-1/AVP2. Todos os testes de Xenia usam som silenciado e o scanner continua indicando 95 instruções ignoradas.

Continuam pendentes animação contínua durante loading bloqueante, validação de todas as animações de loading por campanha, prompts contextuais em todos os painéis interativos, localização completa dos menus, confirmação da cena inicial vazia e auditoria prolongada de exteriores, materiais, flicker e colisões. As correções da v16 foram mantidas, mas não demonstram que todos os defeitos visuais desapareceram. Sem teste novo no dev kit nesta etapa.

Não classificar esta versão como definitiva ou como conclusão de todas as solicitações.
