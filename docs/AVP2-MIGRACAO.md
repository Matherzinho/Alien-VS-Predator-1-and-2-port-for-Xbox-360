# Retomar o AVP2 em outro computador

Estado em 23/12/2026: v20 Debug. Consulte `AVP2-VALIDACAO-V20.md` antes de declarar qualquer pendência resolvida. O painel verde ainda não foi validado no mapa com Y/X remapeado. O rosto de um Marine foi validado em close. Há testes curtos das três campanhas, não validação completa no DevKit.

## O que o GitHub contém

Código da camada Xbox 360, patches das dependências, ferramentas e notas. Dados REZ, fontes oficiais locais, executáveis, símbolos, toolchain e resultados de teste ficam no backup privado. Um clone do GitHub sozinho não substitui esse backup.

## Restaurar o backup privado

1. Extraia o ZIP com 7-Zip. Os TAR internos preservam links e permissões que um ZIP simples de pastas perderia.
2. Em Windows x64, instale o WSL 2. O runtime fornecido é Debian 13 x86_64. ARM não foi validado.
3. Importe o runtime em uma distribuição nova, sem substituir outra existente:

```powershell
wsl --import AVP2-Dev C:\WSL\AVP2-Dev "CAMINHO\Backup\Linux-runtime-AVP2.tar" --version 2
```

4. Restaure a árvore do projeto no mesmo caminho usado pelo build, a partir do Windows montado no WSL:

```powershell
wsl -d AVP2-Dev -u root -- mkdir -p /mnt/c/PortXbox360
wsl -d AVP2-Dev -u root -- tar -xpf "/mnt/c/CAMINHO/Backup/PortXbox360.tar" -C /mnt/c/PortXbox360
wsl -d AVP2-Dev -u root -- tar -xpf "/mnt/c/CAMINHO/Backup/Linux-home-AVP2.tar" -C /
```

Troque `/mnt/c/CAMINHO` pelo local em que extraiu o ZIP. Use os scripts `RESTAURAR.ps1` e `VERIFICAR.ps1` fornecidos no backup para automatizar e validar essas etapas. O script recusa uma pasta de projeto ocupada.

O runtime e a pasta home foram selecionados para excluir credenciais, históricos de shell e configurações pessoais. Isso não é uma exportação integral da distribuição antiga. Configure novamente seu acesso ao GitHub. Use `wsl -d AVP2-Dev -u root` para tarefas administrativas; não há senha Linux incluída no backup.

## Compilar

O build usado nesta sessão é `/home/Matheus/avp360-work/b2`, com fontes em `/mnt/c/PortXbox360`, SDK em `/home/Matheus/xsdk` e compilador em `/home/Matheus/xsdk-gcc`. Preserve esses caminhos na primeira retomada.

```powershell
wsl -d AVP2-Dev -u Matheus -- bash /mnt/c/PortXbox360/tools/avp2-build-current.sh
```

O script reconfigura o build usando as árvores já corrigidas e produz `AVP2/default.xex`, `build/avp2.xex` e `build/avp2.elf`. Ele não baixa nem recria os fontes de terceiros. `build.sh` é o fluxo de preparação a partir de originais; não o use para sobrescrever as árvores recuperadas antes de preservar suas modificações.

## Arquivos essenciais

- `platform/xbox360/avp2`: camada Xbox, shaders e patches.
- `proj`, `NOLF-Reconstructed-master`, `nolfsrc-master`, `dmusic-master`: fontes efetivamente usados.
- `si_avp2_sourcecode_v1`, `Lith22tools`, `AvP360_Xbox360`, `AVP2`: originais, ferramentas e dados locais.
- `build-work`: histórico de builds, ELFs, testes, capturas, scripts e dependências. Variantes `panel-fixture20*.xex` têm teleporte para teste e não devem ser entregues.
- `.git`: histórico e alterações locais. O backup preserva também alterações não publicadas de AVP1.
- `Backup/INVENTARIO-*`, manifestos SHA-256 e arquivos de verificação: composição e integridade do backup.

## Próximos testes

Validar abertura e hacking do painel real com Y e interação remapeada para X. Depois ampliar a inspeção facial, comparar visualmente os loadings com o original e reproduzir as cenas de flicker do Dave no DevKit. Não apresentar métricas do Xenia como desempenho do console.

Copie o ZIP e seu SHA-256 para outro disco ou armazenamento antes de formatar. A área de trabalho deste Windows será apagada junto com o disco.
