# Como a configuração é escolhida

## Classes de opções

| Classe | Opções | O automático muda? |
|---|---|---|
| Qualidade segura | resolução interna, MSAA, anisotropia | **sim** |
| Desempenho | batching, cache de pipelines, apresentação direta | não: já vêm no melhor valor |
| Ritmo | VSync, limite de FPS, espera extra | não: é preferência do jogador |
| Compatibilidade | Strict GPU Sync, Full Barrier, MT RSX | não |
| Precisão da imagem | WCB, WDB, RCB, RDB, Strict Rendering, qualidade e modo de shader | não |

O modo assíncrono de shader fica fora porque deixa de desenhar objetos enquanto compila.

## Modos

| Modo | GPU usada em média, no máximo | Quadros atrasados aceitos |
|---|---|---|
| Automático | 87% | 1% |
| Qualidade | 95% | 3% |
| Desempenho | 75% | 0,5% |
| Manual | não mede | não mede |

Instalação nova começa em Automático. Quem atualiza continua em Manual, para não perder o que escolheu.

## Ordem

Primeiro a resolução até 1080p; depois anisotropia 16×, MSAA 2× e 4×; por último, resolução acima de 1080p.

Uma configuração é aceita quando os atrasos e a GPU ficam dentro do modo. Duas exceções, medidas em aparelhos reais:

1. Se os atrasos vêm de outra causa e a GPU usa menos de metade do limite, a configuração é aceita.
2. Se **nem a imagem mais leve** elimina os atrasos, e a causa não é a GPU, vale a maior resolução que não atrasa mais que ela. O launcher então diz que alguns quadros atrasam e que uma imagem mais leve não ajudaria.

Se nada couber, fica a mais leve, e o launcher diz que está abaixo de 60 FPS.

## Mudança manual

Mudar uma opção que o automático controla retira só ela do controle, com aviso. As outras continuam. "Voltar ao automático" devolve todas.

## Perfil

Um arquivo por aparelho em `Config/auto_graphics/`, com hardware, driver, versão do jogo, data, escolha de cada modo, resultados e até 40 ajustes de histórico. A chave vem do hardware lido, então o perfil copiado para outro aparelho não é usado.
