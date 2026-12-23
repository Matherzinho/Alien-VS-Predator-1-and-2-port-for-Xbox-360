# AVP2 Xbox 360 v10

Atualização para a instalação existente. Substituir AVP2/default.xex. MD5 428EB499A0607334712851991DE2E1B4. Marcador combat-v10. ELF em build-work/avp2-20261218-v10.elf.

## Falha do dev kit

Os três logs e o marcador são da v9. Em default.xex.dmp a exceção c0000005 ocorre em _free_r, PC 82930f28. Os bytes em quatro pontos da pilha conferem com o ELF da v9. O caminho passa por CAI::StartDeath, CMusicMgr::PlayEvent e a destruição de sMessage. Na pilha do evento, o tema é A1Theme_Events e o motivo é AIDeathMotifB. Os bytes depois de PM * são endereços, inclusive 06d35ce8, o ponteiro para o nome guardado no objeto temporário. A string invadiu o bloco seguinte. A passagem de CString para %s no PowerPC enviava o endereço do objeto.

## Alterações

O evento usa o texto do parser diretamente, valida se há opções e monta a mensagem com snprintf em memória local. A intensidade usa um buffer local separado. O formatador compartilhado do Xbox usa vsnprintf com cópia da lista de argumentos, trata expansão e autorreferência e libera arrays com delete[]. O controle guarda códigos das ações até o próximo registro ou alteração de comando. Foram removidas consultas redundantes ao heap e reduzidos registros de movimento e física. Texturas High mantidas.

## Testes

Uma compilação temporária chamou o evento AIDeath 256 vezes no Alien. O log build-work/v10-stress-2/AVP2/default.log contém as duas mensagens esperadas e o marcador de conclusão. O teste artificial foi removido antes de gerar o executável de distribuição. A verificação local build-work/test_cs10.py passou 10.000 ciclos com ASan e UBSan. O teste de qualidade High, 1.000 reconstruções de presets e 80.000 operações de orçamento de música passou. Os patches do jogo, motor e dmusic foram regenerados e reaplicados sem divergências. ZIP testado e MD5 interno conferido. Os logs físicos disponíveis ainda são da v9. O Xenia ignora 95 instruções segundo o scanner da build. Testes curtos e automatizados não comprovam estabilidade em uma campanha inteira.
A versão do ZIP passou da abertura nas três campanhas com movimento, mira e comando de ataque simulados. Logs em build-work/v10-final-{0,1,2}/AVP2/default.log. O teste Alien atingiu o limite de 5 GB do processo Xenia no PC aos 71 segundos. Não houve erro de alocação registrado pelo jogo nos trechos testados. Ainda há avisos LoadString e model_load nos registros.
