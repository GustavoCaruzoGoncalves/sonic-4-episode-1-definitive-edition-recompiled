# Resolução interna e resolução dinâmica

A resolução interna é o tamanho em que a cena é desenhada. A saída continua na resolução nativa da tela, com o filtro de escala escolhido. O valor é dado em linhas ("720p"), porque a largura acompanha a tela: 1280 × 720 em 16:9, 1600 × 720 em um celular 20:9.

Níveis: 480, 540, 600, 660, 720, 810, 900, 990, 1080, 1440 e 2160, mais os limites que o jogador definir.

| | Celular | PC |
|---|---|---|
| Mínimo padrão | 480p | 480p |
| Máximo padrão | 1080p | altura da tela (no mínimo 1080p); 2160p em Qualidade |

Os dois limites podem ser mudados no menu.

## Dinâmica

O controle (`auto_control.c`) decide uma vez por segundo, com o mesmo código nas três plataformas:

- **Desce** após dois segundos com quadros perdidos e GPU acima da carga alvo. Se o quadro estiver muito acima do tempo, pula direto para o nível que deve caber.
- **Não desce** quando há atraso mas a GPU está folgada: menos pixels não ajudariam.
- **Sobe** depois de 15 segundos calmos, se a conta mostrar espaço.
- **Não oscila:** uma subida que falha em menos de 20 segundos dobra a espera até a próxima, até 10 minutos.
- Quadros com compilação de shader ou carregamento não contam.

A troca acontece entre quadros, recria os alvos de desenho e preserva a imagem. No G52 custou 38 ms. No jogo normal, o nível medido é o máximo: a dinâmica só protege.

## Por que o tempo de GPU sozinho não decide

Celulares baixam o clock da GPU quando há pouco trabalho. No G9 Play, 1080p tem quatro vezes os pixels de 540p, mas custa só o dobro do tempo (26,6 contra 12,8 ms). Por isso o controle exige também quadros perdidos.
