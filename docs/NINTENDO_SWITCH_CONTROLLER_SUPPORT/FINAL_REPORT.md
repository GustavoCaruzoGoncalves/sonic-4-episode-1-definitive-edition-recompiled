# Relatório

**Situação:** implementado e aprovado com controles virtuais no console. **Nenhum controle físico foi validado nesta versão**, então o suporte ainda não está declarado.

## O que mudou

Antes: tabela fixa, só o jogador 1 e o portátil, Joy-Con sozinho com direções giradas e sem vibração, nenhuma configuração.

Agora: cinco formas de jogar com configuração própria, remapeamento completo, troca durante o jogo, tela de configuração em 16 idiomas e gravação em `controls.conf`.

## Falhas encontradas e corrigidas

1. Abrir a tela com o jogo pausado o despausava.
2. O serviço de controles virtuais não era encerrado na saída, e o Sonic 4 Dev não voltava.
3. Separar o par pela configuração contava como perda de controle.

## Falta

- Validação física, vibração em cada controle e tela na dock (`TEST_RESULTS.md`).
- Testar "Pela letra" junto com o botão de confirmar do launcher.
- Página equivalente no launcher, com a sessão responsável por ele.

Saves de progresso, firmware e outras plataformas não foram alterados.
