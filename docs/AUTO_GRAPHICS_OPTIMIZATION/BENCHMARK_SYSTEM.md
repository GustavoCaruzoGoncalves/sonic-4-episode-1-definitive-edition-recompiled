# Benchmark

O benchmark é o próprio jogo: a Splash Hill, ato 1, jogada por 60 segundos por uma gravação do controle que acompanha o launcher (`runtime/common/auto_graphics/bench/splash_hill_1.txt`).

## Por que é reproduzível

A gravação segue o **relógio da fase** (quadros desde o início do ato), lido da memória do jogo, e não os quadros desde que o programa abriu. Os logotipos duram segundos reais, então uma gravação por quadro sai de sincronia entre máquinas. Com o relógio da fase, a mesma gravação termina o ato no PC, no G52 e no G9 Play.

Antes do ato, o benchmark aperta os botões para passar pelos menus. Nada é medido nesse trecho.

## O trecho cobre

Corrida normal, muitas rings, inimigos, molas, parede quebrada, partículas e o mar com reflexo. **Não cobre** outras zonas, chefes ou fases especiais: é para isso que existem a folga exigida e a resolução dinâmica.

## O que mede

FPS, 1% low, 0,1% low, P50, P95, P99, quadro mais longo, quadros atrasados, tempo de GPU (médio e P95), tempo de CPU do processo por quadro, tempo da thread de vídeo, shaders compilados e quadros atrasados por eles, falhas de página, memória usada e livre, estado térmico e uma linha do tempo por segundo.

## Gargalo

| Resultado | Condição |
|---|---|
| Nenhum | menos de 1% dos quadros atrasou |
| Shaders | mais da metade dos atrasos teve compilação no mesmo quadro |
| GPU | GPU acima de 85% do quadro |
| Memória | muitas falhas de página que leem do disco |
| Sincronização | todos os quadros duram dois ou três intervalos da tela (VSync, ou leitura da imagem de volta pela CPU) |
| CPU | há atraso, e a GPU tinha folga |

## Rodadas

1. **Aquecimento:** resolução dinâmica. Cria os shaders e dá o primeiro palpite. Nunca é julgada.
2. **Até quatro medições** com resolução fixa. Cada resultado aponta a próxima resolução.

Cada rodada leva cerca de um minuto e meio. O jogo usa uma pasta de saves vazia e própria: os saves, troféus e ajustes do jogador não são lidos nem escritos. Cancelar ou fechar o jogo descarta a busca e não muda nada.

## Repetir a medição

O launcher sugere medir de novo quando muda o hardware, o driver ou a versão do jogo, ou quando duas sessões seguidas ficam abaixo do medido. O botão "Otimizar de novo" sempre está disponível.
