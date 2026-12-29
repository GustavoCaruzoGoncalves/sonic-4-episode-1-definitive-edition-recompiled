# Limitações conhecidas

## Desempenho
- **Parede do fim da primeira fase:** é o trecho que ainda perde quadros. Os números atuais estão em [PERFORMANCE_60FPS_FULL_LEVEL.md](../PERFORMANCE_60FPS_FULL_LEVEL.md).
- Só a primeira fase foi medida por inteiro. As outras não têm medição.
- Falta uma sessão longa com a versão atual.
- O console não informa a carga da GPU. Usamos os tempos medidos pelo próprio renderizador.

## Ainda sem prova no console
- Dock real: só foi testada uma dock simulada.
- Repouso e retorno.
- Aviso de troféu na tela.
- Jogo em outros idiomas além do inglês.

A lista completa, recurso por recurso, está em [ANDROID_PARITY.md](ANDROID_PARITY.md).

## Da plataforma
- Exige memória completa: abra pelo atalho na tela inicial, não pelo modo álbum.
- Só foi testado no Switch V1. V2, Lite e OLED usam outra revisão do chip e não foram testados.
- `rename` não substitui arquivos. Código novo deve usar as funções do runtime.
- Um endereço de memória ainda não ocupado custa uma exceção no primeiro acesso, uma vez por bloco de 2 MiB. Chamadas ao sistema com esse endereço falham em vez de ocupá-lo.
- `cntvct_el0` não pode ser lido por aplicativos. Use `cntpct_el0`.
- Criar o primeiro save causa uma pausa de cerca de 3 segundos.
- O driver NVK não é certificado, e não há camadas de validação no console.

## Do projeto
- A versão publicada fica em `/switch/Sonic4Recompiled`. Compilações de desenvolvimento usam `sonic4-probe`.
- O menu Classificações do jogo abre; a lista com uma conta e o envio de resultados não foram testados no console.
- A 1.0.0 não consegue se atualizar pelo launcher: copie o ZIP novo à mão uma vez. A troca feita pelo launcher foi corrigida na 1.0.1 e testada no console com um pacote de teste.
- Pode haver quedas curtas de FPS no segundo chefe e no fim do chefe final, e uma pausa isolada de cerca de 0,3 s ainda sem explicação.
- Voltar direto ao launcher ao sair do jogo depende de um atalho dele na tela inicial.
